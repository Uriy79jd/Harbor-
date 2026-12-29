/* Open files: the table each process has of them, and the calls that work on any kind. */
#include "kernel.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

int64_t k_errno(int e) {
#ifdef __APPLE__
    static const struct { int a, l; } t[] = {
        { EDEADLK, 35 }, { EAGAIN, L_EAGAIN }, { EINPROGRESS, L_EINPROGRESS }, { EALREADY, L_EALREADY }, { ENOTSOCK, L_ENOTSOCK }, { EDESTADDRREQ, L_EDESTADDRREQ }, { EMSGSIZE, L_EMSGSIZE },
        { EPROTOTYPE, L_EPROTOTYPE }, { ENOPROTOOPT, L_ENOPROTOOPT }, { EPROTONOSUPPORT, L_EPROTONOSUPPORT }, { ENOTSUP, L_EOPNOTSUPP }, { EOPNOTSUPP, L_EOPNOTSUPP }, { EPFNOSUPPORT, 96 }, { EAFNOSUPPORT, L_EAFNOSUPPORT },
        { EADDRINUSE, L_EADDRINUSE }, { EADDRNOTAVAIL, L_EADDRNOTAVAIL }, { ENETDOWN, L_ENETDOWN }, { ENETUNREACH, L_ENETUNREACH }, { ENETRESET, 102 }, { ECONNABORTED, L_ECONNABORTED }, { ECONNRESET, L_ECONNRESET },
        { ENOBUFS, L_ENOBUFS }, { EISCONN, L_EISCONN }, { ENOTCONN, L_ENOTCONN }, { ETIMEDOUT, L_ETIMEDOUT }, { ECONNREFUSED, L_ECONNREFUSED }, { ELOOP, L_ELOOP }, { ENAMETOOLONG, L_ENAMETOOLONG },
        { EHOSTDOWN, 112 }, { EHOSTUNREACH, L_EHOSTUNREACH }, { ENOTEMPTY, L_ENOTEMPTY }, { EDQUOT, 122 }, { ESTALE, 116 }, { ENOLCK, 37 }, { ENOSYS, L_ENOSYS }, { EOVERFLOW, L_EOVERFLOW }, { ECANCELED, 125 }, { EILSEQ, 84 },
        { ENOATTR, L_ENODATA } };
    for (size_t i = 0; i < LEN(t); i++) if (t[i].a == e) return -t[i].l;
    return e < 35 ? -e : -L_EIO;
#else
    return -e;
#endif
}

k_file *k_file_new(const k_ops *ops, void *p, uint32_t flags) {
    k_file *f = calloc(1, sizeof *f);
    k_lock l = K_LOCK_INIT; f->l = l;
    f->ops = ops, f->p = p, f->flags = flags & ~(uint32_t)O_L_CLOEXEC, f->refs = 1, f->host = -1;
    return f;
}
k_file *k_hold(k_file *f) { atomic_fetch_add(&f->refs, 1); return f; }
void k_put(k_file *f) {
    if (atomic_fetch_sub(&f->refs, 1) != 1) return;
    if (f->items) k_forget_items(f);
    if (f->locks) k_locks_drop(f, NULL);
    if (f->ops->close) f->ops->close(f);
    free(f->path), free(f);
}
bool k_blocking(const k_file *f) { return !(f->flags & O_L_NONBLOCK); }

