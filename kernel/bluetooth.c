/* Bluetooth: /dev/harbor-bluetooth, a chip that speaks HCI as over a serial line. The system's own Bluetooth service drives it (addons/chip.c opens
 * it). Behind it is what iOS lets an app do: hear low-energy devices and talk to what they offer (GATT). So here a device's attribute server is
 * played from what iOS found on it. Classic Bluetooth is there for the system to turn on, but never finds anybody. */
#include "kernel.h"
#include "harbor.h"
#include <stdlib.h>
#include <string.h>

enum { LINKS = 8, LIST = 8, MTU = 517, ACL_SIZE = 251, ACL_ROOM = 16 };
enum { SERVICE = 1, CHARACTERISTIC, DESCRIPTOR };
typedef struct packet { struct packet *next; uint32_t n, done; uint8_t d[]; } packet;
typedef struct { uint16_t handle, last; int entry; bool value; } attribute;       /* last: of a service, where it ends; value: a characteristic's */
typedef struct {
    bool used, up; uint8_t address[6];
    harbor_gatt *g; int n; attribute *a; int na; uint8_t *on;                      /* on: what each description of kind 2902 was last set to */
    uint16_t mtu;
    uint8_t in[2048]; uint32_t have;                                               /* a message that comes in pieces */
    uint8_t asked; int asked_entry; uint16_t asked_handle, offset;                 /* what the app still has to answer; 0: nothing */
    uint8_t later[1024]; uint32_t nlater; uint16_t later_handle;                   /* a long write, in pieces */
} link;
typedef struct { k_queue q; packet *first, **last; uint8_t in[4096]; uint32_t have; bool scanning; uint8_t seek[LIST][6], list[LIST][6]; int seeking, listed; link l[LINKS]; } chip;      /* seek: whom it is calling; list: whom it is to call when told to call "the ones on the list" */
static chip *c;                             /* the one that is open */
static harbor_radio radio;
static bool any;
static k_lock l = K_LOCK_INIT;
/* What to tell the app once `l` is free: it may answer at once. */
typedef struct { enum { SCAN, CONNECT, DISCONNECT, READ, WRITE, NOTIFY } what; uint8_t address[6]; int entry; bool on; uint32_t n; uint8_t d[1024]; } wish;
typedef struct { int n; wish *w[LIST + 8]; } wishes;

void harbor_bluetooth(const harbor_radio *r) { radio = *r, any = true; }
bool k_bluetooth_there(void) { return any; }

static int among(uint8_t (*of)[6], int n, const uint8_t *address) { for (int i = 0; i < n; i++) if (!memcmp(of[i], address, 6)) return i; return -1; }
static wish *want(wishes *w, int what, const uint8_t *address) {
    static wish none;
    if (w->n == LEN(w->w)) return &none;
    wish *x = w->w[w->n++] = calloc(1, sizeof *x);
    x->what = what;
    if (address) memcpy(x->address, address, 6);
    return x;
}
static void hang_up(wishes *w, const uint8_t *but) {      /* with l held */
    for (int i = 0; i < c->seeking; i++) if (!but || memcmp(c->seek[i], but, 6)) want(w, DISCONNECT, c->seek[i]);
    c->seeking = 0;
}
static void grant(wishes *w) {              /* without l */
    for (int i = 0; i < w->n; i++) {
        wish *x = w->w[i];
        if (x->what == SCAN) radio.scan(x->on);
        else if (x->what == CONNECT) radio.connect(x->address);
        else if (x->what == DISCONNECT) radio.disconnect(x->address);
        else if (x->what == READ) radio.read(x->address, x->entry);
        else if (x->what == WRITE) radio.write(x->address, x->entry, x->d, x->n, x->on);
        else radio.notify(x->address, x->entry, x->on);
        free(x);
    }
}

