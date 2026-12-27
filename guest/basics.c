/* The basics of one program. Ordinary C, built with the HarmonyOS/OpenHarmony SDK; nothing in it knows about iOS. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "check.h"

#ifndef HB_SDK
#define HB_SDK "unknown"
#endif

static __thread int tls_value = 42;
static int count_primes(int limit)
{
    char *composite = calloc(limit + 1, 1);
    int n = 0;
    if (!composite) return -1;
    for (int i = 2; i <= limit; i++) {
        if (composite[i]) continue;
        n++;
        for (long j = (long)i * i; j <= limit; j += i) composite[j] = 1;
    }
    free(composite);
    return n;
}

int main(int argc, char **argv)
{
    struct utsname u;
    printf("Hello from a HarmonyOS program!\nBuilt with: %s\n", HB_SDK);
    if (uname(&u) == 0) printf("Kernel: %s %s (%s)\n", u.sysname, u.release, u.machine);

    check("arguments", argc == 2 && !strcmp(argv[1], "from-harbor"));
    check("environment", getenv("HOME") && !strcmp(getenv("HOME"), "/data"));
    check("thread-local storage", tls_value == 42 && (tls_value = 7) == 7);

    char *blocks[200];
    int good = 1;
    for (int i = 0; i < 200; i++) {
        size_t n = 16 + i * 977;
        if (!(blocks[i] = malloc(n))) { good = 0; continue; }
        memset(blocks[i], i, n);
    }
    for (int i = 0; i < 200; i++) {
        size_t n = 16 + i * 977;
        if (!blocks[i] || (unsigned char)blocks[i][0] != i || (unsigned char)blocks[i][n - 1] != i) good = 0;
        free(blocks[i]);
    }
    check("memory", good);

    const char *text = "written by HarmonyOS";
    char back[64] = {0};
    struct stat st;
    FILE *f = fopen("/data/note.txt", "w");
    good = f && fputs(text, f) >= 0 && fclose(f) == 0;
    good = good && stat("/data/note.txt", &st) == 0 && st.st_size == (off_t)strlen(text) && S_ISREG(st.st_mode);
    good = good && (f = fopen("/data/note.txt", "r")) && fgets(back, sizeof back, f) && fclose(f) == 0 && !strcmp(back, text);
    check("files", good);
    errno = 0;
    check("error codes", open("/data/no-such-file", O_RDONLY) == -1 && errno == ENOENT);

    unsigned char r[16] = {0};
    int nonzero = 0;
    good = getrandom(r, sizeof r, 0) == sizeof r;
    for (int i = 0; i < 16; i++) nonzero |= r[i];
    check("random numbers", good && nonzero);

    char num[32];
    snprintf(num, sizeof num, "%.6f", 355.0 / 113.0);
    check("decimal numbers", !strcmp(num, "3.141593"));

    double t0 = now_ms();
    usleep(20000);
    double slept = now_ms() - t0;
    check("clock and sleep", slept >= 19.0);

    t0 = now_ms();
    int primes = count_primes(5000000);
    double ms = now_ms() - t0;
    check("calculation", primes == 348513);

    printf("  primes_ms=%.1f\n", ms);
    return finish();
}
