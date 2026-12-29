/* The cameras: /dev/video0 and video1, as cameras at a USB port look to programs. The system's own service for USB cameras drives them. What they see
 * comes from the app, turned as the sensor of a phone is (system/libraries.py), and only while a program films. */
#include "kernel.h"
#include "harbor.h"
#include <stdlib.h>
#include <string.h>

enum { CAMERAS = 2, BUFFERS = 32, YUYV = 0x56595559, CAPTURE = 1, MAPPED = 1, SHIFT = 24 };       /* SHIFT: where in the file a buffer begins */
enum { NONE, QUEUED, DONE };
typedef struct {
    int which, width, height, fps, n;
    bool on;
    k_queue q;
    struct { k_file *memory; int state; uint32_t number; uint64_t when, order; } b[BUFFERS];
    uint32_t pictures; uint64_t order; int taken;
} opened;
static struct { opened *films; } cameras[CAMERAS];
static harbor_camera_switch turn;
static k_lock l = K_LOCK_INIT;              /* over cameras and what is opened */
static k_lock turning = K_LOCK_INIT;        /* over calls to the app, so that they come in order */
static const struct { int w, h; } sizes[] = { { 1440, 1080 }, { 640, 480 }, { 1920, 1080 }, { 1280, 720 } };       /* the camera app has its own list of what to ask for: system/files/.../CameraProfiles.json */
static const int rates[] = { 30, 15 };
static const char *const names[] = { "Back camera", "Front camera" };

void harbor_cameras(harbor_camera_switch f) { turn = f; }
bool k_camera_there(void) { return turn != NULL; }

static uint32_t bytes(const opened *o) { return (uint32_t)(o->width * o->height * 2); }
/* With l held: the buffer in this state that has been so for longest, or -1. */
static int oldest(const opened *o, int state) {
    int r = -1;
    for (int i = 0; i < o->n; i++) if (o->b[i].state == state && (r < 0 || o->b[i].order < o->b[r].order)) r = i;
    return r;
}

/* One row: brightness for each pixel, and colour for each two. */
static void row(uint8_t *restrict to, const uint8_t *restrict y, const uint8_t *restrict uv, int w) {
    for (int x = 0; x < w / 2; x++) to[4 * x] = y[2 * x], to[4 * x + 1] = uv[2 * x], to[4 * x + 2] = y[2 * x + 1], to[4 * x + 3] = uv[2 * x + 1];
}
void harbor_camera_picture(int which, const uint8_t *y, size_t y_stride, const uint8_t *uv, size_t uv_stride, int w, int h) {
    if (which < 0 || which >= CAMERAS || w < 2 || h < 2) return;
    lock(&l);
    opened *o = cameras[which].films;
    int i = o ? oldest(o, QUEUED) : -1;
    if (i < 0) { if (o) o->pictures++; unlock(&l); return; }
    uint8_t *to = k_shm_memory(o->b[i].memory);
    int ow = o->width, oh = o->height;
    if (w == ow && h == oh) for (int r = 0; r < oh; r++) row(to + (size_t)r * (size_t)ow * 2, y + (size_t)r * y_stride, uv + (size_t)(r / 2) * uv_stride, ow);
    else {
        /* the middle of the picture, in the shape that is wanted */
        int cw = w, ch = h;
        if ((int64_t)w * oh > (int64_t)h * ow) cw = (int)((int64_t)h * ow / oh); else ch = (int)((int64_t)w * oh / ow);
        int left = (w - cw) / 2, top = (h - ch) / 2; uint32_t step = ((uint32_t)cw << 16) / (uint32_t)ow;
        for (int r = 0; r < oh; r++) {
            int s = top + (int)((int64_t)r * ch / oh);
            const uint8_t *py = y + (size_t)s * y_stride + left, *pc = uv + (size_t)(s / 2) * uv_stride + (left & ~1);
            uint8_t *p = to + (size_t)r * (size_t)ow * 2; uint32_t at = 0;
            for (int x = 0; x < ow; x += 2, p += 4, at += 2 * step) { uint32_t a = at >> 16, b = (at + step) >> 16; p[0] = py[a], p[1] = pc[a & ~1u], p[2] = py[b], p[3] = pc[a | 1]; }
        }
    }
    if (o->taken++ < 3) k_say("camera: a picture of %dx%d for %s", w, h, names[which]);
    o->b[i].state = DONE, o->b[i].number = o->pictures++, o->b[i].when = k_now(), o->b[i].order = ++o->order;
    k_wake(&o->q);
    unlock(&l);
}

