/* The screen: /dev/dri/card0, as a graphics card with one screen, one plane and plain buffers. The system's own display service drives it. What it
 * shows last is what the app puts on the phone's screen (harbor_frame). Buffers are shared memory, so programs, the kernel and the app all look at
 * the same pixels. */
#include "kernel.h"
#include "harbor.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static struct { int width, height, refresh, mm_width, mm_height; } screen = { 720, 1280, 60, 0, 0 };
void harbor_screen(int width, int height, int refresh) { screen.width = width, screen.height = height, screen.refresh = refresh; k_input_size(width, height); }

typedef struct { uint32_t clock; uint16_t h, h1, h2, ht, skew, v, v1, v2, vt, scan; uint32_t refresh, flags, type; char name[32]; } mode_info;
static mode_info mode(void) {
    uint16_t w = (uint16_t)screen.width, h = (uint16_t)screen.height;
    mode_info m = { .h = w, .h1 = w + 16, .h2 = w + 32, .ht = w + 48, .v = h, .v1 = h + 4, .v2 = h + 8, .vt = h + 12, .refresh = (uint32_t)screen.refresh, .type = 1 << 6 | 1 << 3 };
    m.clock = (uint32_t)((uint64_t)m.ht * m.vt * m.refresh / 1000);
    snprintf(m.name, sizeof m.name, "%dx%d", w, h);
    return m;
}

/* ---- objects ---- */
enum { CRTC = 31, ENCODER = 32, CONNECTOR = 33, PLANE = 34, FIRST_FB = 1000, FIRST_BLOB = 100000 };
enum { KIND_CRTC = 0xcccccccc, KIND_CONNECTOR = 0xc0c0c0c0, KIND_PLANE = 0xeeeeeeee };
enum { OBJECT = 1 << 6, ATOMIC = 0x80000000, RANGE = 1 << 1, ENUM = 1 << 3, BLOB = 1 << 4, FIXED = 1 << 2, SIGNED = 2 << 6 };
enum { P_TYPE = 1, P_FB, P_CRTC, P_IN_FENCE, P_SRC_X, P_SRC_Y, P_SRC_W, P_SRC_H, P_CRTC_X, P_CRTC_Y, P_CRTC_W, P_CRTC_H, P_ACTIVE, P_MODE, P_OUT_FENCE, P_DPMS, P_BRIGHTNESS, P_COUNT };
static const struct { const char *name; uint32_t flags; int n; uint64_t v[2]; } props[P_COUNT] = {
    [P_TYPE] = { "type", ENUM | FIXED, 3 }, [P_FB] = { "FB_ID", OBJECT | ATOMIC, 1, { 0xfbfbfbfb } }, [P_CRTC] = { "CRTC_ID", OBJECT | ATOMIC, 1, { KIND_CRTC } },
    [P_IN_FENCE] = { "IN_FENCE_FD", SIGNED | ATOMIC, 2, { ~0ull, 0x7fffffff } }, [P_SRC_X] = { "SRC_X", RANGE | ATOMIC, 2, { 0, ~0u } }, [P_SRC_Y] = { "SRC_Y", RANGE | ATOMIC, 2, { 0, ~0u } },
    [P_SRC_W] = { "SRC_W", RANGE | ATOMIC, 2, { 0, ~0u } }, [P_SRC_H] = { "SRC_H", RANGE | ATOMIC, 2, { 0, ~0u } }, [P_CRTC_X] = { "CRTC_X", SIGNED | ATOMIC, 2, { -2147483648ull, 0x7fffffff } },
    [P_CRTC_Y] = { "CRTC_Y", SIGNED | ATOMIC, 2, { -2147483648ull, 0x7fffffff } }, [P_CRTC_W] = { "CRTC_W", RANGE | ATOMIC, 2, { 0, 0x7fffffff } }, [P_CRTC_H] = { "CRTC_H", RANGE | ATOMIC, 2, { 0, 0x7fffffff } },
    [P_ACTIVE] = { "ACTIVE", RANGE | ATOMIC, 2, { 0, 1 } }, [P_MODE] = { "MODE_ID", BLOB | ATOMIC, 0 }, [P_OUT_FENCE] = { "OUT_FENCE_PTR", RANGE | ATOMIC, 2, { 0, ~0ull } },
    [P_DPMS] = { "DPMS", ENUM, 4 }, [P_BRIGHTNESS] = { "brightness", RANGE, 2, { 0, 255 } },
};
static const int plane_props[] = { P_TYPE, P_FB, P_CRTC, P_IN_FENCE, P_SRC_X, P_SRC_Y, P_SRC_W, P_SRC_H, P_CRTC_X, P_CRTC_Y, P_CRTC_W, P_CRTC_H };
static const int crtc_props[] = { P_ACTIVE, P_MODE, P_OUT_FENCE }, connector_props[] = { P_DPMS, P_CRTC, P_BRIGHTNESS };
static uint64_t values[P_COUNT] = { [P_TYPE] = 1, [P_BRIGHTNESS] = 200 };

