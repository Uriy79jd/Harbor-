/* The app's side of the kernel: starting it, starting programs, and what it says. */
#include "kernel.h"
#include "harbor.h"
#include <stdarg.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/stat.h>

int k_verbose; const char *k_trace_name;
static harbor_output out; static void *out_user;
extern const k_ops k_console_ops;
k_process *k_process_new(k_process *from);
int k_start(k_process *p, const char *path, char *const *argv, char *const *envp, int64_t *why);

void k_out(int fd, const char *s, size_t n) { if (out) out(out_user, fd, s, n); }
void k_say(const char *fmt, ...) {
    char b[2048]; va_list a;
    int n = snprintf(b, sizeof b, "[%8.3f] kernel: ", (double)k_now() / 1e9);
    va_start(a, fmt); n += vsnprintf(b + n, sizeof b - (size_t)n - 1, fmt, a); va_end(a);
    if (n > (int)sizeof b - 2) n = sizeof b - 2;
    b[n++] = '\n';
    k_out(3, b, (size_t)n);
}

static struct { char what[64]; uint64_t a, b; int n; char who[16]; } missing[512]; static int n_missing; static k_lock missing_l = K_LOCK_INIT;
void k_missing(const char *what, uint64_t a, uint64_t b) {
    lock(&missing_l);
    int i = 0;
    while (i < n_missing && !(missing[i].a == a && missing[i].b == b && !strncmp(missing[i].what, what, 63))) i++;
    bool new = i == n_missing && i < (int)LEN(missing);
    if (new) { n_missing++; snprintf(missing[i].what, 64, "%s", what); missing[i].a = a, missing[i].b = b; if (k_self()) memcpy(missing[i].who, PROC->comm, 16); }
    if (i < n_missing) missing[i].n++;
    unlock(&missing_l);
    if (new) k_say("not there: %s %#llx %#llx, asked by %s", what, (unsigned long long)a, (unsigned long long)b, missing[i].who);
}
void harbor_missing(char *text, size_t room) {
    size_t at = 0; *text = 0;
    for (int i = 0; i < n_missing && at < room; i++) at += (size_t)snprintf(text + at, room - at, "%s %#llx %#llx: %d times, first %s\n", missing[i].what, (unsigned long long)missing[i].a, (unsigned long long)missing[i].b, missing[i].n, missing[i].who);
}

bool harbor_init(const char *system, const char *root, harbor_output o, void *user, char *why, size_t room) {
    out = o, out_user = user;
    const char *v = getenv("HARBOR_VERBOSE");
    k_verbose = v ? atoi(v) : 0;
    k_trace_name = getenv("HARBOR_WATCH");
    struct rlimit l;
    if (!getrlimit(RLIMIT_NOFILE, &l)) { l.rlim_cur = MIN(l.rlim_max, 10240); setrlimit(RLIMIT_NOFILE, &l); }
    mkdir(root, 0700);
    if (!k_port_init()) { snprintf(why, room, "This device keeps thread data in an unknown way."); return false; }
    k_port_addresses();
    k_rooms_keep();
    if (!k_files_init(system, root)) { snprintf(why, room, "The system's files are not complete."); return false; }
    if (!k_port_packs(system)) { snprintf(why, room, "The system's programs could not be opened."); return false; }
    return k_files_whole(why, room);
}

static char *environment[] = { "PATH=/usr/local/bin:/bin:/usr/bin", "HOME=/", "TERM=linux",
    "LD_PRELOAD=/none/libclang_rt.tsan.so", /* nothing is loaded; it is by this name that the web engine tells it has to do with less address space (8 GB instead of 32) */
    "GALLIUM_DRIVER=softpipe",              /* the stock graphics driver's other way to draw writes machine code, which iOS does not let an app run */
    NULL };
static int start(const char *path, const char *const *argv, char *const *envp, char *why, size_t room) {
    if (k_port_new_code && !getenv("HARBOR_SOFTPIPE")) environment[LEN(environment) - 2] = NULL;
    k_process *p = k_process_new(NULL);
    for (int i = 0; i < 3; i++) p->fd[i] = k_file_new(&k_console_ops, (void *)(uint64_t)(i ? i : 1), 2);
    int64_t e;
    int pid = k_start(p, path, (char *const *)argv, envp, &e);
    if (pid < 0) snprintf(why, room, "%s: error %lld", path, (long long)-e);
    return pid;
}
int harbor_start(const char *path, const char *const *argv, char *why, size_t room) { return start(path, argv, environment, why, room); }

int harbor_boot(char *why, size_t room) {
    /* What the first stage of init, which only mounts the real device's partitions, hands to the second. */
    char now[32]; snprintf(now, sizeof now, "%llu", (unsigned long long)(k_now() / 1000));
    const char *argv[] = { "/system/bin/init", "--second-stage", now, NULL };
    return start("/system/bin/init", argv, environment, why, room);
}

