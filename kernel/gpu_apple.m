/* The phone's GPU for programs of OpenHarmony. Their graphics driver (gpu/) hands every call of OpenGL ES over with its arguments as they are, and
 * Apple's library gets them unchanged: programs, kernel and library live at the same addresses, and a program's thread is a thread of the app. Here
 * is what is different: what is drawn on (iOS has no windows of its own for this), buffers of the system as textures, and the few words of the
 * shading language that Apple's compiler does not know. */
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#define GLES_SILENCE_DEPRECATION
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurfaceRef.h>
#import <OpenGLES/EAGL.h>
#import <OpenGLES/EAGLIOSurface.h>
#import <OpenGLES/ES3/gl.h>
#import <OpenGLES/ES3/glext.h>
#include "kernel.h"
#include "../gpu/gpu.h"
#include <dlfcn.h>
#include <pthread.h>
#include <sys/mman.h>

enum { EXTERNAL = 0x8D65, EXTERNAL_BOUND = 0x8D67, UNITS = 32 };

static const struct { const char *name, *stack; } names[] = {
#define GL(n, s) { #n, s },
#include "../gpu/names.h"
#undef GL
};
static void *functions[LEN(names)];

/* ---- what programs have made ---- */
@interface Image : NSObject { @public IOSurfaceRef surface; int w, h, video; bool swapped; k_file *held; } @end
@implementation Image
- (void)dealloc { if (held) k_put(held); if (surface) CFRelease(surface); }
@end
/* What the contexts of one share group know in common. */
@interface Group : NSObject { @public NSMutableDictionary<NSNumber *, NSArray<NSString *> *> *shaders, *programs; NSMutableDictionary<NSNumber *, Image *> *textures; } @end
@implementation Group
- (instancetype)init { shaders = [NSMutableDictionary new], programs = [NSMutableDictionary new], textures = [NSMutableDictionary new]; return self; }
@end
@interface Context : NSObject {
@public
    EAGLContext *gl; Group *group; int owner;
    GLuint plain[UNITS], external[UNITS]; int unit, externals; bool shown[UNITS];      /* shown: the external one is what Apple's library has bound */
    GLuint copier, copier_vao; GLint copier_swap;
    GLuint program; NSArray<NSString *> *samplers;         /* in use, and which of its textures are external ones */
    GLuint painter; GLint painter_how, painter_size;
}
@end
@implementation Context @end
@interface Surface : NSObject { @public int w, h, bits, owner; GLuint fbo, color, depth; __weak Context *made; Group *group; } @end
@implementation Surface @end

static NSMutableDictionary<NSNumber *, id> *things;         /* contexts, surfaces, images by number */
static int next_thing;
static pthread_mutex_t things_m = PTHREAD_MUTEX_INITIALIZER;
static int64_t keep(id x) { pthread_mutex_lock(&things_m); int n = ++next_thing; if (!things) things = [NSMutableDictionary new]; things[@(n)] = x; pthread_mutex_unlock(&things_m); return n; }
static id thing(uint64_t n, Class c) { pthread_mutex_lock(&things_m); id x = things[@((int)n)]; pthread_mutex_unlock(&things_m); return [x isKindOfClass:c] ? x : nil; }
static id drop_thing(uint64_t n) { pthread_mutex_lock(&things_m); id x = things[@((int)n)]; [things removeObjectForKey:@((int)n)]; pthread_mutex_unlock(&things_m); return x; }

/* The calling thread's. A thread keeps its context as long as it is current, whatever becomes of its number. */
static __thread void *current_c, *current_s;
static __thread char *stack;
static inline Context *C(void) { return (__bridge Context *)current_c; }
static inline Surface *S(void) { return (__bridge Surface *)current_s; }
static void set_current(Context *c, Surface *s) {
    if (current_c) CFRelease(current_c);
    if (current_s) CFRelease(current_s);
    current_c = c ? (void *)CFBridgingRetain(c) : NULL, current_s = s ? (void *)CFBridgingRetain(s) : NULL;
}

