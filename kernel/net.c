/* The internet: sockets of iOS, in the words of Linux. They never block; whoever waits for one waits in our own queue, and a single thread
 * hears from iOS which of them have news. */
#include "kernel.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/event.h>
#else
#include <sys/epoll.h>
#endif

typedef struct { k_queue q; int fd, type; uint64_t in_wait, out_wait; } net;
#define NET(f) ((net *)(f)->p)
static int news = -1;

static void *news_thread(void *unused) {
    for (;;) {
#ifdef __APPLE__
        struct kevent e[64]; int n = kevent(news, NULL, 0, e, 64, NULL);
        for (int i = 0; i < n; i++) k_wake(&((net *)e[i].udata)->q);
#else
        struct epoll_event e[64]; int n = epoll_wait(news, e, 64, -1);
        for (int i = 0; i < n; i++) k_wake(&((net *)e[i].data.ptr)->q);
#endif
    }
    return NULL;
}
static void start_news(void) {
#ifdef __APPLE__
    news = kqueue();
#else
    news = epoll_create1(EPOLL_CLOEXEC);
#endif
    pthread_t p; pthread_create(&p, NULL, news_thread, NULL); pthread_detach(p);
}

static int host_poll(net *s, int events) { struct pollfd p = { s->fd, (short)events, 0 }; poll(&p, 1, 0); return p.revents; }
static int net_poll(k_file *f, k_poll *w) {
    net *s = NET(f);
    if (w) w->add(w, &s->q);
    int h = host_poll(s, POLLIN | POLLOUT | POLLPRI);
    return (h & POLLIN ? P_IN : 0) | (h & POLLOUT ? P_OUT : 0) | (h & POLLPRI ? P_PRI : 0) | (h & POLLERR ? P_ERR : 0) | (h & POLLHUP ? P_HUP | P_IN | P_RDHUP : 0);
}
/* Again and again, until it no longer says "not now". */
#define RETRY(f, wait, limit, dir, call) ({ int64_t r_; for (;;) { r_ = (int64_t)(call); if (r_ >= 0) break; if (errno != EAGAIN || !(wait)) { r_ = k_errno(errno); break; } \
    uint64_t d_ = k_self()->deadline ? k_self()->deadline : (limit) ? (k_self()->deadline = k_now() + (limit)) : 0; int e_ = K_WAIT(&NET(f)->q, d_, host_poll(NET(f), dir) & ((dir) | POLLHUP | POLLERR)); \
    if (e_ == -L_ETIMEDOUT) { r_ = -L_EAGAIN; break; } if (e_) { r_ = -RESTART_AGAIN; break; } } r_; })

static int64_t net_read(k_file *f, void *to, uint64_t n, int64_t at) { return RETRY(f, k_blocking(f), NET(f)->in_wait, POLLIN, recv(NET(f)->fd, to, n, 0)); }
static int64_t net_write(k_file *f, const void *p, uint64_t n, int64_t at) { return RETRY(f, k_blocking(f), NET(f)->out_wait, POLLOUT, send(NET(f)->fd, p, n, 0)); }
static int64_t net_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    if (cmd == 0x541B) { int n = 0; ioctl(NET(f)->fd, FIONREAD, &n); *(int *)arg = n; return 0; }
    if (cmd == 0x8933) { unsigned i = if_nametoindex((char *)arg); if (!i) return -L_ENODEV; *(int *)(arg + 16) = (int)i; return 0; }
    if (cmd == 0x8913) { *(uint16_t *)(arg + 16) = 0x49; return 0; }
    if (cmd == 0x8914) return 0;
    k_missing("network ioctl", cmd, 0);
    return -L_EINVAL;
}
static void net_stat(k_file *f, struct l_stat *s) { s->mode = 0140777, s->dev = 9; }
static void net_close(k_file *f) { close(NET(f)->fd); /* the news thread may have it in hand: it stays */ }
static const k_ops net_ops = { .name = "socket", .read = net_read, .write = net_write, .poll = net_poll, .ioctl = net_ioctl, .stat = net_stat, .close = net_close };

static int64_t net_file(int fd, int type, uint32_t flags) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, start_news);
    net *s = calloc(1, sizeof *s);
    s->fd = fd, s->type = type;
    k_queue_init(&s->q);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK), fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef __APPLE__
    int one = 1; setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
    struct kevent e[2];
    EV_SET(&e[0], fd, EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0, s); EV_SET(&e[1], fd, EVFILT_WRITE, EV_ADD | EV_CLEAR, 0, 0, s);
    kevent(news, e, 2, NULL, 0, NULL);