typedef struct { uint32_t id, width, height, format, pitch, offset; k_file *memory; } fb;
typedef struct blob { struct blob *next; uint32_t id, n; uint8_t data[]; } blob;
typedef struct { k_file *memory[4096]; int minor; } card;            /* what one opening of the device calls its buffers: handle - 1 */
static k_lock l = K_LOCK_INIT;
static fb fbs[256]; static uint32_t next_fb = FIRST_FB, next_blob = FIRST_BLOB;
static blob *blobs;
static fb shown; static uint64_t shown_n;                  /* holds its memory; counts the pictures */
static k_file *master;
static _Atomic int brightness = 200;

static fb *fb_at(uint32_t id) { for (size_t i = 0; i < LEN(fbs); i++) if (fbs[i].id == id && id) return &fbs[i]; return NULL; }

/* ---- the app's side ---- */
bool harbor_frame_get(harbor_frame *f, uint64_t last) {
    lock(&l);
    bool new = shown.memory && shown_n != last;
    if (new) *f = (harbor_frame){ .number = shown_n, .width = (int)shown.width, .height = (int)shown.height, .stride = (int)shown.pitch, .swapped = shown.format == 0x34324258 || shown.format == 0x34324241, .held = k_hold(shown.memory) };
    unlock(&l);
    if (new) { char *p = k_shm_memory(f->held); f->pixels = p ? p + shown.offset : NULL, f->surface = shown.offset ? NULL : k_shm_surface(f->held); }
    return new;
}
void harbor_frame_put(harbor_frame *f) { if (f->held) k_put(f->held); f->held = NULL; }
int harbor_brightness(void) { return brightness; }

static double waited, longest, apart; static uint64_t last_drawn;
void k_drawn(uint64_t from, uint64_t to) {
    lock(&l);
    double ms = (double)(to - from) / 1e6, since = last_drawn ? (double)(to - last_drawn) / 1e6 : 1e9;
    waited += (ms - waited) / 16;
    longest = MAX(longest, ms);
    if (since < 200) apart += (since - apart) / 16;
    last_drawn = to;
    unlock(&l);
}
void harbor_drawing(double of[3]) { k_lock_host(&l); of[0] = waited, of[1] = longest, of[2] = apart; k_unlock_host(&l); }