/* The app films for whoever films now. Not with l held. */
static void tell(int which) {
    lock(&turning);
    lock(&l);
    opened *o = cameras[which].films;
    int w = o ? o->width : 0, h = o ? o->height : 0, fps = o ? o->fps : 0;
    unlock(&l);
    turn(which, w, h, fps);
    unlock(&turning);
}
static void drop_buffers(opened *o) {       /* with l held */
    for (int i = 0; i < o->n; i++) k_put(o->b[i].memory);
    memset(o->b, 0, sizeof o->b);
    o->n = 0;
}
static void stop(opened *o) {
    lock(&l);
    bool was = o->on;
    o->on = false;
    if (was) cameras[o->which].films = NULL;
    for (int i = 0; i < o->n; i++) o->b[i].state = NONE;
    k_wake(&o->q);
    unlock(&l);
    if (was) tell(o->which);
}

static void format(const opened *o, uint32_t *w) {       /* from its type on */
    memset(w, 0, 208);
    w[0] = CAPTURE, w[2] = (uint32_t)o->width, w[3] = (uint32_t)o->height, w[4] = YUYV, w[5] = 1, w[6] = (uint32_t)o->width * 2, w[7] = bytes(o), w[8] = 8;
}
static void describe(const opened *o, uint32_t i, uint32_t *w) {
    uint64_t t = o->b[i].when / 1000;
    w[0] = i, w[1] = CAPTURE, w[2] = o->b[i].state == DONE ? bytes(o) : 0;
    w[3] = 0x2000 | 1 | (o->b[i].state == QUEUED ? 2 : o->b[i].state == DONE ? 4 : 0), w[4] = 1;
    uint64_t when[2] = { t / 1000000, t % 1000000 };
    memcpy(w + 6, when, 16);
    w[14] = o->b[i].number, w[15] = MAPPED, w[16] = i << SHIFT, w[17] = 0, w[18] = bytes(o);
}
static int size_of(uint32_t w, uint32_t h) { for (int i = 0; i < (int)LEN(sizes); i++) if (sizes[i].w == (int)w && sizes[i].h == (int)h) return i; return -1; }

