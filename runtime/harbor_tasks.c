/* What a build has to prove on a phone. The first six are small programs of our own that look closely at one part each; the others are
 * unmodified programs from the OpenHarmony 7.0 system image. */
#include "harbor.h"

static const hb_task tasks[] = {
    { "basics", "Run a program", "Memory, files, clock, speed", { "/harbor/basics", "from-harbor" }, NULL },
    { "threads", "Threads", "Several jobs inside one program", { "/harbor/threads" }, NULL },
    { "programs", "Programs together", "Nine OpenHarmony programs at once", { "/harbor/programs" }, NULL },
    { "network", "Internet", "Connections on this phone and online", { "/harbor/network" }, NULL },
    { "graphics", "Graphics", "An animation drawn by OpenHarmony code", { "/harbor/graphics" }, NULL },
    { "linker", "A real system program", "Loaded by OpenHarmony's own linker", { "/system/bin/uname", "-a" }, "aarch64" },
    { "openssl", "OpenHarmony encryption", "Its own OpenSSL checks a known result",
      { "/system/bin/sh", "-c", "echo -n harbor > /data/word && openssl dgst -sha256 /data/word" },
      "c1d64b2d4cb30f1be788cc4d246ddd9fc1fe85a3eb3a85a3de33829dfaf6ce7d" },
    { "sqlite", "OpenHarmony database", "SQLite stores and reads back",
      { "/system/bin/sqlite3", "/data/test.db", "drop table if exists t; create table t(a); insert into t values(20),(22); select 'sum', sum(a) from t" },
      "sum|42" },
    { "cplusplus", "OpenHarmony C++", "The log tool and the libraries it needs", { "/system/bin/hilog", "-h" }, "Usage" },
    { "shell", "The OpenHarmony shell", "Commands, pipes and scripts",
      { "/system/bin/sh", "-c", "for i in 3 1 2; do echo line $i; done | sort | head -1; n=$(ls /system/bin | wc -l); [ $n -gt 100 ] && echo many commands; "
        "(cd /system/etc; pwd); echo $((6*7))" },
      "line 1\nmany commands\n/system/etc\n42" },
    { "crash", "Survive a crash", "A crashing program can't close the app", { "/harbor/crash" }, NULL },
};

int hb_task_count(void) { return sizeof tasks / sizeof *tasks; }
const hb_task *hb_task_at(int i) { return &tasks[i]; }