/* ---- to the system; with l held ---- */
static uint8_t *put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); return p + 2; }
static unsigned get16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static packet *send(uint32_t n) { packet *p = calloc(1, sizeof *p + n); p->n = n, *c->last = p, c->last = &p->next; k_wake(&c->q); return p; }
static void event(int code, const uint8_t *d, uint32_t n) { packet *p = send(3 + n); p->d[0] = 4, p->d[1] = (uint8_t)code, p->d[2] = (uint8_t)n, memcpy(p->d + 3, d, n); }
static void complete(unsigned op, const uint8_t *d, uint32_t n) { uint8_t b[255] = { 1 }; put16(b + 1, op); memcpy(b + 3, d, MIN(n, 252)); event(0x0E, b, 3 + MIN(n, 252)); }
static void status(unsigned op, uint8_t s) { uint8_t b[4] = { s, 1 }; put16(b + 2, op); event(0x0F, b, 4); }
static void message(int i, unsigned channel, const uint8_t *d, uint32_t n) {
    uint32_t total = n + 4;
    for (uint32_t at = 0; at < total;) {
        uint32_t k = MIN(total - at, (uint32_t)ACL_SIZE);
        packet *p = send(5 + k); uint8_t *o = p->d + 5;
        p->d[0] = 2, put16(p->d + 1, (unsigned)(i + 1) | (at ? 0x1000 : 0x2000)), put16(p->d + 3, k);
        for (uint32_t j = 0; j < k; j++, at++) o[j] = at == 0 ? (uint8_t)n : at == 1 ? (uint8_t)(n >> 8) : at == 2 ? (uint8_t)channel : at == 3 ? (uint8_t)(channel >> 8) : d[at - 4];
    }
}

/* ---- AES, for the few times the system has the chip do it ---- */
static void aes(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]) {
    static uint8_t box[256];
    if (!box[0]) {
        uint8_t p = 1, q = 1;
        do {
            p = (uint8_t)(p ^ p << 1 ^ (p & 0x80 ? 0x1B : 0));
            q ^= (uint8_t)(q << 1), q ^= (uint8_t)(q << 2), q ^= (uint8_t)(q << 4), q ^= q & 0x80 ? 0x09 : 0;
            box[p] = (uint8_t)(q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4) ^ 0x63);
        } while (p != 1);
        box[0] = 0x63;
    }
    uint8_t k[16], s[16], r = 1;
    memcpy(k, key, 16);
    for (int i = 0; i < 16; i++) s[i] = in[i] ^ k[i];
    for (int round = 1; round <= 10; round++) {
        uint8_t t[16];
        for (int i = 0; i < 16; i++) t[i] = box[s[(i + i % 4 * 4) % 16]];
        for (int i = 0; i < 16 && round < 10; i += 4) {
            uint8_t a = t[i], b = t[i + 1], d = t[i + 2], e = t[i + 3], x = a ^ b ^ d ^ e;
#define TWICE(v) ((uint8_t)((v) << 1 ^ ((v) & 0x80 ? 0x1B : 0)))
            uint8_t ab = a ^ b, bd = b ^ d, de = d ^ e, ea = e ^ a;
            t[i] = a ^ x ^ TWICE(ab), t[i + 1] = b ^ x ^ TWICE(bd), t[i + 2] = d ^ x ^ TWICE(de), t[i + 3] = e ^ x ^ TWICE(ea);
        }
        k[0] ^= box[k[13]] ^ r, k[1] ^= box[k[14]], k[2] ^= box[k[15]], k[3] ^= box[k[12]], r = TWICE(r);
        for (int i = 4; i < 16; i++) k[i] ^= k[i - 4];
        for (int i = 0; i < 16; i++) s[i] = t[i] ^ k[i];
    }
    memcpy(out, s, 16);
}

/* ---- links ---- */
static int link_of(const uint8_t *address) { for (int i = 0; i < LINKS; i++) if (c && c->l[i].used && !memcmp(c->l[i].address, address, 6)) return i; return -1; }
static void forget(link *k) { free(k->g), free(k->a), free(k->on); memset(k, 0, sizeof *k); }
static void connected(uint8_t s, int i, const uint8_t *address) {
    uint8_t b[19] = { 1, s };
    put16(b + 2, (unsigned)(i + 1)), b[4] = 0, b[5] = 1, memcpy(b + 6, address, 6), put16(b + 12, 24), put16(b + 14, 0), put16(b + 16, 500), b[18] = 0;
    event(0x3E, b, 19);
}
static void ended(int i, uint8_t why) { uint8_t b[4] = { 0 }; put16(b + 1, (unsigned)(i + 1)), b[3] = why; event(0x05, b, 4); forget(&c->l[i]); }