/* ---- framebuffer 0 is the surface's own ---- */
static GLuint surface_fbo(void) {
    Surface *s = S(); Context *c = C();
    if (!s) return 0;
    if (s->made == c && s->fbo) return s->fbo;
    /* A framebuffer belongs to one context; what is attached to it is shared. */
    GLint old, old_r, tex;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &old), glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &old_r);
    if (s->group != c->group) s->color = s->depth = 0, s->group = c->group;
    if (!s->color) {
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
        glGenTextures(1, &s->color);
        glBindTexture(GL_TEXTURE_2D, s->color);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, s->w, s->h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
        if (s->bits) {
            GLint rb; glGetIntegerv(GL_RENDERBUFFER_BINDING, &rb);
            glGenRenderbuffers(1, &s->depth);
            glBindRenderbuffer(GL_RENDERBUFFER, s->depth);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, s->w, s->h);
            glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)rb);
        }
    }
    glGenFramebuffers(1, &s->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s->color, 0);
    if (s->depth) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, s->depth);
    GLenum ok = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (ok != GL_FRAMEBUFFER_COMPLETE) k_say("gpu: a surface of %dx%d is not complete: %#x", s->w, s->h, ok);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)old), glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)old_r);
    s->made = c;
    return s->fbo;
}
static void my_BindFramebuffer(GLenum target, GLuint f) { glBindFramebuffer(target, f ? f : surface_fbo()); }
static bool on_surface(GLenum target) {
    GLint f; glGetIntegerv(target == GL_READ_FRAMEBUFFER ? GL_READ_FRAMEBUFFER_BINDING : GL_DRAW_FRAMEBUFFER_BINDING, &f);
    return S() && (GLuint)f == S()->fbo;
}
static GLenum part(GLenum a) { return a == GL_COLOR ? GL_COLOR_ATTACHMENT0 : a == GL_DEPTH ? GL_DEPTH_ATTACHMENT : a == GL_STENCIL ? GL_STENCIL_ATTACHMENT : a == GL_BACK ? GL_COLOR_ATTACHMENT0 : a; }
static void my_DrawBuffers(GLsizei n, const GLenum *b) {
    GLenum v[16]; bool ours = on_surface(GL_DRAW_FRAMEBUFFER);
    for (int i = 0; i < n && i < 16; i++) v[i] = ours ? part(b[i]) : b[i];
    glDrawBuffers(MIN(n, 16), v);
}
static void my_ReadBuffer(GLenum b) { glReadBuffer(b == GL_BACK && on_surface(GL_READ_FRAMEBUFFER) ? GL_COLOR_ATTACHMENT0 : b); }
static void my_InvalidateSubFramebuffer(GLenum target, GLsizei n, const GLenum *a, GLint x, GLint y, GLsizei w, GLsizei h) {
    GLenum v[16];
    for (int i = 0; i < n && i < 16; i++) v[i] = part(a[i]);
    glInvalidateSubFramebuffer(target, MIN(n, 16), v, x, y, w, h);
}
static void my_InvalidateFramebuffer(GLenum target, GLsizei n, const GLenum *a) {
    GLenum v[16];
    if (on_surface(target)) return;                         /* surfaces keep what is on them */
    for (int i = 0; i < n && i < 16; i++) v[i] = part(a[i]);
    glInvalidateFramebuffer(target, MIN(n, 16), v);
}
static void my_GetFramebufferAttachmentParameteriv(GLenum target, GLenum a, GLenum what, GLint *v) { glGetFramebufferAttachmentParameteriv(target, part(a), what, v); }

/* ---- external textures ---- */
/* OpenHarmony binds buffers of others as a kind of texture that Apple's library does not have. Here they are ordinary ones. A unit can have one of
 * each kind bound at a time; which is meant shows when something is drawn, from the program that draws. */
static void show(Context *c, int u, bool external) {
    if (c->shown[u] == external) return;
    glActiveTexture(GL_TEXTURE0 + (GLenum)u);
    glBindTexture(GL_TEXTURE_2D, external ? c->external[u] : c->plain[u]);
    glActiveTexture(GL_TEXTURE0 + (GLenum)c->unit);
    c->shown[u] = external;
}
static void settle(void) {
    Context *c = C();
    if (!c || !c->externals) return;
    uint32_t want = 0;
    for (NSString *n in c->samplers) {
        GLint at = glGetUniformLocation(c->program, n.UTF8String), u = -1;
        if (at >= 0) glGetUniformiv(c->program, at, &u);
        if (u >= 0 && u < UNITS) want |= 1u << u;
    }
    for (int u = 0; u < UNITS; u++) if (c->external[u]) show(c, u, want >> u & 1);
}
static void my_UseProgram(GLuint p) {
    Context *c = C();
    glUseProgram(p);
    if (!c || c->program == p) return;
    c->program = p;
    @synchronized (c->group) { c->samplers = c->group->programs[@(p)]; }
}
static void my_ActiveTexture(GLenum t) { Context *c = C(); if (c && t - GL_TEXTURE0 < UNITS) c->unit = (int)(t - GL_TEXTURE0); glActiveTexture(t); }
static Image *image_bound(GLenum target);
static bool paint(Context *c, Image *i, GLuint t);
static _Atomic bool videos;                 /* there has been one */
/* A buffer of the system becomes the bound texture. The simulator's library cannot do that: there the texture is a copy, made again whenever it is
 * bound, and what is drawn into it is copied back (see show_surface). */
static bool texture_from(Context *c, Image *i) {
#if TARGET_OS_SIMULATOR
    GLint row, rows, pixels, unpack, align;
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row), glGetIntegerv(GL_UNPACK_SKIP_ROWS, &rows), glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &pixels), glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack), glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0), glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)IOSurfaceGetBytesPerRow(i->surface) / 4), glPixelStorei(GL_UNPACK_SKIP_ROWS, 0), glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0), glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, i->w, i->h, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, IOSurfaceGetBaseAddress(i->surface));
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpack), glPixelStorei(GL_UNPACK_ROW_LENGTH, row), glPixelStorei(GL_UNPACK_SKIP_ROWS, rows), glPixelStorei(GL_UNPACK_SKIP_PIXELS, pixels), glPixelStorei(GL_UNPACK_ALIGNMENT, align);
    return true;