k_file *k_fd(int64_t fd) {
    k_process *p = PROC; k_file *f = NULL;
    lock(&p->files_l);
    if ((uint64_t)fd < (uint64_t)p->nfd && p->fd[fd]) f = k_hold(p->fd[fd]);
    unlock(&p->files_l);
    return f;
}
static bool grow(k_process *p, int fd) {
    if (fd >= FDS) return false;
    if (fd < p->nfd) return true;
    int n = p->nfd;
    while (n <= fd) n *= 2;
    p->fd = realloc(p->fd, sizeof *p->fd * (size_t)n), p->cloexec = realloc(p->cloexec, (size_t)n);
    memset(p->fd + p->nfd, 0, sizeof *p->fd * (size_t)(n - p->nfd)), memset(p->cloexec + p->nfd, 0, (size_t)(n - p->nfd));
    p->nfd = n;
    return true;
}
int64_t k_fd_in(k_process *p, k_file *f, bool cloexec, int from) {
    lock(&p->files_l);
    int i = from;
    while (i < p->nfd && p->fd[i]) i++;
    bool ok = grow(p, i);
    if (ok) p->fd[i] = f, p->cloexec[i] = cloexec;
    unlock(&p->files_l);
    if (!ok) { k_put(f); return -L_EMFILE; }
    return i;
}
int64_t k_fd_new(k_file *f, bool cloexec, int from) { return k_fd_in(PROC, f, cloexec, from); }

static int64_t close_fd(int64_t fd) {
    k_process *p = PROC; k_file *f = NULL;
    lock(&p->files_l);
    if ((uint64_t)fd < (uint64_t)p->nfd) f = p->fd[fd], p->fd[fd] = NULL, p->cloexec[fd] = 0;
    unlock(&p->files_l);
    if (!f) return -L_EBADF;
    if (p->locks) k_locks_drop(p, f);
    k_put(f);
    return 0;
}

/* A file with a fixed text. */
static int64_t text_read(k_file *f, void *to, uint64_t n, int64_t at) {
    uint64_t from = (uint64_t)(at < 0 ? f->pos : at);
    if (from >= f->size) return 0;
    n = MIN(n, f->size - from);
    memcpy(to, (char *)f->p + from, n);
    if (at < 0) f->pos += (int64_t)n;
    return (int64_t)n;
}
static int64_t text_write(k_file *f, const void *p, uint64_t n, int64_t at) { return (int64_t)n; }
static int64_t text_seek(k_file *f, int64_t off, int how) { int64_t p = off + (how == 1 ? f->pos : how == 2 ? (int64_t)f->size : 0); return p < 0 ? -L_EINVAL : (f->pos = p); }
static void text_stat(k_file *f, struct l_stat *s) { s->mode = 0100444, s->dev = 4; }
static void text_close(k_file *f) { free(f->p); }
const k_ops k_text_ops = { .name = "text", .read = text_read, .write = text_write, .seek = text_seek, .stat = text_stat, .close = text_close };
void k_text_file(char *text, size_t n, k_file **out) { *out = k_file_new(&k_text_ops, text, 0); (*out)->size = n; }

static int64_t vectored(k_file *f, const struct iovec *v, uint64_t n, int64_t at, bool in) {
    if (n > 1024) return -L_EINVAL;
    if (!(in ? (void *)f->ops->read : (void *)f->ops->write)) return in ? -L_EINVAL : -L_EBADF;
    uint64_t total = 0; int some = 0; const struct iovec *only = NULL;
    for (uint64_t i = 0; i < n; i++) if (v[i].iov_len) total += v[i].iov_len, some++, only = &v[i];
    if (some <= 1) return in ? f->ops->read(f, only ? only->iov_base : NULL, total, at) : f->ops->write(f, only ? only->iov_base : "", total, at);
    /* Through one buffer, so that it is one message for whoever reads it. */
    char small[4096], *b = total <= sizeof small ? small : malloc(total), *s = b;
    int64_t r;
    if (in) {
        r = f->ops->read(f, b, total, at);
        uint64_t left = r > 0 ? (uint64_t)r : 0;
        for (uint64_t i = 0; i < n && left; i++) { uint64_t k = MIN(left, v[i].iov_len); if (!k_copy(v[i].iov_base, s, k)) { r = -L_EFAULT; break; } s += k, left -= k; }
    } else {
        r = 0;
        for (uint64_t i = 0; i < n && !r; i++) { if (!k_copy(s, v[i].iov_base, v[i].iov_len)) r = -L_EFAULT; s += v[i].iov_len; }
        if (!r) r = f->ops->write(f, b, total, at);
    }
    if (b != small) free(b);
    return r;
}

