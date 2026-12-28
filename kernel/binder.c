/* Binder: how OpenHarmony's services call each other. A call is copied once, straight from the caller's memory into the buffer that the
 * called program mapped, and a waiting thread of it is woken with the work in hand.
 *
 * One lock covers who knows whom. Copying happens outside of it. */
#include "kernel.h"
#include <stdio.h>
#include <sys/mman.h>

typedef struct node node; typedef struct ref ref; typedef struct bproc bproc; typedef struct bthread bthread; typedef struct call call;
enum { W_CALL, W_NODE, W_DEAD, W_CLEARED, W_DONE, W_ERROR };
typedef struct work { struct work *next; int kind; bool on; uint64_t cookie; uint32_t error; } work;
typedef struct { work *first, **last; } works;
typedef struct buffer { struct buffer *next; uint64_t at, size; call *c; node *target; bool free_ok, async; uint64_t data_n, off_n; k_file **fds; } buffer;

struct node { work w; bproc *p; uint64_t ptr, cookie; int strong, weak; bool told_strong, told_weak; works async; bool async_busy; ref *refs; int uses; };
struct ref { ref *next, *next_of_node; uint32_t handle; node *n; bproc *p; int strong, weak; bool wants_death; work death; bool death_sent; };
struct call {
    work w; bthread *from; bproc *from_p; bproc *to_p; bthread *to; call *from_parent, *to_parent;
    buffer *b; uint32_t code, flags; uint64_t target_ptr, target_cookie; int pid; uint32_t uid; uint64_t token, first_token; bool reply;
};
struct bthread { bthread *next, *next_waiting; bproc *p; k_thread *t; works todo; call *stack; bool waiting, looper, polls; uint32_t error; uint64_t caller_token, caller_first; int caller_pid; };
struct bproc {
    k_process *p; int pid; bproc *next; bthread *threads, *waiting; works todo; node *nodes[64]; ref *refs; uint32_t next_handle;
    uint64_t map, size, used; buffer *buffers; int max, asked, started; bool dead, context; int which; k_queue q; _Atomic int refs_n;
};
struct k_binder { int unused; };
static k_lock L = K_LOCK_INIT;
static bproc *procs; static node *manager[3];

static void works_init(works *w) { w->first = NULL, w->last = &w->first; }
static void work_add(works *w, work *k) { if (k->on) return; k->next = NULL, k->on = true, *w->last = k, w->last = &k->next; }
static work *work_take(works *w) { work *k = w->first; if (k) { if (!(w->first = k->next)) w->last = &w->first; k->on = false; } return k; }
static void work_del(works *w, work *k) {
    for (work **p = &w->first; *p; p = &(*p)->next) if (*p == k) { if (!(*p = k->next)) w->last = p; k->on = false; return; }
}

/* ---- giving work to somebody. With L held; whom to wake is remembered until it is let go, and at most a few at once. */
typedef struct { bthread *t[4]; bproc *poll[4]; int n, np; } wakes;
static void wake_later(wakes *w, bthread *t) { if (w->n < 4) w->t[w->n++] = t; else k_wake_thread(t->t); }
static void poll_later(wakes *w, bproc *p) { for (int i = 0; i < w->np; i++) if (w->poll[i] == p) return; if (w->np < 4) w->poll[w->np++] = p; }
static void wake_now(wakes *w) {            /* L is still held: so they cannot be gone */
    for (int i = 0; i < w->n; i++) k_wake_thread(w->t[i]->t);
}
static void finish(wakes *w) {
    wake_now(w);
    for (int i = 0; i < w->np; i++) atomic_fetch_add(&w->poll[i]->refs_n, 1);
    unlock(&L);
    for (int i = 0; i < w->np; i++) { k_wake(&w->poll[i]->q); if (atomic_fetch_sub(&w->poll[i]->refs_n, 1) == 1) free(w->poll[i]); }
}
static void give_proc(bproc *p, work *k, wakes *w) {
    bthread *t = p->waiting;
    if (t) { p->waiting = t->next_waiting, t->waiting = false; work_add(&t->todo, k); wake_later(w, t); return; }
    work_add(&p->todo, k);
    poll_later(w, p);
}
static void give_thread(bthread *t, work *k, wakes *w) { work_add(&t->todo, k); wake_later(w, t); if (t->polls) poll_later(w, t->p); }