/* ---- a fence that is over: drawing is finished before anybody is told about it ---- */
typedef struct { uint64_t when; } fence;
static int fence_poll(k_file *f, k_poll *w) { return P_IN; }
static int64_t fence_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    switch (cmd & 0xFFFF) {
    case 0x3E03: {                          /* two into one */
        k_file *n; k_fence_open(&n);
        int64_t fd = k_fd_new(n, true, 0);
        if (fd < 0) return fd;
        *(int32_t *)(arg + 36) = (int32_t)fd;
        return 0;
    }
    case 0x3E04: {                          /* struct sync_file_info */
        uint8_t *p = (uint8_t *)arg; uint32_t room; uint64_t to;
        memcpy(&room, p + 40, 4), memcpy(&to, p + 48, 8);
        memset(p, 0, 32), strcpy((char *)p, "harbor");
        *(int32_t *)(p + 32) = 1, *(uint32_t *)(p + 40) = 1;
        if (room && to) {
            struct { char object[32], driver[32]; int32_t status; uint32_t flags; uint64_t when; } i = { "screen", "harbor", 1, 0, ((fence *)f->p)->when };
            if (!k_copy((void *)to, &i, sizeof i)) return -L_EFAULT;
        }
        return 0;
    }
    }
    return -L_ENOTTY;
}
static void fence_close(k_file *f) { free(f->p); }
static const k_ops fence_ops = { .name = "sync_file", .poll = fence_poll, .ioctl = fence_ioctl, .close = fence_close };
void k_fence_open(k_file **out) { fence *n = malloc(sizeof *n); n->when = k_now(); *out = k_file_new(&fence_ops, n, 0); }

/* ---- the device ---- */
static int64_t handle_new(card *c, k_file *memory) {        /* takes the reference over */
    lock(&l);
    int free_one = -1;
    for (int i = 0; i < (int)LEN(c->memory); i++) {
        if (c->memory[i] && c->memory[i]->p == memory->p) { unlock(&l); k_put(memory); return i + 1; }        /* one name for one buffer */
        if (!c->memory[i] && free_one < 0) free_one = i;
    }
    if (free_one >= 0) c->memory[free_one] = memory;
    unlock(&l);
    if (free_one < 0) { k_put(memory); return -L_ENOMEM; }
    return free_one + 1;
}
static k_file *handle_get(card *c, uint32_t h) {
    lock(&l);
    k_file *m = h && h <= LEN(c->memory) && c->memory[h - 1] ? k_hold(c->memory[h - 1]) : NULL;
    unlock(&l);
    return m;
}
static int64_t handle_close(card *c, uint32_t h) {
    lock(&l);
    k_file *m = h && h <= LEN(c->memory) ? c->memory[h - 1] : NULL;
    if (m) c->memory[h - 1] = NULL;
    unlock(&l);
    if (m) k_put(m);
    return m ? 0 : -L_EINVAL;
}

/* The usual way of asking: how many are there, then room for so many. */
static void give(uint64_t to, uint32_t *n, const uint32_t *v, uint32_t have) { if (to && *n >= have && have) k_copy((void *)to, v, have * 4ull); *n = have; }

static int64_t add_fb(card *c, uint32_t w, uint32_t h, uint32_t format, uint32_t handle, uint32_t pitch, uint32_t offset, uint32_t *id) {
    k_file *m = handle_get(c, handle);
    if (!m) return -L_ENOENT;
    if ((uint64_t)pitch * h + offset > m->size || pitch < w * 4 || (format != 0x34325258 && format != 0x34325241 && format != 0x34324258 && format != 0x34324241)) { k_put(m); return -L_EINVAL; }
    lock(&l);
    fb *f = NULL;
    for (size_t i = 0; i < LEN(fbs) && !f; i++) if (!fbs[i].id) f = &fbs[i];
    if (f) *f = (fb){ *id = next_fb++, w, h, format, pitch, offset, m };
    unlock(&l);
    if (!f) k_put(m);
    return f ? 0 : -L_ENOMEM;
}
static int64_t remove_fb(uint32_t id) {
    lock(&l);
    fb *f = fb_at(id); k_file *m = f ? f->memory : NULL;
    if (f) f->id = 0, f->memory = NULL;
    unlock(&l);
    if (m) k_put(m);
    return f ? 0 : -L_ENOENT;
}
static int64_t show(uint32_t id) {
    lock(&l);
    fb *f = fb_at(id); k_file *old = NULL;
    if (f) old = shown.memory, shown = *f, k_hold(shown.memory), shown_n++;
    unlock(&l);
    if (old) k_put(old);
    return f ? 0 : -L_ENOENT;
}

/* A picture every 1/60 s: when the next one is due. The beat is the real screen's, so that a picture has all the time between two of them, and none
 * waits twice while the next one is lost. */
