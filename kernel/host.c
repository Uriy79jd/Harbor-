/* Threads of programs on threads of the host. iOS gives an app about a thousand threads, and OpenHarmony has that many, most of them asleep. So a
 * program's thread has its own stack here, and only borrows a host thread while it does something: when it sleeps, the host thread turns to the
 * next one that woke up. What happens in between is all in k_sleep (sleep.c); code that sleeps notices nothing, except that thread-local memory
 * and the host's own idea of the current thread are not the same afterwards. A thread that holds something of its host thread is pinned to it. */
#include "kernel.h"
#include <stdio.h>
#include <sys/mman.h>

enum { STACK = 256 << 10, SPARE = 32, STAY = 4 };           /* STAY: so many host threads wait for work however long it takes */
#define IDLE 3000000000ull

typedef struct k_host { uint64_t sp; pthread_t thread; pthread_cond_t c; k_thread *next; struct k_host *below; void *signal_stack; bool ended; } k_host;
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static k_thread *ready, **ready_end = &ready;
static k_host *idle;                                       /* the last one to become idle first: its caches are warm */
static int hosts, most, sleeping, refused;
static void *spare[SPARE]; static int spares;

void k_switch(uint64_t *from, uint64_t to);                 /* enter.S */
void k_first(void);

static void *stack_new(void) {
    pthread_mutex_lock(&m);
    void *s = spares ? spare[--spares] : NULL;
    pthread_mutex_unlock(&m);
    if (s) return s;
    s = mmap(NULL, STACK + PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (s == MAP_FAILED) return NULL;
    mprotect(s, PAGE, PROT_NONE);
    return s;
}
static void stack_free(void *s) {
    pthread_mutex_lock(&m);
    if (spares < SPARE) spare[spares++] = s, s = NULL;
    pthread_mutex_unlock(&m);
    if (s) munmap(s, STACK + PAGE);
}

/* One turn of a program's thread, on this host thread, until it sleeps or ends. */
static uint64_t used(void) { struct timespec s; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &s); return (uint64_t)s.tv_sec * 1000000000 + (uint64_t)s.tv_nsec; }
void k_used(k_thread *t) { uint64_t c = used(); t->used += c - t->clock, t->clock = c; }
/* What people see move goes first: the main threads of apps and of what puts pictures together. Who only takes notes goes last. */
static __thread int grade;                  /* of this host thread: 1 first, 0 like most, -1 last */
void k_grade(int want) {
    if (want == grade) return;
    grade = want;
#ifdef __APPLE__
    pthread_set_qos_class_self_np(want > 0 ? QOS_CLASS_USER_INTERACTIVE : want < 0 ? QOS_CLASS_UTILITY : QOS_CLASS_USER_INITIATED, 0);
#endif
}
static int grade_of(const k_thread *t) {
    const k_process *p = t->proc;
    if (!strcmp(p->comm, "render_service") || !strcmp(p->comm, "multimodalinput") || strstr(t->name, "VSync")) return 1;
    if (t->tid == p->pid) return p->uid >= 20000000;
    return !strcmp(p->comm, "hilogd") || !strcmp(p->comm, "hiview") ? -1 : 0;
}
static void turn(k_host *h, k_thread *t) {
    k_grade(grade_of(t));
    t->host = h->thread, t->on = h, t->clock = used();
    k_port_thread_begin(t);
    k_switch(&h->sp, t->at);
    k_port_thread_end();
    if (!h->ended) { pthread_mutex_unlock(&t->m); return; }     /* k_doze locked it; from here on another host thread may have it */
    h->ended = false;
    stack_free(t->stack);
    pthread_mutex_destroy(&t->m), pthread_cond_destroy(&t->c);
    free(t);
}
static void *host_main(void *arg) {
    k_host *h = arg;
    h->thread = pthread_self();
    h->signal_stack = k_port_signal_stack();
    pthread_mutex_lock(&m);
    for (;;) {
        k_thread *t = h->next;
        h->next = NULL;
        if (!t && (t = ready) && !(ready = t->next_ready)) ready_end = &ready;
        if (t) {
            pthread_mutex_unlock(&m);
            turn(h, t);
            pthread_mutex_lock(&m);
            continue;
        }
        h->below = idle, idle = h;
        bool late = false;
        while (!h->next && !late) {
            struct timespec s; clock_gettime(CLOCK_REALTIME, &s);
            s.tv_sec += IDLE / 1000000000;
            late = pthread_cond_timedwait(&h->c, &m, &s) != 0 && !h->next && hosts > STAY;
        }
        if (!late) continue;
        k_host **p = &idle;
        while (*p != h) p = &(*p)->below;
        *p = h->below;
        break;
    }
    hosts--;
    pthread_mutex_unlock(&m);
    k_port_signal_stack_end(h->signal_stack);
    pthread_cond_destroy(&h->c);
    free(h);
    return NULL;
}