#else
    struct epoll_event e = { .events = EPOLLIN | EPOLLOUT | EPOLLRDHUP | EPOLLET, .data.ptr = s };
    epoll_ctl(news, EPOLL_CTL_ADD, fd, &e);
#endif
    return k_fd_new(k_file_new(&net_ops, s, 2 | (flags & O_L_NONBLOCK)), flags & O_L_CLOEXEC, 0);
}
int64_t k_net_socket(int domain, int type, int proto) {
    int t = type & 15;
    if (t == 3 && proto == 1) t = 2;        /* "ping" the way iOS allows it */
    int fd = socket(domain == 10 ? AF_INET6 : AF_INET, t == 1 ? SOCK_STREAM : t == 2 ? SOCK_DGRAM : SOCK_RAW, proto == 58 ? IPPROTO_ICMPV6 : proto);
    return fd < 0 ? k_errno(errno) : net_file(fd, t, (uint32_t)type);
}

/* ---- addresses ---- */
static socklen_t address_in(uint64_t at, uint64_t n, struct sockaddr_storage *a) {
    uint8_t b[28] = { 0 };
    memset(a, 0, sizeof *a);
    if (!at || n < 2) return 0;
    memcpy(b, (void *)at, MIN(n, 28));
    if (*(uint16_t *)b == 10) { struct sockaddr_in6 *s = (void *)a; s->sin6_family = AF_INET6; memcpy(&s->sin6_port, b + 2, 26); memcpy(&s->sin6_flowinfo, b + 4, 4), memcpy(&s->sin6_addr, b + 8, 16), memcpy(&s->sin6_scope_id, b + 24, 4);
#ifdef __APPLE__
        s->sin6_len = sizeof *s;
#endif
        return sizeof *s; }
    struct sockaddr_in *s = (void *)a; s->sin_family = *(uint16_t *)b == 0 ? AF_UNSPEC : AF_INET; memcpy(&s->sin_port, b + 2, 2), memcpy(&s->sin_addr, b + 4, 4);
#ifdef __APPLE__
    s->sin_len = sizeof *s;
#endif
    return sizeof *s;
}
static void address_out(const struct sockaddr_storage *a, uint64_t at, uint64_t len) {
    uint8_t b[28] = { 0 }; uint32_t n = 16;
    if (!at || !len) return;
    if (a->ss_family == AF_INET6) { const struct sockaddr_in6 *s = (const void *)a; *(uint16_t *)b = 10, memcpy(b + 2, &s->sin6_port, 2), memcpy(b + 4, &s->sin6_flowinfo, 4), memcpy(b + 8, &s->sin6_addr, 16), memcpy(b + 24, &s->sin6_scope_id, 4), n = 28; }
    else if (a->ss_family == AF_INET) { const struct sockaddr_in *s = (const void *)a; *(uint16_t *)b = 2, memcpy(b + 2, &s->sin_port, 2), memcpy(b + 4, &s->sin_addr, 4); }
    else n = 0;
    memcpy((void *)at, b, MIN(n, *(uint32_t *)len));
    *(uint32_t *)len = n;
}

