/*
 * Processes, threads and signals. iOS gives an app one process, so every HarmonyOS program here is a set of threads in it, with its own
 * copy of its data next to a second view of its signed code, its own memory list and its own open files.
 *
 * Starting a program works the way posix_spawn asks for it: a child that borrows its parent's memory until it calls execve. fork() is
 * made of the same thing. Two programs cannot be at the same addresses at once, so the parent's memory is put aside, the child runs in
 * its place, and when the child has become another program or ended, the memory is put back and the parent goes on. That is all a shell
 * needs; what it cannot do is let both halves of one program run side by side.
 */
#include "harbor_internal.h"

#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define STACK_SIZE (8u << 20)

pthread_mutex_t hb_lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t hb_changed = PTHREAD_COND_INITIALIZER;
char hb_root[1024], hb_system[1024];
hb_output_fn hb_out;
void *hb_out_user;
_Thread_local hb_thread *hb_self;
_Atomic uint64_t hb_n_syscalls;
hb_process *hb_processes;

static hb_thread *threads;
static int next_id = 100;
static hb_stats stats;
static uint8_t missing[512];

void hb_init(const char *root, const char *system, hb_output_fn out, void *user)
{
    snprintf(hb_root, sizeof hb_root, "%s", root);
    snprintf(hb_system, sizeof hb_system, "%s", system ? system : "/nonexistent");
    hb_out = out;
    hb_out_user = user;
    signal(SIGPIPE, SIG_IGN);
    struct rlimit files;                                /* iOS starts an app with room for 256; ask for what it may have */
    if (!getrlimit(RLIMIT_NOFILE, &files)) {
        files.rlim_cur = files.rlim_max < 65536 ? files.rlim_max : 65536;
        if (setrlimit(RLIMIT_NOFILE, &files)) { files.rlim_cur = 10240; setrlimit(RLIMIT_NOFILE, &files); }
    }
}

void hb_get_stats(hb_stats *s)
{
    pthread_mutex_lock(&hb_lock);
    *s = stats;
    s->syscalls = hb_n_syscalls;
    s->live_programs = 0;
    for (hb_process *p = hb_processes; p; p = p->next) s->live_programs += !p->zombie;
    pthread_mutex_unlock(&hb_lock);
}

void hb_count_library(void) { stats.libraries++; }

/* True the first time a call is found missing; saying it once is enough. */
bool hb_note_missing(int nr)
{
    if (nr < 0 || nr >= 512 || missing[nr]) return false;
    missing[nr] = 1;
    return true;
}

void hb_missing_calls(char *buf, size_t len)
{
    size_t n = 0;
    buf[0] = 0;
    for (int i = 0; i < 512; i++)
        if (missing[i] && n + 8 < len) n += (size_t)snprintf(buf + n, len - n, n ? " %d" : "%d", i);
}

/* ---- memory ---- */

void *hb_map_new(uint64_t len, int prot)
{
#ifdef __APPLE__
    return mmap(NULL, len, prot, MAP_PRIVATE | MAP_ANON, -1, 0);
#else
    uint8_t *raw = mmap(NULL, len + HB_PAGE, prot, MAP_PRIVATE | MAP_ANON, -1, 0);      /* the test computer has 4 KiB pages */
    if (raw == MAP_FAILED) return raw;
    uint64_t skip = -(uintptr_t)raw & (HB_PAGE - 1);
    if (skip) munmap(raw, skip);
    munmap(raw + skip + len, HB_PAGE - skip);
    return raw + skip;
#endif
}

static void add_region(hb_region **list, int *n, int *cap, uint64_t at, uint64_t len)
{
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 32;
        *list = realloc(*list, (size_t)*cap * sizeof **list);
        if (!*list) abort();
    }
    (*list)[(*n)++] = (hb_region){ at, len, false };
}

void hb_region_add(hb_memory *m, uint64_t at, uint64_t len)
{
    add_region(&m->regions, &m->nregions, &m->capregions, at, len);
    stats.bytes_mapped += len;
}

/* Is all of [at, at+len) memory this program mapped itself? Fixed mappings may only replace such memory. */
bool hb_region_owned(hb_memory *m, uint64_t at, uint64_t len)
{
    uint64_t end = at + len;
    while (at < end) {
        bool hit = false;
        for (int i = 0; i < m->nregions && !hit; i++) {
            hb_region *r = &m->regions[i];
            if (at >= r->at && at < r->at + r->len) { at = r->at + r->len; hit = true; }
        }
        if (!hit) return false;
    }
    return true;
}

/* Unmap whatever part of the range is this program's own. Nothing else in the app can be touched this way. */
void hb_region_unmap(hb_memory *m, uint64_t at, uint64_t len)
{
    uint64_t end = at + len;
    int n = m->nregions, k = 0;
    for (int i = 0; i < n; i++) {
        hb_region r = m->regions[i];
        uint64_t lo = at > r.at ? at : r.at, hi = end < r.at + r.len ? end : r.at + r.len;
        if (lo >= hi) continue;
        munmap((void *)(uintptr_t)lo, hi - lo);
        m->regions[i].len = lo - r.at;
        if (hi < r.at + r.len) { hb_region_add(m, hi, r.at + r.len - hi); m->regions[m->nregions - 1].shared = r.shared; }
    }
    for (int i = 0; i < m->nregions; i++)
        if (m->regions[i].len) m->regions[k++] = m->regions[i];
    m->nregions = k;
    k = 0;
    for (int i = 0; i < m->nmodules; i++)
        if (m->modules[i].at < at || m->modules[i].at >= end) m->modules[k++] = m->modules[i];
    m->nmodules = k;
}

const hb_module *hb_module_at(const hb_memory *m, uint64_t at)
{
    for (int i = m->nmodules - 1; i >= 0; i--)
        if (at >= m->modules[i].at && at < m->modules[i].at + m->modules[i].program->span) return &m->modules[i];
    return NULL;
}

