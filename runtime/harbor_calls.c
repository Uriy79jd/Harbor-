/*
 * The stand-in kernel's system calls. HarmonyOS programs use Linux's arm64 call numbers and structure layouts; iOS has neither, so
 * each call is answered with its iOS equivalent. A call that is not here yet is named in the program's output and in the report, and
 * fails with ENOSYS, so what to add next is never a guess. Calls about files are in harbor_files.c.
 */
#include "harbor_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define BRK_SIZE (64u << 20)
#define RET HB_RET
#define RETRY HB_RETRY
#define linux_errno hb_errno
#define P(i) ((void *)(uintptr_t)a[i])

int64_t hb_errno(int e)
{
    switch (e) {
    case EPERM: return -L_EPERM; case ESRCH: return -L_ESRCH; case ECHILD: return -L_ECHILD; case ENOENT: return -L_ENOENT; case EINTR: return -L_EINTR; case EBADF: return -L_EBADF;
    case EAGAIN: return -L_EAGAIN; case ENOMEM: return -L_ENOMEM; case EACCES: return -L_EACCES; case EFAULT: return -L_EFAULT;
    case EEXIST: return -L_EEXIST; case EXDEV: return -L_EXDEV; case ENOTDIR: return -L_ENOTDIR; case EISDIR: return -L_EISDIR;
    case EINVAL: return -L_EINVAL; case EMFILE: return -L_EMFILE; case ENOTTY: return -L_ENOTTY; case EFBIG: return -L_EFBIG;
    case ENOSPC: return -L_ENOSPC; case ESPIPE: return -L_ESPIPE; case EROFS: return -L_EROFS; case EPIPE: return -L_EPIPE;
    case ERANGE: return -L_ERANGE; case ENAMETOOLONG: return -L_ENAMETOOLONG; case ENOTEMPTY: return -L_ENOTEMPTY;
    case ELOOP: return -L_ELOOP; case ETIMEDOUT: return -L_ETIMEDOUT; case ENOSYS: return -L_ENOSYS;
    case ENOTSOCK: return -L_ENOTSOCK; case EMSGSIZE: return -L_EMSGSIZE; case ENOPROTOOPT: return -L_ENOPROTOOPT;
    case EOPNOTSUPP: return -L_EOPNOTSUPP; case EAFNOSUPPORT: return -L_EAFNOSUPPORT; case EADDRINUSE: return -L_EADDRINUSE;
    case EADDRNOTAVAIL: return -L_EADDRNOTAVAIL; case ENETDOWN: return -L_ENETDOWN; case ENETUNREACH: return -L_ENETUNREACH;
    case ECONNABORTED: return -L_ECONNABORTED; case ECONNRESET: return -L_ECONNRESET; case EISCONN: return -L_EISCONN;
    case ENOTCONN: return -L_ENOTCONN; case ECONNREFUSED: return -L_ECONNREFUSED; case EHOSTUNREACH: return -L_EHOSTUNREACH;
    case EALREADY: return -L_EALREADY; case EINPROGRESS: return -L_EINPROGRESS; case EDESTADDRREQ: return -L_EDESTADDRREQ;
    default: return -L_EIO;
    }
}

void hb_say(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (hb_out && n > 0) hb_out(hb_out_user, hb_self && hb_self->proc->booted ? HB_BOOT_LOG : 2, line, (size_t)n < sizeof line ? (size_t)n : sizeof line - 1);
}

/* ---- memory ---- */

static bool map_flat(uint64_t at, uint64_t len, int prot)
{
    return mmap((void *)(uintptr_t)at, len, prot, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) != MAP_FAILED;
}

static int64_t sys_mmap(uint64_t addr, uint64_t len, uint64_t prot, uint64_t flags, uint64_t fd, uint64_t off)
{
    if (!len || off & 4095) return -L_EINVAL;
    if (len > (1ull << 40)) return -L_ENOMEM;
    bool named = !(flags & 0x20), fixed = flags & 0x10;
    hb_memory *m = hb_self->proc->mem;
    int hp = (prot & 1 ? PROT_READ : 0) | (prot & 2 ? PROT_READ | PROT_WRITE : 0);
    hb_file *f = named ? hb_file_get(fd) : NULL;
    if (named && !f) return -L_EBADF;
    int64_t r = -L_EINVAL;
    len = HB_UP(len);

    if (f && f->kind == HB_SCREEN) {
        if (!fixed && !off && len <= HB_UP(2ull * HB_SCREEN_W * HB_SCREEN_H * 4)) r = (int64_t)(uintptr_t)hb_screen;
        goto out;
    }
    if (f && f->kind == HB_BINDER) {
        r = hb_binder_map(f, len);
        if (r > 0) { pthread_mutex_lock(&hb_lock); hb_region_add(m, (uint64_t)r, len > 4u << 20 ? 4u << 20 : len); m->regions[m->nregions - 1].shared = true; pthread_mutex_unlock(&hb_lock); }
        goto out;
    }
    pthread_mutex_lock(&hb_lock);
    bool owned = !fixed || (!(addr & (HB_PAGE - 1)) && hb_region_owned(m, addr, len));
    const hb_module *in = fixed ? hb_module_at(m, addr) : NULL;
    hb_module here = in ? *in : (hb_module){ 0, NULL };
    pthread_mutex_unlock(&hb_lock);
    if (!owned) goto out;

    if (f && f->kind == HB_PROGRAM) {
        /* HarmonyOS's dynamic linker first maps a whole library, then each segment over it. The first puts our signed copy there, and
         * then there is nothing left to do. */
        const hb_program *p = f->program;
        if (here.program == p && here.at + off == addr) { r = (int64_t)addr; goto out; }
        if (!off && len >= p->span) {
            pthread_mutex_lock(&hb_lock);
            if (!fixed) {
                void *q = hb_map_new(len, PROT_READ | PROT_WRITE);
                if (q == MAP_FAILED) { pthread_mutex_unlock(&hb_lock); r = -L_ENOMEM; goto out; }
                addr = (uint64_t)(uintptr_t)q;
                hb_region_add(m, addr, len);
            }
            r = hb_place(m, p, addr) ? (int64_t)addr : -L_EACCES;
            pthread_mutex_unlock(&hb_lock);
            goto out;
        }
    }
    if (prot & 4) { hb_say("[harbor] refused memory that is both new and executable\n"); r = -L_EACCES; goto out; }
    if (here.program && addr < here.at + here.program->code_size + HB_PAGE) { r = -L_EACCES; goto out; }     /* its code and our page */
    if (f && f->kind != HB_HOST && f->kind != HB_PROGRAM && f->kind != HB_TEXT) { r = -L_EACCES; goto out; }
    if ((f && f->kind == HB_HOST && (flags & 3) == 1 && !(off & (HB_PAGE - 1))) || (!f && flags & 1)) {
        /* Shared: what is written here has to be seen through every other view of it, also by a copy made by fork. */
        pthread_mutex_lock(&hb_lock);
        if (fixed) hb_region_unmap(m, addr, len);
        void *q = mmap(fixed ? (void *)(uintptr_t)addr : NULL, len, hp, MAP_SHARED | (f ? 0 : MAP_ANON) | (fixed ? MAP_FIXED : 0), f ? f->host : -1, (off_t)off);
        if (q != MAP_FAILED) { hb_region_add(m, (uint64_t)(uintptr_t)q, len); m->regions[m->nregions - 1].shared = true; r = (int64_t)(uintptr_t)q; }
        else r = linux_errno(errno);
        pthread_mutex_unlock(&hb_lock);
        goto out;
    }

#ifdef __APPLE__
    /* HarmonyOS's libraries keep a table over all 2^48 addresses, two bytes for every 256 KiB, in every program: 2 GiB set aside, of
     * which only the start is ever looked at, since addresses here are below 2^40. iOS does not let an app set aside that much often. */
    if (!f && !fixed && !hp && len == 1ull << 31) len = 16u << 20;
#endif
    int first = f ? PROT_READ | PROT_WRITE : hp;
    pthread_mutex_lock(&hb_lock);
    if (!fixed) {
        void *q = hb_map_new(len, first);
        if (q == MAP_FAILED) addr = 0;
        else hb_region_add(m, addr = (uint64_t)(uintptr_t)q, len);
    } else if (!map_flat(addr, len, first)) addr = 0;
    pthread_mutex_unlock(&hb_lock);
    if (!addr) { r = -L_ENOMEM; goto out; }
    if (f && f->kind == HB_PROGRAM) hb_program_read(f->program, off, (void *)(uintptr_t)addr, len);
    if (f && f->kind == HB_TEXT && off < f->text_len) memcpy((void *)(uintptr_t)addr, f->text + off, f->text_len - off < len ? f->text_len - off : len);
    if (f && f->kind == HB_HOST)
        for (uint64_t got = 0; got < len;) {
            ssize_t n = pread(f->host, (char *)(uintptr_t)addr + got, len - got, (off_t)(off + got));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            got += (uint64_t)n;
        }
    if (f && hp != first) mprotect((void *)(uintptr_t)addr, len, hp);
    r = (int64_t)addr;
out:
    hb_file_put(f);
    return r;
}

