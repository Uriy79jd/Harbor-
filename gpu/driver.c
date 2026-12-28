/* libEGL for programs of OpenHarmony: windows of the system on one side, the kernel's few calls on the other. The stock system's own libEGL (which
 * programs link) loads this one as the driver of the device, in place of Mesa. */
#include "gpu.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* of libsurface.z.so */
typedef struct { int32_t fd, width, stride, height, size, format; uint64_t usage; void *address; } buffer_handle;       /* how it begins */
struct region { void *rects; int32_t n; };
enum { SET_GEOMETRY, GET_GEOMETRY, GET_FORMAT, SET_FORMAT };
int32_t NativeWindowRequestBuffer(void *window, void **buffer, int *fence);
int32_t NativeWindowFlushBuffer(void *window, void *buffer, int fence, struct region r);
int32_t NativeWindowCancelBuffer(void *window, void *buffer);
int32_t NativeWindowHandleOpt(void *window, int code, ...);
buffer_handle *GetBufferHandleFromNative(void *buffer);
int32_t NativeObjectReference(void *);
int32_t NativeObjectUnreference(void *);

static int64_t gpu(long n, ...) {
    __builtin_va_list v; __builtin_va_start(v, n);
    register long x0 __asm__("x0") = __builtin_va_arg(v, long);
    register long x1 __asm__("x1") = __builtin_va_arg(v, long);
    register long x2 __asm__("x2") = __builtin_va_arg(v, long);
    register long x3 __asm__("x3") = __builtin_va_arg(v, long);
    register long x4 __asm__("x4") = __builtin_va_arg(v, long);
    register long x5 __asm__("x5") = __builtin_va_arg(v, long);
    register long x8 __asm__("x8") = n;
    __builtin_va_end(v);
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory", "cc");
    return x0;
}
#define GPU(n, a, b, c, d, e, f) gpu(n, (long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))

/* ---- what there is ---- */
typedef struct { int id, red, green, blue, alpha, depth, stencil; } config;
static const config configs[] = { { 1, 8, 8, 8, 8, 0, 0 }, { 2, 8, 8, 8, 8, 24, 8 }, { 3, 8, 8, 8, 0, 0, 0 }, { 4, 8, 8, 8, 0, 24, 8 } };
enum { CONFIGS = sizeof configs / sizeof *configs };
typedef struct { int id; const config *c; EGLint version; } context;
typedef struct { int id, w, h, interval; const config *c; void *window, *buffer; EGLint kind, stride, format, fd; } surface;
typedef struct { context *c; surface *s; EGLint error; } state;
static pthread_key_t key;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void make_key(void) { pthread_key_create(&key, free); }
static state *me(void) {
    pthread_once(&once, make_key);
    state *s = pthread_getspecific(key);
    if (!s) { s = calloc(1, sizeof *s); s->error = EGL_SUCCESS; pthread_setspecific(key, s); }
    return s;
}
static long fail(EGLint e) { me()->error = e; return 0; }
#define DISPLAY ((EGLDisplay)(intptr_t)1)

