/* Processes and threads: how they start, run another program, stand still, get signals, and end. */
#include "kernel.h"
#include <signal.h>
#include <stdio.h>
#include <sys/mman.h>

k_lock k_tasks = K_LOCK_INIT;
k_process *k_processes;
k_queue k_task_changed = { K_LOCK_INIT, NULL };
static int last_id;
static k_process *graves[64]; static int grave;

enum { L_SIGILL = 4, L_SIGTRAP = 5, L_SIGABRT = 6, L_SIGBUS = 7, L_SIGFPE = 8, L_SIGKILL = 9, L_SIGSEGV = 11, L_SIGCHLD = 17, L_SIGCONT = 18, L_SIGSTOP = 19 };
#define BIT(s) (1ull << ((s) - 1))
#define SYNCHRONOUS (BIT(L_SIGILL) | BIT(L_SIGTRAP) | BIT(L_SIGBUS) | BIT(L_SIGFPE) | BIT(L_SIGSEGV))
#define IGNORED_BY_DEFAULT (BIT(L_SIGCHLD) | BIT(L_SIGCONT) | BIT(23) | BIT(28))
#define STOPS (BIT(L_SIGSTOP) | BIT(20) | BIT(21) | BIT(22))
enum { SA_L_SIGINFO = 4, SA_L_NOCLDWAIT = 2, SA_L_ONSTACK = 0x08000000, SA_L_RESTART = 0x10000000, SA_L_NODEFER = 0x40000000 };
#define SA_L_RESETHAND 0x80000000u

/* ---- finding ---- */
k_process *k_process_find(int pid) { k_process *p = k_processes; while (p && p->pid != pid) p = p->next; return p; }
static bool id_used(int id) {
    for (k_process *p = k_processes; p; p = p->next) {
        if (p->pid == id || p->pgid == id || p->sid == id) return true;
        for (k_thread *t = p->threads; t; t = t->next) if (t->tid == id) return true;
    }
    return false;
}
static int new_id(void) { do last_id = last_id >= 4000000 ? 300 : last_id + 1; while (id_used(last_id)); return last_id; }

/* ---- signals ---- */
static uint64_t ignored(k_process *p) {
    uint64_t m = 0;
    for (int s = 1; s <= 64; s++) if (p->act[s].handler == 1 || (!p->act[s].handler && (IGNORED_BY_DEFAULT & BIT(s)))) m |= BIT(s);
    return m & ~(BIT(L_SIGKILL) | BIT(L_SIGSTOP));
}
static uint64_t waiting_signals(k_thread *t) { return (atomic_load(&t->pending) | atomic_load(&t->proc->pending)) & ~atomic_load(&t->blocked); }

bool k_must_stop(k_thread *t) { return atomic_load(&t->proc->dying) || t->proc->stopped || waiting_signals(t); }

void k_interrupt(k_thread *t) {
    atomic_store(&t->kicked, true);
    if (!atomic_load(&t->in_kernel)) k_port_kick(t);
    pthread_mutex_lock(&t->m);
    pthread_cond_broadcast(&t->c);
    pthread_mutex_unlock(&t->m);
}

static bool worth_it(k_process *p, int sig, uint64_t blocked) {
    /* An ignored signal is forgotten at once, unless somebody blocks it: that one may wait for it with sigwait or a signalfd. */
    return (blocked & BIT(sig)) || !(ignored(p) & BIT(sig));
}

void k_signal_thread(k_thread *t, int sig, const int64_t info[4]) {
    if (!worth_it(t->proc, sig, t->blocked)) return;
    memcpy(t->info[sig], info, sizeof t->info[sig]);
    atomic_fetch_or(&t->pending, BIT(sig));
    k_signal_arrived(t->proc);
    if (!(t->blocked & BIT(sig))) k_interrupt(t);
    else k_wake_thread(t);                  /* sigtimedwait looks at what is blocked */
}
void k_signal_process(k_process *p, int sig, const int64_t info[4]) {
    if (p->zombie || !p->threads) return;
    k_thread *to = NULL; uint64_t all = 0;
    for (k_thread *t = p->threads; t; t = t->next) { all |= t->blocked; if (!(t->blocked & BIT(sig)) && (!to || t->tid == p->pid)) to = t; }
    if (sig == L_SIGCONT && p->stopped) { p->stopped = false; for (k_thread *t = p->threads; t; t = t->next) k_interrupt(t); }
    if (!worth_it(p, sig, to ? all & ~BIT(sig) : BIT(sig))) return;
    memcpy(p->info[sig], info, sizeof p->info[sig]);
    atomic_fetch_or(&p->pending, BIT(sig));
    k_signal_arrived(p);
    if (to) k_interrupt(to);
    else for (k_thread *t = p->threads; t; t = t->next) k_wake_thread(t);
}

