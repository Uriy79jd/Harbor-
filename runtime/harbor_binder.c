/*
 * Binder: how HarmonyOS's programs call each other. In Linux it is a driver that copies a message from one process into memory the other
 * has set aside for it, and changes the objects in it: what is an object to one side is a number (a handle) to the other. Here every
 * program is in the same address space, so the copying is a memcpy; the rest follows the driver's protocol.
 *
 * Simplification: an object that was once given away is kept by its owner until the owner ends.
 */
#include "harbor_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

enum {
    BC_TRANSACTION = 0x40406300, BC_REPLY = 0x40406301, BC_FREE_BUFFER = 0x40086303, BC_INCREFS = 0x40046304, BC_ACQUIRE = 0x40046305,
    BC_RELEASE = 0x40046306, BC_DECREFS = 0x40046307, BC_INCREFS_DONE = 0x40106308, BC_ACQUIRE_DONE = 0x40106309, BC_REGISTER_LOOPER = 0x630b,
    BC_ENTER_LOOPER = 0x630c, BC_EXIT_LOOPER = 0x630d, BC_REQUEST_DEATH = 0x400c630e, BC_CLEAR_DEATH = 0x400c630f, BC_DEAD_BINDER_DONE = 0x40086310,
    BC_TRANSACTION_SG = 0x40486311, BC_REPLY_SG = 0x40486312,
    BR_TRANSACTION = 0x80407202, BR_REPLY = 0x80407203, BR_DEAD_REPLY = 0x7205, BR_TRANSACTION_COMPLETE = 0x7206, BR_INCREFS = 0x80107207,
    BR_ACQUIRE = 0x80107208, BR_NOOP = 0x720c, BR_SPAWN_LOOPER = 0x720d, BR_DEAD_BINDER = 0x8008720f, BR_CLEAR_DEATH_DONE = 0x80087210,
    BR_FAILED_REPLY = 0x7211,
    ONE_WAY = 1, ACCEPT_FDS = 0x10,
    T_BINDER = 0x73622a85, T_WEAK_BINDER = 0x77622a85, T_HANDLE = 0x73682a85, T_WEAK_HANDLE = 0x77682a85, T_FD = 0x66642a85,
    T_FDA = 0x66646185, T_PTR = 0x70742a85,
};

typedef struct { uint64_t target, cookie; uint32_t code, flags; int32_t pid; uint32_t uid; uint64_t size, offsets_size, buffer, offsets; } tdata;
_Static_assert(sizeof(tdata) == 64, "struct binder_transaction_data");
typedef struct { uint32_t type, flags; uint64_t object, cookie; } flat;
_Static_assert(sizeof(flat) == 24, "struct flat_binder_object");
typedef struct { uint64_t write_size, write_done, write_buffer, read_size, read_done, read_buffer; } write_read;