static int64_t sys_munmap(uint64_t at, uint64_t len)
{
    if (at & (HB_PAGE - 1) || !len) return -L_EINVAL;
    len = HB_UP(len);
    uint64_t sp = hb_self->guest_sp;
    if (sp >= at && sp < at + len) {    /* a thread giving back its own stack just before it ends */
        hb_self->unmap_at = at;
        hb_self->unmap_len = len;
        return 0;
    }
    pthread_mutex_lock(&hb_lock);
    hb_region_unmap(hb_self->proc->mem, at, len);
    pthread_mutex_unlock(&hb_lock);
    return 0;
}

static int64_t sys_mprotect(uint64_t at, uint64_t len, uint64_t prot)
{
    if (at & (HB_PAGE - 1)) return -L_EINVAL;
    if (!len) return 0;
    hb_memory *m = hb_self->proc->mem;
    len = HB_UP(len);
    pthread_mutex_lock(&hb_lock);
    bool own = hb_region_owned(m, at, len);
    const hb_module *in = hb_module_at(m, at);
    uint64_t code_end = in ? in->at + in->program->code_size : 0;
    pthread_mutex_unlock(&hb_lock);
    if (!own) return -L_ENOMEM;
    if (at < code_end) return prot & 2 ? -L_EACCES : 0;     /* code stays as it was signed */
    if (prot & 4) return -L_EACCES;
    return RET(mprotect((void *)(uintptr_t)at, len, prot & 2 ? PROT_READ | PROT_WRITE : prot & 1 ? PROT_READ : PROT_NONE));
}

static int64_t sys_mremap(uint64_t at, uint64_t old, uint64_t len, uint64_t flags, uint64_t to_at)
{
    old = HB_UP(old), len = HB_UP(len);
    if (at & (HB_PAGE - 1) || !old || !len) return -L_EINVAL;
    if (flags & 2) {                    /* to a given place, over what is there */
        hb_memory *m = hb_self->proc->mem;
        if (to_at & (HB_PAGE - 1) || !(flags & 1) || (to_at < at + old && at < to_at + len)) return -L_EINVAL;
        pthread_mutex_lock(&hb_lock);
        bool ok = hb_region_owned(m, at, old) && hb_region_owned(m, to_at, len) && !hb_module_at(m, to_at);
        bool writes = hb_port_writable(at);
        if (ok) ok = map_flat(to_at, len, PROT_READ | PROT_WRITE);
        if (ok) {
            memcpy((void *)(uintptr_t)to_at, (void *)(uintptr_t)at, old < len ? old : len);
            if (!writes) mprotect((void *)(uintptr_t)to_at, len, PROT_READ);
            hb_region_unmap(m, at, old);
        }
        pthread_mutex_unlock(&hb_lock);
        return ok ? (int64_t)to_at : -L_EINVAL;
    }
    if (len <= old) { if (len < old) sys_munmap(at + len, old - len); return (int64_t)at; }
    if (!(flags & 1)) return -L_ENOMEM;
    int64_t to = sys_mmap(0, len, 3, 0x22, 0, 0);
    if (to < 0) return to;
    memcpy((void *)(uintptr_t)to, (void *)(uintptr_t)at, old);
    sys_munmap(at, old);
    return to;
}

static int64_t sys_brk(uint64_t want)
{
    hb_memory *m = hb_self->proc->mem;
    pthread_mutex_lock(&hb_lock);
    if (!m->brk_base) {
        void *p = hb_map_new(BRK_SIZE, PROT_READ | PROT_WRITE);
        if (p == MAP_FAILED) { pthread_mutex_unlock(&hb_lock); return 0; }
        hb_region_add(m, (uint64_t)(uintptr_t)p, BRK_SIZE);
        m->brk_base = m->brk_now = p;
        m->brk_end = m->brk_base + BRK_SIZE;
    }
    uint8_t *w = (uint8_t *)(uintptr_t)want;
    if (w >= m->brk_base && w <= m->brk_end) {
        if (w < m->brk_now) memset(w, 0, (size_t)(m->brk_now - w));
        m->brk_now = w;
    }
    int64_t r = (int64_t)(uintptr_t)m->brk_now;
    pthread_mutex_unlock(&hb_lock);
    return r;
}

/* ---- waiting for each other ---- */

typedef struct waiter { uint64_t addr; uint32_t bits; bool woken; hb_process *proc; pthread_cond_t cond; struct waiter *next; } waiter;
static waiter *waiters;

static int wake_locked(uint64_t addr, int n, uint32_t bits, uint64_t move_to, int move)
{
    int woken = 0;
    for (waiter **q = &waiters; *q;) {
        waiter *w = *q;
        if (w->addr == addr && w->bits & bits && !w->woken) {
            if (woken < n) { w->woken = true; pthread_cond_signal(&w->cond); woken++; }
            else if (move > 0) { w->addr = move_to; move--; }
        }
        q = &w->next;
    }
    return woken;
}

int hb_futex_wake(uint64_t addr, int n)
{
    pthread_mutex_lock(&hb_lock);
    int r = wake_locked(addr, n, ~0u, 0, 0);
    pthread_mutex_unlock(&hb_lock);
    return r;
}

void hb_futex_nudge(hb_process *p)
{
    for (waiter *w = waiters; w; w = w->next) if (w->proc == p) pthread_cond_signal(&w->cond);
}

