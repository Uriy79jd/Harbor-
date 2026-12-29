/* Devices. */
#include "kernel.h"
#include <stdio.h>

uint32_t *k_shm_prot(k_file *f);
char *k_shm_name(k_file *f);
extern const k_ops k_token_ops;                                          /* token.c */

static int64_t null_read(k_file *f, void *to, uint64_t n, int64_t at) { return 0; }
static int64_t null_write(k_file *f, const void *p, uint64_t n, int64_t at) { return (int64_t)n; }
static int64_t null_seek(k_file *f, int64_t off, int how) { return 0; }
static void char_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = (uint64_t)f->p; }
static const k_ops null_ops = { .name = "/dev/null", .read = null_read, .write = null_write, .seek = null_seek, .stat = char_stat };
static int64_t zero_read(k_file *f, void *to, uint64_t n, int64_t at) { memset(to, 0, n); return (int64_t)n; }
static int64_t zero_map(k_file *f, uint64_t at, uint64_t len, int prot, uint64_t flags, uint64_t off) { return k_munmap(PROC->mem, 0, PAGE) < 0 ? -L_EINVAL : 0; }
static const k_ops zero_ops = { .name = "/dev/zero", .read = zero_read, .write = null_write, .seek = null_seek, .stat = char_stat };
static int64_t random_read(k_file *f, void *to, uint64_t n, int64_t at) { arc4random_buf(to, n); return (int64_t)n; }
static const k_ops random_ops = { .name = "/dev/urandom", .read = random_read, .write = null_write, .seek = null_seek, .stat = char_stat };

/* What a program says goes out a line at a time. */
typedef struct { int fd; } console;
static int64_t console_write(k_file *f, const void *p, uint64_t n, int64_t at) {
    char b[4096]; uint64_t k = MIN(n, sizeof b);
    memcpy(b, p, k);
    k_out((int)(uint64_t)f->p, b, k);
    return (int64_t)k;
}
static int64_t console_read(k_file *f, void *to, uint64_t n, int64_t at) { return 0; }
static int console_poll(k_file *f, k_poll *w) { return P_OUT; }
static void console_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->rdev = 1 << 8 | 11; }
/* The kernel's own messages, for who reads them: there are none, and a reader waits for the first. An empty answer would make it ask again and again. */
static int64_t kmsg_read(k_file *f, void *to, uint64_t n, int64_t at) {
    static k_queue never;                   /* nothing in it but who waits */
    static _Atomic bool ready; static k_lock l = K_LOCK_INIT;
    if (!k_blocking(f)) return -L_EAGAIN;
    lock(&l); if (!ready) k_queue_init(&never), ready = true; unlock(&l);
    K_WAIT(&never, 0, false);
    return -RESTART_AGAIN;
}
static const k_ops kmsg_ops = { .name = "/dev/kmsg", .read = kmsg_read, .write = console_write, .poll = console_poll, .stat = console_stat };
const k_ops k_console_ops = { .name = "/dev/console", .read = console_read, .write = console_write, .poll = console_poll, .stat = console_stat };

/* ---- memory to share by handing over a file: ashmem ---- */
int64_t k_shm_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    switch (cmd & 0xFFFF) {
    case 0x7701: { char n[64]; int i = 0; while (i < 63 && (n[i] = ((char *)arg)[i])) i++; n[i] = 0; strcpy(k_shm_name(f), n); return 0; }
    case 0x7702: strcpy((char *)arg, k_shm_name(f)); return 0;
    case 0x7703: return k_shm_resize(f, arg);
    case 0x7704: return (int64_t)f->size;
    case 0x7705: *k_shm_prot(f) = (uint32_t)arg; return 0;
    case 0x7706: return *k_shm_prot(f);
    case 0x6200: case 0x6201: return 0;     /* a buffer's: begin and end of looking at it, and its name */
    case 0x7707: case 0x7708: case 0x7709: case 0x770A: return 0;
    }
    return -L_ENOTTY;
}

/* Devices whose programs only want them to be there. */
static int64_t quiet_ioctl(k_file *f, uint64_t cmd, uint64_t arg) { k_missing(f->path ? f->path : "device", cmd, 0); return -L_ENOTTY; }
static int quiet_poll(k_file *f, k_poll *w) { return 0; }
static const k_ops quiet_ops = { .name = "device", .read = null_read, .write = null_write, .ioctl = quiet_ioctl, .poll = quiet_poll, .stat = char_stat };