EGLAPI EGLint EGLAPIENTRY eglGetError(void) { state *s = me(); EGLint e = s->error; s->error = EGL_SUCCESS; return e; }
EGLAPI EGLDisplay EGLAPIENTRY eglGetDisplay(EGLNativeDisplayType d) { return DISPLAY; }
EGLAPI EGLDisplay EGLAPIENTRY eglGetPlatformDisplay(EGLenum p, void *d, const EGLAttrib *a) { return DISPLAY; }
EGLAPI EGLDisplay EGLAPIENTRY eglGetPlatformDisplayEXT(EGLenum p, void *d, const EGLint *a) { return DISPLAY; }
EGLAPI EGLBoolean EGLAPIENTRY eglInitialize(EGLDisplay d, EGLint *major, EGLint *minor) { if (major) *major = 1; if (minor) *minor = 5; return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglTerminate(EGLDisplay d) { return EGL_TRUE; }
EGLAPI const char *EGLAPIENTRY eglQueryString(EGLDisplay d, EGLint n) {
    switch (n) {
    case EGL_VENDOR: return "Harbor";
    case EGL_VERSION: return "1.5 Harbor";
    case EGL_CLIENT_APIS: return "OpenGL_ES";
    case EGL_EXTENSIONS: return "EGL_KHR_image EGL_KHR_image_base EGL_KHR_gl_texture_2D_image EGL_KHR_fence_sync EGL_KHR_wait_sync EGL_ANDROID_native_fence_sync EGL_KHR_surfaceless_context "
                                "EGL_KHR_no_config_context EGL_KHR_create_context EGL_KHR_gl_colorspace EGL_KHR_swap_buffers_with_damage EGL_KHR_partial_update EGL_EXT_buffer_age EGL_ANDROID_presentation_time";
    }
    return (const char *)fail(EGL_BAD_PARAMETER);
}
EGLAPI EGLBoolean EGLAPIENTRY eglBindAPI(EGLenum api) { return api == EGL_OPENGL_ES_API ? EGL_TRUE : (EGLBoolean)fail(EGL_BAD_PARAMETER); }
EGLAPI EGLenum EGLAPIENTRY eglQueryAPI(void) { return EGL_OPENGL_ES_API; }

static EGLint value(const config *c, EGLint what, int *known) {
    *known = 1;
    switch (what) {
    case EGL_CONFIG_ID: return c->id;
    case EGL_RED_SIZE: return c->red;
    case EGL_GREEN_SIZE: return c->green;
    case EGL_BLUE_SIZE: return c->blue;
    case EGL_ALPHA_SIZE: return c->alpha;
    case EGL_BUFFER_SIZE: return 24 + c->alpha;
    case EGL_DEPTH_SIZE: return c->depth;
    case EGL_STENCIL_SIZE: return c->stencil;
    case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: return EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT;
    case EGL_SURFACE_TYPE: return EGL_WINDOW_BIT | EGL_PBUFFER_BIT | EGL_SWAP_BEHAVIOR_PRESERVED_BIT;
    case EGL_COLOR_BUFFER_TYPE: return EGL_RGB_BUFFER;
    case EGL_CONFIG_CAVEAT: case EGL_TRANSPARENT_TYPE: return EGL_NONE;
    case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: return 8192;
    case EGL_MAX_PBUFFER_PIXELS: return 8192 * 8192;
    case EGL_MIN_SWAP_INTERVAL: return 0;
    case EGL_MAX_SWAP_INTERVAL: return 1;
    case EGL_NATIVE_VISUAL_ID: return 12;                   /* red first, 8 bits each */
    case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA: case EGL_NATIVE_RENDERABLE: case EGL_LEVEL: case EGL_LUMINANCE_SIZE: case EGL_ALPHA_MASK_SIZE: case EGL_NATIVE_VISUAL_TYPE:
    case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS: case EGL_TRANSPARENT_RED_VALUE: case EGL_TRANSPARENT_GREEN_VALUE: case EGL_TRANSPARENT_BLUE_VALUE: return 0;
    }
    *known = 0;
    return 0;
}
EGLAPI EGLBoolean EGLAPIENTRY eglGetConfigAttrib(EGLDisplay d, EGLConfig c, EGLint what, EGLint *v) {
    int known; EGLint r = value((const config *)c, what, &known);
    if (!known) return (EGLBoolean)fail(EGL_BAD_ATTRIBUTE);
    *v = r;
    return EGL_TRUE;
}
EGLAPI EGLBoolean EGLAPIENTRY eglChooseConfig(EGLDisplay d, const EGLint *a, EGLConfig *out, EGLint room, EGLint *n) {
    int found = 0;
    if (!n) return (EGLBoolean)fail(EGL_BAD_PARAMETER);
    for (int i = 0; i < CONFIGS; i++) {
        int good = 1;
        for (const EGLint *p = a; p && *p != EGL_NONE && good; p += 2) {
            int known; EGLint have = value(&configs[i], p[0], &known), want = p[1];
            if (want == EGL_DONT_CARE || !known) continue;
            switch (p[0]) {
            case EGL_RENDERABLE_TYPE: case EGL_SURFACE_TYPE: case EGL_CONFORMANT: want &= ~(EGL_OPENGL_ES_BIT | EGL_PIXMAP_BIT); good = (have & want) == want; break;
            case EGL_CONFIG_ID: case EGL_CONFIG_CAVEAT: case EGL_COLOR_BUFFER_TYPE: case EGL_TRANSPARENT_TYPE: case EGL_LEVEL: good = have == want; break;
            case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS: break;
            case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: case EGL_MAX_PBUFFER_PIXELS: case EGL_NATIVE_VISUAL_ID: break;
            default: good = have >= want;
            }
        }
        if (good) { if (out && found < room) out[found] = (EGLConfig)&configs[i]; found++; }
    }
    *n = out && found > room ? room : found;
    return EGL_TRUE;
}
EGLAPI EGLBoolean EGLAPIENTRY eglGetConfigs(EGLDisplay d, EGLConfig *out, EGLint room, EGLint *n) { return eglChooseConfig(d, NULL, out, room, n); }

/* ---- contexts ---- */
EGLAPI EGLContext EGLAPIENTRY eglCreateContext(EGLDisplay d, EGLConfig c, EGLContext share, const EGLint *a) {
    EGLint version = 2;
    for (; a && *a != EGL_NONE; a += 2) if (a[0] == EGL_CONTEXT_MAJOR_VERSION) version = a[1];
    int64_t id = GPU(GPU_CONTEXT, share ? ((context *)share)->id : 0, 0, 0, 0, 0, 0);
    if (id <= 0) return (EGLContext)fail(EGL_BAD_ALLOC);
    context *x = calloc(1, sizeof *x);
    x->id = (int)id, x->c = c ? (const config *)c : configs, x->version = version;
    return x;
}
EGLAPI EGLBoolean EGLAPIENTRY eglDestroyContext(EGLDisplay d, EGLContext c) {
    if (!c) return (EGLBoolean)fail(EGL_BAD_CONTEXT);
    if (me()->c == c) me()->c = NULL;
    GPU(GPU_CONTEXT_END, ((context *)c)->id, 0, 0, 0, 0, 0);
    free(c);
    return EGL_TRUE;
}
EGLAPI EGLBoolean EGLAPIENTRY eglQueryContext(EGLDisplay d, EGLContext c, EGLint what, EGLint *v) {
    const context *x = c;
    switch (what) {
    case EGL_CONFIG_ID: *v = x->c->id; return EGL_TRUE;
    case EGL_CONTEXT_CLIENT_TYPE: *v = EGL_OPENGL_ES_API; return EGL_TRUE;
    case EGL_CONTEXT_CLIENT_VERSION: *v = x->version; return EGL_TRUE;
    case EGL_RENDER_BUFFER: *v = EGL_BACK_BUFFER; return EGL_TRUE;
    }
    return (EGLBoolean)fail(EGL_BAD_ATTRIBUTE);
}

/* ---- surfaces: drawn on something of the kernel's, and copied to a window's buffer when they are shown ---- */
static EGLBoolean resize(surface *s, int w, int h) {
    if (s->id && s->w == w && s->h == h) return EGL_TRUE;
    int64_t id = GPU(GPU_SURFACE, w, h, (s->c->depth ? 1 : 0) | (s->c->stencil ? 2 : 0), 0, 0, 0);
    if (id <= 0) return EGL_FALSE;
    if (s->id) GPU(GPU_SURFACE_END, s->id, 0, 0, 0, 0, 0);
    s->id = (int)id, s->w = w, s->h = h;
    state *m = me();
    if (m->s == s && m->c) GPU(GPU_CURRENT, m->c->id, s->id, 0, 0, 0, 0);
    return EGL_TRUE;
}
/* The buffer that is drawn for next tells how large the window is now. */
static EGLBoolean next_buffer(surface *s) {
    int fence = -1;
    if (s->buffer) return EGL_TRUE;
    if (NativeWindowRequestBuffer(s->window, &s->buffer, &fence) || !s->buffer) { s->buffer = NULL; return EGL_FALSE; }
    if (fence >= 0) close(fence);                           /* what has been shown before is not being read any more when we copy, much later */
    buffer_handle *h = GetBufferHandleFromNative(s->buffer);
    return h && resize(s, h->width, h->height);
}
static surface *new_surface(EGLConfig c, EGLint kind) { surface *s = calloc(1, sizeof *s); s->c = c ? (const config *)c : configs, s->kind = kind, s->interval = 1; return s; }
EGLAPI EGLSurface EGLAPIENTRY eglCreateWindowSurface(EGLDisplay d, EGLConfig c, EGLNativeWindowType w, const EGLint *a) {
    if (!w) return (EGLSurface)fail(EGL_BAD_NATIVE_WINDOW);
    surface *s = new_surface(c, EGL_WINDOW_BIT);
    s->window = (void *)w;
    int32_t height = 0, width = 0;
    NativeObjectReference(s->window);
    NativeWindowHandleOpt(s->window, GET_GEOMETRY, &height, &width);
    if (!resize(s, width > 0 ? width : 1, height > 0 ? height : 1)) { NativeObjectUnreference(s->window); free(s); return (EGLSurface)fail(EGL_BAD_ALLOC); }
    return s;
}
EGLAPI EGLSurface EGLAPIENTRY eglCreatePlatformWindowSurface(EGLDisplay d, EGLConfig c, void *w, const EGLAttrib *a) { return eglCreateWindowSurface(d, c, (EGLNativeWindowType)w, NULL); }
EGLAPI EGLSurface EGLAPIENTRY eglCreatePbufferSurface(EGLDisplay d, EGLConfig c, const EGLint *a) {
    int w = 1, h = 1;
    for (; a && *a != EGL_NONE; a += 2) if (a[0] == EGL_WIDTH) w = a[1]; else if (a[0] == EGL_HEIGHT) h = a[1];
    surface *s = new_surface(c, EGL_PBUFFER_BIT);
    if (!resize(s, w > 0 ? w : 1, h > 0 ? h : 1)) { free(s); return (EGLSurface)fail(EGL_BAD_ALLOC); }
    return s;
}
EGLAPI EGLSurface EGLAPIENTRY eglCreatePixmapSurface(EGLDisplay d, EGLConfig c, EGLNativePixmapType p, const EGLint *a) { return (EGLSurface)fail(EGL_BAD_NATIVE_PIXMAP); }
EGLAPI EGLSurface EGLAPIENTRY eglCreatePlatformPixmapSurface(EGLDisplay d, EGLConfig c, void *p, const EGLAttrib *a) { return (EGLSurface)fail(EGL_BAD_NATIVE_PIXMAP); }
EGLAPI EGLSurface EGLAPIENTRY eglCreatePbufferFromClientBuffer(EGLDisplay d, EGLenum t, EGLClientBuffer b, EGLConfig c, const EGLint *a) { return (EGLSurface)fail(EGL_BAD_PARAMETER); }
EGLAPI EGLBoolean EGLAPIENTRY eglDestroySurface(EGLDisplay d, EGLSurface e) {
    surface *s = e;
    if (!s) return (EGLBoolean)fail(EGL_BAD_SURFACE);
    if (me()->s == s) me()->s = NULL;
    if (s->buffer) NativeWindowCancelBuffer(s->window, s->buffer);
    if (s->window) NativeObjectUnreference(s->window);
    GPU(GPU_SURFACE_END, s->id, 0, 0, 0, 0, 0);
    free(s);
    return EGL_TRUE;
}
EGLAPI EGLBoolean EGLAPIENTRY eglQuerySurface(EGLDisplay d, EGLSurface e, EGLint what, EGLint *v) {
    surface *s = e;
    if (!s) return (EGLBoolean)fail(EGL_BAD_SURFACE);
    switch (what) {
    case EGL_WIDTH: *v = s->w; break;
    case EGL_HEIGHT: *v = s->h; break;
    case EGL_CONFIG_ID: *v = s->c->id; break;
    case EGL_SWAP_BEHAVIOR: *v = EGL_BUFFER_PRESERVED; break;
    case EGL_BUFFER_AGE_EXT: *v = 1; break;                 /* what we draw on stays as it is */
    case EGL_RENDER_BUFFER: *v = EGL_BACK_BUFFER; break;
    case EGL_LARGEST_PBUFFER: *v = 0; break;
    default: { int known; EGLint r = value(s->c, what, &known); if (!known) return (EGLBoolean)fail(EGL_BAD_ATTRIBUTE); *v = r; }
    }
    return EGL_TRUE;
}
EGLAPI EGLBoolean EGLAPIENTRY eglSurfaceAttrib(EGLDisplay d, EGLSurface s, EGLint a, EGLint v) { return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglSwapInterval(EGLDisplay d, EGLint i) { surface *s = me()->s; if (s) s->interval = i; return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglBindTexImage(EGLDisplay d, EGLSurface s, EGLint b) { return (EGLBoolean)fail(EGL_BAD_MATCH); }
EGLAPI EGLBoolean EGLAPIENTRY eglReleaseTexImage(EGLDisplay d, EGLSurface s, EGLint b) { return (EGLBoolean)fail(EGL_BAD_MATCH); }
EGLAPI EGLBoolean EGLAPIENTRY eglCopyBuffers(EGLDisplay d, EGLSurface s, EGLNativePixmapType p) { return (EGLBoolean)fail(EGL_BAD_NATIVE_PIXMAP); }
EGLAPI EGLBoolean EGLAPIENTRY eglSetDamageRegionKHR(EGLDisplay d, EGLSurface s, EGLint *r, EGLint n) { return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglPresentationTimeANDROID(EGLDisplay d, EGLSurface s, EGLnsecsANDROID t) { return EGL_TRUE; }

EGLAPI EGLBoolean EGLAPIENTRY eglSwapBuffersWithDamageKHR(EGLDisplay d, EGLSurface e, const EGLint *rects, EGLint n) {
    surface *s = e;
    if (!s) return (EGLBoolean)fail(EGL_BAD_SURFACE);
    if (!s->window) return EGL_TRUE;
    int fence = -1;
    if (!s->buffer && (NativeWindowRequestBuffer(s->window, &s->buffer, &fence) || !s->buffer)) { s->buffer = NULL; return (EGLBoolean)fail(EGL_BAD_NATIVE_WINDOW); }
    if (fence >= 0) close(fence);
    buffer_handle *h = GetBufferHandleFromNative(s->buffer);
    int64_t r = h ? GPU(GPU_SHOW, s->id, h->fd, h->width, h->height, h->stride, h->format == 11 || h->format == 12) : -1;
    if (r < 0) { NativeWindowCancelBuffer(s->window, s->buffer); s->buffer = NULL; return (EGLBoolean)fail(EGL_BAD_ALLOC); }
    void *b = s->buffer;
    s->buffer = NULL;
    /* EGL counts from the bottom, the system from the top. */
    struct { int32_t x, y; uint32_t w, h; } dirty[16];
    struct region all = { NULL, 0 };
    if (rects && n > 0 && n <= 16) {
        for (int i = 0; i < n; i++) dirty[i].x = rects[4 * i], dirty[i].y = h->height - rects[4 * i + 1] - rects[4 * i + 3], dirty[i].w = (uint32_t)rects[4 * i + 2], dirty[i].h = (uint32_t)rects[4 * i + 3];
        all.rects = dirty, all.n = n;
    }
    if (NativeWindowFlushBuffer(s->window, b, (int)GPU(GPU_FENCE, 0, 0, 0, 0, 0, 0), all)) return (EGLBoolean)fail(EGL_BAD_NATIVE_WINDOW);
    int32_t height = 0, width = 0;
    NativeWindowHandleOpt(s->window, GET_GEOMETRY, &height, &width);
    if (width > 0 && height > 0) resize(s, width, height);
    return EGL_TRUE;
}
EGLAPI EGLBoolean EGLAPIENTRY eglSwapBuffersWithDamageEXT(EGLDisplay d, EGLSurface s, const EGLint *r, EGLint n) { return eglSwapBuffersWithDamageKHR(d, s, r, n); }
EGLAPI EGLBoolean EGLAPIENTRY eglSwapBuffers(EGLDisplay d, EGLSurface s) { return eglSwapBuffersWithDamageKHR(d, s, NULL, 0); }

EGLAPI EGLBoolean EGLAPIENTRY eglMakeCurrent(EGLDisplay d, EGLSurface draw, EGLSurface read, EGLContext c) {
    state *m = me();
    context *x = c; surface *s = draw;
    if (!x && s) return (EGLBoolean)fail(EGL_BAD_MATCH);
    if (GPU(GPU_CURRENT, x ? x->id : 0, s ? s->id : 0, 0, 0, 0, 0) < 0) return (EGLBoolean)fail(EGL_BAD_CONTEXT);
    m->c = x, m->s = s;
    (void)next_buffer;
    return EGL_TRUE;
}
EGLAPI EGLContext EGLAPIENTRY eglGetCurrentContext(void) { return me()->c; }
EGLAPI EGLSurface EGLAPIENTRY eglGetCurrentSurface(EGLint which) { return me()->s; }
EGLAPI EGLDisplay EGLAPIENTRY eglGetCurrentDisplay(void) { return me()->c ? DISPLAY : EGL_NO_DISPLAY; }
EGLAPI EGLBoolean EGLAPIENTRY eglReleaseThread(void) { return eglMakeCurrent(DISPLAY, NULL, NULL, NULL); }

/* ---- images: a buffer of the system as a texture ---- */
EGLAPI EGLImageKHR EGLAPIENTRY eglCreateImageKHR(EGLDisplay d, EGLContext c, EGLenum target, EGLClientBuffer b, const EGLint *a) {
    int fd = -1, w = 0, h = 0, stride = 0, swapped = 1;
    if (target == 0x34E1) {                                 /* EGL_NATIVE_BUFFER_OHOS */
        buffer_handle *x = GetBufferHandleFromNative((void *)b);
        if (!x) return (EGLImageKHR)fail(EGL_BAD_PARAMETER);
        fd = x->fd, w = x->width, h = x->height, stride = x->stride, swapped = x->format == 11 || x->format == 12;
    } else if (target == EGL_LINUX_DMA_BUF_EXT) {
        for (; a && *a != EGL_NONE; a += 2) switch (a[0]) {
        case EGL_WIDTH: w = a[1]; break;
        case EGL_HEIGHT: h = a[1]; break;
        case EGL_DMA_BUF_PLANE0_FD_EXT: fd = a[1]; break;
        case EGL_DMA_BUF_PLANE0_PITCH_EXT: stride = a[1]; break;
        case EGL_LINUX_DRM_FOURCC_EXT: swapped = (a[1] & 0xFF) != 'A' && (a[1] & 0xFF) != 'X'; break;
        }
    } else return (EGLImageKHR)fail(EGL_BAD_PARAMETER);
    int64_t id = GPU(GPU_IMAGE, fd, w, h, stride, swapped, 0);
    return id > 0 ? (EGLImageKHR)(intptr_t)id : (EGLImageKHR)fail(EGL_BAD_ALLOC);
}
EGLAPI EGLBoolean EGLAPIENTRY eglDestroyImageKHR(EGLDisplay d, EGLImageKHR i) { GPU(GPU_IMAGE_END, i, 0, 0, 0, 0, 0); return EGL_TRUE; }
EGLAPI EGLImage EGLAPIENTRY eglCreateImage(EGLDisplay d, EGLContext c, EGLenum t, EGLClientBuffer b, const EGLAttrib *a) {
    EGLint v[64]; int n = 0;
    for (; a && *a != EGL_NONE && n < 62; a += 2) v[n++] = (EGLint)a[0], v[n++] = (EGLint)a[1];
    v[n] = EGL_NONE;
    return eglCreateImageKHR(d, c, t, b, v);
}
EGLAPI EGLBoolean EGLAPIENTRY eglDestroyImage(EGLDisplay d, EGLImage i) { return eglDestroyImageKHR(d, i); }

/* ---- fences ---- */
void *glFenceSync(unsigned, unsigned);
void glDeleteSync(void *);
unsigned glClientWaitSync(void *, unsigned, uint64_t);
void glFlush(void);
void glFinish(void);
typedef struct { void *gl; EGLenum type; int fd; } fence;
EGLAPI EGLSyncKHR EGLAPIENTRY eglCreateSyncKHR(EGLDisplay d, EGLenum type, const EGLint *a) {
    fence *f = calloc(1, sizeof *f);
    f->type = type, f->fd = -1;
    if (type == EGL_SYNC_NATIVE_FENCE_ANDROID) {
        for (; a && *a != EGL_NONE; a += 2) if (a[0] == EGL_SYNC_NATIVE_FENCE_FD_ANDROID) f->fd = a[1];
        if (f->fd < 0) f->fd = (int)GPU(GPU_FENCE, 0, 0, 0, 0, 0, 0);
    } else if (me()->c) { f->gl = glFenceSync(0x9117, 0); glFlush(); }
    return f;
}
EGLAPI EGLSync EGLAPIENTRY eglCreateSync(EGLDisplay d, EGLenum type, const EGLAttrib *a) {
    EGLint v[3] = { a && a[0] != EGL_NONE ? (EGLint)a[0] : EGL_NONE, a && a[0] != EGL_NONE ? (EGLint)a[1] : 0, EGL_NONE };
    return eglCreateSyncKHR(d, type, v);
}
EGLAPI EGLBoolean EGLAPIENTRY eglDestroySyncKHR(EGLDisplay d, EGLSyncKHR s) { fence *f = s; if (f->gl && me()->c) glDeleteSync(f->gl); if (f->fd >= 0) close(f->fd); free(f); return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglDestroySync(EGLDisplay d, EGLSync s) { return eglDestroySyncKHR(d, s); }
EGLAPI EGLint EGLAPIENTRY eglClientWaitSyncKHR(EGLDisplay d, EGLSyncKHR s, EGLint flags, EGLTimeKHR t) {
    fence *f = s;
    if (!f->gl || !me()->c) return EGL_CONDITION_SATISFIED;
    unsigned r = glClientWaitSync(f->gl, 1, t);
    return r == 0x911B ? EGL_TIMEOUT_EXPIRED : EGL_CONDITION_SATISFIED;
}
EGLAPI EGLint EGLAPIENTRY eglClientWaitSync(EGLDisplay d, EGLSync s, EGLint flags, EGLTime t) { return eglClientWaitSyncKHR(d, s, flags, t); }
EGLAPI EGLint EGLAPIENTRY eglWaitSyncKHR(EGLDisplay d, EGLSyncKHR s, EGLint flags) { return EGL_TRUE; }      /* everything goes to the GPU in one line */
EGLAPI EGLBoolean EGLAPIENTRY eglWaitSync(EGLDisplay d, EGLSync s, EGLint flags) { return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglSignalSyncKHR(EGLDisplay d, EGLSyncKHR s, EGLenum m) { return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglGetSyncAttribKHR(EGLDisplay d, EGLSyncKHR s, EGLint what, EGLint *v) {
    fence *f = s;
    if (what == EGL_SYNC_TYPE_KHR) *v = (EGLint)f->type;
    else if (what == EGL_SYNC_STATUS_KHR) *v = eglClientWaitSyncKHR(d, s, 0, 0) == EGL_CONDITION_SATISFIED ? EGL_SIGNALED : EGL_UNSIGNALED;
    else if (what == EGL_SYNC_CONDITION_KHR) *v = EGL_SYNC_PRIOR_COMMANDS_COMPLETE;
    else return (EGLBoolean)fail(EGL_BAD_ATTRIBUTE);
    return EGL_TRUE;
}
EGLAPI EGLBoolean EGLAPIENTRY eglGetSyncAttrib(EGLDisplay d, EGLSync s, EGLint what, EGLAttrib *v) { EGLint x = 0; EGLBoolean r = eglGetSyncAttribKHR(d, s, what, &x); if (r) *v = x; return r; }
EGLAPI EGLint EGLAPIENTRY eglDupNativeFenceFDANDROID(EGLDisplay d, EGLSyncKHR s) { fence *f = s; return f->fd >= 0 ? dup(f->fd) : (int)GPU(GPU_FENCE, 0, 0, 0, 0, 0, 0); }
EGLAPI EGLBoolean EGLAPIENTRY eglWaitClient(void) { if (me()->c) glFinish(); return EGL_TRUE; }
EGLAPI EGLBoolean EGLAPIENTRY eglWaitGL(void) { return eglWaitClient(); }
EGLAPI EGLBoolean EGLAPIENTRY eglWaitNative(EGLint e) { return EGL_TRUE; }

EGLAPI __eglMustCastToProperFunctionPointerType EGLAPIENTRY eglGetProcAddress(const char *name) {
    static void *egl, *gl;
    if (!egl) { Dl_info i; if (dladdr((void *)eglGetProcAddress, &i)) egl = dlopen(i.dli_fname, RTLD_NOW); }
    if (!gl) gl = dlopen("libGLESv2.so.2", RTLD_NOW);
    void *p = !strncmp(name, "egl", 3) ? egl ? dlsym(egl, name) : NULL : gl ? dlsym(gl, name) : NULL;
    return (__eglMustCastToProperFunctionPointerType)p;
}