int64_t k_kill(int pid, int tid, int sig, int code, uint64_t value) {
    if (sig < 0 || sig > 64) return -L_EINVAL;
    k_process *me = k_self() ? PROC : NULL;
    int64_t info[4] = { code, me ? me->pid | (int64_t)me->uid << 32 : 0, (int64_t)value, 0 };
    int64_t r = -L_ESRCH;
    lock(&k_tasks);
    int group = pid == 0 ? me->pgid : pid < -1 ? -pid : 0;
    for (k_process *p = k_processes; p; p = p->next) {
        if (tid) {
            if (pid > 0 && p->pid != pid) continue;
            for (k_thread *t = p->threads; t; t = t->next) if (t->tid == tid) { r = 0; if (sig) k_signal_thread(t, sig, info); }
            continue;
        }
        if (pid > 0 ? p->pid != pid : group ? p->pgid != group : (p->pid == 1 || p == me)) continue;
        r = 0;
        if (sig) k_signal_process(p, sig, info);
    }
    unlock(&k_tasks);
    return r;
}

/* The signal to deal with now: its number, with info. */
static int next_signal(k_thread *t, int64_t info[4]) {
    uint64_t own = t->pending & ~t->blocked, shared = t->proc->pending & ~t->blocked;
    uint64_t m = own | shared;
    if (!m) return 0;
    if (m & SYNCHRONOUS) m &= SYNCHRONOUS;
    int sig = __builtin_ctzll(m) + 1;
    if (own & BIT(sig)) { atomic_fetch_and(&t->pending, ~BIT(sig)); memcpy(info, t->info[sig], 32); return sig; }
    if (!(atomic_fetch_and(&t->proc->pending, ~BIT(sig)) & BIT(sig))) return next_signal(t, info);
    memcpy(info, t->proc->info[sig], 32);
    return sig;
}
int k_take_signal(k_thread *t, uint64_t set, int64_t info[4]) {
    uint64_t was = t->blocked;
    t->blocked = ~set;
    int s = next_signal(t, info);
    t->blocked = was;
    return s;
}

void k_siginfo(int sig, const int64_t in[4], uint8_t out[128]) {
    memset(out, 0, 128);
    int32_t head[3] = { sig, 0, (int32_t)in[0] };
    memcpy(out, head, 12);
    if ((SYNCHRONOUS & BIT(sig)) && in[0] > 0) { memcpy(out + 16, &in[3], 8); return; }
    memcpy(out + 16, &in[1], 8);
    memcpy(out + 24, &in[2], 8);
}

typedef struct {
    uint8_t info[128];
    struct {
        uint64_t flags, link, sp; int32_t ss_flags, pad; uint64_t ss_size, mask; uint8_t unused[120]; uint64_t align;
        uint64_t fault, x[31], psp, pc, pstate, align2;
        struct { uint32_t magic, size, fpsr, fpcr; __uint128_t q[32]; } fp;
        uint8_t rest[4096 - 528];
    } uc;
    uint64_t record[2];
} k_frame;
_Static_assert(offsetof(k_frame, uc.fault) == 128 + 176 && offsetof(k_frame, uc.fp) == 128 + 464, "Linux's signal frame");

static bool on_alt(k_thread *t) { return t->alt_size && t->r.sp > t->alt_sp && t->r.sp <= t->alt_sp + t->alt_size; }

static bool run_handler(k_thread *t, int sig, const int64_t info[4], k_action *a) {
    k_frame *f = calloc(1, sizeof *f);
    k_siginfo(sig, info, f->info);
    f->uc.sp = t->alt_sp, f->uc.ss_size = t->alt_size, f->uc.ss_flags = !t->alt_size ? 2 : on_alt(t) ? 1 : 0;
    f->uc.mask = t->has_saved_mask ? t->saved_mask : t->blocked;
    t->has_saved_mask = false;
    f->uc.fault = (uint64_t)info[3];
    memcpy(f->uc.x, t->r.x, sizeof t->r.x);
    f->uc.psp = t->r.sp, f->uc.pc = t->r.pc, f->uc.pstate = t->r.pstate;
    f->uc.fp.magic = 0x46508001, f->uc.fp.size = 528, f->uc.fp.fpsr = (uint32_t)t->r.fpsr, f->uc.fp.fpcr = (uint32_t)t->r.fpcr;
    memcpy(f->uc.fp.q, t->r.q, sizeof t->r.q);
    f->record[0] = t->r.x[29], f->record[1] = t->r.x[30];
    uint64_t top = (a->flags & SA_L_ONSTACK) && t->alt_size && !on_alt(t) ? t->alt_sp + t->alt_size : t->r.sp;
    uint64_t at = (top - sizeof *f) & ~15ull;
    bool ok = k_copy((void *)at, f, sizeof *f);
    free(f);
    if (!ok) return false;
    t->r.x[0] = (uint64_t)sig, t->r.x[1] = at, t->r.x[2] = at + 128;
    t->r.x[29] = at + offsetof(k_frame, record), t->r.x[30] = a->restorer;
    t->r.sp = at, t->r.pc = a->handler;
    atomic_fetch_or(&t->blocked, (a->mask | (a->flags & SA_L_NODEFER ? 0 : BIT(sig))) & ~(BIT(L_SIGKILL) | BIT(L_SIGSTOP)));
    if (a->flags & SA_L_RESETHAND) a->handler = 0;
    return true;
}

