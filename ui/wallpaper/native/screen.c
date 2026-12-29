/* Puts a live wallpaper on the screen: index.ts gives the number of a surface (an XComponent's), a thread of its own draws on it, and only as often as
 * something moves. What ArkTS calls:
 *   open(SURFACE), size(W, H), close()     the surface, as text
 *   picture(WHICH, W, H, BYTES, YES)       a picture of the next wallpaper (wall.h); YES: its colours are multiplied by its cover
 *   play(GLASS, LAYERS, BOXES, DISCS, WIND, GRAINS)    the next wallpaper is complete: it takes the place of the one before (about.json has these)
 *   touch(X, Y, DOWN), wake(HOW_MUCH), run(YES)        what happens to it; run(false): nobody looks
 *   about(), pictures()                    how it goes, and how many pictures of this wallpaper have been drawn */
#include "wall.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* What is used of OpenHarmony's own interface for native code (napi/native_api.h, native_window, native_vsync). */
typedef struct napi_env__ *napi_env; typedef struct napi_value__ *napi_value; typedef struct napi_callback_info__ *napi_callback_info; typedef int napi_status;
typedef napi_value (*napi_callback)(napi_env, napi_callback_info);
typedef struct { const char *utf8name; napi_value name; napi_callback method, getter, setter; napi_value value; int attributes; void *data; } napi_property_descriptor;
typedef struct { int version; unsigned flags; const char *file; napi_value (*start)(napi_env, napi_value); const char *name; void *priv; void *reserved[4]; } napi_module;
extern void napi_module_register(napi_module *);
extern napi_status napi_define_properties(napi_env, napi_value, size_t, const napi_property_descriptor *), napi_get_cb_info(napi_env, napi_callback_info, size_t *, napi_value *, napi_value *, void **),
    napi_get_value_double(napi_env, napi_value, double *), napi_get_value_bool(napi_env, napi_value, bool *), napi_get_element(napi_env, napi_value, uint32_t, napi_value *), napi_get_array_length(napi_env, napi_value, uint32_t *),
    napi_get_value_string_utf8(napi_env, napi_value, char *, size_t, size_t *), napi_get_arraybuffer_info(napi_env, napi_value, void **, size_t *), napi_create_string_utf8(napi_env, const char *, size_t, napi_value *), napi_create_double(napi_env, double, napi_value *);
typedef struct NativeWindow OHNativeWindow;
extern int32_t OH_NativeWindow_CreateNativeWindowFromSurfaceId(uint64_t, OHNativeWindow **); extern void OH_NativeWindow_DestroyNativeWindow(OHNativeWindow *);
extern int32_t OH_NativeWindow_NativeWindowHandleOpt(OHNativeWindow *, int, ...);     /* 0: how large its pictures are */
typedef struct OH_NativeVSync OH_NativeVSync;
extern OH_NativeVSync *OH_NativeVSync_Create(const char *, unsigned);
extern int OH_NativeVSync_RequestFrame(OH_NativeVSync *, void (*)(long long, void *), void *);
extern int OH_LOG_Print(int type, int level, unsigned domain, const char *tag, const char *form, ...);
#define SAY(...) OH_LOG_Print(0, 5, 0x3200, "HarborWall", __VA_ARGS__)

