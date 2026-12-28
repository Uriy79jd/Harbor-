/* EGL for OpenHarmony on an iPhone: libEGL_impl.so. OpenHarmony's own libEGL.so loads this. There is one display, the phone's; a surface as
 * large as it is the screen, and swapping it shows what was drawn. */
#include "gpu.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int64_t id; EGLint version; } context;
typedef struct { EGLint w, h; } surface;
static const int the_display, the_config;
#define DISPLAY ((EGLDisplay)&the_display)
#define CONFIG ((EGLConfig)&the_config)
static int64_t screen;                                  /* width << 32 | height, once it is open */

/* What each thread is using. */
typedef struct { EGLint error; EGLContext context; EGLSurface draw, read; } using;
static pthread_key_t key;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void make_key(void) { pthread_key_create(&key, free); }
static using *mine(void)
{
    static using spare = { .error = EGL_BAD_ALLOC };
    pthread_once(&once, make_key);
    using *u = pthread_getspecific(key);
    if (!u && (u = calloc(1, sizeof *u))) { u->error = EGL_SUCCESS; pthread_setspecific(key, u); }
    return u ? u : &spare;
}
#define now (*mine())
#define FAIL(e, r) do { now.error = e; return r; } while (0)
#define OK(r) do { now.error = EGL_SUCCESS; return r; } while (0)

DRIVER EGLint eglGetError(void) { EGLint e = now.error; now.error = EGL_SUCCESS; return e; }
DRIVER EGLDisplay eglGetDisplay(EGLNativeDisplayType id) { (void)id; return DISPLAY; }
DRIVER EGLDisplay eglGetPlatformDisplay(EGLenum p, void *id, const EGLAttrib *a) { (void)p; (void)id; (void)a; return DISPLAY; }
DRIVER EGLBoolean eglInitialize(EGLDisplay d, EGLint *major, EGLint *minor)
{
    if (d != DISPLAY) FAIL(EGL_BAD_DISPLAY, EGL_FALSE);
    if (!screen) screen = gpu(GPU_OPEN, 0);
    if (screen <= 0) { screen = 0; FAIL(EGL_NOT_INITIALIZED, EGL_FALSE); }
    if (major) *major = 1;
    if (minor) *minor = 5;
    OK(EGL_TRUE);
}
DRIVER EGLBoolean eglTerminate(EGLDisplay d) { (void)d; OK(EGL_TRUE); }
DRIVER const char *eglQueryString(EGLDisplay d, EGLint name)
{
    (void)d;
    now.error = EGL_SUCCESS;
    switch (name) {
    case EGL_VENDOR: return "Harbor";
    case EGL_VERSION: return "1.5 Harbor";
    case EGL_CLIENT_APIS: return "OpenGL_ES";
    case EGL_EXTENSIONS: return d ? "EGL_KHR_surfaceless_context EGL_KHR_create_context" : "EGL_EXT_client_extensions";
    }
    FAIL(EGL_BAD_PARAMETER, 0);
}

static EGLint attribute(EGLint name, EGLBoolean *known)
{
    *known = EGL_TRUE;
    switch (name) {
    case EGL_BUFFER_SIZE: return 32;
    case EGL_RED_SIZE: case EGL_GREEN_SIZE: case EGL_BLUE_SIZE: case EGL_ALPHA_SIZE: return 8;
    case EGL_CONFIG_ID: return 1;
    case EGL_SURFACE_TYPE: return EGL_WINDOW_BIT | EGL_PBUFFER_BIT;
    case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: return EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT;
    case EGL_COLOR_BUFFER_TYPE: return EGL_RGB_BUFFER;
    case EGL_CONFIG_CAVEAT: case EGL_TRANSPARENT_TYPE: return EGL_NONE;
    case EGL_MAX_SWAP_INTERVAL: return 1;
    case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: return 8192;
    case EGL_MAX_PBUFFER_PIXELS: return 8192 * 8192;
    case EGL_NATIVE_VISUAL_ID: return 12;               /* RGBA_8888 in OpenHarmony's numbers */
    case EGL_DEPTH_SIZE: case EGL_STENCIL_SIZE: case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS: case EGL_LEVEL: case EGL_LUMINANCE_SIZE:
    case EGL_ALPHA_MASK_SIZE: case EGL_MIN_SWAP_INTERVAL: case EGL_NATIVE_RENDERABLE: case EGL_NATIVE_VISUAL_TYPE:
    case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA: case EGL_TRANSPARENT_RED_VALUE: case EGL_TRANSPARENT_GREEN_VALUE: case EGL_TRANSPARENT_BLUE_VALUE: return 0;
    }
    *known = EGL_FALSE;
    return 0;
}
DRIVER EGLBoolean eglGetConfigs(EGLDisplay d, EGLConfig *c, EGLint size, EGLint *n)
{
    (void)d;
    if (!n) FAIL(EGL_BAD_PARAMETER, EGL_FALSE);
    if (c && size > 0) c[0] = CONFIG;
    *n = c && size <= 0 ? 0 : 1;
    OK(EGL_TRUE);
}
DRIVER EGLBoolean eglChooseConfig(EGLDisplay d, const EGLint *want, EGLConfig *c, EGLint size, EGLint *n)
{
    for (; want && *want != EGL_NONE; want += 2) {
        EGLBoolean known;
        EGLint have = attribute(want[0], &known), w = want[1];
        if (!known || w == EGL_DONT_CARE) continue;
        bool bad = false;
        switch (want[0]) {
        case EGL_SURFACE_TYPE: case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: bad = (have & w) != w; break;
        case EGL_COLOR_BUFFER_TYPE: case EGL_CONFIG_ID: case EGL_NATIVE_VISUAL_TYPE: bad = have != w; break;
        case EGL_RED_SIZE: case EGL_GREEN_SIZE: case EGL_BLUE_SIZE: case EGL_ALPHA_SIZE: case EGL_BUFFER_SIZE: case EGL_DEPTH_SIZE:
        case EGL_STENCIL_SIZE: case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS: bad = have < w; break;
        }
        if (bad) { if (n) *n = 0; OK(EGL_TRUE); }
    }
    return eglGetConfigs(d, c, size, n);
}
DRIVER EGLBoolean eglGetConfigAttrib(EGLDisplay d, EGLConfig c, EGLint name, EGLint *v)
{
    (void)d; (void)c;
    EGLBoolean known;
    EGLint r = attribute(name, &known);
    if (!known) FAIL(EGL_BAD_ATTRIBUTE, EGL_FALSE);
    if (v) *v = r;
    OK(EGL_TRUE);
}