#else
    return [c->gl texImageIOSurface:i->surface target:GL_TEXTURE_2D internalFormat:GL_RGBA width:(uint32_t)i->w height:(uint32_t)i->h format:GL_BGRA_EXT type:GL_UNSIGNED_BYTE plane:0];
#endif
}
static void my_BindTexture(GLenum target, GLuint t) {
    Context *c = C();
    if (!c || (target != GL_TEXTURE_2D && target != EXTERNAL)) { glBindTexture(target, t); return; }
    int u = c->unit;
    if (target == GL_TEXTURE_2D) { c->plain[u] = t, c->shown[u] = false; }
    else { c->externals += !!t - !!c->external[u]; c->external[u] = t, c->shown[u] = t != 0; if (!t) t = c->plain[u]; }
    glBindTexture(GL_TEXTURE_2D, t);
    Image *again = t && (videos || TARGET_OS_SIMULATOR) ? image_bound(target) : nil;
    if (again && again->video) paint(c, again, t);
#if TARGET_OS_SIMULATOR
    else if (again) texture_from(c, again);
#endif
}
/* Before a call that means the texture bound to a target. */
static GLenum target_of(GLenum target) {
    Context *c = C();
    if (c && (target == GL_TEXTURE_2D || target == EXTERNAL) && c->external[c->unit]) show(c, c->unit, target == EXTERNAL);
    return target == EXTERNAL ? GL_TEXTURE_2D : target;
}
static Image *image_bound(GLenum target) {
    Context *c = C();
    if (!c || (target != GL_TEXTURE_2D && target != EXTERNAL)) return nil;
    GLuint t = target == EXTERNAL ? c->external[c->unit] : c->plain[c->unit];
    @synchronized (c->group) { return c->group->textures.count ? c->group->textures[@(t)] : nil; }
}
static GLint turned(GLint v) { return v == GL_RED ? GL_BLUE : v == GL_BLUE ? GL_RED : v; }
static bool is_swizzle(GLenum p) { return p >= GL_TEXTURE_SWIZZLE_R && p <= GL_TEXTURE_SWIZZLE_A; }
static void my_TexParameteri(GLenum target, GLenum p, GLint v) {
    if (is_swizzle(p) && image_bound(target) && image_bound(target)->swapped) v = turned(v);
    if (p == 0x8E46) { for (int i = 0; i < 4; i++) my_TexParameteri(target, GL_TEXTURE_SWIZZLE_R + (GLenum)i, v); return; }
    glTexParameteri(target_of(target), p, v);
}
static void my_TexParameteriv(GLenum target, GLenum p, const GLint *v) {
    if (p == 0x8E46) { for (int i = 0; i < 4; i++) my_TexParameteri(target, GL_TEXTURE_SWIZZLE_R + (GLenum)i, v[i]); return; }
    my_TexParameteri(target, p, v[0]);
}
static void my_TexParameterf(GLenum target, GLenum p, GLfloat v) { glTexParameterf(target_of(target), p, v); }
static void my_TexParameterfv(GLenum target, GLenum p, const GLfloat *v) { glTexParameterfv(target_of(target), p, v); }
static void my_GetTexParameteriv(GLenum target, GLenum p, GLint *v) { glGetTexParameteriv(target_of(target), p, v); }
static void my_GenerateMipmap(GLenum target) { glGenerateMipmap(target_of(target)); }
static void my_TexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum y, const void *p) {
    if (f == GL_BGRA_EXT) i = GL_RGBA;
    glTexImage2D(target_of(t), l, i, w, h, b, f, y, p);
}
static void my_TexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum k, const void *p) { glTexSubImage2D(target_of(t), l, x, y, w, h, f, k, p); }
static void my_TexStorage2D(GLenum t, GLsizei n, GLenum f, GLsizei w, GLsizei h) { glTexStorage2D(target_of(t), n, f == 0x93A1 ? GL_RGBA8 : f, w, h); }
static void my_CopyTexSubImage2D(GLenum t, GLint l, GLint a, GLint b, GLint x, GLint y, GLsizei w, GLsizei h) { glCopyTexSubImage2D(target_of(t), l, a, b, x, y, w, h); }
static void my_FramebufferTexture2D(GLenum target, GLenum a, GLenum t, GLuint n, GLint l) { glFramebufferTexture2D(target, a, t == EXTERNAL ? GL_TEXTURE_2D : t, n, l); }
static void my_DeleteTextures(GLsizei n, const GLuint *t) {
    Context *c = C();
    for (int i = 0; c && i < n; i++) if (t[i]) {
        for (int u = 0; u < UNITS; u++) {
            if (c->plain[u] == t[i]) c->plain[u] = 0;
            if (c->external[u] == t[i]) c->external[u] = 0, c->externals--, c->shown[u] = false;
        }
        @synchronized (c->group) { [c->group->textures removeObjectForKey:@(t[i])]; }
    }
    glDeleteTextures(n, t);
}
static void my_ImageTexture(GLenum target, void *image) {
    Context *c = C(); Image *i = thing((uint64_t)image, Image.class);
    if (!c || !i) return;
    target_of(target);
    GLuint t = target == EXTERNAL ? c->external[c->unit] : c->plain[c->unit];
    if (i->video) {
        videos = true;
        static _Atomic int told;
        if (atomic_fetch_add(&told, 1) < 5) k_say("gpu: a picture of a camera or video, %dx%d of kind %d in a buffer of %zux%zu", i->w, i->h, i->video, IOSurfaceGetWidth(i->surface), IOSurfaceGetHeight(i->surface));
        @synchronized (c->group) { [c->group->textures removeObjectForKey:@(t)]; }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, i->w, i->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        paint(c, i, t);
    } else if (!texture_from(c, i))
        k_say("gpu: a buffer of %dx%d cannot be a texture: %#x", i->w, i->h, glGetError());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, i->swapped ? GL_BLUE : GL_RED), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, i->swapped ? GL_RED : GL_BLUE);
    @synchronized (c->group) { c->group->textures[@(t)] = i; }
}