int64_t k_sigreturn(k_thread *t) {
    k_frame *f = malloc(sizeof *f);
    /* The way here pushed two registers onto the program's stack. */
    if (!k_copy(f, (void *)(t->r.sp + 16), sizeof *f)) { free(f); return -L_EFAULT; }
    memcpy(t->r.x, f->uc.x, sizeof t->r.x);
    t->r.sp = f->uc.psp, t->r.pc = f->uc.pc, t->r.pstate = f->uc.pstate;
    t->r.fpsr = f->uc.fp.fpsr, t->r.fpcr = f->uc.fp.fpcr;
    memcpy(t->r.q, f->uc.fp.q, sizeof t->r.q);
    atomic_store(&t->blocked, f->uc.mask & ~(BIT(L_SIGKILL) | BIT(L_SIGSTOP)));
    if (f->uc.ss_flags != 1) t->alt_sp = f->uc.sp, t->alt_size = f->uc.ss_flags & 2 ? 0 : f->uc.ss_size;
    free(f);
    t->full = true;
    return 0;
}

static void describe(k_process *p, uint64_t at, char *out, size_t n) {
    k_memory *m = p->mem;
    snprintf(out, n, "%#llx", (unsigned long long)at);
    lock(&m->l);
    for (int i = 0; i < m->n; i++)
        if (at >= m->r[i].at && at < m->r[i].at + m->r[i].len)
            snprintf(out, n, "%#llx = %s+%#llx", (unsigned long long)at, m->r[i].name ? m->r[i].name : "memory", (unsigned long long)(at - m->r[i].at + m->r[i].off));
    unlock(&m->l);
}
static void say_end(k_thread *t, int sig, const int64_t info[4]) {
    if (sig == L_SIGKILL || sig == 15 || sig == 13 || sig == 1 || sig == 2) return;
    char pc[300], lr[300];
    describe(t->proc, t->r.pc, pc, sizeof pc), describe(t->proc, t->r.x[30], lr, sizeof lr);
    k_say("%s[%d/%d %s] ended by signal %d (code %lld, address %#llx) at %s, from %s", t->proc->comm, t->proc->pid, t->tid, t->name, sig, (long long)info[0], (unsigned long long)info[3], pc, lr);
    uint64_t fp = t->r.x[29], rec[2];
    for (int i = 0; i < 24 && fp && fp % 8 == 0 && k_copy(rec, (void *)fp, 16) && rec[1]; i++) {
        describe(t->proc, rec[1], pc, sizeof pc);
        k_say("    called from %s", pc);
        if (rec[0] <= fp) break;
        fp = rec[0];
    }
    uint64_t o;
    if (k_verbose && k_copy(&o, (void *)t->r.x[0], 8)) {        /* often an object */
        describe(t->proc, o, pc, sizeof pc);
        k_say("    x0 points to %s", pc);
    }
    if (k_verbose) for (int i = 0; i < 31; i += 4)
        k_say("    x%-2d %016llx %016llx %016llx %016llx", i, (unsigned long long)t->r.x[i], (unsigned long long)t->r.x[i + 1], (unsigned long long)t->r.x[i + 2], i + 3 < 31 ? (unsigned long long)t->r.x[i + 3] : 0ull);
}

void k_fault(k_thread *t, int sig, uint64_t address, int code) {
    int64_t info[4] = { code, 0, 0, (int64_t)address };
    uint64_t h = t->proc->act[sig].handler;
    if (k_verbose > 1) say_end(t, sig, info);
    if (h <= 1 || (t->blocked & BIT(sig))) { t->proc->act[sig].handler = 0; atomic_fetch_and(&t->blocked, ~BIT(sig)); }
    memcpy(t->info[sig], info, sizeof info);
    atomic_fetch_or(&t->pending, BIT(sig));
}