static EGLSurface surface_new(EGLint w, EGLint h)
{
    surface *s = malloc(sizeof *s);
    if (!s) FAIL(EGL_BAD_ALLOC, EGL_NO_SURFACE);
    s->w = w;
    s->h = h;
    OK(s);
}
DRIVER EGLSurface eglCreatePbufferSurface(EGLDisplay d, EGLConfig c, const EGLint *a)
{
    (void)d; (void)c;
    EGLint w = 0, h = 0;
    for (; a && *a != EGL_NONE; a += 2) { if (a[0] == EGL_WIDTH) w = a[1]; if (a[0] == EGL_HEIGHT) h = a[1]; }
    return surface_new(w, h);
}
DRIVER EGLSurface eglCreateWindowSurface(EGLDisplay d, EGLConfig c, EGLNativeWindowType win, const EGLint *a)
{
    (void)d; (void)c; (void)win; (void)a;
    return surface_new((EGLint)(screen >> 32), (EGLint)screen);
}
DRIVER EGLSurface eglCreatePlatformWindowSurface(EGLDisplay d, EGLConfig c, void *win, const EGLAttrib *a) { (void)a; return eglCreateWindowSurface(d, c, (EGLNativeWindowType)win, 0); }
DRIVER EGLSurface eglCreatePlatformPixmapSurface(EGLDisplay d, EGLConfig c, void *p, const EGLAttrib *a) { (void)d; (void)c; (void)p; (void)a; FAIL(EGL_BAD_NATIVE_PIXMAP, EGL_NO_SURFACE); }
DRIVER EGLSurface eglCreatePixmapSurface(EGLDisplay d, EGLConfig c, EGLNativePixmapType p, const EGLint *a) { (void)d; (void)c; (void)p; (void)a; FAIL(EGL_BAD_NATIVE_PIXMAP, EGL_NO_SURFACE); }
DRIVER EGLSurface eglCreatePbufferFromClientBuffer(EGLDisplay d, EGLenum t, EGLClientBuffer b, EGLConfig c, const EGLint *a) { (void)d; (void)t; (void)b; (void)c; (void)a; FAIL(EGL_BAD_PARAMETER, EGL_NO_SURFACE); }
DRIVER EGLBoolean eglDestroySurface(EGLDisplay d, EGLSurface s) { (void)d; if (s != now.draw && s != now.read) free(s); OK(EGL_TRUE); }
DRIVER EGLBoolean eglQuerySurface(EGLDisplay d, EGLSurface s, EGLint name, EGLint *v)
{
    (void)d;
    if (!s) FAIL(EGL_BAD_SURFACE, EGL_FALSE);
    EGLint r = 0;
    switch (name) {
    case EGL_WIDTH: r = ((surface *)s)->w; break;
    case EGL_HEIGHT: r = ((surface *)s)->h; break;
    case EGL_CONFIG_ID: r = 1; break;
    case EGL_RENDER_BUFFER: r = EGL_BACK_BUFFER; break;
    case EGL_SWAP_BEHAVIOR: r = EGL_BUFFER_DESTROYED; break;
    }
    if (v) *v = r;
    OK(EGL_TRUE);
}
DRIVER EGLBoolean eglSurfaceAttrib(EGLDisplay d, EGLSurface s, EGLint n, EGLint v) { (void)d; (void)s; (void)n; (void)v; OK(EGL_TRUE); }

