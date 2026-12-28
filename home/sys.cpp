#include "sys.h"
#include <pthread.h>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_THREAD_LOCALS
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include "stb_image.h"
#pragma clang diagnostic pop
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>


void say(const char *form, ...)
{
    char t[1200];
    va_list a;
    va_start(a, form);
    int n = snprintf(t, sizeof t, "<6>harbor_home: ");
    vsnprintf(t + n, sizeof t - (size_t)n, form, a);
    va_end(a);
    int f = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (f < 0) { fprintf(stderr, "%s\n", t + 3); return; }
    if (write(f, t, strlen(t)) < 0) { }
    close(f);
}

double seconds()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

bool read_file(const char *path, char *out, size_t cap)
{
    int f = open(path, O_RDONLY | O_CLOEXEC);
    size_t n = 0;
    if (f >= 0) {
        for (ssize_t k; n + 1 < cap && (k = read(f, out + n, cap - 1 - n)) > 0;) n += (size_t)k;
        close(f);
    }
    out[n] = 0;
    return f >= 0;
}

bool device(const char *name, char *out, size_t cap)
{
    char path[96];
    snprintf(path, sizeof path, PLACES "/sys/class/harbor/%s", name);
    if (!read_file(path, out, cap)) return false;
    for (size_t n = strlen(out); n && out[n - 1] == '\n';) out[--n] = 0;
    return true;
}

void set_device(const char *name, const char *text)
{
    char path[96];
    snprintf(path, sizeof path, PLACES "/sys/class/harbor/%s", name);
    int f = open(path, O_WRONLY | O_CLOEXEC);
    if (f < 0) return;
    if (write(f, text, strlen(text)) < 0) { }
    close(f);
}

void set_level(const char *name, float v)
{
    char t[24];
    snprintf(t, sizeof t, "%.3f", (double)v);
    set_device(name, t);
}

void buzz(const char *kind) { if (choice.buzz) set_device("haptic", kind); }

bool write_file(const char *path, const void *data, size_t n)
{
    int f = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (f < 0) return false;
    const char *p = (const char *)data;
    while (n) { ssize_t k = write(f, p, n); if (k <= 0) break; p += k; n -= (size_t)k; }
    close(f);
    return !n;
}

char *whole_file(const char *path, size_t *n, size_t most)
{
    struct stat s;
    int f = open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0) return nullptr;
    size_t cap = !fstat(f, &s) && s.st_size > 0 ? (size_t)s.st_size + 1 : 65536;
    if (cap > most) cap = most;
    char *t = (char *)malloc(cap + 1);
    size_t have = 0;
    for (ssize_t k; t && have < cap && (k = read(f, t + have, cap - have)) > 0;) have += (size_t)k;
    close(f);
    if (t) t[have] = 0;
    if (n) *n = have;
    return t;
}

struct Work { void (*f)(void *); void *what; };
static void *working(void *p) { Work w = *(Work *)p; free(p); w.f(w.what); return nullptr; }
void work(void (*f)(void *), void *what)
{
    Work *w = (Work *)malloc(sizeof *w);
    *w = { f, what };
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 1 << 20);
    pthread_t t;
    if (pthread_create(&t, &a, working, w)) { free(w); f(what); }
    pthread_attr_destroy(&a);
}

Pixels read_picture(const uint8_t *data, size_t n, int most)
{
    Pixels p = { nullptr, 0, 0 };
    int parts, w = 0, h = 0;
    if (!stbi_info_from_memory(data, (int)n, &w, &h, &parts) || (long)w * h > 40000000) return p;
    p.data = stbi_load_from_memory(data, (int)n, &p.w, &p.h, &parts, 4);
    while (p.data && (p.w > most || p.h > most) && p.w > 1 && p.h > 1) {       /* half as large, until it fits */
        int a = p.w / 2, b = p.h / 2;
        for (int y = 0; y < b; y++) for (int x = 0; x < a; x++) for (int c = 0; c < 4; c++) {
            const uint8_t *q = p.data + (y * 2 * p.w + x * 2) * 4 + c;
            p.data[(y * a + x) * 4 + c] = (uint8_t)((q[0] + q[4] + q[p.w * 4] + q[p.w * 4 + 4] + 2) / 4);
        }
        p.w = a; p.h = b;
    }
    return p;
}

Pixels read_picture_file(const char *path, int most)
{
    size_t n = 0;
    char *t = whole_file(path, &n, 60u << 20);
    if (!t) return { nullptr, 0, 0 };
    Pixels p = read_picture((const uint8_t *)t, n, most);
    free(t);
    return p;
}

/* ---- OpenHarmony ---- */

Service services[128];
int nservices;

static int by_name(const void *a, const void *b) { return strcmp(((const Service *)a)->name, ((const Service *)b)->name); }