static int64_t option(net *s, bool set, const uint64_t *a) {
    int level = (int)a[1], opt = (int)a[2], hl = -1, ho = -1;
    if (level == 1) {
        if (opt == 20 || opt == 21 || opt == 66 || opt == 67) {
            uint64_t *w = opt == 20 || opt == 66 ? &s->in_wait : &s->out_wait; int64_t *t = (int64_t *)a[3];
            if (set) *w = (uint64_t)t[0] * 1000000000 + (uint64_t)t[1] * 1000;
            else t[0] = (int64_t)(*w / 1000000000), t[1] = (int64_t)(*w % 1000000000 / 1000), *(uint32_t *)a[4] = 16;
            return 0;
        }
        static const int t[][2] = { { 2, SO_REUSEADDR }, { 3, SO_TYPE }, { 4, SO_ERROR }, { 6, SO_BROADCAST }, { 7, SO_SNDBUF }, { 8, SO_RCVBUF }, { 9, SO_KEEPALIVE }, { 15, SO_REUSEPORT }, { 32, SO_SNDBUF }, { 33, SO_RCVBUF } };
        for (size_t i = 0; i < LEN(t); i++) if (t[i][0] == opt) hl = SOL_SOCKET, ho = t[i][1];
        if (opt == 13 && set) { struct linger l = { *(int *)a[3], ((int *)a[3])[1] }; return setsockopt(s->fd, SOL_SOCKET, SO_LINGER, &l, sizeof l) ? k_errno(errno) : 0; }
    } else if (level == 6) {
        if (opt == 1) hl = IPPROTO_TCP, ho = TCP_NODELAY;
        else if (opt == 5) hl = IPPROTO_TCP, ho = TCP_KEEPINTVL;
        else if (opt == 6) hl = IPPROTO_TCP, ho = TCP_KEEPCNT;
#ifdef __APPLE__
        else if (opt == 4) hl = IPPROTO_TCP, ho = TCP_KEEPALIVE;
#else
        else if (opt == 4) hl = IPPROTO_TCP, ho = TCP_KEEPIDLE;
#endif
    } else if (level == 41 && opt == 26) hl = IPPROTO_IPV6, ho = IPV6_V6ONLY;
    else if (level == 0 && opt == 2) hl = IPPROTO_IP, ho = IP_TTL;
    if (hl < 0) { if (set) return 0; if (level == 1 && (opt == 38 || opt == 39)) { *(int *)a[3] = opt == 39 ? 2 : 0; return 0; } return -L_ENOPROTOOPT; }
    int v = 0;
    if (set) { v = *(int *)a[3]; return setsockopt(s->fd, hl, ho, &v, sizeof v) ? k_errno(errno) : 0; }
    socklen_t n = sizeof v;
    if (getsockopt(s->fd, hl, ho, &v, &n)) return k_errno(errno);
    if (level == 1 && opt == 4) v = (int)-k_errno(v);
    *(int *)a[3] = v, *(uint32_t *)a[4] = 4;
    return 0;
}

static int host_flags(uint64_t l) { return (l & 1 ? MSG_OOB : 0) | (l & 2 ? MSG_PEEK : 0) | (l & 0x20 ? MSG_TRUNC : 0); }
struct l_msghdr { uint64_t name; uint32_t name_n, pad; struct iovec *v; uint64_t nv; uint64_t control, control_n; int32_t flags, pad2; };
static int64_t message(k_file *f, struct l_msghdr *h, uint64_t flags, bool out) {
    struct sockaddr_storage a; bool wait = k_blocking(f) && !(flags & 0x40);
    struct msghdr m = { .msg_iov = h->v, .msg_iovlen = (int)h->nv };
    if (h->name) m.msg_name = &a, m.msg_namelen = out ? address_in(h->name, h->name_n, &a) : sizeof a;
    if (out) return RETRY(f, wait, NET(f)->out_wait, POLLOUT, sendmsg(NET(f)->fd, &m, host_flags(flags)));
    int64_t r = RETRY(f, wait, NET(f)->in_wait, POLLIN, recvmsg(NET(f)->fd, &m, host_flags(flags)));
    if (r >= 0) { if (h->name) address_out(&a, h->name, (uint64_t)&h->name_n); h->control_n = 0, h->flags = m.msg_flags & MSG_TRUNC ? 0x20 : 0; }
    return r;
}

int64_t k_netlink_call(uint64_t nr, k_file *f, const uint64_t *a);
extern const k_ops k_netlink_ops;

