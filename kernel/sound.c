/* The sound card: /dev/snd/controlC0 and, to play and to record, /dev/snd/pcmC0D0p and pcmC0D0c, as Linux's sound system (ALSA) shows them to
 * programs. The system's own sound driver uses it. What it plays the app takes out with harbor_sound_take, and what the microphone hears it puts in
 * with harbor_sound_give, both from a thread of iOS that must not wait: they need no lock of ours. */
#include "kernel.h"
#include "harbor.h"
#include <sched.h>
#include <stdlib.h>
#include <string.h>

enum { PLAY, RECORD };
enum { OPEN, SETUP, PREPARED, RUNNING, XRUN, DRAINING, PAUSED };
/* Bytes: at most 116 ms of sound wait to be heard, at 44100 Hz in stereo. The system takes what the microphone hears in pieces of HEARD bytes (vendor/etc/audio/
 * audio_policy_config.xml), and its driver asks for a tenth of a second and refuses all if that comes to more. */
enum { STEP = 256, BUFFER = 20480, PERIOD_LEAST = 256, HEARD = 8192, EBADFD = 77 };

typedef struct {
    int way, rate, channels, frame;                             /* frame: bytes of one moment */
    _Atomic int state;
    k_queue q;
    k_file *memory; int16_t *ring;
    uint64_t size, period, boundary, avail_min, start_at, stop_at;      /* in frames */
    _Atomic uint64_t hw, appl;                                  /* how far the iPhone is, and how far the program; both begin again at the boundary */
    uint64_t triggered;
} stream;

static harbor_sound_switch turn;
static _Atomic(stream *) streams[2];
static _Atomic int inside[2];               /* threads of iOS that use a stream now */
static k_lock l = K_LOCK_INIT;              /* over calls to the app and what decides about them */
static _Atomic int volume[2] = { 100, 100 };

void harbor_sound(harbor_sound_switch f) { turn = f; }
bool k_sound_there(void) { return turn != NULL; }

static uint64_t ahead(const stream *s) {    /* frames that are in the buffer */
    uint64_t hw = s->hw, appl = s->appl;
    uint64_t a = s->way == PLAY ? hw : appl, b = s->way == PLAY ? appl : hw;
    return b >= a ? b - a : b + s->boundary - a;
}
static uint64_t avail(const stream *s) { uint64_t n = MIN(ahead(s), s->size); return s->way == PLAY ? s->size - n : n; }
static uint64_t further(const stream *s, uint64_t p, uint64_t n) { p += n; return p >= s->boundary ? p - s->boundary : p; }

/* ---- iOS's side ---- */
static void scaled(int16_t *to, const int16_t *from, size_t n, int v) {
    if (v == 100) memcpy(to, from, n * 2); else for (size_t i = 0; i < n; i++) to[i] = (int16_t)(from[i] * v / 100);
}
void harbor_sound_take(int16_t *to, int frames, int channels) {
    size_t done = 0;
    inside[PLAY]++;
    stream *s = streams[PLAY];
    int st = s ? s->state : OPEN;
    if (s && (st == RUNNING || st == DRAINING) && (!to || s->channels == channels)) {
        uint64_t hw = s->hw, n = MIN(ahead(s), (uint64_t)frames), at = hw % s->size, first = MIN(n, s->size - at);
        if (to) {
            scaled(to, s->ring + at * (uint64_t)s->channels, first * (uint64_t)s->channels, volume[PLAY]);
            scaled(to + first * (uint64_t)s->channels, s->ring, (n - first) * (uint64_t)s->channels, volume[PLAY]);
        }
        done = n, s->hw = further(s, hw, n);
        if (st == DRAINING ? !ahead(s) : avail(s) >= s->stop_at) atomic_compare_exchange_strong(&s->state, &st, st == DRAINING ? SETUP : XRUN);
        if (avail(s) >= s->avail_min || s->state != RUNNING) k_wake(&s->q);
    }
    inside[PLAY]--;
    if (to) memset(to + done * (size_t)channels, 0, ((size_t)frames - done) * (size_t)channels * 2);
}
void harbor_sound_give(const int16_t *from, int frames, int channels) {
    inside[RECORD]++;
    stream *s = streams[RECORD];
    int st = s ? s->state : OPEN;
    if (s && st == RUNNING && (!from || s->channels == channels)) {
        uint64_t hw = s->hw, n = MIN(s->size - MIN(ahead(s), s->size), (uint64_t)frames), at = hw % s->size, first = MIN(n, s->size - at), c = (uint64_t)s->channels;
        if (from) scaled(s->ring + at * c, from, first * c, volume[RECORD]), scaled(s->ring, from + first * c, (n - first) * c, volume[RECORD]);
        else memset(s->ring + at * c, 0, first * c * 2), memset(s->ring, 0, (n - first) * c * 2);
        s->hw = further(s, hw, n);
        if (avail(s) >= s->stop_at) atomic_compare_exchange_strong(&s->state, &st, XRUN);
        if (avail(s) >= s->avail_min || s->state != RUNNING) k_wake(&s->q);
    }
    inside[RECORD]--;
}