/* Everything between the end of a call, or an interruption, and more of the program. */
int k_way_out(k_thread *t, bool call, int64_t result) {
    k_process *p = t->proc;
    bool again = call && (result == -RESTART_AGAIN || result == -RESTART_ONCE);
    if (call) t->r.x[0] = again ? (uint64_t)-L_EINTR : (uint64_t)result;
    for (;;) {
        atomic_store(&t->kicked, false);
        if (atomic_load(&p->dying) || t->over) return 1;
        k_thread *f = atomic_load(&p->freezer);
        if (f && f != t) { k_park(t); continue; }
        if (p->stopped) {
            pthread_mutex_lock(&t->m);
            while (p->stopped && !p->dying && !((p->pending | t->pending) & BIT(L_SIGKILL))) pthread_cond_wait(&t->c, &t->m);
            pthread_mutex_unlock(&t->m);
            if ((p->pending | t->pending) & BIT(L_SIGKILL)) p->stopped = false;
            continue;
        }
        if (t->late_unmap[1] && !(t->r.sp >= t->late_unmap[0] && t->r.sp <= t->late_unmap[0] + t->late_unmap[1])) {
            uint64_t a = t->late_unmap[0], n = t->late_unmap[1];
            t->late_unmap[1] = 0;
            k_munmap(p->mem, a, n);
        }
        int64_t info[4];
        int sig = waiting_signals(t) ? next_signal(t, info) : 0;
        if (!sig) break;
        k_action *a = &p->act[sig];
        if (sig == L_SIGKILL || (!a->handler && !(IGNORED_BY_DEFAULT & BIT(sig)))) {
            if (STOPS & BIT(sig)) { p->stopped = true; lock(&k_tasks); for (k_thread *o = p->threads; o; o = o->next) if (o != t) k_interrupt(o); unlock(&k_tasks); continue; }
            say_end(t, sig, info);
            lock(&k_tasks);
            k_exit_process(p, sig);
            unlock(&k_tasks);
            return 1;
        }
        if (a->handler <= 1) continue;
        if (again && result == -RESTART_AGAIN && (a->flags & SA_L_RESTART)) t->r.x[0] = t->x0, t->r.pc -= 4;
        again = false;
        if (!run_handler(t, sig, info, a)) { a->handler = 0; atomic_fetch_or(&t->pending, BIT(L_SIGSEGV)); p->act[L_SIGSEGV].handler = 0; memset(t->info[L_SIGSEGV], 0, 32); }
    }
    if (again) t->r.x[0] = t->x0, t->r.pc -= 4;     /* the same call once more, from the jump that led here */
    else t->deadline = 0;
    if (t->has_saved_mask) { t->has_saved_mask = false; atomic_store(&t->blocked, t->saved_mask); if (waiting_signals(t)) return k_way_out(t, false, 0); }
    return 0;
}

/* ---- standing still ---- */
bool k_freeze(k_process *p) {
    k_thread *me = k_self(), *none = NULL;
    while (!atomic_compare_exchange_strong(&p->freezer, &none, me)) {
        if (none == me) return true;
        none = NULL;
        if (p->dying) return false;
        k_park(me);
    }
    lock(&k_tasks);
    for (k_thread *t = p->threads; t; t = t->next) if (t != me) k_interrupt(t);
    unlock(&k_tasks);
    for (;;) {                              /* until each stands, or sleeps where it cannot touch anything */
        k_thread *busy = NULL;
        lock(&k_tasks);
        for (k_thread *t = p->threads; t && !busy; t = t->next) {
            if (t == me) continue;
            pthread_mutex_lock(&t->m);
            if (!t->asleep) busy = t;
            pthread_mutex_unlock(&t->m);
        }
        unlock(&k_tasks);
        if (!busy) return true;
        struct timespec s = { 0, 20000 }; nanosleep(&s, NULL);
    }
}
void k_thaw(k_process *p) {
    atomic_store(&p->freezer, NULL);
    lock(&k_tasks);
    for (k_thread *t = p->threads; t; t = t->next) {
        pthread_mutex_lock(&t->m);
        pthread_cond_broadcast(&t->c);
        pthread_mutex_unlock(&t->m);
    }
    unlock(&k_tasks);
}

/* ---- starting ---- */
k_thread *k_thread_new(k_process *p) {
    k_thread *t = NULL;
    if (posix_memalign((void **)&t, 16, sizeof *t)) return NULL;
    memset((void *)t, 0, sizeof *t);
    t->proc = p, t->in_kernel = true;
    pthread_mutex_init(&t->m, NULL), pthread_cond_init(&t->c, NULL);
    return t;
}
static void add_thread(k_process *p, k_thread *t) { t->next = p->threads, p->threads = t, p->nthreads++; }

static void process_gone(k_process *p);

static void *thread_main(void *arg) {
    k_thread *t = arg;
    k_process *p = t->proc;
    k_port_thread_begin(t);
    k_port_set_tls(t->tls);
    k_enter(t);
    k_binder_thread_gone(t);
    if (t->clear_tid && !p->dying) { int zero = 0; if (k_copy((void *)t->clear_tid, &zero, 4)) k_futex_wake(t->clear_tid, 1); }
    if (t->late_unmap[1]) { t->r.sp = 0; uint64_t a = t->late_unmap[0], n = t->late_unmap[1]; t->late_unmap[1] = 0; k_munmap(p->mem, a, n); }
    lock(&k_tasks);
    k_thread **q = &p->threads;
    while (*q != t) q = &(*q)->next;
    *q = t->next;
    bool last = --p->nthreads == 0;
    unlock(&k_tasks);
    k_wake(&k_task_changed);
    if (last) process_gone(p);
    k_port_thread_end(t);
    pthread_mutex_destroy(&t->m), pthread_cond_destroy(&t->c);
    free(t);
    return NULL;
}
static bool run(k_thread *t) {
    pthread_attr_t a; pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 256 << 10);
