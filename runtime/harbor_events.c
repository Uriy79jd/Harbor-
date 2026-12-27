/* Waiting for many things at once, and things to wait for: epoll, eventfd, timerfd, signalfd. */
#include "harbor_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define P(i) ((void *)(uintptr_t)a[i])

typedef struct { int fd; hb_file *file; uint32_t events; uint64_t data; bool spent; } watch;
struct hb_event {
    pthread_mutex_t lock;
    uint64_t count;                         /* eventfd */
    bool semaphore;
    int64_t next, every;                    /* timerfd: nanoseconds, 0 for not set */
    int clock;
    uint64_t mask;                          /* signalfd */
    watch *list;                            /* epoll; the files are not held, so that closing one still closes it */
    int n, cap;
    struct hb_event *more;                  /* every epoll there is */
};
static hb_event *epolls;
static pthread_mutex_t epolls_lock = PTHREAD_MUTEX_INITIALIZER;

static int64_t now_ns(int c)
{
    struct timespec t;
    clock_gettime(c == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000ll + t.tv_nsec;
}

static hb_file *event_new(hb_kind kind)
{
    hb_event *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    pthread_mutex_init(&e->lock, NULL);
    hb_file *f = hb_file_new(kind, -1);
    if (!f) { free(e); return NULL; }
    f->event = e;
    if (kind == HB_EPOLL) {
        pthread_mutex_lock(&epolls_lock);
        e->more = epolls;
        epolls = e;
        pthread_mutex_unlock(&epolls_lock);
    }
    return f;
}

/* A file has been closed for the last time; it is about to be freed. */
void hb_event_forget(hb_file *f)
{
    pthread_mutex_lock(&epolls_lock);
    for (hb_event *e = epolls; e; e = e->more)
        for (int i = 0; i < e->n; i++) if (e->list[i].file == f) e->list[i--] = e->list[--e->n];
    if (f->kind == HB_EPOLL)
        for (hb_event **q = &epolls; *q; q = &(*q)->more) if (*q == f->event) { *q = f->event->more; break; }
    pthread_mutex_unlock(&epolls_lock);
    if (f->event) { free(f->event->list); pthread_mutex_destroy(&f->event->lock); free(f->event); }
}

static uint64_t signals_for(const hb_event *e) { return (hb_self->proc->pending | hb_self->pending) & e->mask; }

static int64_t timer_fired(hb_event *e, bool take)
{
    int64_t n = 0;
    pthread_mutex_lock(&e->lock);
    int64_t t = now_ns(e->clock);
    if (e->next && t >= e->next) {
        n = e->every ? (t - e->next) / e->every + 1 : 1;
        if (take) e->next = e->every ? e->next + n * e->every : 0;
    }
    pthread_mutex_unlock(&e->lock);
    return n;
}

/* What is ready now, for files that are not the host's. */
static short ready_now(hb_file *f, short want)
{
    short r = 0;
    switch (f->kind) {
    case HB_EVENT: r = (short)((f->event->count ? 1 : 0) | (f->event->count < UINT64_MAX - 1 ? 4 : 0)); break;
    case HB_TIMER: r = timer_fired(f->event, false) ? 1 : 0; break;
    case HB_SIGNALS: r = signals_for(f->event) ? 1 : 0; break;
    case HB_EPOLL: case HB_EMPTY: r = f->kind == HB_EMPTY; break;
    case HB_BINDER: r = hb_binder_ready(f) ? 1 : 0; break;
    case HB_OUTPUT: case HB_LOG: r = 4; break;
    default: r = 5;
    }
    return r & want;
}

/* Wait until something is ready or left runs out (milliseconds; negative: for ever). Returns how many are, or an error. */
int hb_poll_files(hb_file **f, const short *want, short *got, int n, int64_t left)
{
    struct pollfd *p = calloc((size_t)n + 1, sizeof *p);
    int64_t end = left < 0 ? INT64_MAX : now_ns(1) + left * 1000000;
    int result;
    if (!p) return -L_ENOMEM;
    for (;;) {
        int ready = 0, longest = 50;            /* in steps, for the reason given at hb_wait_readable */
        for (int i = 0; i < n; i++) {
            got[i] = 0;
            p[i] = (struct pollfd){ f[i] && f[i]->kind == HB_HOST ? f[i]->host : -1, want[i] & 0x1f, 0 };
            if (!f[i] || f[i]->kind == HB_HOST) continue;
            got[i] = ready_now(f[i], want[i]);
            ready += !!got[i];
            if (f[i]->kind == HB_EVENT || f[i]->kind == HB_SIGNALS || f[i]->kind == HB_BINDER) longest = 4;
            if (f[i]->kind == HB_TIMER) {
                pthread_mutex_lock(&f[i]->event->lock);
                int64_t ms = f[i]->event->next ? (f[i]->event->next - now_ns(f[i]->event->clock)) / 1000000 + 1 : 50;
                pthread_mutex_unlock(&f[i]->event->lock);
                if (ms < longest) longest = ms < 0 ? 0 : (int)ms;
            }
        }
        int64_t rest = end == INT64_MAX ? 50 : (end - now_ns(1) + 999999) / 1000000;
        if (rest < longest) longest = rest < 0 ? 0 : (int)rest;
        int r = poll(p, (nfds_t)n, ready ? 0 : longest);
        if (r < 0 && errno != EINTR) { result = (int)hb_errno(errno); break; }
        if (r > 0) for (int i = 0; i < n; i++) if (p[i].fd >= 0) { got[i] = p[i].revents & 0x3f; ready += !!got[i]; }
        if (ready) { result = ready; break; }
        if (end != INT64_MAX && now_ns(1) >= end) { result = 0; break; }
        if (hb_interrupted()) { result = -L_EINTR; break; }
    }
    free(p);
    return result;
}

static int64_t epoll_ctl(uint64_t ep, uint64_t op, uint64_t fd, const uint64_t *ev)
{
    hb_file *e = hb_file_get(ep), *f = hb_file_get(fd);
    int64_t r = -L_EBADF;
    if (e && f) {
        r = e->kind != HB_EPOLL || e == f ? -L_EINVAL : 0;
        pthread_mutex_lock(&epolls_lock);
        if (!r) {
            hb_event *v = e->event;
            int i = 0;
            while (i < v->n && (v->list[i].fd != (int)fd || v->list[i].file != f)) i++;
            if (op == 1) {
                if (i < v->n) r = -L_EEXIST;
                else if (v->n == v->cap) {
                    int cap = v->cap ? v->cap * 2 : 16;
                    watch *l = realloc(v->list, (size_t)cap * sizeof *l);
                    if (l) v->list = l, v->cap = cap; else r = -L_ENOMEM;
                }
                if (!r) v->list[v->n++] = (watch){ (int)fd, f, (uint32_t)ev[0], ev[1], false };
            } else if (i == v->n) r = -L_ENOENT;
            else if (op == 2) v->list[i] = v->list[--v->n];
            else if (op == 3) v->list[i].events = (uint32_t)ev[0], v->list[i].data = ev[1], v->list[i].spent = false;
            else r = -L_EINVAL;
        }
        pthread_mutex_unlock(&epolls_lock);
    }
    hb_file_put(e);
    hb_file_put(f);
    return r;
}

static int64_t epoll_wait(uint64_t ep, uint64_t *out, int max, int64_t left, const uint64_t *mask)
{
    hb_file *e = hb_file_get(ep);
    if (!e || e->kind != HB_EPOLL || max < 1) { int64_t r = e ? -L_EINVAL : -L_EBADF; hb_file_put(e); return r; }
    uint64_t was = hb_self->blocked;
    if (mask) hb_self->blocked = *mask;
    int64_t end = left < 0 ? INT64_MAX : now_ns(1) + left * 1000000, r = 0;
    for (;;) {
        /* What is watched can change while we wait, so look again now and then. */
        pthread_mutex_lock(&epolls_lock);
        int n = 0, m = e->event->n;
        hb_file **f = calloc((size_t)m + 1, sizeof *f);
        short *want = calloc((size_t)m + 1, sizeof *want), *got = calloc((size_t)m + 1, sizeof *got);
        watch *w = calloc((size_t)m + 1, sizeof *w);
        for (int i = 0; i < m; i++) {
            if (e->event->list[i].spent || !hb_file_try_hold(e->event->list[i].file)) continue;
            w[n] = e->event->list[i];
            f[n] = w[n].file;
            n++;
        }
        pthread_mutex_unlock(&epolls_lock);
        for (int i = 0; i < n; i++) want[i] = (short)(w[i].events & 0x7);
        int64_t rest = end == INT64_MAX ? 200 : (end - now_ns(1)) / 1000000;
        int k = hb_poll_files(f, want, got, n, rest < 0 ? 0 : rest > 200 ? 200 : rest);
        for (int i = 0; i < n; i++) {
            if (k > 0 && r < max && got[i]) {
                out[r * 2] = (uint32_t)(got[i] & 0x1f);
                out[r * 2 + 1] = w[i].data;
                r++;
                if (w[i].events & 1u << 30) {       /* EPOLLONESHOT */
                    pthread_mutex_lock(&epolls_lock);
                    for (int j = 0; j < e->event->n; j++) if (e->event->list[j].fd == w[i].fd && e->event->list[j].file == w[i].file) e->event->list[j].spent = true;
                    pthread_mutex_unlock(&epolls_lock);
                }
            }
            hb_file_put(f[i]);
        }
        free(f), free(want), free(got), free(w);
        if (r) break;
        if (k < 0) { r = k; break; }
        if (end != INT64_MAX && now_ns(1) >= end) break;
    }
    if (mask) hb_self->blocked = was;
    hb_file_put(e);
    return r;
}

/* read() on one of these. */
int64_t hb_event_read(hb_file *f, void *to, uint64_t len)
{
    short want = 1, got;
    hb_event *e = f->event;
    for (;;) {
        if (f->kind == HB_SIGNALS && len >= 128) {
            uint64_t s = signals_for(e);
            if (s) {
                uint32_t *o = to;
                int sig = __builtin_ctzll(s) + 1;
                pthread_mutex_lock(&hb_lock);
                hb_self->proc->pending &= ~(1ull << (sig - 1));
                hb_self->pending &= ~(1ull << (sig - 1));
                pthread_mutex_unlock(&hb_lock);
                memset(o, 0, 128);
                o[0] = (uint32_t)sig;
                return 128;
            }
        } else if (len >= 8) {
            uint64_t v = 0;
            if (f->kind == HB_TIMER) v = (uint64_t)timer_fired(e, true);
            else {
                pthread_mutex_lock(&e->lock);
                if ((v = e->count)) { if (e->semaphore) v = 1; e->count -= v; }
                pthread_mutex_unlock(&e->lock);
            }
            if (v) { memcpy(to, &v, 8); return 8; }
        } else return -L_EINVAL;
        if (f->nonblock) return -L_EAGAIN;
        int r = hb_poll_files(&f, &want, &got, 1, -1);
        if (r < 0) return r;
    }
}

int64_t hb_event_write(hb_file *f, const void *from, uint64_t len)
{
    uint64_t v;
    if (f->kind != HB_EVENT || len < 8) return -L_EINVAL;
    memcpy(&v, from, 8);
    pthread_mutex_lock(&f->event->lock);
    f->event->count += v;
    pthread_mutex_unlock(&f->event->lock);
    return 8;
}

static int64_t add(hb_file *f, uint64_t flags)
{
    if (f) f->nonblock = flags & 04000;
    return hb_fd_new(f, flags & 02000000, 0);
}

static void timer_state(hb_event *e, int64_t o[4])
{
    int64_t left = e->next ? e->next - now_ns(e->clock) : 0;
    if (e->next && left < 1) left = 1;
    o[0] = e->every / 1000000000, o[1] = e->every % 1000000000, o[2] = left / 1000000000, o[3] = left % 1000000000;
}

int64_t hb_events_call(uint64_t nr, const uint64_t *a)
{
    hb_file *f;
    switch (nr) {
    case 19:                                                         /* eventfd2 */
        if ((f = event_new(HB_EVENT))) f->event->count = (uint32_t)a[0], f->event->semaphore = a[1] & 1;
        return add(f, a[1]);
    case 20: return add(event_new(HB_EPOLL), a[0]);                  /* epoll_create1 */
    case 21: return epoll_ctl(a[0], a[1], a[2], P(3));
    case 22: return epoll_wait(a[0], P(1), (int)a[2], (int)a[3], P(4));
    case 74:                                                         /* signalfd4 */
        if ((int)a[0] >= 0) {
            if (!(f = hb_file_get(a[0])) || f->kind != HB_SIGNALS) { hb_file_put(f); return -L_EINVAL; }
            f->event->mask = *(uint64_t *)P(1);
            hb_file_put(f);
            return (int64_t)a[0];
        }
        if ((f = event_new(HB_SIGNALS))) f->event->mask = *(uint64_t *)P(1);
        return add(f, a[3]);
    case 85:                                                         /* timerfd_create */
        if ((f = event_new(HB_TIMER))) f->event->clock = (int)a[0];
        return add(f, a[1]);
    case 86: case 87: {                                              /* timerfd_settime, timerfd_gettime */
        if (!(f = hb_file_get(a[0]))) return -L_EBADF;
        if (f->kind != HB_TIMER) { hb_file_put(f); return -L_EINVAL; }
        hb_event *e = f->event;
        pthread_mutex_lock(&e->lock);
        int64_t old[4];
        timer_state(e, old);
        if (nr == 86) {
            const int64_t *v = P(2);
            int64_t first = v[2] * 1000000000 + v[3];
            e->every = v[0] * 1000000000 + v[1];
            e->next = !first ? 0 : a[1] & 1 ? first : now_ns(e->clock) + first;
        }
        pthread_mutex_unlock(&e->lock);
        int64_t *to = nr == 86 ? P(3) : P(1);
        if (to) memcpy(to, old, sizeof old);
        hb_file_put(f);
        return 0;
    }
    }
    return HB_NOT_MINE;
}
