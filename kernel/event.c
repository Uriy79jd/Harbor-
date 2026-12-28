/* Waiting for one of many things: poll, select, epoll; and files that stand for an event: counters, timers, signals, changes to files. */
#include "kernel.h"
#include <stdio.h>
#include <time.h>

static int state_of(k_file *f, k_poll *w) { return f->ops->poll ? f->ops->poll(f, w) : P_IN | P_OUT; }

/* ---- poll and select ---- */
/* The waiters may not move once they are queued: so they come in blocks. */
typedef struct block { struct block *next; int n; k_waiter w[32]; } block;
typedef struct { k_poll p; block *b; block first; } waiting;
static void add_waiter(k_poll *p, k_queue *q) {
    waiting *w = (waiting *)p;
    if (w->b->n == 32) { block *b = malloc(sizeof *b); b->n = 0, b->next = w->b, w->b = b; }
    k_waiter *k = &w->b->w[w->b->n++];
    k->fn = k_wake_waiter, k->arg = k_self();
    k_queue_add(q, k);
}
static void stop_waiting(waiting *w) {
    for (block *b = w->b, *n; b; b = n) { n = b->next; for (int i = 0; i < b->n; i++) k_queue_del(&b->w[i]); if (b != &w->first) free(b); }
}
struct l_pollfd { int fd; int16_t events, revents; };

static int64_t poll_files(struct l_pollfd *p, uint64_t n, uint64_t deadline, bool now) {
    k_file **f = calloc(n + 1, sizeof *f);
    for (uint64_t i = 0; i < n; i++) f[i] = p[i].fd >= 0 ? k_fd(p[i].fd) : NULL;
    waiting *w = malloc(sizeof *w);
    w->p.add = add_waiter, w->b = &w->first, w->first.n = 0, w->first.next = NULL;
    int64_t r;
    for (bool again = false;; again = true) {
        r = 0;
        for (uint64_t i = 0; i < n; i++) {
            int s = p[i].fd < 0 ? 0 : !f[i] ? P_NVAL : state_of(f[i], again || now ? NULL : &w->p) & (p[i].events | P_ERR | P_HUP);
            p[i].revents = (int16_t)s;
            if (s) r++;
        }
        if (r || now) break;
        int e = k_sleep(deadline);
        if (e == -L_ETIMEDOUT) now = true;
        else if (e) { r = -RESTART_ONCE; break; }
    }
    stop_waiting(w), free(w);
    for (uint64_t i = 0; i < n; i++) if (f[i]) k_put(f[i]);
    free(f);
    return r;
}

static uint64_t until(const int64_t *ts, bool *now) {
    k_thread *t = k_self();
    *now = false;
    if (!ts) return 0;
    if (!ts[0] && !ts[1]) { *now = true; return 0; }
    if (!t->deadline) t->deadline = ts[0] > 1000000000 ? 0 : k_now() + (uint64_t)ts[0] * 1000000000 + (uint64_t)ts[1];
    return t->deadline;
}
static void use_mask(uint64_t at) {
    k_thread *t = k_self();
    if (!at) return;
    uint64_t m = *(uint64_t *)at;
    t->saved_mask = t->blocked, t->has_saved_mask = true;
    t->blocked = m & ~(1ull << 8 | 1ull << 18);
}

/* ---- epoll ---- */
typedef struct epoll epoll;
typedef struct k_item {
    epoll *ep; k_file *f; int fd; uint32_t events; uint64_t data;
    struct k_item *next, *next_of_file, *next_ready; bool ready, queued;
    k_poll p; k_waiter *w[4]; int nw;
} item;
struct epoll { k_lock l; k_queue q; item *items, *first, **last; };
static k_lock items_l = K_LOCK_INIT;        /* which items exist */