void find_services()
{
    static Service found[128];
    int n = 0;
    DIR *d = opendir(PLACES "/proc");
    if (!d) return;
    for (dirent *e; (e = readdir(d)) && n < 128;) {
        int pid = atoi(e->d_name);
        if (pid < 2) continue;
        char path[64], t[1024];
        snprintf(path, sizeof path, PLACES "/proc/%d/cmdline", pid);
        int f = open(path, O_RDONLY | O_CLOEXEC);
        if (f < 0) continue;
        ssize_t k = read(f, t, sizeof t - 1);
        close(f);
        if (k <= 0) continue;
        t[k] = 0;
        const char *first = t, *slash = strrchr(first, '/'), *name = slash ? slash + 1 : first;
        const char *more = first + strlen(first) + 1 < t + k ? first + strlen(first) + 1 : "";
        if (!strcmp(name, "harbor_home")) continue;
        if (!strcmp(name, "sa_main") && *more) name = (slash = strrchr(more, '/')) ? slash + 1 : more;       /* a service in a library: its settings file names it */
        Service &s = found[n];
        snprintf(s.name, sizeof s.name, "%s", name);
        if (char *dot = strstr(s.name, ".json")) *dot = 0;
        s.pid = pid;
        s.threads = 1;
        snprintf(path, sizeof path, PLACES "/proc/%d/status", pid);
        if (read_file(path, t, sizeof t)) {
            if (strstr(t, "PPid:\t0\n")) continue;
            if (const char *q = strstr(t, "Threads:")) s.threads = atoi(q + 8);
        }
        n++;
    }
    closedir(d);
    qsort(found, (size_t)n, sizeof *found, by_name);
    memcpy(services, found, sizeof services);
    nservices = n;
}

const char *system_parameter(const char *key, const char *otherwise)
{
    static struct { char key[64], value[128]; } known[12];
    static int (*get)(const char *, char *, unsigned *);
    static bool looked;
    int free_one = -1;
    for (int i = 0; i < 12; i++) { if (!strcmp(known[i].key, key)) return known[i].value; if (!known[i].key[0] && free_one < 0) free_one = i; }
    if (!looked) {
        looked = true;
        if (void *lib = dlopen("libbegetutil.z.so", RTLD_NOW)) {
            get = (int (*)(const char *, char *, unsigned *))dlsym(lib, "SystemReadParam");
            if (!get) say("OpenHarmony's parameters cannot be read: %s", dlerror());
        } else say("OpenHarmony's parameters cannot be read: %s", dlerror());
    }
    char value[128] = "";
    unsigned n = sizeof value;
    if (!get || get(key, value, &n) || !value[0] || free_one < 0) return otherwise;
    snprintf(known[free_one].key, sizeof known->key, "%s", key);
    snprintf(known[free_one].value, sizeof known->value, "%s", value);
    return known[free_one].value;
}

/* ---- the phone ---- */

Phone phone;

void look_at_phone()
{
    char t[200];
    Phone p = phone;
    p.battery = -1;
    if (device("battery", t, sizeof t)) { p.battery = atoi(t); p.charging = strstr(t, "charging"); p.low_power = strstr(t, "low"); }
    if (device("network", t, sizeof t)) {
        p.wifi = !strncmp(t, "wifi", 4);
        p.cell = !strncmp(t, "cell", 4);
        const char *a = strchr(t, ' ');
        snprintf(p.address, sizeof p.address, "%s", a ? a + 1 : "");
    }
    if (device("brightness", t, sizeof t)) p.brightness = strtof(t, nullptr);
    if (device("volume", t, sizeof t)) p.volume = strtof(t, nullptr);
    if (device("torch", t, sizeof t)) p.torch = t[0] == '1';
    if (device("dark", t, sizeof t)) p.dark = t[0] == '1';
    if (device("model", t, sizeof t)) snprintf(p.model, sizeof p.model, "%s", t);
    if (device("ios", t, sizeof t)) snprintf(p.ios, sizeof p.ios, "%s", t);
    if (device("memory", t, sizeof t)) sscanf(t, "%ld %ld", &p.used, &p.left);
    if (device("storage", t, sizeof t)) sscanf(t, "%ld %ld", &p.free_mb, &p.app_mb);
    phone = p;
}

Clock tell_time()
{
    char t[64];
    long off = 0;
    int is24 = 0;
    if (device("clock", t, sizeof t)) sscanf(t, "%ld %d", &off, &is24);
    time_t now = time(nullptr) + off;
    tm m;
    gmtime_r(&now, &m);
    return { m.tm_hour, m.tm_min, m.tm_wday, m.tm_mday, m.tm_mon, is24 != 0 };
}

/* ---- choices ---- */

Choices choice;
#define CHOICES PLACES "/data/harbor/choices"

