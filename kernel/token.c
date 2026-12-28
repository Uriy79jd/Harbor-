/* Who a program is, as its services see it: /dev/access_token_id. Every thread has a token, and the token of whom it acts for; what a token may
 * do is told to us by the service that decides it, for others to ask. */
#include "kernel.h"
#include <stdlib.h>

#define PERMS 64                            /* words of 32 permissions */
typedef struct entry { struct entry *next; uint32_t token; uint8_t data[208]; uint8_t *content; } entry;    /* data: struct IoctlSpmData, whose pointer is not used here */
typedef struct granted { struct granted *next; uint32_t token, bits[PERMS]; } granted;
typedef struct user { struct user *next; bool by_token; uint32_t id, spawn; } user;                         /* a running program of this uid or token */
static k_lock l = K_LOCK_INIT;
static granted *grants;
static entry *entries;
static user *users;

static granted **grant_at(uint32_t token) { granted **g = &grants; while (*g && (*g)->token != token) g = &(*g)->next; return g; }
static entry **entry_at(uint32_t token) { entry **e = &entries; while (*e && (*e)->token != token) e = &(*e)->next; return e; }
static uint32_t word(const uint8_t *d, int at) { uint32_t v; memcpy(&v, d + at, 4); return v; }
static uint64_t wide(const uint8_t *d, int at) { uint64_t v; memcpy(&v, d + at, 8); return v; }
enum { TOKEN = 8, NAME_N = 20, NAME_AT = 24, PERM_N = 48, MORE_N = 52, PERM_AT = 56, MORE_AT = 64, CONTENT = 72 };

static int64_t put_entry(const uint8_t *d, bool new) {
    uint64_t n = (uint64_t)word(d, NAME_N) + word(d, PERM_N) + word(d, MORE_N);
    if (n > 1 << 20) return -L_EINVAL;
    entry *e = calloc(1, sizeof *e);
    memcpy(e->data, d, sizeof e->data), e->token = word(d, TOKEN), e->content = malloc(n + 1);
    if (!k_copy(e->content, (void *)wide(d, CONTENT), n)) { free(e->content), free(e); return -L_EFAULT; }
    lock(&l);
    entry **at = entry_at(e->token), *old = *at;
    if (new ? old != NULL : old == NULL) { unlock(&l); free(e->content), free(e); return new ? -L_EEXIST : -L_ENOENT; }
    if (old) e->next = old->next;
    *at = e;
    unlock(&l);
    if (old) free(old->content), free(old);
    return 0;
}
static int64_t get_entry(uint8_t *query) {
    uint8_t d[208], *to = query + 216;
    int64_t r = 0;
    memcpy(d, query + 8, sizeof d);
    lock(&l);
    entry *e = *entry_at(word(query, 0));
    if (!e) r = -L_ENOENT;
    else {
        static const struct { int n, at; } parts[] = { { NAME_N, NAME_AT }, { PERM_N, PERM_AT }, { MORE_N, MORE_AT } };
        uint8_t out[208], *from = e->content;
        memcpy(out, e->data, sizeof out);
        for (int i = 0; i < 3 && !r; i++) {
            uint32_t n = word(e->data, parts[i].n);
            uint64_t at = wide(d, parts[i].at);
            if (n > word(d, parts[i].n)) r = -L_ERANGE;
            else if (!k_copy(to + at, from, n)) r = -L_EFAULT;
            memcpy(out + parts[i].at, &at, 8);
            from += n;
        }
        memcpy(out + CONTENT, d + CONTENT, 8);
        if (!r && !k_copy(query + 8, out, sizeof out)) r = -L_EFAULT;
    }
    unlock(&l);
    return r;
}
static int64_t count(bool by_token, uint32_t id, uint32_t spawn, int how) {     /* 1: one more, 2: one less, 0: how many */
    int64_t n = 0;
    lock(&l);
    for (user **u = &users, *x; (x = *u);) {
        bool it = x->by_token == by_token && x->id == id;
        if (it && how && x->spawn == spawn) { *u = x->next; free(x); continue; }
        n += it, u = &x->next;
    }
    if (how == 1) { user *x = malloc(sizeof *x); *x = (user){ users, by_token, id, spawn }; users = x; }
    unlock(&l);
    return n;
}