/* ---- the attributes of a device (ATT) ---- */
static const uint8_t base[12] = { 0xFB, 0x34, 0x9B, 0x5F, 0x80, 0, 0, 0x80, 0, 0x10, 0, 0 };
static int uuid_put(uint8_t *to, const uint8_t u[16]) {     /* in its short form where it has one */
    if (!memcmp(u, base, 12) && !u[14] && !u[15]) { memcpy(to, u + 12, 2); return 2; }
    memcpy(to, u, 16); return 16;
}
static bool uuid_is(const uint8_t u[16], const uint8_t *q, uint32_t n) {
    if (n == 16) return !memcmp(u, q, 16);
    return n == 2 && !memcmp(u, base, 12) && !memcmp(u + 12, q, 2) && !u[14] && !u[15];
}
static bool short_is(const uint8_t u[16], unsigned v) { uint8_t q[2]; put16(q, v); return uuid_is(u, q, 2); }
static void number_all(link *k) {
    k->a = calloc((size_t)k->n * 2 + 1, sizeof *k->a), k->on = calloc((size_t)k->n + 1, 1), k->na = 0;
    int s = -1; uint16_t h = 1;
    for (int i = 0; i < k->n; i++) {
        if (k->g[i].kind == SERVICE) s = k->na;
        k->a[k->na++] = (attribute){ h++, 0, i, false };
        if (k->g[i].kind == CHARACTERISTIC) k->a[k->na++] = (attribute){ h++, 0, i, true };
        if (s >= 0) k->a[s].last = (uint16_t)(h - 1);
    }
}
static int kind_put(const link *k, const attribute *a, uint8_t *to) {       /* what sort of attribute it is, as an identifier */
    const harbor_gatt *g = &k->g[a->entry];
    if (a->value || g->kind == DESCRIPTOR) return uuid_put(to, g->uuid);
    put16(to, g->kind == SERVICE ? 0x2800 : 0x2803);
    return 2;
}
static int own_value(const link *k, const attribute *a, uint8_t *to) {      /* of those that we know without asking; -1: ask */
    const harbor_gatt *g = &k->g[a->entry];
    if (a->value) return -1;
    if (g->kind == SERVICE) return uuid_put(to, g->uuid);
    if (g->kind == CHARACTERISTIC) { to[0] = g->properties, put16(to + 1, a->handle + 1u); return 3 + uuid_put(to + 3, g->uuid); }
    if (short_is(g->uuid, 0x2902)) { put16(to, k->on[a->entry]); return 2; }
    return -1;
}
static void refuse(int i, uint8_t op, unsigned handle, uint8_t why) { uint8_t b[5] = { 1, op }; put16(b + 2, handle), b[4] = why; message(i, 4, b, 5); }
static attribute *at_handle(link *k, unsigned h) { return h && h <= (unsigned)k->na ? &k->a[h - 1] : NULL; }     /* they are numbered without gaps */
static int owner(const link *k, int entry) { while (entry >= 0 && k->g[entry].kind != CHARACTERISTIC) entry--; return entry; }

