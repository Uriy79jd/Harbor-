/*
 * Processes and threads. iOS gives an app one process, so every HarmonyOS program here is a set of threads in it, with its own copy
 * of the program's image, its own memory list and its own file numbers. Starting a program works the way HarmonyOS's posix_spawn asks
 * for it: a child that borrows its parent's memory until it calls execve. fork() with a copied address space is not possible.
 */
#include "harbor_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define STACK_SIZE (8u << 20)
#define MAX_PROGRAMS 32

pthread_mutex_t hb_lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t hb_children = PTHREAD_COND_INITIALIZER;
char hb_root[1024];
hb_output_fn hb_out;
void *hb_out_user;
_Thread_local hb_thread *hb_self;
_Atomic uint64_t hb_n_syscalls;

static hb_program programs[MAX_PROGRAMS];
static int nprograms;
static hb_process *processes;
static hb_thread *threads;
static int next_id = 100;
static hb_stats stats;
static uint8_t missing[512];

void hb_init(const char *root, hb_output_fn out, void *user)
{
    snprintf(hb_root, sizeof hb_root, "%s", root);
    hb_out = out;
    hb_out_user = user;
    signal(SIGPIPE, SIG_IGN);
}

bool hb_add_program(const char *guest_path, const char *dylib_path, char *err, size_t errlen)
{
    for (int i = 0; i < nprograms; i++)
        if (!strcmp(programs[i].guest_path, guest_path)) return true;
    if (nprograms == MAX_PROGRAMS) { snprintf(err, errlen, "too many programs"); return false; }
    hb_program *p = &programs[nprograms];
    memset(p, 0, sizeof *p);
    if (!hb_port_load(dylib_path, p, err, errlen)) return false;
    snprintf(p->guest_path, sizeof p->guest_path, "%s", guest_path);
    nprograms++;
    return true;
}

static const hb_program *find_program(const char *path)
{
    for (int i = 0; i < nprograms; i++)
        if (!strcmp(programs[i].guest_path, path)) return &programs[i];
    return NULL;
}

void hb_get_stats(hb_stats *s)
{
    pthread_mutex_lock(&hb_lock);
    *s = stats;
    s->syscalls = hb_n_syscalls;
    s->live_programs = 0;
    for (hb_process *p = processes; p; p = p->next) s->live_programs += !p->zombie;
    pthread_mutex_unlock(&hb_lock);
}