/* ---- shaders ---- */
static void my_ShaderSource(GLuint shader, GLsizei n, const GLchar *const *text, const GLint *length) {
    NSMutableString *s = [NSMutableString new];
    for (int i = 0; i < n; i++) {
        NSString *part = length && length[i] >= 0 ? [[NSString alloc] initWithBytes:text[i] length:(NSUInteger)length[i] encoding:NSUTF8StringEncoding] : @(text[i]);
        if (part) [s appendString:part];
    }
    NSMutableArray *external = [NSMutableArray new];
    if ([s containsString:@"samplerExternalOES"]) {
        NSRegularExpression *r = [NSRegularExpression regularExpressionWithPattern:@"uniform\\s+(?:lowp\\s+|mediump\\s+|highp\\s+)?samplerExternalOES\\s+(\\w+)" options:0 error:nil];
        for (NSTextCheckingResult *m in [r matchesInString:s options:0 range:NSMakeRange(0, s.length)]) [external addObject:[s substringWithRange:[m rangeAtIndex:1]]];
        [s replaceOccurrencesOfString:@"samplerExternalOES" withString:@"sampler2D" options:0 range:NSMakeRange(0, s.length)];
        NSRegularExpression *e = [NSRegularExpression regularExpressionWithPattern:@"#extension\\s+GL_(OES_EGL_image_external\\w*|NV_EGL_\\w+)[^\\n]*" options:0 error:nil];
        [e replaceMatchesInString:s options:0 range:NSMakeRange(0, s.length) withTemplate:@""];
    }
    for (NSString *v in @[ @"#version 310 es", @"#version 320 es" ]) [s replaceOccurrencesOfString:v withString:@"#version 300 es" options:0 range:NSMakeRange(0, s.length)];
    Context *c = C();
    if (c) @synchronized (c->group) { if (external.count) c->group->shaders[@(shader)] = external; else [c->group->shaders removeObjectForKey:@(shader)]; }
    const char *one = s.UTF8String;
    glShaderSource(shader, 1, &one, NULL);
}
static void my_CompileShader(GLuint shader) {
    glCompileShader(shader);
    GLint ok; glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) { char why[600] = ""; glGetShaderInfoLog(shader, sizeof why, NULL, why); k_say("gpu: a shader does not compile: %s", why); }
}
static void my_LinkProgram(GLuint program) {
    Context *c = C();
    if (c) {
        GLuint s[8]; GLsizei n = 0; NSMutableArray *all = [NSMutableArray new];
        glGetAttachedShaders(program, 8, &n, s);
        @synchronized (c->group) {
            for (int i = 0; i < n; i++) [all addObjectsFromArray:c->group->shaders[@(s[i])] ?: @[]];
            if (all.count) c->group->programs[@(program)] = all; else [c->group->programs removeObjectForKey:@(program)];
            c->program = 0, c->samplers = nil;      /* looked up again when it is used */
        }
    }
    glLinkProgram(program);
    GLint ok; glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) { char why[600] = ""; glGetProgramInfoLog(program, sizeof why, NULL, why); k_say("gpu: a program does not link: %s", why); }
}

/* ---- drawing ---- */
static void my_DrawArrays(GLenum m, GLint a, GLsizei n) { settle(); glDrawArrays(m, a, n); }
static void my_DrawElements(GLenum m, GLsizei n, GLenum t, const void *p) { settle(); glDrawElements(m, n, t, p); }
static void my_DrawRangeElements(GLenum m, GLuint a, GLuint b, GLsizei n, GLenum t, const void *p) { settle(); glDrawRangeElements(m, a, b, n, t, p); }
static void my_DrawArraysInstanced(GLenum m, GLint a, GLsizei n, GLsizei i) { settle(); glDrawArraysInstanced(m, a, n, i); }
static void my_DrawElementsInstanced(GLenum m, GLsizei n, GLenum t, const void *p, GLsizei i) { settle(); glDrawElementsInstanced(m, n, t, p, i); }

