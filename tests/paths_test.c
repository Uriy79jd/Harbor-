/* A program must not be able to name a file outside what it is meant to see. */
#define _GNU_SOURCE
#include "../runtime/harbor_internal.h"
#include <stdio.h>
#include <string.h>

static int bad;
static void expect(const char *base, const char *in, const char *want)
{
    char out[1024];
    if (!hb_canonical(base, in, true, out) || strcmp(out, want)) { printf("%s in %s -> %s, expected %s\n", in, base, out, want); bad = 1; }
}
int main(void)
{
    hb_add_link("/lib", "/system/lib");
    hb_add_link("/system/lib64/libc.so", "../lib/ld.so");
    hb_add_link("/loop", "/loop");
    expect("/", "/data/a", "/data/a");
    expect("/", "data//./a", "/data/a");
    expect("/data", "../data/b", "/data/b");
    expect("/data", "../../../etc/passwd", "/etc/passwd");
    expect("/", "/data/../../../../etc/passwd", "/etc/passwd");
    expect("/", "/..", "/");
    expect("/", "/lib/x", "/system/lib/x");
    expect("/", "/lib/../../x", "/x");
    expect("/", "/system/lib64/libc.so", "/system/lib/ld.so");
    char out[1024];
    if (hb_canonical("/", "/loop", true, out)) { puts("a link to itself was followed"); bad = 1; }
    puts(bad ? "FAILED" : "paths ok");
    return bad;
}