static void mark_ready(item *i) {
    epoll *e = i->ep;
    lock(&e->l);
    if (!i->queued) i->queued = true, i->next_ready = NULL, *e->last = i, e->last = &i->next_ready;
    unlock(&e->l);
    k_wake(&e->q);
}
static void item_woken(k_waiter *w) { mark_ready(w->arg); }
static void item_add(k_poll *p, k_queue *q) {
    item *i = (item *)((char *)p - offsetof(item, p));
    if (i->nw == 4) return;
    k_waiter *w = i->w[i->nw++] = calloc(1, sizeof *w);
    w->fn = item_woken, w->arg = i;
    k_queue_add(q, w);
}
/* With items_l held. */
static void drop_item(item *i) {
    epoll *e = i->ep;
    for (int k = 0; k < i->nw; k++) k_queue_del(i->w[k]), free(i->w[k]);
    lock(&e->l);
    if (i->queued) {
        item **p = &e->first;
        while (*p != i) p = &(*p)->next_ready;
        *p = i->next_ready;
        if (!*p) e->last = p;
    }
    item **p = &e->items;
    while (*p != i) p = &(*p)->next;
    *p = i->next;
    unlock(&e->l);
    p = &i->f->items;
    while (*p != i) p = &(*p)->next_of_file;
    *p = i->next_of_file;
    free(i);
}
void k_forget_items(k_file *f) { lock(&items_l); while (f->items) drop_item(f->items); unlock(&items_l); }
static void epoll_close(k_file *f) {
    epoll *e = f->p;
    lock(&items_l); while (e->items) drop_item(e->items); unlock(&items_l);
    free(e);
}
/* The events that are there, at most n. A level-triggered one goes to the end of the line, to be looked at again next time. */
typedef struct { uint32_t events, pad; uint64_t data; } happened;
static int collect(epoll *e, happened *out, int n) {
    int got = 0;
    lock(&e->l);
    item *list = e->first, *back = NULL, **tail = &back;
    e->first = NULL, e->last = &e->first;
    while (list && got < n) {
        item *i = list; list = i->next_ready;
        i->queued = false, i->next_ready = NULL;
        uint32_t s = i->events & 0xFFFF ? (uint32_t)state_of(i->f, NULL) & (i->events | P_ERR | P_HUP) : 0;
        if (!s) continue;
        if (out) out[got].events = s, out[got].data = i->data;
        got++;
        if (out && (i->events & 1u << 30)) i->events &= 0xFFFF0000;
        else if (!out || !(i->events & 1u << 31)) i->queued = true, *tail = i, tail = &i->next_ready;
    }
    /* First what was not looked at, then what goes round again, then what came meanwhile (nothing: the lock is held). */
    item **p = &e->first;
    *p = list; while (*p) p = &(*p)->next_ready;
    *p = back; while (*p) p = &(*p)->next_ready;
    e->last = p;
    unlock(&e->l);
    return got;
}
static int epoll_poll(k_file *f, k_poll *w) { epoll *e = f->p; if (w) w->add(w, &e->q); return collect(e, NULL, 1) ? P_IN : 0; }
static const k_ops epoll_ops = { .name = "anon_inode:[eventpoll]", .poll = epoll_poll, .close = epoll_close };

static int64_t epoll_ctl(int epfd, int op, int fd, uint64_t event) {
    k_file *ef = k_fd(epfd), *f = k_fd(fd); int64_t r = 0;
    uint64_t ev[2] = { 0 };
    if (!ef || !f) r = -L_EBADF;
    else if (ef->ops != &epoll_ops || ef == f) r = -L_EINVAL;
    else if (op != 2 && !k_copy(ev, (void *)event, 16)) r = -L_EFAULT;
    else if (op == 1 && !f->ops->poll) r = -L_EPERM;
    if (!r) {
        epoll *e = ef->p; item *i;
        lock(&items_l);
        for (i = e->items; i && !(i->f == f && i->fd == fd); i = i->next) { }
        if (op == 1) {
            if (i) r = -L_EEXIST;
            else {
                i = calloc(1, sizeof *i);
                i->ep = e, i->f = f, i->fd = fd, i->events = (uint32_t)ev[0], i->data = ev[1], i->p.add = item_add;
                i->next_of_file = f->items, f->items = i;
                lock(&e->l); i->next = e->items, e->items = i; unlock(&e->l);
                state_of(f, &i->p);
                mark_ready(i);
            }
        } else if (!i) r = -L_ENOENT;
        else if (op == 2) drop_item(i);
        else { lock(&e->l); i->events = (uint32_t)ev[0], i->data = ev[1]; unlock(&e->l); mark_ready(i); }
        unlock(&items_l);
    }
    if (ef) k_put(ef);
    if (f) k_put(f);
    return r;
}
static int64_t epoll_wait(int fd, uint64_t out, int n, uint64_t deadline, bool now) {
    k_file *f = k_fd(fd);
    if (!f) return -L_EBADF;
    if (f->ops != &epoll_ops || n <= 0) { k_put(f); return -L_EINVAL; }
    epoll *e = f->p; int64_t r;
    n = MIN(n, 256);
    happened ev[n];
    k_waiter w = { .fn = k_wake_waiter, .arg = k_self() };
    if (!(r = collect(e, ev, n)) && !now) {
        k_queue_add(&e->q, &w);
        while (!(r = collect(e, ev, n))) { int s = k_sleep(deadline); if (s) { r = s == -L_ETIMEDOUT ? collect(e, ev, n) : -L_EINTR; break; } }
        k_queue_del(&w);
    }
    k_put(f);
    if (r > 0 && !k_copy((void *)out, ev, sizeof *ev * (size_t)r)) return -L_EFAULT;
    return r;
}