int64_t k_net_call(uint64_t nr, k_file *f, const uint64_t *a) {
    if (f->ops == &k_netlink_ops) return k_netlink_call(nr, f, a);
    if (f->ops != &net_ops) return -L_ENOTSOCK;
    net *s = NET(f); struct sockaddr_storage n; socklen_t l = sizeof n; int64_t r;
    switch (nr) {
    case 200: l = address_in(a[1], a[2], &n); return bind(s->fd, (void *)&n, l) ? k_errno(errno) : 0;
    case 201: return listen(s->fd, (int)a[1]) ? k_errno(errno) : 0;
    case 202: case 242:
        r = RETRY(f, k_blocking(f), s->in_wait, POLLIN, accept(s->fd, (void *)&n, &l));
        if (r < 0) return r;
        address_out(&n, a[1], a[2]);
        return net_file((int)r, s->type, nr == 242 ? (uint32_t)a[3] : 0);
    case 203: {
        l = address_in(a[1], a[2], &n);
        if (!connect(s->fd, (void *)&n, l)) return 0;
        if (errno == EISCONN && k_self()->deadline) return 0;      /* done meanwhile */
        if (errno != EINPROGRESS && errno != EALREADY) return k_errno(errno);
        if (!k_blocking(f)) return errno == EALREADY ? -L_EALREADY : -L_EINPROGRESS;
        int e = K_WAIT(&s->q, 0, host_poll(s, POLLOUT));
        if (e) { k_self()->deadline = ~0ull >> 1; return -RESTART_AGAIN; }
        int v = 0; l = sizeof v; getsockopt(s->fd, SOL_SOCKET, SO_ERROR, &v, &l);
        return v ? k_errno(v) : 0;
    }
    case 204: if (getsockname(s->fd, (void *)&n, &l)) return k_errno(errno); address_out(&n, a[1], a[2]); return 0;
    case 205: if (getpeername(s->fd, (void *)&n, &l)) return k_errno(errno); address_out(&n, a[1], a[2]); return 0;
    case 206: { struct iovec v = { (void *)a[1], a[2] }; struct l_msghdr h = { .name = a[4], .name_n = (uint32_t)a[5], .v = &v, .nv = 1 }; return message(f, &h, a[3], true); }
    case 207: { struct iovec v = { (void *)a[1], a[2] }; struct l_msghdr h = { .name = a[4], .name_n = a[4] && a[5] ? *(uint32_t *)a[5] : 0, .v = &v, .nv = 1 }; r = message(f, &h, a[3], false); if (r >= 0 && a[4] && a[5]) *(uint32_t *)a[5] = h.name_n; return r; }
    case 208: return option(s, true, a);
    case 209: return option(s, false, a);
    case 210: return shutdown(s->fd, (int)a[1]) ? k_errno(errno) : 0;
    case 211: { struct l_msghdr h = *(struct l_msghdr *)a[1]; return message(f, &h, a[2], true); }
    case 212: { struct l_msghdr h = *(struct l_msghdr *)a[1]; r = message(f, &h, a[2], false); if (r >= 0) *(struct l_msghdr *)a[1] = h; return r; }
    default: {
        struct { struct l_msghdr h; uint32_t n, pad; } *m = (void *)a[1]; r = 0;
        for (uint64_t i = 0; i < a[2]; i++) {
            struct l_msghdr h = m[i].h;
            int64_t e = message(f, &h, a[3] | (nr == 243 && i ? 0x40 : 0), nr == 269);
            if (e < 0) { if (!i) r = e; break; }
            if (nr == 243) m[i].h = h;
            m[i].n = (uint32_t)e, r = (int64_t)i + 1;
        }
        return r;
    }
    }
}

