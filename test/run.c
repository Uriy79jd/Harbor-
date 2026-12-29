/* Run a program of OpenHarmony, or all of OpenHarmony, from a terminal:
 *   run SYSTEM ROOT [-t seconds] /system/bin/toybox echo hello
 *   run SYSTEM ROOT [-t seconds] boot */
#include "../kernel/harbor.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void out(void *user, int fd, const char *s, size_t n) { if (write(fd == 3 ? 2 : 1, s, n)) { } }

/* What was on the screen last, as a PPM picture. */
static void save_picture(const char *path) {
    harbor_frame f;
    if (!harbor_frame_get(&f, 0)) { printf("==== nothing on the screen\n"); return; }
    FILE *o = fopen(path, "wb");
    printf("==== screen: picture %llu, %dx%d\n", (unsigned long long)f.number, f.width, f.height);
    if (o && f.pixels) {
        fprintf(o, "P6 %d %d 255\n", f.width, f.height);
        for (int y = 0; y < f.height; y++) for (int x = 0; x < f.width; x++) { const unsigned char *p = (const unsigned char *)f.pixels + y * f.stride + x * 4; putc(p[f.swapped ? 0 : 2], o), putc(p[1], o), putc(p[f.swapped ? 2 : 0], o); }
    }
    if (o) fclose(o);
    harbor_frame_put(&f);
}

/* A camera that sees a circle, an arrow that points up with a spot to its right, and a line that moves; the front one sees it dark. */
static struct { volatile int w, h, fps; bool runs; } film[2];
static void *film_it(void *arg) {
    int which = (int)(size_t)arg;
    for (int n = 0;; n++) {
        int w = film[which].w, h = film[which].h, fps = film[which].fps;
        if (!w) { usleep(100000); continue; }
        uint8_t *y = malloc((size_t)(w * h * 3 / 2)), *uv = y + w * h; int m = w < h ? w : h;
        memset(uv, 128, (size_t)(w * h / 2));
        for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
            int dx = h / 2 - j, dy = i - w / 2, d = dx * dx + dy * dy, up = dy + m / 4;
            bool ring = d > m * m * 4 / 25 && d < m * m * 5 / 25, arrow = (up > 0 && up < m / 5 && abs(dx) < up) || (up >= m / 5 && up < m / 2 && abs(dx) < m / 20) || (abs(dy) < m / 20 && dx > m / 4 && dx < m / 3);
            y[j * w + i] = ring || arrow ? 230 : i / 8 == n % (w / 8) ? 16 : which ? 60 : 120;
            if (arrow) uv[j / 2 * w + (i & ~1) + 1] = 220;
        }
        harbor_camera_picture(which, y, (size_t)w, uv, (size_t)w, w, h);
        free(y);
        usleep((useconds_t)(1000000 / fps));
    }
    return NULL;
}
static void camera_switch(int which, int w, int h, int fps) {
    dprintf(2, "==== camera %d: %dx%d, %d a second\n", which, w, h, fps);
    film[which].h = h, film[which].fps = fps, film[which].w = w;
    if (!film[which].runs) { pthread_t t; film[which].runs = true; pthread_create(&t, NULL, film_it, (void *)(size_t)which); pthread_detach(t); }
}

/* A loudspeaker that writes down what it plays, in the file HARBOR_SOUND, and a microphone that hears a tone of 440 Hz. */
static volatile int rates[2], voices[2];
static void *sound_it(void *arg) {
    int slow = getenv("HARBOR_SLOW") ? atoi(getenv("HARBOR_SLOW")) : 1; FILE *f = fopen(getenv("HARBOR_SOUND"), "wb"); double at = 0;
    int16_t b[2 * 960];
    for (;; usleep((useconds_t)(10000 * slow))) for (int way = 0; way < 2; way++) {
        int rate = rates[way], c = voices[way], n = rate / 100;
        if (!rate) continue;
        if (!way) { harbor_sound_take(b, n, c); fwrite(b, (size_t)(2 * c), (size_t)n, f); fflush(f); continue; }
        for (int i = 0; i < n; i++, at += 440.0 / rate) for (int k = 0; k < c; k++) b[i * c + k] = (int16_t)((at - (int)at < 0.5 ? 1 : -1) * 8000);
        harbor_sound_give(b, n, c);
    }
    return NULL;
}
static void sound_switch(int record, int rate, int c) {
    static bool runs;
    dprintf(2, "==== sound: %s %d Hz, %d channels\n", record ? "record" : "play", rate, c);
    voices[record] = c, rates[record] = rate;
    if (!runs) { pthread_t t; runs = true; pthread_create(&t, NULL, sound_it, NULL); pthread_detach(t); }
}
static void vibrate(int ms, int strength, int sharpness) { dprintf(2, "==== vibrate %d ms, strength %d, sharpness %d\n", ms, strength, sharpness); }