bool hb_place(hb_memory *m, const hb_program *p, uint64_t at)
{
    uint8_t *a = (uint8_t *)(uintptr_t)at;
    if (mmap(a + p->code_size, p->span - p->code_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == MAP_FAILED) return false;
    if (!hb_port_place(p, a)) return false;
    memcpy(a + p->code_size, p->data, p->data_len);
    hb_port_slots((hb_manifest *)(a + p->code_size));
    if (m->nmodules == m->capmodules) {
        m->capmodules = m->capmodules ? m->capmodules * 2 : 16;
        m->modules = realloc(m->modules, (size_t)m->capmodules * sizeof *m->modules);
        if (!m->modules) abort();
    }
    m->modules[m->nmodules++] = (hb_module){ at, p };
    return true;
}

static void memory_unref(hb_memory *m)
{
    if (!m || --m->refs) return;
    for (int i = 0; i < m->nregions; i++) munmap((void *)(uintptr_t)m->regions[i].at, m->regions[i].len);
    free(m->regions);
    free(m->modules);
    free(m);
}

static uint64_t place_new(hb_memory *m, const hb_program *p)
{
    void *at = hb_map_new(p->span, PROT_READ | PROT_WRITE);
    if (at == MAP_FAILED) return 0;
    hb_region_add(m, (uint64_t)(uintptr_t)at, p->span);
    return hb_place(m, p, (uint64_t)(uintptr_t)at) ? (uint64_t)(uintptr_t)at : 0;
}

/* ---- starting ---- */

static hb_memory *memory_new(const hb_program *p, uint64_t *base, uint64_t *linker, const hb_program **linker_program)
{
    hb_memory *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->refs = 1;
    m->program = p;
    *linker = 0;
    if (!(*base = place_new(m, p))) { memory_unref(m); return NULL; }
    if (p->info.has_interp) {
        char path[1024];
        hb_program *l = hb_canonical("/", "/lib/ld-musl-aarch64.so.1", true, path) ? hb_find_program(path) : NULL;
        if (!l || !hb_load(l) || !(*linker = place_new(m, l))) { memory_unref(m); return NULL; }
        *linker_program = l;
    }
    return m;
}

static int count(char *const *v) { int n = 0; while (v && v[n]) n++; return n; }

/* Memory for a new program, with argc/argv/envp/auxv laid out the way the kernel hands them over, and where to begin. */
static hb_memory *prepare(const hb_program *p, char *const *argv, char *const *envp, hb_ctx *c, char **cmdline, size_t *cmdline_len)
{
    uint64_t base, linker;
    const hb_program *lp = NULL;
    int argc = count(argv), envc = count(envp);
    size_t text = strlen(p->guest_path) + 1, args = 0;
    for (int i = 0; i < argc; i++) args += strlen(argv[i]) + 1;
    for (int i = 0; i < envc; i++) text += strlen(envp[i]) + 1;
    text += args;
    if (text > 2u << 20 || argc + envc > 16384) return NULL;
    hb_memory *m = memory_new(p, &base, &linker, &lp);
    if (!m) return NULL;
    uint8_t *stack = hb_map_new(STACK_SIZE, PROT_READ | PROT_WRITE);
    if (stack == MAP_FAILED) { memory_unref(m); return NULL; }
    hb_region_add(m, (uint64_t)(uintptr_t)stack, STACK_SIZE);
    mprotect(stack, HB_PAGE, PROT_NONE);
    uint8_t *q = stack + STACK_SIZE - text, *s = q;
    q = (uint8_t *)((uintptr_t)q & ~(uintptr_t)15) - 16;
    uint64_t random = (uint64_t)(uintptr_t)q;
    hb_random(q, 16);
    /* What this processor can do, as Linux names it: FP, NEON, AES, PMULL, SHA1, SHA2, CRC32. */
    const uint64_t hwcap = 1 | 2 | 1 << 3 | 1 << 4 | 1 << 5 | 1 << 6 | 1 << 7;
    uint64_t name = (uint64_t)(uintptr_t)(s + text - strlen(p->guest_path) - 1);
    const uint64_t aux[] = { 3, base + p->info.phdr, 4, 56, 5, p->info.phnum, 6, HB_PAGE, 7, linker, 9, base + p->info.entry, 11, 0, 12, 0,
                             13, 0, 14, 0, 16, hwcap, 17, 100, 23, 0, 25, random, 26, 0, 31, name, 0, 0 };
    size_t words = 1 + (size_t)argc + 1 + (size_t)envc + 1 + sizeof aux / 8;
    uint64_t *w = (uint64_t *)(((uintptr_t)q - words * 8) & ~(uintptr_t)15);
    memset(c, 0, sizeof *c);
    c->sp = (uint64_t)(uintptr_t)w;
    c->pc = linker ? linker + lp->info.entry : base + p->info.entry;
    *cmdline_len = args;
    *cmdline = malloc(args + 1);
    *w++ = (uint64_t)argc;
    uint8_t *first = s;
    for (int i = 0; i < argc; i++) { size_t n = strlen(argv[i]) + 1; memcpy(s, argv[i], n); *w++ = (uint64_t)(uintptr_t)s; s += n; }
    if (*cmdline) memcpy(*cmdline, first, args);
    *w++ = 0;
    for (int i = 0; i < envc; i++) { size_t n = strlen(envp[i]) + 1; memcpy(s, envp[i], n); *w++ = (uint64_t)(uintptr_t)s; s += n; }
    strcpy((char *)s, p->guest_path);
    *w++ = 0;
    memcpy(w, aux, sizeof aux);
    return m;
}

static void close_files(hb_process *p, bool only_cloexec)
{
    for (int i = 0; i < HB_FDS; i++)
        if (p->fds[i] && (!only_cloexec || p->cloexec[i])) {
            hb_file_put(p->fds[i]);
            p->fds[i] = NULL;
            p->cloexec[i] = 0;
        }
}

/* ---- signals ---- */

#define BIT(sig) (1ull << ((sig) - 1))
static bool ignored_by_default(int sig) { return sig == 17 || sig == 18 || sig == 23 || sig == 28 || (sig >= 19 && sig <= 22); }

bool hb_interrupted(void)
{
    hb_thread *t = hb_self;
    return t && (t->proc->dying || (t->proc->pending | t->pending) & ~t->blocked);
}

/* With hb_lock held. t is NULL for a signal to the whole program. */
static void post(hb_process *p, hb_thread *t, int sig)
{
    if (p->zombie || p->dying) return;
    uint64_t handler = p->actions[sig].handler;
    if (sig == 9) { hb_end_process(p, 9); return; }
    if (handler == 1 || (!handler && ignored_by_default(sig))) return;
    if (!handler) {
        bool blocked = t ? t->blocked & BIT(sig) : true;
        for (hb_thread *q = threads; q && !t; q = q->next) if (q->proc == p && !(q->blocked & BIT(sig))) blocked = false;
        if (!blocked) { hb_end_process(p, sig); return; }
    }
    if (t) t->pending |= BIT(sig); else p->pending |= BIT(sig);
    for (hb_thread *q = threads; q; q = q->next)
        if (q->proc == p && q != hb_self && (!t || q == t) && !(q->blocked & BIT(sig))) hb_port_interrupt(q);
    hb_futex_nudge(p);
    pthread_cond_broadcast(&hb_changed);
}

int64_t hb_kill(int pid, int tid, int sig)
{
    static const char *const names[] = { [4] = "illegal instruction", [5] = "trap", [6] = "abort", [7] = "bad memory access",
                                         [8] = "arithmetic error", [11] = "bad memory access" };
    if (sig < 0 || sig > 64) return -L_EINVAL;
    hb_process *me = hb_self ? hb_self->proc : NULL;
    int64_t r = -L_ESRCH;
    bool said = false;
    pthread_mutex_lock(&hb_lock);
    if (tid) {
        for (hb_thread *t = threads; t; t = t->next)
            if (t->tid == tid) {
                r = 0;
                if (t->proc == me && sig && sig < 12 && names[sig] && !me->actions[sig].handler && !me->dying) said = true;
                if (sig) post(t->proc, t, sig);
                break;
            }
    } else
        for (hb_process *p = hb_processes, *next; p; p = next) {
            next = p->next;
            if (p->zombie) continue;
            if (pid > 0 ? p->pid == pid : pid == 0 ? me && p->pgid == me->pgid : pid < -1 && p->pgid == -pid) { r = 0; if (sig) post(p, NULL, sig); }
        }
    pthread_mutex_unlock(&hb_lock);
    if (said) hb_say("[harbor] program %d crashed (%s)\n", me->pid, names[sig]);
    return r;
}

void hb_signal(int pid, int sig) { hb_kill(pid, 0, sig); }

/* What a handler finds on its stack: Linux's siginfo and ucontext for arm64, and behind them our own notes for the way back. */
typedef struct {
    int32_t info[32];
    uint64_t flags, link, stack[3], mask, unused[15], pad;
    uint64_t fault, regs[31], sp, pc, pstate, pad2;
    uint8_t reserved[512];
    uint64_t magic, frame, first_arg, restart, old_mask, pad3;
} sigframe;
_Static_assert(__builtin_offsetof(sigframe, fault) == 128 + 176, "Linux arm64 ucontext");

int64_t hb_sigsuspend(uint64_t mask)
{
    hb_thread *t = hb_self;
    pthread_mutex_lock(&hb_lock);
    t->suspended = t->blocked;
    t->was_suspended = true;
    t->blocked = mask & ~(BIT(9) | BIT(19));
    while (!hb_interrupted()) pthread_cond_wait(&hb_changed, &hb_lock);
    pthread_mutex_unlock(&hb_lock);
    return -L_EINTR;
}

int64_t hb_sigreturn(void) { return 0; }       /* the work is in hb_syscall_body, which knows both frames */

/* Which signal comes first, if any; prepares the handler's stack and registers. */
static hb_next deliver(hb_frame *f, uint64_t first_arg, bool may_restart, hb_ctx *c)
{
    hb_thread *t = hb_self;
    hb_process *p = t->proc;
    pthread_mutex_lock(&hb_lock);
    uint64_t ready = (p->pending | t->pending) & ~t->blocked;
    hb_next next = HB_GO_ON;
    if (p->dying) next = HB_GO_AWAY;
    while (ready && next == HB_GO_ON) {
        int sig = __builtin_ctzll(ready) + 1;
        ready &= ~BIT(sig);
        if (t->pending & BIT(sig)) t->pending &= ~BIT(sig); else p->pending &= ~BIT(sig);
        hb_action act = p->actions[sig];
        if (act.handler == 1 || (!act.handler && ignored_by_default(sig))) continue;
        const hb_module *m = act.handler ? hb_module_at(p->mem, act.handler) : NULL;
        if (!m || act.handler >= m->at + m->program->code_size) { hb_end_process(p, sig); next = HB_GO_AWAY; break; }
        uint64_t sp = (uint64_t)(uintptr_t)f - sizeof(sigframe) - 256;
        sigframe *s = (sigframe *)(uintptr_t)(sp & ~15ull);
        memset(s, 0, sizeof *s);
        s->info[0] = sig;
        const uint64_t *pushed = (const uint64_t *)(f + 1);
        memcpy(s->regs, f->x, sizeof s->regs);
        s->regs[29] = pushed[0], s->regs[30] = pushed[1];
        s->sp = (uint64_t)(uintptr_t)(pushed + 2);
        s->pc = hb_resume_pc(f);
        s->pstate = f->nzcv;
        s->magic = HB_MAGIC;
        s->frame = (uint64_t)(uintptr_t)f;
        s->first_arg = first_arg;
        s->restart = may_restart && act.flags & 0x10000000;
        s->mask = s->old_mask = t->was_suspended ? t->suspended : t->blocked;
        t->was_suspended = false;
        t->blocked = s->old_mask | act.mask | (act.flags & 0x40000000 ? 0 : BIT(sig));
        t->blocked &= ~(BIT(9) | BIT(19));
        if (act.flags & 0x80000000) p->actions[sig].handler = 0;
        memset(c, 0, sizeof *c);
        memcpy(c->x, f->x, sizeof f->x);        /* what a function has to preserve, it has to find: the way back relies on it */
        memcpy(c->q, f->q, sizeof c->q);
        c->x[29] = pushed[0];
        c->x[0] = (uint64_t)sig;
        c->x[1] = (uint64_t)(uintptr_t)s->info;
        c->x[2] = (uint64_t)(uintptr_t)&s->flags;
        c->x[30] = act.restorer;
        c->sp = (uint64_t)(uintptr_t)s;
        c->pc = act.handler;
        next = HB_GO_CTX;
    }
    if (t->was_suspended) { t->blocked = t->suspended; t->was_suspended = false; }
    pthread_mutex_unlock(&hb_lock);
    return next;
}

hb_next hb_syscall_body(hb_frame *f, hb_frame **other, hb_ctx *c)
{
    hb_thread *t = hb_self;
    hb_frame *now = f;
    int saved = errno;
    for (;;) {
        uint64_t nr = now->x[8], first_arg = now->x[0];
        bool restart = false;
        hb_n_syscalls++;
        int64_t r = hb_dispatch(now);
        if (t->proc->dying || t->exec_mem) return HB_GO_AWAY;
        if (nr == 139) {
            sigframe *s = (sigframe *)(uintptr_t)t->guest_sp;
            if (s->magic != HB_MAGIC) { hb_crash(11); return HB_GO_AWAY; }
            t->blocked = s->mask & ~(BIT(9) | BIT(19));
            now = (hb_frame *)(uintptr_t)s->frame;
            if (s->restart) { now->x[0] = s->first_arg; continue; }
        } else {
            now->x[0] = (uint64_t)r;
            /* reads, writes, waiting for a child and the like start again after a handler that asked for it */
            restart = r == -L_EINTR && (nr == 63 || nr == 64 || nr == 65 || nr == 66 || nr == 260 || nr == 202 || nr == 207 || nr == 98);
        }
        if (!((t->proc->pending | t->pending) & ~t->blocked) && !t->was_suspended) break;
        hb_next n = deliver(now, first_arg, restart, c);
        errno = saved;
        if (n != HB_GO_ON) return n;
        if (restart) { now->x[0] = first_arg; continue; }       /* what interrupted it turned out to be nothing */
        break;
    }
    errno = saved;
    *other = now;
    return now == f ? HB_GO_ON : HB_GO_FRAME;
}

/* ---- threads ---- */

static void *thread_main(void *arg)
{
    hb_thread *t = arg;
    hb_self = t;
    hb_process *p = t->proc;
    bool ok = hb_port_thread_begin(t);
    hb_ctx c = t->start;
    if (!ok) {
        pthread_mutex_lock(&hb_lock);
        hb_end_process(p, 127 << 8);
        pthread_mutex_unlock(&hb_lock);
    }
    while (ok && !p->dying) {
        hb_port_set_tls(t, t->tls);
        hb_port_enter(t, &c);
        if (!t->exec_mem) break;
        /* execve: go on as another program, in memory of its own. */
        pthread_mutex_lock(&hb_lock);
        close_files(p, true);
        memory_unref(p->mem);
        p->mem = t->exec_mem;
        t->exec_mem = NULL;
        for (int i = 1; i <= 64; i++) if (p->actions[i].handler != 1) p->actions[i] = (hb_action){ 0 };
        p->borrows = false;
        pthread_cond_broadcast(&hb_changed);
        pthread_mutex_unlock(&hb_lock);
        c = t->start;
        t->tls = t->clear_tid = 0;
    }
    hb_port_set_tls(t, 0);
    pthread_mutex_lock(&hb_lock);
    if (t->exec_mem) memory_unref(t->exec_mem);
    if (t->clear_tid && !p->dying && hb_region_owned(p->mem, t->clear_tid, 4)) {
        *(volatile uint32_t *)(uintptr_t)t->clear_tid = 0;
        pthread_mutex_unlock(&hb_lock);
        hb_futex_wake(t->clear_tid, 1);
        pthread_mutex_lock(&hb_lock);
    }
    if (t->unmap_len) hb_region_unmap(p->mem, t->unmap_at, t->unmap_len);
    for (hb_thread **q = &threads; *q; q = &(*q)->next)
        if (*q == t) { *q = t->next; break; }
    if (--p->nthreads == 0) {
        if (p->ppid == 1 || p->pid == 1) {              /* started by init: worth a line in the boot log */
            char name[64], line[200];
            size_t k = 0;                               /* a service that is not part of the image runs under its settings file's name */
            const char *arg = p->cmdline ? p->cmdline : "?", *file = NULL;
            for (size_t i = 0; p->cmdline && i < p->cmdline_len; i += strlen(p->cmdline + i) + 1) if (strstr(p->cmdline + i, "/profile/")) file = p->cmdline + i;
            const char *s = strrchr(file ? file : arg, '/');
            for (s = s ? s + 1 : file ? file : arg; *s && *s != '.' && k < sizeof name - 1; s++) name[k++] = *s;
            name[k] = 0;
            int st = p->status;
            k = (size_t)snprintf(line, sizeof line, st & 127 ? "[harbor] %s (%d) was ended by signal %d\n" : "[harbor] %s (%d) ended with result %d\n",
                                 name, p->pid, st & 127 ? st & 127 : st >> 8 & 255);
            if (hb_out) hb_out(hb_out_user, HB_BOOT_LOG, line, k);
        }
        close_files(p, false);
        memory_unref(p->mem);
        p->mem = NULL;
        p->borrows = false;
        p->zombie = true;
        bool init = false;
        for (hb_process *q = hb_processes; q; q = q->next) if (q->pid == 1 && !q->zombie) init = true;
        for (hb_process **q = &hb_processes; *q;) {     /* its own ended children have nobody left to collect them, except init */
            hb_process *k = *q;
            if (k->ppid == p->pid) k->ppid = 1;
            if (!init && k->ppid == 1 && k->zombie && !k->stopping && k != p) { *q = k->next; free(k->cmdline); free(k); } else q = &k->next;
        }
        for (hb_process *q = hb_processes; q; q = q->next) if (q->pid == p->ppid) { post(q, NULL, 17); break; }
        pthread_cond_broadcast(&hb_changed);
    }
    pthread_mutex_unlock(&hb_lock);
    hb_port_thread_end(t);
    hb_self = NULL;
#ifdef HB_GUARD
    mprotect(t, HB_PAGE, PROT_NONE);        /* kept: a late use of it is found */
#else
    free(t);
#endif
    return NULL;
}

/* With hb_lock held. */
static hb_thread *thread_start(hb_process *p, const hb_ctx *c, int tid, uint64_t tls, uint64_t clear_tid)
{
    hb_thread *t = NULL;
#ifdef HB_GUARD
    if (posix_memalign((void **)&t, HB_PAGE, (sizeof *t + HB_PAGE) & ~(HB_PAGE - 1))) return NULL;
#else
    if (posix_memalign((void **)&t, 16, sizeof *t)) return NULL;
#endif
    memset(t, 0, sizeof *t);
    t->proc = p;
    t->start = *c;
    t->tid = tid;
    t->tls = tls;
    t->clear_tid = clear_tid;
#ifdef HB_GUARD
    mprotect(t, HB_PAGE, PROT_READ);
#endif
    t->in_host = true;
    if (hb_self) t->blocked = hb_self->blocked;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 1u << 20);
    t->next = threads;
    threads = t;
    p->nthreads++;
    int r = pthread_create(&t->host, &a, thread_main, t);
    pthread_attr_destroy(&a);
    if (r) { threads = t->next; p->nthreads--; free(t); return NULL; }
    stats.threads++;
    return t;
}

