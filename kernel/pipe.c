/* Pipes and local sockets. Both are a queue of messages in our memory: a write puts one in, a read takes it out, and nothing of it goes
 * through iOS. Open files and the sender's identity travel with a message. */
#include "kernel.h"
#include <stdio.h>
#include <time.h>

typedef struct message { struct message *next; size_t n, at, room; k_file **file; int nfile; int32_t cred[3]; char *from; int from_n; uint64_t token[2]; char data[]; } message;
typedef struct sock sock;
struct sock {
    _Atomic int refs;
    k_lock l;
    k_queue q;                              /* anything changed: something to read, room to write, someone to accept, an end */
    message *first, *last; size_t bytes, most; int count;
    sock *peer;                             /* whose queue our writes go into */
    int type;                               /* 1 stream, 2 datagram, 5 packets in order; 0 a pipe */
    bool gone, no_more, deaf, bound, listening, connected, wants_cred, wants_time;
    int backlog, nwaiting; sock *waiting, *next_waiting;
    int32_t cred[3], peer_cred[3];
    char name[112], peer_name[112]; int name_n, peer_name_n; char *key;
    uint64_t in_wait, out_wait;             /* SO_RCVTIMEO, SO_SNDTIMEO */
    int domain, proto;
    int readers, writers;                   /* a pipe with a name */
    sock *next_bound;
};
static k_lock bound_l = K_LOCK_INIT; static sock *bound;
extern const k_ops k_sock_ops;
static const k_ops pipe_ops;
#define SOCK(f) ((sock *)(f)->p)

static sock *new_sock(int type) {
    sock *s = calloc(1, sizeof *s);
    k_lock l = K_LOCK_INIT; s->l = l;
    s->refs = 1; s->type = type, s->most = type ? 212992 : 65536;
    k_queue_init(&s->q);
    k_process *p = PROC;
    s->cred[0] = p->pid, s->cred[1] = (int32_t)p->euid, s->cred[2] = (int32_t)p->egid;
    s->domain = 1;
    return s;
}
static void free_message(message *m) { for (int i = 0; i < m->nfile; i++) k_put(m->file[i]); free(m->file), free(m->from), free(m); }
static void unref(sock *s) {
    if (!s || atomic_fetch_sub(&s->refs, 1) != 1) return;
    for (message *m = s->first, *n; m; m = n) n = m->next, free_message(m);
    unref(s->peer);
    free(s->key), free(s);
}
static sock *hold(sock *s) { if (s) atomic_fetch_add(&s->refs, 1); return s; }
static sock *peer_of(sock *s) { lock(&s->l); sock *p = hold(s->peer); unlock(&s->l); return p; }
static bool packets(const sock *s) { return s->type == 2 || s->type == 5; }

/* ---- the queue ---- */
static bool room(sock *to, size_t n) { return to->type == 2 ? to->count < 1024 && to->bytes < to->most * 4 : to->bytes == 0 || to->bytes + (packets(to) ? n : 0) < to->most; }

/* Takes m over when it worked. -L_EAGAIN if it is full. */
static int64_t push(sock *to, message *m) {
    lock(&to->l);
    int64_t r = to->gone || to->deaf ? -L_EPIPE : room(to, m->n) ? (int64_t)m->n : -L_EAGAIN;
    if (r >= 0) {
        message *z = to->last;
        if (!packets(to) && z && !m->nfile && !z->nfile && z->room - z->n >= m->n && !memcmp(z->cred, m->cred, sizeof m->cred)) { memcpy(z->data + z->n, m->data, m->n), z->n += m->n, to->bytes += m->n; free_message(m); }
        else { m->next = NULL; if (z) z->next = m; else to->first = m; to->last = m, to->bytes += m->n, to->count++; }
    }
    unlock(&to->l);
    if (r >= 0) k_wake(&to->q);
    return r;
}

static int64_t broken_pipe(bool quiet) {
    if (!quiet) { int64_t i[4] = { 0 }; lock(&k_tasks); k_signal_thread(k_self(), 13, i); unlock(&k_tasks); }
    return -L_EPIPE;
}

/* For looking for faults: what programs tell the log service. */
static void show_log(const char *d, size_t n) {
    uint16_t kind; int32_t id[2]; memcpy(&kind, d + 2, 2), memcpy(id, d + 20, 8);
    size_t tag = kind >> 10;
    if (28 + tag <= n) k_say("log %c %d/%d %.*s: %.*s", "???DIWEF"[kind >> 7 & 7], id[0], id[1], (int)tag, d + 28, (int)(n - 28 - tag), d + 28 + tag);
}

