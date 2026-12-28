/* Futexes: waiting until somebody says that a number in memory changed. The address is enough to know which: everybody shares one address
 * space. Only memory shared by two programs has two addresses, and is known by what it is a part of. */
#include "kernel.h"

typedef struct waiter { const void *obj; uint64_t at; uint32_t bits; k_thread *t; bool gone; struct waiter *next, **prev; } waiter;
static struct { k_lock l; waiter *first; } table[1024];
static bool ready;
__attribute__((constructor)) static void init(void) { for (size_t i = 0; i < LEN(table); i++) { k_lock l = K_LOCK_INIT; table[i].l = l; } ready = true; }

typedef struct { const void *obj; uint64_t at; } key;
static key key_of(uint64_t at, bool private) {
    k_region r;
    if (!private && k_region_find(PROC->mem, at, &r) && r.shared && r.obj) return (key){ r.obj, at - r.at + r.off };
    return (key){ NULL, at };
}
static uint32_t bucket(key k) { uint64_t x = (k.at >> 2) * 0x9E3779B97F4A7C15ull ^ (uint64_t)k.obj * 31; return (uint32_t)(x >> 40) % LEN(table); }
static void unlink_waiter(waiter *w) { *w->prev = w->next; if (w->next) w->next->prev = w->prev; }
static void link_waiter(waiter *w, uint32_t b) {           /* at the end: first come, first served */
    waiter **p = &table[b].first;
    while (*p) p = &(*p)->next;
    w->prev = p, w->next = NULL, *p = w;
}

/* A process and its copy have different memory at the same address. */
static bool other(const waiter *w) { k_process *p = w->t->proc, *me = PROC; return !w->obj && p != me && p->sharing && me->sharing; }

static int wake(key k, int n, uint32_t bits) {
    uint32_t b = bucket(k); int done = 0;
    lock(&table[b].l);
    for (waiter *w = table[b].first, *x; w && done < n; w = x) {
        x = w->next;
        if (w->at != k.at || w->obj != k.obj || !(w->bits & bits) || other(w)) continue;
        unlink_waiter(w);
        k_thread *t = w->t;
        /* From when gone is set, w may be on a stack that is used for something else; the thread itself cannot end before it is woken. */
        pthread_mutex_lock(&t->m);
        w->gone = true, t->woken = true;
        pthread_cond_signal(&t->c);
        pthread_mutex_unlock(&t->m);
        done++;
    }
    unlock(&table[b].l);
    return done;
}
void k_futex_wake(uint64_t at, int n) {
    wake((key){ NULL, at }, n, ~0u);
    key k = key_of(at, false);
    if (k.obj) wake(k, n, ~0u);
}

static bool read32(uint64_t at, uint32_t *v) { return k_copy(v, (void *)at, 4); }

static int64_t wait_at(uint64_t at, uint32_t val, uint32_t bits, uint64_t deadline, bool private) {
    k_thread *t = k_self();
    key k = key_of(at, private);
    waiter w = { .obj = k.obj, .at = k.at, .bits = bits, .t = t };
    uint32_t b = bucket(k), now;
    if (!bits) return -L_EINVAL;
    lock(&table[b].l);
    t->woken = false;
    if (!read32(at, &now)) { unlock(&table[b].l); return -L_EFAULT; }
    if (now != val) { unlock(&table[b].l); return -L_EAGAIN; }
    link_waiter(&w, b);
    unlock(&table[b].l);
    int r = 0;
    while (!w.gone && !(r = k_sleep(deadline))) { }
    /* It may have been moved to another place meanwhile. */
    for (;;) {
        k.at = w.at, k.obj = w.obj, b = bucket(k);
        lock(&table[b].l);
        if (w.at == k.at && w.obj == k.obj) break;
        unlock(&table[b].l);
    }
    bool gone = w.gone;
    if (!gone) unlink_waiter(&w);
    unlock(&table[b].l);
    if (gone) return 0;
    if (r == -L_ETIMEDOUT) return r;
    t->deadline = deadline;                 /* the same moment, when the call is done again */
    return -RESTART_AGAIN;
}

/* ---- locks that the kernel knows the owner of; the word holds the owner's number ---- */
#define OWNED 0x80000000u
static int64_t lock_pi(uint64_t at, uint64_t deadline, bool try, bool private) {
    uint32_t me = (uint32_t)k_self()->tid;
    _Atomic uint32_t *w = (_Atomic uint32_t *)at;
    for (;;) {
        uint32_t v = 0;
        if (atomic_compare_exchange_strong(w, &v, me)) return 0;
        if ((v & 0x3FFFFFFF) == me) return -35;
        if (!(v & 0x3FFFFFFF)) { if (atomic_compare_exchange_strong(w, &v, me | (v & OWNED))) return 0; continue; }
        if (try) return -L_EAGAIN;
        if (!(v & OWNED) && !atomic_compare_exchange_strong(w, &v, v | OWNED)) continue;
        int64_t r = wait_at(at, v | OWNED, ~0u, deadline, private);
        if (r && r != -L_EAGAIN) return r;
    }
}
static int64_t unlock_pi(uint64_t at, bool private) {
    atomic_store((_Atomic uint32_t *)at, 0);
    wake(key_of(at, private), 1, ~0u);
    return 0;
}