/* ---- what the program does ---- */
/* The app plays or records while the stream runs. */
static void tell(stream *s) {
    lock(&l);
    int st = s->state;
    bool on = st == RUNNING || st == DRAINING || st == XRUN;    /* after a gap the program goes on at once */
    turn(s->way, on ? s->rate : 0, s->channels);
    unlock(&l);
}
/* From now on iOS's thread leaves the buffer alone. */
static void halt(stream *s, int state) {
    s->state = state;
    while (inside[s->way]) sched_yield();
    k_wake(&s->q);
}
static void start(stream *s) { s->triggered = k_now(), s->state = RUNNING, tell(s); }

/* ---- which sizes and rates go together: each value is a range, and what is known of one narrows the others ---- */
typedef struct { uint32_t min, max, openmin : 1, openmax : 1, integer : 1, empty : 1; } range;
enum { SAMPLE_BITS, FRAME_BITS, CHANNELS, RATE, PERIOD_TIME, PERIOD_SIZE, PERIOD_BYTES, PERIODS, BUFFER_TIME, BUFFER_SIZE, BUFFER_BYTES, TICK_TIME, RANGES };
typedef struct {
    uint32_t flags, mask[3][8], more_masks[5][8]; range r[RANGES], more_ranges[9];
    uint32_t wanted, changed, info, bits, rate_num, rate_den; uint64_t fifo; uint8_t reserved[64];
} hw_params;
_Static_assert(sizeof(hw_params) == 608, "as in Linux");