/* ---- counters ---- */
typedef struct { k_lock l; k_queue q; uint64_t v; bool one; } counter;
static int64_t counter_read(k_file *f, void *to, uint64_t n, int64_t at) {
    counter *c = f->p; uint64_t v;
    if (n < 8) return -L_EINVAL;
    for (;;) {
        lock(&c->l);
        v = c->one && c->v ? 1 : c->v;
        c->v -= v;
        unlock(&c->l);
        if (v) break;
        if (!k_blocking(f)) return -L_EAGAIN;
        if (K_WAIT(&c->q, 0, c->v) < 0) return -RESTART_AGAIN;
    }
    k_wake(&c->q);
    memcpy(to, &v, 8);
    return 8;
}
static int64_t counter_write(k_file *f, const void *p, uint64_t n, int64_t at) {
    counter *c = f->p; uint64_t v;
    if (n < 8) return -L_EINVAL;
    memcpy(&v, p, 8);
    if (v == ~0ull) return -L_EINVAL;
    for (;;) {
        lock(&c->l);
        bool ok = c->v + v >= c->v && c->v + v != ~0ull;
        if (ok) c->v += v;
        unlock(&c->l);
        if (ok) break;
        if (!k_blocking(f)) return -L_EAGAIN;
        if (K_WAIT(&c->q, 0, c->v + v >= c->v && c->v + v != ~0ull) < 0) return -RESTART_AGAIN;
    }
    if (v) k_wake(&c->q);
    return 8;
}
static int counter_poll(k_file *f, k_poll *w) { counter *c = f->p; if (w) w->add(w, &c->q); return (c->v ? P_IN : 0) | (c->v < ~0ull - 1 ? P_OUT : 0); }
static void free_p(k_file *f) { free(f->p); }
static const k_ops counter_ops = { .name = "anon_inode:[eventfd]", .read = counter_read, .write = counter_write, .poll = counter_poll, .close = free_p };

/* ---- timers ---- */
typedef struct { k_lock l; k_queue q; k_timer t; uint64_t next, every, fired; int clock; } alarm_file;
static void alarm_fires(void *arg) {
    alarm_file *a = arg;
    lock(&a->l);
    uint64_t now = k_now();
    if (a->next && a->next <= now) {
        a->fired++;
        if (a->every) { a->fired += (now - a->next) / a->every; a->next += a->every * ((now - a->next) / a->every + 1); } else a->next = 0;
    }
    uint64_t next = a->next;
    if (next) k_timer_set(&a->t, next);
    unlock(&a->l);
    k_wake(&a->q);
}
static int64_t alarm_read(k_file *f, void *to, uint64_t n, int64_t at) {
    alarm_file *a = f->p; uint64_t v;
    if (n < 8) return -L_EINVAL;
    for (;;) {
        lock(&a->l); v = a->fired, a->fired = 0; unlock(&a->l);
        if (v) break;
        if (!k_blocking(f)) return -L_EAGAIN;
        if (K_WAIT(&a->q, 0, a->fired) < 0) return -RESTART_AGAIN;
    }
    memcpy(to, &v, 8);
    return 8;
}
static int alarm_poll(k_file *f, k_poll *w) { alarm_file *a = f->p; if (w) w->add(w, &a->q); return a->fired ? P_IN : 0; }
static void alarm_close(k_file *f) { alarm_file *a = f->p; lock(&a->l); a->next = 0; unlock(&a->l); k_timer_drop(&a->t); free(a); }
static const k_ops alarm_ops = { .name = "anon_inode:[timerfd]", .read = alarm_read, .poll = alarm_poll, .close = alarm_close };
uint64_t k_when(int clock, const int64_t ts[2], bool absolute) {   /* a moment, or 0 for none */
    if (!ts[0] && !ts[1]) return 0;
    if (ts[0] < 0) return 1;
    if (ts[0] > 9000000000ll) return ~0ull >> 1;
    uint64_t v = (uint64_t)ts[0] * 1000000000 + (uint64_t)ts[1];
    if (!absolute) return k_now() + v;
    if (clock != 0 && clock != 8) return v;
    struct timespec w; clock_gettime(CLOCK_REALTIME, &w);
    int64_t d = (int64_t)v - ((int64_t)w.tv_sec * 1000000000 + w.tv_nsec);
    return d <= 0 ? 1 : k_now() + (uint64_t)d;
}
static void alarm_get(alarm_file *a, int64_t out[4]) {
    uint64_t now = k_now(), left = a->next > now ? a->next - now : a->next ? 1 : 0;
    out[0] = (int64_t)(a->every / 1000000000), out[1] = (int64_t)(a->every % 1000000000), out[2] = (int64_t)(left / 1000000000), out[3] = (int64_t)(left % 1000000000);
}