static int64_t token_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    k_thread *t = k_self();
    uint64_t *v = (uint64_t *)arg; uint32_t *w = (uint32_t *)arg; uint8_t *b = (uint8_t *)arg;
    int64_t r = 0;
    if ((cmd >> 8 & 0xFF) != 'A') return -L_ENOTTY;
    switch (cmd & 0xFF) {
    case 1: *v = t->token; return 0;
    case 2: t->token = *v; return 0;
    case 3: *v = t->first_token; return 0;
    case 4: t->first_token = *v; return 0;
    case 5: {
        granted *n = malloc(sizeof *n);
        if (!k_copy(&n->token, w, 4 + 4 * PERMS)) { free(n); return -L_EFAULT; }
        lock(&l);
        granted **g = grant_at(n->token), *old = *g;
        n->next = old ? old->next : NULL, *g = n;
        unlock(&l);
        free(old);
        return 0;
    }
    case 6: {
        uint32_t id = *w;
        lock(&l);
        granted **g = grant_at(id), *old = *g;
        if (old) *g = old->next;
        unlock(&l);
        free(old);
        return 0;
    }
    case 7: case 8: {
        uint32_t q[3];
        if (!k_copy(q, w, 12)) return -L_EFAULT;
        if (q[1] >= PERMS * 32) return -L_EINVAL;
        lock(&l);
        granted *g = *grant_at(q[0]);
        if ((cmd & 0xFF) == 7) r = g ? g->bits[q[1] / 32] >> q[1] % 32 & 1 : -L_ENODATA;
        else if (!g) r = -L_ENODATA;
        else if (q[2] & 255) g->bits[q[1] / 32] |= 1u << q[1] % 32;
        else g->bits[q[1] / 32] &= ~(1u << q[1] % 32);
        unlock(&l);
        return r;
    }
    case 11: {
        uint32_t id = *w, bits[PERMS];
        lock(&l);
        granted *g = *grant_at(id);
        if (g) memcpy(bits, g->bits, sizeof bits); else r = -L_ENODATA;
        unlock(&l);
        return r ? r : k_copy(w + 1, bits, sizeof bits) ? 0 : -L_EFAULT;
    }
    case 16: case 17:
        for (int i = 0, n = b[0]; i < n; i++) {
            uint8_t d[208];
            if (!k_copy(d, b + 8 + i * 208, 208)) r = -L_EFAULT; else r = put_entry(d, (cmd & 0xFF) == 16);
            if (r) { b[1] = (uint8_t)i; return r; }
        }
        return 0;
    case 18: return get_entry(b);
    case 19: {
        uint32_t id = *w;
        lock(&l);
        entry **at = entry_at(id), *e = *at;
        if (e) *at = e->next;
        unlock(&l);
        if (e) free(e->content), free(e);
        return e ? 0 : -L_ENOENT;
    }
    case 20: case 22: if (b[0] != 1 && b[0] != 2) return -L_EINVAL; count((cmd & 0xFF) == 22, w[1], w[2], b[0]); return 0;
    case 21: case 23: v[1] = (uint64_t)count((cmd & 0xFF) == 23, w[0], 0, 0); return 0;
    case 24: {
        uint32_t spawn = *w;
        lock(&l);
        for (user **u = &users, *x; (x = *u);) if (x->spawn == spawn) { *u = x->next; free(x); } else u = &x->next;
        unlock(&l);
        return 0;
    }
    case 25: *w = 1; return 0;
    }
    k_missing("access token ioctl", cmd, 0);
    return -L_EINVAL;
}
static void token_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 10 << 8 | 55; }
const k_ops k_token_ops = { .name = "/dev/access_token_id", .ioctl = token_ioctl, .stat = token_stat };