static int64_t sys_futex(uint64_t addr, uint64_t op, uint64_t val, uint64_t timeout, uint64_t addr2, uint64_t val3)
{
    int cmd = (int)(op & 127);
    int64_t r = 0;
    if (addr & 3) return -L_EINVAL;
    if (cmd == 1 || cmd == 10) {
        pthread_mutex_lock(&hb_lock);
        r = wake_locked(addr, val > 1 << 30 ? 1 << 30 : (int)val, cmd == 10 ? (uint32_t)val3 : ~0u, 0, 0);
        pthread_mutex_unlock(&hb_lock);
        return r;
    }
    if (cmd == 3 || cmd == 4) {
        pthread_mutex_lock(&hb_lock);
        if (cmd == 4 && *(volatile uint32_t *)(uintptr_t)addr != (uint32_t)val3) r = -L_EAGAIN;
        else r = wake_locked(addr, (int)val, ~0u, addr2, timeout > 1 << 30 ? 1 << 30 : (int)timeout);
        pthread_mutex_unlock(&hb_lock);
        return r;
    }
    if (cmd != 0 && cmd != 9) { hb_say("[harbor] futex operation %d is not supported yet\n", cmd); return -L_ENOSYS; }

    struct timespec until;
    if (timeout) {
        /* Ours to wait by is the wall clock; work out the time that is left on the program's clock. */
        struct timespec left = *(const struct timespec *)(uintptr_t)timeout, now;
        if (cmd == 9) {
            clock_gettime(op & 256 ? CLOCK_REALTIME : CLOCK_MONOTONIC, &now);
            left.tv_sec -= now.tv_sec;
            left.tv_nsec -= now.tv_nsec;
            if (left.tv_nsec < 0) { left.tv_nsec += 1000000000; left.tv_sec--; }
        }
        if (left.tv_sec < 0) return -L_ETIMEDOUT;
        if (left.tv_sec > 1000000000) left.tv_sec = 1000000000;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += left.tv_sec;
        until.tv_nsec += left.tv_nsec;
        if (until.tv_nsec >= 1000000000) { until.tv_nsec -= 1000000000; until.tv_sec++; }
    }
    waiter w = { .addr = addr, .bits = cmd == 9 ? (uint32_t)val3 : ~0u, .proc = hb_self->proc };
    pthread_mutex_lock(&hb_lock);
    if (*(volatile uint32_t *)(uintptr_t)addr != (uint32_t)val) { pthread_mutex_unlock(&hb_lock); return -L_EAGAIN; }
    pthread_cond_init(&w.cond, NULL);
    waiter **end = &waiters;
    while (*end) end = &(*end)->next;
    *end = &w;
    while (!w.woken) {
        if (hb_interrupted()) { r = -L_EINTR; break; }
        int e = timeout ? pthread_cond_timedwait(&w.cond, &hb_lock, &until) : pthread_cond_wait(&w.cond, &hb_lock);
        if (e == ETIMEDOUT && !w.woken) { r = -L_ETIMEDOUT; break; }
    }
    for (waiter **q = &waiters; *q; q = &(*q)->next)
        if (*q == &w) { *q = w.next; break; }
    if (w.woken) r = 0;
    pthread_mutex_unlock(&hb_lock);
    pthread_cond_destroy(&w.cond);
    return r;
}

/* ---- network ---- */

/* Addresses: the same bytes, except that Apple keeps a length in the first one and numbers IPv6 differently. */
static socklen_t addr_in(const void *g, uint64_t len, struct sockaddr_storage *s)
{
    uint16_t fam;
    if (!g || len < 2) return 0;
    memcpy(&fam, g, 2);
    socklen_t want = fam == 2 ? sizeof(struct sockaddr_in) : fam == 10 ? sizeof(struct sockaddr_in6) : 0;
    if (!want || len < want) return 0;
    memset(s, 0, sizeof *s);
    memcpy(s, g, want);
    ((struct sockaddr *)s)->sa_family = fam == 2 ? AF_INET : AF_INET6;
#ifdef __APPLE__
    ((struct sockaddr *)s)->sa_len = (uint8_t)want;
#endif
    return want;
}

static void addr_out(const struct sockaddr_storage *s, socklen_t have, void *g, uint32_t *glen)
{
    if (!g || !glen) return;
    uint8_t b[sizeof *s];
    uint16_t fam = s->ss_family == AF_INET ? 2 : s->ss_family == AF_INET6 ? 10 : 1;
    memcpy(b, s, sizeof b);
    memcpy(b, &fam, 2);
    memcpy(g, b, have < *glen ? have : *glen);
    *glen = have;
}

/* Sockets with names in the file system (or, starting with a zero, outside it). iOS allows only short names, and everybody who could
 * use one is in this app anyway, so the names are kept here. A datagram name is the sending end of a pair whose receiving end is the
 * bound socket. A stream name is the writing end of a queue: who connects puts one end of a new pair in, and accept takes it out. */
typedef struct named { char name[108]; size_t len; int end; const hb_file *file; bool stream; struct named *next; } named;    /* file: the bound socket; NULL for ours */
static named *names;
static pthread_mutex_t names_lock = PTHREAD_MUTEX_INITIALIZER;

static bool local_name(const uint8_t *g, uint64_t len, char name[108], size_t *n)
{
    uint16_t fam;
    if (!g || len < 3 || len > 110) return false;
    memcpy(&fam, g, 2);
    if (fam != 1) return false;
    memset(name, 0, 108);
    memcpy(name, g + 2, len - 2);
    *n = name[0] ? strnlen(name, 108) : len - 2;
    return true;
}

static void close_on_exec(int fd) { fcntl(fd, F_SETFD, FD_CLOEXEC); }

/* The number stays the same, and what it stands for becomes one end of a new pair. Returns the other end. */
static int become_pair(int h, int type)
{
    int p[2], fl = fcntl(h, F_GETFL);
    if (socketpair(AF_UNIX, type, 0, p)) return -1;
    dup2(p[0], h);
    close(p[0]);
    close_on_exec(h);
    close_on_exec(p[1]);
    fcntl(h, F_SETFL, fl & O_NONBLOCK);
    return p[1];
}

/* A socket has been closed for the last time, and its name is free again. */
void hb_name_forget(const hb_file *f)
{
    pthread_mutex_lock(&names_lock);
    for (named **q = &names; *q;) {
        named *o = *q;
        if (o->file == f) { *q = o->next; close(o->end); free(o); } else q = &o->next;
    }
    pthread_mutex_unlock(&names_lock);
}