/* ---- questions ---- */
static NSArray<NSString *> *additions(void) {
    static NSArray *all; static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSMutableArray *a = [NSMutableArray new]; GLint n = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &n);
        for (int i = 0; i < n; i++) {
            NSString *s = @((const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i));
            /* Apple's own ones come with functions that programs of OpenHarmony do not ask for by Apple's names. */
            if (![s hasPrefix:@"GL_APPLE"] || [s isEqual:@"GL_APPLE_texture_format_BGRA8888"]) [a addObject:s];
        }
        for (NSString *s in @[ @"GL_OES_EGL_image", @"GL_OES_EGL_image_external", @"GL_OES_EGL_image_external_essl3", @"GL_EXT_texture_format_BGRA8888" ]) if (![a containsObject:s]) [a addObject:s];
        all = a;
    });
    return all;
}
static const GLubyte *my_GetString(GLenum what) {
    static const char *list; 
    switch (what) {
    case GL_VERSION: return (const GLubyte *)"OpenGL ES 3.0 Harbor";
    case GL_SHADING_LANGUAGE_VERSION: return (const GLubyte *)"OpenGL ES GLSL ES 3.00";
    case GL_EXTENSIONS: if (!list) list = strdup([additions() componentsJoinedByString:@" "].UTF8String); return (const GLubyte *)list;
    }
    return glGetString(what);
}
static const GLubyte *my_GetStringi(GLenum what, GLuint i) {
    if (what != GL_EXTENSIONS) return glGetStringi(what, i);
    static const char **list; static dispatch_once_t once;
    dispatch_once(&once, ^{ NSArray *a = additions(); const char **l = calloc(a.count + 1, sizeof *l); for (NSUInteger k = 0; k < a.count; k++) l[k] = strdup([a[k] UTF8String]); list = l; });
    return i < additions().count ? (const GLubyte *)list[i] : NULL;
}
static void my_GetIntegerv(GLenum what, GLint *v) {
    Context *c = C();
    switch (what) {
    case GL_NUM_EXTENSIONS: *v = (GLint)additions().count; return;
    case GL_MAJOR_VERSION: *v = 3; return;
    case GL_MINOR_VERSION: *v = 0; return;
    case EXTERNAL_BOUND: *v = c ? (GLint)c->external[c->unit] : 0; return;
    case GL_TEXTURE_BINDING_2D: *v = c ? (GLint)c->plain[c->unit] : 0; return;
    }
    glGetIntegerv(what, v);
    if ((what == GL_FRAMEBUFFER_BINDING || what == GL_READ_FRAMEBUFFER_BINDING) && S() && (GLuint)*v == S()->fbo) *v = 0;
}
static void none(void) { }
static const GLvoid *const mine[][2] = {
#define MY(n) { "gl" #n, my_##n }
    MY(BindFramebuffer), MY(DrawBuffers), MY(ReadBuffer), MY(InvalidateFramebuffer), MY(InvalidateSubFramebuffer), { "glDiscardFramebufferEXT", my_InvalidateFramebuffer }, MY(GetFramebufferAttachmentParameteriv),
    MY(ActiveTexture), MY(BindTexture), MY(TexParameteri), MY(TexParameteriv), MY(TexParameterf), MY(TexParameterfv), MY(GetTexParameteriv), MY(GenerateMipmap), MY(TexImage2D), MY(TexSubImage2D), MY(TexStorage2D),
    { "glTexStorage2DEXT", my_TexStorage2D }, MY(CopyTexSubImage2D), MY(FramebufferTexture2D), MY(DeleteTextures), { "glEGLImageTargetTexture2DOES", my_ImageTexture }, MY(ShaderSource), MY(CompileShader), MY(LinkProgram), MY(UseProgram),
    MY(DrawArrays), MY(DrawElements), MY(DrawRangeElements), MY(DrawArraysInstanced), MY(DrawElementsInstanced), { "glDrawArraysInstancedEXT", my_DrawArraysInstanced }, { "glDrawElementsInstancedEXT", my_DrawElementsInstanced },
    MY(GetString), MY(GetStringi), MY(GetIntegerv), { "glInsertEventMarkerEXT", none }, { "glPushGroupMarkerEXT", none }, { "glPopGroupMarkerEXT", none }, { "glLabelObjectEXT", none },
    { "glBindVertexArrayOES", glBindVertexArray }, { "glDeleteVertexArraysOES", glDeleteVertexArrays }, { "glGenVertexArraysOES", glGenVertexArrays }, { "glIsVertexArrayOES", glIsVertexArray },
    { "glTexStorage3DEXT", glTexStorage3D }, { "glMapBufferRangeEXT", glMapBufferRange }, { "glFlushMappedBufferRangeEXT", glFlushMappedBufferRange }, { "glVertexAttribDivisorEXT", glVertexAttribDivisor },
};
static void find_functions(void) {
    for (size_t i = 0; i < LEN(names); i++) {
        for (size_t j = 0; j < LEN(mine); j++) if (!strcmp(mine[j][0], names[i].name)) functions[i] = (void *)mine[j][1];
        if (!functions[i]) functions[i] = dlsym(RTLD_DEFAULT, names[i].name);
    }
}

