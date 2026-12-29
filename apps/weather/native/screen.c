/* Puts the sky on the screen: an XComponent of the weather app gives a window, a thread of its own draws on it. ArkTS gets four functions with it:
 * show(VALUES, SECONDS) glides to other values (sky.h) within that time, at once if 0; ledge(TOP, LEFT, RIGHT, CALM) follows the scrolling;
 * run(YES) lets it stand still while nobody looks; about() tells how it goes, for the report. */
#include "sky.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* What is used of OpenHarmony's own interface for native code (napi/native_api.h, ace/xcomponent, native_vsync). */
typedef struct napi_env__ *napi_env; typedef struct napi_value__ *napi_value; typedef struct napi_callback_info__ *napi_callback_info; typedef int napi_status;
typedef napi_value (*napi_callback)(napi_env, napi_callback_info);
typedef struct { const char *utf8name; napi_value name; napi_callback method, getter, setter; napi_value value; int attributes; void *data; } napi_property_descriptor;
typedef struct { int version; unsigned flags; const char *file; napi_value (*start)(napi_env, napi_value); const char *name; void *priv; void *reserved[4]; } napi_module;
extern void napi_module_register(napi_module *);
extern napi_status napi_define_properties(napi_env, napi_value, size_t, const napi_property_descriptor *), napi_get_cb_info(napi_env, napi_callback_info, size_t *, napi_value *, napi_value *, void **),
    napi_get_value_double(napi_env, napi_value, double *), napi_get_value_bool(napi_env, napi_value, bool *), napi_get_element(napi_env, napi_value, uint32_t, napi_value *),
    napi_get_named_property(napi_env, napi_value, const char *, napi_value *), napi_unwrap(napi_env, napi_value, void **), napi_create_string_utf8(napi_env, const char *, size_t, napi_value *);
typedef struct OH_NativeXComponent OH_NativeXComponent;
typedef struct { void (*made)(OH_NativeXComponent *, void *), (*changed)(OH_NativeXComponent *, void *), (*gone)(OH_NativeXComponent *, void *), (*touched)(OH_NativeXComponent *, void *); } OH_NativeXComponent_Callback;
extern int32_t OH_NativeXComponent_RegisterCallback(OH_NativeXComponent *, OH_NativeXComponent_Callback *), OH_NativeXComponent_GetXComponentSize(OH_NativeXComponent *, const void *, uint64_t *, uint64_t *);
typedef struct OH_NativeVSync OH_NativeVSync;
extern OH_NativeVSync *OH_NativeVSync_Create(const char *, unsigned);
extern int OH_NativeVSync_RequestFrame(OH_NativeVSync *, void (*)(long long, void *), void *);
extern int OH_LOG_Print(int type, int level, unsigned domain, const char *tag, const char *form, ...);
#define SAY(...) OH_LOG_Print(0, 4, 0x3200, "HarborSky", __VA_ARGS__)

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
static pthread_t painter;
static void *window; static int width, height;                              /* the window to draw on; NULL: none */
static bool painting, stop, runs = true, tick, set_once;
static float from[SKY_VALUES], to[SKY_VALUES] = { [SKY_SUN] = 0.5f, [SKY_LEDGE] = -1 }, edge[4] = { -1, 0, 1, 0 };
static double since, within; static char state[700] = "not started"; static int pictures;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void at_vsync(long long when, void *x) { pthread_mutex_lock(&m), tick = true, pthread_cond_broadcast(&c), pthread_mutex_unlock(&m); }
/* with m held: the values of this moment */
static void moment(float *v, double t) {
    float k = within > 0 ? (float)((t - since) / within) : 1; k = k < 0 ? 0 : k > 1 ? 1 : k; k = k * k * (3 - 2 * k);
    for (int i = 0; i < SKY_VALUES; i++) v[i] = from[i] + (to[i] - from[i]) * k;
}
static const char *open_window(void *w, EGLDisplay *d, EGLSurface *s, EGLContext *x) {
    EGLConfig f; EGLint n = 0; const EGLint want[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE }, three[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    *d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(*d, NULL, NULL)) return "no EGL";
    if (!eglChooseConfig(*d, want, &f, 1, &n) || !n) return "no EGL configuration";
    if (!(*s = eglCreateWindowSurface(*d, f, (EGLNativeWindowType)w, NULL))) return "no EGL surface";
    if (!(*x = eglCreateContext(*d, f, EGL_NO_CONTEXT, three))) return "no EGL context";
    return eglMakeCurrent(*d, *s, *s, *x) ? NULL : "EGL does not take the window";
}
static void *paint(void *w) {
    EGLDisplay d = EGL_NO_DISPLAY; EGLSurface s = EGL_NO_SURFACE; EGLContext x = EGL_NO_CONTEXT; static OH_NativeVSync *beat;
    const char *wrong = open_window(w, &d, &s, &x); bool ready = !wrong && !(wrong = sky_start());
    if (wrong) SAY("%{public}s, EGL error %{public}x", wrong, eglGetError());
    if (!beat) beat = OH_NativeVSync_Create("HarborSky", 9);
    pthread_mutex_lock(&m);
    snprintf(state, sizeof state, "%s", wrong ? wrong : "draws");
    double t0 = now(), last = 0;
    while (!stop && ready) {
        if (!runs) { pthread_cond_wait(&c, &m); continue; }
        float v[SKY_VALUES]; double t = now(); moment(v, t);
        v[SKY_LEDGE] = edge[0], v[SKY_LEFT] = edge[1], v[SKY_RIGHT] = edge[2], v[SKY_CALM] = edge[3];
        /* what falls needs every picture the screen shows; clouds and stars move slowly and are content with 30 a second */
        bool quick = v[SKY_RAIN] > 0.01f || v[SKY_SNOW] > 0.01f || v[SKY_THUNDER] > 0.01f || t - since < within;
        if (quick || t - last > 0.030) {
            int wide = width, high = height; last = t;
            pthread_mutex_unlock(&m);
            sky_draw(wide, high, t - t0 + 20, v);
            bool shown = eglSwapBuffers(d, s);
            pthread_mutex_lock(&m);
            if (!shown) { snprintf(state, sizeof state, "a picture was not taken, EGL error %x", eglGetError()); break; }
            if (++pictures == 1) SAY("the first picture, %{public}d x %{public}d, after %{public}d ms", wide, high, (int)((now() - t0) * 1000));
        }
        tick = false; pthread_mutex_unlock(&m);
        bool asked = beat && !OH_NativeVSync_RequestFrame(beat, at_vsync, NULL);
        pthread_mutex_lock(&m);
        struct timespec until; clock_gettime(CLOCK_REALTIME, &until); until.tv_nsec += asked ? 100000000 : 16000000; if (until.tv_nsec >= 1000000000) until.tv_nsec -= 1000000000, until.tv_sec++;
        while (!tick && !stop && !pthread_cond_timedwait(&c, &m, &until)) { }
    }
    pthread_mutex_unlock(&m);
    if (ready) sky_end();
    if (d) { eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); if (x) eglDestroyContext(d, x); if (s) eglDestroySurface(d, s); }
    return NULL;
}
static void halt(void) {
    pthread_mutex_lock(&m); bool was = painting; stop = true, painting = false; pthread_cond_broadcast(&c); pthread_mutex_unlock(&m);
    if (was) pthread_join(painter, NULL);
}
static void size_of(OH_NativeXComponent *x, void *w) { uint64_t a = 0, b = 0; OH_NativeXComponent_GetXComponentSize(x, w, &a, &b); pthread_mutex_lock(&m), width = (int)a, height = (int)b, pthread_mutex_unlock(&m); }
static void made(OH_NativeXComponent *x, void *w) {
    halt(), size_of(x, w), window = w, stop = false;
    pthread_attr_t a; pthread_attr_init(&a), pthread_attr_setstacksize(&a, 1 << 20);
    painting = !pthread_create(&painter, &a, paint, w); pthread_attr_destroy(&a);
}
static void changed(OH_NativeXComponent *x, void *w) { size_of(x, w); }
static void gone(OH_NativeXComponent *x, void *w) { halt(), window = NULL; }
static void touched(OH_NativeXComponent *x, void *w) { }

