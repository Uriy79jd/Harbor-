/* Waiting: threads that wait for something, and things that happen at a time. */
#include "kernel.h"
#include <errno.h>
#include <stdlib.h>
#include <time.h>

/* HARBOR_SLOW=5 lets time pass five times as slowly: for trying the system on a machine that has to emulate the processor, where its watchdogs
 * would otherwise end services that are only slow. */
static uint64_t slow = 1, began, began_wall;
uint64_t k_now(void) {
#ifdef __APPLE__
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    uint64_t now = (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
    if (!began) {
        const char *s = getenv("HARBOR_SLOW");
        began_wall = k_wall(), slow = s && atoi(s) > 0 ? (uint64_t)atoi(s) : 1, began = now;
    }
    return began + (now - began) / slow;
#endif
}
uint64_t k_wall(void) {
    if (began_wall && slow > 1) return began_wall + k_now() - began;
    struct timespec t; clock_gettime(CLOCK_REALTIME, &t);
    return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
}

void k_queue_init(k_queue *q) { k_lock l = K_LOCK_INIT; q->l = l; q->first = NULL; }
void k_queue_add(k_queue *q, k_waiter *w) {
    lock(&q->l);
    w->q = q, w->next = q->first, w->prev = &q->first;
    if (q->first) q->first->prev = &w->next;
    q->first = w;
    unlock(&q->l);
}
void k_queue_del(k_waiter *w) {
    if (!w->q) return;
    lock(&w->q->l);
    *w->prev = w->next;
    if (w->next) w->next->prev = w->prev;
    unlock(&w->q->l);
    w->q = NULL;
}
void k_wake(k_queue *q) {
    lock(&q->l);
    for (k_waiter *w = q->first, *n; w; w = n) { n = w->next; w->fn(w); }
    unlock(&q->l);
}
void k_wake_thread(k_thread *t) {
    pthread_mutex_lock(&t->m);
    t->woken = true;
    k_rouse(t);
    pthread_mutex_unlock(&t->m);
}
void k_wake_waiter(k_waiter *w) { k_wake_thread(w->arg); }

/* With t->m held. A sleep that is not over soon gives the host thread away; one that has an end may be a short one, and is given a moment. */
static void wait_until(k_thread *t, uint64_t deadline, uint64_t from) {
    enum { MOMENT = 20000000 };
    if (k_can_doze(t)) {
        uint64_t now = deadline ? k_now() : 0;
        if (!deadline || (now >= from + MOMENT && deadline > now + MOMENT / 4)) { k_doze(t, deadline); return; }
        if (deadline > from + MOMENT && now < from + MOMENT) deadline = from + MOMENT;
    }
    if (t->on) k_used(t);
    if (!deadline) { pthread_cond_wait(&t->c, &t->m); return; }
    uint64_t now = k_now(), left = deadline > now ? deadline - now : 0;
#ifdef __APPLE__
    struct timespec s = { (time_t)(left / 1000000000), (long)(left % 1000000000) };
    pthread_cond_timedwait_relative_np(&t->c, &t->m, &s);
#else
    struct timespec s; clock_gettime(CLOCK_REALTIME, &s);
    left = left * slow + (uint64_t)s.tv_nsec;
    s.tv_sec += (time_t)(left / 1000000000), s.tv_nsec = (long)(left % 1000000000);
    pthread_cond_timedwait(&t->c, &t->m, &s);
#endif
}

static bool frozen(k_thread *t) { k_thread *f = atomic_load(&t->proc->freezer); return f && f != t; }

/* Stand still, with t->m held, while somebody has the process to itself. */
static void stand(k_thread *t) {
    while (frozen(t)) {
        if (!t->wants) { t->wants = true; k_share_poke(); }
        if (!t->asleep) { t->asleep = true; pthread_cond_broadcast(&t->c); }
        pthread_cond_wait(&t->c, &t->m);
    }
    t->asleep = t->wants = false;
}

int k_sleep(uint64_t deadline) {
    k_thread *t = k_self();
    int r = 0;
    uint64_t from = deadline ? k_now() : 0;
    pthread_mutex_lock(&t->m);
    while (!t->woken) {
        if (k_must_stop(t)) { r = -L_EINTR; break; }
        if (deadline && k_now() >= deadline) { r = -L_ETIMEDOUT; break; }
        if (!t->asleep) { t->asleep = true; if (frozen(t)) pthread_cond_broadcast(&t->c); }
        wait_until(t, deadline, from);
    }
    if (frozen(t)) stand(t);
    t->asleep = false;
    if (!r) t->woken = false;
    pthread_mutex_unlock(&t->m);
    return r;
}

void k_park(k_thread *t) {
    pthread_mutex_lock(&t->m);
    stand(t);
    pthread_mutex_unlock(&t->m);
}

/* ---- times ---- */
static k_lock timers = K_LOCK_INIT;
static k_timer *first, *running;
static pthread_mutex_t tm = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t tc = PTHREAD_COND_INITIALIZER;
static bool poked;

static void *timer_thread(void *unused) {
    for (;;) {
        k_lock_host(&timers);
        k_timer *t = first;
        uint64_t now = k_now();
        if (t && t->when <= now) {
            first = t->next, t->on = false, running = t;
            void (*fn)(void *) = t->fn; void *arg = t->arg;
            k_unlock_host(&timers);
            fn(arg);
            k_lock_host(&timers);
            running = NULL;
            k_unlock_host(&timers);
            continue;
        }
        uint64_t when = t ? t->when : 0;
        k_unlock_host(&timers);
        pthread_mutex_lock(&tm);
        if (!poked) {
            struct timespec s;
            if (!when) pthread_cond_wait(&tc, &tm);
            else {
#ifdef __APPLE__
                uint64_t left = when - now;
                s.tv_sec = (time_t)(left / 1000000000), s.tv_nsec = (long)(left % 1000000000);
                pthread_cond_timedwait_relative_np(&tc, &tm, &s);
#else
                clock_gettime(CLOCK_REALTIME, &s);
                uint64_t left = (when - now) * slow + (uint64_t)s.tv_nsec;
                s.tv_sec += (time_t)(left / 1000000000), s.tv_nsec = (long)(left % 1000000000);
                pthread_cond_timedwait(&tc, &tm, &s);
#endif
            }
        }
        poked = false;
        pthread_mutex_unlock(&tm);
    }
    return NULL;
}
static pthread_once_t once = PTHREAD_ONCE_INIT;
static void start(void) { pthread_t p; pthread_create(&p, NULL, timer_thread, NULL); pthread_detach(p); }

void k_timer_set(k_timer *t, uint64_t when) {
    pthread_once(&once, start);
    lock(&timers);
    if (t->on) { k_timer **p = &first; while (*p != t) p = &(*p)->next; *p = t->next; t->on = false; }
    bool poke = false;
    if (when) {
        k_timer **p = &first;
        while (*p && (*p)->when <= when) p = &(*p)->next;
        t->when = when, t->next = *p, *p = t, t->on = true;
        poke = first == t;
    }
    unlock(&timers);
    if (poke) { pthread_mutex_lock(&tm); poked = true; pthread_cond_signal(&tc); pthread_mutex_unlock(&tm); }
}
void k_timer_drop(k_timer *t) {
    k_timer_set(t, 0);
    for (;;) {
        lock(&timers);
        bool busy = running == t;
        unlock(&timers);
        if (!busy) return;
        struct timespec s = { 0, 100000 }; nanosleep(&s, NULL);
    }
}