/* It is to go on, on whichever host thread is free. Without one it waits in the queue until another thread sleeps. */
static void go(k_thread *t) {
    pthread_mutex_lock(&m);
    k_host *h = idle;
    if (h) {
        idle = h->below, h->next = t;
        pthread_cond_signal(&h->c);
        pthread_mutex_unlock(&m);
        return;
    }
    t->next_ready = NULL, *ready_end = t, ready_end = &t->next_ready;
    hosts++;
    if (hosts > most) most = hosts;
    pthread_mutex_unlock(&m);
    h = calloc(1, sizeof *h);
    pthread_cond_init(&h->c, NULL);
    pthread_attr_t a; pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&a, 128 << 10);
#ifdef __APPLE__
    pthread_attr_set_qos_class_np(&a, QOS_CLASS_USER_INITIATED, 0);
#endif
    pthread_t p;
    int e = pthread_create(&p, &a, host_main, h);
    pthread_attr_destroy(&a);
    if (!e) return;
    free(h);
    pthread_mutex_lock(&m);
    int n = --hosts; bool first = !refused++;
    pthread_mutex_unlock(&m);
    if (first) k_say("no more than %d threads: others wait for their turn", n);
}

bool k_host_run(k_thread *t) {
    if (!(t->stack = stack_new())) return false;
    uint64_t *top = (uint64_t *)((char *)t->stack + PAGE + STACK) - 20;       /* what k_switch takes from it: x29, x30 first */
    memset(top, 0, 160);
    top[1] = (uint64_t)k_first;
    t->at = (uint64_t)top;
    go(t);
    return true;
}
void k_host_leave(void) {                   /* the thread is over; its stack is given back from the host thread's own */
    k_thread *t = k_self(); k_host *h = t->on;
    h->ended = true;
    k_switch(&t->at, h->sp);
    __builtin_unreachable();
}

/* ---- sleeping without a host thread. t->m is held, and is again afterwards ---- */
static void nap_over(void *arg) { k_thread *t = arg; pthread_mutex_lock(&t->m); if (t->dozing) k_rouse(t); pthread_mutex_unlock(&t->m); }
bool k_can_doze(const k_thread *t) { return t->on && !t->held && !t->pinned; }
void k_doze(k_thread *t, uint64_t deadline) {
    if (deadline) t->nap.fn = nap_over, t->nap.arg = t, k_timer_set(&t->nap, deadline);
    k_port_keep(t);
    k_used(t);
    t->dozing = true;
    pthread_mutex_lock(&m); sleeping++; pthread_mutex_unlock(&m);
    k_switch(&t->at, ((k_host *)t->on)->sp);
    if (deadline) k_timer_drop(&t->nap);
    pthread_mutex_lock(&t->m);
}
/* Wakes it up from whichever way of waiting for t->c, with t->m held. */
void k_rouse(k_thread *t) {
    if (!t->dozing) { pthread_cond_broadcast(&t->c); return; }
    t->dozing = false;
    pthread_mutex_lock(&m); sleeping--; pthread_mutex_unlock(&m);
    go(t);
}
int k_host_tell(char *text, size_t room) {
    pthread_mutex_lock(&m);
    int n = 0, w = 0;
    for (k_host *h = idle; h; h = h->below) n++;
    for (k_thread *t = ready; t; t = t->next_ready) w++;
    n = snprintf(text, room, "threads: %d of iOS (%d free, at most %d at once), %d asleep without one, %d waiting for one, %d times refused\n", hosts, n, most, sleeping, w, refused);
    pthread_mutex_unlock(&m);
    return n;
}