/* Done by OpenHarmony's own tools beside its start. The time zone: it asks early, and its own is Shanghai; what is set while it starts may be replaced by what it kept, so for the first minute it is looked at again and again. Its three buttons for back, home and
 * recent apps (0; its gestures are 1), since swiping up belongs to iOS: chosen once, as soon as there is a place to keep it. What is chosen later in Settings stays. The same
 * way its glass material is set to its clearest kind, with lit edges (0; 1 and 2 are milkier). */
/* Language, region and 12 or 24 hours are the iPhone's too, until something was chosen in Settings; the stock ones are Chinese. */
int harbor_settle(const char *zone, const char *locale, bool hours24, char *why, size_t room) {
    static const char script[] =
        "(for n in 1 1 1 1 2 2 4 8 10 15 15; do sleep $n; z=$(param get persist.time.timezone); [ \"${z%% *}\" = \"$0\" ] || param set persist.time.timezone \"$0\"; "
        "l=$(param get persist.global.locale); [ \"${l%-*}\" = \"$l\" ] && param set persist.global.language \"$1\" && param set persist.global.is24Hour $2 && param set persist.global.locale \"$1\"; done; "
        "echo \"harbor: the time zone was to be $0 and is $(param get persist.time.timezone); $(date); the region is $(param get persist.global.locale)\") & "
        "db=/data/app/el1/0/database/com.ohos.settingsdata/entry/rdb/settingsdata.db; t=USER_SETTINGSDATA_100; "
        "for one in buttons:floatingNavigation glass:immersive_transparency_level; do (k=${one#*:}; done=/data/harbor-${one%%:*}; n=0; "
        "while [ ! -f $done ] && [ $n -lt 1200 ]; do n=$((n+1)); [ -f $db ] && "
        "sqlite3 $db \".timeout 2000\" \"update $t set VALUE = '0' where KEYWORD = '$k'\" "
        "\"insert into $t(KEYWORD, VALUE) select '$k', '0' where not exists (select 1 from $t where KEYWORD = '$k')\" 2>/dev/null && : > $done; "
        "sleep 0.1; done) & done; wait";
    const char *argv[] = { "/system/bin/sh", "-c", script, zone, locale, hours24 ? "true" : "false", NULL };
    return harbor_start(argv[0], argv, why, room);
}