static int64_t work(k_file *f, uint32_t nr, uint32_t *w) {
    opened *o = f->p; int64_t r = 0;
    switch (nr) {
    case 0: {                               /* who are you */
        char *s = (char *)w;
        memset(s, 0, 104);
        strcpy(s, "uvcvideo"), strcpy(s + 16, names[o->which]), strcpy(s + 48, "usb-harbor-1"), s[59] = (char)('1' + o->which);
        w[20] = 0x060600, w[21] = 0x84200001, w[22] = 0x04200001;
        return 0;
    }
    case 2:
        if (w[0] || w[1] != CAPTURE) return -L_EINVAL;
        memset(w + 2, 0, 56), strcpy((char *)(w + 3), "YUYV 4:2:2"), w[11] = YUYV;
        return 0;
    case 4: if (w[0] != CAPTURE) return -L_EINVAL; format(o, w); return 0;
    case 5: case 64: {
        if (w[0] != CAPTURE) return -L_EINVAL;
        opened t = { .width = sizes[0].w, .height = sizes[0].h }; int i = size_of(w[2], w[3]);
        if (i >= 0) t.width = sizes[i].w, t.height = sizes[i].h;
        if (nr == 5) {
            lock(&l);
            if (o->n || o->on) r = -L_EBUSY; else o->width = t.width, o->height = t.height;
            unlock(&l);
        }
        if (!r) format(&t, w);
        return r;
    }
    case 8: {
        uint32_t n = MIN(w[0], BUFFERS);
        if (w[1] != CAPTURE || w[2] != MAPPED) return -L_EINVAL;
        lock(&l);
        if (o->on) r = -L_EBUSY;
        else {
            drop_buffers(o);
            for (; !r && o->n < (int)n; o->n++) if (!(o->b[o->n].memory = k_shm_new("camera", bytes(o)))) { drop_buffers(o); r = -L_ENOMEM; break; }
        }
        unlock(&l);
        w[0] = n, w[3] = 1, w[4] = 0;
        return r;
    }
    case 9: case 15: {
        uint32_t i = w[0];
        if (w[1] != CAPTURE) return -L_EINVAL;
        lock(&l);
        if (i >= (uint32_t)o->n || (nr == 15 && (w[15] != MAPPED || o->b[i].state != NONE))) r = -L_EINVAL;
        else { if (nr == 15) o->b[i].state = QUEUED, o->b[i].order = ++o->order; describe(o, i, w); }
        unlock(&l);
        return r;
    }
    case 17: {
        if (w[1] != CAPTURE || w[15] != MAPPED) return -L_EINVAL;
        for (;;) {
            lock(&l);
            int i = o->on ? oldest(o, DONE) : -1; bool on = o->on;
            if (i >= 0) describe(o, (uint32_t)i, w), w[3] &= ~4u, o->b[i].state = NONE;
            unlock(&l);
            if (i >= 0) return 0;
            if (!on) return -L_EINVAL;
            if (!k_blocking(f)) return -L_EAGAIN;
            if (K_WAIT(&o->q, 0, !o->on || oldest(o, DONE) >= 0) < 0) return -RESTART_AGAIN;
        }
    }
    case 18:
        if (w[0] != CAPTURE) return -L_EINVAL;
        lock(&l);
        bool mine = o->on;
        if (!o->n) r = -L_EINVAL; else if (!mine && cameras[o->which].films) r = -L_EBUSY; else o->on = true, o->pictures = 0, cameras[o->which].films = o;
        unlock(&l);
        if (!r && !mine) k_say("camera: %s films, %dx%d, %d a second, %d buffers", names[o->which], o->width, o->height, o->fps, o->n), tell(o->which);
        else if (r) k_say("camera: %s cannot film: %lld", names[o->which], (long long)-r);
        return r;
    case 19: if (w[0] != CAPTURE) return -L_EINVAL; stop(o); return 0;
    case 21: case 22: {
        if (w[0] != CAPTURE) return -L_EINVAL;
        bool other = false;
        if (nr == 22 && w[3] && w[4]) { int fps = w[4] / w[3] <= 15 ? 15 : 30; lock(&l); other = o->on && fps != o->fps; o->fps = fps; unlock(&l); }
        memset(w + 1, 0, 200);
        w[1] = 0x1000, w[3] = 1, w[4] = (uint32_t)o->fps, w[6] = 4;
        if (other) tell(o->which);
        return 0;
    }
    case 38: if (w[0]) return -L_EINVAL; memset(w, 0, 80), strcpy((char *)(w + 1), "Camera"), w[9] = 2; return 0;
    case 39: w[0] = 0; return 0;            /* only one input */
    case 40: return w[0] ? -L_EINVAL : 0;
    case 58: if (w[0] != CAPTURE) return -L_EINVAL; w[1] = w[2] = w[5] = w[6] = 0, w[3] = w[7] = (uint32_t)o->width, w[4] = w[8] = (uint32_t)o->height, w[9] = w[10] = 1; return 0;
    case 74: { uint32_t i = w[0]; if (i >= LEN(sizes) || w[1] != YUYV) return -L_EINVAL; memset(w + 2, 0, 36), w[2] = 1, w[3] = (uint32_t)sizes[i].w, w[4] = (uint32_t)sizes[i].h; return 0; }
    case 75: { uint32_t i = w[0]; if (i >= LEN(rates) || w[1] != YUYV || size_of(w[2], w[3]) < 0) return -L_EINVAL; memset(w + 4, 0, 36), w[4] = 1, w[5] = 1, w[6] = (uint32_t)rates[i]; return 0; }
    case 27: case 28: case 36: case 37: case 59: case 60: case 71: case 72: case 73: case 103: return -L_EINVAL;      /* nothing to set, and no part of the picture to choose */
    }
    k_missing("camera ioctl", nr, 0);
    return -L_ENOTTY;
}
static int64_t camera_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    uint64_t b[32] = { 0 }; uint64_t n = cmd >> 16 & 0x3FFF; uint32_t way = cmd >> 30 & 3;
    if ((cmd >> 8 & 0xFF) != 'V' || n > sizeof b) return -L_ENOTTY;
    if ((way & 1) && !k_copy(b, (void *)arg, n)) return -L_EFAULT;
    int64_t r = work(f, cmd & 0xFF, (uint32_t *)b);
    if (r >= 0 && (way & 2) && !k_copy((void *)arg, b, n)) return -L_EFAULT;
    return r;
}
static int64_t camera_map(k_file *f, uint64_t at, uint64_t len, int prot, uint64_t flags, uint64_t off) {
    opened *o = f->p; uint64_t i = off >> SHIFT;
    if (off & ((1u << SHIFT) - 1)) return -L_EINVAL;
    lock(&l);
    k_file *m = i < (uint64_t)o->n ? k_hold(o->b[i].memory) : NULL;
    unlock(&l);
    if (!m) return -L_EINVAL;
    int64_t r = k_shm_ops.map(m, at, len, prot, flags, 0);
    k_put(m);
    return r;
}
static int camera_poll(k_file *f, k_poll *w) {
    opened *o = f->p;
    if (w) w->add(w, &o->q);
    return o->on && oldest(o, DONE) >= 0 ? P_IN : 0;       /* without the lock: who wakes us holds it */
}
static void camera_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 81 << 8 | (uint64_t)((opened *)f->p)->which; }
static void camera_close(k_file *f) {
    opened *o = f->p;
    if (o->on) k_say("camera: closed after %u pictures", o->pictures);
    stop(o);
    lock(&l);
    drop_buffers(o);
    unlock(&l);
    free(o);
}
static const k_ops camera_ops = { .name = "/dev/video", .poll = camera_poll, .ioctl = camera_ioctl, .map = camera_map, .stat = camera_stat, .close = camera_close };
int64_t k_camera_open(int which, k_file **out) {
    if (!turn) { k_say("camera: the app offers none"); return -L_ENODEV; }
    opened *o = calloc(1, sizeof *o);
    o->which = which, o->width = sizes[0].w, o->height = sizes[0].h, o->fps = 30;
    k_queue_init(&o->q);
    *out = k_file_new(&camera_ops, o, 2);
    return 0;
}