DRIVER EGLContext eglCreateContext(EGLDisplay d, EGLConfig cfg, EGLContext share, const EGLint *a)
{
    (void)d; (void)cfg;
    EGLint version = 1;
    for (; a && *a != EGL_NONE; a += 2) if (a[0] == EGL_CONTEXT_MAJOR_VERSION) version = a[1];
    if (version < 2 || version > 3) FAIL(EGL_BAD_MATCH, EGL_NO_CONTEXT);
    context *c = malloc(sizeof *c);
    if (!c) FAIL(EGL_BAD_ALLOC, EGL_NO_CONTEXT);
    c->version = version;
    c->id = gpu(GPU_CONTEXT, (const uint64_t[]){ share ? (uint64_t)((context *)share)->id : 0 });
    if (c->id <= 0) { free(c); FAIL(EGL_BAD_ALLOC, EGL_NO_CONTEXT); }
    OK(c);
}
DRIVER EGLBoolean eglDestroyContext(EGLDisplay d, EGLContext c)
{
    (void)d;
    if (!c) FAIL(EGL_BAD_CONTEXT, EGL_FALSE);
    if (c != now.context) { gpu(GPU_DROP, (const uint64_t[]){ (uint64_t)((context *)c)->id }); free(c); }
    OK(EGL_TRUE);
}
DRIVER EGLBoolean eglMakeCurrent(EGLDisplay d, EGLSurface draw, EGLSurface read, EGLContext c)
{
    (void)d;
    surface *s = draw;
    if (gpu(GPU_CURRENT, (const uint64_t[]){ c ? (uint64_t)((context *)c)->id : 0, s ? (uint64_t)s->w : 0, s ? (uint64_t)s->h : 0 }) < 0) FAIL(EGL_BAD_ACCESS, EGL_FALSE);
    now.context = c;
    now.draw = draw;
    now.read = read;
    OK(EGL_TRUE);
}
DRIVER EGLBoolean eglQueryContext(EGLDisplay d, EGLContext c, EGLint name, EGLint *v)
{
    (void)d;
    if (!c) FAIL(EGL_BAD_CONTEXT, EGL_FALSE);
    EGLint r = name == EGL_CONFIG_ID ? 1 : name == EGL_CONTEXT_CLIENT_TYPE ? EGL_OPENGL_ES_API : name == EGL_CONTEXT_CLIENT_VERSION ? ((context *)c)->version : EGL_BACK_BUFFER;
    if (v) *v = r;
    OK(EGL_TRUE);
}
DRIVER EGLBoolean eglSwapBuffers(EGLDisplay d, EGLSurface s)
{
    (void)d;
    if (!s || s != now.draw) FAIL(EGL_BAD_SURFACE, EGL_FALSE);
    surface *f = s;
    if (((int64_t)f->w << 32 | f->h) == screen) gpu(GPU_SHOW, 0);
    OK(EGL_TRUE);
}
DRIVER EGLBoolean eglCopyBuffers(EGLDisplay d, EGLSurface s, EGLNativePixmapType p) { (void)d; (void)s; (void)p; FAIL(EGL_BAD_NATIVE_PIXMAP, EGL_FALSE); }
DRIVER EGLDisplay eglGetCurrentDisplay(void) { return now.context ? DISPLAY : EGL_NO_DISPLAY; }
DRIVER EGLContext eglGetCurrentContext(void) { return now.context; }
DRIVER EGLSurface eglGetCurrentSurface(EGLint w) { return w == EGL_READ ? now.read : now.draw; }
DRIVER EGLBoolean eglSwapInterval(EGLDisplay d, EGLint n) { (void)d; (void)n; OK(EGL_TRUE); }
DRIVER EGLBoolean eglBindAPI(EGLenum a) { if (a != EGL_OPENGL_ES_API) FAIL(EGL_BAD_PARAMETER, EGL_FALSE); OK(EGL_TRUE); }
DRIVER EGLenum eglQueryAPI(void) { return EGL_OPENGL_ES_API; }
DRIVER EGLBoolean eglReleaseThread(void) { return eglMakeCurrent(DISPLAY, 0, 0, 0); }
DRIVER EGLBoolean eglBindTexImage(EGLDisplay d, EGLSurface s, EGLint b) { (void)d; (void)s; (void)b; FAIL(EGL_BAD_MATCH, EGL_FALSE); }
DRIVER EGLBoolean eglReleaseTexImage(EGLDisplay d, EGLSurface s, EGLint b) { (void)d; (void)s; (void)b; FAIL(EGL_BAD_MATCH, EGL_FALSE); }

extern void glFinish(void);
DRIVER EGLBoolean eglWaitGL(void) { if (now.context) glFinish(); OK(EGL_TRUE); }
DRIVER EGLBoolean eglWaitClient(void) { return eglWaitGL(); }
DRIVER EGLBoolean eglWaitNative(EGLint e) { (void)e; OK(EGL_TRUE); }
DRIVER __eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) { return (__eglMustCastToProperFunctionPointerType)dlsym(RTLD_DEFAULT, name); }