/* ---- buffers in the receiver's mapping, in order of address ---- */
static buffer *take_buffer(bproc *p, uint64_t size) {
    size = MAX((size + 15) & ~15ull, 16);
    if (!p->map) return NULL;
    uint64_t at = p->map; buffer **q = &p->buffers;
    while (*q && (*q)->at - at < size) at = (*q)->at + (*q)->size, q = &(*q)->next;
    if (!*q && p->map + p->size - at < size) return NULL;
    buffer *b = calloc(1, sizeof *b);
    b->at = at, b->size = size, b->next = *q, *q = b;
    p->used += size;
    return b;
}
static void drop_buffer(bproc *p, buffer *b) {
    buffer **q = &p->buffers;
    while (*q && *q != b) q = &(*q)->next;
    if (*q) *q = b->next, p->used -= b->size;
    free(b);
}

/* ---- nodes and references ---- */
static node *node_at(bproc *p, uint64_t ptr) { node *n = p->nodes[ptr >> 4 & 63]; while (n && n->ptr != ptr) n = (node *)n->w.cookie; return n; }
static node *node_new(bproc *p, uint64_t ptr, uint64_t cookie) {
    node *n = calloc(1, sizeof *n);
    n->w.kind = W_NODE, n->p = p, n->ptr = ptr, n->cookie = cookie;
    works_init(&n->async);
    n->w.cookie = (uint64_t)p->nodes[ptr >> 4 & 63], p->nodes[ptr >> 4 & 63] = n;
    return n;
}
static void node_free_if_unused(node *n) {
    if (!n->p) { if (!n->refs) free(n); return; }      /* its owner is gone, and so is the last who knew it */
    if (n->refs || n->strong || n->weak || n->uses || n->w.on || (n->p && (n->told_strong || n->told_weak)) || n->async.first) return;
    if (n->p) { node **q = &n->p->nodes[n->ptr >> 4 & 63]; while (*q != n) q = (node **)&(*q)->w.cookie; *q = (node *)n->w.cookie; }
    for (int i = 0; i < 3; i++) if (manager[i] == n) manager[i] = NULL;
    free(n);
}
/* The owner has to learn when the first reference comes and the last one goes. */
static void node_changed(node *n, bthread *mine, wakes *w) {
    if (!n->p) { node_free_if_unused(n); return; }
    bool s = n->strong > 0, k = s || n->weak > 0;
    if (s == n->told_strong && k == n->told_weak) return;
    if (n->w.on) return;
    if (mine && mine->p == n->p) work_add(&mine->todo, &n->w);
    else give_proc(n->p, &n->w, w);
}
static ref *ref_at(bproc *p, uint32_t handle) { ref *r = p->refs; while (r && r->handle != handle) r = r->next; return r; }
static ref *ref_to(bproc *p, node *n) {
    for (ref *r = n->refs; r; r = r->next_of_node) if (r->p == p) return r;
    ref *r = calloc(1, sizeof *r);
    r->n = n, r->p = p, r->next_of_node = n->refs, n->refs = r, r->death.kind = W_DEAD;
    if (n != manager[p->which]) {           /* the lowest number that is free, in order */
        uint32_t h = 1; ref **q = &p->refs;
        while (*q && (*q)->handle <= h) { if ((*q)->handle == h) h++; q = &(*q)->next; }
        r->handle = h, r->next = *q, *q = r;
    } else r->next = p->refs, p->refs = r;
    return r;
}
static void ref_free(ref *r, bthread *mine, wakes *w) {
    node *n = r->n;
    ref **q = &r->p->refs; while (*q != r) q = &(*q)->next;
    *q = r->next;
    q = &n->refs; while (*q != r) q = &(*q)->next_of_node;
    *q = r->next_of_node;
    if (r->death.on) { work_del(&r->p->todo, &r->death); for (bthread *t = r->p->threads; t; t = t->next) work_del(&t->todo, &r->death); }
    if (r->strong) n->strong--;
    if (r->weak) n->weak--;
    free(r);
    node_changed(n, mine, w);
}
static void ref_strong(ref *r, int by, bthread *mine, wakes *w) {
    int was = r->strong; r->strong += by;
    if (r->strong < 0) { r->strong = 0; return; }
    if (!was && r->strong) r->n->strong++, node_changed(r->n, mine, w);
    else if (was && !r->strong) { r->n->strong--; if (!r->weak) { ref_free(r, mine, w); return; } node_changed(r->n, mine, w); }
}
static void ref_weak(ref *r, int by, bthread *mine, wakes *w) {
    int was = r->weak; r->weak += by;
    if (r->weak < 0) { r->weak = 0; return; }
    if (!was && r->weak) r->n->weak++, node_changed(r->n, mine, w);
    else if (was && !r->weak) { r->n->weak--; if (!r->strong) { ref_free(r, mine, w); return; } node_changed(r->n, mine, w); }
}