static _Atomic int64_t phase;
static uint64_t next_picture(uint64_t *n) { uint64_t each = 1000000000 / (uint64_t)MAX(screen.refresh, 1), from = (uint64_t)phase; *n = (k_now() - from) / each + 1; return *n * each + from; }
void harbor_beat(uint64_t ago) {
    int64_t each = 1000000000 / MAX(screen.refresh, 1), off = ((int64_t)(k_now() - ago) - phase) % each;
    if (off > each / 2) off -= each;
    if (off > 300000 || off < -300000) phase += off / 2;
}
static k_queue pictures = { K_LOCK_INIT, NULL };

/* An event for who asked: the picture is on the screen. */
typedef struct event { struct event *next; uint32_t type, length; uint64_t user; uint32_t sec, usec, sequence, crtc; } event;
typedef struct { card c; k_queue q; event *first; } opened;
static void tell(opened *o, uint32_t type, uint64_t user) {
    uint64_t n, now = k_now(); next_picture(&n);
    event *e = malloc(sizeof *e), **p = &o->first;
    *e = (event){ NULL, type, 32, user, (uint32_t)(now / 1000000000), (uint32_t)(now % 1000000000 / 1000), (uint32_t)n, CRTC };
    lock(&l);
    while (*p) p = &(*p)->next;
    *p = e;
    unlock(&l);
    k_wake(&o->q);
}

static int64_t atomic(opened *o, const uint8_t *a) {
    uint32_t flags, objects; uint64_t at[4], user;
    memcpy(&flags, a, 4), memcpy(&objects, a + 4, 4), memcpy(at, a + 8, 32), memcpy(&user, a + 48, 8);
    uint32_t show_fb = 0; bool fb_set = false; uint64_t out_fence = 0;
    uint64_t new[P_COUNT]; memcpy(new, values, sizeof new);
    for (uint32_t i = 0, k = 0; i < objects; i++) {
        uint32_t id = ((uint32_t *)at[0])[i], n = ((uint32_t *)at[1])[i];
        if (id != CRTC && id != CONNECTOR && id != PLANE) return -L_ENOENT;
        for (; n--; k++) {
            uint32_t p = ((uint32_t *)at[2])[k]; uint64_t v = ((uint64_t *)at[3])[k];
            if (!p || p >= P_COUNT) return -L_ENOENT;
            if (p == P_FB) show_fb = (uint32_t)v, fb_set = true;
            else if (p == P_OUT_FENCE) { out_fence = v; continue; }
            else if (p == P_IN_FENCE) continue;
            new[p] = v;
        }
    }
    if (flags & 0x100) return 0;            /* only a question */
    if (fb_set && show_fb) { int64_t r = show(show_fb); if (r) return r; }
    memcpy(values, new, sizeof values);
    brightness = (int)new[P_BRIGHTNESS];
    if (out_fence) { k_file *f; k_fence_open(&f); int64_t fd = k_fd_new(f, true, 0); if (fd < 0) return fd; int32_t v = (int32_t)fd; k_copy((void *)out_fence, &v, 4); }
    if (flags & 1) tell(o, 2, user);
    return 0;
}