/* True the first time a call is found missing; saying it once is enough. */
bool hb_note_missing(int nr)
{
    if (nr < 0 || nr >= 512 || missing[nr]) return false;
    return missing[nr] = 1;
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

void hb_region_add(hb_memory *m, uint64_t at, uint64_t len)
{
    if (m->nregions == m->capregions) {
        m->capregions = m->capregions ? m->capregions * 2 : 32;
        m->regions = realloc(m->regions, (size_t)m->capregions * sizeof *m->regions);
        if (!m->regions) abort();
    }
    m->regions[m->nregions++] = (hb_region){ at, len };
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
int hb_region_unmap(hb_memory *m, uint64_t at, uint64_t len)
{
    uint64_t end = at + len;
    int n = m->nregions;
    for (int i = 0; i < n; i++) {
        hb_region r = m->regions[i];
        uint64_t lo = at > r.at ? at : r.at, hi = end < r.at + r.len ? end : r.at + r.len;
        if (lo >= hi) continue;
        munmap((void *)(uintptr_t)lo, hi - lo);
        m->regions[i].len = lo - r.at;
        if (hi < r.at + r.len) hb_region_add(m, hi, r.at + r.len - hi);
    }
    int k = 0;
    for (int i = 0; i < m->nregions; i++)
        if (m->regions[i].len) m->regions[k++] = m->regions[i];
    m->nregions = k;
    return 0;
}

static hb_memory *memory_new(const hb_program *p)
{
    hb_memory *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->refs = 1;
    m->program = p;
    if (!(m->image = hb_port_instance(p))) { free(m); return NULL; }
    return m;
}

static void memory_unref(hb_memory *m)
{
    if (!m || --m->refs) return;
    for (int i = 0; i < m->nregions; i++) munmap((void *)(uintptr_t)m->regions[i].at, m->regions[i].len);
    free(m->regions);
    hb_port_free_instance(m->program, m->image);
    free(m);
}

/* ---- starting ---- */

/* Lay out argc/argv/envp/auxv the way the kernel hands them to a new program. */
static bool prepare_start(hb_memory *m, int argc, char *const *argv, int envc, char *const *envp, hb_ctx *c)
{
    uint8_t *stack = hb_map_new(STACK_SIZE, PROT_READ | PROT_WRITE);
    if (stack == MAP_FAILED) return false;
    hb_region_add(m, (uint64_t)(uintptr_t)stack, STACK_SIZE);
    mprotect(stack, HB_PAGE, PROT_NONE);
    const hb_manifest *mf = (const hb_manifest *)(m->image + m->program->manifest_off);
    uint64_t base = (uint64_t)((intptr_t)mf + mf->base_delta);
    size_t text = 0;
    for (int i = 0; i < argc; i++) text += strlen(argv[i]) + 1;
    for (int i = 0; i < envc; i++) text += strlen(envp[i]) + 1;
    if (text > 1u << 20 || argc + envc > 4096) return false;
    uint8_t *p = stack + STACK_SIZE - text, *s = p;
    p = (uint8_t *)((uintptr_t)p & ~(uintptr_t)15) - 16;
    uint64_t random = (uint64_t)(uintptr_t)p;
    if (!hb_random(p, 16)) return false;
    const uint64_t aux[] = { 3, base + mf->phdr, 4, 56, 5, mf->phnum, 6, HB_PAGE, 7, 0, 9, base + mf->entry, 11, 1000, 12, 1000,
                             13, 1000, 14, 1000, 16, 3 /* FP and NEON */, 17, 100, 23, 0, 25, random, 26, 0, 0, 0 };
    size_t words = 1 + (size_t)argc + 1 + (size_t)envc + 1 + sizeof aux / 8;
    uint64_t *w = (uint64_t *)(((uintptr_t)p - words * 8) & ~(uintptr_t)15);
    memset(c, 0, sizeof *c);
    c->sp = (uint64_t)(uintptr_t)w;
    c->pc = base + mf->entry;
    *w++ = (uint64_t)argc;
    for (int i = 0; i < argc; i++) { size_t n = strlen(argv[i]) + 1; memcpy(s, argv[i], n); *w++ = (uint64_t)(uintptr_t)s; s += n; }
    *w++ = 0;
    for (int i = 0; i < envc; i++) { size_t n = strlen(envp[i]) + 1; memcpy(s, envp[i], n); *w++ = (uint64_t)(uintptr_t)s; s += n; }
    *w++ = 0;
    memcpy(w, aux, sizeof aux);
    return true;
}

static void close_fds(hb_process *p, bool only_cloexec)
{
    for (int i = 0; i < 256; i++)
        if (p->fds[i] != HB_FD_FREE && (!only_cloexec || p->cloexec[i])) {
            if (p->fds[i] >= 0) close(p->fds[i]);
            p->fds[i] = HB_FD_FREE;
            p->cloexec[i] = 0;
        }
}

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
        memory_unref(p->mem);
        p->mem = t->exec_mem;
        t->exec_mem = NULL;
        close_fds(p, true);
        p->vfork_child = false;
        pthread_cond_broadcast(&hb_children);
        pthread_mutex_unlock(&hb_lock);
        c = t->start;
        t->tls = t->clear_tid = 0;
    }
    hb_port_set_tls(t, 0);
    pthread_mutex_lock(&hb_lock);
    if (t->exec_mem) memory_unref(t->exec_mem);
    if (t->clear_tid && !p->dying) {
        *(volatile uint32_t *)(uintptr_t)t->clear_tid = 0;
        pthread_mutex_unlock(&hb_lock);
        hb_futex_wake(t->clear_tid, 1);
        pthread_mutex_lock(&hb_lock);
    }
    if (t->unmap_len) hb_region_unmap(p->mem, t->unmap_at, t->unmap_len);
    for (hb_thread **q = &threads; *q; q = &(*q)->next)
        if (*q == t) { *q = t->next; break; }
    if (--p->nthreads == 0) {
        close_fds(p, false);
        memory_unref(p->mem);
        p->mem = NULL;
        p->vfork_child = false;
        p->zombie = true;
        for (hb_process **q = &processes; *q;) {        /* its own ended children have nobody left to collect them */
            hb_process *k = *q;
            if (k->ppid == p->pid) k->ppid = 1;
            if (k->ppid == 1 && k->zombie && !k->stopping && k != p) { *q = k->next; free(k); } else q = &k->next;
        }
        pthread_cond_broadcast(&hb_children);
    }
    pthread_mutex_unlock(&hb_lock);
    hb_port_thread_end(t);
    hb_self = NULL;
    free(t);
    return NULL;
}