static hb_process *process_new(const hb_process *parent)
{
    hb_process *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->pid = p->pgid = next_id++;
    p->umask = 022;
    strcpy(p->cwd, "/");
    if (parent) {
        p->ppid = parent->pid;
        p->booted = parent->booted;
        p->uid = parent->uid, p->gid = parent->gid, p->token = parent->token, p->first_token = parent->first_token;
        p->pgid = parent->pgid;
        p->umask = parent->umask;
        strcpy(p->cwd, parent->cwd);
        memcpy(p->actions, parent->actions, sizeof p->actions);
        p->cmdline = malloc(parent->cmdline_len + 1);
        if (p->cmdline) memcpy(p->cmdline, parent->cmdline, p->cmdline_len = parent->cmdline_len);
    }
    return p;
}

static void process_link(hb_process *p)
{
    p->next = hb_processes;
    hb_processes = p;
    stats.programs++;
    uint64_t live = 0;
    for (hb_process *q = hb_processes; q; q = q->next) live += !q->zombie;
    if (live > stats.peak_programs) stats.peak_programs = live;
}

/* With hb_lock held: forget a process that has ended. */
static void forget(hb_process *z)
{
    for (hb_process **q = &hb_processes; *q; q = &(*q)->next)
        if (*q == z) { *q = z->next; break; }
    free(z->cmdline);
    free(z);
}

