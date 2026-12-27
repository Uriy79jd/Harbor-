/* Runs the same tasks as the app, from a command line: on a real Apple Silicon Mac, or on the emulator port. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../runtime/harbor.h"

static void out(void *u, int fd, const char *s, size_t n) { (void)u; (void)fd; fwrite(s, 1, n, stdout); fflush(stdout); }
static void nothing(int s) { (void)s; }

int main(int argc, char **argv)
{
    static const char *const all[] = { "basics", "threads", "programs", "network", "graphics", "crash" };
    if (argc < 3) return 2;
    signal(SIGUSR2, nothing);               /* the Apple port installs its own */
    struct sigaction sa = { .sa_handler = nothing };
    sigaction(SIGUSR2, &sa, NULL);
    sigset_t all_signals;                   /* threads of a real app can start with everything blocked */
    sigfillset(&all_signals);
#ifdef __APPLE__
    pthread_sigmask(SIG_BLOCK, &all_signals, NULL);
#endif
    char err[512], path[1024];
    int bad = 0;
    hb_init(argv[2], out, NULL);
    static const char *const files[] = { "basics", "threads", "programs", "network", "graphics", "crash", "worker" };
    for (int i = 0; i < 7; i++) {
        char guest[64];
        snprintf(guest, sizeof guest, "/system/bin/%s", files[i]);
        snprintf(path, sizeof path, "%s/%s.dylib", argv[1], files[i]);
        if (!hb_add_program(guest, path, err, sizeof err)) { printf("%s: %s\n", files[i], err); return 1; }
    }
    for (int i = 0; i < 6; i++) {
        bool wanted = argc == 3;
        for (int k = 3; k < argc; k++) wanted |= !strcmp(argv[k], all[i]);
        if (!wanted) continue;
        char guest[64];
        snprintf(guest, sizeof guest, "/system/bin/%s", all[i]);
        const char *args[] = { guest, "from-harbor" };
        printf("== %s\n", all[i]);
        int r = hb_run(guest, 2, args, 60000, err, sizeof err);
        printf("-> %s (%d) %s\n\n", r ? "FAILED" : "passed", r, err);
        bad += r != 0;
    }
    const char *shot = getenv("HB_FRAME");      /* save the last picture drawn */
    static unsigned char rgba[HB_SCREEN_W * HB_SCREEN_H * 4];
    uint64_t seen = 0;
    if (shot && hb_copy_frame(rgba, &seen)) {
        FILE *f = fopen(shot, "wb");
        fprintf(f, "P6 %d %d 255\n", HB_SCREEN_W, HB_SCREEN_H);
        for (int i = 0; i < HB_SCREEN_W * HB_SCREEN_H; i++) fwrite(rgba + i * 4, 1, 3, f);
        fclose(f);
    }
    hb_stats s;
    hb_get_stats(&s);
    hb_missing_calls(path, sizeof path);
    printf("%llu system calls, %llu programs (%llu at once), %llu threads, %d still running, missing calls: %s\n",
           (unsigned long long)s.syscalls, (unsigned long long)s.programs, (unsigned long long)s.peak_programs,
           (unsigned long long)s.threads, s.live_programs, path[0] ? path : "none");
    return bad || s.live_programs ? 1 : 0;
}
