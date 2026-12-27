/* Started by other programs. */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "check.h"

static int id_store;       /* every running copy must have its own */

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "";
    int id = argc > 2 ? atoi(argv[2]) : 0;
    if (!strcmp(what, "echo")) {                    /* read from the pipe, answer on the pipe */
        char b[64];
        ssize_t n = read(0, b, sizeof b);
        for (ssize_t i = 0; i < n; i++) if (b[i] >= 'a' && b[i] <= 'z') b[i] -= 32;
        return n > 0 && write(1, b, n) == n ? 0 : 1;
    }
    if (!strcmp(what, "own")) {                     /* write to our memory, wait for the others to do the same, look again */
        char go;
        if (id_store != 0) return 99;
        id_store = id;
        if (write(1, "r", 1) != 1 || read(0, &go, 1) != 1) return 98;
        return id_store == id ? id : 97;
    }
    if (!strcmp(what, "bad-memory")) { *(volatile int *)(long)(id + 8) = 1; return 0; }
    if (!strcmp(what, "abort")) abort();
    if (!strcmp(what, "jump")) { ((void (*)(void))(long)0x40)(); return 0; }
    if (!strcmp(what, "far-jump")) { ((void (*)(void))0x5123456780)(); return 0; }
    if (!strcmp(what, "last-jump")) return ((int (*)(int))(long)(argc == 77 ? 1 : 0))(id);
    if (!strcmp(what, "hang")) for (volatile long n = 0;; n++) { }
    if (!strcmp(what, "sleep")) { sleep(1000); return 0; }
    return id;
}