static int64_t send(k_file *f, sock *s, sock *to, const struct iovec *v, uint64_t nv, k_file **files, int nfile, const int32_t *cred, bool wait, bool quiet) {
    size_t total = 0, done = 0;
    for (uint64_t i = 0; i < nv; i++) total += v[i].iov_len;
    if (packets(to) && total > to->most) { for (int i = 0; i < nfile; i++) k_put(files[i]); free(files); return -L_EMSGSIZE; }
    uint64_t vi = 0, vat = 0, deadline = s->out_wait ? k_now() + s->out_wait : 0;
    k_process *p = PROC; k_thread *t = k_self();
    int64_t r = 0;
    if (s->no_more) r = broken_pipe(quiet);
    do {
        if (r < 0) break;
        size_t n = packets(to) ? total : MIN(total - done, 32768), cap = packets(to) ? n : MAX(n, 2048);
        message *m = calloc(1, sizeof *m + cap);
        m->room = cap, m->n = n;
        for (size_t at = 0; at < n;) {
            size_t k = MIN(n - at, v[vi].iov_len - vat);
            if (k && !k_copy(m->data + at, (char *)v[vi].iov_base + vat, k)) { r = -L_EFAULT; break; }
            at += k, vat += k;
            if (vat == v[vi].iov_len) vi++, vat = 0;
        }
        if (r < 0) { free_message(m); break; }
        if (cred) memcpy(m->cred, cred, 12); else m->cred[0] = p->pid, m->cred[1] = (int32_t)p->euid, m->cred[2] = (int32_t)p->egid;
        if (k_verbose && s->type == 2 && n > 28 && strstr(to->name + 2, "hilogInput")) show_log(m->data, n);
        m->token[0] = t->token, m->token[1] = t->first_token;
        if (nfile) m->file = files, m->nfile = nfile, files = NULL, nfile = 0;
        if (s->name_n && s->type == 2) m->from = malloc((size_t)s->name_n), memcpy(m->from, s->name, (size_t)s->name_n), m->from_n = s->name_n;
        while ((r = push(to, m)) == -L_EAGAIN && wait) {
            int e = K_WAIT(&to->q, deadline, ({ lock(&to->l); bool ok = to->gone || to->deaf || room(to, n); unlock(&to->l); ok; }));
            if (e < 0) { r = e == -L_ETIMEDOUT ? -L_EAGAIN : -RESTART_AGAIN; break; }
        }
        if (r < 0) { free_message(m); if (r == -L_EPIPE) r = done ? (int64_t)done : to->type == 2 ? -L_ECONNREFUSED : broken_pipe(quiet); break; }
        done += n;
    } while (done < total);
    for (int i = 0; i < nfile; i++) k_put(files[i]);
    free(files);
    return done || (r >= 0) ? (int64_t)done : r;
}

typedef struct { uint64_t cap, used; uint8_t *at; int flags; bool cloexec; char *name; uint32_t name_cap, name_n; } extra;
static void put_control(extra *x, int type, const void *data, size_t n) {
    uint64_t need = 16 + n;
    if (x->used + need > x->cap) { x->flags |= 8; return; }
    uint64_t head[2] = { need, 1 | (uint64_t)type << 32 };
    k_copy(x->at + x->used, head, 16), k_copy(x->at + x->used + 16, data, n);
    x->used += (need + 7) & ~7ull;
    if (x->used > x->cap) x->used = x->cap;
}