/* An encoder for videos of plain grey, each picture whole: every 16 by 16 dots are the one byte 0x27, "as the mean of what is beside it". */
typedef struct { int width, height, count; } grey;
static uint8_t *bits_to; static int bits_at;
static void bits(uint32_t v, int n) { while (n--) { if (!(bits_at % 8)) bits_to[bits_at / 8] = 0; bits_to[bits_at / 8] |= (v >> n & 1) << (7 - bits_at % 8), bits_at++; } }
static void number(uint32_t v) { int n = 31 - __builtin_clz(v + 1); bits(0, n), bits(v + 1, n + 1); }
static void part(harbor_movie_picture *p, int type) { memcpy(p->to + p->bytes, "\0\0\0\1", 4), bits_to = p->to + p->bytes + 4, bits_at = 0, bits(type, 8); }
static void part_end(harbor_movie_picture *p) { bits(1, 1); while (bits_at % 8) bits(0, 1); p->bytes += 4 + bits_at / 8; }
static void *grey_begin(const harbor_movie *how) {
    dprintf(2, "==== a video of %dx%d, %d a second, %d bits a second, whole every %d\n", how->width, how->height, how->fps, how->bitrate, how->key_every);
    grey *g = calloc(1, sizeof *g); g->width = how->width, g->height = how->height; return g;
}
static bool grey_picture(void *movie, harbor_movie_picture *p) {
    grey *g = movie; int w = (g->width + 15) / 16, h = (g->height + 15) / 16;
    if (p->room < (uint32_t)(w * h + 64)) return false;
    if (!p->plane[0]) {
        part(p, 0x67), bits(66, 8), bits(0xC0, 8), bits(40, 8), number(0), number(0), number(2), number(1), bits(0, 1), number(w - 1), number(h - 1), bits(3, 2);
        bits(1, 1), number(0), number((16 * w - g->width) / 2), number(0), number((16 * h - g->height) / 2), bits(0, 1), part_end(p);
        part(p, 0x68), number(0), number(0), bits(0, 2), number(0), number(0), number(0), bits(0, 3), number(0), number(0), number(0), bits(0, 3), part_end(p);
        return true;
    }
    part(p, 0x65), number(0), number(7), number(0), bits(0, 4), number(g->count++ % 2), bits(0, 2), number(0);
    for (int i = 0; i < w * h; i++) bits(0x27, 8);
    part_end(p), p->key = true;
    if (g->count % 30 == 1) dprintf(2, "==== picture %d of the video, middle %d %d %d\n", g->count, p->plane[0][p->stride[0] * (g->height / 2) + g->width / 2], p->plane[1][p->stride[1] * (g->height / 4) + g->width / 4], p->plane[2][p->stride[2] * (g->height / 4) + g->width / 4]);
    return true;
}
static void grey_end(void *movie) { dprintf(2, "==== the video had %d pictures\n", ((grey *)movie)->count); free(movie); }

