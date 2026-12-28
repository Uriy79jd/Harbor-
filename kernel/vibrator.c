/* The vibrator: /dev/hdf_misc_vibrator, spoken to in the messages of OpenHarmony's own drivers (HDF). The app vibrates. */
#include "kernel.h"
#include "harbor.h"
#include <string.h>

enum { ONCE, EFFECT, STOP, INFO, MODULATED, IS_RUNNING };
static harbor_vibrate go;
static _Atomic uint64_t until;              /* when it will be quiet again */
void harbor_vibrator(harbor_vibrate f) { go = f; }
bool k_vibrator_there(void) { return go != NULL; }

static const struct { const char *name; int ms, strength, sharpness; } effects[] = {      /* the durations are those that the system's driver gives out */
    { "haptic.clock.timer", 2000, 100, 40 }, { "haptic.long_press.heavy", 80, 100, 30 }, { "haptic.long_press.medium", 80, 70, 40 }, { "haptic.long_press.light", 80, 45, 50 },
    { "haptic.fail", 60, 90, 80 }, { "haptic.charging", 100, 70, 30 }, { "haptic.slide.light", 10, 35, 70 }, { "haptic.threshold", 42, 60, 70 } };
static int64_t vibrate(int ms, int strength, int sharpness) {
    until = k_now() + (uint64_t)ms * 1000000;
    go(ms, strength, sharpness);
    return 0;
}
typedef struct { uint32_t in, in_used; uint64_t from; uint32_t out, out_used; uint64_t to; int32_t what; } message;
static int64_t answer(message *m, const void *p, uint32_t n) {
    if (m->out < n) return -L_EINVAL;
    m->out_used = n;
    return k_copy((void *)m->to, p, n) ? 0 : -L_EFAULT;
}
static int64_t vibrator_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    message m; uint32_t w[20] = { 0 };      /* each value takes a multiple of four bytes; a text comes with its length before it */
    if ((cmd & 0xFFFF) != ('b' << 8 | 1)) return (cmd & 0xFFFF) - ('b' << 8 | 3) < 4 ? 0 : -L_ENOTTY;      /* nothing ever happens there by itself to be told */
    if (!k_copy(&m, (void *)arg, sizeof m) || (m.in && !k_copy(w, (void *)m.from, MIN(m.in, sizeof w - 4)))) return -L_EFAULT;
    int64_t r = -L_EINVAL;
    switch (m.what) {
    case ONCE: if (w[0]) r = vibrate((int)MIN(w[0], 1800000), 80, 40); break;
    case EFFECT: for (size_t i = 0; i < LEN(effects); i++) if (!strcmp((char *)(w + 1), effects[i].name)) r = vibrate(effects[i].ms, effects[i].strength, effects[i].sharpness); break;
    case STOP: if (until > k_now()) go(0, 0, 0); until = 0, r = 0; break;
    case INFO: {
        struct { uint32_t n; bool strength, pitch; uint16_t strongest, weakest; int16_t highest, lowest; uint16_t pad; } i = { 10, true, true, 100, 1, 100, -100, 0 };
        r = answer(&m, &i, sizeof i);
        break;
    }
    case MODULATED: if (w[0]) r = vibrate((int)MIN(w[0], 1800000), (int)MIN(w[1] & 0xFFFF, 100), ((int16_t)w[2] + 100) / 2); break;
    case IS_RUNNING: { int32_t on = until > k_now(); r = answer(&m, &on, 4); break; }
    }
    if (!r && !k_copy((void *)arg, &m, sizeof m)) r = -L_EFAULT;
    return r;
}
static int vibrator_poll(k_file *f, k_poll *w) { return 0; }
static void vibrator_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 240 << 8; }
static const k_ops vibrator_ops = { .name = "/dev/hdf_misc_vibrator", .ioctl = vibrator_ioctl, .poll = vibrator_poll, .stat = vibrator_stat };
int64_t k_vibrator_open(k_file **out) { *out = k_file_new(&vibrator_ops, NULL, 2); return 0; }