static int64_t receive(k_file *f, sock *s, const struct iovec *v, uint64_t nv, int flags, extra *x) {
    size_t total = 0, done = 0; uint64_t vi = 0, vat = 0;
    for (uint64_t i = 0; i < nv; i++) total += v[i].iov_len;
    bool wait = k_blocking(f) && !(flags & 0x40), peek = flags & 2, freed = false;
    uint64_t deadline = k_self()->deadline ? k_self()->deadline : s->in_wait ? k_now() + s->in_wait : 0;
    int64_t r = 0;
    for (;;) {
        lock(&s->l);
        bool end = s->no_more ? false : false;
        message *m = s->first;
        if (!m) {
            end = s->deaf || (s->type == 0 ? !s->writers && s->connected : s->type != 2 && (!s->peer || s->peer->gone || s->peer->no_more));
            bool never = s->type && s->type != 2 && !s->connected;
            unlock(&s->l);
            if (done || end || (!total && s->type != 2)) { r = never && !done ? (s->type == 1 ? -L_EINVAL : -L_ENOTCONN) : 0; break; }
            if (!wait) { r = -L_EAGAIN; break; }
            int e = K_WAIT(&s->q, deadline, ({ lock(&s->l); bool ok = s->first || s->deaf || (s->type == 0 ? !s->writers && s->connected : s->type != 2 && (!s->peer || s->peer->gone || s->peer->no_more)); unlock(&s->l); ok; }));
            if (e < 0) { r = e == -L_ETIMEDOUT ? -L_EAGAIN : -RESTART_AGAIN; if (e != -L_ETIMEDOUT) k_self()->deadline = deadline; break; }
            continue;
        }
        if (done && m->nfile) { unlock(&s->l); break; }        /* files belong to the first byte they were sent with */
        size_t left = m->n - m->at, n = 0;
        bool bad = false;
        while (n < left && vi < nv) {
            size_t k = MIN(left - n, v[vi].iov_len - vat);
            if (k && !k_copy((char *)v[vi].iov_base + vat, m->data + m->at + n, k)) { bad = true; break; }
            n += k, vat += k;
            if (vat == v[vi].iov_len) vi++, vat = 0;
        }
        if (bad) { unlock(&s->l); r = -L_EFAULT; break; }
        done += n;
        k_file **files = NULL; int nfile = 0; int32_t cred[3]; char *from = NULL; int from_n = 0;
        memcpy(cred, m->cred, 12);
        if (x && m->nfile) {
            if (peek) { files = malloc(sizeof *files * (size_t)m->nfile); for (int i = 0; i < m->nfile; i++) files[i] = k_hold(m->file[i]); nfile = m->nfile; }
            else files = m->file, nfile = m->nfile, m->file = NULL, m->nfile = 0;
        }
        if (m->from) from = malloc((size_t)m->from_n), memcpy(from, m->from, (size_t)(from_n = m->from_n));
        bool whole = packets(s) || n == left;
        if (packets(s) && n < left) { if (x) x->flags |= 0x20; if (flags & 0x20) done = left; }
        if (!peek) {
            if (whole) { s->first = m->next; if (!s->first) s->last = NULL; s->bytes -= left, s->count--; free_message(m); }
            else m->at += n, s->bytes -= n;
            freed = true;
        }
        unlock(&s->l);
        if (x) {
            if (s->wants_cred) put_control(x, 2, cred, 12);
            if (nfile) {
                int fd[256]; int k = 0;
                uint64_t fits = x->cap >= x->used + 16 ? (x->cap - x->used - 16) / 4 : 0;
                for (int i = 0; i < nfile; i++) {
                    if ((uint64_t)i < fits && i < 256) { int64_t d = k_fd_new(files[i], x->cloexec, 0); if (d >= 0) fd[k++] = (int)d; }
                    else k_put(files[i]), x->flags |= 8;
                }
                free(files);
                if (k) put_control(x, 1, fd, 4 * (size_t)k);
            }
            if (from && x->name) { k_copy(x->name, from, MIN((uint32_t)from_n, x->name_cap)); x->name_n = (uint32_t)from_n; }
        } else if (files) { for (int i = 0; i < nfile; i++) k_put(files[i]); free(files); }
        free(from);
        if (packets(s) || peek || nfile || done == total) { if (!packets(s) && !peek && (flags & 0x100) && done < total) continue; break; }
        if (!(flags & 0x100)) wait = false;
    }
    if (freed) k_wake(&s->q);
    return done ? (int64_t)done : r;
}

