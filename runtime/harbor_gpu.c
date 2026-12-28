/* The phone's own parts, as programs see them: the graphics processor (behind guest/driver), the touch screen (/dev/input/event0), and what
 * the app knows about the phone (/sys/class/harbor). */
#include "harbor_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

/* ---- graphics ---- */

#include "harbor_gpu_names.h"

#if defined(__APPLE__) && TARGET_OS_IPHONE
#define GLES_SILENCE_DEPRECATION
#include <OpenGLES/ES3/gl.h>
#define HAS_GPU 1
#elif defined(HB_MESA)
#include <GLES3/gl3.h>
#define HAS_GPU 1
#endif

static pthread_mutex_t gpu_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gpu_changed = PTHREAD_COND_INITIALIZER;
static bool gpu_paused;
static uint64_t frames_due, frames_shown;
static int screen_w, screen_h;

void hb_vsync(void)
{
    pthread_mutex_lock(&gpu_lock);
    frames_due++;
    pthread_cond_broadcast(&gpu_changed);
    pthread_mutex_unlock(&gpu_lock);
}

uint64_t hb_frames(void) { return frames_shown; }

#ifdef HAS_GPU
/* A context has no screen of its own here, as it does elsewhere: what a program calls framebuffer 0 is one that we made for it. */
typedef struct { void *native; GLuint frame, color; int w, h; bool used; int owner; } context;
static context contexts[32];
static _Thread_local context *current;

static char gpu_name[160] = "not opened";
const char *hb_gpu_name(void) { return gpu_name; }

/* With gpu_lock held. */
static void drop(context *c)
{
    if (hb_gl_current(c->native)) {
        if (c->frame) glDeleteFramebuffers(1, &c->frame);
        if (c->color) glDeleteRenderbuffers(1, &c->color);
        glFinish();
    }
    hb_gl_current(current && current != c ? current->native : NULL);
    if (current == c) current = NULL;
    hb_gl_drop(c->native);
    *c = (context){ 0 };
}

static bool alive(int pid)
{
    bool yes = false;
    pthread_mutex_lock(&hb_lock);
    for (hb_process *p = hb_processes; p; p = p->next) if (p->pid == pid && !p->zombie) yes = true;
    pthread_mutex_unlock(&hb_lock);
    return yes;
}

void hb_gpu_reset(void)
{
    pthread_mutex_lock(&gpu_lock);
    for (int i = 0; i < 32; i++) if (contexts[i].used) drop(&contexts[i]);
    frames_shown = 0;
    pthread_mutex_unlock(&gpu_lock);
}

static float real(uint64_t v) { union { uint32_t u; float f; } b = { (uint32_t)v }; return b.f; }

static int64_t make_current(int64_t id, int w, int h)
{
    if (id < 0 || id > 32 || (id && !contexts[id - 1].used)) return -L_EINVAL;
    context *c = id ? &contexts[id - 1] : NULL;
    if (current && current != c) glFlush();
    if (!hb_gl_current(c ? c->native : NULL)) return -L_EIO;
    current = c;
    if (!c || (c->frame && c->w == w && c->h == h)) return 0;
    bool fresh = !c->frame;
    GLint was = 0;
    if (fresh) { glGenFramebuffers(1, &c->frame); glGenRenderbuffers(1, &c->color); } else glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
    c->w = w;
    c->h = h;
    if (!w || !h) return 0;
    glBindRenderbuffer(GL_RENDERBUFFER, c->color);
    /* The screen's own memory, for a surface as large as the screen. */
    if (w != screen_w || h != screen_h || !hb_gl_screen(c->native)) glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, c->frame);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, c->color);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) hb_say("[harbor] the screen could not be opened for drawing: %#x\n", glCheckFramebufferStatus(GL_FRAMEBUFFER));
    snprintf(gpu_name, sizeof gpu_name, "%s, %s, %d x %d", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION), w, h);
    if (fresh) glViewport(0, 0, w, h); else if (was) glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)was);
    return 0;
}

static int64_t show(void)
{
    if (!current) return -L_EINVAL;
    GLint was = 0;
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &was);
    glBindRenderbuffer(GL_RENDERBUFFER, current->color);
    hb_gl_show(current->native, screen_w, screen_h);
    glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)was);
    frames_shown++;
    /* On to the next frame with the screen, not ahead of it. */
    uint64_t now = frames_due;
    struct timespec end;
    clock_gettime(CLOCK_REALTIME, &end);
    end.tv_nsec += 40000000;
    if (end.tv_nsec >= 1000000000) { end.tv_sec++; end.tv_nsec -= 1000000000; }
    while (frames_due == now && !gpu_paused) if (pthread_cond_timedwait(&gpu_changed, &gpu_lock, &end)) break;
    return 0;
}