/* ---- fork ---- */

typedef struct { uint64_t at, len; void *saved; } piece;
struct hb_snapshot { hb_region *regions; int nregions; hb_module *modules; int nmodules; uint8_t *brk_now, *brk_base, *brk_end; piece *pieces; int npieces, cap; };

static void put_aside(hb_memory *m, hb_snapshot *s)
{
    memset(s, 0, sizeof *s);
    s->regions = malloc((size_t)m->nregions * sizeof *s->regions);
    s->modules = malloc((size_t)m->nmodules * sizeof *s->modules);
    if (!s->regions || !s->modules) abort();
    memcpy(s->regions, m->regions, (size_t)(s->nregions = m->nregions) * sizeof *s->regions);
    memcpy(s->modules, m->modules, (size_t)(s->nmodules = m->nmodules) * sizeof *s->modules);
    s->brk_base = m->brk_base, s->brk_now = m->brk_now, s->brk_end = m->brk_end;
    for (int i = 0; i < m->nregions; i++) {
        uint64_t at = m->regions[i].at, end = at + m->regions[i].len;
        if (m->regions[i].shared) continue;
        while (at < end) {
            uint64_t stop = end;
            bool code = false;
            for (int k = 0; k < m->nmodules; k++) {             /* signed code never changes */
                uint64_t lo = m->modules[k].at, hi = lo + m->modules[k].program->code_size;
                if (at >= lo && at < hi) { code = true; stop = hi < end ? hi : end; break; }
                if (lo > at && lo < stop) stop = lo;
            }
            if (!code) {
                if (s->npieces == s->cap) {
                    s->cap = s->cap ? s->cap * 2 : 64;
                    s->pieces = realloc(s->pieces, (size_t)s->cap * sizeof *s->pieces);
                    if (!s->pieces) abort();
                }
                s->pieces[s->npieces++] = (piece){ at, stop - at, hb_port_save(at, stop - at) };
            }
            at = stop;
        }
    }
}