/* ---- as files ---- */
static int64_t sock_read(k_file *f, void *to, uint64_t n, int64_t at) {
    struct iovec v = { to, n };
    if (!SOCK(f)) return -L_EBADF;
    return n ? receive(f, SOCK(f), &v, 1, 0, NULL) : 0;
}
static int64_t sock_write(k_file *f, const void *p, uint64_t n, int64_t at) {
    struct iovec v = { (void *)p, n };
    sock *s = SOCK(f), *to = peer_of(s);
    if (!to) return s->type == 2 ? -L_EDESTADDRREQ : -L_ENOTCONN;
    int64_t r = send(f, s, to, &v, 1, NULL, 0, NULL, k_blocking(f), false);
    unref(to);
    return r;
}
static int sock_poll(k_file *f, k_poll *w) {
    sock *s = SOCK(f), *to = peer_of(s); int r = 0;
    if (w) { w->add(w, &s->q); if (to) w->add(w, &to->q); }
    lock(&s->l);
    if (s->first || s->waiting || s->deaf) r |= P_IN;
    bool stream = s->type == 1 || s->type == 5;
    if (stream && !s->listening && (!s->connected || !s->peer || s->peer->gone)) r |= P_IN | P_HUP | (s->connected ? P_RDHUP : 0);
    if (stream && s->peer && s->peer->no_more) r |= P_IN | P_RDHUP;
    unlock(&s->l);
    if (to) { lock(&to->l); if (room(to, 0) && !to->gone) r |= P_OUT; if (stream && to->gone) r |= P_OUT; unlock(&to->l); }
    else if (s->type == 2) r |= P_OUT;
    unref(to);
    return r;
}
int64_t k_interface_ioctl(uint64_t cmd, uint8_t *r);
static int64_t sock_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    if (cmd >> 8 == 0x89 && f->ops == &k_sock_ops) return k_interface_ioctl(cmd, (uint8_t *)arg);
    sock *s = SOCK(f);
    if (cmd == 0x541B) { lock(&s->l); int n = (int)(packets(s) ? (s->first ? s->first->n : 0) : s->bytes); unlock(&s->l); *(int *)arg = n; return 0; }
    if (cmd == 0x5411) { *(int *)arg = 0; return 0; }
    return -L_ENOTTY;
}
static void sock_stat(k_file *f, struct l_stat *s) { s->mode = 0140777, s->dev = 9, s->ino = (uint64_t)f->p >> 4 & 0xFFFFFFFF; }
static void unbind(sock *s) {
    lock(&bound_l);
    for (sock **p = &bound; *p; p = &(*p)->next_bound) if (*p == s) { *p = s->next_bound; break; }
    unlock(&bound_l);
}
static void sock_close(k_file *f) {
    sock *s = SOCK(f);
    if (s->bound) unbind(s);
    lock(&s->l);
    s->gone = true;
    sock *w = s->waiting, *p = hold(s->peer); s->waiting = NULL;
    message *m = s->first; s->first = s->last = NULL, s->bytes = 0, s->count = 0;
    unlock(&s->l);
    while (m) { message *n = m->next; free_message(m); m = n; }
    while (w) { sock *n = w->next_waiting; lock(&w->l); w->gone = true; sock *q = hold(w->peer); unlock(&w->l); if (q) { k_wake(&q->q); unref(q); } unref(w); w = n; }
    k_wake(&s->q);
    if (p) { k_wake(&p->q); unref(p); }
    /* Two ends that hold each other would stay for ever: whoever is closed last lets go. */
    lock(&s->l); p = s->peer; bool both = p && p->gone; if (both) s->peer = NULL; unlock(&s->l);
    if (both) { lock(&p->l); sock *b = p->peer == s ? p->peer : NULL; if (b) p->peer = NULL; unlock(&p->l); if (b) unref(b); unref(p); }
    unref(s);
}
const k_ops k_sock_ops = { .name = "socket", .read = sock_read, .write = sock_write, .poll = sock_poll, .ioctl = sock_ioctl, .stat = sock_stat, .close = sock_close };

