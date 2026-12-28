/* Runs programs from a command line: on a real Apple Silicon Mac, or on the emulator port.
 *   run_all <list> <dylib format> <system folder> <root folder>                         the app's own tasks
 *   run_all <list> <dylib format> <system folder> <root folder> /system/bin/x args...   one program, reading our input */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../runtime/harbor.h"

static char seen[1 << 20];
static size_t seen_n;
static pthread_mutex_t seen_lock = PTHREAD_MUTEX_INITIALIZER;

static void out(void *u, int fd, const char *s, size_t n)
{
    (void)u;
    pthread_mutex_lock(&seen_lock);
    if (seen_n + n < sizeof seen) { memcpy(seen + seen_n, s, n); seen_n += n; seen[seen_n] = 0; }
    pthread_mutex_unlock(&seen_lock);
    fwrite(s, 1, n, fd == 2 ? stderr : stdout);
    fflush(stdout);
}
static void nothing(int s) { (void)s; }

int main(int argc, char **argv)
{
    if (argc < 5) return 2;
    struct sigaction sa = { .sa_handler = nothing };
    sigaction(SIGUSR2, &sa, NULL);          /* the Apple port installs its own */
#ifdef __APPLE__
    sigset_t all_signals;                   /* threads of a real app can start with everything blocked */
    sigfillset(&all_signals);
    pthread_sigmask(SIG_BLOCK, &all_signals, NULL);
#endif
    char err[512];
    int bad = 0;
    hb_init(argv[4], argv[3], out, NULL);
    hb_set_device("screen", getenv("HB_SCREEN") ? getenv("HB_SCREEN") : "393 852 1 59 34 55");
    static const char *const phone[][2] = { { "battery", "76" }, { "network", "wifi 192.168.1.24" }, { "brightness", "0.6" }, { "volume", "0.4" }, { "clock", "-18000 0" }, { "model", "Test" } };
    for (size_t i = 0; i < sizeof phone / sizeof *phone; i++) hb_set_device(phone[i][0], phone[i][1]);
    if (getenv("HB_DEMO")) hb_set_device("demo", getenv("HB_DEMO"));
    if (!hb_add_list(argv[1], argv[2])) { printf("no list\n"); return 2; }
    if (argc > 5 && !strcmp(argv[5], "boot")) {
        if (hb_boot(err, sizeof err) < 0) { fprintf(stderr, "%s\n", err); return 127; }
        /* HB_TOUCH: fingers, as "seconds phase x y, ..." */
        double at = 0;
        for (const char *t = getenv("HB_TOUCH"); t && *t; t = strchr(t, ',') ? strchr(t, ',') + 1 : "") {
            double when; int phase, x, y;
            if (sscanf(t, "%lf %d %d %d", &when, &phase, &x, &y) != 4) break;
            if (when > at) { usleep((useconds_t)((when - at) * 1e6)); at = when; }
            hb_touch(phase, 0, x, y, when);
        }
        sleep(argc > 6 ? (unsigned)atoi(argv[6]) : 10);
        hb_missing_calls(seen, sizeof seen);
        static char list[16384];
        hb_service_list(list, sizeof list);
        printf("\n%s", list);
        printf("\n== after boot: %d services running, init %s, missing calls: %s\n", hb_services(), hb_booted() ? "is running" : "ended", seen);
        static const char *const who[] = { "/system/bin/param", "get", "const.product.name", NULL };
        hb_run(who[0], 3, who, 10000, err, sizeof err);
        static const char *const ps[] = { "/system/bin/ps", "-A", "-o", "PID,PPID,NAME,ARGS", NULL };
        hb_run(ps[0], 4, ps, 10000, err, sizeof err);
        hb_shutdown();
        printf("stopped: %d\n", hb_wait(1, 10000));
        for (int i = 0; i < 50 && hb_services(); i++) usleep(100000);
        printf("== booting again, with %d services left\n", hb_services());
        if (hb_boot(err, sizeof err) < 0) { printf("%s\n", err); return 1; }
        sleep(argc > 6 ? (unsigned)atoi(argv[6]) : 10);
        printf("== after the second boot: %d services running, init %s\n", hb_services(), hb_booted() ? "is running" : "ended");
        bool up = hb_booted();
        hb_shutdown();
        hb_wait(1, 10000);
        return !up;
    }
    if (argc > 5) {
        int pid = hb_start(argv[5], argc - 5, (const char *const *)argv + 5, dup(0), err, sizeof err);
        if (pid < 0) { fprintf(stderr, "%s\n", err); return 127; }
        return hb_wait(pid, 0);
    }
    for (int i = 0; i < hb_task_count(); i++) {
        const hb_task *t = hb_task_at(i);
        int n = 0;
        while (n < 8 && t->argv[n]) n++;
        printf("== %s\n", t->id);
        seen_n = 0;
        seen[0] = 0;
        int r = hb_run(t->argv[0], n, t->argv, 60000, err, sizeof err);
        bool ok = !r && (!t->expect || strstr(seen, t->expect));
        printf("-> %s (%d) %s\n\n", ok ? "passed" : "FAILED", r, err);
        bad += !ok;
    }
    const char *shot = getenv("HB_FRAME");      /* save the last picture drawn */
    static unsigned char rgba[HB_SCREEN_W * HB_SCREEN_H * 4];
    uint64_t frame = 0;
    if (shot && hb_copy_frame(rgba, &frame)) {
        FILE *f = fopen(shot, "wb");
        fprintf(f, "P6 %d %d 255\n", HB_SCREEN_W, HB_SCREEN_H);
        for (int i = 0; i < HB_SCREEN_W * HB_SCREEN_H; i++) fwrite(rgba + i * 4, 1, 3, f);
        fclose(f);
    }
    hb_stats s;
    char missing[512];
    hb_get_stats(&s);
    hb_missing_calls(missing, sizeof missing);
    printf("%llu system calls, %llu programs (%llu at once), %llu threads, %llu files loaded, %d still running, missing calls: %s\n",
           (unsigned long long)s.syscalls, (unsigned long long)s.programs, (unsigned long long)s.peak_programs,
           (unsigned long long)s.threads, (unsigned long long)s.libraries, s.live_programs, missing[0] ? missing : "none");
    return bad || s.live_programs ? 1 : 0;
}
