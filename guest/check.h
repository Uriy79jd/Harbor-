/* Shared by the test programs. */
#ifndef CHECK_H
#define CHECK_H
#ifndef __OHOS__
#error "This must be built with the HarmonyOS target (aarch64-linux-ohos)"
#endif
#include <stdio.h>
#include <time.h>
static int failures;
static inline void check(const char *what, int ok)
{
    printf("  [%s] %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) failures++;
}
static inline double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static inline int finish(void)
{
    if (failures) printf("%d check(s) failed.\n", failures);
    return failures ? 1 : 0;
}
#endif
