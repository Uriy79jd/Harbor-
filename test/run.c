/* Run a program of OpenHarmony, or all of OpenHarmony, from a terminal:
 *   run SYSTEM ROOT [-t seconds] /system/bin/toybox echo hello
 *   run SYSTEM ROOT [-t seconds] boot */
#include "../kernel/harbor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void out(void *user, int fd, const char *s, size_t n) { if (write(fd == 3 ? 2 : 1, s, n)) { } }

int main(int argc, char **argv) {
    char why[256] = ""; int seconds = 0, i = 3;
    if (argc > 5 && !strcmp(argv[3], "-t")) seconds = atoi(argv[4]), i = 5;
    if (argc <= i) { fprintf(stderr, "run SYSTEM ROOT [-t seconds] PROGRAM [ARGUMENTS] | boot\n"); return 2; }
    if (!harbor_init(argv[1], argv[2], out, NULL, why, sizeof why)) { fprintf(stderr, "%s\n", why); return 1; }
    int code;
    static char text[1 << 20];
    if (!strcmp(argv[i], "boot")) {
        if (harbor_boot(why, sizeof why) < 0) { fprintf(stderr, "%s\n", why); return 1; }
        code = harbor_wait(1, seconds * 1000);
        harbor_list(text, sizeof text);
        printf("==== running: %d\n%s", harbor_running(), text);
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