static int64_t local_bind(int h, hb_file *f, const uint8_t *g, uint64_t len)
{
    named *n = calloc(1, sizeof *n);
    int type;
    socklen_t tl = sizeof type;
    if (!n || !local_name(g, len, n->name, &n->len)) { free(n); return -L_EINVAL; }
    getsockopt(h, SOL_SOCKET, SO_TYPE, &type, &tl);
    pthread_mutex_lock(&names_lock);
    for (named **q = &names; *q; q = &(*q)->next) {
        named *o = *q;
        if (o->len != n->len || memcmp(o->name, n->name, n->len)) continue;
        if (o->file) { pthread_mutex_unlock(&names_lock); free(n); return -L_EADDRINUSE; }
        *q = o->next;           /* our stand-in gives way to the real service */
        close(o->end);
        free(o);
        break;
    }
    n->stream = type != SOCK_DGRAM;
    n->file = f;
    f->named = true;
    n->end = become_pair(h, SOCK_DGRAM);
    int64_t r = n->end < 0 ? linux_errno(errno) : 0;
    if (!r) { n->next = names; names = n; } else free(n);
    pthread_mutex_unlock(&names_lock);
    char host[1200];                /* a name in the file system can also be seen there */
    if (!r && ((const char *)g)[2] == '/' && snprintf(host, sizeof host, "%s%.107s", hb_root, (const char *)g + 2) < (int)sizeof host) {
        int d = open(host, O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
        if (d >= 0) close(d);
    }
    return r;
}

/* HarmonyOS's log service. Until it runs itself, what programs log goes here, so that they find somebody listening. Errors go into the
 * boot log; HB_LOG shows everything. A record is a header of 28 bytes, the tag, and the text. */
static void *read_log(void *arg)
{
    int fd = (int)(intptr_t)arg;
    static char b[8192], line[1400];
    for (;;) {
        ssize_t n = recv(fd, b, sizeof b - 1, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return NULL;
        if (n < 32) continue;
        b[n] = 0;
        uint16_t bits;
        memcpy(&bits, b + 2, 2);
        unsigned level = bits >> 7 & 7, tag = bits >> 10;
        if (28 + tag >= (size_t)n || (level < 6 && !getenv("HB_LOG")) || (!hb_booted() && !getenv("HB_LOG"))) continue;
        int k = snprintf(line, sizeof line, "[%c] %.*s: %.1200s\n", "???DIWEF"[level], (int)tag, b + 28, b + 28 + tag);
        if (hb_out && k > 0) hb_out(hb_out_user, HB_BOOT_LOG, line, (size_t)k < sizeof line ? (size_t)k : sizeof line - 1);
    }
}

/* With names_lock held. */
static void start_log(void)
{
    int p[2];
    pthread_t t;
    named *n = calloc(1, sizeof *n);
    if (!n || socketpair(AF_UNIX, SOCK_DGRAM, 0, p)) { free(n); return; }
    close_on_exec(p[0]);
    close_on_exec(p[1]);
    if (pthread_create(&t, NULL, read_log, (void *)(intptr_t)p[0])) { close(p[0]); close(p[1]); free(n); return; }
    pthread_detach(t);
    strcpy(n->name, "/dev/unix/socket/hilogInput");
    n->len = strlen(n->name);
    n->end = p[1];
    n->next = names;
    names = n;
}

static int64_t local_connect(int h, const uint8_t *g, uint64_t len)
{
    char name[108];
    size_t n;
    int64_t r = -L_ENOENT;
    if (!local_name(g, len, name, &n)) return -L_EINVAL;
    pthread_mutex_lock(&names_lock);
    if (!strcmp(name, "/dev/unix/socket/hilogInput")) {         /* nobody there, or not any more: we listen */
        bool there = false;
        for (named *o = names; o; o = o->next) if (o->len == n && !memcmp(o->name, name, n)) there = true;
        if (!there) start_log();
    }
    for (named *o = names; o; o = o->next)
        if (o->len == n && !memcmp(o->name, name, n)) {
            if (o->stream) {
                int other = become_pair(h, SOCK_STREAM);
                r = other < 0 ? linux_errno(errno) : 0;
                if (!r && send(o->end, &other, sizeof other, MSG_DONTWAIT) != sizeof other) { close(other); r = -L_ECONNREFUSED; }
            } else {
                int fl = fcntl(h, F_GETFL);
                r = dup2(o->end, h) < 0 ? linux_errno(errno) : 0;
                close_on_exec(h);
                fcntl(h, F_SETFL, fl & O_NONBLOCK);
            }
            break;
        }
    pthread_mutex_unlock(&names_lock);
    return r;
}

/* Is this the queue of a named stream socket? */
static bool is_local(int h)
{
    struct sockaddr_storage s;
    socklen_t n = sizeof s;
    s.ss_family = 0;
    return !getsockname(h, (struct sockaddr *)&s, &n) && (s.ss_family == AF_UNIX || !n);
}

static int64_t sys_socketpair(uint64_t domain, uint64_t type, int32_t *out)
{
    int p[2], t = (int)(type & 15);
    if (domain != 1) return -L_EAFNOSUPPORT;
    if (socketpair(AF_UNIX, t == 2 ? SOCK_DGRAM : SOCK_STREAM, 0, p)) return linux_errno(errno);
    for (int i = 0; i < 2; i++) { close_on_exec(p[i]); if (type & 04000) fcntl(p[i], F_SETFL, O_NONBLOCK); }
    int64_t a = hb_fd_new(hb_file_new(HB_HOST, p[0]), type & 02000000, 0);
    if (a < 0) { close(p[1]); return a; }
    int64_t b = hb_fd_new(hb_file_new(HB_HOST, p[1]), type & 02000000, 0);
    if (b < 0) return b;
    out[0] = (int32_t)a, out[1] = (int32_t)b;
    return 0;
}

static int64_t sys_socket(uint64_t domain, uint64_t type, uint64_t proto)
{
    if (domain == 1) {
        int h = socket(AF_UNIX, (type & 15) == 2 ? SOCK_DGRAM : SOCK_STREAM, 0);
        if (h < 0) return linux_errno(errno);
        close_on_exec(h);
        if (type & 04000) fcntl(h, F_SETFL, O_NONBLOCK);
        return hb_fd_new(hb_file_new(HB_HOST, h), type & 02000000, 0);
    }
    int d = domain == 2 ? AF_INET : domain == 10 ? AF_INET6 : -1, t = (int)(type & 15);
    if (d < 0) return -L_EAFNOSUPPORT;
    if (t != 1 && t != 2) return -L_EINVAL;
    int h = socket(d, t, (int)proto);
    if (h < 0) return linux_errno(errno);
    fcntl(h, F_SETFD, FD_CLOEXEC);
    if (type & 04000) fcntl(h, F_SETFL, O_NONBLOCK);
    return hb_fd_new(hb_file_new(HB_HOST, h), type & 02000000, 0);
}

static int64_t sys_sockopt(uint64_t fd, uint64_t level, uint64_t name, void *val, uint32_t *len, uint64_t set_len, bool set)
{
    int h = hb_fd_host(fd), l = level == 1 ? SOL_SOCKET : level == 6 ? IPPROTO_TCP : -1, n = -1;
    if (h < 0) return -L_EBADF;
    if (level == 1 && (name == 16 || name == 25 || name == 32 || name == 33)) {
        if (!set) { if (name != 16) return -L_ENOPROTOOPT; *(int32_t *)val = 1; *len = 4; }
        return 0;
    }    /* SO_PASSCRED and larger buffers */
    if (level == 1 && name == 17 && !set) {                 /* SO_PEERCRED: everybody here is the same user */
        int32_t who[3] = { 1, 0, 0 };
        memcpy(val, who, *len < 12 ? *len : 12);
        return 0;
    }
    if (l == SOL_SOCKET)
        switch (name) {
        case 2: n = SO_REUSEADDR; break; case 3: n = SO_TYPE; break; case 4: n = SO_ERROR; break; case 7: n = SO_SNDBUF; break; case 8: n = SO_RCVBUF; break;
        case 9: n = SO_KEEPALIVE; break; case 20: n = SO_RCVTIMEO; break; case 21: n = SO_SNDTIMEO; break;
        }
    else if (l == IPPROTO_TCP && name == 1) n = TCP_NODELAY;
    if (n < 0) return -L_ENOPROTOOPT;
    if (n == SO_RCVTIMEO || n == SO_SNDTIMEO) {        /* 64-bit microseconds there, 32-bit here */
        int64_t *g = val;
        struct timeval tv = { 0 };
        if (!set) return -L_ENOPROTOOPT;
        if (set_len < 16) return -L_EINVAL;
        tv.tv_sec = (time_t)g[0];
        tv.tv_usec = (suseconds_t)g[1];
        return RET(setsockopt(h, l, n, &tv, sizeof tv));
    }
    if (set) return RET(setsockopt(h, l, n, val, (socklen_t)set_len));
    socklen_t sl = *len;
    int64_t r = RET(getsockopt(h, l, n, val, &sl));
    if (!r) { *len = sl; if (n == SO_ERROR && sl == 4 && *(int *)val) *(int *)val = (int)-linux_errno(*(int *)val); }
    return r;
}

static int msg_flags(uint64_t f) { return (f & 2 ? MSG_PEEK : 0) | (f & 0x40 ? MSG_DONTWAIT : 0) | (f & 0x100 ? MSG_WAITALL : 0); }

/* A socket with a time limit of its own has to be allowed to reach it. */
static bool receive_limit(int h)
{
    struct timeval t = { 0 };
    socklen_t n = sizeof t;
    return !getsockopt(h, SOL_SOCKET, SO_RCVTIMEO, &t, &n) && (t.tv_sec || t.tv_usec);
}

/* sendto with a name: to whoever has it. */
static int64_t local_send(const char *name, size_t n, const void *data, size_t len)
{
    int64_t r = -L_ENOENT;
    pthread_mutex_lock(&names_lock);
    for (named *o = names; o; o = o->next)
        if (!o->stream && o->len == n && !memcmp(o->name, name, n)) { r = send(o->end, data, len, MSG_DONTWAIT); if (r < 0) r = linux_errno(errno); break; }
    pthread_mutex_unlock(&names_lock);
    return r;
}

typedef struct { void *name; uint32_t name_len, pad; struct iovec *v; uint64_t n; uint8_t *control; uint64_t control_len; int32_t flags; } l_msghdr;
typedef struct { uint64_t len; int32_t level, type; } l_cmsg;

static int64_t sys_sendmsg(uint64_t fd, const l_msghdr *g, uint64_t flags)
{
    int h = hb_fd_host(fd), n = 0;
    union { struct cmsghdr c; char b[CMSG_SPACE(16 * sizeof(int))]; } u;
    struct msghdr m = { .msg_iov = g->v, .msg_iovlen = (int)g->n };
    if (h < 0) return -L_EBADF;
    if (g->n > 1024) return -L_EINVAL;
    if (g->name && g->name_len) {
        char name[108];
        size_t len;
        uint8_t all[8192];
        size_t k = 0;
        if (!local_name(g->name, g->name_len, name, &len)) return -L_EAFNOSUPPORT;
        for (uint64_t i = 0; i < g->n; i++) {
            if (k + g->v[i].iov_len > sizeof all) return -L_EMSGSIZE;
            memcpy(all + k, g->v[i].iov_base, g->v[i].iov_len);
            k += g->v[i].iov_len;
        }
        return local_send(name, len, all, k);
    }
    int *out = (int *)(void *)CMSG_DATA(&u.c);
    for (uint64_t at = 0; g->control && at + sizeof(l_cmsg) <= g->control_len;) {       /* open files; who we are is known */
        const l_cmsg *c = (const void *)(g->control + at);
        if (c->len < sizeof *c) break;
        if (c->level == 1 && c->type == 1)
            for (const int32_t *q = (const void *)(c + 1); (const uint8_t *)(q + 1) <= (const uint8_t *)c + c->len && n < 16; q++) {
                int one = hb_fd_host((uint64_t)*q);
                if (one < 0) return -L_EBADF;
                out[n++] = one;
            }
        at += (c->len + 7) & ~7ull;
    }
    if (n) {
        u.c.cmsg_level = SOL_SOCKET, u.c.cmsg_type = SCM_RIGHTS, u.c.cmsg_len = CMSG_LEN((size_t)n * sizeof(int));
        m.msg_control = &u, m.msg_controllen = CMSG_SPACE((size_t)n * sizeof(int));
    }
    return RETRY(sendmsg(h, &m, msg_flags(flags)));
}

static int64_t sys_recvmsg(uint64_t fd, l_msghdr *g, uint64_t flags)
{
    int h = hb_fd_host(fd);
    union { struct cmsghdr c; char b[CMSG_SPACE(16 * sizeof(int))]; } u;
    if (h < 0) return -L_EBADF;
    if (g->n > 1024) return -L_EINVAL;
    if (!(flags & 0x40) && !receive_limit(h) && !hb_wait_readable(h)) return -L_EINTR;
    struct msghdr m = { .msg_iov = g->v, .msg_iovlen = (int)g->n, .msg_control = &u, .msg_controllen = sizeof u };
    int64_t r = RETRY(recvmsg(h, &m, msg_flags(flags)));
    if (r < 0) return r;
    uint64_t room = g->control ? g->control_len : 0, used = 0;
    if (room >= sizeof(l_cmsg) + 16 && is_local(h)) {       /* who sent it: root of this same phone, for want of better */
        l_cmsg *c = (void *)g->control;
        int32_t who[3] = { hb_self->proc->pid, 0, 0 };
        *c = (l_cmsg){ sizeof *c + 12, 1, 2 };
        memcpy(c + 1, who, 12);
        used = sizeof *c + 16;
    }
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        size_t n = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        const int *in = (const int *)(const void *)CMSG_DATA(c);
        l_cmsg *o = (void *)(g->control + used);
        int32_t *to = (int32_t *)(o + 1);
        size_t k = 0;
        for (size_t i = 0; i < n; i++) {
            close_on_exec(in[i]);
            if (used + sizeof *o + (k + 1) * 4 > room) { close(in[i]); continue; }
            int64_t f = hb_fd_new(hb_file_new(HB_HOST, in[i]), flags & 0x40000000, 0);
            if (f >= 0) to[k++] = (int32_t)f;
        }
        if (k) { *o = (l_cmsg){ sizeof *o + k * 4, 1, 1 }; used += (o->len + 7) & ~7ull; }
    }
    g->control_len = used;
    g->flags = 0;
    if (g->name) g->name_len = 0;
    return r;
}

static int64_t net_call(uint64_t nr, const uint64_t *a)
{
    struct sockaddr_storage s;
    socklen_t n = sizeof s;
    int h = hb_fd_host(a[0]);
    if (h < 0) return -L_EBADF;
    int64_t r;
    uint16_t family = 0;
    if ((nr == 200 || nr == 203) && P(1) && a[2] >= 2) memcpy(&family, P(1), 2);
    if (family == 1) {
        if (nr == 203) return local_connect(h, P(1), a[2]);
        hb_file *f = hb_file_get(a[0]);
        int64_t b = f ? local_bind(h, f, P(1), a[2]) : -L_EBADF;
        if (!b && ((const char *)P(1))[2] == '/' && !f->path)            /* getsockname is asked for it later */
            f->path = strndup((const char *)P(1) + 2, a[2] - 2 < 107 ? a[2] - 2 : 107);
        hb_file_put(f);
        return b;
    }
    if (is_local(h)) {
        if (nr == 201) return 0;
        if (nr == 202 || nr == 242) {
            int other;
            if (!hb_wait_readable(h)) return -L_EINTR;
            r = RETRY(recv(h, &other, sizeof other, 0));
            if (r != sizeof other) return r < 0 ? r : -L_EINVAL;
            if (nr == 242 && a[3] & 04000) fcntl(other, F_SETFL, O_NONBLOCK);
            if (P(1) && P(2)) { uint16_t f = 1; memcpy(P(1), &f, *(uint32_t *)P(2) < 2 ? 0 : 2); *(uint32_t *)P(2) = 2; }
            return hb_fd_new(hb_file_new(HB_HOST, other), nr == 242 && a[3] & 02000000, 0);
        }
        if (nr == 204 || nr == 205) { uint16_t f = 1; if (P(1) && P(2)) { memcpy(P(1), &f, 2); *(uint32_t *)P(2) = 2; } return 0; }
    }
    switch (nr) {
    case 200: return (n = addr_in(P(1), a[2], &s)) ? RET(bind(h, (struct sockaddr *)&s, n)) : -L_EAFNOSUPPORT;
    case 201: return RET(listen(h, (int)a[1]));
    case 202: case 242:
        if (!hb_wait_readable(h)) return -L_EINTR;
        r = RETRY(accept(h, (struct sockaddr *)&s, &n));
        if (r < 0) return r;
        fcntl((int)r, F_SETFD, FD_CLOEXEC);
        fcntl((int)r, F_SETFL, nr == 242 && a[3] & 04000 ? O_NONBLOCK : 0);
        addr_out(&s, n, P(1), P(2));
        return hb_fd_new(hb_file_new(HB_HOST, (int)r), nr == 242 && a[3] & 02000000, 0);
    case 203: {
        if (!(n = addr_in(P(1), a[2], &s))) return -L_EAFNOSUPPORT;
        r = RET(connect(h, (struct sockaddr *)&s, n));
        if (r != -L_EINTR) return r;
        struct pollfd p = { h, POLLOUT, 0 };                    /* it carries on by itself after an interruption */
        int e = 0;
        socklen_t el = sizeof e;
        r = RETRY(poll(&p, 1, -1));
        if (r < 0) return r;
        getsockopt(h, SOL_SOCKET, SO_ERROR, &e, &el);
        return e ? linux_errno(e) : 0;
    }
    case 204: {
        hb_file *f = hb_file_get(a[0]);                     /* the name it was given, not that of the pair behind it */
        bool own = f && f->path && f->stream && f->path[0] == '/';
        if (own) {
            uint8_t u[110] = { 1, 0 };
            uint32_t have = (uint32_t)strlen(f->path) + 3, room = *(uint32_t *)P(2);
            memcpy(u + 2, f->path, have - 3);
            memcpy(P(1), u, room < have ? room : have);
            *(uint32_t *)P(2) = have;
        }
        hb_file_put(f);
        if (own) return 0;
        r = RET(getsockname(h, (struct sockaddr *)&s, &n));
        if (!r) addr_out(&s, n, P(1), P(2));
        return r;
    }
    case 205: r = RET(getpeername(h, (struct sockaddr *)&s, &n)); if (!r) addr_out(&s, n, P(1), P(2)); return r;
    case 206:
        n = a[4] ? addr_in(P(4), a[5], &s) : 0;
        if (a[4] && !n) {
            char name[108];
            size_t len;
            return local_name(P(4), a[5], name, &len) ? local_send(name, len, P(1), a[2]) : -L_EAFNOSUPPORT;
        }
        return RETRY(sendto(h, P(1), a[2], msg_flags(a[3]), n ? (struct sockaddr *)&s : NULL, n));
    case 207:
        if (!(a[3] & 0x40) && !receive_limit(h) && !hb_wait_readable(h)) return -L_EINTR;
        r = RETRY(recvfrom(h, P(1), a[2], msg_flags(a[3]), (struct sockaddr *)&s, &n));
        if (r >= 0 && a[4] && n) addr_out(&s, n, P(4), P(5));
        return r;
    case 210: return RET(shutdown(h, (int)a[1]));
    }
    return -L_ENOSYS;
}

static int64_t sys_ppoll(struct pollfd *g, uint64_t n, const struct timespec *t, const uint64_t *mask)
{
    hb_file *f[1024];                                           /* struct pollfd and the common event bits are the same on both */
    short want[1024], got[1024];
    if (n > 1024) return -L_EINVAL;
    int bad = 0;
    for (uint64_t i = 0; i < n; i++) {
        f[i] = g[i].fd < 0 ? NULL : hb_file_get((uint64_t)g[i].fd);
        want[i] = g[i].events;
        g[i].revents = 0;
        if (g[i].fd >= 0 && !f[i]) { g[i].revents = 0x20; bad++; }
    }
    uint64_t was = hb_self->blocked;
    if (mask) hb_self->blocked = *mask;
    int r = hb_poll_files(f, want, got, (int)n, bad ? 0 : t ? t->tv_sec * 1000 + (t->tv_nsec + 999999) / 1000000 : -1);
    if (mask) hb_self->blocked = was;
    for (uint64_t i = 0; i < n; i++) { if (f[i] && r > 0) g[i].revents = got[i]; hb_file_put(f[i]); }
    return r < 0 && !bad ? r : (r < 0 ? 0 : r) + bad;
}

/* pselect6: the same with sets of bits. */
static int64_t sys_pselect(uint64_t n, uint64_t *r, uint64_t *w, uint64_t *e, const struct timespec *t, const uint64_t *const *mask)
{
    struct pollfd p[1024];
    uint64_t k = 0;
    if (n > HB_FDS) return -L_EINVAL;
    for (uint64_t i = 0; i < n; i++) {
        uint64_t bit = 1ull << (i & 63);
        short want = (short)((r && r[i / 64] & bit ? 1 : 0) | (w && w[i / 64] & bit ? 4 : 0) | (e && e[i / 64] & bit ? 2 : 0));
        if (!want) continue;
        if (k == 1024) return -L_EINVAL;
        p[k++] = (struct pollfd){ (int)i, want, 0 };
    }
    int64_t got = sys_ppoll(p, k, t, mask ? mask[0] : NULL);
    if (got < 0) return got;
    for (uint64_t i = 0; i < (n + 63) / 64; i++) { if (r) r[i] = 0; if (w) w[i] = 0; if (e) e[i] = 0; }
    got = 0;
    for (uint64_t i = 0; i < k; i++) {
        uint64_t at = (uint64_t)p[i].fd / 64, bit = 1ull << (p[i].fd & 63);
        if (p[i].revents & 0x20) return -L_EBADF;
        if (p[i].events & 1 && p[i].revents & 0x19) { r[at] |= bit; got++; }
        if (p[i].events & 4 && p[i].revents & 0xc) { w[at] |= bit; got++; }
        if (p[i].events & 2 && p[i].revents & 2) { e[at] |= bit; got++; }
    }
    return got;
}

/* ---- the screen: a Linux framebuffer ---- */

uint32_t *hb_screen;
static _Atomic uint64_t shown;          /* frame number * 2 + which half is showing */
static int64_t next_vsync;

bool hb_screen_ready(void)
{
    pthread_mutex_lock(&hb_lock);
    if (!hb_screen) {
        void *p = mmap(NULL, (2ull * HB_SCREEN_W * HB_SCREEN_H * 4 + HB_PAGE - 1) & ~(HB_PAGE - 1), PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANON, -1, 0);
        if (p != MAP_FAILED) hb_screen = p;
    }
    pthread_mutex_unlock(&hb_lock);
    return hb_screen;
}

static void hb_screen_show(int which) { shown = ((shown >> 1) + 1) << 1 | (uint64_t)(which & 1); }

bool hb_copy_frame(void *rgba, uint64_t *seen)
{
    uint64_t s = shown;
    if (!hb_screen || !s || s == *seen) return false;
    memcpy(rgba, hb_screen + (s & 1) * HB_SCREEN_W * HB_SCREEN_H, HB_SCREEN_W * HB_SCREEN_H * 4);
    *seen = s;
    return true;
}

int64_t hb_screen_ioctl(uint64_t cmd, void *arg)
{
    uint32_t v[40] = { HB_SCREEN_W, HB_SCREEN_H, HB_SCREEN_W, HB_SCREEN_H * 2, 0, 0, 32, 0,
                       0, 8, 0, 8, 8, 0, 16, 8, 0, 24, 8, 0 };          /* struct fb_var_screeninfo: red, green, blue, alpha */
    if (cmd == 0x4600) { memcpy(arg, v, 160); return 0; }
    if (cmd == 0x4602) {                                                /* struct fb_fix_screeninfo */
        uint8_t f[80] = "harbor";
        uint32_t len = 2 * HB_SCREEN_W * HB_SCREEN_H * 4, line = HB_SCREEN_W * 4, visual = 2;
        memcpy(f + 24, &len, 4);
        memcpy(f + 36, &visual, 4);
        memcpy(f + 48, &line, 4);
        memcpy(arg, f, 80);
        return 0;
    }
    if (cmd == 0x4606) { hb_screen_show(((uint32_t *)arg)[5] >= HB_SCREEN_H); return 0; }     /* FBIOPAN_DISPLAY */
    if (cmd == 0x40044620) {                                            /* FBIO_WAITFORVSYNC, at 60 a second */
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        int64_t t = now.tv_sec * 1000000000ll + now.tv_nsec, frame = 1000000000 / 60;
        next_vsync = next_vsync + frame > t ? next_vsync + frame : t;
        int64_t d = next_vsync - t;
        if (d > frame) { d = frame; next_vsync = t + frame; }
        nanosleep(&(struct timespec){ 0, d }, NULL);
        return 0;
    }
    return -L_ENOTTY;
}

/* ---- the rest ---- */

static int64_t sys_clock(uint64_t id, struct timespec *t, bool res)
{
    clockid_t c;
    switch (id) {
    case 0: case 5: c = CLOCK_REALTIME; break;
    case 1: case 4: case 6: case 7: c = CLOCK_MONOTONIC; break;
    case 2: c = CLOCK_PROCESS_CPUTIME_ID; break;
    case 3: c = CLOCK_THREAD_CPUTIME_ID; break;
    default: return -L_EINVAL;
    }
    return RET(res ? clock_getres(c, t) : clock_gettime(c, t));   /* struct timespec is the same on both */
}

static int64_t sys_sleep(uint64_t id, uint64_t flags, const struct timespec *want, struct timespec *left)
{
    struct timespec d = *want, now, rem;
    if (flags & 1) {        /* until a time, not for a time */
        int64_t r = sys_clock(id, &now, false);
        if (r) return r;
        d.tv_sec -= now.tv_sec;
        d.tv_nsec -= now.tv_nsec;
        if (d.tv_nsec < 0) { d.tv_nsec += 1000000000; d.tv_sec--; }
        if (d.tv_sec < 0) return 0;
    }
    while (nanosleep(&d, &rem)) {
        if (errno != EINTR) return linux_errno(errno);
        if (hb_interrupted()) { if (left && !(flags & 1)) *left = rem; return -L_EINTR; }
        d = rem;
    }
    return 0;
}

static int64_t sys_getrandom(uint8_t *p, uint64_t n)
{
    for (uint64_t at = 0; at < n;) {
        size_t k = n - at > 256 ? 256 : (size_t)(n - at);
        if (!hb_random(p + at, k)) return -L_EIO;
        at += k;
    }
    return (int64_t)n;
}

static int64_t sys_uname(char (*u)[65])
{
    static const char *const v[6] = { "Harbor", "harbor", "1.0", "Harbor stand-in kernel", "aarch64", "(none)" };
    memset(u, 0, 6 * 65);
    for (int i = 0; i < 6; i++) snprintf(u[i], 65, "%s", v[i]);
    return 0;
}

static int64_t sys_prlimit(uint64_t which, uint64_t *old)
{
    static const uint64_t INF = ~0ull;
    if (!old) return 0;
    old[0] = old[1] = INF;
    if (which == 3) old[0] = 8u << 20;                               /* stack */
    if (which == 7) old[0] = old[1] = HB_FDS;                          /* open files */
    if (which == 4) old[0] = old[1] = 0;                             /* core dumps */
    return 0;
}

static int64_t sys_getrusage(uint64_t who, int64_t *o)
{
    struct rusage u;
    if (getrusage(who ? RUSAGE_CHILDREN : RUSAGE_SELF, &u)) return linux_errno(errno);
    memset(o, 0, 144);
    o[0] = u.ru_utime.tv_sec, o[1] = u.ru_utime.tv_usec, o[2] = u.ru_stime.tv_sec, o[3] = u.ru_stime.tv_usec;
    return 0;
}

/* The calling thread or the whole program is over. */
static int64_t end_thread(void) { hb_port_leave(hb_self); return 0; }

int64_t hb_dispatch(hb_frame *f)
{
    const uint64_t nr = f->x[8], *a = f->x;
    hb_process *me = hb_self->proc;
    hb_self->last_call = nr;
    hb_self->guest_sp = (uint64_t)(uintptr_t)(f + 1) + 16;
    if (nr == HB_GPU_CALL) return hb_gpu_call(a[0], P(1));
    int64_t done = hb_files_call(nr, a);
    if (done == HB_NOT_MINE) done = hb_events_call(nr, a);
    if (done != HB_NOT_MINE) return done;
    switch (nr) {
    case 72: return sys_pselect(a[0], P(1), P(2), P(3), P(4), P(5));
    case 73: return sys_ppoll(P(0), a[1], P(2), P(3));
    case 90: {                                                       /* capget: none */
        if (P(1)) memset(P(1), 0, 24);
        return 0;
    }
    case 91: case 92: return 0;                                      /* capset, personality */
    case 93:                                                         /* exit: this thread; the last one gives the result */
        pthread_mutex_lock(&hb_lock);
        if (me->nthreads == 1 && !me->dying) me->status = (int)(a[0] & 255) << 8;
        pthread_mutex_unlock(&hb_lock);
        return end_thread();
    case 94:                                                         /* exit_group */
        pthread_mutex_lock(&hb_lock);
        hb_end_process(me, (int)(a[0] & 255) << 8);
        pthread_mutex_unlock(&hb_lock);
        return end_thread();
    case 96: hb_self->clear_tid = a[0]; return hb_self->tid;         /* set_tid_address */
    case 98: return sys_futex(a[0], a[1], a[2], a[3], a[4], a[5]);
    case 99: return 0;                                               /* set_robust_list */
    case 101: return sys_sleep(1, 0, P(0), P(1));
    case 113: return sys_clock(a[0], P(1), false);
    case 114: return sys_clock(a[0], P(1), true);
    case 115: return sys_sleep(a[0], a[1], P(2), P(3));
    case 117: return -L_EPERM;                                       /* ptrace */
    case 118: case 119: case 120: case 121: case 122:                /* scheduling: one ordinary policy */
        if (nr == 121 && P(1)) *(int *)P(1) = 0;
        return 0;
    case 123: {                                                      /* sched_getaffinity */
        long n = sysconf(_SC_NPROCESSORS_ONLN);
        uint64_t mask = n >= 64 ? ~0ull : (1ull << (n < 1 ? 1 : n)) - 1;
        if (a[1] < 8) return -L_EINVAL;
        memcpy(P(2), &mask, 8);
        return 8;
    }
    case 124: sched_yield(); return 0;
    case 125: case 126: return 0;                                    /* sched_get_priority_max, min */
    case 129: return hb_kill((int)a[0], 0, (int)a[1]);
    case 130: return hb_kill(0, (int)a[0], (int)a[1]);
    case 131: return hb_kill((int)a[0], (int)a[1], (int)a[2]);
    case 132:                                                        /* sigaltstack: accepted; handlers run on the stack in use */
        if (P(1)) { memset(P(1), 0, 24); ((int32_t *)P(1))[2] = 2; }
        return 0;
    case 133: return a[0] ? hb_sigsuspend(*(uint64_t *)P(0)) : -L_EFAULT;
    case 134: {                                                      /* rt_sigaction */
        if (a[0] < 1 || a[0] > 64) return -L_EINVAL;
        if ((a[0] == 9 || a[0] == 19) && P(1)) return -L_EINVAL;
        pthread_mutex_lock(&hb_lock);
        hb_action old = me->actions[a[0]];
        if (P(1)) memcpy(&me->actions[a[0]], P(1), sizeof old);
        if (P(2)) memcpy(P(2), &old, sizeof old);
        pthread_mutex_unlock(&hb_lock);
        return 0;
    }
    case 135: {                                                      /* rt_sigprocmask */
        uint64_t old = hb_self->blocked, v = P(1) ? *(uint64_t *)P(1) : 0;
        if (P(1)) hb_self->blocked = (a[0] == 0 ? old | v : a[0] == 1 ? old & ~v : v) & ~(1ull << 8 | 1ull << 18);
        if (P(2)) memcpy(P(2), &old, 8);
        return 0;
    }
    case 136: if (P(0)) *(uint64_t *)P(0) = (me->pending | hb_self->pending) & hb_self->blocked; return 0;    /* rt_sigpending */
    case 138: return hb_kill((int)a[0], 0, (int)a[1]);                /* rt_sigqueueinfo */
    case 139: return hb_sigreturn();
    case 140: return 0;                                              /* setpriority */
    case 141: return 20;                                             /* getpriority */
    case 143: case 144: case 149: { uint64_t g = nr == 144 ? a[0] : a[1]; if ((uint32_t)g != ~0u) me->gid = (uint32_t)g; return 0; }    /* setregid, setgid, setresgid */
    case 145: case 146: case 147: { uint64_t u = nr == 146 ? a[0] : a[1]; if ((uint32_t)u != ~0u) me->uid = (uint32_t)u; return 0; }    /* setreuid, setuid, setresuid */
    case 148: case 150: for (int i = 0; i < 3; i++) *(uint32_t *)P(i) = nr == 148 ? me->uid : me->gid; return 0;    /* getresuid, getresgid */
    case 151: case 152: return 0;                                    /* setfsuid, setfsgid */
    case 159: return 0;                                              /* setgroups */
    case 153: return (int64_t)(clock() / (CLOCKS_PER_SEC / 100));    /* times */
    case 154: return 0;                                              /* setpgid */
    case 155: case 156: return me->pgid;                             /* getpgid, getsid */
    case 157: return me->pgid = me->pid;                             /* setsid */
    case 158: return 0;                                              /* getgroups */
    case 112: case 170: return 0;                                    /* setting the clock: it is the phone's */
    case 97: case 268: return 0;                                     /* unshare, setns */
    case 142: return -L_EPERM;                                       /* reboot */
    case 161: case 162: case 164: return 0;                          /* sethostname, setdomainname, setrlimit */
    case 26: case 27: case 28: return nr == 26 ? hb_events_call(19, (const uint64_t[]){ 0, a[0] }) : nr == 27 ? 1 : 0;    /* inotify: nothing changes */
    case 30: case 31: return 0;                                      /* ioprio */
    case 116: return 0;                                              /* syslog */
    case 217: case 218: case 219: return nr == 218 ? -126 : 1;       /* keys: none */
    case 105: case 106: case 273: return -L_EPERM;                   /* kernel modules */
    case 224: case 225: return 0;                                    /* swap */
    case 160: return sys_uname(P(0));
    case 163: return sys_prlimit(a[0], P(1));
    case 165: return sys_getrusage(a[0], P(1));
    case 167: return a[0] == 3 ? 1 : 0;                              /* prctl: thread and memory names; dumpable */
    case 168: if (P(0)) *(int *)P(0) = 0; return 0;                  /* getcpu */
    case 169: {                                                      /* gettimeofday */
        struct timespec t;
        int64_t r = sys_clock(0, &t, false);
        if (!r && P(0)) { ((int64_t *)P(0))[0] = t.tv_sec; ((int64_t *)P(0))[1] = t.tv_nsec / 1000; }
        return r;
    }
    case 172: return me->pid;
    case 173: return me->ppid;
    case 174: case 175: return me->uid;
    case 176: case 177: return me->gid;
    case 178: return hb_self->tid;
    case 179: {                                                      /* sysinfo */
        uint64_t *o = P(0);
        memset(o, 0, 112);
        o[4] = (uint64_t)sysconf(_SC_PHYS_PAGES) * (uint64_t)sysconf(_SC_PAGESIZE);
        o[5] = o[4] / 4;
        ((uint32_t *)o)[26] = 1;
        return 0;
    }
    case 198: return sys_socket(a[0], a[1], a[2]);
    case 199: return sys_socketpair(a[0], a[1], P(3));
    case 200: case 201: case 202: case 203: case 204: case 205: case 206: case 207: case 210: case 242: return net_call(nr, a);
    case 211: return sys_sendmsg(a[0], P(1), a[2]);
    case 212: return sys_recvmsg(a[0], P(1), a[2]);
    case 240: return hb_kill((int)a[0], (int)a[1], (int)a[2]);       /* rt_tgsigqueueinfo */
    case 208: return sys_sockopt(a[0], a[1], a[2], P(3), NULL, a[4], true);
    case 209: return sys_sockopt(a[0], a[1], a[2], P(3), P(4), 0, false);
    case 214: return sys_brk(a[0]);
    case 215: return sys_munmap(a[0], a[1]);
    case 216: return sys_mremap(a[0], a[1], a[2], a[3], a[4]);
    case 220: return hb_clone(f);
    case 221: {
        int64_t r = hb_execve(P(0), P(1), P(2));
        return r ? r : end_thread();                                 /* and on as the new program */
    }
    case 222: return sys_mmap(a[0], a[1], a[2], a[3], a[4], a[5]);
    case 226: return sys_mprotect(a[0], a[1], a[2]);
    case 227: case 228: case 229: case 230: case 231: case 233: return 0;   /* msync, mlock, munlock, mlockall, munlockall, madvise */
    case 260: return hb_wait4((int)a[0], P(1), (int)a[2]);
    case 261: return sys_prlimit(a[1], P(3));
    case 278: return sys_getrandom(P(0), a[1]);
    case 283: return a[0] ? -L_EINVAL : 0;                           /* membarrier: none on offer */
    default:
        if (hb_note_missing((int)nr)) hb_say("[harbor] system call %d is not supported yet\n", (int)nr);
        return -L_ENOSYS;
    }
}