typedef struct node { struct hb_binder *owner; uint64_t object, cookie; int users; struct node *next; } node;
typedef struct { node *n; uint64_t death; bool wants_death; } ref;          /* the handle is the place in the list */
typedef struct transaction {
    struct bthread *from;                   /* who waits for the answer; NULL for one way, or if it has gone */
    struct hb_binder *to;
    struct bthread *to_thread;
    struct transaction *below_from, *below_to;      /* what the two threads were doing before */
    bool one_way;
    uint64_t token, first_token;            /* who asks, as HarmonyOS names it */
} transaction;
typedef struct work {
    struct work *next;
    uint32_t what;
    uint64_t a, b;                          /* what goes with it: an object and its cookie, or a number */
    tdata d;                                /* BR_TRANSACTION, BR_REPLY */
    transaction *t;
} work;
typedef struct bthread { int tid; struct hb_binder *proc; work *todo; transaction *top; bool looper, waiting, counted; uint64_t token, first_token; struct bthread *next; } bthread;
typedef struct block { uint64_t at, len; node *n; struct block *next; } block;
struct hb_binder {
    hb_process *process;
    int pid, users;                         /* users: transactions and others that still point here after it is gone */
    uint32_t uid;
    bool dead;
    uint8_t *area;
    uint64_t area_len;
    block *used;                            /* in order of address */
    bthread *threads;
    work *todo;
    ref *refs;
    int nrefs, max_threads, started, asked;
    node *nodes;
    struct hb_binder *next;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static hb_binder *all;
static node *manager;                       /* handle 0 */

/* ---- small parts, all with the lock held ---- */

static void add_work(work **q, work *w) { while (*q) q = &(*q)->next; *q = w; w->next = NULL; pthread_cond_broadcast(&changed); }

static work *work_new(uint32_t what, uint64_t a, uint64_t b)
{
    work *w = calloc(1, sizeof *w);
    if (!w) abort();
    w->what = what, w->a = a, w->b = b;
    return w;
}

static bthread *thread_of(hb_binder *b, int tid)
{
    for (bthread *t = b->threads; t; t = t->next) if (t->tid == tid) return t;
    bthread *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->tid = tid, t->proc = b, t->next = b->threads;
    return b->threads = t;
}

static node *node_of(hb_binder *b, uint64_t object, uint64_t cookie)
{
    for (node *n = b->nodes; n; n = n->next) if (n->object == object) return n;
    node *n = calloc(1, sizeof *n);
    if (!n) abort();
    n->owner = b, n->object = object, n->cookie = cookie, n->next = b->nodes;
    return b->nodes = n;
}

static uint32_t handle_for(hb_binder *b, node *n)
{
    if (n == manager) return 0;
    for (int i = 1; i < b->nrefs; i++) if (b->refs[i].n == n) return (uint32_t)i;
    int i = b->nrefs ? b->nrefs : 1;
    ref *r = realloc(b->refs, (size_t)(i + 1) * sizeof *r);
    if (!r) abort();
    if (!b->nrefs) r[0] = (ref){ 0 };
    b->refs = r;
    b->nrefs = i + 1;
    r[i] = (ref){ .n = n };
    if (!n->users++ && !n->owner->dead) {           /* its owner has to know that it is in use */
        add_work(&n->owner->todo, work_new(BR_INCREFS, n->object, n->cookie));
        add_work(&n->owner->todo, work_new(BR_ACQUIRE, n->object, n->cookie));
    }
    return (uint32_t)i;
}

static ref *ref_at(hb_binder *b, uint32_t h)
{
    static ref zero;
    if (!h) {
        if (b->nrefs) { b->refs[0].n = manager; return manager ? &b->refs[0] : NULL; }
        if (!(b->refs = calloc(1, sizeof *b->refs))) abort();
        b->nrefs = 1;
        b->refs[0].n = manager;
        (void)zero;
        return manager ? &b->refs[0] : NULL;
    }
    return h < (uint32_t)b->nrefs ? &b->refs[h] : NULL;
}

static uint64_t buffer_new(hb_binder *b, uint64_t len)
{
    uint64_t at = (uint64_t)(uintptr_t)b->area, end = at + b->area_len;
    len = (len + 15) & ~15ull;
    if (!len) len = 16;
    if (!b->area) return 0;
    block **q = &b->used;
    for (; *q && (*q)->at - at < len; q = &(*q)->next) at = (*q)->at + (*q)->len;
    if (!*q && end - at < len) return 0;
    block *n = calloc(1, sizeof *n);
    if (!n) return 0;
    n->at = at, n->len = len, n->next = *q;
    *q = n;
    return at;
}

static void buffer_free(hb_binder *b, uint64_t at)
{
    for (block **q = &b->used; *q; q = &(*q)->next) if ((*q)->at == at) { block *x = *q; *q = x->next; free(x); return; }
}

static void settle(transaction *t) { if (t && !--t->to->users && t->to->dead) { /* the last to know it; see hb_binder_close */ } free(t); }

/* ---- sending ---- */

/* Copy the data over and translate what is in it. Returns 0, or what to tell the sender. */
static uint32_t copy_over(hb_binder *from, hb_binder *to, tdata *d, uint64_t object_target, uint64_t extra)
{
    uint64_t data = (d->size + 7) & ~7ull, offs = (d->offsets_size + 7) & ~7ull;
    if (d->size > 1u << 30 || d->offsets_size > 1u << 24 || extra > 1u << 30) return BR_FAILED_REPLY;
    uint64_t at = buffer_new(to, data + offs + ((extra + 7) & ~7ull));
    (void)object_target;
    if (!at) return BR_FAILED_REPLY;
    if (d->size) memcpy((void *)(uintptr_t)at, (const void *)(uintptr_t)d->buffer, d->size);
    if (d->offsets_size) memcpy((void *)(uintptr_t)(at + data), (const void *)(uintptr_t)d->offsets, d->offsets_size);
    const uint64_t *o = (const uint64_t *)(uintptr_t)(at + data);
    uint64_t spare = at + data + offs;
    for (uint64_t i = 0; i < d->offsets_size / 8; i++) {
        if (o[i] + sizeof(flat) > d->size || o[i] & 3) { buffer_free(to, at); return BR_FAILED_REPLY; }
        flat *f = (flat *)(uintptr_t)(at + o[i]);
        switch (f->type) {
        case T_BINDER: case T_WEAK_BINDER: {
            node *n = node_of(from, f->object, f->cookie);
            f->type = f->type == T_BINDER ? T_HANDLE : T_WEAK_HANDLE;
            f->object = handle_for(to, n);
            f->cookie = 0;
            break;
        }
        case T_HANDLE: case T_WEAK_HANDLE: {
            ref *r = ref_at(from, (uint32_t)f->object);
            if (!r || !r->n) { buffer_free(to, at); return BR_FAILED_REPLY; }
            if (r->n->owner == to) {
                f->type = f->type == T_HANDLE ? T_BINDER : T_WEAK_BINDER;
                f->object = r->n->object;
                f->cookie = r->n->cookie;
            } else f->object = handle_for(to, r->n), f->cookie = 0;
            break;
        }
        case T_FD: {
            int64_t fd = hb_fd_give(from->process, (uint32_t)f->object, to->process);
            if (fd < 0) { buffer_free(to, at); return BR_FAILED_REPLY; }
            f->object = (uint64_t)fd;
            break;
        }
        case T_PTR: {                               /* {type, flags, buffer, length, parent, parent_offset} */
            uint64_t *p = (uint64_t *)(uintptr_t)(at + o[i]);
            uint64_t len = p[2];
            if (o[i] + 40 > d->size || spare + len > at + data + offs + extra) { buffer_free(to, at); return BR_FAILED_REPLY; }
            memcpy((void *)(uintptr_t)spare, (const void *)(uintptr_t)p[1], len);
            p[1] = spare;
            spare += (len + 7) & ~7ull;
            break;
        }
        default: buffer_free(to, at); return BR_FAILED_REPLY;
        }
    }
    d->buffer = at;
    d->offsets = at + data;
    return 0;
}

static void answer_with(bthread *t, uint32_t what) { add_work(&t->todo, work_new(what, 0, 0)); }

static void send(bthread *me, tdata d, bool reply, uint64_t extra)
{
    hb_binder *b = me->proc, *to;
    d.pid = b->pid;
    d.uid = b->process->uid;
    if (reply) {
        transaction *t = me->top;
        if (!t || t->to_thread != me) { answer_with(me, BR_FAILED_REPLY); return; }
        me->top = t->below_to;
        bthread *asker = t->from;
        if (asker) {
            uint32_t bad = asker->proc->dead ? BR_DEAD_REPLY : copy_over(b, asker->proc, &d, 0, extra);
            asker->top = t->below_from;
            if (bad) { answer_with(asker, BR_FAILED_REPLY); answer_with(me, bad); }
            else {
                work *w = work_new(BR_REPLY, 0, 0);
                d.target = d.cookie = 0;
                w->d = d;
                add_work(&asker->todo, w);
                answer_with(me, BR_TRANSACTION_COMPLETE);
            }
        } else answer_with(me, BR_DEAD_REPLY);
        settle(t);
        return;
    }
    ref *r = ref_at(b, (uint32_t)d.target);
    if (!r || !r->n) { answer_with(me, r ? BR_FAILED_REPLY : BR_DEAD_REPLY); return; }
    node *n = r->n;
    to = n->owner;
    if (to->dead) { answer_with(me, BR_DEAD_REPLY); return; }
    uint32_t bad = copy_over(b, to, &d, n->object, extra);
    if (bad) { answer_with(me, bad); return; }
    transaction *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->to = to;
    t->one_way = d.flags & ONE_WAY;
    t->token = b->process->token;
    t->first_token = b->process->first_token;
    to->users++;
    bthread *direct = NULL;
    if (!t->one_way) {
        /* If they are waiting for us further down, the thread that waits gets it. */
        for (transaction *s = me->top; s && !direct; s = s->to_thread == me ? s->below_to : s->below_from)
            if (s->from && s->to_thread == me && s->from->proc == to) direct = s->from;
        t->from = me;
        t->below_from = me->top;
        me->top = t;
    }
    d.target = n->object;
    d.cookie = n->cookie;
    if (t->one_way) d.pid = 0;
    work *w = work_new(BR_TRANSACTION, 0, 0);
    w->d = d;
    w->t = t;
    answer_with(me, BR_TRANSACTION_COMPLETE);
    add_work(direct ? &direct->todo : &to->todo, w);
}

static int64_t take_commands(bthread *me, write_read *wr)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)wr->write_buffer + wr->write_done, *end = (const uint8_t *)(uintptr_t)wr->write_buffer + wr->write_size;
    hb_binder *b = me->proc;
    while (end - p >= 4) {
        uint32_t cmd, h;
        uint64_t v;
        memcpy(&cmd, p, 4);
        size_t len = cmd >> 16 & 0x3fff;
        if ((size_t)(end - p) < 4 + len) return -L_EINVAL;
        const uint8_t *arg = p + 4;
        switch (cmd) {
        case BC_TRANSACTION: case BC_REPLY: case BC_TRANSACTION_SG: case BC_REPLY_SG: {
            tdata d;
            uint64_t extra = 0;
            memcpy(&d, arg, sizeof d);
            if (len > sizeof d) memcpy(&extra, arg + sizeof d, 8);
            send(me, d, cmd == BC_REPLY || cmd == BC_REPLY_SG, extra);
            break;
        }
        case BC_FREE_BUFFER: memcpy(&v, arg, 8); buffer_free(b, v); break;
        case BC_INCREFS: case BC_ACQUIRE: case BC_RELEASE: case BC_DECREFS: case BC_INCREFS_DONE: case BC_ACQUIRE_DONE: break;
        case BC_REGISTER_LOOPER: if (b->asked) b->asked--; b->started++; me->looper = me->counted = true; break;
        case BC_ENTER_LOOPER: me->looper = true; break;
        case BC_EXIT_LOOPER: me->looper = false; if (me->counted) { b->started--; me->counted = false; } break;
        case BC_REQUEST_DEATH: case BC_CLEAR_DEATH: {
            memcpy(&h, arg, 4), memcpy(&v, arg + 4, 8);
            ref *r = ref_at(b, h);
            if (!r || !r->n) break;
            r->wants_death = cmd == BC_REQUEST_DEATH;
            r->death = v;
            if (cmd == BC_CLEAR_DEATH) add_work(me->looper ? &me->todo : &b->todo, work_new(BR_CLEAR_DEATH_DONE, v, 0));
            else if (r->n->owner->dead) { r->wants_death = false; add_work(me->looper ? &me->todo : &b->todo, work_new(BR_DEAD_BINDER, v, 0)); }
            break;
        }
        case BC_DEAD_BINDER_DONE: break;
        default: hb_say("[harbor] binder command %#x is not known\n", cmd); return -L_EINVAL;
        }
        p += 4 + len;
        wr->write_done = (uint64_t)(p - (const uint8_t *)(uintptr_t)wr->write_buffer);
    }
    return 0;
}