/* ---- showing a surface: a rectangle over a window's buffer, turned over, since OpenGL counts lines from below ---- */
static GLuint shader(GLenum kind, const char *text) { GLuint s = glCreateShader(kind); glShaderSource(s, 1, &text, NULL); glCompileShader(s); return s; }
static void make_copier(Context *c) {
    c->copier = glCreateProgram();
    glAttachShader(c->copier, shader(GL_VERTEX_SHADER, "#version 300 es\nout highp vec2 p; void main() { vec2 v = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2.0; p = vec2(v.x, 1.0 - v.y); gl_Position = vec4(v * 2.0 - 1.0, 0, 1); }"));
    glAttachShader(c->copier, shader(GL_FRAGMENT_SHADER, "#version 300 es\nprecision highp float; in highp vec2 p; uniform sampler2D t; uniform bool swap; out vec4 o; void main() { o = texture(t, p); if (swap) o = o.bgra; }"));
    glLinkProgram(c->copier);
    c->copier_swap = glGetUniformLocation(c->copier, "swap");
    glGenVertexArrays(1, &c->copier_vao);
}
static Image *image_of(int fd, int w, int h, int stride, bool swapped) {
    k_file *f = k_fd(fd);
    IOSurfaceRef s = f && f->ops == &k_shm_ops ? k_shm_surface(f) : NULL;
    if (!s) { if (f) { k_say("gpu: a buffer that the GPU cannot see: %s", f->ops->name); k_put(f); } return nil; }
    Image *i = [Image new];
    i->surface = (IOSurfaceRef)CFRetain(s), i->held = f, i->w = w, i->h = h, i->swapped = swapped;
    return i;
}
/* What a program has set, while something of ours is drawn in between. */
typedef struct { GLint draw, read, program, vao, view[4], tex, sampler; GLboolean on[6], mask[4]; } kept;
static const GLenum caps[6] = { GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_RASTERIZER_DISCARD };
static void put_aside(kept *k) {
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &k->draw), glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &k->read), glGetIntegerv(GL_CURRENT_PROGRAM, &k->program), glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &k->vao);
    glGetIntegerv(GL_VIEWPORT, k->view), glGetBooleanv(GL_COLOR_WRITEMASK, k->mask);
    for (int n = 0; n < 6; n++) { k->on[n] = glIsEnabled(caps[n]); if (k->on[n]) glDisable(caps[n]); }
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &k->tex), glGetIntegerv(GL_SAMPLER_BINDING, &k->sampler);
    if (k->sampler) glBindSampler(0, 0);
}
static void put_back(const kept *k) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)k->draw), glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)k->read);
    glBindTexture(GL_TEXTURE_2D, (GLuint)k->tex), glUseProgram((GLuint)k->program), glBindVertexArray((GLuint)k->vao);
    if (k->sampler) glBindSampler(0, (GLuint)k->sampler);
    glActiveTexture(GL_TEXTURE0 + (GLenum)C()->unit);
    glViewport(k->view[0], k->view[1], k->view[2], k->view[3]), glColorMask(k->mask[0], k->mask[1], k->mask[2], k->mask[3]);
    for (int n = 0; n < 6; n++) if (k->on[n]) glEnable(caps[n]);
}

/* ---- pictures of cameras and videos ---- */
/* Their buffers hold the brightness of all points first and the colours after that, which a program's shader cannot read. So such a texture is an
 * ordinary one of ours, painted from the buffer whenever it is bound: the buffer is another picture by then. The buffer is looked at as the four
 * bytes a point that it was made with. */
static const char paint_text[] = "#version 300 es\nprecision highp float; precision highp int; uniform highp sampler2D t; uniform ivec4 how; uniform ivec2 size; out vec4 o;"
    "float at(int b) { vec4 v = texelFetch(t, ivec2((b % how.x) >> 2, b / how.x), 0); b &= 3; return b == 0 ? v.b : b == 1 ? v.g : b == 2 ? v.r : v.a; }"      /* how: bytes in a line, colours in turns or apart, red first, which kind of colours */
    "void main() { ivec2 p = min(ivec2(gl_FragCoord.xy), size - 1); int all = how.x * size.y; ivec2 h = p / 2; float a, b;"
    "if (how.y == 0) { int c = all + h.y * how.x + h.x * 2; a = at(c), b = at(c + 1); } else { int c = all + h.y * (how.x / 2) + h.x; a = at(c), b = at(c + (how.x / 2) * ((size.y + 1) / 2)); }"
    "float y = (at(p.y * how.x + p.x) * 255.0 - 16.0) / 219.0, u = ((how.z == 1 ? b : a) * 255.0 - 128.0) / 224.0, v = ((how.z == 1 ? a : b) * 255.0 - 128.0) / 224.0;"
    "vec3 c = how.w == 1 ? vec3(y + 1.5748 * v, y - 0.1873 * u - 0.4681 * v, y + 1.8556 * u) : vec3(y + 1.402 * v, y - 0.3441 * u - 0.7141 * v, y + 1.772 * u); o = vec4(clamp(c, 0.0, 1.0), 1); }";
