/* Locks on files: those on parts of a file (fcntl), which belong to a process or to an open file, and those on the whole (flock), which know nothing of
 * the others. Databases rely on them: without, the first program that closes one throws away what another has not yet written. */
#include "kernel.h"
#include <sys/stat.h>
#include <unistd.h>

enum { READ, WRITE, NONE };
enum { PART, WHOLE };
typedef struct mark { struct mark *next; uint64_t dev, ino, from, to; const void *owner; int type, sort, pid; } mark;       /* `to` belongs to it */
typedef struct { int16_t type, whence; int64_t start, len; int32_t pid; } l_flock;
static mark *marks;
static k_lock l = K_LOCK_INIT;
static k_queue changed = { K_LOCK_INIT, NULL };

static bool same(const mark *a, const mark *b) { return a->ino == b->ino && a->dev == b->dev && a->sort == b->sort; }
static void which(k_file *f, mark *m) {
    struct stat s;
    if (f->host >= 0 && !fstat(f->host, &s)) m->dev = (uint64_t)s.st_dev, m->ino = (uint64_t)s.st_ino;
    else m->dev = ~0ull, m->ino = (uint64_t)f;
}
static mark *in_the_way(const mark *m) {
    for (mark *o = marks; o; o = o->next)
        if (same(o, m) && o->owner != m->owner && o->from <= m->to && m->from <= o->to && (o->type == WRITE || m->type == WRITE)) return o;
    return NULL;
}
static void add(const mark *m) { mark *n = malloc(sizeof *n); *n = *m, n->next = marks, marks = n; }
/* Takes the part from what its owner has, then notes it as asked for. False: somebody else has it. */
static bool set(mark m) {
    bool freed = false;
    lock(&l);
    if (m.type != NONE && in_the_way(&m)) { unlock(&l); return false; }
    mark rest = { .type = NONE };
    for (mark **p = &marks, *o; (o = *p); ) {
        if (!same(o, &m) || o->owner != m.owner) { p = &o->next; continue; }
        if (o->from <= m.to && m.from <= o->to) {
            if (m.type != WRITE) freed = true;
            if (o->from < m.from && o->to > m.to) rest = *o, rest.from = m.to + 1, o->to = m.from - 1;
            else if (o->from < m.from) o->to = m.from - 1;
            else if (o->to > m.to) o->from = m.to + 1;
            else { *p = o->next, free(o); continue; }
        }
        p = &o->next;
    }
    if (rest.type != NONE) add(&rest);
    if (m.type != NONE) {
        for (mark **p = &marks, *o; (o = *p); )             /* one with its neighbours */
            if (same(o, &m) && o->owner == m.owner && o->type == m.type && ((m.from && o->to == m.from - 1) || (o->from && m.to == o->from - 1))) {
                if (o->from < m.from) m.from = o->from; else m.to = o->to;
                *p = o->next, free(o);
            } else p = &o->next;
        add(&m);
    }
    unlock(&l);
    if (freed) k_wake(&changed);
    return true;
}
static int64_t take(const mark *m, bool wait) {
    if (set(*m)) return 0;
    if (!wait) return -L_EAGAIN;
    return K_WAIT(&changed, 0, set(*m)) ? -RESTART_AGAIN : 0;
}

int64_t k_lock_part(k_file *f, int cmd, uint64_t arg) {     /* F_GETLK 5, F_SETLK 6, F_SETLKW 7; and 36 to 38, for the open file */
    l_flock a = *(l_flock *)arg; k_process *p = PROC; bool open = cmd >= 36; int what = open ? cmd - 36 : cmd - 5;
    mark m = { .sort = PART, .type = a.type, .owner = open ? (void *)f : (void *)p, .pid = open ? -1 : p->pid };
    if (a.type < READ || a.type > NONE || (!what && a.type == NONE) || (open && a.pid)) return -L_EINVAL;
    int64_t from = a.start; struct stat s;
    if (a.whence == 1) from += f->ops->seek ? f->ops->seek(f, 0, 1) : 0;
    else if (a.whence == 2) from += f->host >= 0 && !fstat(f->host, &s) ? s.st_size : (int64_t)f->size;
    else if (a.whence) return -L_EINVAL;
    if (a.len < 0) from += a.len;
    if (from < 0) return -L_EINVAL;
    m.from = (uint64_t)from, m.to = a.len ? m.from + (uint64_t)(a.len < 0 ? -a.len : a.len) - 1 : INT64_MAX;
    which(f, &m);
    if (what) {
        if (open) f->locks = true; else p->locks = true;
        return take(&m, what == 2);
    }
    lock(&l);
    mark *o = in_the_way(&m), found = o ? *o : m;
    unlock(&l);
    if (!o) a.type = NONE;
    else a = (l_flock){ (int16_t)found.type, 0, (int64_t)found.from, found.to == INT64_MAX ? 0 : (int64_t)(found.to - found.from + 1), found.pid };
    *(l_flock *)arg = a;
    return 0;
}
int64_t k_lock_whole(k_file *f, uint64_t how) {             /* flock: 1 with others, 2 alone, 8 no longer; 4 without waiting */
    int type = (how & ~4ull) == 1 ? READ : (how & ~4ull) == 2 ? WRITE : (how & ~4ull) == 8 ? NONE : -1;
    if (type < 0) return -L_EINVAL;
    mark m = { .sort = WHOLE, .type = type, .owner = f, .to = INT64_MAX };
    which(f, &m), f->locks = true;
    return take(&m, !(how & 4));
}
/* An open file or a process is gone, or (f) the process has closed this file: so are its locks, whichever way it had opened the file. */
void k_locks_drop(const void *owner, k_file *f) {
    mark m = { .sort = PART }; bool freed = false;
    if (f) which(f, &m);
    lock(&l);
    for (mark **p = &marks, *o; (o = *p); )
        if (o->owner == owner && (!f || same(o, &m))) *p = o->next, free(o), freed = true;
        else p = &o->next;
    unlock(&l);
    if (freed) k_wake(&changed);
}
