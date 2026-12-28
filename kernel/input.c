/* The touch screen and the buttons: /dev/input/event0 and event1. */
#include "kernel.h"
#include "harbor.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { EV_SYN, EV_KEY, EV_REL, EV_ABS };
enum { TOUCH = 0x14a, ABS_X = 0, ABS_Y = 1, SLOT = 0x2f, POS_X = 0x35, POS_Y = 0x36, TRACK = 0x39, FINGERS = 10 };
typedef struct { uint64_t when; uint16_t type, code; int32_t value; } event;
typedef struct opened { struct opened *next; int which; bool wall; k_queue q; event e[1024]; unsigned in, out; } opened;
static opened *all;
static k_lock l = K_LOCK_INIT;
static struct { int id, x, y; } finger[FINGERS] = { [0 ... FINGERS - 1] = { -1, 0, 0 } };
static int slot, next_id = 1, down, width = 720, height = 1280;
static uint8_t keys[96];                    /* a bit for each that is held */
static const int buttons[] = { 114, 115, 116, 158, 172, 640 };        /* quieter, louder, power, back, home, recent apps */
static const char *const names[] = { "Harbor touch screen", "Harbor buttons" };

void k_input_size(int w, int h) { width = w, height = h; }

static void put(int which, const event *e, int n) {        /* with l held */
    for (opened *o = all; o; o = o->next) if (o->which == which) for (int i = 0; i < n && o->in - o->out < LEN(o->e); i++) o->e[o->in++ % LEN(o->e)] = e[i];
}
static void wake(int which) {
    lock(&l);
    for (opened *o = all; o; o = o->next) if (o->which == which) k_wake(&o->q);
    unlock(&l);
}
void harbor_touch(int f, int phase, int x, int y) {
    if (f < 0 || f >= FINGERS) return;
    event e[12]; int n = 0; uint64_t now = k_now();
#define ADD(t, c, v) (e[n++] = (event){ now, t, c, v })
    x = MAX(0, MIN(x, width - 1)), y = MAX(0, MIN(y, height - 1));
    lock(&l);
    if (phase ? finger[f].id < 0 : finger[f].id >= 0) { unlock(&l); return; }
    if (slot != f) ADD(EV_ABS, SLOT, slot = f);
    if (phase == 2) { finger[f].id = -1; ADD(EV_ABS, TRACK, -1); if (!--down) ADD(EV_KEY, TOUCH, 0); }
    else {
        if (!phase) { ADD(EV_ABS, TRACK, finger[f].id = next_id++ & 0xFFFF); if (!down++) ADD(EV_KEY, TOUCH, 1); }
        if (!phase || finger[f].x != x) ADD(EV_ABS, POS_X, x);
        if (!phase || finger[f].y != y) ADD(EV_ABS, POS_Y, y);
        finger[f].x = x, finger[f].y = y;
        if (!f) ADD(EV_ABS, ABS_X, x), ADD(EV_ABS, ABS_Y, y);
    }
    ADD(EV_SYN, 0, 0);
    put(0, e, n);
    unlock(&l);
    wake(0);
}
void harbor_button(int code, bool pressed) {
    bool known = false;
    for (size_t i = 0; i < LEN(buttons); i++) known |= buttons[i] == code;
    if (!known) return;
    event e[2] = { { k_now(), EV_KEY, (uint16_t)code, pressed }, { k_now(), EV_SYN, 0, 0 } };
    lock(&l);
    if (pressed) keys[code / 8] |= (uint8_t)(1 << code % 8); else keys[code / 8] &= (uint8_t)~(1 << code % 8);
    put(1, e, 2);
    unlock(&l);
    wake(1);
}

static int64_t input_read(k_file *f, void *to, uint64_t n, int64_t at) {
    opened *o = f->p; uint64_t done = 0;
    if (n < 24) return -L_EINVAL;
    if (o->in == o->out && !k_blocking(f)) return -L_EAGAIN;
    if (K_WAIT(&o->q, 0, o->in != o->out) < 0) return -RESTART_AGAIN;
    uint64_t w = k_wall();
    uint64_t wall = w - k_now();
    for (; n - done >= 24; done += 24) {
        lock(&l);
        bool any = o->in != o->out; event e = any ? o->e[o->out++ % LEN(o->e)] : (event){ 0 };
        unlock(&l);
        if (!any) break;
        if (o->wall) e.when += wall;
        struct { uint64_t sec, usec; uint16_t type, code; int32_t value; } out = { e.when / 1000000000, e.when % 1000000000 / 1000, e.type, e.code, e.value };
        if (!k_copy((char *)to + done, &out, 24)) return -L_EFAULT;
    }
    return (int64_t)done;
}
static int64_t input_write(k_file *f, const void *p, uint64_t n, int64_t at) { return (int64_t)n; }
static int input_poll(k_file *f, k_poll *w) { opened *o = f->p; if (w) w->add(w, &o->q); return o->in != o->out ? P_IN : 0; }