static int64_t copy_file(k_file *in, uint64_t in_at, k_file *out, uint64_t out_at, uint64_t n) {
    if (!in->ops->read || !out->ops->write) return -L_EINVAL;
    int64_t i = in_at ? *(int64_t *)in_at : -1, o = out_at ? *(int64_t *)out_at : -1;
    char *b = malloc(65536); uint64_t done = 0; int64_t r = 0;
    while (done < n) {
        r = in->ops->read(in, b, MIN(n - done, 65536), i);
        if (r <= 0) break;
        int64_t got = r, w = 0;
        while (w < got && (r = out->ops->write(out, b + w, (uint64_t)(got - w), o)) > 0) { w += r; if (o >= 0) o += r; }
        if (i >= 0) i += w;
        else if (w < got && in->ops->seek) in->ops->seek(in, w - got, 1);
        done += (uint64_t)w;
        if (w < got) break;
    }
    free(b);
    if (in_at) *(int64_t *)in_at = i;
    if (out_at) *(int64_t *)out_at = o;
    return done ? (int64_t)done : r;
}

uint32_t *k_shm_seals(k_file *f);

static int64_t fcntl_call(int64_t fd, uint64_t cmd, uint64_t arg) {
    k_process *p = PROC;
    k_file *f = k_fd(fd);
    if (!f) return -L_EBADF;
    int64_t r = 0;
    switch (cmd) {
    case 0: case 1030: return arg >= FDS ? (k_put(f), -L_EINVAL) : k_fd_new(f, cmd == 1030, (int)arg);
    case 1: r = p->cloexec[fd]; break;
    case 2: p->cloexec[fd] = arg & 1; break;
    case 3: r = f->flags; break;
    case 4: f->flags = (f->flags & ~(uint32_t)(O_L_NONBLOCK | O_L_APPEND | 020000 | 040000 * 0)) | (arg & (O_L_NONBLOCK | O_L_APPEND | 020000)); break;
    case 5: case 6: case 7: case 36: case 37: case 38: r = k_lock_part(f, (int)cmd, arg); break;
    case 8: case 10: case 1024: case 1026: break;
    case 9: case 11: r = 0; break;
    case 1025: r = 2; break;
    case 1031: r = 65536; break;            /* the size of a pipe */
    case 1032: r = (int64_t)arg; break;
    case 1033: if (f->ops == &k_shm_ops) { if (*k_shm_seals(f) & 1) r = -L_EPERM; else *k_shm_seals(f) |= (uint32_t)arg; } else r = -L_EINVAL; break;
    case 1034: r = f->ops == &k_shm_ops ? *k_shm_seals(f) : -L_EINVAL; break;
    default: k_missing("fcntl", cmd, 0); r = -L_EINVAL;
    }
    k_put(f);
    return r;
}