static void put_back(hb_memory *m, hb_snapshot *s)
{
    /* What the child mapped goes; what it had from the parent comes back as it was. */
    for (int i = 0; i < m->nregions; i++) {
        uint64_t at = m->regions[i].at, end = at + m->regions[i].len;
        while (at < end) {
            uint64_t stop = end;
            bool old = false;
            for (int k = 0; k < s->nregions; k++) {
                uint64_t lo = s->regions[k].at, hi = lo + s->regions[k].len;
                if (at >= lo && at < hi) { old = true; stop = hi < end ? hi : end; break; }
                if (lo > at && lo < stop) stop = lo;
            }
            if (!old) munmap((void *)(uintptr_t)at, stop - at);
            at = stop;
        }
    }
    for (int i = 0; i < s->npieces; i++) hb_port_restore(s->pieces[i].saved, s->pieces[i].at, s->pieces[i].len);
    free(s->pieces);
    free(m->regions);
    free(m->modules);
    m->regions = s->regions, m->nregions = m->capregions = s->nregions;
    m->modules = s->modules, m->nmodules = m->capmodules = s->nmodules;
    m->brk_base = s->brk_base, m->brk_now = s->brk_now, m->brk_end = s->brk_end;
}

int64_t hb_clone(hb_frame *f)
{
    hb_thread *t = hb_self;
    hb_process *me = t->proc;
    uint64_t flags = f->x[0], stack = f->x[1];
    const uint64_t THREAD = 0x10000, VM = 0x100, VFORK = 0x4000;
    if (flags & THREAD ? !(flags & VM) : flags & VM && !(flags & VFORK)) return -L_EINVAL;
    hb_ctx c;
    memset(&c, 0, sizeof c);
    memcpy(c.x, f->x, sizeof f->x);
    memcpy(c.q, f->q, sizeof c.q);
    const uint64_t *pushed = (const uint64_t *)(f + 1);         /* the stub put the program's x29 and x30 just above the frame */
    c.x[0] = 0;
    c.x[29] = pushed[0];
    c.x[30] = pushed[1];
    c.sp = stack ? stack : (uint64_t)(uintptr_t)(pushed + 2);
    c.pc = hb_resume_pc(f);

    pthread_mutex_lock(&hb_lock);
    int64_t r = -L_EAGAIN;
    if (flags & THREAD) {
        int tid = next_id++;
        if (flags & 0x100000) *(uint32_t *)(uintptr_t)f->x[2] = (uint32_t)tid;
        if (flags & 0x1000000) *(uint32_t *)(uintptr_t)f->x[4] = (uint32_t)tid;
        if (thread_start(me, &c, tid, flags & 0x80000 ? f->x[3] : hb_port_get_tls(t), flags & 0x200000 ? f->x[4] : 0)) r = tid;
        pthread_mutex_unlock(&hb_lock);
        return r;
    }
    bool copy = !(flags & VM);
    if (copy && me->nthreads > 1) {
        pthread_mutex_unlock(&hb_lock);
        hb_say("[harbor] a program with several threads asked for fork(), which is not possible yet\n");
        return r;
    }
    hb_process *p = process_new(me);
    if (!p) { pthread_mutex_unlock(&hb_lock); return -L_ENOMEM; }
    hb_snapshot s;
    if (copy) put_aside(me->mem, &s);
    p->mem = me->mem;
    p->mem->refs++;
    p->borrows = true;
    for (int i = 0; i < HB_FDS; i++) {
        p->cloexec[i] = me->cloexec[i];
        p->fds[i] = hb_file_hold(me->fds[i]);
    }
    process_link(p);
    if (flags & 0x1000000) *(uint32_t *)(uintptr_t)f->x[4] = (uint32_t)p->pid;
    if (thread_start(p, &c, p->pid, hb_port_get_tls(t), flags & 0x200000 ? f->x[4] : 0)) {
        r = p->pid;
        while (p->borrows) {
            if (me->dying) hb_end_process(p, 9);
            pthread_cond_wait(&hb_changed, &hb_lock);
        }
    } else {
        close_files(p, false);
        p->mem->refs--;
        forget(p);
    }
    if (copy) put_back(me->mem, &s);
    pthread_mutex_unlock(&hb_lock);
    return r;
}