/* ---- pipes: one queue with two sides ---- */
static int64_t pipe_read(k_file *f, void *to, uint64_t n, int64_t at) {
    struct iovec v = { to, n };
    return (f->flags & 3) == 1 ? -L_EBADF : n ? receive(f, SOCK(f), &v, 1, 0, NULL) : 0;
}
static int64_t pipe_write(k_file *f, const void *p, uint64_t n, int64_t at) {
    struct iovec v = { (void *)p, n };
    sock *s = SOCK(f);
    if (!(f->flags & 3)) return -L_EBADF;
    if (!s->readers) return broken_pipe(false);
    return n ? send(f, s, s, &v, 1, NULL, 0, NULL, k_blocking(f), false) : 0;
}
static int pipe_poll(k_file *f, k_poll *w) {
    sock *s = SOCK(f); int r = 0, how = f->flags & 3;
    if (w) w->add(w, &s->q);
    lock(&s->l);
    if (how != 1) r |= (s->first ? P_IN : 0) | (!s->writers && s->connected ? P_HUP : 0);
    if (how != 0) r |= (room(s, 0) ? P_OUT : 0) | (!s->readers ? P_ERR : 0);
    unlock(&s->l);
    return r;
}
static void pipe_stat(k_file *f, struct l_stat *s) { s->mode = 010600, s->dev = 12, s->ino = (uint64_t)f->p >> 4 & 0xFFFFFFFF; }
static void pipe_close(k_file *f) {
    sock *s = SOCK(f); int how = f->flags & 3;
    lock(&s->l);
    if (how != 1) s->readers--;
    if (how != 0) s->writers--;
    if (!s->readers && !s->key) s->deaf = true;
    unlock(&s->l);
    k_wake(&s->q);
    unref(s);
}
static const k_ops pipe_ops = { .name = "pipe", .read = pipe_read, .write = pipe_write, .poll = pipe_poll, .ioctl = sock_ioctl, .stat = pipe_stat, .close = pipe_close };
static int64_t pipe2(int *out, uint32_t flags) {
    sock *s = new_sock(0);
    s->readers = s->writers = 1, s->connected = true;
    k_file *r = k_file_new(&pipe_ops, s, flags & ~3u), *w = k_file_new(&pipe_ops, hold(s), (flags & ~3u) | 1);
    int64_t a = k_fd_new(r, flags & O_L_CLOEXEC, 0);
    if (a < 0) { k_put(w); return a; }
    int64_t b = k_fd_new(w, flags & O_L_CLOEXEC, 0);
    if (b < 0) return b;
    out[0] = (int)a, out[1] = (int)b;
    return 0;
}
static sock *named;                         /* pipes with a name, for ever: there are few */
int64_t k_fifo_open(const char *real, uint32_t flags, k_file **out) {
    lock(&bound_l);
    sock *s = named;
    while (s && strcmp(s->key, real)) s = s->next_bound;
    if (!s) s = new_sock(0), s->key = strdup(real), s->next_bound = named, named = s;
    unlock(&bound_l);
    int how = flags & 3;
    lock(&s->l);
    if (how != 1) s->readers++;
    if (how != 0) s->writers++, s->connected = true;
    unlock(&s->l);
    k_wake(&s->q);
    *out = k_file_new(&pipe_ops, hold(s), flags);
    if (!(flags & O_L_NONBLOCK) && how != 2) {
        int e = K_WAIT(&s->q, 0, ({ lock(&s->l); bool ok = how ? s->readers > 0 : s->writers > 0 || s->first; unlock(&s->l); ok; }));
        if (e < 0) { k_put(*out); return -RESTART_AGAIN; }
    } else if (how == 1 && !s->readers) { k_put(*out); return -L_ENXIO; }
    return 0;
}

/* ---- sockets ---- */
int64_t k_socket_name(const char *name, bool make, char real[1024]);
int64_t k_net_call(uint64_t nr, k_file *f, const uint64_t *a);
int64_t k_netlink(int type, int proto);

static int64_t name_key(uint64_t addr, uint32_t len, bool make, char key[1100], char raw[112]) {
    memset(raw, 0, 112);
    if (len > 110 || len < 2) return -L_EINVAL;
    memcpy(raw, (void *)addr, len);
    if (*(uint16_t *)raw != 1) return -L_EAFNOSUPPORT;
    if (len == 2) { static _Atomic unsigned n; int l = snprintf(raw + 3, 16, "%05x", atomic_fetch_add(&n, 1)); snprintf(key, 1100, "@%s", raw + 3); return 3 + l; }
    if (!raw[2]) { key[0] = '@'; for (uint32_t i = 3; i < len; i++) key[i - 2] = raw[i] ? raw[i] : 1; key[len - 2] = 0; return len; }
    int64_t r = k_socket_name(raw + 2, make, key);
    return r < 0 ? r : 2 + (int64_t)strlen(raw + 2) + 1;
}
static sock *find_bound(const char *key) {
    lock(&bound_l);
    sock *s = bound;
    while (s && strcmp(s->key, key)) s = s->next_bound;
    hold(s);
    unlock(&bound_l);
    return s;
}

