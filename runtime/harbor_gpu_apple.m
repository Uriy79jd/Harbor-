/* The iPhone's side of the graphics driver: Apple's OpenGL ES, drawing into the layer of the app's one view. */
#import <TargetConditionals.h>
#if TARGET_OS_IPHONE
#define GLES_SILENCE_DEPRECATION
#import <OpenGLES/EAGL.h>
#import <OpenGLES/ES3/gl.h>
#import <QuartzCore/QuartzCore.h>
#import <CoreVideo/CoreVideo.h>
#import <CoreVideo/CVOpenGLESTextureCache.h>
#include <os/lock.h>
#include "harbor_internal.h"

#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif

static CAEAGLLayer *screen;

void hb_set_screen(void *layer)
{
    screen = (__bridge CAEAGLLayer *)layer;
}

bool hb_gl_ready(void) { return screen != nil; }

void *hb_gl_context(void *share)
{
    EAGLContext *with = (__bridge EAGLContext *)share;
    EAGLContext *c = with ? [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3 sharegroup:with.sharegroup] : [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    return c ? (void *)CFBridgingRetain(c) : NULL;
}

bool hb_gl_current(void *c) { return [EAGLContext setCurrentContext:(__bridge EAGLContext *)c]; }
bool hb_gl_screen(void *c) { return [(__bridge EAGLContext *)c renderbufferStorage:GL_RENDERBUFFER fromDrawable:screen]; }
void hb_gl_drop(void *c) { CFBridgingRelease(c); }

void hb_gl_show(void *c, int w, int h)
{
    (void)w; (void)h;
    [(__bridge EAGLContext *)c presentRenderbuffer:GL_RENDERBUFFER];
}

/* ---- the camera: its pictures are used where they lie, without a copy ---- */

static os_unfair_lock camera_lock = OS_UNFAIR_LOCK_INIT;
static CVPixelBufferRef newest;
static CVOpenGLESTextureCacheRef cache;
static CVOpenGLESTextureRef in_use, before_that;
static void *cache_of;

void hb_camera_frame(void *pixels)
{
    os_unfair_lock_lock(&camera_lock);
    CVPixelBufferRef old = newest;
    newest = pixels ? CVPixelBufferRetain((CVPixelBufferRef)pixels) : NULL;
    os_unfair_lock_unlock(&camera_lock);
    if (old) CVPixelBufferRelease(old);
}

int64_t hb_gl_camera(void *context, int32_t *size)
{
    static CVPixelBufferRef shown;                      /* only to compare: is it another one? */
    static int32_t shown_w, shown_h;
    os_unfair_lock_lock(&camera_lock);
    CVPixelBufferRef b = newest ? CVPixelBufferRetain(newest) : NULL;
    os_unfair_lock_unlock(&camera_lock);
    if (cache && cache_of != context) {
        if (in_use) CFRelease(in_use);
        if (before_that) CFRelease(before_that);
        in_use = before_that = NULL;
        CFRelease(cache);
        cache = NULL;
        shown = NULL;
    }
    if (!b) {
        if (in_use) { CFRelease(in_use); in_use = NULL; }
        if (before_that) { CFRelease(before_that); before_that = NULL; }
        shown = NULL;
        return 0;
    }
    if (!cache) {
        if (CVOpenGLESTextureCacheCreate(NULL, NULL, (__bridge EAGLContext *)context, NULL, &cache)) { CVPixelBufferRelease(b); return 0; }
        cache_of = context;
    }
    if (b != shown || !in_use) {
        CVOpenGLESTextureRef t = NULL;
        size_t w = CVPixelBufferGetWidth(b), h = CVPixelBufferGetHeight(b);
        GLint was = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &was);
        if (!CVOpenGLESTextureCacheCreateTextureFromImage(NULL, cache, b, NULL, GL_TEXTURE_2D, GL_RGBA, (GLsizei)w, (GLsizei)h, GL_BGRA, GL_UNSIGNED_BYTE, 0, &t) && t) {
            glBindTexture(GL_TEXTURE_2D, CVOpenGLESTextureGetName(t));
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            if (before_that) CFRelease(before_that);    /* the graphics processor may still be reading the last one */
            before_that = in_use;
            in_use = t;
            shown = b;
            shown_w = (int32_t)w;
            shown_h = (int32_t)h;
            CVOpenGLESTextureCacheFlush(cache, 0);
        }
        glBindTexture(GL_TEXTURE_2D, (GLuint)was);
    }
    CVPixelBufferRelease(b);
    if (!in_use) return 0;
    size[0] = shown_w;
    size[1] = shown_h;
    return CVOpenGLESTextureGetName(in_use);
}
#endif