/* ---- netlink: questions about the network, and news of devices ---- */
typedef struct answer { struct answer *next; size_t n; uint8_t data[]; } answer;
typedef struct { k_lock l; k_queue q; answer *first, **last; int proto; uint32_t pid; } netlink;
static void answer_with(netlink *s, const void *p, size_t n) {
    answer *a = malloc(sizeof *a + n);
    a->next = NULL, a->n = n; memcpy(a->data, p, n);
    lock(&s->l); *s->last = a, s->last = &a->next; unlock(&s->l);
    k_wake(&s->q);
}
struct nlhead { uint32_t len; uint16_t type, flags; uint32_t seq, pid; };
static size_t attribute(uint8_t *b, size_t at, int type, const void *p, size_t n) { uint16_t h[2] = { (uint16_t)(4 + n), (uint16_t)type }; memcpy(b + at, h, 4), memcpy(b + at + 4, p, n); return (at + 4 + n + 3) & ~3ull; }
static void question(netlink *s, const uint8_t *p, size_t n) {
    while (n >= sizeof(struct nlhead)) {
        struct nlhead h; memcpy(&h, p, sizeof h);
        if (h.len < sizeof h || h.len > n) return;
        uint8_t b[256] = { 0 }; struct nlhead o = { 0, 0, 2, h.seq, s->pid };
        if (s->proto == 0 && (h.flags & 0x300)) {
            if (h.type == 18) {             /* the interfaces: only the one inside */
                size_t at = 32; uint32_t v = 65536; uint8_t zero[6] = { 0 };
                b[18] = 4, b[19] = 3, *(int *)(b + 20) = 1, *(uint32_t *)(b + 24) = 0x10049;
                at = attribute(b, at, 3, "lo", 3), at = attribute(b, at, 4, &v, 4), at = attribute(b, at, 1, zero, 6);
                o.len = (uint32_t)at, o.type = 16; memcpy(b, &o, 16); answer_with(s, b, at);
            } else if (h.type == 22) {
                size_t at = 24; uint8_t ip[4] = { 127, 0, 0, 1 };
                b[16] = 2, b[17] = 8, b[19] = 254, *(int *)(b + 20) = 1;
                at = attribute(b, at, 1, ip, 4), at = attribute(b, at, 2, ip, 4), at = attribute(b, at, 3, "lo", 3);
                o.len = (uint32_t)at, o.type = 20; memcpy(b, &o, 16); answer_with(s, b, at);
            }
            memset(b, 0, 20); o.len = 20, o.type = 3; memcpy(b, &o, 16); answer_with(s, b, 20);
        } else if (h.flags & 4) { o.len = 36, o.type = 2, o.flags = 0; memcpy(b, &o, 16); memcpy(b + 20, &h, 16); answer_with(s, b, 36); }
        size_t step = (h.len + 3) & ~3u;
        if (step >= n) return;
        p += step, n -= step;
    }
}
static int64_t nl_get(k_file *f, const struct iovec *v, uint64_t nv, uint64_t flags, int *trunc) {
    netlink *s = f->p;
    while (!s->first) { if (!k_blocking(f) || (flags & 0x40)) return -L_EAGAIN; if (K_WAIT(&s->q, 0, s->first) < 0) return -RESTART_AGAIN; }
    lock(&s->l);
    answer *a = s->first; size_t done = 0;
    if (a) for (uint64_t i = 0; i < nv && done < a->n; i++) { size_t k = MIN(a->n - done, v[i].iov_len); if (!k_copy(v[i].iov_base, a->data + done, k)) break; done += k; }
    int64_t r = (int64_t)done;
    if (a && done < a->n) { if (trunc) *trunc = 0x20; if (flags & 0x20) r = (int64_t)a->n; }
    if (a && !(flags & 2)) { if (!(s->first = a->next)) s->last = &s->first; } else a = NULL;
    unlock(&s->l);
    free(a);
    return r;
}
static int64_t nl_read(k_file *f, void *to, uint64_t n, int64_t at) { struct iovec v = { to, n }; return nl_get(f, &v, 1, 0, NULL); }
static int64_t nl_write(k_file *f, const void *p, uint64_t n, int64_t at) { question(f->p, p, n); return (int64_t)n; }
static int nl_poll(k_file *f, k_poll *w) { netlink *s = f->p; if (w) w->add(w, &s->q); return P_OUT | (s->first ? P_IN : 0); }
static void nl_close(k_file *f) { netlink *s = f->p; while (s->first) { answer *a = s->first; s->first = a->next; free(a); } free(s); }
const k_ops k_netlink_ops = { .name = "socket", .read = nl_read, .write = nl_write, .poll = nl_poll, .stat = net_stat, .close = nl_close };
int64_t k_netlink(int type, int proto) {
    netlink *s = calloc(1, sizeof *s);
    k_lock l = K_LOCK_INIT; s->l = l; s->last = &s->first; k_queue_init(&s->q);
    s->proto = proto, s->pid = (uint32_t)PROC->pid;
    return k_fd_new(k_file_new(&k_netlink_ops, s, 2 | ((uint32_t)type & O_L_NONBLOCK)), type & O_L_CLOEXEC, 0);
}
static void nl_name(uint64_t at, uint64_t len, uint32_t pid) { uint32_t n[3] = { 16, pid, 0 }; if (at && len) memcpy((void *)at, n, MIN(12, *(uint32_t *)len)), *(uint32_t *)len = 12; }
int64_t k_netlink_call(uint64_t nr, k_file *f, const uint64_t *a) {
    netlink *s = f->p; int t = 0;
    switch (nr) {
    case 200: if (((uint32_t *)a[1])[1]) s->pid = ((uint32_t *)a[1])[1]; return 0;
    case 203: case 208: return 0;
    case 204: nl_name(a[1], a[2], s->pid); return 0;
    case 206: question(s, (void *)a[1], a[2]); return (int64_t)a[2];
    case 207: { struct iovec v = { (void *)a[1], a[2] }; int64_t r = nl_get(f, &v, 1, a[3], &t); if (r >= 0) nl_name(a[4], a[5], 0); return r; }
    case 209: *(int *)a[3] = a[2] == 7 || a[2] == 8 ? 212992 : 0; return 0;
    case 211: { struct l_msghdr h = *(struct l_msghdr *)a[1]; int64_t n = 0; for (uint64_t i = 0; i < h.nv; i++) { question(s, h.v[i].iov_base, h.v[i].iov_len); n += (int64_t)h.v[i].iov_len; } return n; }
    case 212: { struct l_msghdr *h = (void *)a[1]; int64_t r = nl_get(f, h->v, h->nv, a[2], &t); if (r >= 0) { nl_name(h->name, h->name ? (uint64_t)&h->name_n : 0, 0); h->control_n = 0, h->flags = t; } return r; }
    }
    return -L_EOPNOTSUPP;
}
