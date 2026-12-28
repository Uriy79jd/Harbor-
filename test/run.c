/* Run a program of OpenHarmony, or all of OpenHarmony, from a terminal:
 *   run SYSTEM ROOT [-t seconds] /system/bin/toybox echo hello
 *   run SYSTEM ROOT [-t seconds] boot */
#include "../kernel/harbor.h"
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

int main(int argc, char **argv) {
    char why[256] = ""; int seconds = 0, i = 3;
    if (argc > 5 && !strcmp(argv[3], "-t")) seconds = atoi(argv[4]), i = 5;
    if (argc <= i) { fprintf(stderr, "run SYSTEM ROOT [-t seconds] PROGRAM [ARGUMENTS] | boot\n"); return 2; }
    if (!harbor_init(argv[1], argv[2], out, NULL, why, sizeof why)) { fprintf(stderr, "%s\n", why); return 1; }
    int code;
    static char text[1 << 20];
    if (!strcmp(argv[i], "boot")) {
        if (harbor_boot(why, sizeof why) < 0) { fprintf(stderr, "%s\n", why); return 1; }
        for (int ms = 0; (code = harbor_wait(1, -1)) == 124 && ms < seconds * 1000; ms += 100) { usleep(100000); if (ms % 20000 == 19900 && getenv("HARBOR_PICTURE")) save_picture(getenv("HARBOR_PICTURE")); }
        if (getenv("HARBOR_PICTURE")) save_picture(getenv("HARBOR_PICTURE"));
        uint64_t m[4]; harbor_memory(m);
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