static void answer_read(int i, uint8_t op, unsigned handle, unsigned offset, const uint8_t *d, uint32_t n) {
    link *k = &c->l[i]; uint8_t b[MTU + 8];
    if (op == 0x08) {
        n = MIN(n, MIN(253u, k->mtu - 4u));
        b[0] = 0x09, b[1] = (uint8_t)(n + 2), put16(b + 2, handle), memcpy(b + 4, d, n);
        message(i, 4, b, n + 4);
        return;
    }
    if (offset > n) { refuse(i, op, handle, 0x07); return; }
    n = MIN(n - offset, k->mtu - 1u);
    b[0] = op + 1, memcpy(b + 1, d + offset, n);
    message(i, 4, b, n + 1);
}
static void set(int i, const attribute *a, const uint8_t *d, uint32_t n, uint8_t op, wishes *w) {
    link *k = &c->l[i]; const harbor_gatt *g = &k->g[a->entry]; bool answer = op != 0x52;
    if (!a->value && g->kind != DESCRIPTOR) { if (answer) refuse(i, op, a->handle, 0x03); return; }
    wish *x = want(w, WRITE, k->address);
    x->entry = a->entry, x->on = answer, x->n = MIN(n, sizeof x->d), memcpy(x->d, d, x->n);
    if (!a->value && short_is(g->uuid, 0x2902)) x->what = NOTIFY, x->entry = owner(k, a->entry), x->on = n && (d[0] & 3), k->on[a->entry] = n ? d[0] & 3 : 0;
    if (answer) k->asked = op, k->asked_entry = x->entry, k->asked_handle = a->handle;
}
static void att(int i, const uint8_t *p, uint32_t n, wishes *w) {
    link *k = &c->l[i]; uint8_t op = p[0], b[MTU + 32]; uint32_t o = 0;
    unsigned from = n >= 5 ? get16(p + 1) : 0, to = n >= 5 ? get16(p + 3) : 0;
    bool range = op == 0x04 || op == 0x06 || op == 0x08 || op == 0x10;
    if (range && (!from || from > to || n < 5)) { refuse(i, op, from, 0x01); return; }
    if (k->asked && op != 0x52 && op != 0x1E) return;          /* one at a time */
    switch (op) {
    case 0x02: if (n >= 3) k->mtu = (uint16_t)MAX(23u, MIN(get16(p + 1), (unsigned)MTU)); b[0] = 3, put16(b + 1, MTU); message(i, 4, b, 3); return;
    case 0x04: {
        int size = 0;
        b[0] = 0x05, o = 2;
        for (unsigned h = from; h <= to && h <= (unsigned)k->na; h++) {
            uint8_t u[16]; int s = kind_put(k, at_handle(k, h), u);
            if ((size && s != size) || o + 2 + (uint32_t)s > k->mtu) break;
            size = s, put16(b + o, h), memcpy(b + o + 2, u, (size_t)s), o += 2 + (uint32_t)s;
        }
        b[1] = size == 2 ? 1 : 2;
        if (size) message(i, 4, b, o); else refuse(i, op, from, 0x0A);
        return;
    }
    case 0x06:
        b[0] = 0x07, o = 1;
        for (int j = 0; j < k->na && n >= 7 && get16(p + 5) == 0x2800; j++) {
            attribute *a = &k->a[j];
            if (a->value || k->g[a->entry].kind != SERVICE || a->handle < from || a->handle > to || !uuid_is(k->g[a->entry].uuid, p + 7, n - 7)) continue;
            if (o + 4 > k->mtu) break;
            put16(b + o, a->handle), put16(b + o + 2, a->last), o += 4;
        }
        if (o > 1) message(i, 4, b, o); else refuse(i, op, from, 0x0A);
        return;
    case 0x08: case 0x10: {
        int size = 0;
        b[0] = op + 1, o = 2;
        for (unsigned h = from; h <= to && h <= (unsigned)k->na; h++) {
            attribute *a = at_handle(k, h); uint8_t u[16], full[16], v[32]; int s = kind_put(k, a, u);
            memcpy(full, u, 16); if (s == 2) memcpy(full, base, 12), full[12] = u[0], full[13] = u[1], full[14] = full[15] = 0;
            if (!uuid_is(full, p + 5, n - 5)) continue;
            if (op == 0x10 && (a->value || k->g[a->entry].kind != SERVICE)) { refuse(i, op, from, 0x10); return; }
            int m = own_value(k, a, v);
            if (m < 0) {
                if (size) break;
                want(w, READ, k->address)->entry = a->entry;
                k->asked = op, k->asked_entry = a->entry, k->asked_handle = a->handle, k->offset = 0;
                return;
            }
            uint32_t head = op == 0x10 ? 4 : 2;
            if ((size && m != size) || o + head + (uint32_t)m > k->mtu) break;
            size = m, b[1] = (uint8_t)(head + (uint32_t)m), put16(b + o, h);
            if (op == 0x10) put16(b + o + 2, a->last);
            memcpy(b + o + head, v, (size_t)m), o += head + (uint32_t)m;
        }
        if (size) message(i, 4, b, o); else refuse(i, op, from, 0x0A);
        return;
    }
    case 0x0A: case 0x0C: {
        attribute *a = n >= 3 ? at_handle(k, get16(p + 1)) : NULL; uint8_t v[32]; unsigned offset = op == 0x0C && n >= 5 ? get16(p + 3) : 0;
        if (!a) { refuse(i, op, n >= 3 ? get16(p + 1) : 0, 0x01); return; }
        int m = own_value(k, a, v);
        if (m >= 0) { answer_read(i, op, a->handle, offset, v, (uint32_t)m); return; }
        want(w, READ, k->address)->entry = a->entry;
        k->asked = op, k->asked_entry = a->entry, k->asked_handle = a->handle, k->offset = (uint16_t)offset;
        return;
    }
    case 0x12: case 0x52: {
        attribute *a = n >= 3 ? at_handle(k, get16(p + 1)) : NULL;
        if (a) set(i, a, p + 3, n - 3, op, w); else if (op == 0x12) refuse(i, op, n >= 3 ? get16(p + 1) : 0, 0x01);
        return;
    }
    case 0x16: {
        if (n < 5 || !at_handle(k, get16(p + 1))) { refuse(i, op, 0, 0x01); return; }
        if (get16(p + 3) != k->nlater || k->nlater + n - 5 > sizeof k->later) { refuse(i, op, get16(p + 1), 0x07); return; }
        k->later_handle = (uint16_t)get16(p + 1), memcpy(k->later + k->nlater, p + 5, n - 5), k->nlater += n - 5;
        memcpy(b, p, MIN(n, sizeof b)), b[0] = 0x17;
        message(i, 4, b, MIN(n, sizeof b));
        return;
    }
    case 0x18: {
        attribute *a = k->nlater && n >= 2 && p[1] ? at_handle(k, k->later_handle) : NULL;
        if (a) set(i, a, k->later, k->nlater, op, w); else { b[0] = 0x19; message(i, 4, b, 1); }
        k->nlater = 0;
        return;
    }
    case 0x1E: return;
    }
    if (!(op & 0x40)) refuse(i, op, 0, 0x06);
}
static void heard(int i, unsigned channel, const uint8_t *p, uint32_t n, wishes *w) {
    if (!n) return;
    if (channel == 4) att(i, p, n, w);
    else if (channel == 6) { uint8_t b[2] = { 5, 5 }; if (p[0] != 5) message(i, 6, b, 2); }        /* iOS pairs by itself, when a device asks for it */
    else if (channel == 5 && n >= 4 && !(p[0] == 1 || p[0] == 0x13 || p[0] == 0x15)) { uint8_t b[6] = { 1, p[1], 2, 0, 0, 0 }; message(i, 5, b, 6); }
}

