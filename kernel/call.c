/* The calls of Linux, by number: what is small is answered here, the rest goes where it belongs. */
#include "kernel.h"
#include <errno.h>
#include <sched.h>
#include <stdio.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

int64_t k_file_call(uint64_t nr, const uint64_t *a, bool *mine);
int64_t k_madvise(uint64_t at, uint64_t len, int what);
uint64_t k_when(int clock, const int64_t ts[2], bool absolute);
int k_take_signal(k_thread *t, uint64_t set, int64_t info[4]);
void k_siginfo(int sig, const int64_t in[4], uint8_t out[128]);
void k_memory_state(uint64_t *total, uint64_t *left);
#define NEVER_BLOCKED (1ull << 8 | 1ull << 18)

static int64_t put_ts(uint64_t at, uint64_t ns) { int64_t t[2] = { (int64_t)(ns / 1000000000), (int64_t)(ns % 1000000000) }; memcpy((void *)at, t, 16); return 0; }
static int64_t clock_now(int c, uint64_t *ns) {
    struct timespec t;
    switch (c) {
    case 0: case 5: case 8: case 11: *ns = k_wall(); return 0;
    case 1: case 4: case 6: case 7: case 9: *ns = k_now(); return 0;
    case 2: *ns = (k_now() - PROC->started) / 20; return 0;
    case 3: clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); break;
    default: if (c < 0) { *ns = (k_now() - PROC->started) / 20; return 0; } return -L_EINVAL;
    }
    *ns = (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
    return 0;
}

/* ---- timers that send signals ---- */
static void send_timer_signal(k_process *p, int tid, int sig, int code, uint64_t value) {
    int64_t info[4] = { code, 0, (int64_t)value, 0 };
    lock(&k_tasks);
    if (!tid) k_signal_process(p, sig, info);
    else for (k_thread *t = p->threads; t; t = t->next) if (t->tid == tid) k_signal_thread(t, sig, info);
    unlock(&k_tasks);
}
static void alarm_fires(void *arg) { k_process *p = arg; if (p->alarm_every) k_timer_set(&p->alarm, k_now() + p->alarm_every); send_timer_signal(p, 0, 14, 0x80, 0); }
static void timer_fires(void *arg) {
    typeof(&((k_process *)0)->timers[0]) t = arg;
    if (t->every) k_timer_set(&t->t, k_now() + t->every);
    if (t->sig) send_timer_signal(t->p, t->tid, t->sig, -2, t->value);
}
static void put_left(int64_t out[4], const k_timer *t, uint64_t every, uint64_t unit) {
    uint64_t now = k_now(), left = t->on ? (t->when > now ? t->when - now : 1000) : 0;
    out[0] = (int64_t)(every / 1000000000), out[1] = (int64_t)(every % 1000000000 / unit), out[2] = (int64_t)(left / 1000000000), out[3] = (int64_t)(left % 1000000000 / unit);
}

static int64_t prctl_call(k_thread *t, const uint64_t *a) {
    k_process *p = t->proc;
    switch (a[0]) {
    case 1: p->parent_dies = (int)a[1]; return 0;
    case 2: *(int *)a[1] = p->parent_dies; return 0;
    case 3: return 1;
    case 15: { char n[16] = { 0 }; for (int i = 0; i < 15 && (n[i] = ((char *)a[1])[i]); i++) { } memcpy(t->name, n, 16); if (t->tid == p->pid) memcpy(p->comm, n, 16); return 0; }
    case 16: memcpy((void *)a[1], t->name, 16); return 0;
    case 23: return a[1] <= 40 ? 1 : -L_EINVAL;
    case 21: case 39: case 7: case 27: case 37: return 0;
    case 22: return a[1] == 2 && !a[2] ? -L_EFAULT : 0;
    case 4: case 8: case 24: case 28: case 29: case 35: case 36: case 38: case 47: case 0x59616D61: return 0;
    case 30: return 50000;
    case 0x53564D41:
        if (a[1] == 0) { char n[128] = { 0 }; if (a[4]) for (int i = 0; i < 127 && (n[i] = ((char *)a[4])[i]); i++) { } k_region_name(a[2], a[3], a[4] ? n : NULL); return 0; }
        return -L_EINVAL;
    }
    if (a[0] != 0x6A6974 && a[0] < 0x1000000) k_missing("prctl", a[0], a[1]);
    return -L_EINVAL;
}