#ifdef __APPLE__
    pthread_attr_set_qos_class_np(&a, QOS_CLASS_USER_INITIATED, 0);
#endif
    int e = pthread_create(&t->host, &a, thread_main, t);
    pthread_attr_destroy(&a);
    return !e;
}

static void free_process(k_process *p) { free(p->exe), free(p->cmdline), free(p->fd), free(p->cloexec), free(p); }

k_process *k_process_new(k_process *from) {
    k_process *p = calloc(1, sizeof *p);
    k_lock l = K_LOCK_INIT; p->files_l = l; p->refs = 1;
    k_queue_init(&p->children), k_queue_init(&p->ended);
    p->started = k_now();
    if (!from) {
        p->umask = 022, p->caps = 0x1FFFFFFFFFFull, p->names = k_names_copy(&k_first_names);
        strcpy(p->cwd, "/"), strcpy(p->oom, "0");
        p->nfd = 64, p->fd = calloc(64, sizeof *p->fd), p->cloexec = calloc(64, 1);
        p->end_signal = L_SIGCHLD;
        return p;
    }
    p->ppid = from->pid, p->pgid = from->pgid, p->sid = from->sid;
    lock(&from->files_l);
    p->nfd = from->nfd, p->fd = calloc((size_t)p->nfd, sizeof *p->fd), p->cloexec = malloc((size_t)p->nfd);
    memcpy(p->cloexec, from->cloexec, (size_t)p->nfd);
    for (int i = 0; i < p->nfd; i++) if (from->fd[i]) p->fd[i] = k_hold(from->fd[i]);
    unlock(&from->files_l);
    p->names = k_names_hold(from->names);
    memcpy(p->cwd, from->cwd, sizeof p->cwd), memcpy(p->oom, from->oom, sizeof p->oom), memcpy(p->comm, from->comm, 16);
    p->umask = from->umask, p->caps = from->caps;
    p->uid = from->uid, p->euid = from->euid, p->suid = from->suid, p->gid = from->gid, p->egid = from->egid, p->sgid = from->sgid;
    memcpy(p->groups, from->groups, sizeof p->groups), p->ngroups = from->ngroups;
    memcpy(p->act, from->act, sizeof p->act);
    p->exe = from->exe ? strdup(from->exe) : NULL;
    p->cmdline_len = from->cmdline_len, p->cmdline = malloc(p->cmdline_len + 1);
    if (from->cmdline_len) memcpy(p->cmdline, from->cmdline, from->cmdline_len);
    return p;
}

int64_t k_clone(k_thread *t) {
    k_process *p = t->proc, *c = p;
    uint64_t flags = t->r.x[0], stack = t->r.x[1], ptid = t->r.x[2], tls = t->r.x[3], ctid = t->r.x[4];
    bool thread = flags & 0x10000, shares = flags & 0x100;
    k_thread *n = k_thread_new(p);
    memcpy(&n->r, &t->r, sizeof n->r);
    n->r.x[0] = 0;
    if (stack) {                            /* the way back pops two registers from the new stack */
        n->r.sp = (stack & ~15ull) - 16;
        uint64_t pair[2];
        if (!k_copy(pair, (void *)t->r.sp, 16) || !k_copy((void *)n->r.sp, pair, 16)) { free(n); return -L_EFAULT; }
    }
    n->tls = flags & 0x80000 ? tls : k_port_tls();
    n->blocked = t->blocked;
    n->token = t->token, n->first_token = t->first_token;
    memcpy(n->name, t->name, 16);
    if (flags & 0x200000) n->clear_tid = ctid;
    k_saved *saved = NULL;
    if (!thread) {
        c = n->proc = k_process_new(p);
        if (flags & 0x20000) k_names_use(c, k_names_copy(p->names));
        c->mem = p->mem;
        atomic_fetch_add(&p->mem->refs, 1);
        c->end_signal = (int)(flags & 255);
        n->alt_sp = t->alt_sp, n->alt_size = t->alt_size;
        if (!shares) {
            if (!k_freeze(p)) { free(n); return -L_EINTR; }
            while (p->pins) { struct timespec s = { 0, 50000 }; nanosleep(&s, NULL); }
            uint64_t from = k_now();
            saved = k_save_memory(p->mem, p);
            p->mem->cost = k_now() - from;
        } else if (!(flags & 0x4000)) { n->alt_size = 0; }
    }
    lock(&k_tasks);
    if (atomic_load(&p->dying)) { unlock(&k_tasks); free(n); if (saved) { k_forget_saved(p->mem, saved); k_thaw(p); } return -L_EINTR; }
    int id = n->tid = new_id();
    if (!thread) c->pid = id, c->next = k_processes, k_processes = c;
    add_thread(c, n);
    unlock(&k_tasks);
    if (!saved && (flags & 0x100000)) k_copy((void *)ptid, &id, 4);
    if (flags & 0x1000000) k_copy((void *)ctid, &id, 4);
    if (saved) k_share(p, c, saved);
    bool waits = !thread && !saved && (flags & 0x4000);
    if (waits) p->pins++;
    if (!run(n)) {
        k_say("no more threads");
        lock(&k_tasks);
        k_thread **q = &c->threads;
        while (*q != n) q = &(*q)->next;
        *q = n->next, c->nthreads--;
        unlock(&k_tasks);
        free(n);
        if (saved) { k_share_leave(c); k_park(t); }
        if (waits) p->pins--;
        return -L_EAGAIN;
    }
    if (saved) {                            /* until it is this process's turn */
        k_park(t);
        if (flags & 0x100000) k_copy((void *)ptid, &id, 4);
    }
    if (waits) {                            /* vfork: the memory is the child's until it is done with it, and nothing may interrupt that */
        k_waiter w = { .fn = k_wake_waiter, .arg = t };
        k_queue_add(&c->ended, &w);
        pthread_mutex_lock(&t->m);
        t->asleep = true;
        while (!c->released) {
            struct timespec s; clock_gettime(CLOCK_REALTIME, &s); s.tv_sec += 1;
            pthread_cond_timedwait(&t->c, &t->m, &s);
        }
        t->asleep = false, t->woken = false;
        pthread_mutex_unlock(&t->m);
        k_queue_del(&w);
        p->pins--;
    }
    return id;
}