static int64_t sock_bind(sock *s, uint64_t addr, uint32_t len) {
    char key[1100], raw[112];
    if (s->bound) return -L_EINVAL;
    int64_t n = name_key(addr, len, true, key, raw);
    if (n < 0) return n;
    if (key[0] == '@') { sock *o = find_bound(key); if (o) { unref(o); return -L_EADDRINUSE; } }
    s->key = strdup(key), memcpy(s->name, raw, 112), s->name_n = (int)n;
    lock(&bound_l); s->bound = true, s->next_bound = bound, bound = s; unlock(&bound_l);
    return 0;
}
static int64_t sock_connect(k_file *f, sock *s, uint64_t addr, uint32_t len) {
    char key[1100], raw[112];
    if (len >= 2 && *(uint16_t *)addr == 0) { lock(&s->l); sock *o = s->peer; (void)o, s->peer = NULL, s->connected = false; unlock(&s->l); return 0; }
    int64_t n = name_key(addr, len, false, key, raw);
    if (n < 0) return n;
    sock *to = find_bound(key);
    if (!to) return -L_ECONNREFUSED;
    if (to->type != s->type) { unref(to); return -L_EPROTOTYPE; }
    if (s->type == 2) {
        /* Somebody may be polling the old one's queue: it stays. */
        lock(&s->l); bool same = s->peer == to; s->peer = to, s->connected = true, memcpy(s->peer_name, raw, 112), s->peer_name_n = (int)n; unlock(&s->l);
        if (same) unref(to);
        return 0;
    }
    if (s->connected) { unref(to); return -L_EISCONN; }
    for (;;) {
        lock(&to->l);
        if (!to->listening || to->gone) { unlock(&to->l); unref(to); return -L_ECONNREFUSED; }
        if (to->nwaiting <= to->backlog) break;
        unlock(&to->l);
        if (!k_blocking(f)) { unref(to); return -L_EAGAIN; }
        int e = K_WAIT(&to->q, 0, to->nwaiting <= to->backlog || to->gone);
        if (e < 0) { unref(to); return -RESTART_AGAIN; }
    }
    sock *c = new_sock(s->type);
    memcpy(s->cred, c->cred, 12);           /* who connects, as they are now */
    memcpy(c->cred, to->cred, 12), memcpy(c->peer_cred, s->cred, 12), memcpy(s->peer_cred, to->cred, 12);
    memcpy(c->name, to->name, 112), c->name_n = to->name_n, memcpy(c->peer_name, s->name, 112), c->peer_name_n = s->name_n;
    memcpy(s->peer_name, to->name, 112), s->peer_name_n = to->name_n;
    c->wants_cred = to->wants_cred;
    c->peer = hold(s), s->peer = hold(c), c->connected = s->connected = true;
    sock **w = &to->waiting; while (*w) w = &(*w)->next_waiting;
    *w = c, to->nwaiting++;
    unlock(&to->l);
    k_wake(&to->q), k_wake(&s->q);
    unref(to);
    return 0;
}
static void put_name(const char *name, int n, uint64_t addr, uint64_t len) {
    if (!addr || !len) return;
    char raw[112] = { 1, 0 };
    if (n) memcpy(raw, name, 112); else n = 2;
    uint32_t cap = *(uint32_t *)len;
    memcpy((void *)addr, raw, MIN(cap, (uint32_t)n));
    *(uint32_t *)len = (uint32_t)n;
}
static int64_t sock_accept(k_file *f, uint64_t addr, uint64_t len, uint64_t flags) {
    sock *s = SOCK(f), *c;
    if (!s->listening) return -L_EINVAL;
    for (;;) {
        lock(&s->l);
        if ((c = s->waiting)) s->waiting = c->next_waiting, c->next_waiting = NULL, s->nwaiting--;
        unlock(&s->l);
        if (c) break;
        if (s->deaf) return -L_EINVAL;
        if (!k_blocking(f)) return -L_EAGAIN;
        if (K_WAIT(&s->q, s->in_wait ? k_now() + s->in_wait : 0, s->waiting || s->deaf) < 0) return -RESTART_AGAIN;
    }
    k_wake(&s->q);
    put_name(c->peer_name, c->peer_name_n, addr, len);
    return k_fd_new(k_file_new(&k_sock_ops, c, 2 | (uint32_t)(flags & O_L_NONBLOCK)), flags & O_L_CLOEXEC, 0);
}

static int64_t socket_options(k_file *f, sock *s, bool set, const uint64_t *a) {
    int opt = (int)a[2];
    if (a[1] != 1) return -L_EOPNOTSUPP;
    if (set) {
        if (opt == 16) s->wants_cred = *(int *)a[3];
        else if (opt == 7 || opt == 8 || opt == 32 || opt == 33) { size_t n = (size_t)*(int *)a[3] * 2; if (opt == 8 || opt == 33) s->most = MAX(n, 65536); }
        else if (opt == 20 || opt == 21 || opt == 66 || opt == 67) { const int64_t *t = (int64_t *)a[3]; uint64_t v = (uint64_t)t[0] * 1000000000 + (uint64_t)t[1] * 1000; if (opt == 20 || opt == 66) s->in_wait = v; else s->out_wait = v; }
        return 0;
    }
    uint32_t cap = *(uint32_t *)a[4], n = 4; int32_t v[4] = { 0 };
    switch (opt) {
    case 3: v[0] = s->type; break;
    case 7: case 8: v[0] = (int)s->most; break;
    case 16: v[0] = s->wants_cred; break;
    case 17: if (s->connected) memcpy(v, s->peer_cred, 12); else v[1] = v[2] = -1; n = 12; break;
    case 20: case 21: { uint64_t w = opt == 20 ? s->in_wait : s->out_wait; int64_t t[2] = { (int64_t)(w / 1000000000), (int64_t)(w % 1000000000 / 1000) }; memcpy(v, t, 16); n = 16; break; }
    case 30: v[0] = s->listening; break;
    case 38: v[0] = 0; break;
    case 39: v[0] = 1; break;
    case 4: break;
    case 31: return -L_ENOPROTOOPT;
    default: k_missing("local socket option", (uint64_t)opt, 0); return -L_ENOPROTOOPT;
    }
    memcpy((void *)a[3], v, MIN(cap, n));
    *(uint32_t *)a[4] = MIN(cap, n);
    return 0;
}