/* ---- what the app says ---- */
static void seen(uint8_t kind, const uint8_t address[6], int rssi, const uint8_t *d, size_t n) {
    uint8_t b[64] = { 2, 1, kind, 1 };
    memcpy(b + 4, address, 6), b[10] = (uint8_t)n, memcpy(b + 11, d, n), b[11 + n] = (uint8_t)(int8_t)rssi;
    event(0x3E, b, 12 + (uint32_t)n);
}
void harbor_radio_seen(const uint8_t address[6], bool connectable, int rssi, const uint8_t *d, size_t n) {
    lock(&l);
    if (c && c->scanning) {
        uint32_t waiting = 0;
        for (packet *p = c->first; p && waiting < 64; p = p->next) waiting++;
        size_t first = 0, second;           /* what doesn't fit in the advertisement comes with the answer to the search, in whole pieces */
        while (first < n && first + 1u + d[first] <= MIN(n, 31)) first += 1u + d[first];
        second = first;
        while (second < n && second + 1u + d[second] <= MIN(n, first + 31)) second += 1u + d[second];
        if (waiting < 64) {
            seen(connectable ? 0 : 3, address, rssi, d, first);
            if (connectable) seen(4, address, rssi, d + first, second - first);     /* OpenHarmony waits for it before it tells anyone */
        }
    }
    unlock(&l);
}
void harbor_radio_connected(const uint8_t address[6], const harbor_gatt *g, int n) {
    lock(&l);
    int i = c && among(c->seek, c->seeking, address) >= 0 ? 0 : LINKS; wishes w = { 0 };
    while (i < LINKS && c->l[i].used) i++;
    if (i < LINKS) {
        link *k = &c->l[i];
        hang_up(&w, address);               /* the first who answers ends the call to all */
        k->used = k->up = true, k->mtu = 23, k->n = n, k->g = malloc((size_t)n * sizeof *g + 1);
        memcpy(k->address, address, 6), memcpy(k->g, g, (size_t)n * sizeof *g);
        number_all(k);
        connected(0, i, address);
    }
    unlock(&l);
    grant(&w);
    if (i == LINKS && any) radio.disconnect(address);
}
void harbor_radio_gone(const uint8_t address[6]) {
    lock(&l);
    int i = link_of(address);
    if (i >= 0) ended(i, 0x13);
    else if (c && (i = among(c->seek, c->seeking, address)) >= 0) {
        memmove(c->seek + i, c->seek + i + 1, (size_t)(--c->seeking - i) * 6);
        if (!c->seeking) connected(0x3E, 0, address);
    }
    unlock(&l);
}
void harbor_radio_answer(const uint8_t address[6], int entry, int error, const uint8_t *d, size_t n) {
    lock(&l);
    int i = link_of(address);
    if (i >= 0 && c->l[i].asked && c->l[i].asked_entry == entry) {
        link *k = &c->l[i]; uint8_t op = k->asked, done = op + 1;
        k->asked = 0;
        if (error) refuse(i, op, k->asked_handle, error > 0 && error < 256 ? (uint8_t)error : 0x0E);
        else if (op == 0x12 || op == 0x18) message(i, 4, &done, 1);
        else answer_read(i, op, k->asked_handle, k->offset, d, (uint32_t)n);
    }
    unlock(&l);
}
void harbor_radio_news(const uint8_t address[6], int entry, const uint8_t *d, size_t n) {
    lock(&l);
    int i = link_of(address); link *k = i >= 0 ? &c->l[i] : NULL;
    for (int j = 0; k && j < k->na; j++) if (k->a[j].value && k->a[j].entry == entry) {
        uint8_t b[MTU]; bool surely = false; uint32_t m = MIN((uint32_t)n, k->mtu - 3u);
        for (int e = entry + 1; e < k->n && k->g[e].kind == DESCRIPTOR; e++) if (short_is(k->g[e].uuid, 0x2902)) surely = k->on[e] == 2;
        b[0] = surely ? 0x1D : 0x1B, put16(b + 1, k->a[j].handle), memcpy(b + 3, d, m);
        message(i, 4, b, m + 3);
        break;
    }
    unlock(&l);
}