int harbor_wait(int pid, int ms) {
    int status = -1; uint64_t end = ms > 0 ? k_now() + (uint64_t)ms * 1000000 : 0;
    for (;;) {
        k_lock_host(&k_tasks);
        k_process *p = k_process_find(pid);
        if (!p) status = 0; else if (p->zombie) status = p->status;
        k_unlock_host(&k_tasks);
        if (status >= 0) return status & 127 ? 128 + (status & 127) : status >> 8;
        if (ms < 0) return 124;
        if (end && k_now() > end) { k_kill(pid, 0, 9, 0, 0); return 124; }
        struct timespec s = { 0, 2000000 }; nanosleep(&s, NULL);
    }
}
void harbor_shutdown(void) {
    k_lock_host(&k_tasks);
    for (k_process *p = k_processes; p; p = p->next) if (!p->zombie) k_exit_process(p, 9);
    k_unlock_host(&k_tasks);
}
int harbor_running(void) {
    int n = 0;
    k_lock_host(&k_tasks);
    for (k_process *p = k_processes; p; p = p->next) n += !p->zombie;
    k_unlock_host(&k_tasks);
    return n;
}
void harbor_memory(uint64_t of[4]) {        /* address space: all, code, closed reservations; and memory that can be written */
    memset(of, 0, 32);
    k_lock_host(&k_tasks);
    for (k_process *p = k_processes; p; p = p->next) if (p->mem) {
        bool seen = false;
        for (k_process *q = k_processes; q != p; q = q->next) seen |= q->mem == p->mem;
        if (seen) continue;
        k_lock_host(&p->mem->l);
        for (int i = 0; i < p->mem->n; i++) {
            const k_region *r = &p->mem->r[i];
            of[0] += r->len, of[1] += r->prot & 4 ? r->len : 0, of[2] += r->prot & 7 ? 0 : r->len, of[3] += r->prot & 2 ? r->len : 0;
        }
        k_unlock_host(&p->mem->l);
    }
    k_unlock_host(&k_tasks);
}
/* What the address space goes to, by the name of each piece: the thirty largest. */
void harbor_uses(char *text, size_t room) {
    static struct { char name[48]; uint64_t len; int n; char kind; } u[600]; static short place[2048];       /* place: by a sum over the name, where in u */
    static k_lock one = K_LOCK_INIT;
    int n = 0; size_t at = 0; *text = 0;
    k_lock_host(&one);
    memset(place, -1, sizeof place);
    k_lock_host(&k_tasks);
    for (k_process *p = k_processes; p; p = p->next) if (p->mem && (p->threads || p->nthreads)) {
        k_lock_host(&p->mem->l);
        for (int i = 0; i < p->mem->n; i++) {
            const k_region *r = &p->mem->r[i];
            char kind = r->prot & 4 ? 'x' : r->prot & 2 ? 'w' : r->prot ? 'r' : '-';
            const char *slash = r->name ? strrchr(r->name, '/') : NULL, *name = slash ? kind == 'x' ? "code" : "files" : r->name ? r->name : "";
            uint32_t h = (uint32_t)kind;            /* every program waits for the lock meanwhile: this has to be quick */
            for (int c = 0; c < 47 && name[c]; c++) h = (h ^ (uint8_t)name[c]) * 16777619;
            h = (h ^ h >> 15) % LEN(place);
            while (place[h] >= 0 && !(u[place[h]].kind == kind && !strncmp(u[place[h]].name, name, 47))) h = (h + 1) % LEN(place);
            int j = place[h];
            if (j < 0) { if (n == (int)LEN(u)) continue; j = place[h] = (short)n; snprintf(u[n].name, 48, "%s", name); u[n].len = 0, u[n].n = 0, u[n++].kind = kind; }
            u[j].len += r->len, u[j].n++;
        }
        k_unlock_host(&p->mem->l);
    }
    k_unlock_host(&k_tasks);
    for (int k = 0; k < 30; k++) {
        int best = -1;
        for (int j = 0; j < n; j++) if (u[j].len && (best < 0 || u[j].len > u[best].len)) best = j;
        if (best < 0 || at >= room) break;
        at += (size_t)snprintf(text + at, room - at, "%6llu MB in %5d pieces %c %s\n", (unsigned long long)u[best].len >> 20, u[best].n, u[best].kind, u[best].name);
        u[best].len = 0;
    }
    k_unlock_host(&one);
}
/* Who used the processor since the last time this was asked: the six busiest threads. What a thread uses counts once it sleeps. */
void harbor_busy(char *text, size_t room) {
    static uint64_t last; static k_lock one = K_LOCK_INIT;
    struct { uint64_t used; int pid; char of[16], name[16]; } best[6] = { 0 };
    uint64_t all = 0;
    k_lock_host(&one);
    k_lock_host(&k_tasks);
    uint64_t now = k_now(), time = now - last; last = now;
    for (k_process *p = k_processes; p; p = p->next) for (k_thread *t = p->threads; t; t = t->next) {
        uint64_t used = t->used - t->used_before; t->used_before += used, all += used;
        if (used <= best[LEN(best) - 1].used) continue;
        int i = LEN(best) - 1;
        while (i && best[i - 1].used < used) best[i] = best[i - 1], i--;
        best[i].used = used, best[i].pid = p->pid;
        snprintf(best[i].of, 16, "%s", p->comm), snprintf(best[i].name, 16, "%s", t->name);
    }
    k_unlock_host(&k_tasks);
    k_unlock_host(&one);
    size_t at = (size_t)snprintf(text, room, "%.1f s to %.1f: %.0f%% of one core", (double)time / 1e9, (double)now / 1e9, 100.0 * (double)all / (double)time);
    for (int i = 0; i < (int)LEN(best) && best[i].used && at < room; i++) at += (size_t)snprintf(text + at, room - at, "; %s[%d] %s %.0f%%", best[i].of, best[i].pid, best[i].name, 100.0 * (double)best[i].used / (double)time);
}
void harbor_list(char *text, size_t room) {
    size_t at = (size_t)k_host_tell(text, room); int pinned = 0, busy = 0, short_one = 0;
    k_lock_host(&k_tasks);
    for (k_process *p = k_processes; p; p = p->next) for (k_thread *t = p->threads; t; t = t->next) if (!t->dozing) { if (t->pinned) pinned++; else if (t->asleep) short_one++; else busy++; }
    at += (size_t)snprintf(text + at, room - at, "         %d with something of the graphics library, %d asleep for a moment, %d busy\n", pinned, short_one, busy);
    for (k_process *p = k_processes; p && at < room; p = p->next) {
        uint64_t n = 0;
        if (p->mem) { k_lock_host(&p->mem->l); for (int i = 0; i < p->mem->n; i++) if ((p->mem->r[i].prot & 2) && !p->mem->r[i].shared) n += p->mem->r[i].len; k_unlock_host(&p->mem->l); }
        at += (size_t)snprintf(text + at, room - at, "%5d %5d %3d threads %6llu MB %s %s%s\n", p->pid, p->ppid, p->nthreads, (unsigned long long)n >> 20, p->zombie ? "Z" : " ", p->comm, p->cmdline && p->cmdline_len > 1 ? "" : "");
        if (k_verbose) for (k_thread *t = p->threads; t && at < room; t = t->next) at += (size_t)snprintf(text + at, room - at, "        %d %s: %s %llu(%#llx, %#llx)\n", t->tid, t->name, t->in_kernel ? "in call" : "running, last", (unsigned long long)t->last_call, (unsigned long long)t->x0, (unsigned long long)t->r.x[1]);
    }
    k_unlock_host(&k_tasks);
}