/* With hb_lock held. */
static hb_thread *thread_start(hb_process *p, const hb_ctx *c, int tid, uint64_t tls, uint64_t clear_tid)
{
    hb_thread *t = NULL;
    if (posix_memalign((void **)&t, 16, sizeof *t)) return NULL;
    memset(t, 0, sizeof *t);
    t->proc = p;
    t->start = *c;
    t->tid = tid;
    t->tls = tls;
    t->clear_tid = clear_tid;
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

static hb_process *process_new(int ppid)
{
    hb_process *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->pid = next_id++;
    p->ppid = ppid;
    for (int i = 0; i < 256; i++) p->fds[i] = HB_FD_FREE;
    return p;
}

static void process_link(hb_process *p)
{
    p->next = processes;
    processes = p;
    stats.programs++;
    uint64_t live = 0;
    for (hb_process *q = processes; q; q = q->next) live += !q->zombie;
    if (live > stats.peak_programs) stats.peak_programs = live;
}

int64_t hb_clone(hb_frame *f)
{
    hb_thread *t = hb_self;
    uint64_t flags = f->x[0], stack = f->x[1];
    const uint64_t THREAD = 0x10000, VM = 0x100, VFORK = 0x4000;
    if (!(flags & VM)) {
        hb_say("[harbor] the program asked for fork(), which an iPhone app cannot do\n");
        return -38;
    }
    if (!(flags & THREAD) && !(flags & VFORK)) return -22;
    hb_ctx c;
    memset(&c, 0, sizeof c);
    memcpy(c.x, f->x, sizeof c.x);
    memcpy(c.q, f->q, sizeof c.q);
    const uint64_t *pushed = (const uint64_t *)(f + 1);         /* the stub put the program's x29 and x30 just above the frame */
    c.x[0] = 0;
    c.x[29] = pushed[0];
    c.x[30] = pushed[1];
    c.sp = stack ? stack : (uint64_t)(uintptr_t)(pushed + 2);
    c.pc = hb_port_resume_pc(f);

    pthread_mutex_lock(&hb_lock);
    int64_t r = -11;
    if (flags & THREAD) {
        int tid = next_id++;
        if (flags & 0x100000) *(uint32_t *)(uintptr_t)f->x[2] = (uint32_t)tid;
        if (flags & 0x1000000) *(uint32_t *)(uintptr_t)f->x[4] = (uint32_t)tid;
        if (thread_start(t->proc, &c, tid, flags & 0x80000 ? f->x[3] : hb_port_get_tls(t), flags & 0x200000 ? f->x[4] : 0)) r = tid;
    } else {
        hb_process *p = process_new(t->proc->pid);
        if (p) {
            p->mem = t->proc->mem;
            p->mem->refs++;
            p->vfork_child = true;
            for (int i = 0; i < 256; i++) {
                int h = t->proc->fds[i];
                p->fds[i] = h >= 0 ? fcntl(h, F_DUPFD_CLOEXEC, 3) : h;
                p->cloexec[i] = t->proc->cloexec[i];
            }
            int pid = p->pid;
            process_link(p);
            if (thread_start(p, &c, pid, hb_port_get_tls(t), 0)) {
                r = pid;
                while (p->vfork_child) pthread_cond_wait(&hb_children, &hb_lock);
            } else {
                processes = p->next;
                close_fds(p, false);
                p->mem->refs--;
                free(p);
            }
        }
    }
    pthread_mutex_unlock(&hb_lock);
    return r;
}

static int count(char *const *v) { int n = 0; while (v && v[n]) n++; return n; }

int64_t hb_execve(const char *path, char *const *argv, char *const *envp)
{
    hb_thread *t = hb_self;
    if (!path) return -14;
    const hb_program *prog = find_program(path);
    if (!prog) return -2;
    if (t->proc->nthreads != 1) return -11;
    pthread_mutex_lock(&hb_lock);
    hb_memory *m = memory_new(prog);
    if (m && !prepare_start(m, count(argv), argv, count(envp), envp, &t->start)) { memory_unref(m); m = NULL; }
    t->exec_mem = m;
    pthread_mutex_unlock(&hb_lock);
    return m ? 0 : -12;                 /* the caller leaves, and thread_main carries on with exec_mem */
}

/* ---- ending ---- */

/* Threads that are running or blocked have to be told until they have all gone: a single nudge can arrive just too early. */
static void *stop_threads(void *arg)
{
    hb_process *p = arg;
    for (;;) {
        pthread_mutex_lock(&hb_lock);
        if (!p->nthreads) { p->stopping = false; pthread_cond_broadcast(&hb_children); pthread_mutex_unlock(&hb_lock); return NULL; }
        for (hb_thread *t = threads; t; t = t->next)
            if (t->proc == p) hb_port_interrupt(t);
        hb_futex_wake_all_of(p);
        pthread_cond_broadcast(&hb_children);
        pthread_mutex_unlock(&hb_lock);
        nanosleep(&(struct timespec){ 0, 2000000 }, NULL);
    }
}

void hb_end_process(hb_process *p, int status)
{
    if (p->dying) return;
    p->dying = true;
    p->status = status;
    hb_futex_wake_all_of(p);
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

int64_t hb_kill(int pid, int sig)
{
    int64_t r = -3;
    pthread_mutex_lock(&hb_lock);
    for (hb_process *p = processes; p; p = p->next)
        if (p->pid == pid && !p->zombie) {
            r = 0;
            /* What these do by default is nothing; everything else ends the program. */
            if (sig && sig != 17 && sig != 18 && sig != 23 && sig != 28) hb_end_process(p, sig);
        }
    pthread_mutex_unlock(&hb_lock);
    return r;
}

/* With hb_lock held: forget a process that has ended. */
static void reap(hb_process *z)
{
    for (hb_process **q = &processes; *q; q = &(*q)->next)
        if (*q == z) { *q = z->next; break; }
    free(z);
}

int64_t hb_wait4(int pid, int *status, int options)
{
    hb_process *me = hb_self->proc;
    pthread_mutex_lock(&hb_lock);
    int64_t r;
    for (;;) {
        hb_process *done = NULL;
        bool any = false;
        for (hb_process *p = processes; p; p = p->next) {
            if (p->ppid != me->pid || (pid > 0 && p->pid != pid)) continue;
            any = true;
            if (p->zombie && !p->stopping) done = p;
        }
        if (done) { r = done->pid; if (status) *status = done->status; reap(done); break; }
        if (!any) { r = -10; break; }
        if (options & 1) { r = 0; break; }
        if (me->dying) { r = -4; break; }
        pthread_cond_wait(&hb_children, &hb_lock);
    }
    pthread_mutex_unlock(&hb_lock);
    return r;
}

void hb_syscall_body(hb_frame *f)
{
    hb_n_syscalls++;
    int saved = errno;
    f->x[0] = (uint64_t)hb_dispatch(f);
    errno = saved;
}

int hb_run(const char *guest_path, int argc, const char *const *argv, int timeout_ms, char *err, size_t errlen)
{
    static char *const env[] = { "HOME=/data", "PATH=/system/bin", "TMPDIR=/data", "LANG=C.UTF-8", NULL };
    err[0] = 0;
    const hb_program *prog = find_program(guest_path);
    if (!prog) { snprintf(err, errlen, "%s is not in this app", guest_path); return -1; }
    pthread_mutex_lock(&hb_lock);
    hb_process *p = process_new(1);
    hb_ctx c;
    if (p) p->mem = memory_new(prog);
    if (!p || !p->mem || !prepare_start(p->mem, argc, (char *const *)(uintptr_t)argv, 4, env, &c)) {
        snprintf(err, errlen, "could not make a copy of the program (%s)", strerror(errno));
        if (p) { memory_unref(p->mem); free(p); }
        pthread_mutex_unlock(&hb_lock);
        return -1;
    }
    p->ppid = 0;
    p->fds[0] = HB_FD_EMPTY;
    p->fds[1] = p->fds[2] = HB_FD_OUTPUT;
    process_link(p);
    if (!thread_start(p, &c, p->pid, 0, 0)) {
        reap(p);
        pthread_mutex_unlock(&hb_lock);
        snprintf(err, errlen, "could not start a thread");
        return -1;
    }
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += timeout_ms / 1000;
    bool late = false;
    while (!p->zombie || p->stopping) {
        if (late) pthread_cond_wait(&hb_children, &hb_lock);
        else if (pthread_cond_timedwait(&hb_children, &hb_lock, &until) == ETIMEDOUT) {
            late = true;
            for (hb_process *q = processes; q; q = q->next) if (!q->zombie) hb_end_process(q, 9);
        }
    }
    int st = p->status;
    reap(p);
    pthread_mutex_unlock(&hb_lock);
    if (late) { snprintf(err, errlen, "stopped after %d seconds", timeout_ms / 1000); return 124; }
    return st & 127 ? 128 + (st & 127) : st >> 8 & 255;
}