/* ---- calls ---- */
struct tr { uint64_t target, cookie; uint32_t code, flags; int32_t pid; uint32_t uid; uint64_t data_n, off_n, data, off; };
struct object { uint32_t type, flags; uint64_t handle, cookie; };
enum { T_BINDER = 0x73622a85, T_WEAK_BINDER = 0x77622a85, T_HANDLE = 0x73682a85, T_WEAK_HANDLE = 0x77682a85, T_FD = 0x66642a85, T_FDA = 0x66646185, T_PTR = 0x70742a85 };

/* What a buffer refers to, let go. */
static void release_objects(bproc *p, buffer *b, uint64_t upto, bthread *mine, wakes *w) {
    for (uint64_t i = 0; i + 8 <= b->off_n && i < upto; i += 8) {
        uint64_t off = *(uint64_t *)(b->at + ((b->data_n + 7) & ~7ull) + i);
        if (off + 24 > b->data_n) continue;
        struct object *o = (struct object *)(b->at + off);
        if (o->type == T_BINDER || o->type == T_WEAK_BINDER) {
            node *n = node_at(p, o->handle);
            if (n) { if (o->type == T_BINDER) n->strong--; else n->weak--; node_changed(n, mine, w); }
        } else if (o->type == T_HANDLE || o->type == T_WEAK_HANDLE) {
            ref *r = ref_at(p, (uint32_t)o->handle);
            if (r) { if (o->type == T_HANDLE) ref_strong(r, -1, mine, w); else ref_weak(r, -1, mine, w); }
        }
    }
}
static void free_buffer(bproc *p, buffer *b, bthread *mine, wakes *w) {
    if (b->c) b->c->b = NULL;
    node *n = b->target;
    release_objects(p, b, ~0ull, mine, w);
    if (n) {
        n->uses--;
        if (b->async) { work *k = work_take(&n->async); if (k) give_proc(p, k, w); else n->async_busy = false; }
        else n->strong--;
        node_changed(n, mine, w);
    }
    drop_buffer(p, b);
}

static void fail_call(call *c, uint32_t error, wakes *w) {     /* tell whoever waits for its answer */
    bthread *f = c->from;
    if (f && !(c->flags & 1)) {
        if (f->stack == c) f->stack = c->from_parent;
        work *k = calloc(1, sizeof *k);
        k->kind = W_ERROR, k->error = error;
        give_thread(f, k, w);
    }
}

