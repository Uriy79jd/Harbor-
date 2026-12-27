/*
 * The stand-in kernel's system calls. HarmonyOS programs use Linux's arm64 call numbers and structure layouts; iOS has neither, so
 * each call is answered with its iOS equivalent. A call that is not here yet is named in the program's output and in the report, and
 * fails with ENOSYS, so what to add next is never a guess.
 */
#include "harbor_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#define BRK_SIZE (64u << 20)

/* Linux's numbers, which differ from Apple's from 11 upwards. */
enum { L_EPERM = 1, L_ENOENT = 2, L_EINTR = 4, L_EIO = 5, L_EBADF = 9, L_EAGAIN = 11, L_ENOMEM = 12, L_EACCES = 13, L_EFAULT = 14,
       L_EEXIST = 17, L_EXDEV = 18, L_ENOTDIR = 20, L_EISDIR = 21, L_EINVAL = 22, L_EMFILE = 24, L_ENOTTY = 25, L_EFBIG = 27,
       L_ENOSPC = 28, L_ESPIPE = 29, L_EROFS = 30, L_EPIPE = 32, L_ERANGE = 34, L_ENAMETOOLONG = 36, L_ENOSYS = 38,
       L_ENOTEMPTY = 39, L_ELOOP = 40, L_EDESTADDRREQ = 89, L_EMSGSIZE = 90, L_ENOTSOCK = 88, L_ENOPROTOOPT = 92,
       L_EOPNOTSUPP = 95, L_EAFNOSUPPORT = 97, L_EADDRINUSE = 98, L_EADDRNOTAVAIL = 99, L_ENETDOWN = 100, L_ENETUNREACH = 101,
       L_ECONNABORTED = 103, L_ECONNRESET = 104, L_EISCONN = 106, L_ENOTCONN = 107, L_ETIMEDOUT = 110, L_ECONNREFUSED = 111,
       L_EHOSTUNREACH = 113, L_EALREADY = 114, L_EINPROGRESS = 115 };

