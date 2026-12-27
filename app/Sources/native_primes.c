/* The calculation from guest/basics.c as ordinary app code, to compare the speed of the HarmonyOS version with. */
#include <stdlib.h>
int hb_native_primes(int limit)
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
