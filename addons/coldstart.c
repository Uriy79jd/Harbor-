/* An add-on for the system's appspawn, which looks for such libraries in a folder of its own.
 * appspawn starts an app as a copy of itself, or, if asked to, as a program from the start. A copy keeps the addresses of what it was copied
 * from, and on Harbor everything shares one set of addresses, so copies have to take turns. This asks for the other way, for every app. */
#include <stdint.h>

typedef struct { uint32_t id, flags; } client;             /* AppSpawnClient; appspawn's own context of an app begins with it */
typedef struct manager manager;
enum { BEFORE_FORK = 20, LAST = 10000, COLD_START = 1 };    /* STAGE_PARENT_PRE_FORK, APP_COLD_START */

int AddAppSpawnHook(int stage, int order, int (*hook)(manager *, client *));

static int ask(manager *m, client *c) { c->flags |= COLD_START; return 0; }
__attribute__((constructor)) static void begin(void) { AddAppSpawnHook(BEFORE_FORK, LAST, ask); }