static bool paint(Context *c, Image *i, GLuint t) {
    kept k; put_aside(&k);
    if (!c->copier) make_copier(c);
    if (!c->painter) {
        c->painter = glCreateProgram();
        glAttachShader(c->painter, shader(GL_VERTEX_SHADER, "#version 300 es\nvoid main() { gl_Position = vec4(vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0, 0, 1); }"));
        glAttachShader(c->painter, shader(GL_FRAGMENT_SHADER, paint_text));
        glLinkProgram(c->painter);
        GLint ok; glGetProgramiv(c->painter, GL_LINK_STATUS, &ok);
        if (!ok) { char why[600] = ""; glGetProgramInfoLog(c->painter, sizeof why, NULL, why); k_say("gpu: the painter of video does not link: %s", why); }
        c->painter_how = glGetUniformLocation(c->painter, "how"), c->painter_size = glGetUniformLocation(c->painter, "size");
    }
    Image *raw = [Image new];
    raw->surface = (IOSurfaceRef)CFRetain(i->surface), raw->w = (int)IOSurfaceGetWidth(i->surface), raw->h = (int)IOSurfaceGetHeight(i->surface);
    GLuint from, f;
    glGenTextures(1, &from), glBindTexture(GL_TEXTURE_2D, from);
    bool ok = texture_from(c, raw);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &f), glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    ok = ok && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        glViewport(0, 0, i->w, i->h), glColorMask(1, 1, 1, 1);
        glUseProgram(c->painter), glBindVertexArray(c->copier_vao);
        glUniform4i(c->painter_how, (GLint)IOSurfaceGetBytesPerRow(i->surface), i->video >= 26, i->video & 1, i->h >= 720 || i->w >= 1280), glUniform2i(c->painter_size, i->w, i->h);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDeleteFramebuffers(1, &f), glDeleteTextures(1, &from);
    put_back(&k);
    static _Atomic int told;
    if (!ok && atomic_fetch_add(&told, 1) < 20) k_say("gpu: a picture of a camera or video, %dx%d, cannot be painted: %#x", i->w, i->h, glGetError());
    return ok;
}

static int64_t show_surface(Surface *s, Image *i) {
    Context *c = C();
    if (!c || !s || !i) return -L_EINVAL;
    surface_fbo();
    kept k; put_aside(&k);
    if (!c->copier) make_copier(c);
    GLuint t, f;
    glGenTextures(1, &t), glBindTexture(GL_TEXTURE_2D, t);
    bool ok = texture_from(c, i);
    glGenFramebuffers(1, &f), glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    if (ok && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        glViewport(0, 0, i->w, i->h), glColorMask(1, 1, 1, 1);
        glUseProgram(c->copier), glBindVertexArray(c->copier_vao), glUniform1i(c->copier_swap, i->swapped);
        glBindTexture(GL_TEXTURE_2D, s->color);
        glDrawArrays(GL_TRIANGLES, 0, 3);
#if TARGET_OS_SIMULATOR
        GLint pack; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
        uint8_t *all = malloc((size_t)i->w * (size_t)i->h * 4), *to = IOSurfaceGetBaseAddress(i->surface); size_t row = IOSurfaceGetBytesPerRow(i->surface);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0), glReadPixels(0, 0, i->w, i->h, GL_RGBA, GL_UNSIGNED_BYTE, all), glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
        for (int y = 0; y < i->h; y++) for (int x = 0; x < i->w; x++) { const uint8_t *p = all + ((size_t)y * (size_t)i->w + (size_t)x) * 4; uint8_t *o = to + (size_t)y * row + x * 4; o[0] = p[2], o[1] = p[1], o[2] = p[0], o[3] = p[3]; }
        free(all);
#endif
    } else { ok = false; k_say("gpu: cannot draw into a buffer of %dx%d: %#x", i->w, i->h, glGetError()); }
    glDeleteFramebuffers(1, &f), glDeleteTextures(1, &t);
    put_back(&k);
    GLenum wrong; static _Atomic int told;
    while ((wrong = glGetError())) if (atomic_fetch_add(&told, 1) < 200) k_say("gpu: error %#x since the last picture of %dx%d", wrong, i->w, i->h);
    uint64_t from = k_now();
    glFinish();                             /* whoever gets the buffer next is told that it is ready (display.c) */
    k_drawn(from, k_now());
    if (k_now() - from > 100000000) k_say("gpu: a picture of %dx%d took %llu ms", i->w, i->h, (unsigned long long)(k_now() - from) / 1000000);
    return ok ? 0 : -L_EINVAL;
}

static void drop_surface(Surface *s) {
    Context *c = C();
    if (!s || !c || c->group != s->group) return;           /* its share group will take them along */
    if (s->fbo && s->made == c) glDeleteFramebuffers(1, &s->fbo);
    if (s->color) glDeleteTextures(1, &s->color);
    if (s->depth) glDeleteRenderbuffers(1, &s->depth);
}

/* ---- calls ---- */
void k_gpu_call(void *fn, const uint64_t *x, const void *q, const void *more, uint64_t bytes, void *sp) __asm__("_k_gpu_call");
typedef uint64_t (*caller)(void *, const uint64_t *, const void *, const void *, uint64_t, void *);