static int narrow(range *a, range b) {      /* 1 if it did, -1 if nothing is left */
    range old = *a;
    if (a->min < b.min) a->min = b.min, a->openmin = b.openmin; else if (a->min == b.min && b.openmin) a->openmin = 1;
    if (a->max > b.max) a->max = b.max, a->openmax = b.openmax; else if (a->max == b.max && b.openmax) a->openmax = 1;
    if (b.integer) a->integer = 1;
    if (a->integer) { if (a->openmin) a->min++, a->openmin = 0; if (a->openmax) a->max--, a->openmax = 0; }
    else if (!a->openmin && !a->openmax && a->min == a->max) a->integer = 1;
    if (a->min > a->max || (a->min == a->max && (a->openmin || a->openmax))) { a->empty = 1; return -1; }
    return memcmp(&old, a, sizeof old) != 0;
}
static uint32_t scale(uint64_t a, uint64_t b, uint64_t c, bool *rest) {
    if (!c) { *rest = false; return UINT32_MAX; }
    unsigned __int128 p = (unsigned __int128)a * b; uint64_t q = (uint64_t)(p / c);
    *rest = p % c != 0;
    if (q >= UINT32_MAX) { *rest = false; return UINT32_MAX; }
    return (uint32_t)q;
}
/* a * b / c, where any may be a range */
static range ratio(range a, range b, range c) {
    range r = { 0 }; bool rest;
    r.min = scale(a.min, b.min, c.max, &rest), r.openmin = rest || a.openmin || b.openmin || c.openmax;
    r.max = scale(a.max, b.max, c.min, &rest);
    if (rest) r.max++, r.openmax = 1; else r.openmax = r.max != UINT32_MAX && (a.openmax || b.openmax || c.openmin);
    return r;
}
static uint32_t least(range r) { return r.min + r.openmin; }
static range one(uint32_t v) { return (range){ .min = v, .max = v, .integer = 1 }; }
static int64_t refine(hw_params *p, int way) {
    const range limits[RANGES] = { [SAMPLE_BITS] = { 16, 16, .integer = 1 }, [FRAME_BITS] = { 16, 32, .integer = 1 }, [CHANNELS] = { 1, 2, .integer = 1 }, [RATE] = { 8000, 48000 },
        [PERIOD_TIME] = { 0, UINT32_MAX }, [PERIOD_SIZE] = { 0, UINT32_MAX }, [PERIOD_BYTES] = { PERIOD_LEAST, way == RECORD ? HEARD : BUFFER / 2 }, [PERIODS] = { 2, BUFFER / PERIOD_LEAST, .integer = 1 },
        [BUFFER_TIME] = { 0, UINT32_MAX }, [BUFFER_SIZE] = { 0, UINT32_MAX, .integer = 1 }, [BUFFER_BYTES] = { 2 * PERIOD_LEAST, BUFFER, .integer = 1 }, [TICK_TIME] = { 0, UINT32_MAX } };
    static const uint32_t masks[3] = { 1 << 0 | 1 << 3, 1 << 2, 1 << 0 };      /* interleaved, by memory or by calls; 16 bits; nothing special */
    enum { NO = RANGES, MILLION, EIGHT };
    static const uint8_t rules[][4] = {     /* first = second * third / fourth */
        { FRAME_BITS, SAMPLE_BITS, CHANNELS, NO }, { CHANNELS, FRAME_BITS, NO, SAMPLE_BITS }, { FRAME_BITS, PERIOD_BYTES, EIGHT, PERIOD_SIZE }, { FRAME_BITS, BUFFER_BYTES, EIGHT, BUFFER_SIZE },
        { RATE, PERIOD_SIZE, MILLION, PERIOD_TIME }, { RATE, BUFFER_SIZE, MILLION, BUFFER_TIME }, { PERIODS, BUFFER_SIZE, NO, PERIOD_SIZE },
        { PERIOD_SIZE, BUFFER_SIZE, NO, PERIODS }, { PERIOD_SIZE, PERIOD_BYTES, EIGHT, FRAME_BITS }, { PERIOD_SIZE, PERIOD_TIME, RATE, MILLION },
        { BUFFER_SIZE, PERIOD_SIZE, PERIODS, NO }, { BUFFER_SIZE, BUFFER_BYTES, EIGHT, FRAME_BITS }, { BUFFER_SIZE, BUFFER_TIME, RATE, MILLION },
        { PERIOD_BYTES, PERIOD_SIZE, FRAME_BITS, EIGHT }, { BUFFER_BYTES, BUFFER_SIZE, FRAME_BITS, EIGHT }, { PERIOD_TIME, PERIOD_SIZE, MILLION, RATE }, { BUFFER_TIME, BUFFER_SIZE, MILLION, RATE } };
    p->info = 1 | 2 | 0x100 | 0x10000 | 0x80000, p->fifo = 0, p->changed = 0;
    for (int i = 0; i < 3; i++) {
        bool other = p->mask[i][0] & ~masks[i];
        for (int j = 1; j < 8; j++) other |= p->mask[i][j] != 0, p->mask[i][j] = 0;
        if (other) p->changed |= 1u << i;
        if (!(p->mask[i][0] &= masks[i])) return -L_EINVAL;
    }
    #define NARROW(i, by) { int c_ = narrow(&p->r[i], by); if (c_ < 0) return -L_EINVAL; if (c_) again = true, p->changed |= 1u << (8 + (i)); }
    bool again = false;
    for (int i = 0; i < RANGES; i++) NARROW(i, limits[i])
    do {
        again = false;
        for (size_t k = 0; k < LEN(rules); k++) {
            range v[3];
            for (int j = 0; j < 3; j++) { int w = rules[k][j + 1]; v[j] = w == NO ? one(1) : w == MILLION ? one(1000000) : w == EIGHT ? one(8) : p->r[w]; }
            NARROW(rules[k][0], ratio(v[0], v[1], v[2]))
        }
        /* A period is a multiple of 256 frames, as with many real cards: so a length of time leaves one size, which programs count on. */
        range z = p->r[PERIOD_SIZE];
        z = (range){ .min = least(z) > UINT32_MAX - STEP ? UINT32_MAX : (least(z) + STEP - 1) / STEP * STEP, .max = z.max == UINT32_MAX ? z.max : (z.max - z.openmax) / STEP * STEP, .integer = 1 };
        NARROW(PERIOD_SIZE, z)
    } while (again);
    p->bits = 16;
    if (p->r[RATE].min == p->r[RATE].max) p->rate_num = p->r[RATE].min, p->rate_den = 1;
    p->wanted = 0;
    return 0;
}
static void drop_memory(stream *s) { if (s->memory) k_put(s->memory); s->memory = NULL, s->ring = NULL; }
static int64_t set_up(stream *s, hw_params *p) {
    if (s->state == RUNNING || s->state == DRAINING || s->state == PAUSED) return -EBADFD;
    int64_t e = refine(p, s->way);
    if (e) return e;
    halt(s, OPEN);
    drop_memory(s);
    s->rate = (int)least(p->r[RATE]), s->channels = (int)least(p->r[CHANNELS]), s->frame = s->channels * 2;
    s->period = least(p->r[PERIOD_SIZE]), s->size = least(p->r[BUFFER_SIZE]);
    if (!s->period || s->size < s->period || !(s->memory = k_shm_new("sound", UP(s->size * (uint64_t)s->frame)))) return -L_ENOMEM;
    s->ring = k_shm_memory(s->memory);
    for (s->boundary = s->size; s->boundary * 2 <= INT64_MAX - s->size;) s->boundary *= 2;
    s->hw = s->appl = 0, s->avail_min = s->period, s->start_at = 1, s->stop_at = s->size;
    s->state = SETUP;
    return 0;
}
static int64_t prepare(stream *s) {
    if (s->state == OPEN) return -EBADFD;
    halt(s, SETUP);
    s->hw = s->appl = 0;
    s->state = PREPARED;
    return 0;
}
/* The answer for a stream that cannot take or give sound now. */
static int64_t cannot(int state) { return state == XRUN ? -L_EPIPE : state == PREPARED || state == RUNNING || state == PAUSED ? 0 : -EBADFD; }
static int64_t transfer(k_file *f, stream *s, uint64_t at, uint64_t frames) {
    uint64_t done = 0; int64_t e = 0;
    if (s->way == RECORD && s->state == PREPARED && frames >= s->start_at) start(s);
    while (done < frames) {
        if ((e = cannot(s->state)) && !(s->way == RECORD && s->state == DRAINING && avail(s))) break;
        uint64_t n = MIN(avail(s), frames - done);
        if (!n) {
            if (!k_blocking(f)) { e = -L_EAGAIN; break; }
            if (K_WAIT(&s->q, 0, avail(s) || cannot(s->state)) < 0) { e = -RESTART_AGAIN; break; }
            continue;
        }
        uint64_t pos = s->appl % s->size, k = MIN(n, s->size - pos), b = (uint64_t)s->frame;
        void *ours = (char *)s->ring + pos * b, *theirs = (void *)(at + done * b);
        if (!(s->way == PLAY ? k_copy(ours, theirs, k * b) : k_copy(theirs, ours, k * b))) { e = -L_EFAULT; break; }
        s->appl = further(s, s->appl, k), done += k;
        if (s->way == PLAY && s->state == PREPARED && ahead(s) >= s->start_at) start(s);
    }
    return done ? (int64_t)done : e;
}
static int64_t drain(k_file *f, stream *s) {
    if (s->state == OPEN) return -EBADFD;
    if (s->way == RECORD) { bool on = s->state == RUNNING; halt(s, SETUP); if (on) tell(s); return 0; }
    if (s->state == PREPARED && ahead(s)) start(s);
    if (s->state == PAUSED) s->state = RUNNING, tell(s);
    int st = RUNNING;
    if (!atomic_compare_exchange_strong(&s->state, &st, DRAINING) && st != DRAINING) { halt(s, SETUP); tell(s); return 0; }
    if (!ahead(s)) halt(s, SETUP);
    if (s->state == DRAINING && !k_blocking(f)) return -L_EAGAIN;
    if (K_WAIT(&s->q, k_now() + 1000000000, s->state != DRAINING) < 0 && s->state == DRAINING) halt(s, SETUP);
    tell(s);
    return 0;
}
static void when(uint64_t *w, uint64_t t) { w[0] = t / 1000000000, w[1] = t % 1000000000; }