typedef struct { int w, h; void *rgba; } picture;
typedef struct { picture of[WALL_PICTURES]; int glass, layers, sources; float boxes[12], discs[9], wind[2], (*grains)[8]; } wallpaper;
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
static pthread_t painter;
static OHNativeWindow *window; static int width, height;
static bool painting, stop, runs = true, tick, fresh;               /* fresh: "shown" has not been given to OpenGL yet */
static wallpaper coming, shown;
static struct { float x, y; int down; } touches[16]; static int touched; static float woken; static bool stirred;
static char state[700] = "not started"; static int drawn; static double busy;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void at_vsync(long long when, void *x) { pthread_mutex_lock(&m), tick = true, pthread_cond_broadcast(&c), pthread_mutex_unlock(&m); }
static void drop(wallpaper *w) { for (int i = 0; i < WALL_PICTURES; i++) free(w->of[i].rgba); free(w->grains), memset(w, 0, sizeof *w); }
static const char *open_window(void *w, EGLDisplay *d, EGLSurface *s, EGLContext *x) {
    EGLConfig f; EGLint n = 0; const EGLint want[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE }, three[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    *d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(*d, NULL, NULL)) return "no EGL";
    if (!eglChooseConfig(*d, want, &f, 1, &n) || !n) return "no EGL configuration";
    if (!(*s = eglCreateWindowSurface(*d, f, (EGLNativeWindowType)w, NULL))) return "no EGL surface";
    if (!(*x = eglCreateContext(*d, f, EGL_NO_CONTEXT, three))) return "no EGL context";
    return eglMakeCurrent(*d, *s, *s, *x) ? NULL : "EGL does not take the window";
}
/* with m held; the pictures stay, in case the window is made anew */
static void take(void) {
    for (int i = 0; i < WALL_PICTURES; i++) { static const unsigned char clear[4]; picture *p = &shown.of[i]; if (p->rgba) wall_picture(i, p->w, p->h, p->rgba, width < 900); else wall_picture(i, 1, 1, clear, 0); }
    if (shown.sources) memcpy(move_sources, shown.grains, sizeof(float) * 8 * (size_t)shown.sources);
    wall_about(shown.glass, shown.layers, shown.boxes, shown.discs), move_start(shown.glass, shown.layers, shown.sources, shown.wind[0], shown.wind[1]);
    fresh = false, drawn = 0, busy = 0;
}
static void *paint(void *w) {
    EGLDisplay d = EGL_NO_DISPLAY; EGLSurface s = EGL_NO_SURFACE; EGLContext x = EGL_NO_CONTEXT; static OH_NativeVSync *beat;
    pthread_mutex_lock(&m);
    while (!stop && (!width || !height)) pthread_cond_wait(&c, &m);     /* its first picture would be 0 x 0 */
    int across = width, down = height; pthread_mutex_unlock(&m);
    if (!across || !down) return NULL;
    OH_NativeWindow_NativeWindowHandleOpt(w, 0, across, down);
    const char *wrong = open_window(w, &d, &s, &x); bool ready = !wrong && !(wrong = wall_start());
    if (wrong) SAY("%{public}s, EGL error %{public}x", wrong, eglGetError());
    if (!beat) beat = OH_NativeVSync_Create("HarborWall", 10);
    pthread_mutex_lock(&m);
    snprintf(state, sizeof state, "%s", wrong ? wrong : "draws");
    double last = now(); int moves = 2, missed = 0;
    while (!stop && ready) {
        if (!runs || (!shown.layers && !fresh) || (!moves && !stirred && !fresh && drawn > 1)) { pthread_cond_wait(&c, &m), last = now() - 0.016; continue; }
        if (fresh) take(), last = now() - 0.016;
        double t = now();
        if (moves == 2 || stirred || t - last > 0.030) {            /* what only drifts is content with 30 pictures a second */
            int wide = width, high = height;
            for (int i = 0; i < touched; i++) move_touch(touches[i].x, touches[i].y, touches[i].down);
            if (woken > 0) move_wake(woken);
            touched = 0, woken = 0, stirred = false;
            pthread_mutex_unlock(&m);
            if (wide != across || high != down) across = wide, down = high, OH_NativeWindow_NativeWindowHandleOpt(w, 0, wide, high);
            moves = move_step((float)(t - last)), last = t;
            wall_draw(wide, high);
            double t1 = now(); bool taken = eglSwapBuffers(d, s);
            pthread_mutex_lock(&m);
            busy += t1 - t;
            if (!taken) {       /* the system still holds all earlier pictures, as it does when it is very busy or shows none of them: later, then */
                int error = eglGetError();
                if (!missed++) SAY("a picture was not taken, EGL error %{public}x", error);
                if (missed > 200) { snprintf(state, sizeof state, "no picture is taken any more, EGL error %x", error); SAY("%{public}s", state); break; }
                struct timespec later; clock_gettime(CLOCK_REALTIME, &later); later.tv_nsec += 100000000; if (later.tv_nsec >= 1000000000) later.tv_nsec -= 1000000000, later.tv_sec++;
                while (!stop && !pthread_cond_timedwait(&c, &m, &later)) { }
                continue;
            }
            missed = 0;
            if (++drawn == 1) SAY("the first picture, %{public}d x %{public}d, OpenGL says %{public}x", wide, high, glGetError());
        }
        tick = false; pthread_mutex_unlock(&m);
        bool asked = beat && !OH_NativeVSync_RequestFrame(beat, at_vsync, NULL);
        pthread_mutex_lock(&m);
        struct timespec until; clock_gettime(CLOCK_REALTIME, &until); until.tv_nsec += asked ? 100000000 : 16000000; if (until.tv_nsec >= 1000000000) until.tv_nsec -= 1000000000, until.tv_sec++;
        while (!tick && !stop && !pthread_cond_timedwait(&c, &m, &until)) { }
    }
    fresh = shown.layers > 0;
    pthread_mutex_unlock(&m);
    if (ready) wall_end();
    if (d) { eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); if (x) eglDestroyContext(d, x); if (s) eglDestroySurface(d, s); }
    return NULL;
}
static void halt(void) {
    pthread_mutex_lock(&m); bool was = painting; stop = true, painting = false; pthread_cond_broadcast(&c); pthread_mutex_unlock(&m);
    if (was) pthread_join(painter, NULL);
    if (window) OH_NativeWindow_DestroyNativeWindow(window), window = NULL;
    stop = false, width = height = 0;
}