/* ---- commands ---- */
static void command(unsigned op, const uint8_t *p, uint32_t n, wishes *w) {
    static const struct { uint16_t op; uint8_t n; } sizes[] = {        /* answers that are more than that it worked; what is not said below is 0 */
        { 0x0409, 7 }, { 0x040B, 7 }, { 0x040C, 7 }, { 0x040D, 7 }, { 0x0419, 0 }, { 0x080C, 5 }, { 0x080D, 3 }, { 0x080E, 3 }, { 0x0C0D, 5 }, { 0x0C12, 3 }, { 0x0C14, 249 }, { 0x0C15, 3 },
        { 0x0C17, 3 }, { 0x0C19, 2 }, { 0x0C1B, 5 }, { 0x0C1D, 5 }, { 0x0C1F, 2 }, { 0x0C23, 4 }, { 0x0C25, 3 }, { 0x0C38, 2 }, { 0x0C39, 5 }, { 0x0C46, 2 }, { 0x0C51, 242 }, { 0x0C55, 2 }, { 0x0C57, 33 },
        { 0x0C58, 2 }, { 0x0C6C, 3 }, { 0x0C79, 2 }, { 0x1001, 9 }, { 0x1002, 65 }, { 0x1003, 9 }, { 0x1004, 11 }, { 0x1005, 8 }, { 0x1009, 7 }, { 0x100B, 3 }, { 0x1405, 4 }, { 0x2002, 4 }, { 0x2003, 9 },
        { 0x2007, 2 }, { 0x200F, 2 }, { 0x2015, 8 }, { 0x2017, 17 }, { 0x2018, 9 }, { 0x201A, 3 }, { 0x201B, 3 }, { 0x201C, 9 }, { 0x2022, 3 }, { 0x2023, 5 }, { 0x202A, 2 }, { 0x202B, 7 }, { 0x202C, 7 }, { 0x202F, 9 },
    };
    uint8_t r[252] = { 0 }; uint32_t size = 1;
    for (size_t i = 0; i < LEN(sizes); i++) if (sizes[i].op == op && sizes[i].n) size = sizes[i].n;
    link *k = n >= 2 && (get16(p) & 0xFFF) && (get16(p) & 0xFFF) <= LINKS ? &c->l[(get16(p) & 0xFFF) - 1] : NULL;
    if (k && !k->used) k = NULL;
    switch (op) {
    case 0x0401: { uint8_t no = 0; status(op, 0); event(0x01, &no, 1); return; }                   /* looking for classic devices: none */
    case 0x0405: case 0x0419: case 0x041B: case 0x041C: case 0x041D: case 0x041F: {                 /* calling one, asking its name */
        uint8_t b[255] = { 0x04 };
        status(op, 0);
        if (op == 0x0405 && n >= 6) memcpy(b + 3, p, 6), b[9] = 1, event(0x03, b, 11);
        else if (op == 0x0419 && n >= 6) memcpy(b + 1, p, 6), event(0x07, b, 255);
        else if (op == 0x041D && k) { b[0] = 0, put16(b + 1, get16(p)), b[3] = 9, b[4] = 0x4C; event(0x0C, b, 8); }
        return;
    }
    case 0x0406: {
        status(op, k ? 0 : 0x02);
        if (k) { want(w, DISCONNECT, k->address); ended((int)(k - c->l), 0x16); }
        return;
    }
    case 0x0C03:
        for (int i = 0; i < LINKS; i++) if (c->l[i].used) { want(w, DISCONNECT, c->l[i].address); forget(&c->l[i]); }
        hang_up(w, NULL);
        if (c->scanning) want(w, SCAN, NULL)->on = false;
        c->scanning = false, c->listed = 0;
        break;
    case 0x0C12: case 0x0C0D: break;
    case 0x0C6C: r[1] = 1; break;
    case 0x0C39: r[1] = 1, r[2] = 0x33, r[3] = 0x8B, r[4] = 0x9E; break;
    case 0x0C38: r[1] = 4; break;
    case 0x0C1B: case 0x0C1D: put16(r + 1, 0x800), put16(r + 3, 0x12); break;
    case 0x1001: r[1] = 9, r[4] = 9, r[5] = 0x4C; break;                    /* Bluetooth 5.0 */
    case 0x1002: r[1 + 24] = 0x60, r[1 + 25] = 0xF7, r[1 + 26] = 0xFF, r[1 + 27] = 0xFF, r[1 + 28] = 0x07, r[1 + 5] = 0xC0, r[1 + 10] = 0x40, r[1 + 14] = 0xE8, r[1 + 15] = 0x02; break;
    case 0x1003: case 0x1004: {
        static const uint8_t f[8] = { 0x23, 0, 0, 0, 0x40, 0, 0x08, 0x80 };                          /* classic, low energy, simple pairing, more pages */
        if (op == 0x1003) memcpy(r + 1, f, 8);
        else { r[1] = n ? p[0] : 0, r[2] = 1; if (!r[1]) memcpy(r + 3, f, 8); else if (r[1] == 1) r[3] = 0x03; }
        break;
    }
    case 0x1005: put16(r + 1, 1021), r[3] = 60, put16(r + 4, 8), put16(r + 6, 4); break;
    case 0x1009: r[1] = 0x01, r[2] = 0x72, r[3] = 0x6F, r[4] = 0x62, r[5] = 0x72, r[6] = 0x48; break;
    case 0x2002: put16(r + 1, ACL_SIZE), r[3] = ACL_ROOM; break;
    case 0x2003: r[1] = 0x01; break;
    case 0x200F: r[1] = LIST; break;
    case 0x2010: c->listed = 0; break;
    case 0x2011:
        if (n < 7) r[0] = 0x12;
        else if (among(c->list, c->listed, p + 1) < 0) { if (c->listed == LIST) r[0] = 0x07; else memcpy(c->list[c->listed++], p + 1, 6); }
        break;
    case 0x2012: {
        int i = n >= 7 ? among(c->list, c->listed, p + 1) : -1;
        if (i >= 0) memmove(c->list + i, c->list + i + 1, (size_t)(--c->listed - i) * 6);
        break;
    }
    case 0x2015: put16(r + 1, get16(p)), memset(r + 3, 0xFF, 4), r[7] = 0x1F; break;
    case 0x2017: { uint8_t key[16], in[16], out[16]; if (n < 32) { size = 1, r[0] = 0x12; break; } for (int i = 0; i < 16; i++) key[i] = p[15 - i], in[i] = p[31 - i]; aes(key, in, out); for (int i = 0; i < 16; i++) r[1 + i] = out[15 - i]; break; }
    case 0x2018: arc4random_buf(r + 1, 8); break;
    case 0x201C: memset(r + 1, 0xFF, 5), r[6] = 0x03; break;
    case 0x2022: put16(r + 1, get16(p)); break;
    case 0x2023: put16(r + 1, 27), put16(r + 3, 328); break;
    case 0x202F: put16(r + 1, ACL_SIZE), put16(r + 3, 2120), put16(r + 5, ACL_SIZE), put16(r + 7, 2120); break;
    case 0x200C:
        if (n && c->scanning != (p[0] != 0)) want(w, SCAN, NULL)->on = c->scanning = p[0] != 0;
        break;
    case 0x200D:
        if (n < 25 || c->seeking || p[4] > 1) { status(op, c->seeking ? 0x0C : 0x12); return; }
        if (!p[4]) memcpy(c->seek[c->seeking++], p + 6, 6);
        else for (int i = 0; i < c->listed; i++) if (link_of(c->list[i]) < 0) memcpy(c->seek[c->seeking++], c->list[i], 6);
        for (int i = 0; i < c->seeking; i++) want(w, CONNECT, c->seek[i]);
        status(op, 0);
        return;
    case 0x200E:
        if (!c->seeking) { r[0] = 0x0C; break; }
        { uint8_t none[6] = { 0 }; complete(op, r, 1), connected(0x02, 0, none); }
        hang_up(w, NULL);
        return;
    case 0x2013: { status(op, k ? 0 : 0x02); if (k) { uint8_t b[10] = { 3, 0 }; put16(b + 2, get16(p)), put16(b + 4, 24), put16(b + 6, 0), put16(b + 8, 500); event(0x3E, b, 10); } return; }
    case 0x2016: { status(op, k ? 0 : 0x02); if (k) { uint8_t b[12] = { 4, 0 }; put16(b + 2, get16(p)), b[4] = 1; event(0x3E, b, 12); } return; }
    case 0x2019: status(op, 0x06); return;
    case 0x2025: case 0x2026: case 0x2032: status(op, 0x01); return;
    }
    if (op >> 10 == 1 && size == 1) { status(op, 0); return; }
    complete(op, r, size);
}
static void data(const uint8_t *p, uint32_t n, wishes *w) {
    unsigned h = get16(p) & 0xFFF, first = get16(p) >> 12 & 3;
    if (!h || h > LINKS || !c->l[h - 1].used) return;
    link *k = &c->l[h - 1]; uint8_t b[5] = { 1 };
    put16(b + 1, h), put16(b + 3, 1);
    event(0x13, b, 5);                      /* it is gone */
    p += 4, n -= 4;
    if (first != 1) k->have = 0;
    if (k->have + n > sizeof k->in) { k->have = 0; return; }
    memcpy(k->in + k->have, p, n), k->have += n;
    if (k->have < 4 || k->have < get16(k->in) + 4) return;
    k->have = 0;
    heard((int)h - 1, get16(k->in + 2), k->in + 4, get16(k->in), w);
}