/* Why a call fails, while there are not too many: the programs only see that it does. */
static void refused(const char *why, uint64_t what, const bproc *p, const bproc *to, const struct tr *d) {
    static _Atomic int told;
    if (k_verbose && atomic_fetch_add(&told, 1) < 300) k_say("binder: call %u of %s[%d] to %s[%d] fails: %s %#llx", d->code, p->p->comm, p->pid, to && to->p ? to->p->comm : "handle", to ? to->pid : (int)(uint32_t)d->target, why, (unsigned long long)what);
}
#define NOT_OK(why, what) { refused(why, (uint64_t)(what), p, to, d); ok = false; break; }
static int64_t send_call(bproc *p, bthread *t, const struct tr *d, bool reply, uint64_t extra) {
    wakes w = { .n = 0 };
    k_process *me = p->p; k_thread *kt = k_self();
    call *in = NULL, *c = NULL; bproc *to = NULL; bthread *tt = NULL; node *n = NULL; buffer *b = NULL;
    uint32_t error = 0x7211;                /* BR_FAILED_REPLY */
    k_file **files = NULL; int nfiles = 0;
    uint64_t data = (d->data_n + 7) & ~7ull, offs = (d->off_n + 7) & ~7ull, done = 0;
    if (d->data_n > 1 << 30 || d->off_n > 1 << 20 || extra > 1 << 30) { t->error = error; return 0; }
    lock(&L);
    if (reply) {
        in = t->stack;
        if (!in || in->to != t) { refused("answers nothing", 0, p, NULL, d); t->error = error; unlock(&L); return 0; }
        t->stack = in->to_parent;
        tt = in->from;
        if (!tt) { free(in); t->error = 0x7205; finish(&w); return 0; }
        to = tt->p;
    } else {
        if ((uint32_t)d->target) { ref *r = ref_at(p, (uint32_t)d->target); n = r && r->strong ? r->n : NULL; }
        else n = manager[p->which];
        if (!n || !n->p || n->p->dead) { if (!n) refused("no such handle", d->target, p, NULL, d); t->error = (uint32_t)d->target && !n ? 0x7211 : 0x7205; unlock(&L); return 0; }
        to = n->p;
        if (!(d->flags & 1)) for (call *x = t->stack; x; x = x->from == t ? x->from_parent : x->to_parent) if (x->from && x->from->p == to) { tt = x->from; break; }
        n->uses++;
        if (!(d->flags & 1)) n->strong++;
    }
    /* A one-way call may not use up the room that answers need. */
    if (!(d->flags & 1) || reply || p != to || to->used < to->size / 2) b = take_buffer(to, data + offs + ((extra + 7) & ~7ull));
    if (b) b->data_n = d->data_n, b->off_n = d->off_n;
    atomic_fetch_add(&to->refs_n, 1);
    unlock(&L);
    bool ok = b && k_copy((void *)b->at, (void *)d->data, d->data_n) && k_copy((void *)(b->at + data), (void *)d->off, d->off_n);
    if (!b) k_say("binder: no room in %s[%d] for %llu bytes from %s[%d]", to->p->comm, to->pid, (unsigned long long)(data + offs), me->comm, me->pid);
    c = calloc(1, sizeof *c);
    c->code = d->code, c->flags = d->flags, c->pid = me->pid, c->uid = me->euid, c->reply = reply, c->from_p = p;
    c->token = kt->token, c->first_token = kt->first_token;
    lock(&L);
    uint64_t room = b ? b->at + data + offs : 0;
    uint64_t last = 0;
    for (uint64_t i = 0; ok && i + 8 <= d->off_n; i += 8) {
        uint64_t off = *(uint64_t *)(b->at + data + i);
        if (off < last || off + 24 > d->data_n || off % 4) NOT_OK("offset", off)
        last = off;
        struct object *o = (struct object *)(b->at + off);
        if (o->type == T_BINDER || o->type == T_WEAK_BINDER) {
            node *x = node_at(p, o->handle);
            if (!x) x = node_new(p, o->handle, o->cookie);
            ref *r = to->dead ? NULL : ref_to(to, x);
            if (!r) NOT_OK("gone", 0)
            if (o->type == T_BINDER) ref_strong(r, 1, t, &w), o->type = T_HANDLE; else ref_weak(r, 1, t, &w), o->type = T_WEAK_HANDLE;
            o->handle = r->handle, o->cookie = 0;
        } else if (o->type == T_HANDLE || o->type == T_WEAK_HANDLE) {
            ref *r = (uint32_t)o->handle ? ref_at(p, (uint32_t)o->handle) : NULL;
            node *x = r ? r->n : (uint32_t)o->handle ? NULL : manager[p->which];
            if (!x) NOT_OK("passes a handle it does not have", o->handle)
            bool strong = o->type == T_HANDLE;
            if (x->p == to) {
                o->type = strong ? T_BINDER : T_WEAK_BINDER, o->handle = x->ptr, o->cookie = x->cookie;
                if (strong) x->strong++; else x->weak++;
                node_changed(x, NULL, &w);
            } else { ref *q = ref_to(to, x); if (strong) ref_strong(q, 1, NULL, &w); else ref_weak(q, 1, NULL, &w); o->handle = q->handle, o->cookie = 0; }
        } else if (o->type == T_FD) {
            k_file *f = k_fd((int)(uint32_t)o->handle);
            int64_t fd = f && !to->dead ? k_fd_in(to->p, k_hold(f), true, 0) : -1;
            if (f) files = realloc(files, sizeof *files * (size_t)(nfiles + 1)), files[nfiles++] = f;
            if (fd < 0) NOT_OK("file", o->handle)
            o->handle = (uint64_t)fd;
        } else if (o->type == T_PTR) {
            uint64_t *x = (uint64_t *)o;        /* type+flags, buffer, length, parent, parent_offset */
            uint64_t len = x[2], src = x[1];
            if (off + 40 > d->data_n || room + ((len + 7) & ~7ull) > b->at + b->size) NOT_OK("room", len)
            if (!k_copy((void *)room, (void *)src, len)) NOT_OK("copy", src)
            x[1] = room;
            if (o->flags & 1) {
                uint64_t po = x[3] < d->off_n / 8 ? *(uint64_t *)(b->at + data + 8 * x[3]) : ~0ull;
                if (po >= off || po + 40 > d->data_n) { ok = false; break; }
                uint64_t *px = (uint64_t *)(b->at + po);
                if (x[4] + 8 > px[2]) { ok = false; break; }
                *(uint64_t *)(px[1] + x[4]) = room;
            }
            room += (len + 7) & ~7ull;
        } else if (o->type == T_FDA) {
            uint64_t *x = (uint64_t *)o;        /* type+pad, count, parent, parent_offset */
            uint64_t po = x[2] < d->off_n / 8 ? *(uint64_t *)(b->at + data + 8 * x[2]) : ~0ull;
            if (po >= off || po + 40 > d->data_n) { ok = false; break; }
            uint64_t *px = (uint64_t *)(b->at + po);
            if (x[1] > 256 || x[3] + 4 * x[1] > px[2]) { ok = false; break; }
            uint32_t *fds = (uint32_t *)(px[1] + x[3]);
            for (uint64_t k = 0; k < x[1] && ok; k++) {
                k_file *f = k_fd((int)fds[k]);
                int64_t fd = f && !to->dead ? k_fd_in(to->p, f, true, 0) : -1;
                if (fd < 0) ok = false; else fds[k] = (uint32_t)fd;
            }
        } else { k_missing("binder object", o->type, 0); ok = false; break; }
        done = i + 8;
    }
    if (b && !ok && !done) refused("copy or first object", d->data, p, to, d);
    if (to->dead) ok = false, error = 0x7205;
    if (!ok) {
        if (b && !to->dead) { release_objects(to, b, done, t, &w); drop_buffer(to, b); }
        if (n) { n->uses--; if (!(d->flags & 1)) n->strong--; node_changed(n, NULL, &w); }
        t->error = error;
        if (reply) { fail_call(in, 0x7211, &w); free(in); }
        free(c);
    } else {
        b->c = c, c->b = b, c->to_p = to;
        work *z = calloc(1, sizeof *z);
        z->kind = W_DONE, z->error = 0x7206;
        work_add(&t->todo, z);
        if (reply) {
            if (in->from == NULL) { drop_buffer(to, b); free(c); }     /* went away meanwhile */
            else {
                if (tt->stack == in) tt->stack = in->from_parent;
                give_thread(tt, &c->w, &w);
            }
            free(in);
        } else {
            b->target = n;
            c->target_ptr = n->ptr, c->target_cookie = n->cookie;
            if (d->flags & 1) {
                b->async = true;
                if (n->async_busy) work_add(&n->async, &c->w); else n->async_busy = true, give_proc(to, &c->w, &w);
            } else {
                c->from = t, c->from_parent = t->stack, t->stack = c;
                if (tt) give_thread(tt, &c->w, &w); else give_proc(to, &c->w, &w);
            }
        }
    }
    finish(&w);
    for (int i = 0; i < nfiles; i++) k_put(files[i]);
    free(files);
    if (atomic_fetch_sub(&to->refs_n, 1) == 1) free(to);
    return 0;
}