static int64_t input_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    opened *o = f->p; int nr = (int)(cmd & 0xFF); uint64_t room = cmd >> 16 & 0x3FFF;
    uint8_t b[96] = { 0 }; uint64_t n = 0;
#define SET(bit) (b[(bit) / 8] |= (uint8_t)(1 << (bit) % 8))
    if ((cmd >> 8 & 0xFF) != 'E') return -L_ENOTTY;
    if (nr == 0x01) { uint32_t v = 0x10001; memcpy(b, &v, n = 4); }
    else if (nr == 0x02) { uint16_t v[4] = { 6, 0x4842, (uint16_t)(1 + o->which), 1 }; memcpy(b, v, n = 8); }
    else if (nr == 0x06) { n = strlen(names[o->which]) + 1; memcpy(b, names[o->which], n); }
    else if (nr == 0x07) { n = 14; memcpy(b, "harbor/input0", 14); b[12] = (uint8_t)('0' + o->which); }
    else if (nr == 0x08) return -L_ENOENT;
    else if (nr == 0x09) { if (!o->which) SET(1); n = 8; }          /* a screen one touches */
    else if (nr == 0x0a) {
        uint32_t code; int32_t v[FINGERS];
        if (!k_copy(&code, (void *)arg, 4)) return -L_EFAULT;
        lock(&l);
        for (int i = 0; i < FINGERS; i++) v[i] = code == TRACK ? finger[i].id : code == POS_X ? finger[i].x : code == POS_Y ? finger[i].y : 0;
        unlock(&l);
        return k_copy((void *)(arg + 4), v, MIN(sizeof v, room - 4)) ? 0 : -L_EFAULT;
    } else if (nr == 0x18) { if (o->which) memcpy(b, keys, sizeof keys); else if (down) SET(TOUCH); n = 96; }
    else if (nr >= 0x19 && nr <= 0x1b) n = 8;
    else if (nr >= 0x20 && nr < 0x40) {
        int type = nr - 0x20;
        n = type == EV_KEY ? 96 : 8;
        if (!type) { SET(EV_SYN); SET(EV_KEY); if (!o->which) SET(EV_ABS); }
        else if (type == EV_KEY) { if (o->which) for (size_t i = 0; i < LEN(buttons); i++) SET(buttons[i]); else SET(TOUCH); }
        else if (type == EV_ABS && !o->which) { SET(ABS_X); SET(ABS_Y); SET(SLOT); SET(POS_X); SET(POS_Y); SET(TRACK); }
    } else if (nr >= 0x40 && nr < 0x80) {
        int code = nr - 0x40; int32_t v[6] = { 0 };
        if (o->which) return -L_EINVAL;
        if (code == ABS_X || code == POS_X) v[0] = finger[0].x, v[2] = width - 1, v[5] = 18;
        else if (code == ABS_Y || code == POS_Y) v[0] = finger[0].y, v[2] = height - 1, v[5] = 18;
        else if (code == SLOT) v[0] = slot, v[2] = FINGERS - 1;
        else if (code == TRACK) v[2] = 65535;
        memcpy(b, v, n = 24);
    } else if (nr == 0x90 || nr == 0x91) return 0;
    else if (nr == 0xa0) { int32_t c; if (!k_copy(&c, (void *)arg, 4)) return -L_EFAULT; o->wall = c == 0; return 0; }
    else { k_missing("input ioctl", cmd, 0); return -L_EINVAL; }
    n = MIN(n, room);
    return k_copy((void *)arg, b, n) ? (int64_t)n : -L_EFAULT;
}
static void input_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 13 << 8 | (64 + (uint64_t)((opened *)f->p)->which); }
static void input_close(k_file *f) {
    opened *o = f->p;
    lock(&l);
    for (opened **q = &all; *q; q = &(*q)->next) if (*q == o) { *q = o->next; break; }
    unlock(&l);
    free(o);
}
static const k_ops input_ops = { .name = "/dev/input/event", .read = input_read, .write = input_write, .poll = input_poll, .ioctl = input_ioctl, .stat = input_stat, .close = input_close };
int64_t k_input_open(int which, k_file **out) {
    opened *o = calloc(1, sizeof *o);
    o->which = which, o->wall = true;
    k_queue_init(&o->q);
    lock(&l);
    o->next = all, all = o;
    unlock(&l);
    *out = k_file_new(&input_ops, o, 2);
    return 0;
}