/* ---- receiving ---- */

static int64_t give_work(bthread *me, write_read *wr, bool block)
{
    uint8_t *start = (uint8_t *)(uintptr_t)wr->read_buffer, *p = start + wr->read_done, *end = start + wr->read_size;
    hb_binder *b = me->proc;
#define PUT(v, n) do { memcpy(p, (v), (n)); p += (n); } while (0)
    if (!wr->read_done) { uint32_t noop = BR_NOOP; if (end - p < 4) return -L_EINVAL; PUT(&noop, 4); }
    bool for_all = me->looper && !me->top;              /* work for the whole program: only while it isn't in the middle of something */
    if (!me->todo && !(for_all && b->todo)) {
        if (!block) { wr->read_done = (uint64_t)(p - start); return -L_EAGAIN; }
        me->waiting = true;
        while (!me->todo && !((for_all = me->looper && !me->top) && b->todo)) {
            struct timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            until.tv_nsec += 300000000;
            if (until.tv_nsec >= 1000000000) until.tv_sec++, until.tv_nsec -= 1000000000;
            pthread_cond_timedwait(&changed, &lock, &until);
            if (hb_interrupted()) { me->waiting = false; return -L_EINTR; }
        }
        me->waiting = false;
    }
    while (end - p >= 4 + 64) {
        work **q = me->todo ? &me->todo : for_all && b->todo ? &b->todo : NULL;
        if (!q) break;
        work *w = *q;
        *q = w->next;
        uint32_t what = w->what;
        PUT(&what, 4);
        bool stop = false;
        if (what == BR_TRANSACTION) {
            PUT(&w->d, 64);
            transaction *t = w->t;
            me->token = t->token, me->first_token = t->first_token;
            if (t->one_way) settle(t);
            else { t->to_thread = me; t->below_to = me->top; me->top = t; }
            stop = true;
        } else if (what == BR_REPLY) { PUT(&w->d, 64); stop = true; }
        else if (what == BR_INCREFS || what == BR_ACQUIRE) { PUT(&w->a, 8); PUT(&w->b, 8); }
        else if (what == BR_DEAD_BINDER || what == BR_CLEAR_DEATH_DONE) PUT(&w->a, 8);
        else if (what == BR_DEAD_REPLY || what == BR_FAILED_REPLY) stop = true;
        free(w);
        if (stop) break;
    }
    int idle = 0;
    for (bthread *t = b->threads; t; t = t->next) idle += t->waiting && t->looper && !t->top;
    if (me->looper && !b->asked && !idle && b->started < b->max_threads) {
        uint32_t spawn = BR_SPAWN_LOOPER;
        memcpy(start, &spawn, 4);                       /* in place of the BR_NOOP */
        b->asked++;
    }
    wr->read_done = (uint64_t)(p - start);
    return 0;
}