static int64_t other(uint64_t n, const uint64_t *a) {
    @autoreleasepool {
        switch (n) {
        case GPU_CONTEXT: {
            Context *from = a[0] ? thing(a[0], Context.class) : nil, *c = [Context new];
            c->gl = from ? [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3 sharegroup:from->gl.sharegroup] : [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
            if (!c->gl) { k_say("gpu: no context"); return -L_ENOMEM; }
            c->group = from ? from->group : [Group new], c->owner = PROC->pid;
            return keep(c);
        }
        case GPU_CONTEXT_END: case GPU_IMAGE_END: drop_thing(a[0]); return 0;
        case GPU_SURFACE: {
            Surface *s = [Surface new];
            s->w = (int)a[0], s->h = (int)a[1], s->bits = (int)a[2], s->owner = PROC->pid;
            return keep(s);
        }
        case GPU_SURFACE_END: drop_surface(drop_thing(a[0])); return 0;
        case GPU_CURRENT: {
            Context *c = a[0] ? thing(a[0], Context.class) : nil; Surface *s = a[1] ? thing(a[1], Surface.class) : nil;
            if ((a[0] && !c) || (a[1] && !s)) return -L_EINVAL;
            Surface *old = S(); bool was = false, was_read = false;
            if (c && c == C()) {
                GLint f; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &f); was = !f || (old && (GLuint)f == old->fbo);
                glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &f); was_read = !f || (old && (GLuint)f == old->fbo);
            } else if (C()) glFlush();
            if (![EAGLContext setCurrentContext:c ? c->gl : nil]) return -L_EINVAL;
            bool first = c != C();
            set_current(c, s), k_self()->pinned = c != nil;
            k_grade(c != nil);      /* who draws goes before a hundred services */
            if (c && s) {
                GLuint f = surface_fbo();
                if (first) {                                /* whatever stood for its old surface */
                    GLint b; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &b);
                    was = !b || !glIsFramebuffer((GLuint)b) || (old && (GLuint)b == old->fbo); was_read = was;
                    static const GLint zero[4]; GLint v[4]; glGetIntegerv(GL_VIEWPORT, v);
                    if (!memcmp(v, zero, 16)) glViewport(0, 0, s->w, s->h), glScissor(0, 0, s->w, s->h);
                }
                if (was) glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f);
                if (was_read) glBindFramebuffer(GL_READ_FRAMEBUFFER, f);
            }
            return 0;
        }
        case GPU_SHOW: return show_surface(thing(a[0], Surface.class), image_of((int)a[1], (int)a[2], (int)a[3], (int)a[4], a[5]));
        case GPU_IMAGE: { Image *i = image_of((int)a[0], (int)a[1], (int)a[2], (int)a[3], a[4]); if (i && a[5] >= 24 && a[5] <= 27) i->video = (int)a[5]; return i ? keep(i) : -L_EINVAL; }
        case GPU_FENCE: if (C()) glFlush(); return -1;
        }
        return -L_ENOSYS;
    }
}
static uint64_t gpu(k_thread *t, uint64_t nr) {
    if (nr >= GPU_CONTEXT) return (uint64_t)other(nr, t->r.x);
    size_t i = nr - GPU_GL;
    if (i >= LEN(names)) return (uint64_t)-L_ENOSYS;
    if (!functions[i]) { k_missing(names[i].name, 0, 0); return 0; }
    if (!C()) return 0;
    /* Linux gives each argument on the stack 8 bytes, Apple as many as it has. */
    const char *s = names[i].stack; uint32_t more[16]; size_t n = 0; const uint64_t *from = (const uint64_t *)(t->r.sp + 16);
    for (; *s; s++, from++) {
        if (*s == '8') { n += n & 1; memcpy(more + n, from, 8), n += 2; } else more[n++] = (uint32_t)*from;
    }
    uint64_t from_when = k_now(), r;
    @autoreleasepool { r = ((caller)k_gpu_call)(functions[i], t->r.x, t->r.q, more, n * 4, NULL); }
    if (k_now() - from_when > 100000000) k_say("gpu: %s took %llu ms in %s", names[i].name, (unsigned long long)(k_now() - from_when) / 1000000, t->proc->comm);
    return r;
}
int64_t k_gpu(k_thread *t, uint64_t nr) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{ find_functions(); });
    enum { SIZE = 1 << 20 };                                /* Apple's library needs more than a thread of a program has */
    static pthread_key_t key; static dispatch_once_t key_once;
    dispatch_once(&key_once, ^{ pthread_key_create(&key, free); });
    if (!stack) { stack = valloc(SIZE); pthread_setspecific(key, stack); }
    const uint64_t x[8] = { (uint64_t)t, nr };
    return (int64_t)((caller)k_gpu_call)(gpu, x, NULL, NULL, 0, stack + SIZE);
}
void k_gpu_thread_gone(void) { if (current_c || current_s) { @autoreleasepool { glFlush(), [EAGLContext setCurrentContext:nil], set_current(nil, nil); } k_grade(0); } }
/* A program has ended: what it did not give back. */
void k_gpu_gone(int pid) {
    pthread_mutex_lock(&things_m);
    for (NSNumber *n in things.allKeys) {
        id x = things[n];
        if (([x isKindOfClass:Context.class] && ((Context *)x)->owner == pid) || ([x isKindOfClass:Surface.class] && ((Surface *)x)->owner == pid)) [things removeObjectForKey:n];
    }
    pthread_mutex_unlock(&things_m);
}
#endif