static int64_t misc(uint64_t nr, const uint64_t *a, k_thread *t) {
    k_process *p = t->proc; k_file *f; int64_t r; uint64_t ns;
    switch (nr) {
    case 90: { uint32_t *d = (uint32_t *)a[1]; if (((uint32_t *)a[0])[0] != 0x20080522) ((uint32_t *)a[0])[0] = 0x20080522; if (d) { for (int i = 0; i < 2; i++) for (int k = 0; k < 3; k++) d[i * 3 + k] = (uint32_t)(p->caps >> 32 * i); } return 0; }
    case 91: { const uint32_t *d = (uint32_t *)a[1]; p->caps = d[1] | (uint64_t)d[4] << 32; return 0; }
    case 92: return 0;
    case 93: return k_exit_thread((int)a[0]);
    case 94: lock(&k_tasks); k_exit_process(p, ((int)a[0] & 255) << 8); unlock(&k_tasks); return 0;
    case 95: {                              /* waitid */
        k_ended e = { 0 };
        r = k_wait(a[0] == 0 ? -1 : a[0] == 2 ? -(int)a[1] : (int)a[1], (int)a[3], &e);
        if (r < 0) return r;
        if (a[2]) { int32_t i[32] = { 0 }; if (r) i[0] = 17, i[2] = e.status & 127 ? 2 : 1, i[4] = e.pid, i[5] = e.uid, i[6] = e.status & 127 ? e.status & 127 : e.status >> 8 & 255; memcpy((void *)a[2], i, 128); }
        return 0;
    }
    case 260: { k_ended e = { 0 }; r = k_wait((int)a[0], (int)a[2], &e); if (r > 0 && a[1]) *(int *)a[1] = e.status; if (r > 0 && a[3]) memset((void *)a[3], 0, 144); return r; }
    case 96: t->clear_tid = a[0]; return t->tid;
    case 97: if (a[0] & 0x20000) k_names_use(p, k_names_copy(p->names)); return 0;      /* unshare: of its own, only the mounts */
    case 268: return k_names_enter((int)a[0]);
    case 98: return k_futex(a[0], a[1], a[2], a[3], a[4], a[5]);
    case 99: return 0;
    case 100: *(uint64_t *)a[1] = 0; return 0;
    case 101: case 115: {                   /* nanosleep, clock_nanosleep */
        const int64_t *ts = (int64_t *)a[nr == 101 ? 0 : 2]; bool abs = nr == 115 && (a[1] & 1);
        if ((uint64_t)ts[1] >= 1000000000 || ts[0] < 0) return -L_EINVAL;
        if (!ts[0] && !ts[1]) { sched_yield(); return 0; }
        if (!t->deadline) t->deadline = k_when(nr == 101 ? 1 : (int)a[0], ts, abs);
        uint64_t until = t->deadline;
        do r = k_sleep(until); while (!r);
        if (r == -L_ETIMEDOUT) return 0;
        uint64_t rem = a[nr == 101 ? 1 : 3], now = k_now();
        if (rem && !abs) put_ts(rem, until > now ? until - now : 0);
        return -RESTART_ONCE;
    }
    case 102: put_left((int64_t *)a[1], &p->alarm, p->alarm_every, 1000); return a[0] ? -L_EINVAL : 0;
    case 103: {
        if (a[0]) return 0;                 /* of processor time: nobody waits for those */
        const int64_t *v = (int64_t *)a[1];
        if (a[2]) put_left((int64_t *)a[2], &p->alarm, p->alarm_every, 1000);
        p->alarm.fn = alarm_fires, p->alarm.arg = p;
        p->alarm_every = v ? (uint64_t)v[0] * 1000000000 + (uint64_t)v[1] * 1000 : 0;
        ns = v ? (uint64_t)v[2] * 1000000000 + (uint64_t)v[3] * 1000 : 0;
        k_timer_set(&p->alarm, ns ? k_now() + ns : 0);
        return 0;
    }
    case 107: {
        const int32_t *e = (int32_t *)a[1];
        for (int i = 0; i < 32; i++) if (!p->timers[i].used) {
            p->timers[i].used = true, p->timers[i].p = p, p->timers[i].every = 0, p->timers[i].tid = 0, p->timers[i].sig = 14, p->timers[i].value = (uint64_t)i;
            if (e) p->timers[i].value = *(uint64_t *)e, p->timers[i].sig = e[3] == 1 ? 0 : e[2], p->timers[i].tid = e[3] == 4 ? e[4] : 0;
            p->timers[i].t.fn = timer_fires, p->timers[i].t.arg = &p->timers[i];
            *(int *)a[2] = i;
            return 0;
        }
        return -L_EAGAIN;
    }
    case 108: case 110: case 111: case 109:
        if (a[0] >= 32 || !p->timers[a[0]].used) return -L_EINVAL;
        if (nr == 109) return 0;
        if (nr == 111) { p->timers[a[0]].every = 0; k_timer_drop(&p->timers[a[0]].t); p->timers[a[0]].used = false; return 0; }
        if (nr == 108) { put_left((int64_t *)a[1], &p->timers[a[0]].t, p->timers[a[0]].every, 1); return 0; }
        if (a[3]) put_left((int64_t *)a[3], &p->timers[a[0]].t, p->timers[a[0]].every, 1);
        { const int64_t *v = (int64_t *)a[2]; p->timers[a[0]].every = (uint64_t)v[0] * 1000000000 + (uint64_t)v[1]; k_timer_set(&p->timers[a[0]].t, k_when(1, v + 2, a[1] & 1)); }
        return 0;
    case 112: case 170: case 171: return 0; /* the time is the phone's */
    case 113: r = clock_now((int)a[0], &ns); if (!r) put_ts(a[1], ns); return r;
    case 114: if (a[1]) put_ts(a[1], 1); return 0;
    case 116: return a[0] == 3 || a[0] == 2 || a[0] == 4 ? 0 : a[0] == 10 ? 65536 : 0;
    case 118: case 119: case 122: case 140: case 274: return 0;
    case 120: return 0;
    case 121: *(int *)a[1] = 0; return 0;
    case 123: { uint64_t n = (uint64_t)sysconf(_SC_NPROCESSORS_ONLN); if (a[1] < 8) return -L_EINVAL; *(uint64_t *)a[2] = n >= 64 ? ~0ull : (1ull << n) - 1; return 8; }
    case 124: sched_yield(); return 0;
    case 125: return a[0] == 1 || a[0] == 2 ? 99 : 0;
    case 126: return a[0] == 1 || a[0] == 2 ? 1 : 0;
    case 127: put_ts(a[1], 4000000); return 0;
    case 141: return 20;
    case 129: return k_kill((int)a[0], 0, (int)a[1], 0, 0);
    case 130: return k_kill(-1, (int)a[0], (int)a[1], -6, 0);
    case 131: return k_kill((int)a[0], (int)a[1], (int)a[2], -6, 0);
    case 138: case 240: { const uint8_t *i = (uint8_t *)a[nr == 138 ? 2 : 3]; return k_kill((int)a[0], nr == 138 ? 0 : (int)a[1], (int)a[nr == 138 ? 1 : 2], *(int *)(i + 8), *(uint64_t *)(i + 24)); }
    case 132: {
        struct { uint64_t sp; int32_t flags, pad; uint64_t size; } *n = (void *)a[0], *o = (void *)a[1], s = { 0 };
        bool on = t->alt_size && t->r.sp > t->alt_sp && t->r.sp <= t->alt_sp + t->alt_size;
        if (n) s = *(typeof(&s))n;
        if (o) o->sp = t->alt_sp, o->size = t->alt_size, o->flags = !t->alt_size ? 2 : on;
        if (n) { if (on) return -L_EPERM; if (s.flags & 2) t->alt_size = 0; else t->alt_sp = s.sp, t->alt_size = s.size; }
        return 0;
    }
    case 133: t->saved_mask = t->blocked, t->has_saved_mask = true, t->blocked = *(uint64_t *)a[0] & ~NEVER_BLOCKED; while (!(r = k_sleep(0))) { } return -L_EINTR;
    case 134: {
        if (a[0] < 1 || a[0] > 64) return -L_EINVAL;
        k_action n; if (a[1]) n = *(k_action *)a[1];
        if (a[2]) *(k_action *)a[2] = p->act[a[0]];
        if (a[1]) { if (a[0] == 9 || a[0] == 19) return -L_EINVAL; p->act[a[0]] = n; }
        return 0;
    }
    case 135: {
        uint64_t n = a[1] ? *(uint64_t *)a[1] & ~NEVER_BLOCKED : 0, o = t->blocked;
        if (a[1]) t->blocked = a[0] == 0 ? o | n : a[0] == 1 ? o & ~n : n;
        if (a[2]) *(uint64_t *)a[2] = o;
        return 0;
    }
    case 136: *(uint64_t *)a[0] = (t->pending | p->pending) & t->blocked; return 0;
    case 137: {                             /* sigtimedwait */
        uint64_t set = *(uint64_t *)a[0]; const int64_t *ts = (int64_t *)a[2]; int64_t info[4]; int s;
        if (ts && !t->deadline) t->deadline = ts[0] || ts[1] ? k_now() + (uint64_t)ts[0] * 1000000000 + (uint64_t)ts[1] : 1;
        uint64_t until = ts ? t->deadline : 0;
        while (!(s = k_take_signal(t, set, info))) { r = k_sleep(until); if (r == -L_ETIMEDOUT) return -L_EAGAIN; if (r && !((t->pending | p->pending) & set)) return -L_EINTR; }
        if (a[1]) { uint8_t b[128]; k_siginfo(s, info, b); memcpy((void *)a[1], b, 128); }
        return s;
    }
    case 142: k_say("the system asked to restart or switch off (%#llx)", (unsigned long long)a[2]); if (a[2] == 0x89ABCDEF || a[2] == 0) return 0; lock(&k_tasks); for (k_process *q = k_processes; q; q = q->next) if (!q->zombie) k_exit_process(q, 9); unlock(&k_tasks); return 0;
    case 143: if ((int)a[0] != -1) p->gid = (uint32_t)a[0]; if ((int)a[1] != -1) p->egid = p->sgid = (uint32_t)a[1]; return 0;
    case 144: p->gid = p->egid = p->sgid = (uint32_t)a[0]; return 0;
    case 145: if ((int)a[0] != -1) p->uid = (uint32_t)a[0]; if ((int)a[1] != -1) p->euid = p->suid = (uint32_t)a[1]; return 0;
    case 146: p->uid = p->euid = p->suid = (uint32_t)a[0]; return 0;
    case 147: if ((int)a[0] != -1) p->uid = (uint32_t)a[0]; if ((int)a[1] != -1) p->euid = (uint32_t)a[1]; if ((int)a[2] != -1) p->suid = (uint32_t)a[2]; return 0;
    case 148: *(uint32_t *)a[0] = p->uid, *(uint32_t *)a[1] = p->euid, *(uint32_t *)a[2] = p->suid; return 0;
    case 149: if ((int)a[0] != -1) p->gid = (uint32_t)a[0]; if ((int)a[1] != -1) p->egid = (uint32_t)a[1]; if ((int)a[2] != -1) p->sgid = (uint32_t)a[2]; return 0;
    case 150: *(uint32_t *)a[0] = p->gid, *(uint32_t *)a[1] = p->egid, *(uint32_t *)a[2] = p->sgid; return 0;
    case 151: return p->euid;
    case 152: return p->egid;
    case 153: if (a[0]) memset((void *)a[0], 0, 32); return (int64_t)(k_now() / 10000000);
    case 154: { lock(&k_tasks); k_process *q = a[0] ? k_process_find((int)a[0]) : p; if (q) q->pgid = a[1] ? (int)a[1] : q->pid; unlock(&k_tasks); return q ? 0 : -L_ESRCH; }
    case 155: case 156: { lock(&k_tasks); k_process *q = a[0] ? k_process_find((int)a[0]) : p; r = q ? nr == 155 ? q->pgid : q->sid : -L_ESRCH; unlock(&k_tasks); return r; }
    case 157: p->sid = p->pgid = p->pid; return p->pid;
    case 158: if (a[0] && (int)a[0] < p->ngroups) return -L_EINVAL; if (a[0]) memcpy((void *)a[1], p->groups, 4 * (size_t)p->ngroups); return p->ngroups;
    case 159: if (a[0] > 32) return -L_EINVAL; memcpy(p->groups, (void *)a[1], 4 * a[0]); p->ngroups = (int)a[0]; return 0;
    case 160: { char u[6][65] = { "Linux", "localhost", "6.6.101", "#1 SMP PREEMPT", "aarch64", "(none)" }; memcpy((void *)a[0], u, sizeof u); return 0; }
    case 161: case 162: return 0;
    case 163: case 261: {                   /* limits */
        uint64_t which = nr == 163 ? a[0] : a[1], to = nr == 163 ? a[1] : a[3];
        uint64_t v[2] = { ~0ull, ~0ull };
        if (which == 3) v[0] = 2 << 20; else if (which == 7) v[0] = v[1] = FDS; else if (which == 4) v[0] = 0; else if (which == 8) v[0] = v[1] = 65536; else if (which == 13 || which == 14) v[0] = v[1] = 0;
        if (to) memcpy((void *)to, v, 16);
        return 0;
    }
    case 164: return 0;
    case 165: { struct rusage u; int64_t o[18] = { 0 }; getrusage(RUSAGE_SELF, &u); if (a[0] != ~0ull) o[0] = u.ru_utime.tv_sec / 20, o[1] = u.ru_utime.tv_usec, o[2] = u.ru_stime.tv_sec / 20, o[3] = u.ru_stime.tv_usec, o[4] = 50000; memcpy((void *)a[1], o, 144); return 0; }
    case 166: { uint32_t o = p->umask; p->umask = (uint32_t)a[0] & 0777; return o; }
    case 167: return prctl_call(t, a);
    case 168: if (a[0]) *(uint32_t *)a[0] = 0; if (a[1]) *(uint32_t *)a[1] = 0; return 0;
    case 169: clock_now(0, &ns); if (a[0]) { int64_t v[2] = { (int64_t)(ns / 1000000000), (int64_t)(ns % 1000000000 / 1000) }; memcpy((void *)a[0], v, 16); } if (a[1]) memset((void *)a[1], 0, 8); return 0;
    case 172: return p->pid;
    case 173: return p->ppid;
    case 174: return p->uid;
    case 175: return p->euid;
    case 176: return p->gid;
    case 177: return p->egid;
    case 178: return t->tid;
    case 179: { uint64_t total, left; k_memory_state(&total, &left); uint64_t o[14] = { k_now() / 1000000000, 0, 0, 0, total * 1024, left * 1024, 0, 0, 0, 0 }; ((uint16_t *)&o[10])[0] = 100; ((uint32_t *)&o[13])[0] = 1; memcpy((void *)a[0], o, 112); return 0; }
    case 214: return 0;                     /* brk: the C library then asks for whole pages */
    case 215: return k_munmap(p->mem, a[0], a[1]);
    case 216: return k_mremap(a[0], a[1], a[2], a[3], a[4]);
    case 217: case 218: case 219: return nr == 217 ? 1000 : nr == 219 ? (a[0] == 11 ? 0 : 1000) : -126;
    case 220: return k_clone(t);
    case 221: return k_execve((char *)a[0], (char **)a[1], (char **)a[2]);
    case 281: {
        if (!(a[4] & 0x1000) || (a[0] && *(char *)a[1])) return k_execve((char *)a[1], (char **)a[2], (char **)a[3]);
        if (!(f = k_fd((int)a[0]))) return -L_EBADF;
        char path[1024]; snprintf(path, sizeof path, "%s", f->path ? f->path : ""); k_put(f);
        return k_execve(path, (char **)a[2], (char **)a[3]);
    }
    case 222:
        f = a[3] & 0x20 ? NULL : k_fd((int)a[4]);
        if (!f && !(a[3] & 0x20)) return -L_EBADF;
        r = k_mmap(a[0], a[1], a[2], a[3], f, a[5]);
        if (f) k_put(f);
        return r;
    case 226: return k_mprotect(a[0], a[1], a[2]);
    case 227: case 228: case 229: case 230: case 231: case 283: case 284: return 0;
    case 232: memset((void *)a[2], 1, (a[1] + PAGE - 1) / PAGE); return 0;
    case 233: return k_madvise(a[0], a[1], (int)a[2]);
    case 440: return 0;
    case 277: return a[0] == 1 && !a[2] ? -L_EFAULT : 0;    /* seccomp: programs may give up calls. Asking with no filter is how the web engine finds out, and it ends without */
    case 278: arc4random_buf((void *)a[0], a[1]); return (int64_t)a[1];
    case 279: {
        char n[64] = "/memfd:"; int i = 0; while (i < 56 && (n[i + 7] = ((char *)a[0])[i])) i++;
        n[i + 7] = 0;
        return k_fd_new(k_shm_new(n, 0), a[1] & 1, 0);
    }
    case 270: case 271: {                   /* another process's memory is in reach like one's own */
        const struct iovec *l = (void *)a[1], *q = (void *)a[3]; uint64_t li = 0, qi = 0, lo = 0, qo = 0, done = 0;
        while (li < a[2] && qi < a[4]) {
            uint64_t n = MIN(l[li].iov_len - lo, q[qi].iov_len - qo);
            void *x = (char *)l[li].iov_base + lo, *y = (char *)q[qi].iov_base + qo;
            if (!k_copy(nr == 270 ? x : y, nr == 270 ? y : x, n)) return done ? (int64_t)done : -L_EFAULT;
            done += n, lo += n, qo += n;
            if (lo == l[li].iov_len) li++, lo = 0;
            if (qo == q[qi].iov_len) qi++, qo = 0;
        }
        return (int64_t)done;
    }
    }
    k_missing("call", nr, 0);
    return -L_ENOSYS;
}