static void describe(void *p, int way) {
    struct { uint32_t device, sub; int32_t way, card; char id[64], name[80], subname[32]; int32_t class, subclass; uint32_t count, avail; uint8_t rest[80]; } *i = p;
    _Static_assert(sizeof *i == 288, "as in Linux");
    memset(i, 0, sizeof *i);
    i->way = way, strcpy(i->id, "iPhone"), strcpy(i->name, "iPhone"), strcpy(i->subname, "subdevice #0"), i->count = 1, i->avail = streams[way] ? 0 : 1;
}
static int64_t pcm_work(k_file *f, uint32_t nr, uint64_t *b) {
    stream *s = f->p; uint32_t *w = (uint32_t *)b;
    switch (nr) {
    case 0x00: w[0] = 2 << 16 | 0 << 8 | 15; return 0;
    case 0x01: describe(b, s->way); return 0;
    case 0x02: case 0x03: case 0x04: return 0;
    case 0x10: return refine((hw_params *)b, s->way);
    case 0x11: return set_up(s, (hw_params *)b);
    case 0x12: if (s->state == RUNNING || s->state == DRAINING) return -EBADFD; halt(s, OPEN); drop_memory(s); return 0;
    case 0x13:
        if (s->state == OPEN) return -EBADFD;
        if (!b[2]) return -L_EINVAL;
        s->avail_min = b[2], s->start_at = b[4], s->stop_at = b[5], b[8] = s->boundary;
        return 0;
    case 0x20: case 0x24:
        memset(b, 0, 152);
        w[0] = (uint32_t)s->state;
        when(b + 1, s->triggered), when(b + 3, k_now());
        if (s->state != OPEN) b[5] = s->appl, b[6] = s->hw, b[7] = ahead(s), b[8] = b[9] = avail(s);
        return 0;
    case 0x21: { int64_t e = s->state == DRAINING ? 0 : cannot(s->state); if (!e) b[0] = ahead(s); return e; }
    case 0x22: return s->state == DRAINING ? 0 : cannot(s->state);
    case 0x23: {
        uint32_t what = w[0];
        if (s->state != OPEN && !(what & 2) && b[9] < s->boundary) s->appl = b[9];
        if (!(what & 4) && b[10]) s->avail_min = b[10];
        memset(b + 1, 0, 128);
        w[2] = (uint32_t)s->state, b[2] = s->hw, when(b + 3, k_now()), b[9] = s->appl, b[10] = s->avail_min;
        return 0;
    }
    case 0x32: { uint32_t c = w[0]; if (s->state == OPEN || c >= (uint32_t)s->channels) return -L_EINVAL; b[1] = 0, w[4] = c * 16, w[5] = (uint32_t)s->channels * 16; return 0; }
    case 0x40: return prepare(s);
    case 0x41: { int64_t e = cannot(s->state); if (!e) s->appl = (uint64_t)s->hw; return e; }
    case 0x42: if (s->state != PREPARED || (s->way == PLAY && !ahead(s))) return s->state == PREPARED ? -L_EPIPE : -EBADFD; start(s); return 0;
    case 0x43: if (s->state == OPEN) return -EBADFD; halt(s, SETUP); tell(s); return 0;
    case 0x44: return drain(f, s);
    case 0x45:
        if (s->state != (w[0] ? RUNNING : PAUSED)) return -EBADFD;
        if (w[0]) halt(s, PAUSED); else s->state = RUNNING;
        tell(s);
        return 0;
    case 0x46: case 0x49: {                 /* back, or on, by some frames */
        int64_t e = cannot(s->state); if (e) return e;
        uint64_t n = MIN(b[0], (nr == 0x46) == (s->way == PLAY) ? ahead(s) : avail(s));
        s->appl = nr == 0x49 ? further(s, s->appl, n) : s->appl >= n ? s->appl - n : s->appl + s->boundary - n;
        b[0] = n;
        return 0;
    }
    case 0x47: return 0;
    case 0x48: if (s->state == RUNNING) halt(s, XRUN); return 0;
    case 0x50: case 0x51: {
        if (s->state == OPEN || (nr == 0x50) != (s->way == PLAY)) return -EBADFD;
        int64_t n = transfer(f, s, b[1], b[2]);
        b[0] = n > 0 ? (uint64_t)n : 0;
        return n < 0 ? n : 0;
    }
    }
    k_missing("sound ioctl", nr, 0);
    return -L_ENOTTY;
}
static int64_t call(k_file *f, uint64_t cmd, uint64_t arg, char kind, int64_t (*work)(k_file *, uint32_t, uint64_t *)) {
    uint64_t b[160] = { 0 }; uint64_t n = cmd >> 16 & 0x3FFF; uint32_t way = cmd >> 30 & 3;
    if ((char)(cmd >> 8) != kind || n > sizeof b) return -L_ENOTTY;
    if (kind == 'A' && (cmd & 0xFF) == 0x45) b[0] = (uint32_t)arg;          /* a pause: the value itself, not where it is */
    else if (n && !k_copy(b, (void *)arg, n)) return -L_EFAULT;      /* also where only an answer is expected: one of them says there where it was */
    int64_t r = work(f, cmd & 0xFF, b);
    if (r >= 0 && (way & 2) && !k_copy((void *)arg, b, n)) return -L_EFAULT;
    if (kind == 'A' && (cmd & 0xFF) == 0x50 && r >= 0 && !k_copy((void *)arg, b, 8)) return -L_EFAULT;
    return r;
}
static int64_t pcm_ioctl(k_file *f, uint64_t cmd, uint64_t arg) { return call(f, cmd, arg, 'A', pcm_work); }
static int64_t pcm_map(k_file *f, uint64_t at, uint64_t len, int prot, uint64_t flags, uint64_t off) {
    stream *s = f->p;
    return off || !s->memory ? -L_ENXIO : k_shm_ops.map(s->memory, at, len, prot, flags, 0);      /* the state is not given as memory; the C library then asks */
}
static int pcm_poll(k_file *f, k_poll *w) {
    stream *s = f->p;
    if (w) w->add(w, &s->q);
    int st = s->state, way = s->way == PLAY ? P_OUT : P_IN;
    return st == RUNNING || st == PREPARED || st == PAUSED ? avail(s) >= s->avail_min ? way : 0 : st == DRAINING ? 0 : way | P_ERR;
}
static void pcm_close(k_file *f) {
    stream *s = f->p;
    bool on = s->state != OPEN && s->state != SETUP;
    halt(s, OPEN);
    if (on) tell(s);
    streams[s->way] = NULL;
    while (inside[s->way]) sched_yield();
    drop_memory(s);
    free(s);
}
static void sound_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 116 << 8 | (f->p ? 16 + (uint64_t)((stream *)f->p)->way * 8 : 0); }
static const k_ops pcm_ops = { .name = "/dev/snd/pcm", .poll = pcm_poll, .ioctl = pcm_ioctl, .map = pcm_map, .stat = sound_stat, .close = pcm_close };