static void release(k_process *p) {         /* the parent's memory is the parent's again */
    if (p->released) return;
    p->released = true;
    k_wake(&p->ended);
}

/* ---- another program ---- */
static char *strings(char *const *v, size_t *size, int *n) {        /* packed, one after the other */
    size_t cap = 4096, at = 0; char *out = malloc(cap); int c = 0;
    if (v) for (;; c++) {
        char *s; if (!k_copy(&s, &v[c], 8)) { free(out); return NULL; }
        if (!s) break;
        for (;;) {
            if (at + 1 >= cap) out = realloc(out, cap *= 2);
            if (!k_copy(&out[at], s, 1)) { free(out); return NULL; }
            if (!out[at++]) break;
            s++;
        }
    }
    *size = at, *n = c;
    return out;
}

static void base_name(const char *path, char out[16]) { const char *b = strrchr(path, '/'); snprintf(out, 16, "%s", b ? b + 1 : path); }

#define STACK (2ull << 20)
int64_t k_execve(const char *path, char *const *argv, char *const *envp) {
    k_thread *t = k_self();
    k_process *p = t->proc;
    size_t an, en; int argc, envc;
    char *a = strings(argv, &an, &argc), *e = a ? strings(envp, &en, &envc) : NULL;
    if (!e) { free(a); return -L_EFAULT; }
    k_file *f;
    char first[1024]; snprintf(first, sizeof first, "%s", path);
    int64_t r = k_open(path, 0, 0, &f);
    if (r < 0) { free(a), free(e); return r; }
    if (f->ops != &k_program_ops) {         /* a script names what is to read it */
        char line[256] = "", *cmd = line + 2, *arg;
        int64_t n = f->ops->read ? f->ops->read(f, line, sizeof line - 1, 0) : -1;
        k_put(f);
        if (n < 3 || line[0] != '#' || line[1] != '!') { free(a), free(e); return -L_ENOEXEC; }
        line[strcspn(line, "\n")] = 0;
        cmd += strspn(cmd, " \t"), arg = cmd + strcspn(cmd, " \t");
        if (*arg) { *arg++ = 0; arg += strspn(arg, " \t"); }
        size_t skip = argc ? strlen(a) + 1 : 0, l1 = strlen(cmd) + 1, l2 = *arg ? strlen(arg) + 1 : 0, l3 = strlen(first) + 1;
        char *b = malloc(l1 + l2 + l3 + an);
        memcpy(b, cmd, l1), memcpy(b + l1, arg, l2), memcpy(b + l1 + l2, first, l3), memcpy(b + l1 + l2 + l3, a + skip, an - skip);
        an = l1 + l2 + l3 + an - skip, argc = argc - (argc > 0) + 2 + (l2 > 0);
        free(a), a = b;
        r = k_open(cmd, 0, 0, &f);
        if (r < 0 || f->ops != &k_program_ops) { if (r >= 0) k_put(f); free(a), free(e); return -L_ENOENT; }
        snprintf(first, sizeof first, "%s", cmd);
    }
    const k_program *g = f->p, *ld = k_program_at("/system/lib/ld-musl-aarch64.so.1");
    k_put(f);
    if (!g->entry || !ld) { free(a), free(e); return -L_ENOEXEC; }

    /* The point of no return: this thread alone goes on. */
    lock(&k_tasks);
    if (p->nthreads > 1) {
        for (k_thread *o = p->threads; o; o = o->next) if (o != t) { o->over = true; k_interrupt(o); atomic_fetch_or(&o->pending, BIT(L_SIGKILL)); }
        unlock(&k_tasks);
        while (p->nthreads > 1) { struct timespec s = { 0, 50000 }; nanosleep(&s, NULL); }
        lock(&k_tasks);
    }
    t->tid = p->pid;
    unlock(&k_tasks);
    k_binder_thread_gone(t);

    k_memory *m = k_memory_new(), *old = p->mem;
    int64_t at = k_load(m, g), lat = g == ld ? at : at < 0 ? at : k_load(m, ld);
    uint64_t stack = lat < 0 ? 0 : (uint64_t)k_port_reserve(0, STACK);
    if (!stack || mmap((void *)stack, STACK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_NORESERVE, -1, 0) == MAP_FAILED) {
        k_say("%s: no memory to start it", path);
        lock(&k_tasks); k_exit_process(p, L_SIGKILL); unlock(&k_tasks);
        free(a), free(e);
        return 0;
    }
    p->mem = m;
    k_region_add(m, stack, STACK, 3, "[stack]");
    uint64_t top = stack + STACK - 16;
    char *sp = (char *)top - strlen(first) - 1, *execfn = sp;
    strcpy(sp, first);
    sp -= en; char *env = memcpy(sp, e, en);
    sp -= an; char *arg = memcpy(sp, a, an);
    sp = (char *)((uint64_t)sp & ~15ull) - 32;
    memcpy(sp + 16, "aarch64", 8);
    arc4random_buf(sp, 16);
    m->args[0] = (uint64_t)arg, m->args[1] = (uint64_t)arg + an;
    uint64_t aux[][2] = {
        { 3, (uint64_t)at + 64 }, { 4, 56 }, { 5, *(uint16_t *)(at + 56) }, { 6, PAGE }, { 7, g == ld ? 0 : (uint64_t)lat }, { 8, 0 }, { 9, (uint64_t)at + g->entry },
        { 11, p->uid }, { 12, p->euid }, { 13, p->gid }, { 14, p->egid }, { 16, 0x1FB }, { 17, 100 }, { 15, (uint64_t)sp + 16 }, { 23, 0 }, { 25, (uint64_t)sp }, { 26, 0 },
        { 31, (uint64_t)execfn }, { 0, 0 } };
    uint64_t words = 1 + (uint64_t)argc + 1 + (uint64_t)envc + 1 + sizeof aux / 8;
    uint64_t *w = (uint64_t *)(((uint64_t)sp - words * 8) & ~15ull);
    t->r = (k_regs){ .sp = (uint64_t)w, .pc = (uint64_t)lat + ld->entry };
    *w++ = (uint64_t)argc;
    for (int i = 0; i < argc; i++) *w++ = (uint64_t)arg, arg += strlen(arg) + 1;
    *w++ = 0;
    for (int i = 0; i < envc; i++) *w++ = (uint64_t)env, env += strlen(env) + 1;
    *w++ = 0;
    memcpy(w, aux, sizeof aux);

    k_port_set_tls(t->tls = 0);
    t->clear_tid = 0, t->alt_size = 0, t->late_unmap[1] = 0;
    base_name(first, p->comm);
    memcpy(t->name, p->comm, 16);
    lock(&k_tasks);
    free(p->exe), free(p->cmdline);
    p->exe = strdup(g->path), p->cmdline = a, p->cmdline_len = an;
    unlock(&k_tasks);
    free(e);
    for (int s = 1; s <= 64; s++) if (p->act[s].handler > 1) p->act[s] = (k_action){ 0 };
    for (int i = 0; i < p->nfd; i++) {
        lock(&p->files_l);
        k_file *c = p->cloexec[i] ? p->fd[i] : NULL;
        if (c) p->fd[i] = NULL, p->cloexec[i] = 0;
        unlock(&p->files_l);
        if (c) k_put(c);
    }
    k_share_leave(p);
    if (old) k_memory_put(old);
    release(p);
    p->replaced = true;
    if (k_verbose) k_say("%s[%d] runs %s", p->comm, p->pid, first);
    return 0;
}