/* ---- commands of a program ---- */
static bool take(uint64_t *at, uint64_t end, void *to, uint64_t n) { if (*at + n > end || !k_copy(to, (void *)*at, n)) return false; *at += n; return true; }

static int64_t commands(bproc *p, bthread *t, uint64_t at, uint64_t end, uint64_t *used) {
    uint64_t start = at;
    while (at + 4 <= end && !t->error) {
        uint32_t cmd, h; uint64_t v[2]; struct tr d; struct __attribute__((packed)) { uint32_t handle; uint64_t cookie; } hc;
        wakes w = { .n = 0 };
        if (!take(&at, end, &cmd, 4)) return -L_EFAULT;
        uint32_t nr = cmd & 0xFF;
        switch (nr) {
        case 0: case 1: case 17: case 18:
            v[0] = 0;
            if (!take(&at, end, &d, 64) || (nr >= 17 && !take(&at, end, v, 8))) return -L_EFAULT;
            send_call(p, t, &d, nr == 1 || nr == 18, v[0]);
            break;
        case 3: {
            if (!take(&at, end, v, 8)) return -L_EFAULT;
            lock(&L);
            buffer *b = p->buffers;
            while (b && b->at != v[0]) b = b->next;
            if (b && b->free_ok) free_buffer(p, b, t, &w);
            finish(&w);
            break;
        }
        case 4: case 5: case 6: case 7: {
            if (!take(&at, end, &h, 4)) return -L_EFAULT;
            lock(&L);
            ref *r = ref_at(p, h);
            if (!r && !h && nr <= 5 && manager[p->which] && manager[p->which]->p != p) r = ref_to(p, manager[p->which]);
            if (r) { if (nr == 5) ref_strong(r, 1, t, &w); else if (nr == 6) ref_strong(r, -1, t, &w); else if (nr == 4) ref_weak(r, 1, t, &w); else ref_weak(r, -1, t, &w); }
            finish(&w);
            break;
        }
        case 8: case 9: if (!take(&at, end, v, 16)) return -L_EFAULT; break;
        case 10: case 16: case 130: if (!take(&at, end, v, 8)) return -L_EFAULT; break;
        case 11: lock(&L); if (p->asked) p->asked--, p->started++; t->looper = true; unlock(&L); break;
        case 12: t->looper = true; break;
        case 13: t->looper = false; break;
        case 14: case 15: {
            if (!take(&at, end, &hc, 12)) return -L_EFAULT;
            lock(&L);
            ref *r = ref_at(p, hc.handle);
            if (!r) { unlock(&L); break; }
            if (nr == 14) {
                r->wants_death = true, r->death.cookie = hc.cookie, r->death.kind = W_DEAD;
                if (!r->n->p) give_proc(p, &r->death, &w);
            } else {
                r->wants_death = false;
                if (r->death.on) { work_del(&p->todo, &r->death); for (bthread *x = p->threads; x; x = x->next) work_del(&x->todo, &r->death); }
                work *k = calloc(1, sizeof *k);
                k->kind = W_CLEARED, k->cookie = hc.cookie;
                give_thread(t, k, &w);
            }
            finish(&w);
            break;
        }
        case 128: case 129: if (!take(&at, end, &hc, 12)) return -L_EFAULT; break;
        default: k_missing("binder command", cmd, 0); return -L_EINVAL;
        }
        *used += at - start, start = at;
    }
    return 0;
}