int64_t k_futex(uint64_t at, uint64_t op, uint64_t val, uint64_t arg, uint64_t at2, uint64_t val3) {
    bool private = op & 128; int cmd = (int)(op & 127);
    k_thread *t = k_self();
    uint64_t deadline = 0;
    if (at % 4) return -L_EINVAL;
    if (arg && (cmd == 0 || cmd == 9 || cmd == 6 || cmd == 13 || cmd == 11)) {
        if (t->deadline) deadline = t->deadline;
        else {
            const int64_t *s = (int64_t *)arg;
            if (s[0] < 0 || (uint64_t)s[1] >= 1000000000) return s[0] < 0 && cmd != 0 ? -L_ETIMEDOUT : -L_EINVAL;
            uint64_t v = s[0] > 4000000000ll ? 0 : (uint64_t)s[0] * 1000000000 + (uint64_t)s[1];
            if (v || s[0] == 0) {
                if (cmd == 0) deadline = k_now() + v;
                else if ((op & 256) || cmd == 6) {      /* by the clock on the wall */
                    struct timespec w; clock_gettime(CLOCK_REALTIME, &w);
                    int64_t d = (int64_t)v - ((int64_t)w.tv_sec * 1000000000 + w.tv_nsec);
                    deadline = d <= 0 ? 1 : k_now() + (uint64_t)d;
                } else deadline = v ? v : 1;
            }
        }
    }
    switch (cmd) {
    case 0: return wait_at(at, (uint32_t)val, ~0u, deadline, private);
    case 9: return wait_at(at, (uint32_t)val, (uint32_t)val3, deadline, private);
    case 1: return wake(key_of(at, private), (int)val, ~0u);
    case 10: return val3 ? wake(key_of(at, private), (int)val, (uint32_t)val3) : -L_EINVAL;
    case 3: case 4: {                       /* requeue */
        key k = key_of(at, private), k2 = key_of(at2, private);
        if (cmd == 4) { uint32_t now; if (!read32(at, &now)) return -L_EFAULT; if (now != (uint32_t)val3) return -L_EAGAIN; }
        int n = wake(k, (int)val, ~0u), most = (int)arg;
        uint32_t b = bucket(k), c = bucket(k2);
        if (k.at == k2.at && k.obj == k2.obj) return n;
        lock(&table[MIN(b, c)].l);
        if (b != c) lock(&table[MAX(b, c)].l);
        for (waiter *w = table[b].first, *x; w && most > 0; w = x) {
            x = w->next;
            if (w->at != k.at || w->obj != k.obj || other(w)) continue;
            unlink_waiter(w);
            w->at = k2.at, w->obj = k2.obj;
            link_waiter(w, c);
            n++, most--;
        }
        if (b != c) unlock(&table[MAX(b, c)].l);
        unlock(&table[MIN(b, c)].l);
        return n;
    }
    case 5: {                               /* wake_op: change the second word, wake at the first, and maybe at the second */
        uint32_t e = (uint32_t)val3, o = e >> 28 & 7, how = e >> 24 & 15; int32_t x = (int32_t)(e << 8) >> 20, y = (int32_t)(e << 20) >> 20;
        if (e >> 31) x = 1 << (x & 31);
        _Atomic uint32_t *w = (_Atomic uint32_t *)at2;
        uint32_t old = atomic_load(w), new;
        do new = o == 0 ? (uint32_t)x : o == 1 ? old + (uint32_t)x : o == 2 ? old | (uint32_t)x : o == 3 ? old & ~(uint32_t)x : old ^ (uint32_t)x; while (!atomic_compare_exchange_weak(w, &old, new));
        int n = wake(key_of(at, private), (int)val, ~0u); int32_t v = (int32_t)old;
        if (how == 0 ? v == y : how == 1 ? v != y : how == 2 ? v < y : how == 3 ? v <= y : how == 4 ? v > y : v >= y) n += wake(key_of(at2, private), (int)arg, ~0u);
        return n;
    }
    case 6: case 13: return lock_pi(at, deadline, false, private);
    case 7: return unlock_pi(at, private);
    case 8: return lock_pi(at, 0, true, private);
    }
    k_missing("futex", (uint64_t)cmd, 0);
    return -L_ENOSYS;
}