static int64_t linux_errno(int e)
{
    switch (e) {
    case EPERM: return -L_EPERM; case ENOENT: return -L_ENOENT; case EINTR: return -L_EINTR; case EBADF: return -L_EBADF;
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
#define RET(expr) ({ int64_t r_ = (int64_t)(expr); r_ == -1 ? linux_errno(errno) : r_; })

void hb_say(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (hb_out && n > 0) hb_out(hb_out_user, 2, line, (size_t)n < sizeof line ? (size_t)n : sizeof line - 1);
}

static bool stopping(void) { return hb_self && hb_self->proc->dying; }
/* Try again when a signal of ours interrupted the call, unless that signal means the program has to stop. */
#define RETRY(expr) ({ int64_t q_; do q_ = (int64_t)(expr); while (q_ == -1 && errno == EINTR && !stopping()); RET(q_); })

/* ---- files ---- */

/* "/data/x" -> "<root>/data/x". ".." is resolved here and stops at the root, so a path cannot name anything outside it. */
static bool host_path(int dirfd, const char *p, char *out, size_t cap)
{
    if (!strcmp(p, "/dev/null") || !strcmp(p, "/dev/zero") || !strcmp(p, "/dev/random") || !strcmp(p, "/dev/urandom"))
        return snprintf(out, cap, "%s", p) < (int)cap;
    (void)dirfd; /* relative paths start at "/": there is no chdir yet, and other directory numbers are refused by the callers */
    size_t base = strlen(hb_root), n = base;
    if (base + 2 > cap) return false;
    memcpy(out, hb_root, base);
    while (*p) {
        while (*p == '/') p++;
        size_t len = strcspn(p, "/");
        if (!len) break;
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            while (n > base && out[--n] != '/') { }
        } else if (!(len == 1 && p[0] == '.')) {
            if (n + 1 + len + 1 > cap) return false;
            out[n++] = '/';
            memcpy(out + n, p, len);
            n += len;
        }
        p += len;
    }
    out[n] = 0;
    return true;
}

static bool dir_ok(uint64_t dirfd, const char *p) { return p && (p[0] == '/' || (int)dirfd == -100); }

/* A number of the program's, as one of ours. Threads of a program share the table, so it is only touched with the lock held. */
static int fd_host(uint64_t fd)
{
    if (fd >= 256) return HB_FD_FREE;
    pthread_mutex_lock(&hb_lock);
    int h = hb_self->proc->fds[fd];
    pthread_mutex_unlock(&hb_lock);
    return h;
}

static int64_t fd_new(int host, bool cloexec, int from)
{
    hb_process *p = hb_self->proc;
    int64_t r = -L_EMFILE;
    pthread_mutex_lock(&hb_lock);
    for (int i = from; i < 256; i++)
        if (p->fds[i] == HB_FD_FREE) { p->fds[i] = host; p->cloexec[i] = cloexec; r = i; break; }
    pthread_mutex_unlock(&hb_lock);
    if (r < 0 && host >= 0) close(host);
    return r;
}

static int64_t fd_close(uint64_t fd)
{
    if (fd >= 256) return -L_EBADF;
    pthread_mutex_lock(&hb_lock);
    int h = hb_self->proc->fds[fd];
    hb_self->proc->fds[fd] = HB_FD_FREE;
    hb_self->proc->cloexec[fd] = 0;
    pthread_mutex_unlock(&hb_lock);
    if (h == HB_FD_FREE) return -L_EBADF;
    return h >= 0 ? RET(close(h)) : 0;
}

static int64_t fd_dup(uint64_t fd, int from, bool cloexec)
{
    int h = fd_host(fd);
    if (h == HB_FD_FREE) return -L_EBADF;
    if (from < 0 || from > 255) return -L_EINVAL;
    if (h >= 0 && (h = fcntl(h, F_DUPFD_CLOEXEC, 3)) < 0) return linux_errno(errno);
    return fd_new(h, cloexec, from);
}

static int64_t sys_dup3(uint64_t from, uint64_t to, uint64_t flags)
{
    int h = fd_host(from);
    if (h == HB_FD_FREE || to >= 256) return -L_EBADF;
    if (from == to) return -L_EINVAL;
    if (h >= 0 && (h = fcntl(h, F_DUPFD_CLOEXEC, 3)) < 0) return linux_errno(errno);
    pthread_mutex_lock(&hb_lock);
    int old = hb_self->proc->fds[to];
    hb_self->proc->fds[to] = h;
    hb_self->proc->cloexec[to] = !!(flags & 02000000);
    pthread_mutex_unlock(&hb_lock);
    if (old >= 0) close(old);
    return (int64_t)to;
}

static int64_t sys_openat(uint64_t dirfd, const char *path, uint64_t lf, uint64_t mode)
{
    char p[2048];
    if (!path) return -L_EFAULT;
    if (!dir_ok(dirfd, path)) return -L_EBADF;
    bool cloexec = lf & 02000000;
    if (!strcmp(path, "/dev/graphics/fb0")) return hb_screen_ready() ? fd_new(HB_FD_SCREEN, cloexec, 0) : -L_ENOMEM;
    if (!host_path((int)dirfd, path, p, sizeof p)) return -L_ENAMETOOLONG;
    int f = (int)(lf & 3) | O_CLOEXEC;
    if (lf & 0100) f |= O_CREAT;
    if (lf & 0200) f |= O_EXCL;
    if (lf & 01000) f |= O_TRUNC;
    if (lf & 02000) f |= O_APPEND;
    if (lf & 04000) f |= O_NONBLOCK;
    if (lf & 040000) f |= O_DIRECTORY;   /* arm64's own values for these two */
    if (lf & 0100000) f |= O_NOFOLLOW;
    int h = open(p, f, (mode_t)(mode & 0777));
    return h < 0 ? linux_errno(errno) : fd_new(h, cloexec, 0);
}

static int64_t sys_pipe2(int32_t *out, uint64_t flags)
{
    int p[2];
    if (pipe(p)) return linux_errno(errno);
    for (int i = 0; i < 2; i++) {
        fcntl(p[i], F_SETFD, FD_CLOEXEC);
        if (flags & 04000) fcntl(p[i], F_SETFL, O_NONBLOCK);
    }
    int64_t a = fd_new(p[0], flags & 02000000, 0), b = a < 0 ? (close(p[1]), a) : fd_new(p[1], flags & 02000000, 0);
    if (b < 0) { if (a >= 0) fd_close((uint64_t)a); return b; }
    out[0] = (int32_t)a;
    out[1] = (int32_t)b;
    return 0;
}

static int64_t sys_fcntl(uint64_t fd, uint64_t cmd, uint64_t arg)
{
    int h = fd_host(fd);
    if (h == HB_FD_FREE) return -L_EBADF;
    switch (cmd) {
    case 0: case 1030: return fd_dup(fd, (int)arg, cmd == 1030);
    case 1: return hb_self->proc->cloexec[fd];
    case 2: hb_self->proc->cloexec[fd] = arg & 1; return 0;
    case 3: {
        if (h < 0) return h == HB_FD_EMPTY ? 0 : 1;
        int f = fcntl(h, F_GETFL);
        return (f & 3) | (f & O_APPEND ? 02000 : 0) | (f & O_NONBLOCK ? 04000 : 0);
    }
    case 4: return h < 0 ? 0 : RET(fcntl(h, F_SETFL, (arg & 02000 ? O_APPEND : 0) | (arg & 04000 ? O_NONBLOCK : 0)));
    default: return -L_EINVAL;
    }
}

static int64_t sys_writev(uint64_t fd, const struct iovec *v, uint64_t n)
{
    int h = fd_host(fd);
    if (h != HB_FD_OUTPUT && h < 0) return -L_EBADF;
    if (n > 1024) return -L_EINVAL;
    if (h != HB_FD_OUTPUT) return RETRY(writev(h, v, (int)n));
    int64_t total = 0;
    for (uint64_t i = 0; i < n; i++) {
        if (hb_out && v[i].iov_len) hb_out(hb_out_user, 1, v[i].iov_base, v[i].iov_len);
        total += (int64_t)v[i].iov_len;
    }
    return total;
}

static int64_t sys_readv(uint64_t fd, const struct iovec *v, uint64_t n)
{
    int h = fd_host(fd);
    if (h == HB_FD_EMPTY) return 0;
    if (h < 0) return -L_EBADF;
    if (n > 1024) return -L_EINVAL;
    return RETRY(readv(h, v, (int)n));
}

struct l_stat {
    uint64_t dev, ino; uint32_t mode, nlink, uid, gid; uint64_t rdev, pad1; int64_t size; int32_t blksize, pad2; int64_t blocks;
    int64_t atime, atime_ns, mtime, mtime_ns, ctime, ctime_ns; uint32_t unused[2];
};
_Static_assert(sizeof(struct l_stat) == 128, "Linux arm64 struct stat");

static int64_t put_stat(int r, const struct stat *s, struct l_stat *o)
{
    if (r) return linux_errno(errno);
#ifdef __APPLE__
#define TS(w) s->st_##w##timespec
#else
#define TS(w) s->st_##w##tim
#endif
    *o = (struct l_stat){ .dev = (uint64_t)s->st_dev, .ino = s->st_ino, .mode = s->st_mode, .nlink = (uint32_t)s->st_nlink,
        .size = s->st_size, .blksize = 4096, .blocks = s->st_blocks, .atime = TS(a).tv_sec, .atime_ns = TS(a).tv_nsec,
        .mtime = TS(m).tv_sec, .mtime_ns = TS(m).tv_nsec, .ctime = TS(c).tv_sec, .ctime_ns = TS(c).tv_nsec };
    return 0;
}

static int64_t sys_fstat(uint64_t fd, struct l_stat *o)
{
    int h = fd_host(fd);
    struct stat s;
    if (h == HB_FD_FREE) return -L_EBADF;
    if (h < 0) { *o = (struct l_stat){ .mode = 0020620, .nlink = 1, .blksize = 1024 }; return 0; }
    return put_stat(fstat(h, &s), &s, o);
}

static int64_t sys_fstatat(uint64_t dirfd, const char *path, struct l_stat *o, uint64_t flags)
{
    char p[2048];
    struct stat s;
    if (!path) return -L_EFAULT;
    if (flags & 0x1000 && !path[0]) return sys_fstat(dirfd, o);
    if (!path[0]) return -L_ENOENT;
    if (!dir_ok(dirfd, path)) return -L_EBADF;
    if (!host_path((int)dirfd, path, p, sizeof p)) return -L_ENAMETOOLONG;
    return put_stat(flags & 0x100 ? lstat(p, &s) : stat(p, &s), &s, o);
}

static int64_t path_call(uint64_t dirfd, const char *path, uint64_t nr, uint64_t arg)
{
    char p[2048];
    if (!path) return -L_EFAULT;
    if (!path[0]) return -L_ENOENT;
    if (!dir_ok(dirfd, path)) return -L_EBADF;
    if (!host_path((int)dirfd, path, p, sizeof p)) return -L_ENAMETOOLONG;
    if (nr == 34) return RET(mkdir(p, (mode_t)(arg & 0777)));
    if (nr == 35) return RET(arg & 0x200 ? rmdir(p) : unlink(p));
    return RET(access(p, (int)(arg & 7)));
}

/* ---- memory ---- */

static int64_t sys_mmap(uint64_t addr, uint64_t len, uint64_t prot, uint64_t flags, uint64_t fd, uint64_t off)
{
    if (!len) return -L_EINVAL;
    if (len > (1ull << 40)) return -L_ENOMEM;
    if (prot & 4) { hb_say("[harbor] refused memory that is both new and executable\n"); return -L_EACCES; }
    bool file = !(flags & 0x20), fixed = flags & 0x10;
    int h = file ? fd_host(fd) : -1;
    if (file && h == HB_FD_SCREEN) {
        if (fixed || off || len > 2ull * HB_SCREEN_W * HB_SCREEN_H * 4 + HB_PAGE) return -L_EINVAL;
        return (int64_t)(uintptr_t)hb_screen;
    }
    if (file && h < 0) return -L_EBADF;
    if (file && (flags & 3) == 1 && prot & 2) return -L_EINVAL;      /* writable shared file mappings: not yet */
    len = (len + HB_PAGE - 1) & ~(HB_PAGE - 1);
    hb_memory *m = hb_self->proc->mem;
    int hp = (prot & 1 ? PROT_READ : 0) | (prot & 2 ? PROT_READ | PROT_WRITE : 0);
    pthread_mutex_lock(&hb_lock);
    if (fixed && (addr & (HB_PAGE - 1) || !hb_region_owned(m, addr, len))) { pthread_mutex_unlock(&hb_lock); return -L_EINVAL; }
    int first = file ? PROT_READ | PROT_WRITE : hp;
    void *p = fixed ? mmap((void *)(uintptr_t)addr, len, first, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) : hb_map_new(len, first);
    int e = errno;
    if (p != MAP_FAILED && !fixed) hb_region_add(m, (uint64_t)(uintptr_t)p, len);
    pthread_mutex_unlock(&hb_lock);
    if (p == MAP_FAILED) return linux_errno(e);
    if (file) {
        for (uint64_t got = 0; got < len;) {
            ssize_t n = pread(h, (char *)p + got, len - got, (off_t)(off + got));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            got += (uint64_t)n;
        }
        if (mprotect(p, len, hp)) return linux_errno(errno);
    }
    return (int64_t)(uintptr_t)p;
}

static int64_t sys_munmap(uint64_t at, uint64_t len)
{
    if (at & (HB_PAGE - 1) || !len) return -L_EINVAL;
    len = (len + HB_PAGE - 1) & ~(HB_PAGE - 1);
    uint64_t sp = hb_self->start.sp;    /* set by hb_dispatch to where the program's stack is now */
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
    if (prot & 4) return -L_EACCES;
    if (at & (HB_PAGE - 1)) return -L_EINVAL;
    hb_memory *m = hb_self->proc->mem;
    len = (len + HB_PAGE - 1) & ~(HB_PAGE - 1);
    pthread_mutex_lock(&hb_lock);
    bool own = hb_region_owned(m, at, len) || (at >= (uint64_t)(uintptr_t)m->image && at + len <= (uint64_t)(uintptr_t)m->image + m->program->span);
    pthread_mutex_unlock(&hb_lock);
    if (!own) return -L_ENOMEM;
    return RET(mprotect((void *)(uintptr_t)at, len, prot & 2 ? PROT_READ | PROT_WRITE : prot & 1 ? PROT_READ : PROT_NONE));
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

void hb_futex_wake_all_of(hb_process *p)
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
    while (!w.woken && !w.proc->dying) {
        int e = timeout ? pthread_cond_timedwait(&w.cond, &hb_lock, &until) : pthread_cond_wait(&w.cond, &hb_lock);
        if (e == ETIMEDOUT && !w.woken) { r = -L_ETIMEDOUT; break; }
    }
    for (waiter **q = &waiters; *q; q = &(*q)->next)
        if (*q == &w) { *q = w.next; break; }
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

static int64_t sys_socket(uint64_t domain, uint64_t type, uint64_t proto)
{
    int d = domain == 2 ? AF_INET : domain == 10 ? AF_INET6 : -1, t = (int)(type & 15);
    if (d < 0) return -L_EAFNOSUPPORT;
    if (t != 1 && t != 2) return -L_EINVAL;
    int h = socket(d, t, (int)proto);
    if (h < 0) return linux_errno(errno);
    fcntl(h, F_SETFD, FD_CLOEXEC);
    if (type & 04000) fcntl(h, F_SETFL, O_NONBLOCK);
    return fd_new(h, type & 02000000, 0);
}

static int64_t sys_sockopt(uint64_t fd, uint64_t level, uint64_t name, void *val, uint32_t *len, uint64_t set_len, bool set)
{
    int h = fd_host(fd), l = level == 1 ? SOL_SOCKET : level == 6 ? IPPROTO_TCP : -1, n = -1;
    if (h < 0) return -L_EBADF;
    if (l == SOL_SOCKET)
        switch (name) {
        case 2: n = SO_REUSEADDR; break; case 4: n = SO_ERROR; break; case 7: n = SO_SNDBUF; break; case 8: n = SO_RCVBUF; break;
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

static int64_t net_call(uint64_t nr, const uint64_t *a)
{
#define P(i) ((void *)(uintptr_t)a[i])
    struct sockaddr_storage s;
    socklen_t n = sizeof s;
    int h = fd_host(a[0]);
    if (h < 0) return -L_EBADF;
    int64_t r;
    switch (nr) {
    case 200: return (n = addr_in(P(1), a[2], &s)) ? RET(bind(h, (struct sockaddr *)&s, n)) : -L_EAFNOSUPPORT;
    case 201: return RET(listen(h, (int)a[1]));
    case 202: case 242:
        r = RETRY(accept(h, (struct sockaddr *)&s, &n));
        if (r < 0) return r;
        fcntl((int)r, F_SETFD, FD_CLOEXEC);
        fcntl((int)r, F_SETFL, nr == 242 && a[3] & 04000 ? O_NONBLOCK : 0);
        addr_out(&s, n, P(1), P(2));
        return fd_new((int)r, nr == 242 && a[3] & 02000000, 0);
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
    case 204: r = RET(getsockname(h, (struct sockaddr *)&s, &n)); if (!r) addr_out(&s, n, P(1), P(2)); return r;
    case 205: r = RET(getpeername(h, (struct sockaddr *)&s, &n)); if (!r) addr_out(&s, n, P(1), P(2)); return r;
    case 206:
        n = a[4] ? addr_in(P(4), a[5], &s) : 0;
        if (a[4] && !n) return -L_EAFNOSUPPORT;
        return RETRY(sendto(h, P(1), a[2], msg_flags(a[3]), n ? (struct sockaddr *)&s : NULL, n));
    case 207:
        r = RETRY(recvfrom(h, P(1), a[2], msg_flags(a[3]), (struct sockaddr *)&s, &n));
        if (r >= 0 && a[4] && n) addr_out(&s, n, P(4), P(5));
        return r;
    case 210: return RET(shutdown(h, (int)a[1]));
    }
    return -L_ENOSYS;
}

static int64_t sys_ppoll(struct pollfd *g, uint64_t n, const struct timespec *t)
{
    struct pollfd p[256];                                       /* struct pollfd and the common event bits are the same on both */
    if (n > 256) return -L_EINVAL;
    int ms = t ? (t->tv_sec > 1000000 ? 1000000000 : (int)(t->tv_sec * 1000 + (t->tv_nsec + 999999) / 1000000)) : -1, ready = 0;
    for (uint64_t i = 0; i < n; i++) {
        int h = g[i].fd < 0 ? -1 : fd_host((uint64_t)g[i].fd);
        p[i] = (struct pollfd){ h >= 0 ? h : -1, g[i].events & 0x1f, 0 };
        g[i].revents = 0;
        if (g[i].fd >= 0 && h < 0) { g[i].revents = h == HB_FD_FREE ? 0x20 : g[i].events & (h == HB_FD_OUTPUT ? 4 : 1); ready += !!g[i].revents; }
    }
    int64_t r = poll(p, (nfds_t)n, ready ? 0 : ms);
    if (r < 0) return linux_errno(errno);
    for (uint64_t i = 0; i < n; i++) if (p[i].fd >= 0) g[i].revents = p[i].revents & 0x3f;
    return r + ready;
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

void hb_screen_show(int which) { shown = ((shown >> 1) + 1) << 1 | (uint64_t)(which & 1); }

bool hb_copy_frame(void *rgba, uint64_t *seen)
{
    uint64_t s = shown;
    if (!hb_screen || !s || s == *seen) return false;
    memcpy(rgba, hb_screen + (s & 1) * HB_SCREEN_W * HB_SCREEN_H, HB_SCREEN_W * HB_SCREEN_H * 4);
    *seen = s;
    return true;
}

static int64_t screen_ioctl(uint64_t cmd, void *arg)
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
        if (stopping()) { if (left && !(flags & 1)) *left = rem; return -L_EINTR; }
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

/* The calling thread or the whole program is over. */
static int64_t end_thread(void) { hb_port_leave(hb_self); return 0; }

int64_t hb_dispatch(hb_frame *f)
{
    const uint64_t nr = f->x[8], *a = f->x;
    struct iovec one = { P(1), a[2] };
    hb_process *me = hb_self->proc;
    hb_self->start.sp = (uint64_t)(uintptr_t)(f + 1);
    switch (nr) {
    case 17:                                                         /* getcwd */
        if (a[1] < 2) return -L_ERANGE;
        memcpy(P(0), "/", 2);
        return 2;
    case 23: return fd_dup(a[0], 0, false);
    case 24: return sys_dup3(a[0], a[1], a[2]);
    case 25: return sys_fcntl(a[0], a[1], a[2]);
    case 29: {                                                       /* ioctl */
        int h = fd_host(a[0]);
        return h == HB_FD_FREE ? -L_EBADF : h == HB_FD_SCREEN ? screen_ioctl(a[1], P(2)) : -L_ENOTTY;
    }
    case 34: case 35: case 48: return path_call(a[0], P(1), nr, a[2]);    /* mkdirat, unlinkat, faccessat */
    case 56: return sys_openat(a[0], P(1), a[2], a[3]);
    case 57: return fd_close(a[0]);
    case 59: return sys_pipe2(P(0), a[1]);
    case 62: {                                                       /* lseek */
        int h = fd_host(a[0]);
        if (h < 0) return h == HB_FD_FREE ? -L_EBADF : -L_ESPIPE;
        return a[2] > 2 ? -L_EINVAL : RET(lseek(h, (off_t)a[1], (int)a[2]));
    }
    case 63: return sys_readv(a[0], &one, 1);
    case 64: return sys_writev(a[0], &one, 1);
    case 65: return sys_readv(a[0], P(1), a[2]);
    case 66: return sys_writev(a[0], P(1), a[2]);
    case 73: return sys_ppoll(P(0), a[1], P(2));
    case 79: return sys_fstatat(a[0], P(1), P(2), a[3]);
    case 80: return sys_fstat(a[0], P(1));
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
    case 123: {                                                      /* sched_getaffinity */
        long n = sysconf(_SC_NPROCESSORS_ONLN);
        uint64_t mask = n >= 64 ? ~0ull : (1ull << (n < 1 ? 1 : n)) - 1;
        if (a[1] < 8) return -L_EINVAL;
        memcpy(P(2), &mask, 8);
        return 8;
    }
    case 124: sched_yield(); return 0;
    case 129: return hb_kill((int)a[0], (int)a[1]);
    case 130: case 131: {                                            /* tkill, tgkill: abort() and raise() */
        int tid = (int)a[nr == 131], sig = (int)a[nr == 131 ? 2 : 1];
        if (!sig || sig == 17 || sig == 18 || sig == 23 || sig == 28) return 0;
        if (tid != hb_self->tid) return hb_kill(me->pid, sig);
        hb_crash(sig);
        return end_thread();
    }
    case 132:                                                        /* sigaltstack: accepted, as handlers are not called yet */
        if (P(1)) { memset(P(1), 0, 24); ((int32_t *)P(1))[2] = 2; }
        return 0;
    case 134:                                                        /* rt_sigaction: accepted; handlers are not called yet */
        if (P(2)) memset(P(2), 0, 32);
        return 0;
    case 135:                                                        /* rt_sigprocmask */
        if (P(2)) memset(P(2), 0, 8);
        return 0;
    case 160: return sys_uname(P(0));
    case 167: return 0;                                              /* prctl: thread and memory names */
    case 169: {                                                      /* gettimeofday */
        struct timespec t;
        int64_t r = sys_clock(0, &t, false);
        if (!r && P(0)) { ((int64_t *)P(0))[0] = t.tv_sec; ((int64_t *)P(0))[1] = t.tv_nsec / 1000; }
        return r;
    }
    case 172: return me->pid;
    case 173: return me->ppid;
    case 174: case 175: case 176: case 177: return 1000;             /* user and group */
    case 178: return hb_self->tid;
    case 198: return sys_socket(a[0], a[1], a[2]);
    case 200: case 201: case 202: case 203: case 204: case 205: case 206: case 207: case 210: case 242: return net_call(nr, a);
    case 208: return sys_sockopt(a[0], a[1], a[2], P(3), NULL, a[4], true);
    case 209: return sys_sockopt(a[0], a[1], a[2], P(3), P(4), 0, false);
    case 214: return sys_brk(a[0]);
    case 215: return sys_munmap(a[0], a[1]);
    case 220: return hb_clone(f);
    case 221: {
        int64_t r = hb_execve(P(0), P(1), P(2));
        return r ? r : end_thread();                                 /* and on as the new program */
    }
    case 222: return sys_mmap(a[0], a[1], a[2], a[3], a[4], a[5]);
    case 226: return sys_mprotect(a[0], a[1], a[2]);
    case 233: return 0;                                              /* madvise */
    case 260: return hb_wait4((int)a[0], P(1), (int)a[2]);
    case 278: return sys_getrandom(P(0), a[1]);
    case 283: return a[0] ? -L_EINVAL : 0;                           /* membarrier: none on offer */
    default:
        if (hb_note_missing((int)nr)) hb_say("[harbor] system call %d is not supported yet\n", (int)nr);
        return -L_ENOSYS;
    }
}