typedef enum { NUL, ZERO, RANDOM, KMSG, TTY, ASHMEM, TOKEN, BINDER, HWBINDER, VNDBINDER, CARD, RENDER, INPUT0, INPUT1, CAMERA0, CAMERA1, BLUETOOTH, SOUND, SPEAKER, MICROPHONE, VIBRATOR, MOVIE, QUIET } device;
static const struct { const char *path; device d; } devices[] = {
    { "/dev/null", NUL }, { "/dev/zero", ZERO }, { "/dev/full", ZERO }, { "/dev/random", RANDOM }, { "/dev/urandom", RANDOM }, { "/dev/hwrng", RANDOM }, { "/dev/kmsg", KMSG }, { "/dev/tty", TTY }, { "/dev/console", TTY },
    { "/dev/ashmem", ASHMEM }, { "/dev/access_token_id", TOKEN }, { "/dev/binder", BINDER }, { "/dev/hwbinder", HWBINDER }, { "/dev/vndbinder", VNDBINDER }, { "/dev/cpu_dma_latency", QUIET }, { "/dev/dri/card0", CARD }, { "/dev/dri/renderD128", RENDER }, { "/dev/input/event0", INPUT0 }, { "/dev/input/event1", INPUT1 }, { "/dev/video0", CAMERA0 }, { "/dev/video1", CAMERA1 }, { "/dev/harbor-bluetooth", BLUETOOTH }, { "/dev/snd/controlC0", SOUND }, { "/dev/snd/pcmC0D0p", SPEAKER }, { "/dev/snd/pcmC0D0c", MICROPHONE }, { "/dev/hdf_misc_vibrator", VIBRATOR }, { "/dev/harbor-movie", MOVIE }, { "/dev/watchdog", QUIET }, { "/dev/block/vdd", QUIET },
};
static bool there(size_t i) { device d = devices[i].d; return d == CAMERA0 || d == CAMERA1 ? k_camera_there() : d >= SOUND && d <= MICROPHONE ? k_sound_there() : d == VIBRATOR ? k_vibrator_there() : d == MOVIE ? k_movie_there() : d != BLUETOOTH || k_bluetooth_there(); }
bool k_dev_known(const char *path) { for (size_t i = 0; i < LEN(devices); i++) if (!strcmp(devices[i].path, path)) return there(i); return false; }
void k_dev_list(const char *dir, void (*add)(void *, char, const char *), void *arg) {
    size_t l = strlen(dir);
    for (size_t i = 0; i < LEN(devices); i++) if (there(i) && !strncmp(devices[i].path, dir, l) && devices[i].path[l] == '/' && !strchr(devices[i].path + l + 1, '/')) add(arg, 'c', devices[i].path + l + 1);
}
int64_t k_dev_open(const char *path, uint32_t flags, k_file **out) {
    (void)zero_map;
    size_t i = 0;
    while (i < LEN(devices) && strcmp(devices[i].path, path)) i++;
    if (i == LEN(devices)) return -L_ENXIO;
    device d = devices[i].d;
    switch (d) {
    case NUL: *out = k_file_new(&null_ops, (void *)(1ull << 8 | 3), flags); break;
    case ZERO: *out = k_file_new(&zero_ops, (void *)(1ull << 8 | 5), flags); break;
    case RANDOM: *out = k_file_new(&random_ops, (void *)(1ull << 8 | 9), flags); break;
    case KMSG: *out = k_file_new(&kmsg_ops, (void *)3, flags); break;
    case TTY: *out = k_file_new(&k_console_ops, (void *)1, flags); break;
    case ASHMEM: *out = k_shm_new("dev/ashmem", 0); break;
    case TOKEN: *out = k_file_new(&k_token_ops, NULL, flags); break;
    case BINDER: case HWBINDER: case VNDBINDER: { int64_t r = k_binder_open((int)(d - BINDER), out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    case CARD: case RENDER: { int64_t r = k_drm_open(d == RENDER ? 128 : 0, out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    case INPUT0: case INPUT1: { int64_t r = k_input_open((int)(d - INPUT0), out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    case CAMERA0: case CAMERA1: { int64_t r = k_camera_open((int)(d - CAMERA0), out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    case BLUETOOTH: { int64_t r = k_bluetooth_open(out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    case SOUND: case SPEAKER: case MICROPHONE: { int64_t r = k_sound_open((int)(d - SOUND), out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    case VIBRATOR: { int64_t r = k_vibrator_open(out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    case MOVIE: { int64_t r = k_movie_open(out); if (r >= 0) (*out)->flags = flags & ~(uint32_t)O_L_CLOEXEC; return r; }
    default: *out = k_file_new(&quiet_ops, NULL, flags);
    }
    return 0;
}