static uint64_t digits(const char *s) { uint64_t v = 0; for (; *s >= '0' && *s <= '9'; s++) v = v * 10 + (uint64_t)(*s - '0'); return v; }
static size_t arguments(napi_env e, napi_callback_info i, napi_value *a, size_t n) { napi_get_cb_info(e, i, &n, a, NULL, NULL); return n; }
static bool number(napi_env e, napi_value v, double *to) { return !napi_get_value_double(e, v, to) && isfinite(*to); }
/* up to n numbers of a list; how many there are */
static uint32_t list(napi_env e, napi_value v, float *to, uint32_t n) {
    uint32_t have = 0; napi_value one; double x;
    if (napi_get_array_length(e, v, &have)) return 0;
    if (have > n) have = n;
    for (uint32_t i = 0; i < have; i++) { if (napi_get_element(e, v, i, &one) || !number(e, one, &x)) return i; to[i] = (float)x; }
    return have;
}
static napi_value open_(napi_env e, napi_callback_info i) {
    napi_value a[1]; char id[32]; size_t n;
    if (arguments(e, i, a, 1) < 1 || napi_get_value_string_utf8(e, a[0], id, sizeof id, &n)) return NULL;
    halt();
    if (OH_NativeWindow_CreateNativeWindowFromSurfaceId(digits(id), &window) || !window) { snprintf(state, sizeof state, "no window for surface %s", id); SAY("%{public}s", state); return NULL; }
    pthread_attr_t t; pthread_attr_init(&t), pthread_attr_setstacksize(&t, 1 << 20);
    painting = !pthread_create(&painter, &t, paint, window); pthread_attr_destroy(&t);
    return NULL;
}
static napi_value size(napi_env e, napi_callback_info i) {
    napi_value a[2]; double w, h;
    if (arguments(e, i, a, 2) == 2 && number(e, a[0], &w) && number(e, a[1], &h) && w >= 1 && h >= 1) pthread_mutex_lock(&m), width = (int)w, height = (int)h, stirred = true, pthread_cond_broadcast(&c), pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value close_(napi_env e, napi_callback_info i) { halt(); return NULL; }
static napi_value picture_(napi_env e, napi_callback_info i) {
    napi_value a[5]; double which, w, h; void *from; size_t n; bool times = false;
    if (arguments(e, i, a, 5) < 5 || !number(e, a[0], &which) || !number(e, a[1], &w) || !number(e, a[2], &h) || napi_get_arraybuffer_info(e, a[3], &from, &n) || napi_get_value_bool(e, a[4], &times)) return NULL;
    if (which < 0 || which >= WALL_PICTURES || w < 1 || h < 1 || w > 8192 || h > 8192 || n < (size_t)w * (size_t)h * 4) return NULL;
    size_t size = (size_t)w * (size_t)h * 4; unsigned char *b = malloc(size); if (!b) return NULL;
    memcpy(b, from, size);
    if (times) for (unsigned char *q = b; q < b + size; q += 4) if (q[3] && q[3] < 255) for (int k = 0; k < 3; k++) { int v = (q[k] * 255 + q[3] / 2) / q[3]; q[k] = (unsigned char)(v > 255 ? 255 : v); }
    picture *p = &coming.of[(int)which]; free(p->rgba), *p = (picture){ (int)w, (int)h, b };
    return NULL;
}
static napi_value play(napi_env e, napi_callback_info i) {
    napi_value a[6]; bool glass; double layers; static float flat[7 * SOURCES];
    if (arguments(e, i, a, 6) < 6 || napi_get_value_bool(e, a[0], &glass) || !number(e, a[1], &layers) || layers < 1 || layers > 3) return NULL;
    coming.glass = glass, coming.layers = (int)layers;
    if (list(e, a[2], coming.boxes, 12) < 4 * (uint32_t)layers) return NULL;
    list(e, a[3], coming.discs, 9), list(e, a[4], coming.wind, 2);
    int n = (int)(list(e, a[5], flat, 7 * SOURCES) / 7); free(coming.grains);
    if ((coming.grains = n ? calloc((size_t)n, sizeof *coming.grains) : NULL)) for (int k = 0; k < n; k++) for (int j = 0; j < 7; j++) coming.grains[k][j] = flat[k * 7 + j] / (j < 4 ? 1.0f : 255.0f);
    coming.sources = coming.grains ? n : 0;
    pthread_mutex_lock(&m); drop(&shown), shown = coming, memset(&coming, 0, sizeof coming), fresh = true, drawn = 0; pthread_cond_broadcast(&c); pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value touch(napi_env e, napi_callback_info i) {
    napi_value a[3]; double x, y; bool down;
    if (arguments(e, i, a, 3) < 3 || !number(e, a[0], &x) || !number(e, a[1], &y) || napi_get_value_bool(e, a[2], &down)) return NULL;
    pthread_mutex_lock(&m);
    float fx = (float)x, fy = (float)y; if (width && height) wall_place(width, height, &fx, &fy);
    int k = touched < 16 ? touched++ : 15; touches[k].x = fx, touches[k].y = fy, touches[k].down = down, stirred = true;
    pthread_cond_broadcast(&c), pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value wake(napi_env e, napi_callback_info i) {
    napi_value a[1]; double v;
    if (arguments(e, i, a, 1) == 1 && number(e, a[0], &v)) pthread_mutex_lock(&m), woken = (float)v, stirred = true, pthread_cond_broadcast(&c), pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value run(napi_env e, napi_callback_info i) {
    napi_value a[1]; bool yes = true;
    if (arguments(e, i, a, 1) == 1 && !napi_get_value_bool(e, a[0], &yes)) pthread_mutex_lock(&m), runs = yes, touched = yes ? touched : 0, pthread_cond_broadcast(&c), pthread_mutex_unlock(&m);
    return NULL;
}
static napi_value about(napi_env e, napi_callback_info i) {
    char b[800]; napi_value r = NULL;
    pthread_mutex_lock(&m); int n = snprintf(b, sizeof b, "%s, %d x %d, %d pictures, %.1f ms of work for each", state, width, height, drawn, drawn ? busy / drawn * 1e3 : 0); pthread_mutex_unlock(&m);
    napi_create_string_utf8(e, b, (size_t)n, &r);
    return r;
}
static napi_value pictures(napi_env e, napi_callback_info i) { napi_value r = NULL; pthread_mutex_lock(&m); int n = drawn; pthread_mutex_unlock(&m); napi_create_double(e, n, &r); return r; }
static napi_value begin(napi_env e, napi_value exports) {
    static const napi_property_descriptor all[] = { { "open", 0, open_ }, { "size", 0, size }, { "close", 0, close_ }, { "picture", 0, picture_ }, { "play", 0, play }, { "touch", 0, touch }, { "wake", 0, wake }, { "run", 0, run }, { "about", 0, about }, { "pictures", 0, pictures } };
    napi_define_properties(e, exports, sizeof all / sizeof *all, all);
    return exports;
}
__attribute__((constructor)) static void enter(void) { static napi_module it = { 1, 0, NULL, begin, "harborwall", NULL, { 0 } }; napi_module_register(&it); }
