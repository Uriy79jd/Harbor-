/* Copies that go on beside what they were copied from.
 * Fork gives a child its parent's addresses, and there is one memory behind each address. So parent, child and further copies take turns: one of
 * them is in, the others are out: they stand still, and what they had in private writable memory is put aside. Most children run another program
 * within a millisecond and nobody notices. For the others a thread here looks whether the one that is in sleeps while another has something to
 * do, and exchanges them. */
#include "kernel.h"
#include <stdlib.h>
#include <time.h>

#define QUANTUM 50000000ull                 /* of one that does not sleep */
#define REST 500000ull                      /* asleep for so long: others may go first */

static pthread_mutex_t groups_m = PTHREAD_MUTEX_INITIALIZER;       /* before every other lock */
static k_memory *groups;                    /* memories with more than one user */
static k_thread *keeper;                    /* the thread that does this; also whom those that are out wait for */
static pthread_mutex_t poke_m = PTHREAD_MUTEX_INITIALIZER;         /* after every other lock */
static pthread_cond_t poke_c = PTHREAD_COND_INITIALIZER;
static bool poked;

void k_share_poke(void) {
    pthread_mutex_lock(&poke_m);
    poked = true;
    pthread_cond_signal(&poke_c);
    pthread_mutex_unlock(&poke_m);
}

static bool wants(k_process *p) {
    bool r = false;
    lock(&k_tasks);
    for (k_thread *t = p->threads; t && !r; t = t->next) r = t->wants;
    unlock(&k_tasks);
    return r;
}
static bool sleeps(k_process *p) {
    bool r = true;
    lock(&k_tasks);
    for (k_thread *t = p->threads; t && r; t = t->next) { pthread_mutex_lock(&t->m); r = t->asleep; pthread_mutex_unlock(&t->m); }
    r = r && p->threads;
    unlock(&k_tasks);
    return r;
}

static bool take_out(k_memory *m, k_process *p) {
    k_thread *none = NULL;
    if (!atomic_compare_exchange_strong(&p->freezer, &none, keeper)) return false;
    lock(&k_tasks);
    for (k_thread *t = p->threads; t; t = t->next) k_interrupt(t);
    unlock(&k_tasks);
    uint64_t until = k_now() + 100000000;
    while (!sleeps(p)) {
        if (atomic_load(&p->leaving) || k_now() > until) { k_thaw(p); return false; }
        struct timespec s = { 0, 20000 }; nanosleep(&s, NULL);
    }
    p->away = k_save_memory(m, p);
    m->live = NULL;
    return true;
}
static void bring_in(k_memory *m, k_process *p) {
    k_restore_memory(m, p->away);
    p->away = NULL, p->since = k_now(), m->live = p, m->rests = 0;
    k_thaw(p);
}

/* When to look at this memory again; 0: when something happens. */
static uint64_t look(k_memory *m) {
    k_process *p = m->live, *next = NULL;
    for (k_saved *s = m->out; s; s = s->next) if ((!p && m->sharers == 1) || wants(s->owner)) if (!next || s->owner->since < next->since) next = s->owner;
    if (!next) return 0;
    if (p) {
        uint64_t now = k_now();
        if (!sleeps(p)) m->rests = 0; else if (!m->rests) m->rests = now;
        /* An exchange that takes long must be worth it: most of the time has to be left for the programs. */
        if (p->pins || !((m->rests && now - m->rests >= MAX(REST, m->cost / 4)) || now - p->since >= MAX(QUANTUM, m->cost * 8))) return now + REST;
        if (!take_out(m, p)) return k_now() + REST;
        bring_in(m, next);
        m->cost = k_now() - now;
        return k_now() + REST;
    }
    bring_in(m, next);
    return m->out ? k_now() + REST : 0;
}

static void *keep(void *unused) {
    k_port_thread_begin(keeper);
    for (;;) {
        uint64_t when = 0;
        pthread_mutex_lock(&groups_m);
        for (k_memory **q = &groups, *m; (m = *q);) {
            uint64_t w = look(m);
            if (w && (!when || w < when)) when = w;
            if (m->sharers > 1 || (m->sharers == 1 && !m->live)) { q = &m->next_shared; continue; }
            if (m->live) m->live->sharing = NULL;
            m->live = NULL, m->sharers = 0, *q = m->next_shared;
            k_memory_put(m);
        }
        pthread_mutex_unlock(&groups_m);
        pthread_mutex_lock(&poke_m);
        if (!poked && !when) pthread_cond_wait(&poke_c, &poke_m);
        else if (!poked) {
            uint64_t now = k_now(), left = when > now ? when - now : 0;
            struct timespec s; clock_gettime(CLOCK_REALTIME, &s);
            left += (uint64_t)s.tv_nsec;
            s.tv_sec += (time_t)(left / 1000000000), s.tv_nsec = (long)(left % 1000000000);
            pthread_cond_timedwait(&poke_c, &poke_m, &s);
        }
        poked = false;
        pthread_mutex_unlock(&poke_m);
    }
    return NULL;
}
static void start(void) {
    keeper = k_thread_new(calloc(1, sizeof(k_process)));
    pthread_t h; pthread_create(&h, NULL, keep, NULL); pthread_detach(h);
}

/* p stands still for its thread that forks, and its memory is saved: from here on it is c's. */
void k_share(k_process *p, k_process *c, k_saved *saved) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, start);
    k_memory *m = p->mem;
    pthread_mutex_lock(&groups_m);
    if (!m->sharers) { m->sharers = 1, atomic_fetch_add(&m->refs, 1), m->next_shared = groups, groups = m; }
    p->sharing = c->sharing = m, m->sharers++;
    p->away = saved, m->live = c, m->rests = 0;
    c->since = k_now();
    atomic_store(&p->freezer, keeper);
    pthread_mutex_unlock(&groups_m);
}

/* p ends, or has other memory now. */
void k_share_leave(k_process *p) {
    k_memory *m = p->sharing;
    if (!m) return;
    atomic_store(&p->leaving, true);
    pthread_mutex_lock(&groups_m);
    if (p->sharing) {
        p->sharing = NULL, m->sharers--;
        if (m->live == p) m->live = NULL;
        if (p->away) { k_forget_saved(m, p->away); p->away = NULL; }
    }
    atomic_store(&p->leaving, false);
    pthread_mutex_unlock(&groups_m);
    k_share_poke();
}