static size_t arguments(napi_env e, napi_callback_info i, napi_value *a, size_t n) { napi_get_cb_info(e, i, &n, a, NULL, NULL); return n; }
static napi_value show(napi_env e, napi_callback_info i) {
    napi_value a[2], one; double v, secs = 0; float next[SKY_VALUES] = { 0 };
    if (arguments(e, i, a, 2) < 2 || napi_get_value_double(e, a[1], &secs)) return NULL;
    for (uint32_t k = 0; k <= SKY_MOON; k++) { if (napi_get_element(e, a[0], k, &one) || napi_get_value_double(e, one, &v) || !isfinite(v)) return NULL; next[k] = (float)v; }
    pthread_mutex_lock(&m);
    double t = now(); float at[SKY_VALUES]; moment(at, t);
    memcpy(from, set_once ? at : next, sizeof from), memcpy(to, next, sizeof to), since = t, within = set_once ? secs : 0, set_once = true;
    pthread_cond_broadcast(&c), pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value ledge(napi_env e, napi_callback_info i) {
    napi_value a[4]; double v[4];
    if (arguments(e, i, a, 4) < 4) return NULL;
    for (int k = 0; k < 4; k++) if (napi_get_value_double(e, a[k], &v[k]) || !isfinite(v[k])) return NULL;
    pthread_mutex_lock(&m); for (int k = 0; k < 4; k++) edge[k] = (float)v[k]; pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value run(napi_env e, napi_callback_info i) {
    napi_value a[1]; bool yes = true;
    if (arguments(e, i, a, 1) == 1 && !napi_get_value_bool(e, a[0], &yes)) pthread_mutex_lock(&m), runs = yes, pthread_cond_broadcast(&c), pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value about(napi_env e, napi_callback_info i) {
    char b[800]; napi_value r = NULL;
    pthread_mutex_lock(&m); int n = snprintf(b, sizeof b, "%s, %d x %d, %d pictures", state, width, height, pictures); pthread_mutex_unlock(&m);
    napi_create_string_utf8(e, b, (size_t)n, &r);
    return r;
}
static napi_value begin(napi_env e, napi_value exports) {
    static const napi_property_descriptor all[] = { { "show", 0, show }, { "ledge", 0, ledge }, { "run", 0, run }, { "about", 0, about } };
    napi_define_properties(e, exports, 4, all);
    napi_value v; OH_NativeXComponent *x = NULL; static OH_NativeXComponent_Callback calls = { made, changed, gone, touched };
    if (!napi_get_named_property(e, exports, "__NATIVE_XCOMPONENT_OBJ__", &v) && !napi_unwrap(e, v, (void **)&x) && x) OH_NativeXComponent_RegisterCallback(x, &calls);
    return exports;
}
__attribute__((constructor)) static void enter(void) { static napi_module it = { 1, 0, NULL, begin, "weathersky", NULL, { 0 } }; napi_module_register(&it); }