/* ---- what a program gets ---- */
static int64_t answers(bproc *p, bthread *t, uint64_t at0, uint64_t size, uint64_t *used, bool wait) {
    uint64_t at = at0 + *used, end = at0 + size;
    uint32_t word = 0x720C;
    if (!*used) { if (!k_copy((void *)at, &word, 4)) return -L_EFAULT; at += 4; }
    int64_t r = 0; bool got = false;
    wakes w = { .n = 0 };
    lock(&L);
    if (t->error) {
        word = t->error, t->error = 0;
        unlock(&L);
        if (!k_copy((void *)at, &word, 4)) return -L_EFAULT;
        *used = at + 4 - at0;
        return 0;
    }
    for (;;) {
        if (t->todo.first || (!t->stack && p->todo.first)) break;
        if (p->dead) { r = -L_EBADF; break; }
        if (!wait) { r = -L_EAGAIN; break; }
        bool any = !t->stack && t->looper;
        if (any) t->waiting = true, t->next_waiting = p->waiting, p->waiting = t;
        k_self()->woken = false;
        unlock(&L);
        int e = k_sleep(0);
        lock(&L);
        if (t->waiting) { t->waiting = false; for (bthread **q = &p->waiting; *q; q = &(*q)->next_waiting) if (*q == t) { *q = t->next_waiting; break; } }
        if (e && !t->todo.first) { r = -RESTART_AGAIN; break; }
    }
    while (!r && at + 4 + 72 <= end) {
        work *k = work_take(&t->todo);
        if (!k && !t->stack && !got) k = work_take(&p->todo);
        if (!k) break;
        got = true;
        uint32_t out[2]; uint64_t v[2];
        switch (k->kind) {
        case W_DONE: case W_ERROR: out[0] = k->error; free(k); k_copy((void *)at, out, 4); at += 4; break;
        case W_CLEARED: out[0] = 0x80087210; v[0] = k->cookie; free(k); k_copy((void *)at, out, 4), k_copy((void *)(at + 4), v, 8); at += 12; break;
        case W_DEAD: out[0] = 0x8008720F; v[0] = k->cookie; k_copy((void *)at, out, 4), k_copy((void *)(at + 4), v, 8); at += 12; break;
        case W_NODE: {
            node *n = (node *)k; bool s = n->strong > 0, wk = s || n->weak > 0; uint32_t say[2]; int c = 0;
            if (wk && !n->told_weak) n->told_weak = true, say[c++] = 0x80107207;
            if (s && !n->told_strong) n->told_strong = true, say[c++] = 0x80107208;
            if (!s && n->told_strong) n->told_strong = false, say[c++] = 0x80107209;
            if (!wk && n->told_weak) n->told_weak = false, say[c++] = 0x8010720A;
            v[0] = n->ptr, v[1] = n->cookie;
            for (int i = 0; i < c; i++) k_copy((void *)at, &say[i], 4), k_copy((void *)(at + 4), v, 16), at += 20;
            node_free_if_unused(n);
            break;
        }
        case W_CALL: {
            call *c = (call *)k; buffer *b = c->b; struct tr d = { 0 };
            if (!b) { free(c); break; }
            d.target = c->reply ? 0 : c->target_ptr, d.cookie = c->reply ? 0 : c->target_cookie, d.code = c->code, d.flags = c->flags;
            d.pid = c->from || c->reply ? (c->reply ? 0 : c->pid) : 0, d.uid = c->uid, d.data_n = b->data_n, d.off_n = b->off_n, d.data = b->at, d.off = b->at + ((b->data_n + 7) & ~7ull);
            out[0] = c->reply ? 0x80407203 : 0x80407202;
            k_copy((void *)at, out, 4), k_copy((void *)(at + 4), &d, 64);
            at += 68;
            b->free_ok = true, b->c = NULL;
            if (!c->reply) t->caller_token = c->token, t->caller_first = c->first_token, t->caller_pid = c->pid;
            if (!c->reply && !(c->flags & 1)) c->to = t, c->to_parent = t->stack, t->stack = c, c->b = NULL;
            else free(c);
            goto out;                       /* one at a time: it has to be answered */
        }
        }
    }
out:
    if (!r && got) {
        *used = at - at0;
        /* Nobody is left to take the next one: ask for another thread, in the place of the first word. */
        if (!p->asked && !p->waiting && p->started < p->max && t->looper) { p->asked++; word = 0x720D; k_copy((void *)at0, &word, 4); }
    } else if (!r) *used = at - at0;
    finish(&w);
    return r;
}