/* A Bluetooth device that measures a heart; it answers at once. */
static const uint8_t heart[6] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0xC6 };
static volatile bool looks, tells;
#define UUID(v) { 0xFB, 0x34, 0x9B, 0x5F, 0x80, 0, 0, 0x80, 0, 0x10, 0, 0, (v) & 0xFF, (v) >> 8, 0, 0 }
static const harbor_gatt offers[] = { { 1, 0, UUID(0x1800) }, { 2, 2, UUID(0x2A00) }, { 1, 0, UUID(0x180D) }, { 2, 0x10, UUID(0x2A37) }, { 3, 0, UUID(0x2902) }, { 2, 8, UUID(0x2A39) } };
static void *beat(void *arg) {
    static const uint8_t ad[] = { 2, 1, 6, 3, 2, 0x0D, 0x18, 11, 9, 'T', 'e', 's', 't', ' ', 'h', 'e', 'a', 'r', 't' };
    for (uint8_t v[2] = { 0, 60 };; usleep(300000)) { if (looks) harbor_radio_seen(heart, true, -50, ad, sizeof ad); if (tells) v[1]++, harbor_radio_news(heart, 3, v, 2); }
    return NULL;
}
static void radio_scan(bool on) { static bool runs; printf("==== radio: looking %d\n", on); looks = on; if (!runs) { pthread_t t; runs = true; pthread_create(&t, NULL, beat, NULL); pthread_detach(t); } }
static void radio_connect(const uint8_t a[6]) { printf("==== radio: connect\n"); if (memcmp(a, heart, 6)) harbor_radio_gone(a); else harbor_radio_connected(a, offers, 6); }
static void radio_disconnect(const uint8_t a[6]) { printf("==== radio: disconnect\n"); tells = false; }
static void radio_read(const uint8_t a[6], int e) { printf("==== radio: read %d\n", e); harbor_radio_answer(a, e, e == 1 ? 0 : 2, (const uint8_t *)"Test heart", 10); }
static void radio_write(const uint8_t a[6], int e, const uint8_t *d, size_t n, bool answer) { printf("==== radio: write %d, %zu bytes, first %d\n", e, n, n ? *d : -1); if (answer) harbor_radio_answer(a, e, 0, NULL, 0); }
static void radio_notify(const uint8_t a[6], int e, bool on) { printf("==== radio: notify %d %d\n", e, on); tells = on; harbor_radio_answer(a, e, 0, NULL, 0); }

/* A hand from outside: while the system runs, a file named by HARBOR_HAND can say what to do, a line each: "drag X Y X2 Y2 MS", "button CODE",
 * "pinch X Y FROM TO MS" (two fingers, so far apart), "picture", "list", or "run PROGRAM ARGUMENTS". It is removed once it is read. */
static void hand(const char *path, const char *picture) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[1024]; unlink(path);
    while (fgets(line, sizeof line, f)) {
        int x, y, x2, y2, ms, code;
        line[strcspn(line, "\n")] = 0;
        if (sscanf(line, "drag %d %d %d %d %d", &x, &y, &x2, &y2, &ms) == 5) {
            int n = ms / 20 + 1;
            harbor_touch(0, 0, x, y);
            for (int i = 1; i <= n; i++) { usleep((useconds_t)(ms * 1000 / n)); if (x != x2 || y != y2) harbor_touch(0, 1, x + (x2 - x) * i / n, y + (y2 - y) * i / n); }
            harbor_touch(0, 2, x2, y2);
        } else if (sscanf(line, "pinch %d %d %d %d %d", &x, &y, &x2, &y2, &ms) == 5) {
            int n = ms / 20 + 1;
            harbor_touch(0, 0, x, y - x2 / 2), harbor_touch(1, 0, x, y + x2 / 2);
            for (int i = 1; i <= n; i++) { usleep((useconds_t)(ms * 1000 / n)); int d = (x2 + (y2 - x2) * i / n) / 2; harbor_touch(0, 1, x, y - d), harbor_touch(1, 1, x, y + d); }
            harbor_touch(0, 2, x, y - y2 / 2), harbor_touch(1, 2, x, y + y2 / 2);
        } else if (sscanf(line, "button %d", &code) == 1) { harbor_button(code, true); usleep(100000); harbor_button(code, false); }
        else if (!strcmp(line, "picture") && picture) save_picture(picture);
        else if (!strcmp(line, "list")) { static char list[1 << 20]; harbor_list(list, sizeof list); printf("==== list\n%s==== end\n", list); }
        else if (!strncmp(line, "run ", 4)) {
            const char *args[32]; int n = 0; char why[256] = "";
            for (char *w = strtok(line + 4, " "); w && n < 31; w = strtok(NULL, " ")) args[n++] = w;
            args[n] = NULL;
            if (n && harbor_start(args[0], args, why, sizeof why) < 0) fprintf(stderr, "%s\n", why);
        }
    }
    fclose(f);
}