/* ---- the card itself, and its controls: those that the system's driver asks for. It refuses to play without the switches. ---- */
static const struct { char name[44]; int8_t way, onoff; } controls[] = {        /* way -1: kept, and without effect */
    { "Master Playback Volume", PLAY, 0 }, { "Master Playback Switch", PLAY, 1 }, { "PCM Playback Switch", PLAY, 1 }, { "PCM Switch", PLAY, 1 }, { "PCM Volume", -1, 0 },
    { "Mic Volume", RECORD, 0 }, { "Mic Capture Switch", RECORD, 1 }, { "Mic Switch", RECORD, 1 },
};
enum { CONTROLS = LEN(controls) };
static _Atomic int values[CONTROLS] = { 100, 1, 1, 1, 100, 100, 1, 1 };
static bool set_control(int i, int v) {
    bool other = atomic_exchange(&values[i], v) != v;
    for (int way = PLAY; way <= RECORD; way++) {
        int all = 100;
        for (int k = 0; k < CONTROLS; k++) if (controls[k].way == way) all = controls[k].onoff ? all * values[k] : all * values[k] / 100;
        volume[way] = all;
    }
    return other;
}
typedef struct { uint32_t number; int32_t where; uint32_t device, sub; char name[44]; uint32_t index; } element;
static int find(const element *e) {         /* by name if there is one: the system's driver says number 1 for both */
    for (int i = 0; i < CONTROLS; i++) if (*e->name ? !strncmp(e->name, controls[i].name, 44) : e->number == (uint32_t)i + 1) return i;
    return -1;
}
static void name(element *e, int i) { memset(e, 0, sizeof *e), e->number = (uint32_t)i + 1, e->where = 2, strcpy(e->name, controls[i].name); }
static int64_t card_work(k_file *f, uint32_t nr, uint64_t *b) {
    uint32_t *w = (uint32_t *)b; char *c = (char *)b; int i;
    switch (nr) {
    case 0x00: w[0] = 2 << 16 | 0 << 8 | 9; return 0;
    case 0x01: memset(b, 0, 376), strcpy(c + 8, "AudioPCI"), strcpy(c + 24, "Harbor"), strcpy(c + 40, "iPhone"), strcpy(c + 72, "iPhone"), strcpy(c + 168, "iPhone"); return 0;     /* the name is the one the image expects: vendor/etc/hdfconfig/alsa_adapter.json */
    case 0x10: {
        uint32_t from = w[0], room = w[1], n = 0;
        for (; from + n < CONTROLS && n < room; n++) { element e; name(&e, (int)(from + n)); if (!k_copy((void *)(b[2] + n * sizeof e), &e, sizeof e)) return -L_EFAULT; }
        w[2] = n, w[3] = CONTROLS;
        return 0;
    }
    case 0x11: if ((i = find((element *)b)) < 0) return -L_ENOENT; memset(b, 0, 272), name((element *)b, i), w[16] = controls[i].onoff ? 1 : 2, w[17] = 3, w[18] = 2, w[19] = 0, b[10] = 0, b[11] = controls[i].onoff ? 1 : 100, b[12] = 1; return 0;
    case 0x12: if ((i = find((element *)b)) < 0) return -L_ENOENT; name((element *)b, i), b[9] = b[10] = (uint64_t)values[i]; return 0;
    case 0x13: if ((i = find((element *)b)) < 0) return -L_ENOENT; if (b[9] > (controls[i].onoff ? 1 : 100)) return -L_EINVAL; return set_control(i, (int)b[9]);
    case 0x14: case 0x15: case 0x32: return 0;
    case 0x16: return 0;
    case 0x20: case 0x40: case 0x43: w[0] = UINT32_MAX; return 0;      /* neither synthesizers nor MIDI */
    case 0x30: w[0] = (int32_t)w[0] < 0 ? 0 : UINT32_MAX; return 0;
    case 0x31: if (w[0] || w[1] || w[2] > 1) return w[0] || w[2] > 1 ? -L_ENXIO : -L_ENOENT; describe(b, (int)w[2]); return 0;
    case 0xD1: w[0] = 0; return 0;
    }
    k_missing("sound card ioctl", nr, 0);
    return -L_ENOTTY;
}
static int64_t card_ioctl(k_file *f, uint64_t cmd, uint64_t arg) { return call(f, cmd, arg, 'U', card_work); }
static int64_t card_read(k_file *f, void *to, uint64_t n, int64_t at) { return -L_EAGAIN; }     /* nothing changes by itself */
static int card_poll(k_file *f, k_poll *w) { return 0; }
static const k_ops card_ops = { .name = "/dev/snd/control", .read = card_read, .poll = card_poll, .ioctl = card_ioctl, .stat = sound_stat };

int64_t k_sound_open(int which, k_file **out) {     /* 0 the card, 1 to play, 2 to record */
    if (!turn) return -L_ENODEV;
    if (!which) { *out = k_file_new(&card_ops, NULL, 2); return 0; }
    stream *s = calloc(1, sizeof *s), *none = NULL;
    s->way = which - 1, s->state = OPEN, s->size = s->boundary = s->avail_min = 1;
    k_queue_init(&s->q);
    if (!atomic_compare_exchange_strong(&streams[s->way], &none, s)) { free(s); return -L_EBUSY; }
    *out = k_file_new(&pcm_ops, s, 2);
    return 0;
}