struct l_msghdr { uint64_t name; uint32_t name_n, pad; struct iovec *v; uint64_t nv; uint64_t control, control_n; int32_t flags, pad2; };

static int64_t send_message(k_file *f, struct l_msghdr *h, uint64_t flags) {
    sock *s = SOCK(f), *to;
    if (h->nv > 1024) return -L_EMSGSIZE;
    struct iovec *v = malloc(sizeof *v * (h->nv + 1));
    if (h->nv && !k_copy(v, h->v, sizeof *v * h->nv)) { free(v); return -L_EFAULT; }
    if (h->name && s->type == 2) {
        char key[1100], raw[112];
        int64_t n = name_key(h->name, h->name_n, false, key, raw);
        if (n < 0) { free(v); return n; }
        if (!(to = find_bound(key))) { free(v); return -L_ECONNREFUSED; }
    } else if (!(to = peer_of(s))) { free(v); return s->type == 2 ? -L_EDESTADDRREQ : -L_ENOTCONN; }
    k_file **files = NULL; int nfile = 0; int32_t cred[3]; bool own = false; int64_t r = 0;
    if (h->control_n >= 16) {
        uint8_t *c = malloc(h->control_n);
        if (!k_copy(c, (void *)h->control, h->control_n)) r = -L_EFAULT;
        for (uint64_t at = 0; !r && at + 16 <= h->control_n;) {
            uint64_t n = *(uint64_t *)(c + at); int level = *(int *)(c + at + 8), type = *(int *)(c + at + 12);
            if (n < 16 || at + n > h->control_n) break;
            if (level == 1 && type == 1) {
                int k = (int)((n - 16) / 4);
                files = realloc(files, sizeof *files * (size_t)(nfile + k));
                for (int i = 0; i < k; i++) { k_file *g = k_fd(*(int *)(c + at + 16 + 4 * i)); if (!g) { r = -L_EBADF; break; } files[nfile++] = g; }
            } else if (level == 1 && type == 2 && n >= 28) memcpy(cred, c + at + 16, 12), own = true;
            at += (n + 7) & ~7ull;
        }
        free(c);
    }
    if (r) { for (int i = 0; i < nfile; i++) k_put(files[i]); free(files); }
    else r = send(f, s, to, v, h->nv, files, nfile, own ? cred : NULL, k_blocking(f) && !(flags & 0x40), flags & 0x4000);
    unref(to);
    free(v);
    return r;
}
static int64_t receive_message(k_file *f, struct l_msghdr *h, uint64_t flags) {
    if (h->nv > 1024) return -L_EMSGSIZE;
    struct iovec *v = malloc(sizeof *v * (h->nv + 1));
    if (h->nv && !k_copy(v, h->v, sizeof *v * h->nv)) { free(v); return -L_EFAULT; }
    extra x = { .cap = h->control ? h->control_n : 0, .at = (uint8_t *)h->control, .cloexec = flags & 0x40000000, .name = (char *)h->name, .name_cap = h->name_n };
    int64_t r = receive(f, SOCK(f), v, h->nv, (int)flags, &x);
    free(v);
    if (r >= 0) h->control_n = x.used, h->flags = x.flags, h->name_n = x.name_n;
    return r;
}