static void *sampler(void *none) { for (;;) usleep(7000), harbor_sample(); return none; }

int main(int argc, char **argv) {
    char why[256] = ""; int seconds = 0, i = 3;
    if (argc > 5 && !strcmp(argv[3], "-t")) seconds = atoi(argv[4]), i = 5;
    if (argc <= i) { fprintf(stderr, "run SYSTEM ROOT [-t seconds] PROGRAM [ARGUMENTS] | boot\n"); return 2; }
    if (!harbor_init(argv[1], argv[2], out, NULL, why, sizeof why)) { fprintf(stderr, "%s\n", why); return 1; }
    if (getenv("HARBOR_SOUND")) harbor_sound(sound_switch), harbor_vibrator(vibrate);
    static const harbor_movie_maker maker = { grey_begin, grey_picture, grey_end };
    if (getenv("HARBOR_CAMERA")) harbor_movies(&maker);
    int code;
    static char text[1 << 20];
    if (!strcmp(argv[i], "boot")) {
        int w, h;
        if (getenv("HARBOR_SCREEN") && sscanf(getenv("HARBOR_SCREEN"), "%dx%d", &w, &h) == 2) harbor_screen(w, h, 60);
        if (getenv("HARBOR_CAMERA")) harbor_cameras(camera_switch);
        static const harbor_radio radio = { radio_scan, radio_connect, radio_disconnect, radio_read, radio_write, radio_notify };
        if (getenv("HARBOR_BLUETOOTH")) harbor_bluetooth(&radio);
        const char *first[] = { "/system/bin/toybox", "uname", "-a", NULL };       /* as the app does */
        int pid = harbor_start(first[0], first, why, sizeof why);
        printf("==== the first program ended with %d\n", pid < 0 ? pid : harbor_wait(pid, 20000));
        if (harbor_boot(why, sizeof why) < 0) { fprintf(stderr, "%s\n", why); return 1; }
        if (getenv("HARBOR_SETTLE")) harbor_settle("America/Detroit", "en-Latn-US", false, why, sizeof why);
        if (getenv("HARBOR_SAMPLE")) { pthread_t t; pthread_create(&t, NULL, sampler, NULL); }
        for (int ms = 0; (code = harbor_wait(1, -1)) == 124 && ms < seconds * 1000; ms += 100) { usleep(100000); if (ms % 20000 == 19900 && getenv("HARBOR_PICTURE")) save_picture(getenv("HARBOR_PICTURE")); if (getenv("HARBOR_HAND")) hand(getenv("HARBOR_HAND"), getenv("HARBOR_PICTURE")); }
        if (getenv("HARBOR_PICTURE")) save_picture(getenv("HARBOR_PICTURE"));
        uint64_t m[4]; harbor_memory(m);
        harbor_sampled(text, sizeof text);
        if (*text) printf("==== what busy threads did, in shares of one core\n%s", text);
        harbor_uses(text, sizeof text);
        printf("==== address space goes to\n%s", text);
        harbor_list(text, sizeof text);
        printf("==== running: %d, address space %llu MB (code %llu, closed %llu, writable %llu)\n%s", harbor_running(), (unsigned long long)m[0] >> 20, (unsigned long long)m[1] >> 20, (unsigned long long)m[2] >> 20, (unsigned long long)m[3] >> 20, text);
    } else {
        int pid = harbor_start(argv[i], (const char *const *)argv + i, why, sizeof why);
        if (pid < 0) { fprintf(stderr, "%s\n", why); return 1; }
        code = harbor_wait(pid, seconds * 1000);
    }
    fflush(stdout);
    harbor_missing(text, sizeof text);
    if (*text && (getenv("HARBOR_VERBOSE") || !strcmp(argv[i], "boot"))) fprintf(stderr, "==== not there:\n%s", text);
    _exit(code);
}