int64_t k_file_call(uint64_t nr, const uint64_t *a, bool *mine) {
    k_file *f, *g; int64_t r; k_process *p = PROC;
    *mine = true;
    switch (nr) {
    case 57: return close_fd((int)a[0]);
    case 23: f = k_fd((int)a[0]); return f ? k_fd_new(f, false, 0) : -L_EBADF;
    case 24: {
        if (a[0] == a[1]) return -L_EINVAL;
        if (!(f = k_fd((int)a[0]))) return -L_EBADF;
        lock(&p->files_l);
        bool ok = a[1] < FDS && grow(p, (int)a[1]);
        g = NULL;
        if (ok) g = p->fd[a[1]], p->fd[a[1]] = f, p->cloexec[a[1]] = (a[2] & O_L_CLOEXEC) != 0;
        unlock(&p->files_l);
        if (g && p->locks) k_locks_drop(p, g);
        if (g) k_put(g);
        if (!ok) { k_put(f); return -L_EBADF; }
        return (int64_t)a[1];
    }
    case 436:                               /* close_range */
        for (uint64_t i = a[0]; i <= a[1] && i < (uint64_t)p->nfd; i++) if (a[2] & 4) p->cloexec[i] = 1; else close_fd((int64_t)i);
        return 0;
    case 25: return fcntl_call((int)a[0], a[1], a[2]);
    }
    if (nr != 29 && nr != 32 && nr != 46 && nr != 47 && !(nr >= 62 && nr <= 71) && !(nr >= 81 && nr <= 84) && nr != 213 && nr != 223 && nr != 285 && nr != 286 && nr != 287 && nr != 76) { *mine = false; return 0; }
    if (!(f = k_fd((int)a[0]))) return -L_EBADF;
    const k_ops *o = f->ops;
    switch (nr) {
    case 63: r = o->read ? o->read(f, (void *)a[1], a[2], -1) : -L_EINVAL; break;
    case 64: r = o->write ? (f->flags & 3) || o != &k_host_ops ? o->write(f, (void *)a[1], a[2], -1) : -L_EBADF : -L_EINVAL; break;
    case 65: r = vectored(f, (void *)a[1], a[2], -1, true); break;
    case 66: r = vectored(f, (void *)a[1], a[2], -1, false); break;
    case 67: r = !o->read ? -L_EINVAL : !o->seek ? -L_ESPIPE : o->read(f, (void *)a[1], a[2], (int64_t)a[3]); break;
    case 68: r = !o->write ? -L_EINVAL : !o->seek ? -L_ESPIPE : o->write(f, (void *)a[1], a[2], (int64_t)a[3]); break;
    case 69: case 286: r = vectored(f, (void *)a[1], a[2], (int64_t)a[3], true); break;
    case 70: case 287: r = vectored(f, (void *)a[1], a[2], (int64_t)a[3], false); break;
    case 62: r = o->seek ? o->seek(f, (int64_t)a[1], (int)a[2]) : -L_ESPIPE; break;
    case 29:                                /* ioctl */
        if (a[1] == 0x5421) { if (*(int *)a[2]) f->flags |= O_L_NONBLOCK; else f->flags &= ~(uint32_t)O_L_NONBLOCK; r = 0; }
        else if (a[1] == 0x5450 || a[1] == 0x5451) { p->cloexec[a[0]] = a[1] == 0x5451; r = 0; }
        else if (a[1] == 0x541B && f->host >= 0 && o == &k_host_ops) { *(int *)a[2] = (int)(lseek(f->host, 0, SEEK_END) - lseek(f->host, 0, SEEK_CUR)); r = 0; }
        else r = o->ioctl ? o->ioctl(f, a[1], a[2]) : -L_ENOTTY;
        break;
    case 32: r = k_lock_whole(f, a[1]); break;
    case 46: r = o == &k_shm_ops ? k_shm_resize(f, a[1]) : f->host < 0 ? -L_EINVAL : ftruncate(f->host, (off_t)a[1]) ? k_errno(errno) : 0; break;
    case 47:                                /* fallocate */
        r = 0;
        if (o == &k_shm_ops) { if (!(a[1] & 1) && a[2] + a[3] > f->size) r = k_shm_resize(f, a[2] + a[3]); }
        else if (f->host < 0) r = -L_ESPIPE;
        else if (a[1] & ~1ull) r = -L_EOPNOTSUPP;
        else if (!(a[1] & 1)) { off_t end = lseek(f->host, 0, SEEK_END); if ((uint64_t)end < a[2] + a[3] && ftruncate(f->host, (off_t)(a[2] + a[3]))) r = k_errno(errno); if (r == 0 && f->pos) lseek(f->host, f->pos, SEEK_SET); }
        break;
    case 71: case 285: case 76:             /* sendfile, copy_file_range, splice */
        if (!(g = k_fd((int)a[nr == 71 ? 1 : 2]))) { r = -L_EBADF; break; }
        r = nr == 71 ? copy_file(g, a[2], f, 0, a[3]) : copy_file(f, a[1], g, a[3], a[4]);
        k_put(g);
        break;
    default: r = 0;                         /* syncing, advice: nothing waits in memory longer than iOS lets it */
    }
    k_put(f);
    return r;
}