int64_t k_pipe_call(uint64_t nr, const uint64_t *a, bool *mine) {
    *mine = true;
    if (nr == 59) return pipe2((int *)a[0], (uint32_t)a[1]);
    if (nr == 198) {
        int type = (int)a[1] & 15; uint32_t flags = (uint32_t)a[1] & (O_L_NONBLOCK | O_L_CLOEXEC);
        if (a[0] == 1) return type == 1 || type == 2 || type == 5 ? k_fd_new(k_file_new(&k_sock_ops, new_sock(type), 2 | flags), flags & O_L_CLOEXEC, 0) : -L_EPROTONOSUPPORT;
        if (a[0] == 2 || a[0] == 10) return k_net_socket((int)a[0], (int)a[1], (int)a[2]);
        if (a[0] == 16) return k_netlink((int)a[1], (int)a[2]);
        return -L_EAFNOSUPPORT;
    }
    if (nr == 199) {
        int type = (int)a[1] & 15; uint32_t flags = (uint32_t)a[1] & (O_L_NONBLOCK | O_L_CLOEXEC);
        if (a[0] != 1) return -L_EOPNOTSUPP;
        sock *x = new_sock(type), *y = new_sock(type);
        x->peer = hold(y), y->peer = hold(x), x->connected = y->connected = true;
        memcpy(x->peer_cred, y->cred, 12), memcpy(y->peer_cred, x->cred, 12);
        int64_t p = k_fd_new(k_file_new(&k_sock_ops, x, 2 | flags), flags & O_L_CLOEXEC, 0), q = k_fd_new(k_file_new(&k_sock_ops, y, 2 | flags), flags & O_L_CLOEXEC, 0);
        if (p < 0 || q < 0) return -L_EMFILE;
        ((int *)a[3])[0] = (int)p, ((int *)a[3])[1] = (int)q;
        return 0;
    }
    if (!((nr >= 200 && nr <= 212) || nr == 242 || nr == 243 || nr == 269)) { *mine = false; return 0; }
    k_file *f = k_fd((int)a[0]);
    if (!f) return -L_EBADF;
    int64_t r;
    if (f->ops != &k_sock_ops) { r = k_net_call(nr, f, a); k_put(f); return r; }
    sock *s = SOCK(f);
    switch (nr) {
    case 200: r = sock_bind(s, a[1], (uint32_t)a[2]); break;
    case 201: lock(&s->l); s->listening = true, s->backlog = (int)MIN(MAX((int)a[1], 1), 4096); unlock(&s->l); s->cred[0] = PROC->pid; r = 0; break;
    case 202: r = sock_accept(f, a[1], a[2], 0); break;
    case 242: r = sock_accept(f, a[1], a[2], a[3]); break;
    case 203: r = sock_connect(f, s, a[1], (uint32_t)a[2]); break;
    case 204: put_name(s->name, s->name_n, a[1], a[2]); r = 0; break;
    case 205: if (!s->connected) r = -L_ENOTCONN; else put_name(s->peer_name, s->peer_name_n, a[1], a[2]), r = 0; break;
    case 206: { struct iovec v = { (void *)a[1], a[2] }; struct l_msghdr h = { .name = a[4], .name_n = (uint32_t)a[5], .v = &v, .nv = 1 }; r = send_message(f, &h, a[3]); break; }
    case 207: {
        struct iovec v = { (void *)a[1], a[2] };
        extra x = { .name = (char *)a[4], .name_cap = a[4] && a[5] ? *(uint32_t *)a[5] : 0 };
        r = receive(f, s, &v, 1, (int)a[3], a[4] ? &x : NULL);
        if (r >= 0 && a[4] && a[5]) *(uint32_t *)a[5] = x.name_n;
        break;
    }
    case 208: r = socket_options(f, s, true, a); break;
    case 209: r = socket_options(f, s, false, a); break;
    case 210: {
        sock *p = peer_of(s);
        lock(&s->l);
        if (a[1] == 0 || a[1] == 2) s->deaf = true;
        if (a[1] == 1 || a[1] == 2) s->no_more = true;
        unlock(&s->l);
        k_wake(&s->q);
        if (p) k_wake(&p->q);
        unref(p);
        r = s->connected || s->listening ? 0 : -L_ENOTCONN;
        break;
    }
    case 211: { struct l_msghdr h = *(struct l_msghdr *)a[1]; r = send_message(f, &h, a[2]); break; }
    case 212: { struct l_msghdr h = *(struct l_msghdr *)a[1]; h.control_n = (uint32_t)h.control_n; r = receive_message(f, &h, a[2]); if (r >= 0) *(struct l_msghdr *)a[1] = h; break; }
    default: {                              /* several at once */
        struct { struct l_msghdr h; uint32_t n, pad; } *m = (void *)a[1]; r = 0;
        for (uint64_t i = 0; i < a[2]; i++) {
            struct l_msghdr h = m[i].h;
            int64_t e = nr == 269 ? send_message(f, &h, a[3]) : receive_message(f, &h, a[3] | (i ? 0x40 : 0));
            if (e < 0) { if (!i) r = e; break; }
            if (nr == 243) m[i].h = h;
            m[i].n = (uint32_t)e, r = (int64_t)i + 1;
        }
    }
    }
    k_put(f);
    return r;
}