static void reap(k_process *p);

/* The first program, and what the app starts itself. When nothing is left of what ran before, numbers start over: init only works as number 1. */
int k_start(k_process *p, const char *path, char *const *argv, char *const *envp, int64_t *why) {
    k_thread *t = k_thread_new(p);
    pthread_t here = pthread_self();
    t->host = here;
    k_thread *was = k_self();
    if (was) { free(t); *why = -L_EBUSY; return -1; }
    lock(&k_tasks);
    k_process *left = k_processes;
    while (left && left->zombie) left = left->next;
    if (!left) { while (k_processes) reap(k_processes); last_id = 0; }
    p->pid = p->pgid = p->sid = t->tid = new_id();
    add_thread(p, t);
    p->next = k_processes, k_processes = p;
    unlock(&k_tasks);
    k_port_thread_begin(t);
    p->mem = NULL;
    *why = k_execve(path, argv, envp);
    p->replaced = false;
    k_port_thread_end(t);
    if (*why < 0 || !run(t)) {
        lock(&k_tasks); k_process **q = &k_processes; while (*q != p) q = &(*q)->next; *q = p->next; unlock(&k_tasks);
        return -1;
    }
    return p->pid;
}

/* ---- ending ---- */
void k_exit_process(k_process *p, int status) {
    if (atomic_exchange(&p->dying, true)) return;
    p->status = status;
    for (k_thread *t = p->threads; t; t = t->next) if (t != k_self()) k_interrupt(t);
}