void load_choices()
{
    char t[512];
    if (!read_file(CHOICES, t, sizeof t)) return;
    for (char *save, *l = strtok_r(t, "\n", &save); l; l = strtok_r(nullptr, "\n", &save)) {
        char *eq = strchr(l, '=');
        if (!eq) continue;
        *eq = 0;
        int v = atoi(eq + 1);
        if (!strcmp(l, "pass")) snprintf(choice.pass, sizeof choice.pass, "%s", eq + 1);
        else if (!strcmp(l, "size") && v >= 0 && v <= 2) choice.size = v;
        else if (!strcmp(l, "correct")) choice.correct = v;
        else if (!strcmp(l, "light") && v >= 0 && v <= 7) choice.light = v;
        else if (!strcmp(l, "look") && v >= 0 && v <= 2) choice.look = v;
        else if (!strcmp(l, "speed") && v >= 0 && v <= 2) choice.speed = v;
        else if (!strcmp(l, "effects")) choice.effects = v;
        else if (!strcmp(l, "tilt")) choice.tilt = v;
        else if (!strcmp(l, "buzz")) choice.buzz = v;
        else if (!strcmp(l, "back_right")) choice.back_right = v;
        else if (!strcmp(l, "awake")) choice.awake = v;
    }
}

void save_choices()
{
    mkdir(PLACES "/data/harbor", 0700);
    FILE *f = fopen(CHOICES, "w");
    if (!f) return;
    fprintf(f, "light=%d\nlook=%d\nspeed=%d\neffects=%d\ntilt=%d\nbuzz=%d\nback_right=%d\nawake=%d\npass=%s\ncorrect=%d\nsize=%d\n", choice.light, choice.look, choice.speed, choice.effects, choice.tilt,
            choice.buzz, choice.back_right, choice.awake, choice.pass, choice.correct, choice.size);
    fclose(f);
}

/* ---- the touch screen: Linux's events, one finger at a time ---- */

struct Event { int64_t sec, usec; uint16_t type, code; int32_t value; };
static int screen = -1;
static float per_point = 1;
static Event waiting[64];
static int nwaiting, at_event;

bool touch_many;

bool touch_open(float scale)
{
    per_point = scale;
    screen = open(PLACES "/dev/input/event0", O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    return screen >= 0;
}
void touch_scale(float scale) { per_point = scale; }
int touch_file() { return screen; }

bool touch_read(Touch &t)
{
    static int slot, ours = -1, next = -1;
    static bool due;
    static float xs[16], ys[16];
    static struct { double at; float x, y; } trail[6];
    static int ntrail;
    int action = 0;
    t.began = t.ended = false;
    if (due) { due = false; ntrail = 0; t.x = xs[ours]; t.y = ys[ours]; t.vx = t.vy = 0; t.began = t.down = true; return true; }
    for (;;) {
        if (at_event == nwaiting) {
            pollfd p = { screen, POLLIN, 0 };
            if (screen < 0 || poll(&p, 1, 0) <= 0) return false;
            ssize_t n = read(screen, waiting, sizeof waiting);
            if (n < (ssize_t)sizeof(Event)) return false;
            nwaiting = (int)((size_t)n / sizeof(Event));
            at_event = 0;
        }
        Event e = waiting[at_event++];
        if (e.type == 3) {
            if (e.code == 0x2f) slot = e.value & 15;
            else if (e.code == 0x39) {
                if (e.value >= 0 && ours < 0) { ours = slot; action = 1; ntrail = 0; } else if (e.value >= 0) { if (touch_many) next = slot; }
                else if (slot == ours) { ours = -1; action = 2; } else if (slot == next) next = -1;
            } else if (e.code == 0x35) xs[slot] = (float)e.value / per_point;
            else if (e.code == 0x36) ys[slot] = (float)e.value / per_point;
        } else if (e.type == 0) {
            double at = (double)e.sec + (double)e.usec * 1e-6;
            static int last;
            if (ours >= 0) last = ours;
            float x = xs[last], y = ys[last];
            if (next >= 0 && action != 1) {              /* another finger came down: the first one's turn is over */
                ours = next;
                next = -1;
                due = true;
                t.x = x; t.y = y; t.vx = t.vy = 0;
                t.ended = true;
                t.down = false;
                return true;
            }
            t.x = x;
            t.y = y;
            if (action != 2) {
                if (ntrail == 6) { memmove(trail, trail + 1, 5 * sizeof *trail); ntrail--; }
                trail[ntrail++] = { at, x, y };
            }
            /* How fast it goes, over the last tenth of a second. */
            t.vx = t.vy = 0;
            for (int i = 0; i < ntrail - 1; i++) {
                double d = trail[ntrail - 1].at - trail[i].at;
                if (d > 0.1 || d < 0.004) continue;
                if (action == 2 && at - trail[ntrail - 1].at > 0.06) break;
                t.vx = (trail[ntrail - 1].x - trail[i].x) / (float)d;
                t.vy = (trail[ntrail - 1].y - trail[i].y) / (float)d;
                break;
            }
            if (slot != ours && !action) continue;
            t.began = action == 1;
            t.ended = action == 2;
            t.down = ours >= 0;
            return true;
        }
    }
}