static int64_t gl_call(uint64_t n, const uint64_t *a)
{
    switch (n) {
#include "harbor_gpu_calls.inc"
    }
    return -L_ENOSYS;
}

/* The few functions in which framebuffer 0 shows. Their numbers are looked up by what they are, not written down here. */
static int64_t own_call(uint64_t n, const uint64_t *a, bool *mine)
{
    *mine = true;
    bool on_screen = false;
    if (current && (n == HB_GL_glDrawBuffers || n == HB_GL_glReadBuffer || n == HB_GL_glInvalidateFramebuffer)) {
        GLint bound = 0;
        glGetIntegerv(n == HB_GL_glReadBuffer ? GL_READ_FRAMEBUFFER_BINDING : GL_DRAW_FRAMEBUFFER_BINDING, &bound);
        on_screen = (GLuint)bound == current->frame;
    }
    if (n == HB_GL_glBindFramebuffer) { glBindFramebuffer((GLenum)a[0], a[1] || !current ? (GLuint)a[1] : current->frame); return 0; }
    if (n == HB_GL_glDrawBuffers && on_screen) { glDrawBuffers(1, (GLenum[]){ GL_COLOR_ATTACHMENT0 }); return 0; }
    if (n == HB_GL_glReadBuffer && on_screen) { glReadBuffer(GL_COLOR_ATTACHMENT0); return 0; }
    if (n == HB_GL_glInvalidateFramebuffer && on_screen) return 0;
    if (n == HB_GL_glGetIntegerv && (a[0] == GL_FRAMEBUFFER_BINDING || a[0] == GL_READ_FRAMEBUFFER_BINDING) && current) {
        GLint v = 0;
        glGetIntegerv((GLenum)a[0], &v);
        *(GLint *)(uintptr_t)a[1] = (GLuint)v == current->frame ? 0 : v;
        return 0;
    }
    *mine = false;
    return 0;
}

int64_t hb_gpu_call(uint64_t n, const uint64_t *a)
{
    int64_t r = -L_ENOSYS;
    pthread_mutex_lock(&gpu_lock);
    while (gpu_paused && !hb_self->proc->dying) pthread_cond_timedwait(&gpu_changed, &gpu_lock, &(struct timespec){ time(NULL) + 1, 0 });
    if (hb_self->proc->dying) { pthread_mutex_unlock(&gpu_lock); return -L_EINTR; }
    if (n < 1000) {
        bool mine;
        r = own_call(n, a, &mine);
        if (!mine) r = current ? gl_call(n, a) : 0;
    } else if (n == 1000) r = screen_w && hb_gl_ready() ? (int64_t)screen_w << 32 | screen_h : -L_ENODEV;
    else if (n == 1001) {
        for (int i = 0; i < 32; i++) if (contexts[i].used && !alive(contexts[i].owner)) drop(&contexts[i]);        /* of programs that ended without a word */
        void *share = a[0] >= 1 && a[0] <= 32 ? contexts[a[0] - 1].native : NULL, *native = hb_gl_context(share);
        for (int i = 0; native && i < 32; i++) if (!contexts[i].used) { contexts[i] = (context){ .native = native, .used = true, .owner = hb_self->proc->pid }; r = i + 1; break; }
    } else if (n == 1002) r = make_current((int64_t)a[0], (int)a[1], (int)a[2]);
    else if (n == 1003) r = show();
    else if (n == 1004 && a[0] >= 1 && a[0] <= 32 && contexts[a[0] - 1].used) { drop(&contexts[a[0] - 1]); r = 0; }
    else if (n == 1010 && current) r = hb_gl_camera(current->native, (int32_t *)(uintptr_t)a[0]);
    pthread_mutex_unlock(&gpu_lock);
    return r;
}

/* iOS ends an app that draws while it is not on screen. When this returns, nobody is drawing, and nobody will until it is called again. */
void hb_gpu_pause(bool on)
{
    pthread_mutex_lock(&gpu_lock);
    gpu_paused = on;
    if (on) {
        for (int i = 0; i < 32; i++) if (contexts[i].used && hb_gl_current(contexts[i].native)) glFinish();
        hb_gl_current(NULL);
    }
    pthread_cond_broadcast(&gpu_changed);
    pthread_mutex_unlock(&gpu_lock);
}
#else
int64_t hb_gpu_call(uint64_t n, const uint64_t *a) { (void)n; (void)a; (void)gpu_paused; return -L_ENODEV; }
void hb_gpu_pause(bool on) { gpu_paused = on; }
void hb_gpu_reset(void) { }
const char *hb_gpu_name(void) { return "none"; }
#endif