static int64_t card_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    opened *o = f->p; card *c = &o->c; uint32_t *w = (uint32_t *)arg; uint64_t *q = (uint64_t *)arg; int64_t r;
    if ((cmd >> 8 & 0xFF) != 'd') return -L_ENOTTY;
    switch (cmd & 0xFF) {
    case 0x00: {                            /* who are you */
        static const char *const s[3] = { "harbor", "20261228", "Harbor's screen" };
        w[0] = 1, w[1] = 0, w[2] = 0;
        for (int i = 0; i < 3; i++) { uint64_t n = strlen(s[i]), room = q[2 + i * 2]; if (q[3 + i * 2]) k_copy((void *)q[3 + i * 2], s[i], MIN(n, room)); q[2 + i * 2] = n; }
        return 0;
    }
    case 0x09: return handle_close(c, w[0]);
    case 0x0c: {
        uint64_t k = q[0];
        q[1] = k == 1 || k == 6 || k == 0x12 ? 1 : k == 2 ? 24 : k == 5 ? 3 : k == 8 || k == 9 ? 64 : 0;
        return 0;
    }
    case 0x0d: case 0x07: return 0;
    case 0x11: return master == f ? -L_EINVAL : -L_EACCES;    /* how libdrm asks who the master is */
    case 0x1e: lock(&l); r = !master || master == f ? (master = f, 0) : -L_EBUSY; unlock(&l); return r;
    case 0x1f: lock(&l); r = master == f ? (master = NULL, 0) : -L_EINVAL; unlock(&l); return r;
    case 0x2d: {
        k_file *m = handle_get(c, w[0]);
        if (!m) return -L_ENOENT;
        r = k_fd_new(m, w[1] & O_L_CLOEXEC, 0);
        if (r < 0) return r;
        w[2] = (uint32_t)r;
        return 0;
    }
    case 0x2e: {
        k_file *m = k_fd((int32_t)w[2]);
        if (!m) return -L_EBADF;
        if (m->ops != &k_shm_ops) { k_put(m); return -L_EINVAL; }
        if ((r = handle_new(c, m)) < 0) return r;
        w[0] = (uint32_t)r;
        return 0;
    }
    case 0x3a: {                            /* wait for a picture */
        uint64_t n, when = next_picture(&n), each = 1000000000 / (uint64_t)MAX(screen.refresh, 1);
        uint32_t want = w[1];
        if (w[0] & 1 ? want : (int32_t)(want - (uint32_t)(n - 1)) > 0) {
            if (w[0] & 1 && want > 1) when += each * (want - 1);
            if (!(w[0] & 1)) when += each * (want - (uint32_t)n);
            if (K_WAIT(&pictures, when, false) == -L_EINTR) return -RESTART_AGAIN;
        } else when -= each;
        n = (when - (uint64_t)phase + each / 2) / each;
        w[0] = 0, w[1] = (uint32_t)n, q[1] = when / 1000000000, q[2] = when % 1000000000 / 1000;
        return 0;
    }
    case 0xA0: {
        static const uint32_t ids[] = { CRTC, CONNECTOR, ENCODER };
        w[8] = 0;
        for (int i = 0; i < 3; i++) give(q[1 + i], &w[9 + i], &ids[i], 1);
        w[12] = w[14] = 0, w[13] = w[15] = 8192;
        return 0;
    }
    case 0xA1: {
        if (w[3] != CRTC) return -L_ENOENT;
        mode_info m = mode();
        w[4] = (uint32_t)values[P_FB], w[5] = w[6] = 0, w[7] = 256, w[8] = 1;
        memcpy(&w[9], &m, sizeof m);
        return 0;
    }
    case 0xA2: if (w[3] != CRTC) return -L_ENOENT; return w[4] ? show(w[4]) : 0;
    case 0xA6: if (w[0] != ENCODER) return -L_ENOENT; w[1] = 5, w[2] = CRTC, w[3] = 1, w[4] = 0; return 0;
    case 0xA7: {                            /* struct drm_mode_get_connector: four addresses, then numbers */
        if (w[12] != CONNECTOR) return -L_ENOENT;
        static const uint32_t encoder = ENCODER; mode_info m = mode();
        if (q[1] && w[8]) k_copy((void *)q[1], &m, sizeof m);
        w[8] = 1;
        uint32_t ids[LEN(connector_props)]; uint64_t v[LEN(connector_props)];
        for (size_t i = 0; i < LEN(ids); i++) ids[i] = (uint32_t)connector_props[i], v[i] = values[ids[i]];
        if (q[3] && w[9] >= LEN(ids)) k_copy((void *)q[3], v, sizeof v);
        give(q[2], &w[9], ids, LEN(ids));
        give(q[0], &w[10], &encoder, 1);
        w[11] = ENCODER, w[13] = 16, w[14] = 1, w[15] = 1;           /* a built-in screen, connected */
        w[16] = (uint32_t)(screen.mm_width ? screen.mm_width : screen.width * 254 / 4600), w[17] = (uint32_t)(screen.mm_height ? screen.mm_height : screen.height * 254 / 4600), w[18] = 1;
        return 0;
    }
    case 0xAA: {
        uint32_t id = w[4];
        if (!id || id >= P_COUNT) return -L_ENOENT;
        w[5] = props[id].flags;
        memset(&w[6], 0, 32), strcpy((char *)&w[6], props[id].name);
        uint32_t room = w[14], rooms = w[15], n = (uint32_t)props[id].n;
        if (props[id].flags & ENUM) {
            static const char *const type[] = { "Overlay", "Primary", "Cursor" }, *const power[] = { "On", "Standby", "Suspend", "Off" };
            for (uint32_t i = 0; i < n; i++) {
                struct { uint64_t v; char name[32]; } e = { i, "" }; uint64_t v = i;
                strcpy(e.name, id == P_TYPE ? type[i] : power[i]);
                if (q[1] && rooms >= n) k_copy((void *)(q[1] + i * sizeof e), &e, sizeof e);
                if (q[0] && room >= n) k_copy((void *)(q[0] + i * 8), &v, 8);
            }
            w[14] = w[15] = n;
        } else { if (q[0] && room >= n && n) k_copy((void *)q[0], props[id].v, n * 8); w[14] = n, w[15] = 0; }
        return 0;
    }
    case 0xAB: if (w[2] == P_BRIGHTNESS) brightness = (int)q[0]; if (w[2] && w[2] < P_COUNT) values[w[2]] = q[0]; return 0;
    case 0xAC: {
        r = -L_ENOENT;
        lock(&l);
        for (blob *b = blobs; b; b = b->next) if (b->id == w[0]) { if (q[1] && w[1] >= b->n) k_copy((void *)q[1], b->data, b->n); w[1] = b->n, r = 0; break; }
        unlock(&l);
        return r;
    }
    case 0xAE: return add_fb(c, w[1], w[2], 0x34325258, w[6], w[3], 0, &w[0]);
    case 0xAF: return remove_fb(w[0]);
    case 0xB0: r = show(w[1]); if (!r && (w[2] & 1)) tell(o, 2, q[2]); return r;
    case 0xB1: return 0;
    case 0xB2: {                            /* a buffer: height, width, bits, flags; handle, pitch, size */
        uint64_t pitch = ((uint64_t)w[1] * ((w[2] + 7) / 8) + 63) & ~63ull, size = UP(pitch * w[0]);
        if (!size || size > 1ull << 30) return -L_EINVAL;
        k_file *m = w[2] == 32 ? k_shm_picture("dmabuf", (int)w[1], (int)w[0], (int)pitch) : k_shm_new("dmabuf", size);
        if (!m) return -L_ENOMEM;
        if ((r = handle_new(c, m)) < 0) return r;
        w[4] = (uint32_t)r, w[5] = (uint32_t)pitch, q[3] = size;
        return 0;
    }
    case 0xB3: q[1] = (uint64_t)w[0] << 32; return 0;        /* where to map it from: card_map */
    case 0xB4: return handle_close(c, w[0]);
    case 0xB5: { uint32_t id = PLANE; give(q[0], &w[2], &id, 1); return 0; }
    case 0xB6: {
        if (w[0] != PLANE) return -L_ENOENT;
        static const uint32_t formats[] = { 0x34325258, 0x34325241, 0x34324258, 0x34324241 };     /* XR24 AR24 XB24 AB24 */
        w[1] = CRTC, w[2] = (uint32_t)values[P_FB], w[3] = 1, w[4] = 256;
        give(q[3], &w[5], formats, LEN(formats));
        return 0;
    }
    case 0xB7: return w[2] ? show(w[2]) : 0;
    case 0xB8: return add_fb(c, w[1], w[2], w[3], w[5], w[9], w[13], &w[0]);
    case 0xB9: {
        uint32_t id = w[5], kind = w[6]; const int *list; uint32_t n;
        if (id == PLANE && (kind == KIND_PLANE || !kind)) list = plane_props, n = LEN(plane_props);
        else if (id == CRTC && (kind == KIND_CRTC || !kind)) list = crtc_props, n = LEN(crtc_props);
        else if (id == CONNECTOR && (kind == KIND_CONNECTOR || !kind)) list = connector_props, n = LEN(connector_props);
        else return -L_ENOENT;
        uint32_t ids[16]; uint64_t v[16];
        for (uint32_t i = 0; i < n; i++) ids[i] = (uint32_t)list[i], v[i] = values[list[i]];
        if (q[1] && w[4] >= n) k_copy((void *)q[1], v, n * 8);
        give(q[0], &w[4], ids, n);
        return 0;
    }
    case 0xBA: if (w[2] == P_BRIGHTNESS) brightness = (int)q[0]; return 0;
    case 0xBC: return atomic(o, (uint8_t *)arg);
    case 0xBD: {
        if (w[2] > 65536) return -L_EINVAL;
        blob *b = malloc(sizeof *b + w[2]);
        if (!k_copy(b->data, (void *)q[0], w[2])) { free(b); return -L_EFAULT; }
        lock(&l);
        b->n = w[2], w[3] = b->id = next_blob++, b->next = blobs, blobs = b;
        unlock(&l);
        return 0;
    }
    case 0xBE: {
        blob *old = NULL;
        lock(&l);
        for (blob **b = &blobs; *b; b = &(*b)->next) if ((*b)->id == w[0]) { old = *b; *b = old->next; break; }
        unlock(&l);
        free(old);
        return old ? 0 : -L_ENOENT;
    }
    }
    if ((cmd & 0xFF) >= 0x40 && (cmd & 0xFF) < 0xA0) return -L_EINVAL;        /* of a certain maker's card */
    k_missing("screen ioctl", cmd, 0);
    return -L_EINVAL;
}
static int64_t card_map(k_file *f, uint64_t at, uint64_t len, int prot, uint64_t flags, uint64_t off) {
    k_file *m = handle_get(&((opened *)f->p)->c, (uint32_t)(off >> 32));
    if (!m) return -L_EINVAL;
    int64_t r = k_shm_ops.map(m, at, len, prot, flags, off & 0xFFFFFFFF);
    k_put(m);
    return r;
}
static int64_t card_read(k_file *f, void *to, uint64_t n, int64_t at) {
    opened *o = f->p;
    if (n < 32) return -L_EINVAL;
    if (!o->first && !k_blocking(f)) return -L_EAGAIN;
    if (K_WAIT(&o->q, 0, o->first != NULL) < 0) return -RESTART_AGAIN;
    lock(&l);
    event *e = o->first;
    if (e) o->first = e->next;
    unlock(&l);
    if (!e) return -L_EAGAIN;
    bool ok = k_copy(to, &e->type, 32);
    free(e);
    return ok ? 32 : -L_EFAULT;
}
static int card_poll(k_file *f, k_poll *w) { opened *o = f->p; if (w) w->add(w, &o->q); return o->first ? P_IN : 0; }
static void card_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 226 << 8 | (uint64_t)((opened *)f->p)->c.minor; }
static void card_close(k_file *f) {
    opened *o = f->p;
    lock(&l);
    if (master == f) master = NULL;
    unlock(&l);
    for (size_t i = 0; i < LEN(o->c.memory); i++) if (o->c.memory[i]) k_put(o->c.memory[i]);
    while (o->first) { event *e = o->first; o->first = e->next; free(e); }
    free(o);
}
static const k_ops card_ops = { .name = "/dev/dri/card0", .read = card_read, .poll = card_poll, .ioctl = card_ioctl, .map = card_map, .stat = card_stat, .close = card_close };
int64_t k_drm_open(int minor, k_file **out) {
    opened *o = calloc(1, sizeof *o);
    k_queue_init(&o->q);
    o->c.minor = minor;
    *out = k_file_new(&card_ops, o, 2);
    lock(&l);
    if (!master && !minor) master = *out;
    unlock(&l);
    return 0;
}