static void reap(k_process *p) {            /* with k_tasks held */
    k_process **q = &k_processes;
    while (*q && *q != p) q = &(*q)->next;
    if (*q) *q = p->next;
    /* Somebody may have looked it up a moment ago. */
    k_process *old = graves[grave]; graves[grave] = p; grave = (grave + 1) % 64;
    if (old) free_process(old);
}

static void process_gone(k_process *p) {
    k_gpu_gone(p->pid);
    k_timer_drop(&p->alarm);
    for (int i = 0; i < 32; i++) if (p->timers[i].used) k_timer_drop(&p->timers[i].t);
    for (int i = 0; i < p->nfd; i++) {
        lock(&p->files_l);
        k_file *f = p->fd[i]; p->fd[i] = NULL;
        unlock(&p->files_l);
        if (f) k_put(f);
    }
    k_names_put(p->names), p->names = NULL;
    k_memory *m = p->mem;
    lock(&k_tasks); p->mem = NULL; unlock(&k_tasks);
    k_share_leave(p);
    if (m) k_memory_put(m);
    if (k_verbose) k_say("%s[%d] ended, status %#x", p->comm, p->pid, p->status);
    lock(&k_tasks);
    p->zombie = true;
    k_process *init = p->pid == 1 ? NULL : k_process_find(1);
    for (k_process *c = k_processes, *n; c; c = n) {
        n = c->next;
        if (c->ppid != p->pid || c == p) continue;
        c->ppid = init && init != p ? 1 : 0;
        if (c->parent_dies && !c->zombie) { int64_t i[4] = { 0 }; k_signal_process(c, c->parent_dies, i); }
        if (c->zombie) { if (!c->ppid) reap(c); else k_wake(&init->children); }
    }
    k_process *parent = p->ppid ? k_process_find(p->ppid) : NULL;
    if (parent && !parent->zombie) {
        bool nobody_waits = parent->act[L_SIGCHLD].handler == 1 || (parent->act[L_SIGCHLD].flags & SA_L_NOCLDWAIT);
        int code = p->status & 127 ? 2 : 1;
        int64_t info[4] = { code, p->pid | (int64_t)p->uid << 32, p->status & 127 ? p->status & 127 : p->status >> 8 & 255, 0 };
        if (nobody_waits && p->end_signal == L_SIGCHLD) reap(p);
        if (p->end_signal) k_signal_process(parent, p->end_signal, info);
        k_wake(&parent->children);
    }
    unlock(&k_tasks);
    release(p);
    k_wake(&p->ended);
    k_wake(&k_task_changed);
}

int64_t k_exit_thread(int status) {
    k_thread *t = k_self();
    lock(&k_tasks);
    if (t->proc->nthreads == 1 && !t->proc->dying) t->proc->status = (status & 255) << 8;
    t->over = true;
    unlock(&k_tasks);
    return 0;
}

enum { L_WNOHANG = 1, L_WNOWAIT = 0x1000000 };
static int find_ended(k_process *me, int pid, int options, k_ended *out) {
    int r = -L_ECHILD;
    lock(&k_tasks);
    for (k_process *c = k_processes; c; c = c->next) {
        if (c->ppid != me->pid || (pid > 0 && c->pid != pid) || (pid == 0 && c->pgid != me->pgid) || (pid < -1 && c->pgid != -pid)) continue;
        if (!c->zombie) { r = 0; continue; }
        *out = (k_ended){ c->pid, (int)c->uid, c->status };
        r = c->pid;
        if (!(options & L_WNOWAIT)) reap(c);
        break;
    }
    unlock(&k_tasks);
    return r;
}
int64_t k_wait(int pid, int options, k_ended *out) {
    k_process *me = PROC; int r = 0;
    if (options & L_WNOHANG) return find_ended(me, pid, options, out);
    if (K_WAIT(&me->children, 0, (r = find_ended(me, pid, options, out)) != 0) < 0) return -RESTART_AGAIN;
    return r;
}