/* ---- signals as a file ---- */
static k_queue signal_q = { K_LOCK_INIT, NULL };
int k_take_signal(k_thread *t, uint64_t set, int64_t info[4]);
void k_signal_arrived(k_process *p) { k_wake(&signal_q); }
static uint64_t signals_there(uint64_t set) { k_thread *t = k_self(); return t ? (atomic_load(&t->pending) | atomic_load(&t->proc->pending)) & set : 0; }
static int64_t signal_read(k_file *f, void *to, uint64_t n, int64_t at) {
    uint64_t set = (uint64_t)f->p, done = 0; int64_t info[4];
    if (n < 128) return -L_EINVAL;
    for (;;) {
        int s;
        while (done + 128 <= n && signals_there(set) && (s = k_take_signal(k_self(), set, info))) {
            uint32_t o[32] = { (uint32_t)s, 0, (uint32_t)info[0], (uint32_t)info[1], (uint32_t)(info[1] >> 32) };
            o[10] = (uint32_t)info[2], o[11] = (uint32_t)info[2];
            memcpy((char *)to + done, o, 128), done += 128;
        }
        if (done) return (int64_t)done;
        if (!k_blocking(f)) return -L_EAGAIN;
        if (K_WAIT(&signal_q, 0, signals_there(set)) < 0) return -RESTART_AGAIN;
    }
}
static int signal_poll(k_file *f, k_poll *w) {
    if (w) w->add(w, &signal_q);
    k_thread *t = k_self();
    return t && signals_there((uint64_t)f->p) ? P_IN : 0;
}
static const k_ops signal_ops = { .name = "anon_inode:[signalfd]", .read = signal_read, .poll = signal_poll };

/* ---- changes to files ---- */
typedef struct change { struct change *next; int32_t wd; uint32_t mask, cookie, len; char name[]; } change;
typedef struct inotify inotify;
typedef struct k_watch { struct k_watch *next; inotify *of; int wd; uint32_t mask; char *path; } k_watch;
struct inotify { k_lock l; k_queue q; change *first, **last; int next_wd; };
static k_lock watch_l = K_LOCK_INIT; static k_watch *watches;
static void tell(inotify *i, int wd, uint32_t mask, uint32_t cookie, const char *name) {
    size_t n = name ? (strlen(name) + 16) & ~15ull : 0;
    change *c = calloc(1, sizeof *c + n);
    c->wd = wd, c->mask = mask, c->cookie = cookie, c->len = (uint32_t)n;
    if (name) strcpy(c->name, name);
    lock(&i->l); *i->last = c, i->last = &c->next; unlock(&i->l);
    k_wake(&i->q);
}
void k_notify(const char *real, uint32_t mask, uint32_t cookie) {
    if (!watches) return;
    const char *slash = strrchr(real, '/'); size_t dir = (size_t)(slash - real);
    bool self = mask & (1024 | 2048);
    lock(&watch_l);
    for (k_watch *w = watches; w; w = w->next) {
        if (!(w->mask & mask & 0xFFF)) continue;
        if (!strcmp(w->path, real) && !(mask & (256 | 512 | 64 | 128))) tell(w->of, w->wd, mask, cookie, NULL);
        else if (!self && strlen(w->path) == dir && !strncmp(w->path, real, dir)) tell(w->of, w->wd, mask, cookie, slash + 1);
    }
    unlock(&watch_l);
}
static int64_t inotify_read(k_file *f, void *to, uint64_t n, int64_t at) {
    inotify *i = f->p; uint64_t done = 0;
    for (;;) {
        lock(&i->l);
        while (i->first && done + 16 + i->first->len <= n) {
            change *c = i->first;
            if (!k_copy((char *)to + done, &c->wd, 16 + c->len)) { unlock(&i->l); return -L_EFAULT; }
            done += 16 + c->len;
            if (!(i->first = c->next)) i->last = &i->first;
            free(c);
        }
        bool more = i->first;
        unlock(&i->l);
        if (done) return (int64_t)done;
        if (more) return -L_EINVAL;
        if (!k_blocking(f)) return -L_EAGAIN;
        if (K_WAIT(&i->q, 0, i->first) < 0) return -RESTART_AGAIN;
    }
}
static int inotify_poll(k_file *f, k_poll *w) { inotify *i = f->p; if (w) w->add(w, &i->q); return i->first ? P_IN : 0; }
static bool drop_watches(inotify *i, int wd) {
    bool any = false;
    lock(&watch_l);
    for (k_watch **p = &watches; *p;) if ((*p)->of == i && (wd < 0 || (*p)->wd == wd)) { k_watch *w = *p; *p = w->next; free(w->path), free(w); any = true; } else p = &(*p)->next;
    unlock(&watch_l);
    return any;
}
static void inotify_close(k_file *f) { inotify *i = f->p; drop_watches(i, -1); while (i->first) { change *c = i->first; i->first = c->next; free(c); } free(i); }
static const k_ops inotify_ops = { .name = "anon_inode:inotify", .read = inotify_read, .poll = inotify_poll, .close = inotify_close };
int64_t k_real_name(uint64_t path, char real[1024]);    /* vfs.c */