/* ---- the file ---- */
static bthread *thread_of(bproc *p) {
    k_thread *k = k_self();
    lock(&L);
    bthread *t = p->threads;
    while (t && t->t != k) t = t->next;
    if (!t) { t = calloc(1, sizeof *t); t->p = p, t->t = k, works_init(&t->todo), t->next = p->threads, p->threads = t; }
    unlock(&L);
    return t;
}
static void thread_gone(bproc *p, bthread *t, wakes *w) {
    bthread **q = &p->threads; while (*q != t) q = &(*q)->next;
    *q = t->next;
    for (q = &p->waiting; *q; q = &(*q)->next_waiting) if (*q == t) { *q = t->next_waiting; break; }
    for (call *c = t->stack, *n; c; c = n) {
        if (c->to == t) { n = c->to_parent; fail_call(c, 0x7205, w); free(c); }
        else { n = c->from_parent; c->from = NULL; }        /* its answer goes nowhere */
    }
    for (work *k; (k = work_take(&t->todo));) {
        if (k->kind == W_CALL) { call *c = (call *)k; if (!c->reply && !p->dead) { work_add(&p->todo, k); continue; } fail_call(c, 0x7205, w); if (c->b && !p->dead) { free_buffer(p, c->b, NULL, w); } free(c); }
        else if (k->kind == W_NODE || k->kind == W_DEAD) { if (!p->dead) work_add(&p->todo, k); }
        else free(k);
    }
    for (int i = 0; i < w->n; i++) if (w->t[i] == t) w->t[i] = w->t[--w->n], i--;
    free(t);
}
void k_binder_thread_gone(k_thread *k) {
    wakes w = { .n = 0 };
    lock(&L);
    for (bproc *p = procs; p; p = p->next) {
        if (p->p != k->proc) continue;
        for (bthread *t = p->threads, *n; t; t = n) { n = t->next; if (t->t == k) thread_gone(p, t, &w); }
    }
    finish(&w);
}