static int64_t misc_call(uint64_t nr, const uint64_t *a, bool *mine) { *mine = true; return misc(nr, a, k_self()); }

typedef int64_t (*part)(uint64_t, const uint64_t *, bool *);
static const part parts[] = { k_file_call, k_name_call, k_event_call, k_pipe_call, misc_call };
static uint8_t whose[512];

__attribute__((weak)) int64_t k_gpu(k_thread *t, uint64_t nr) { return -L_ENOSYS; }
__attribute__((weak)) void k_gpu_gone(int pid) { }
__attribute__((weak)) void k_gpu_thread_gone(void) { }

static int64_t call(k_thread *t, uint64_t nr) {
    if (nr >= 0x10000) return k_gpu(t, nr);
    const uint64_t *a = t->r.x;
    uint64_t v[6]; memcpy(v, a, sizeof v);
    bool mine;
    if (nr < LEN(whose) && whose[nr]) return parts[whose[nr] - 1](nr, v, &mine);
    for (size_t i = 0; i < LEN(parts); i++) {
        int64_t r = parts[i](nr, v, &mine);
        if (mine) { if (nr < LEN(whose)) whose[nr] = (uint8_t)(i + 1); return r; }
    }
    return -L_ENOSYS;
}

int k_syscall(k_thread *t) {
    atomic_store_explicit(&t->in_kernel, true, memory_order_relaxed);
    uint64_t nr = t->r.x[8];
    t->x0 = t->r.x[0], t->last_call = nr;
    if (nr == 139) { int64_t r = k_sigreturn(t); return k_way_out(t, r < 0, r) ? 1 : (t->full ? (k_port_full(t), 0) : 0); }
    int64_t r;
    jmp_buf here;
    if (_setjmp(here)) {
        if (t->held) k_say("call %llu left %d locks behind", (unsigned long long)t->last_call, t->held);
        r = -L_EFAULT;
    } else {
        t->bad_address = &here;
        atomic_signal_fence(memory_order_seq_cst);
        r = call(t, nr);
    }
    t->bad_address = NULL;
    k_process *p = t->proc;
    bool watched = k_trace_name && (!strncmp(k_trace_name, t->name, 15) || !strncmp(k_trace_name, p->comm, 15));
    if ((k_verbose > 1 || watched) && nr != 98 && nr != 113 && nr != 64) k_say("%s[%d/%d] call %llu(%#llx, %#llx, %#llx, %#llx) = %lld", p->comm, p->pid, t->tid, (unsigned long long)nr, (unsigned long long)t->x0, (unsigned long long)t->r.x[1], (unsigned long long)t->r.x[2], (unsigned long long)t->r.x[3], (long long)r);
    bool began = p->replaced && (nr == 221 || nr == 281) && !r;
    if (began) p->replaced = false;
    /* The usual way: nothing waits. */
    if (!began && r > -RESTART_AGAIN && !atomic_load_explicit(&t->kicked, memory_order_relaxed) && !t->over && !t->has_saved_mask && !t->late_unmap[1] && !p->dying &&
        !((atomic_load_explicit(&t->pending, memory_order_relaxed) | atomic_load_explicit(&p->pending, memory_order_relaxed)) & ~t->blocked)) { t->r.x[0] = (uint64_t)r, t->deadline = 0; return 0; }
    if (k_way_out(t, !began, r)) return 1;
    if (t->full) k_port_full(t);
    return 0;
}

int k_again(k_thread *t) {
    if (t->fault_sig) { int s = t->fault_sig; t->fault_sig = 0; k_fault(t, s, t->fault_at, t->fault_code); }
    if (k_way_out(t, false, 0)) return 1;
    while (t->full) { k_port_full(t); if (k_way_out(t, false, 0)) return 1; }
    return 0;
}