/* ---- the file ---- */

hb_file *hb_binder_open(void)
{
    hb_binder *b = calloc(1, sizeof *b);
    hb_file *f = b ? hb_file_new(HB_BINDER, -1) : NULL;
    if (!f) { free(b); return NULL; }
    b->process = hb_self->proc;
    b->pid = b->process->pid;
    f->binder = b;
    pthread_mutex_lock(&lock);
    b->next = all;
    all = b;
    pthread_mutex_unlock(&lock);
    return f;
}

int64_t hb_binder_map(hb_file *f, uint64_t len)
{
    hb_binder *b = f->binder;
    if (b->area) return -L_EBUSY;
    if (len > 4u << 20) len = 4u << 20;
    void *p = hb_map_new(HB_UP(len), PROT_READ | PROT_WRITE);
    if (p == MAP_FAILED) return -L_ENOMEM;
    b->area_len = HB_UP(len);
    b->area = p;
    return (int64_t)(uintptr_t)p;
}

/* The program has gone: whoever waits for it or wants to know about it is told. The structure itself stays, since handles to its
 * objects can be anywhere. */
void hb_binder_close(hb_file *f)
{
    hb_binder *b = f->binder;
    pthread_mutex_lock(&lock);
    b->dead = true;
    b->process = NULL;
    b->area = NULL;
    if (manager && manager->owner == b) manager = NULL;
    for (work *w = b->todo, *n; w; w = n) {
        n = w->next;
        if (w->t) { if (w->t->from) { w->t->from->top = w->t->below_from; answer_with(w->t->from, BR_DEAD_REPLY); } settle(w->t); }
        free(w);
    }
    b->todo = NULL;
    for (bthread *t = b->threads; t; t = t->next) {
        for (work *w = t->todo, *n; w; w = n) {
            n = w->next;
            if (w->t) { if (w->t->from) { w->t->from->top = w->t->below_from; answer_with(w->t->from, BR_DEAD_REPLY); } settle(w->t); }
            free(w);
        }
        t->todo = NULL;
        for (transaction *s = t->top; s;) {
            transaction *n = s->to_thread == t ? s->below_to : s->below_from;
            if (s->to_thread == t) {                    /* it will never answer */
                if (s->from) { s->from->top = s->below_from; answer_with(s->from, BR_DEAD_REPLY); }
                settle(s);
            } else s->from = NULL;                      /* nobody waits for the answer any more */
            s = n;
        }
        t->top = NULL;
    }
    for (hb_binder *o = all; o; o = o->next)
        for (int i = 0; !o->dead && i < o->nrefs; i++)
            if (o->refs[i].wants_death && o->refs[i].n && o->refs[i].n->owner == b) {
                o->refs[i].wants_death = false;
                add_work(&o->todo, work_new(BR_DEAD_BINDER, o->refs[i].death, 0));
            }
    for (hb_binder **q = &all; *q; q = &(*q)->next) if (*q == b) { *q = b->next; break; }
    while (b->used) { block *x = b->used; b->used = x->next; free(x); }
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

bool hb_binder_ready(hb_file *f)
{
    pthread_mutex_lock(&lock);
    bool r = f->binder->todo || thread_of(f->binder, hb_self->tid)->todo;
    pthread_mutex_unlock(&lock);
    return r;
}

int64_t hb_binder_ioctl(hb_file *f, uint64_t cmd, void *arg)
{
    hb_binder *b = f->binder;
    int64_t r = 0;
    pthread_mutex_lock(&lock);
    bthread *me = thread_of(b, hb_self->tid);
    switch (cmd & 0xffffffff) {
    case 0xc0306201: {                                  /* BINDER_WRITE_READ */
        write_read *wr = arg;
        if (wr->write_size > wr->write_done) r = take_commands(me, wr);
        if (!r && wr->read_size) r = give_work(me, wr, !f->nonblock);
        break;
    }
    case 0x40046205: b->max_threads = *(int *)arg; break;
    case 0x40046207: case 0x4018620d:                   /* SET_CONTEXT_MGR, and _EXT with a flat object */
        if (manager && !manager->owner->dead) { r = -L_EBUSY; break; }
        manager = cmd == 0x4018620d ? node_of(b, ((flat *)arg)->object, ((flat *)arg)->cookie) : node_of(b, 0, 0);
        manager->users++;
        break;
    case 0x40046208: {                                  /* THREAD_EXIT */
        me->looper = false;
        if (me->counted) { b->started--; me->counted = false; }
        break;
    }
    case 0xc0046209: *(int *)arg = 8; break;            /* VERSION */
    case 0xc008621e: *(uint64_t *)arg = 1; break;       /* FEATURE_SET: tokens */
    case 0xc020621f: {                                  /* GET_ACCESS_TOKEN: of the call being answered */
        uint64_t *o = arg;
        memset(o, 0, 32);
        o[0] = me->token, o[1] = me->first_token;
        for (transaction *x = me->top; x; x = x->to_thread == me ? x->below_to : x->below_from)
            if (x->to_thread == me) { o[0] = x->token, o[1] = x->first_token; break; }
        break;
    }
    default: r = -L_EINVAL;
    }
    pthread_mutex_unlock(&lock);
    return r;
}