static int64_t binder_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    bproc *p = f->p; int64_t r = 0;
    switch (cmd & 0xFFFF) {
    case 0x6201: {
        uint64_t a[6];
        if (!k_copy(a, (void *)arg, 48)) return -L_EFAULT;
        bthread *t = thread_of(p);
        if (a[0]) { r = commands(p, t, a[2] + a[1], a[2] + a[0], &a[1]); if (r) a[4] = 0; }
        if (!r && a[3]) r = answers(p, t, a[5], a[3], &a[4], k_blocking(f));
        if (!k_copy((void *)arg, a, 48)) return -L_EFAULT;
        return r;
    }
    case 0x6205: p->max = *(int *)arg; return 0;
    case 0x6207: case 0x620D: {
        lock(&L);
        if (manager[p->which]) r = -L_EBUSY;
        else { node *n = node_new(p, 0, 0); n->strong = n->weak = 1, n->told_strong = n->told_weak = true, n->uses = 1; manager[p->which] = n; p->context = true; }
        unlock(&L);
        return r;
    }
    case 0x6208: k_binder_thread_gone(k_self()); return 0;
    case 0x6209: *(int *)arg = 8; return 0;
    case 0x620B: {
        uint64_t *d = (uint64_t *)arg, after = d[0], o[3] = { 0 };
        lock(&L);
        node *best = NULL;
        for (int i = 0; i < 64; i++) for (node *n = p->nodes[i]; n; n = (node *)n->w.cookie) if (n->ptr > after && (!best || n->ptr < best->ptr)) best = n;
        if (best) o[0] = best->ptr, o[1] = best->cookie, o[2] = (uint64_t)(best->strong > 0) | (uint64_t)(best->weak > 0) << 32;
        unlock(&L);
        memcpy(d, o, 24);
        return 0;
    }
    case 0x620C: {
        uint32_t *d = (uint32_t *)arg, h = d[0], o[6] = { h };
        lock(&L);
        ref *x = ref_at(p, h); node *n = x ? x->n : h ? NULL : manager[p->which];
        if (n) o[1] = (uint32_t)n->strong, o[2] = (uint32_t)n->weak;
        unlock(&L);
        if (!n) return -L_EINVAL;
        memcpy(d, o, 24);
        return 0;
    }
    case 0x6203: case 0x6206: case 0x620E: case 0x6221: return 0;
    case 0x620F: *(uint8_t *)(arg + 4) = 1; return 0;
    case 0x621E: *(uint64_t *)arg = 1 | 1 << 2; return 0;
    case 0x621F: { bthread *t = thread_of(p); uint64_t v[4] = { t->caller_token, t->caller_first }; memcpy((void *)arg, v, 32); return 0; }
    case 0x6220: { bthread *t = thread_of(p); uint64_t v[5] = { t->caller_token, t->caller_first, 0, 0, (uint64_t)t->caller_pid }; memcpy((void *)arg, v, 40); return 0; }
    case 0x62A2: { uint64_t v[2] = { p->size / 2, p->size }; memcpy((void *)arg, v, 16); return 0; }
    }
    k_missing("binder ioctl", cmd, 0);
    return -L_EINVAL;
}
static int binder_poll(k_file *f, k_poll *w) {
    bproc *p = f->p; k_thread *k = k_self();
    if (w) { bthread *t = thread_of(p); t->polls = true; w->add(w, &p->q); }
    lock(&L);
    bthread *t = p->threads;
    while (t && t->t != k) t = t->next;
    int r = (t && t->todo.first) || ((!t || !t->stack) && p->todo.first) ? P_IN : 0;
    unlock(&L);
    return r;
}
static int64_t binder_map(k_file *f, uint64_t at, uint64_t len, int prot, uint64_t flags, uint64_t off) {
    bproc *p = f->p;
    if (mprotect((void *)at, len, PROT_READ | PROT_WRITE)) return -L_ENOMEM;
    p->map = at, p->size = MIN(len, 4ull << 20);
    return 0;
}
static void binder_close(k_file *f) {
    bproc *p = f->p; wakes w = { .n = 0 };
    lock(&L);
    p->dead = true;
    bproc **q = &procs; while (*q != p) q = &(*q)->next;
    *q = p->next;
    while (p->threads) thread_gone(p, p->threads, &w);
    for (work *k; (k = work_take(&p->todo));) if (k->kind == W_CALL) { fail_call((call *)k, 0x7205, &w); free(k); } else if (k->kind != W_NODE && k->kind != W_DEAD) free(k);
    while (p->refs) ref_free(p->refs, NULL, &w);
    for (int i = 0; i < 64; i++) for (node *n = p->nodes[i], *x; n; n = x) {
        x = (node *)n->w.cookie;
        n->p = NULL, n->uses = 0;
        for (work *k; (k = work_take(&n->async));) free(k);
        for (int m = 0; m < 3; m++) if (manager[m] == n) manager[m] = NULL;
        for (ref *r = n->refs; r; r = r->next_of_node) if (r->wants_death) give_proc(r->p, &r->death, &w);
        if (!n->refs) free(n); else n->strong = n->weak = 0;
    }
    while (p->buffers) { buffer *b = p->buffers; p->buffers = b->next; free(b); }
    for (int i = 0; i < w.np; i++) if (w.poll[i] == p) w.poll[i] = w.poll[--w.np], i--;
    finish(&w);
    if (atomic_fetch_sub(&p->refs_n, 1) == 1) free(p);
}
static const k_ops binder_ops = { .name = "/dev/binder", .ioctl = binder_ioctl, .poll = binder_poll, .map = binder_map, .close = binder_close };
int64_t k_binder_open(int which, k_file **out) {
    bproc *p = calloc(1, sizeof *p);
    p->p = PROC, p->pid = PROC->pid, p->which = which, p->max = 15, p->refs_n = 1;
    works_init(&p->todo), k_queue_init(&p->q);
    lock(&L); p->next = procs, procs = p; unlock(&L);
    *out = k_file_new(&binder_ops, p, 2);
    return 0;
}