/* ---- the file ---- */
static int64_t bt_write(k_file *f, const void *from, uint64_t n, int64_t at) {
    wishes w = { 0 }; uint64_t done = 0;
    while (done < n) {
        lock(&l);
        chip *x = f->p; uint32_t k = (uint32_t)MIN(n - done, sizeof x->in - x->have);
        if (x != c) { unlock(&l); return -L_EIO; }
        if (!k_copy(x->in + x->have, (const char *)from + done, k)) { unlock(&l); return -L_EFAULT; }
        x->have += k, done += k;
        uint32_t used = 0;
        while (x->have > used && w.n < (int)LEN(w.w) - 2) {
            const uint8_t *p = x->in + used; uint32_t have = x->have - used, head = p[0] == 1 || p[0] == 3 ? 4 : 5;
            if (p[0] < 1 || p[0] > 5) { used++; continue; }
            if (have < head) break;
            uint32_t body = head == 4 ? p[3] : get16(p + 3);
            if (head + body > sizeof x->in) { used = x->have; break; }
            if (have < head + body) break;
            if (p[0] == 1) command(get16(p + 1), p + 4, body, &w); else if (p[0] == 2) data(p + 1, body + 4, &w);
            used += head + body;
        }
        memmove(x->in, x->in + used, x->have - used), x->have -= used;
        unlock(&l);
        grant(&w), w.n = 0;
    }
    return (int64_t)n;
}
static int64_t bt_read(k_file *f, void *to, uint64_t n, int64_t at) {
    chip *x = f->p; uint64_t done = 0;
    if (!n) return 0;
    if (!x->first && !k_blocking(f)) return -L_EAGAIN;
    if (K_WAIT(&x->q, 0, x->first != NULL) < 0) return -RESTART_AGAIN;
    lock(&l);
    while (x->first && done < n) {
        packet *p = x->first; uint32_t k = (uint32_t)MIN(n - done, p->n - p->done);
        if (!k_copy((char *)to + done, p->d + p->done, k)) { unlock(&l); return -L_EFAULT; }
        p->done += k, done += k;
        if (p->done == p->n) { if (!(x->first = p->next)) x->last = &x->first; free(p); }
    }
    unlock(&l);
    return done ? (int64_t)done : -L_EAGAIN;
}
static int bt_poll(k_file *f, k_poll *w) { chip *x = f->p; if (w) w->add(w, &x->q); return P_OUT | (x->first ? P_IN : 0); }
static void bt_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 10 << 8 | 200; }
static void bt_close(k_file *f) {
    chip *x = f->p; wishes w = { 0 };
    lock(&l);
    if (c == x) c = NULL;
    if (x->scanning) want(&w, SCAN, NULL)->on = false;
    for (int i = 0; i < x->seeking; i++) want(&w, DISCONNECT, x->seek[i]);
    uint8_t up[LINKS][6]; int n = 0;
    for (int i = 0; i < LINKS; i++) if (x->l[i].used) { memcpy(up[n++], x->l[i].address, 6); forget(&x->l[i]); }
    unlock(&l);
    grant(&w);
    for (int i = 0; i < n; i++) radio.disconnect(up[i]);
    for (packet *p = x->first, *q; p; p = q) q = p->next, free(p);
    free(x);
}
static const k_ops bt_ops = { .name = "/dev/harbor-bluetooth", .read = bt_read, .write = bt_write, .poll = bt_poll, .stat = bt_stat, .close = bt_close };
int64_t k_bluetooth_open(k_file **out) {
    if (!any) return -L_ENODEV;
    chip *x = calloc(1, sizeof *x);
    k_queue_init(&x->q), x->last = &x->first;
    lock(&l);
    bool busy = c != NULL;
    if (!busy) c = x;
    unlock(&l);
    if (busy) { free(x); return -L_EBUSY; }
    *out = k_file_new(&bt_ops, x, 2);
    return 0;
}