/* The first line of a script names the program that runs it. */
static bool script(const char *canonical, char line[256])
{
    char h[2200];
    snprintf(h, sizeof h, "%s%s", !strncmp(canonical, "/system/", 8) ? hb_system : hb_root, canonical);
    int fd = open(h, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t n = read(fd, line, 255);
    close(fd);
    if (n < 3 || line[0] != '#' || line[1] != '!') return false;
    line[n] = 0;
    line[strcspn(line, "\n")] = 0;
    return true;
}

int64_t hb_execve(const char *path, char *const *argv, char *const *envp)
{
    hb_thread *t = hb_self;
    char c[1024], line[256];
    if (!path) return -L_EFAULT;
    if (!path[0] || !hb_canonical(t->proc->cwd, path, true, c)) return -L_ENOENT;
    hb_program *prog = hb_find_program(c);
    char *own[260] = { NULL };
    if (!prog) {
        if (!script(c, line)) {
            char h[2200];
            snprintf(h, sizeof h, "%s%s", !strncmp(c, "/system/", 8) ? hb_system : hb_root, c);
            return access(h, F_OK) ? -L_ENOENT : -L_ENOEXEC;
        }
        char *s = line + 2, *extra;
        while (*s == ' ') s++;
        extra = s + strcspn(s, " \t");
        if (*extra) { *extra++ = 0; while (*extra == ' ') extra++; }
        if (!hb_canonical("/", s, true, c) || !(prog = hb_find_program(c))) return -L_ENOENT;
        int n = 0;
        own[n++] = s;
        if (*extra) own[n++] = extra;
        own[n++] = (char *)(uintptr_t)path;
        for (int i = 1; argv && argv[0] && argv[i] && n < 259; i++) own[n++] = argv[i];
        argv = own;
    }
    if (t->proc->nthreads != 1) return -L_EAGAIN;
    if (!hb_load(prog)) { hb_say("[harbor] %s: %s\n", prog->guest_path, prog->error); return -L_EACCES; }
    pthread_mutex_lock(&hb_lock);
    char *cmdline = NULL;
    size_t len = 0;
    t->exec_mem = prepare(prog, argv, envp, &t->start, &cmdline, &len);
    if (t->exec_mem) {
        free(t->proc->cmdline);
        t->proc->cmdline = cmdline;
        t->proc->cmdline_len = len;
    }
    pthread_mutex_unlock(&hb_lock);
    return t->exec_mem ? 0 : -L_ENOMEM;     /* the caller leaves, and thread_main carries on with exec_mem */
}

/* ---- ending ---- */

/* Threads that are running or blocked have to be told until they have all gone: a single nudge can arrive just too early. */
static void *stop_threads(void *arg)
{
    hb_process *p = arg;
    for (;;) {
        pthread_mutex_lock(&hb_lock);
        if (!p->nthreads) { p->stopping = false; pthread_cond_broadcast(&hb_changed); pthread_mutex_unlock(&hb_lock); return NULL; }
        for (hb_thread *t = threads; t; t = t->next)
            if (t->proc == p) hb_port_interrupt(t);
        hb_futex_nudge(p);
        pthread_cond_broadcast(&hb_changed);
        pthread_mutex_unlock(&hb_lock);
        nanosleep(&(struct timespec){ 0, 2000000 }, NULL);
    }
}

void hb_end_process(hb_process *p, int status)
{
    if (p->dying || p->zombie) return;
    p->dying = true;
    p->status = status;
    hb_futex_nudge(p);
    pthread_cond_broadcast(&hb_changed);
    if (p->nthreads == 1 && hb_self && hb_self->proc == p) return;      /* it is on its way out by itself */
    pthread_t th;
    p->stopping = true;
    if (pthread_create(&th, NULL, stop_threads, p)) p->stopping = false; else pthread_detach(th);
}

void hb_crash(int sig)
{
    hb_process *p = hb_self->proc;
    static const char *const names[] = { [4] = "illegal instruction", [5] = "trap", [6] = "abort", [7] = "bad memory access",
                                         [8] = "arithmetic error", [11] = "bad memory access" };
    hb_say("[harbor] program %d crashed (%s)\n", p->pid, sig < 12 && names[sig] ? names[sig] : "signal");
    pthread_mutex_lock(&hb_lock);
    hb_end_process(p, sig);
    pthread_mutex_unlock(&hb_lock);
}

int64_t hb_wait4(int pid, int *status, int options)
{
    hb_process *me = hb_self->proc;
    pthread_mutex_lock(&hb_lock);
    int64_t r;
    for (;;) {
        hb_process *done = NULL;
        bool any = false;
        for (hb_process *p = hb_processes; p; p = p->next) {
            if (p->ppid != me->pid || (pid > 0 && p->pid != pid) || (pid < -1 && p->pgid != -pid)) continue;
            any = true;
            if (p->zombie && !p->stopping) done = p;
        }
        if (done) { r = done->pid; if (status) *status = done->status; forget(done); break; }
        if (!any) { r = -L_ECHILD; break; }
        if (options & 1) { r = 0; break; }
        if (hb_interrupted()) { r = -L_EINTR; break; }
        pthread_cond_wait(&hb_changed, &hb_lock);
    }
    pthread_mutex_unlock(&hb_lock);
    return r;
}

/* ---- from the app ---- */

static int start_as(int want, const char *guest_path, const char *const *argv, int input, char *err, size_t errlen)
{
    static char *const env[] = { "HOME=/data", "PATH=/system/bin", "TMPDIR=/data", "LANG=C.UTF-8", "TERM=dumb", "USER=root", "SHELL=/system/bin/sh",
                                  "PS1=" HB_PROMPT_START "$PWD" HB_PROMPT_END, NULL };
    char path[1024];
    err[0] = 0;
    if (!hb_check_program(guest_path, err, errlen)) { if (input >= 0) close(input); return -1; }
    hb_canonical("/", guest_path, true, path);
    const hb_program *prog = hb_find_program(path);
    pthread_mutex_lock(&hb_lock);
    hb_process *p = process_new(NULL);
    hb_ctx c;
    if (p && want) p->pid = p->pgid = want, p->booted = true;
    if (p) p->mem = prepare(prog, (char *const *)(uintptr_t)argv, env, &c, &p->cmdline, &p->cmdline_len);
    if (!p || !p->mem) {
        pthread_mutex_unlock(&hb_lock);
        snprintf(err, errlen, "could not make a copy of the program");
        if (p) { free(p->cmdline); free(p); }
        if (input >= 0) close(input);
        return -1;
    }
    p->fds[0] = input >= 0 ? hb_file_new(HB_HOST, input) : hb_file_new(HB_EMPTY, -1);
    p->fds[1] = hb_file_new(want ? HB_LOG : HB_OUTPUT, want ? -1 : 1);
    p->fds[2] = hb_file_new(want ? HB_LOG : HB_OUTPUT, want ? -1 : 2);
    strcpy(p->cwd, "/data");
    process_link(p);
    int pid = p->pid;
    if (!thread_start(p, &c, pid, 0, 0)) {
        close_files(p, false);
        memory_unref(p->mem);
        forget(p);
        pid = -1;
        snprintf(err, errlen, "could not start a thread");
    }
    pthread_mutex_unlock(&hb_lock);
    return pid;
}

int hb_start(const char *guest_path, int argc, const char *const *argv, int input, char *err, size_t errlen)
{
    (void)argc;
    return start_as(0, guest_path, argv, input, err, errlen);
}

void hb_interrupt_children(int pid)
{
    pthread_mutex_lock(&hb_lock);
    for (hb_process *p = hb_processes, *next; p; p = next) {
        next = p->next;
        if (p->zombie || p->pid == pid || p->pgid != pid) continue;
        if (p->actions[2].handler > 1 && !p->borrows) post(p, NULL, 2); else hb_end_process(p, 2);
    }
    pthread_mutex_unlock(&hb_lock);
}

int hb_wait(int pid, int timeout_ms)
{
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += timeout_ms / 1000;
    pthread_mutex_lock(&hb_lock);
    hb_process *p = hb_processes;
    while (p && p->pid != pid) p = p->next;
    if (!p) { pthread_mutex_unlock(&hb_lock); return -1; }
    bool late = false;
    while (!p->zombie || p->stopping) {
        if (late || !timeout_ms) pthread_cond_wait(&hb_changed, &hb_lock);
        else if (pthread_cond_timedwait(&hb_changed, &hb_lock, &until) == ETIMEDOUT) {
            late = true;
            for (hb_process *q = hb_processes; q; q = q->next) if (!q->zombie && !q->daemon) hb_end_process(q, 9);
        }
    }
    int st = p->status;
    forget(p);
    pthread_mutex_unlock(&hb_lock);
    return late ? 124 : st & 127 ? 128 + (st & 127) : st >> 8 & 255;
}

bool hb_booted(void)
{
    pthread_mutex_lock(&hb_lock);
    bool on = false;
    for (hb_process *p = hb_processes; p; p = p->next) if (p->pid == 1 && !p->zombie) on = true;
    pthread_mutex_unlock(&hb_lock);
    return on;
}

int hb_services(void)
{
    int n = 0;
    pthread_mutex_lock(&hb_lock);
    for (hb_process *p = hb_processes; p; p = p->next) n += p->booted && p->pid != 1 && !p->zombie && !p->borrows;
    pthread_mutex_unlock(&hb_lock);
    return n;
}

void hb_service_list(char *buf, size_t len)
{
    size_t n = 0;
    if (len) buf[0] = 0;
    pthread_mutex_lock(&hb_lock);
    for (hb_process *p = hb_processes; p; p = p->next) {
        if (!p->booted || p->pid == 1 || p->zombie || p->borrows || !p->cmdline || !p->cmdline_len) continue;
        size_t first = strnlen(p->cmdline, p->cmdline_len);
        bool more = first + 1 < p->cmdline_len;
        int k = snprintf(buf + n, len - n, "%d\t%d\t%.*s\t%.*s\n", p->pid, p->nthreads, (int)first, p->cmdline,
                         more ? (int)strnlen(p->cmdline + first + 1, p->cmdline_len - first - 1) : 0, more ? p->cmdline + first + 1 : "");
        if (k < 0 || n + (size_t)k >= len) { if (len) buf[n] = 0; break; }
        n += (size_t)k;
    }
    pthread_mutex_unlock(&hb_lock);
}

void hb_shutdown(void)
{
    pthread_mutex_lock(&hb_lock);
    for (hb_process *p = hb_processes; p; p = p->next) if (p->booted) hb_end_process(p, 9);
    pthread_mutex_unlock(&hb_lock);
}

/* Everything in one folder of ours; links are removed, not followed. */
static void empty_folder(const char *path)
{
    DIR *d = opendir(path);
    if (!d) return;
    for (struct dirent *x; (x = readdir(d));) {
        char h[1400];
        struct stat s;
        if (!strcmp(x->d_name, ".") || !strcmp(x->d_name, "..") || snprintf(h, sizeof h, "%s/%s", path, x->d_name) >= (int)sizeof h || lstat(h, &s)) continue;
        if (S_ISDIR(s.st_mode)) { empty_folder(h); rmdir(h); } else unlink(h);
    }
    closedir(d);
}

int hb_boot(char *err, size_t errlen)
{
    static const char *const init[] = { "/system/bin/init", "--second-stage", NULL };
    if (hb_booted()) { snprintf(err, errlen, "it is already running"); return -1; }
    /* A device starts with an empty /dev. What was there refers to the last boot: the table of settings has addresses in it. */
    char dev[1100];
    snprintf(dev, sizeof dev, "%s/dev", hb_root);
    empty_folder(dev);
    /* What the first stage of init, which looks for disks, would have left behind. */
    static const char *const dirs[] = { "dev", "dev/unix", "dev/unix/socket", "dev/pts", "dev/__parameters__", "dev/block", "data", "data/log", "storage", "mnt", "config",
                                        "sys", "tmp" };
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) {
        char h[1200];
        snprintf(h, sizeof h, "%s/%s", hb_root, dirs[i]);
        mkdir(h, 0755);
    }
    char disk[1200];                                    /* the disk for /data that the boot scripts wait for; /data is here already */
    snprintf(disk, sizeof disk, "%s/dev/block/vdd", hb_root);
    int d = open(disk, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
    if (d >= 0) close(d);
    return start_as(1, init[0], init, -1, err, errlen);
}

int hb_run(const char *guest_path, int argc, const char *const *argv, int timeout_ms, char *err, size_t errlen)
{
    int pid = hb_start(guest_path, argc, argv, -1, err, errlen);
    if (pid < 0) return -1;
    int r = hb_wait(pid, timeout_ms);
    if (r == 124) snprintf(err, errlen, "stopped after %d seconds", timeout_ms / 1000);
    return r;
}