int64_t k_event_call(uint64_t nr, const uint64_t *a, bool *mine) {
    k_lock l = K_LOCK_INIT; bool now; uint64_t when;
    *mine = true;
    switch (nr) {
    case 19: { counter *c = calloc(1, sizeof *c); c->l = l, c->v = (uint32_t)a[0], c->one = a[1] & 1; k_queue_init(&c->q); return k_fd_new(k_file_new(&counter_ops, c, 2 | (uint32_t)(a[1] & O_L_NONBLOCK)), a[1] & O_L_CLOEXEC, 0); }
    case 20: { epoll *e = calloc(1, sizeof *e); e->l = l, e->last = &e->first; k_queue_init(&e->q); return k_fd_new(k_file_new(&epoll_ops, e, 2), a[0] & O_L_CLOEXEC, 0); }
    case 21: return epoll_ctl((int)a[0], (int)a[1], (int)a[2], a[3]);
    case 22: case 441: {
        int64_t ts[2] = { (int)a[3] / 1000, (int64_t)((int)a[3] % 1000) * 1000000 };
        when = nr == 441 ? until((int64_t *)a[3], &now) : (int)a[3] < 0 ? until(NULL, &now) : until(ts, &now);
        use_mask(a[4]);
        return epoll_wait((int)a[0], a[1], (int)a[2], when, now);
    }
    case 73: {
        if (a[1] > FDS) return -L_EINVAL;
        when = until((int64_t *)a[2], &now);
        use_mask(a[3]);
        struct l_pollfd small[64], *p = a[1] <= 64 ? small : malloc(sizeof *p * a[1]);
        int64_t r = k_copy(p, (void *)a[0], sizeof *p * a[1]) ? poll_files(p, a[1], when, now) : -L_EFAULT;
        if (r >= 0 && !k_copy((void *)a[0], p, sizeof *p * a[1])) r = -L_EFAULT;
        if (p != small) free(p);
        return r;
    }
    case 72: {                              /* pselect6 */
        int n = (int)MIN(a[0], 1024), k = 0;
        uint64_t in[3][16] = { { 0 } }, out[3][16] = { { 0 } }; size_t bytes = (size_t)((n + 63) / 64) * 8;
        for (int i = 0; i < 3; i++) if (a[1 + i]) memcpy(in[i], (void *)a[1 + i], bytes);
        when = until((int64_t *)a[4], &now);
        if (a[5]) use_mask(*(uint64_t *)a[5]);
        struct l_pollfd p[1024];
        for (int fd = 0; fd < n; fd++) {
            int e = (in[0][fd / 64] >> fd % 64 & 1 ? P_IN : 0) | (in[1][fd / 64] >> fd % 64 & 1 ? P_OUT : 0) | (in[2][fd / 64] >> fd % 64 & 1 ? P_PRI : 0);
            if (e) p[k++] = (struct l_pollfd){ fd, (int16_t)e, 0 };
        }
        int64_t r = poll_files(p, (uint64_t)k, when, now);
        if (r < 0) return r;
        r = 0;
        for (int i = 0; i < k; i++) {
            int s = p[i].revents, fd = p[i].fd;
            if (s & P_NVAL) return -L_EBADF;
            if ((p[i].events & P_IN) && (s & (P_IN | P_HUP | P_ERR))) out[0][fd / 64] |= 1ull << fd % 64, r++;
            if ((p[i].events & P_OUT) && (s & (P_OUT | P_ERR))) out[1][fd / 64] |= 1ull << fd % 64, r++;
            if ((p[i].events & P_PRI) && (s & P_PRI)) out[2][fd / 64] |= 1ull << fd % 64, r++;
        }
        for (int i = 0; i < 3; i++) if (a[1 + i]) memcpy((void *)a[1 + i], out[i], bytes);
        return r;
    }
    case 74: {
        uint64_t set = *(uint64_t *)a[1] & ~(1ull << 8 | 1ull << 18);
        if ((int)a[0] >= 0) { k_file *f = k_fd((int)a[0]); if (!f || f->ops != &signal_ops) { if (f) k_put(f); return -L_EINVAL; } f->p = (void *)set; k_put(f); return (int64_t)a[0]; }
        return k_fd_new(k_file_new(&signal_ops, (void *)set, 2 | (uint32_t)(a[3] & O_L_NONBLOCK)), a[3] & O_L_CLOEXEC, 0);
    }
    case 85: { alarm_file *t = calloc(1, sizeof *t); t->l = l, t->clock = (int)a[0], t->t.fn = alarm_fires, t->t.arg = t; k_queue_init(&t->q); return k_fd_new(k_file_new(&alarm_ops, t, 2 | (uint32_t)(a[1] & O_L_NONBLOCK)), a[1] & O_L_CLOEXEC, 0); }
    case 86: case 87: {
        k_file *f = k_fd((int)a[0]);
        if (!f) return -L_EBADF;
        if (f->ops != &alarm_ops) { k_put(f); return -L_EINVAL; }
        alarm_file *t = f->p; int64_t old[4], new[4] = { 0 };
        bool ok = nr == 87 || k_copy(new, (void *)a[2], 32);
        lock(&t->l);
        alarm_get(t, old);
        if (nr == 86 && ok) { t->fired = 0, t->every = (uint64_t)new[0] * 1000000000 + (uint64_t)new[1], t->next = k_when(t->clock, new + 2, a[1] & 1); k_timer_set(&t->t, t->next); }
        unlock(&t->l);
        k_put(f);
        uint64_t to = nr == 87 ? a[1] : a[3];
        if (!ok || (to && !k_copy((void *)to, old, 32))) return -L_EFAULT;
        return 0;
    }
    case 26: { inotify *i = calloc(1, sizeof *i); i->l = l, i->last = &i->first; k_queue_init(&i->q); return k_fd_new(k_file_new(&inotify_ops, i, (uint32_t)(a[0] & O_L_NONBLOCK)), a[0] & O_L_CLOEXEC, 0); }
    case 27: case 28: {
        k_file *f = k_fd((int)a[0]);
        if (!f) return -L_EBADF;
        if (f->ops != &inotify_ops) { k_put(f); return -L_EINVAL; }
        inotify *i = f->p; int64_t r;
        if (nr == 28) r = drop_watches(i, (int)a[1]) ? (tell(i, (int)a[1], 0x8000, 0, NULL), 0) : -L_EINVAL;
        else {
            char real[1024];
            r = k_real_name(a[1], real);
            if (r >= 0) {
                lock(&watch_l);
                k_watch *w = watches;
                while (w && !(w->of == i && !strcmp(w->path, real))) w = w->next;
                if (w) w->mask = (a[2] & 0x20000000 ? w->mask : 0) | (uint32_t)a[2];
                else { w = calloc(1, sizeof *w); w->of = i, w->wd = ++i->next_wd, w->mask = (uint32_t)a[2], w->path = strdup(real), w->next = watches, watches = w; }
                r = w->wd;
                unlock(&watch_l);
            }
        }
        k_put(f);
        return r;
    }
    }
    *mine = false;
    return 0;
}