/* ---- what the app knows about the phone ---- */

static struct { char name[24], text[200]; } devices[48];
static pthread_mutex_t device_lock = PTHREAD_MUTEX_INITIALIZER;
static hb_device_fn device_set;
static void *device_user;

void hb_on_device(hb_device_fn fn, void *user) { device_set = fn; device_user = user; }

void hb_set_device(const char *name, const char *text)
{
    pthread_mutex_lock(&device_lock);
    for (int i = 0; i < 48; i++) {
        if (devices[i].name[0] && strcmp(devices[i].name, name)) continue;
        snprintf(devices[i].name, sizeof devices[i].name, "%s", name);
        snprintf(devices[i].text, sizeof devices[i].text, "%s\n", text);
        break;
    }
    pthread_mutex_unlock(&device_lock);
    if (!strcmp(name, "screen")) sscanf(text, "%d %d", &screen_w, &screen_h);
}

/* i-th name and text, or one by its name. */
bool hb_device_read(const char *name, int i, char out[200])
{
    bool ok = false;
    pthread_mutex_lock(&device_lock);
    for (int k = 0; k < 48 && !ok; k++)
        if (devices[k].name[0] && (name ? !strcmp(devices[k].name, name) : k == i)) { snprintf(out, 200, "%s", name ? devices[k].text : devices[k].name); ok = true; }
    pthread_mutex_unlock(&device_lock);
    return ok;
}

void hb_device_write(const char *name, const char *text, size_t n)
{
    char *t = malloc(n + 1);
    if (!t) return;
    memcpy(t, text, n);
    t[n] = 0;
    if (device_set) device_set(device_user, name, t);
    free(t);
}

/* ---- the touch screen ---- */

/* Linux's way of telling fingers apart: each has a slot, and a number while it is down. */
typedef struct { int64_t sec, usec; uint16_t type, code; int32_t value; } input_event;
static int readers[8], nreaders;
static pthread_mutex_t touch_lock = PTHREAD_MUTEX_INITIALIZER;
static int next_finger = 1, fingers;
static uint32_t slots;

int hb_input_open(void)
{
    int p[2];
    if (pipe(p)) return -1;
    fcntl(p[0], F_SETFD, FD_CLOEXEC);
    fcntl(p[1], F_SETFD, FD_CLOEXEC);
    fcntl(p[1], F_SETFL, O_NONBLOCK);
#ifdef __APPLE__
    fcntl(p[1], F_SETNOSIGPIPE, 1);
#endif
    pthread_mutex_lock(&touch_lock);
    if (nreaders == 8) { close(readers[0]); memmove(readers, readers + 1, 7 * sizeof *readers); nreaders--; }
    readers[nreaders++] = p[1];
    pthread_mutex_unlock(&touch_lock);
    return p[0];
}

/* phase: 0 down, 1 moved, 2 up. finger: 0 to 9. In pixels. */
void hb_touch(int phase, int finger, int x, int y, double at)
{
    if (finger < 0 || finger > 9) return;
    pthread_mutex_lock(&touch_lock);
    input_event e[8];
    int n = 0;
    int64_t sec = (int64_t)at, usec = (int64_t)((at - (double)sec) * 1e6);
#define EVENT(t, c, v) e[n++] = (input_event){ sec, usec, t, c, v }
    EVENT(3, 0x2f, finger);                             /* ABS_MT_SLOT */
    if (phase == 0) { EVENT(3, 0x39, next_finger); next_finger = (next_finger + 1) & 0xffff; slots |= 1u << finger; }      /* ABS_MT_TRACKING_ID */
    if (phase == 2) { EVENT(3, 0x39, -1); slots &= ~(1u << finger); } else { EVENT(3, 0x35, x); EVENT(3, 0x36, y); }       /* ABS_MT_POSITION_X, _Y */
    int down = __builtin_popcount(slots);
    if (!down != !fingers) EVENT(1, 0x14a, down > 0);   /* BTN_TOUCH */
    fingers = down;
    EVENT(0, 0, 0);                                     /* SYN_REPORT */
    for (int i = 0; i < nreaders; i++)
        if (write(readers[i], e, (size_t)n * sizeof *e) < 0 && errno == EPIPE) { close(readers[i]); readers[i--] = readers[--nreaders]; }
    pthread_mutex_unlock(&touch_lock);
}
