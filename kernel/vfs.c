/* The file tree. A name a program uses goes through its own table of mounts to one name that is the same for everybody, and that is one of:
 *
 *   /proc, /sys, devices       made up on the spot (proc_fs.c, dev.c)
 *   what programs wrote        a file of the app below k_root. Its owner, mode and kind as OpenHarmony means them are in an attribute of it
 *   the system as delivered    never changes; its names are all in memory, its files below k_system, its programs in the packs */
#include "kernel.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/xattr.h>
#include <unistd.h>

char k_root[1024], k_system[1024];
int k_data_file = -1;
#define NAME 1024

/* ---- the system as delivered ---- */
typedef struct node { char *path, *link; k_program *prog; k_inside *inside; int64_t size; uint32_t mode; char kind; struct node *next, *child, *sibling; } node;
static node *table[16384];
static uint32_t hash(const char *s, size_t n) { uint32_t h = 2166136261u; while (n--) h = (h ^ (uint8_t)*s++) * 16777619; return h % LEN(table); }
static node *find_n(const char *p, size_t n) {
    for (node *x = table[hash(p, n)]; x; x = x->next) if (!strncmp(x->path, p, n) && !x->path[n]) return x;
    return NULL;
}
static node *find(const char *p) { return find_n(p, strlen(p)); }
static node *put(const char *path, char kind) {
    node *x = find(path);
    if (x) return x;
    x = calloc(1, sizeof *x);
    x->path = strdup(path), x->kind = kind;
    uint32_t h = hash(path, strlen(path));
    x->next = table[h], table[h] = x;
    const char *slash = strrchr(path, '/');
    if (path[1]) {
        char up[NAME]; snprintf(up, sizeof up, "%.*s", (int)(slash - path), path);
        node *d = put(*up ? up : "/", 'D');
        x->sibling = d->child, d->child = x;
    }
    return x;
}
const k_program *k_program_at(const char *path) {
    for (int i = 0; i < 8; i++) {
        node *x = find(path);
        if (!x) return NULL;
        if (x->prog) return x->prog;
        if (!x->link) return NULL;
        static __thread char to[NAME];
        char s[NAME];
        if (*x->link == '/') snprintf(s, sizeof s, "%s", x->link);
        else snprintf(s, sizeof s, "%.*s/%s", (int)(strrchr(path, '/') - path), path, x->link);
        strcpy(to, s), path = to;
    }
    return NULL;
}

/* ---- what a file of the app stands for ---- */
typedef struct { uint32_t mode, uid, gid, rdev; } k_attr;
#ifdef __APPLE__
#define GETX(p, n, b, s) getxattr(p, n, b, s, 0, XATTR_NOFOLLOW)
#define SETX(p, n, b, s) setxattr(p, n, b, s, 0, XATTR_NOFOLLOW)
#define FGETX(f, n, b, s) fgetxattr(f, n, b, s, 0, 0)
#define FSETX(f, n, b, s) fsetxattr(f, n, b, s, 0, 0)
#define LISTX(p, b, s) listxattr(p, b, s, XATTR_NOFOLLOW)
#define DELX(p, n) removexattr(p, n, XATTR_NOFOLLOW)
#define OURS "harbor"
#define THEIRS "x."
#define ATIME(s) (s)->st_atimespec
#define MTIME(s) (s)->st_mtimespec
#define CTIME(s) (s)->st_ctimespec
#else
#define GETX lgetxattr
#define SETX(p, n, b, s) lsetxattr(p, n, b, s, 0)
#define FGETX fgetxattr
#define FSETX(f, n, b, s) fsetxattr(f, n, b, s, 0)
#define LISTX llistxattr
#define DELX lremovexattr
#define OURS "user.harbor"
#define THEIRS "user.x."
#define ATIME(s) (s)->st_atim
#define MTIME(s) (s)->st_mtim
#define CTIME(s) (s)->st_ctim
#endif

static void host_stat(const struct stat *h, const k_attr *a, struct l_stat *s) {
    memset(s, 0, sizeof *s);
    s->dev = 0xFD01, s->ino = (uint64_t)h->st_ino, s->nlink = (uint32_t)h->st_nlink, s->size = h->st_size, s->blksize = 4096, s->blocks = h->st_blocks;
    s->mode = S_ISDIR(h->st_mode) ? 040755 : S_ISLNK(h->st_mode) ? 0120777 : S_ISREG(h->st_mode) ? 0100644 : 020666;
    if (a) { s->mode = a->mode, s->uid = a->uid, s->gid = a->gid, s->rdev = a->rdev; if (S_ISDIR(h->st_mode)) s->mode = (s->mode & 07777) | 040000; }
    s->atime = ATIME(h).tv_sec, s->atime_ns = ATIME(h).tv_nsec, s->mtime = MTIME(h).tv_sec, s->mtime_ns = MTIME(h).tv_nsec, s->ctime = CTIME(h).tv_sec, s->ctime_ns = CTIME(h).tv_nsec;
}
static bool host_path(const char *real, char out[NAME * 2]) { return (size_t)snprintf(out, NAME * 2, "%s%s", k_root, real) < NAME * 2; }
static bool fixed_part(const char *real) { return !strncmp(real, "/system", 7) || !strncmp(real, "/vendor", 7); }
static void stock_stat(node *x, struct l_stat *s) {
    memset(s, 0, sizeof *s);
    s->dev = 0xFD00, s->ino = 1000 + ((uint64_t)x >> 4 & 0xFFFFFFFF), s->nlink = 1, s->blksize = 4096;
    s->mode = x->kind == 'D' ? 040755 : x->kind == 'L' ? 0120777 : x->kind == 'P' ? 0100755 : 0100000 | x->mode;
    s->size = x->kind == 'D' ? 4096 : x->link ? (int64_t)strlen(x->link) : x->size;
    s->blocks = (s->size + 511) / 512;
    s->atime = s->mtime = s->ctime = 1766424360;
}

/* ---- mounts ---- */
typedef struct { char *at, *to, *kind; bool ro; } k_mount;
struct k_names { _Atomic int refs; k_lock l; k_mount *m; int n; char root[256]; };
k_names k_first_names = { .refs = 1, .l = K_LOCK_INIT };
static _Atomic int tmp_n;
k_names *k_names_copy(k_names *o) {
    k_names *n = calloc(1, sizeof *n);
    k_lock l = K_LOCK_INIT; n->l = l; n->refs = 1;
    lock(&o->l);
    n->n = o->n, n->m = malloc(sizeof *n->m * (size_t)(n->n + 1)), strcpy(n->root, o->root);
    for (int i = 0; i < n->n; i++) n->m[i] = (k_mount){ strdup(o->m[i].at), strdup(o->m[i].to), strdup(o->m[i].kind), o->m[i].ro };
    unlock(&o->l);
    return n;
}
void k_names_put(k_names *n) {
    if (atomic_fetch_sub(&n->refs, 1) != 1) return;
    for (int i = 0; i < n->n; i++) free(n->m[i].at), free(n->m[i].to), free(n->m[i].kind);
    free(n->m), free(n);
}
k_names *k_names_hold(k_names *n) { atomic_fetch_add(&n->refs, 1); return n; }
/* The process sees n from now on. The old one stays if another thread may be looking at it. */
void k_names_use(k_process *p, k_names *n) { k_names *old = p->names; p->names = n; if (p->nthreads == 1) k_names_put(old); }
static bool below(const char *p, const char *dir, size_t n) { return !strncmp(p, dir, n) && (!p[n] || p[n] == '/' || (n == 1 && *dir == '/')); }
/* The one name behind the name a program sees; both full and tidy. */
static bool real_name(k_names *ns, const char *seen, char out[NAME]) {
    char abs[NAME]; bool ro = false;
    lock(&ns->l);
    int l = snprintf(abs, sizeof abs, "%s%s", ns->root, seen);
    if (l > 1 && abs[l - 1] == '/') abs[l - 1] = 0;
    int best = -1; size_t len = 0;
    for (int i = ns->n; i-- > 0;) { size_t n = strlen(ns->m[i].at); if (n > len && below(abs, ns->m[i].at, n)) best = i, len = n; }
    if (best >= 0) {
        const char *rest = abs + (len == 1 ? 0 : len), *to = ns->m[best].to;
        ro = ns->m[best].ro;
        snprintf(out, NAME, "%s%s", !strcmp(to, "/") && *rest ? "" : to, rest);
    } else strcpy(out, abs);
    unlock(&ns->l);
    if (!*out) strcpy(out, "/");
    return ro;
}

/* ---- walking ---- */
typedef struct { char seen[NAME], real[NAME]; char kind; node *stock; struct l_stat st; bool ro; } k_place;     /* kind 0: not there, but its folder is */

static int look(k_place *p, bool want) {        /* what is at p->real */
    p->kind = 0, p->stock = NULL;
    const char *r = p->real;
    char link[NAME];
    if ((!strncmp(r, "/proc", 5) && (!r[5] || r[5] == '/')) || (!strncmp(r, "/sys", 4) && (!r[4] || r[4] == '/'))) {
        int k = k_proc_kind(r, link, sizeof link);
        if (!k) return -L_ENOENT;
        memset(&p->st, 0, sizeof p->st);
        p->kind = (char)(k - 32), p->st.dev = 4, p->st.ino = hash(r, strlen(r)) + 7, p->st.nlink = 1, p->st.blksize = 4096;
        p->st.mode = k == 'd' ? 040555 : k == 'l' ? 0120777 : 0100644;
        return 0;
    }
    if (!fixed_part(r)) {
        if (!strncmp(r, "/dev/", 5) && k_dev_known(r)) {
            p->kind = 'C'; memset(&p->st, 0, sizeof p->st);
            uint32_t major = 10, minor = hash(r, strlen(r)) & 0xFF;
            const struct { const char *n; uint32_t a, b; } known[] = { { "null", 1, 3 }, { "zero", 1, 5 }, { "full", 1, 7 }, { "random", 1, 8 }, { "urandom", 1, 9 }, { "kmsg", 1, 11 }, { "tty", 5, 0 }, { "dri/card0", 226, 0 }, { "dri/renderD128", 226, 128 } };
            for (size_t i = 0; i < LEN(known); i++) if (!strcmp(r + 5, known[i].n)) major = known[i].a, minor = known[i].b;
            unsigned ev; if (sscanf(r + 5, "input/event%u", &ev) == 1) major = 13, minor = 64 + ev;
            p->st = (struct l_stat){ .dev = 5, .ino = 50 + major * 256 + minor, .mode = 020666, .nlink = 1, .rdev = major << 8 | minor, .blksize = 4096 };
            return 0;
        }
        char h[NAME * 2]; struct stat s; k_attr a;
        if (host_path(r, h) && !lstat(h, &s)) {
            bool have = !S_ISLNK(s.st_mode) && GETX(h, OURS, &a, sizeof a) == sizeof a;
            host_stat(&s, have ? &a : NULL, &p->st);
            p->kind = S_ISDIR(s.st_mode) ? 'D' : S_ISLNK(s.st_mode) ? 'L' : 'F';
            return 0;
        }
    }
    if ((p->stock = find(r))) { p->kind = p->stock->kind; if (want || p->kind != 'D') stock_stat(p->stock, &p->st); else p->st.mode = 040755; return 0; }
    return -L_ENOENT;
}

static int read_link(k_place *p, char *out, size_t n) {
    if (p->stock) return snprintf(out, n, "%s", p->stock->link);
    if (!strncmp(p->real, "/proc", 5) || !strncmp(p->real, "/sys/", 5)) { k_proc_kind(p->real, out, n); return (int)strlen(out); }
    char h[NAME * 2]; host_path(p->real, h);
    ssize_t l = readlink(h, out, n - 1);
    if (l < 0) return -1;
    out[l] = 0;
    return (int)l;
}

/* name, starting at the folder `from` when it is relative. follow: whether a link in the last place is followed too. */
static int64_t walk(k_names *ns, const char *from, const char *name, bool follow, k_place *p) {
    char rest[NAME * 2];
    int links = 0;
    if (!*name) return -L_ENOENT;
    if (strlen(name) >= NAME) return -L_ENAMETOOLONG;
    strcpy(p->seen, *name == '/' ? "" : !strcmp(from, "/") ? "" : from);
    strcpy(rest, name);
    char *s = rest;
    p->kind = 'D';
    bool must_be_dir = false;
    for (;;) {
        while (*s == '/') s++, must_be_dir = true;
        if (!*s) break;
        must_be_dir = false;
        char *e = s + strcspn(s, "/"); size_t n = (size_t)(e - s);
        bool last = !e[strspn(e, "/")];
        if (p->kind && p->kind != 'D') return -L_ENOTDIR;
        if (!p->kind) return -L_ENOENT;
        if (n == 1 && *s == '.') { s = e; continue; }
        if (n == 2 && s[0] == '.' && s[1] == '.') { char *u = strrchr(p->seen, '/'); if (u) *u = 0; p->kind = 'D'; s = e; continue; }
        size_t l = strlen(p->seen);
        if (l + n + 2 > NAME) return -L_ENAMETOOLONG;
        p->seen[l] = '/', memcpy(p->seen + l + 1, s, n), p->seen[l + 1 + n] = 0;
        p->ro = real_name(ns, p->seen, p->real);
        if (look(p, last) < 0) { if (!last) return -L_ENOENT; s = e; continue; }
        if (p->kind == 'L' && (!last || follow || *e == '/')) {
            char to[NAME];
            if (++links > 40) return -L_ELOOP;
            if (!strncmp(p->real, "/proc/", 6) && last) {          /* these lead to an open file, whatever its name says */
                char fd[NAME]; snprintf(fd, sizeof fd, "%s", p->real);
                if (strstr(fd, "/fd/") || strstr(fd, "/ns/")) return 0;
            }
            if (read_link(p, to, sizeof to) < 0) return -L_EIO;
            char again[NAME * 2];
            if ((size_t)snprintf(again, sizeof again, "%s%s", to, e) >= NAME) return -L_ENAMETOOLONG;
            p->seen[l] = 0;
            if (*to == '/') p->seen[0] = 0;
            strcpy(rest, again), s = rest;
            p->kind = 'D';
            continue;
        }
        s = e;
    }
    if (!*p->seen) strcpy(p->seen, "/");
    p->ro = real_name(ns, p->seen, p->real);
    if (p->kind == 'D' || !p->kind) { int r = look(p, true); if (r < 0 && must_be_dir) p->kind = 0; }
    if (must_be_dir && p->kind && p->kind != 'D') return -L_ENOTDIR;
    return 0;
}

static bool copy_name(uint64_t at, char out[NAME * 4]) {
    /* A page at a time: what follows the name may not be there. */
    for (size_t i = 0; i < NAME * 4 - 1; i++) { if (i % 64 == 0) { } if (!k_copy(out + i, (void *)(at + i), 1)) return false; if (!out[i]) return true; }
    return false;
}

extern const k_ops k_dir_ops;
static int64_t at_place(int64_t dir, uint64_t name, uint64_t flags, bool follow, k_place *p) {
    char n[NAME * 4], from[NAME];
    k_process *me = PROC;
    if (!name) return -L_EFAULT;
    size_t i = 0;
    /* k_syscall catches a bad address: no lock is held here. */
    const char *u = (const char *)name;
    while (i < sizeof n - 1 && (n[i] = u[i])) i++;
    n[i] = 0;
    (void)copy_name;
    if (!*n && !(flags & 0x1000)) return -L_ENOENT;
    if (*n == '/') return walk(me->names, "", n, follow, p);
    if ((int)dir == -100) strcpy(from, me->cwd);
    else {
        k_file *f = k_fd((int)dir);
        if (!f) return -L_EBADF;
        if (!*n && !f->path) { k_put(f); return -L_EBADF; }
        if (*n && f->ops != &k_dir_ops) { k_put(f); return -L_ENOTDIR; }
        snprintf(from, sizeof from, "%s", f->path);
        k_put(f);
    }
    return walk(me->names, from, *n ? n : ".", follow, p);
}

/* ---- telling who watches (event.c) ---- */
void k_notify(const char *real, uint32_t mask, uint32_t cookie);
enum { IN_L_MODIFY = 2, IN_L_ATTRIB = 4, IN_L_CLOSE_WRITE = 8, IN_L_OPEN = 32, IN_L_MOVED_FROM = 64, IN_L_MOVED_TO = 128, IN_L_CREATE = 256, IN_L_DELETE = 512, IN_L_DELETE_SELF = 1024, IN_L_ISDIR = 0x40000000 };

/* ---- files of the host ---- */
/* ---- libraries inside app packages ----
 * One that lies in the package as it is gets loaded straight from there: the dynamic linker reads its first page and maps its parts. It then gets
 * the converted program's first page, whose parts seem to lie INSIDE behind the package (k_mmap knows that). One that is compressed is unpacked
 * by the system when the app is installed; it is recognised when somebody opens the copy. */
static k_inside *insides[LEN(table)];
static uint64_t mark_of(const uint8_t *p, size_t n, uint64_t h) {
    for (size_t i = 0; i + 8 <= n; i += 8) { uint64_t w; memcpy(&w, p + i, 8); h = (h ^ w) * 0x100000001B3; }
    return h;
}
static const k_program *unpacked(int fd, uint64_t size) {
    uint8_t b[16384];
    if (size < 4096 || pread(fd, b, 4, 0) != 4 || memcmp(b, "\177ELF", 4)) return NULL;
    bool any = false;
    for (k_inside *i = insides[size % LEN(insides)]; i; i = i->next) any |= i->size == size;
    if (!any) return NULL;
    ssize_t n = pread(fd, b, sizeof b, 0);
    uint64_t h = mark_of(b, (size_t)MAX(n, 0), 0xCBF29CE484222325);
    if (pread(fd, b, 4096, (off_t)size - 4096) != 4096) return NULL;
    h = mark_of(b, 4096, h);
    for (k_inside *i = insides[size % LEN(insides)]; i; i = i->next) if (i->size == size && i->mark == h) return i->prog;
    return NULL;
}
static bool read_first_page(const k_inside *i, uint8_t *to, uint64_t n) {
    k_port_read_code(i->prog->pack, i->prog->code_at, to, n);
    uint64_t at; uint16_t each, count;
    memcpy(&at, to + 32, 8), memcpy(&each, to + 54, 2), memcpy(&count, to + 56, 2);
    for (int j = 0; j < count && at + 16 <= n; j++, at += each) { uint64_t off; memcpy(&off, to + at + 8, 8); off += INSIDE; memcpy(to + at + 8, &off, 8); }
    return true;
}
const k_inside *k_inside_at(k_file *f, uint64_t off) {
    for (const k_inside *i = f->inside; i; i = i->next) if (off >= INSIDE + i->at && off < INSIDE + i->at + i->prog->code_size + i->prog->span) return i;
    return NULL;
}

static int64_t host_read(k_file *f, void *to, uint64_t n, int64_t at) {
    if (f->inside && n >= 64 && n <= 4096) {
        uint64_t from = at < 0 ? (uint64_t)lseek(f->host, 0, SEEK_CUR) : (uint64_t)at;
        for (const k_inside *i = f->inside; i; i = i->next) if (i->at == from && from) {
            uint8_t page[4096];
            read_first_page(i, page, n);
            if (!k_copy(to, page, n)) return -L_EFAULT;
            if (at < 0) lseek(f->host, (off_t)n, SEEK_CUR);
            return (int64_t)n;
        }
    }
    ssize_t r = at < 0 ? read(f->host, to, n) : pread(f->host, to, n, at);
    return r < 0 ? k_errno(errno) : r;
}
static int64_t host_write(k_file *f, const void *p, uint64_t n, int64_t at) {
    if (at < 0 && (f->flags & O_L_APPEND)) lseek(f->host, 0, SEEK_END);
    ssize_t r = at < 0 ? write(f->host, p, n) : pwrite(f->host, p, n, at);
    if (r > 0 && f->p) k_notify(f->p, IN_L_MODIFY, 0);
    return r < 0 ? k_errno(errno) : r;
}
static int64_t host_seek(k_file *f, int64_t off, int how) {
#ifdef __APPLE__
    if (how == 3) how = SEEK_DATA; else if (how == 4) how = SEEK_HOLE;
#endif
    off_t r = lseek(f->host, off, how);
    return r < 0 ? k_errno(errno) : r;
}
static void host_file_stat(k_file *f, struct l_stat *s) {
    struct stat h; k_attr a;
    if (fstat(f->host, &h)) return;
    bool have = FGETX(f->host, OURS, &a, sizeof a) == sizeof a;
    host_stat(&h, have ? &a : NULL, s);
    if (!f->p) s->dev = 0xFD00, s->mode = 0100644;
}
static void host_close(k_file *f) {
    if (f->p && (f->flags & 3)) k_notify(f->p, IN_L_CLOSE_WRITE, 0);
    close(f->host);
    free(f->p);
}
const k_ops k_host_ops = { .name = "file", .read = host_read, .write = host_write, .seek = host_seek, .stat = host_file_stat, .close = host_close };

/* ---- folders ---- */
typedef struct { char *name; char kind; } k_dirent;
typedef struct { char real[NAME]; k_dirent *e; int n, cap, at; bool read; } k_dir;
static void add_entry(void *arg, char kind, const char *name) {
    k_dir *d = arg;
    for (int i = 0; i < d->n; i++) if (!strcmp(d->e[i].name, name)) return;
    if (d->n == d->cap) d->e = realloc(d->e, sizeof *d->e * (size_t)(d->cap = d->cap ? d->cap * 2 : 32));
    d->e[d->n++] = (k_dirent){ strdup(name), kind };
}
static void dir_forget(k_dir *d) { for (int i = 0; i < d->n; i++) free(d->e[i].name); d->n = 0, d->at = 0, d->read = false; }
static void dir_read(k_dir *d) {
    dir_forget(d);
    d->read = true;
    add_entry(d, 'd', "."), add_entry(d, 'd', "..");
    if (!strncmp(d->real, "/proc", 5) || (!strncmp(d->real, "/sys", 4) && d->real[4] != 't')) { k_proc_list(d->real, add_entry, d); return; }
    if (!fixed_part(d->real)) {
        char h[NAME * 2]; host_path(d->real, h);
        DIR *o = opendir(h);
        struct dirent *e;
        /* Names are unique in one folder: no need to look for each among the others. */
        while (o && (e = readdir(o))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
            if (d->n == d->cap) d->e = realloc(d->e, sizeof *d->e * (size_t)(d->cap = d->cap ? d->cap * 2 : 32));
            d->e[d->n++] = (k_dirent){ strdup(e->d_name), e->d_type == DT_DIR ? 'd' : e->d_type == DT_LNK ? 'l' : 'f' };
        }
        if (o) closedir(o);
        if (!strncmp(d->real, "/dev", 4)) k_dev_list(d->real, add_entry, d);
    }
    node *x = find(d->real);
    int before = d->n;
    for (node *c = x ? x->child : NULL; c; c = c->sibling) {
        const char *name = strrchr(c->path, '/') + 1; char kind = c->kind == 'D' ? 'd' : c->kind == 'L' ? 'l' : 'f';
        if (before > 2) add_entry(d, kind, name);
        else { if (d->n == d->cap) d->e = realloc(d->e, sizeof *d->e * (size_t)(d->cap = d->cap ? d->cap * 2 : 32)); d->e[d->n++] = (k_dirent){ strdup(name), kind }; }
    }
}
static int64_t dir_seek(k_file *f, int64_t off, int how) { k_dir *d = f->p; if (!off) dir_forget(d); else d->at = (int)off; return off; }
static void dir_stat(k_file *f, struct l_stat *s) {
    k_dir *d = f->p; k_place p = { 0 };
    strcpy(p.real, d->real);
    if (!look(&p, true)) *s = p.st;
}
static void dir_close(k_file *f) { k_dir *d = f->p; dir_forget(d); free(d->e), free(d); }
static int64_t dir_no_read(k_file *f, void *to, uint64_t n, int64_t at) { return -L_EISDIR; }
const k_ops k_dir_ops = { .name = "folder", .read = dir_no_read, .seek = dir_seek, .stat = dir_stat, .close = dir_close };
static k_file *dir_file(const char *real, const char *seen, uint32_t flags) {
    k_dir *d = calloc(1, sizeof *d);
    strcpy(d->real, real);
    k_file *f = k_file_new(&k_dir_ops, d, flags);
    f->path = strdup(seen);
    return f;
}
static int64_t getdents(k_file *f, uint8_t *to, uint64_t n) {
    if (f->ops != &k_dir_ops) return -L_ENOTDIR;
    k_dir *d = f->p; uint64_t at = 0;
    if (!d->read) dir_read(d);
    for (; d->at < d->n; d->at++) {
        k_dirent *e = &d->e[d->at];
        size_t l = strlen(e->name) + 1, size = (19 + l + 7) & ~7ull;
        if (at + size > n) { if (!at) return -L_EINVAL; break; }
        uint8_t rec[NAME] = { 0 };
        uint64_t ino = hash(e->name, l) + 11; int64_t next = d->at + 1; uint16_t len = (uint16_t)size;
        memcpy(rec, &ino, 8), memcpy(rec + 8, &next, 8), memcpy(rec + 16, &len, 2);
        rec[18] = e->kind == 'd' ? 4 : e->kind == 'l' ? 10 : e->kind == 'c' ? 2 : e->kind == 's' ? 12 : 8;
        memcpy(rec + 19, e->name, l);
        memcpy(to + at, rec, size);
        at += size;
    }
    return (int64_t)at;
}

/* Only names something: O_PATH, and sockets opened by name. */
static void path_stat(k_file *f, struct l_stat *s) { k_place *p = f->p; look(p, true); *s = p->st; }
static void path_close(k_file *f) { free(f->p); }
static int64_t path_no_read(k_file *f, void *to, uint64_t n, int64_t at) { return -L_EBADF; }
static int64_t path_no_write(k_file *f, const void *p, uint64_t n, int64_t at) { return -L_EBADF; }
const k_ops k_path_ops = { .name = "path", .stat = path_stat, .close = path_close, .read = path_no_read, .write = path_no_write };

/* ---- opening and making ---- */
static int host_flags(uint32_t flags) {
    int h = O_CLOEXEC | (flags & 3);
    if (flags & O_L_CREAT) h |= O_CREAT;
    if (flags & O_L_EXCL) h |= O_EXCL;
    if (flags & O_L_TRUNC) h |= O_TRUNC;
    return h;
}
/* A folder of the system that a program writes into (/data, /mnt) exists below k_root only once it does. */
static void make_parents(const char *real) {
    char h[NAME * 2]; host_path(real, h);
    for (char *s = h + strlen(k_root) + 1; (s = strchr(s, '/')); s++) { *s = 0; mkdir(h, 0700); *s = '/'; }
}
static void own(int fd, const char *h, uint32_t mode) {
    k_process *p = k_self() ? PROC : NULL;
    k_attr a = { mode, p ? p->euid : 0, p ? p->egid : 0, 0 };
    if (fd >= 0) FSETX(fd, OURS, &a, sizeof a); else SETX(h, OURS, &a, sizeof a);
}

int64_t k_fifo_open(const char *real, uint32_t flags, k_file **out);

static int64_t open_place(k_place *p, uint32_t flags, uint32_t mode, k_file **out) {
    char h[NAME * 2];
    if (p->kind && (flags & O_L_CREAT) && (flags & O_L_EXCL)) return -L_EEXIST;
    if (flags & O_L_PATH) {
        if (!p->kind) return -L_ENOENT;
        if (p->kind == 'D') { *out = dir_file(p->real, p->seen, flags); return 0; }
        k_place *c = malloc(sizeof *c); *c = *p;
        *out = k_file_new(&k_path_ops, c, flags), (*out)->path = strdup(p->seen);
        return 0;
    }
    if (!p->kind) {
        if (!(flags & O_L_CREAT)) return -L_ENOENT;
        if (fixed_part(p->real) || p->ro) return -L_EROFS;
        if (!strncmp(p->real, "/proc", 5) || !strncmp(p->real, "/sys/", 5)) return -L_ENOENT;
        host_path(p->real, h);
        int fd = open(h, (host_flags(flags) & ~O_WRONLY) | O_RDWR | O_CREAT, 0600);
        if (fd < 0 && errno == ENOENT) { make_parents(p->real); fd = open(h, (host_flags(flags) & ~O_WRONLY) | O_RDWR | O_CREAT, 0600); }
        if (fd < 0) return k_errno(errno);
        own(fd, NULL, 0100000 | (mode & 07777 & ~(k_self() ? PROC->umask : 0)));
        k_file *f = k_file_new(&k_host_ops, strdup(p->real), flags & ~(uint32_t)(O_L_CREAT | O_L_EXCL | O_L_TRUNC));
        f->host = fd, f->path = strdup(p->seen);
        k_notify(p->real, IN_L_CREATE, 0);
        *out = f;
        return 0;
    }
    if (p->kind == 'L') {
        if (!strncmp(p->real, "/proc/", 6)) return k_proc_open(p->real, flags, out);
        return -L_ELOOP;
    }
    if (p->kind == 'D') {
        if ((flags & 3) || (flags & O_L_CREAT)) return -L_EISDIR;
        *out = dir_file(p->real, p->seen, flags);
        return 0;
    }
    if (flags & O_L_DIRECTORY) return -L_ENOTDIR;
    int64_t r = 0;
    if (p->kind == 'C') r = k_dev_open(p->real, flags, out);
    else if (!p->stock && (!strncmp(p->real, "/proc/", 6) || !strncmp(p->real, "/sys/", 5))) r = k_proc_open(p->real, flags, out);
    else if (p->kind == 'P') {
        if (flags & 3) return -L_EROFS;
        *out = k_file_new(&k_program_ops, p->stock->prog, flags);
        (*out)->size = p->stock->prog->code_size + p->stock->prog->data_size;
    } else {
        uint32_t type = p->st.mode & 0170000;
        if (type == 0140000) return -L_ENXIO;
        if (type == 0010000) return k_fifo_open(p->real, flags, out);
        if (type == 0020000) return k_dev_open(p->real, flags, out);
        if (p->stock) {
            if (flags & 3) return -L_EROFS;
            snprintf(h, sizeof h, "%s/files%s", k_system, p->real);
        } else { host_path(p->real, h); if (p->ro && (flags & 3)) return -L_EROFS; }
        int want = host_flags(flags & ~(uint32_t)(O_L_CREAT | O_L_EXCL));
        if (!p->stock && (want & 3) == O_WRONLY) want = (want & ~O_WRONLY) | O_RDWR;       /* mapping needs reading */
        int fd = open(h, want);
        if (fd < 0) return k_errno(errno);
        struct stat s;
        const k_program *g = !p->stock && !(flags & 3) && !fstat(fd, &s) ? unpacked(fd, (uint64_t)s.st_size) : NULL;
        if (g) { close(fd); *out = k_file_new(&k_program_ops, (void *)g, flags); (*out)->size = g->code_size + g->data_size; (*out)->path = strdup(p->seen); return 0; }
        *out = k_file_new(&k_host_ops, p->stock ? NULL : strdup(p->real), flags & ~(uint32_t)O_L_TRUNC);
        (*out)->host = fd;
        if (p->stock) (*out)->inside = p->stock->inside;
        if (flags & O_L_TRUNC) k_notify(p->real, IN_L_MODIFY, 0);
        if (!p->stock) k_notify(p->real, IN_L_OPEN, 0);
    }
    if (r >= 0 && !(*out)->path) (*out)->path = strdup(p->seen);
    return r;
}
int64_t k_open(const char *path, uint32_t flags, uint32_t mode, k_file **out) {
    k_place *p = malloc(sizeof *p);
    int64_t r = walk(k_self() ? PROC->names : &k_first_names, k_self() ? PROC->cwd : "/", path, true, p);
    if (r >= 0) r = open_place(p, flags, mode, out);
    free(p);
    return r;
}

static int64_t may_change(k_place *p) {
    if (!strncmp(p->real, "/proc", 5) || (!strncmp(p->real, "/sys", 4) && (p->real[4] == '/' || !p->real[4]))) return -L_EPERM;
    return fixed_part(p->real) || p->ro ? -L_EROFS : 0;
}
static int64_t make_dir(k_place *p, uint32_t mode) {
    if (p->kind) return -L_EEXIST;
    int64_t e = may_change(p);
    if (e) return e;
    char h[NAME * 2]; host_path(p->real, h);
    if (mkdir(h, 0700)) { if (errno != ENOENT) return k_errno(errno); make_parents(p->real); if (mkdir(h, 0700)) return k_errno(errno); }
    own(-1, h, 040000 | (mode & 07777 & ~PROC->umask));
    k_notify(p->real, IN_L_CREATE | IN_L_ISDIR, 0);
    return 0;
}
/* A socket, a pipe or a device with a name (pipe.c binds sockets with this). */
int64_t k_make_node(k_place *p, uint32_t mode, uint32_t rdev) {
    if (p->kind) return -L_EEXIST;
    int64_t e = may_change(p);
    if (e) return e;
    char h[NAME * 2]; host_path(p->real, h); make_parents(p->real);
    int fd = open(h, O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) return k_errno(errno);
    k_attr a = { (mode & 0170000 ? mode : mode | 0100000) & ~(PROC->umask & 0777), PROC->euid, PROC->egid, rdev };
    FSETX(fd, OURS, &a, sizeof a);
    close(fd);
    k_notify(p->real, IN_L_CREATE, 0);
    return 0;
}
int64_t k_socket_name(const char *name, bool make, char real[NAME]) {
    k_place *p = malloc(sizeof *p);
    int64_t r = walk(PROC->names, PROC->cwd, name, true, p);
    if (r >= 0) {
        strcpy(real, p->real);
        r = make ? k_make_node(p, 0140777, 0) : p->kind ? 0 : -L_ENOENT;
        if (make && r == -L_EEXIST) r = -L_EADDRINUSE;
    }
    free(p);
    return r;
}

static int64_t remove_place(k_place *p, bool dir) {
    if (!p->kind) return -L_ENOENT;
    int64_t e = may_change(p);
    if (e) return e;
    if (p->kind == 'C' || p->stock) return dir ? -L_EBUSY : 0;
    if (dir != (p->kind == 'D')) return dir ? -L_ENOTDIR : -L_EISDIR;
    char h[NAME * 2]; host_path(p->real, h);
    if (dir ? rmdir(h) : unlink(h)) return errno == EEXIST ? -L_ENOTEMPTY : k_errno(errno);
    k_notify(p->real, IN_L_DELETE | (dir ? IN_L_ISDIR : 0), 0);
    k_notify(p->real, IN_L_DELETE_SELF, 0);
    return 0;
}
static int64_t change_attr(k_place *p, const uint32_t *mode, const uint32_t *uid, const uint32_t *gid) {
    if (!p->kind) return -L_ENOENT;
    if (p->kind == 'C' || !strncmp(p->real, "/proc", 5) || !strncmp(p->real, "/sys/", 5)) return 0;
    if (fixed_part(p->real)) return -L_EROFS;
    char h[NAME * 2]; host_path(p->real, h);
    if (p->stock) { make_parents(p->real); if (p->kind == 'D') mkdir(h, 0700); }       /* a folder of the root that nobody wrote into yet */
    if (p->kind == 'L') return 0;
    k_attr a = { p->st.mode, p->st.uid, p->st.gid, (uint32_t)p->st.rdev };
    if (mode) a.mode = (a.mode & 0170000) | (*mode & 07777);
    if (uid && *uid != ~0u) a.uid = *uid;
    if (gid && *gid != ~0u) a.gid = *gid;
    if (SETX(h, OURS, &a, sizeof a)) return k_errno(errno);
    k_notify(p->real, IN_L_ATTRIB, 0);
    return 0;
}

static int64_t mount(uint64_t src, uint64_t at, uint64_t type, uint64_t flags) {
    k_place *t = malloc(sizeof *t), *s = malloc(sizeof *s);
    int64_t r = at_place(-100, at, 0, true, t);
    char kind[32] = "";
    if (type) for (int i = 0; i < 31 && (kind[i] = ((char *)type)[i]); i++) { }
    if (r < 0 || !t->kind) { free(t), free(s); return r < 0 ? r : -L_ENOENT; }
    if (!(flags & (4096 | 32)) && (flags & (1 << 17 | 1 << 18 | 1 << 19 | 1 << 20))) goto out;      /* how mounts spread: ours do not */
    k_names *ns = PROC->names;
    if (flags & 32) {                       /* a remount: read-only or not */
        char abs[NAME]; snprintf(abs, sizeof abs, "%s%s", ns->root, t->seen);
        lock(&ns->l);
        for (int i = ns->n; i-- > 0;) if (!strcmp(ns->m[i].at, abs)) { ns->m[i].ro = flags & 1; break; }
        unlock(&ns->l);
        goto out;
    }
    char to[NAME];
    if (flags & 4096) {
        r = at_place(-100, src, 0, true, s);
        if (r >= 0 && !s->kind) r = -L_ENOENT;
        if (r < 0) goto out;
        strcpy(to, s->real), strcpy(kind, "bind");
    } else if (!strcmp(kind, "proc")) strcpy(to, "/proc");
    else if (!strcmp(kind, "sysfs")) strcpy(to, "/sys");
    else if (!strcmp(kind, "devpts")) goto out;
    else if (!strcmp(kind, "tmpfs") && !strcmp(t->real, "/dev")) goto out;
    else if (!strcmp(kind, "tmpfs") || !strcmp(kind, "ramfs") || !strncmp(kind, "cgroup", 6) || !strcmp(kind, "configfs") || !strcmp(kind, "debugfs") || !strcmp(kind, "tracefs") || !strcmp(kind, "functionfs")) {
        if (!strncmp(t->real, "/sys/", 5)) goto out;
        char h[NAME * 2]; snprintf(to, sizeof to, "/.mounts/%d", atomic_fetch_add(&tmp_n, 1));
        host_path(to, h); make_parents(to); mkdir(h, 0700);
        k_attr a = { 040755, 0, 0, 0 }; SETX(h, OURS, &a, sizeof a);
    } else if (!strcmp(kind, "ext4") || !strcmp(kind, "f2fs") || !strcmp(kind, "erofs") || !strcmp(kind, "hmfs")) goto out;     /* the partitions: all are there already */
    else { r = -L_ENODEV; k_missing("mount", 0, 0); goto out; }
    lock(&ns->l);
    ns->m = realloc(ns->m, sizeof *ns->m * (size_t)(ns->n + 1));
    char abs[NAME * 2]; snprintf(abs, sizeof abs, "%s%s", ns->root, strcmp(t->seen, "/") ? t->seen : "");
    int before = ns->n;
    ns->m[ns->n++] = (k_mount){ strdup(*abs ? abs : "/"), strdup(to), strdup(kind), flags & 1 };
    if ((flags & (4096 | 16384)) == (4096 | 16384)) {       /* with all that is mounted below it, as an app's /storage/media with its local */
        char from[NAME * 2]; size_t n = (size_t)snprintf(from, sizeof from, "%s%s", ns->root, strcmp(s->seen, "/") ? s->seen : "");
        for (int i = 0; i < before; i++) {
            const char *rest = ns->m[i].at + n;
            if (strncmp(ns->m[i].at, from, n) || *rest != '/' || !rest[1] || below(ns->m[i].at, *abs ? abs : "/", strlen(*abs ? abs : "/"))) continue;
            char at2[NAME * 3]; snprintf(at2, sizeof at2, "%s%s", abs, rest);
            ns->m = realloc(ns->m, sizeof *ns->m * (size_t)(ns->n + 1));
            ns->m[ns->n++] = (k_mount){ strdup(at2), strdup(ns->m[i].to), strdup(ns->m[i].kind), ns->m[i].ro };
        }
    }
    unlock(&ns->l);
out:
    free(t), free(s);
    return r < 0 ? r : 0;
}
static int64_t unmount(uint64_t at) {
    k_place *t = malloc(sizeof *t); k_names *ns = PROC->names;
    int64_t r = at_place(-100, at, 0, true, t);
    if (r >= 0) {
        char abs[NAME * 2]; snprintf(abs, sizeof abs, "%s%s", ns->root, strcmp(t->seen, "/") ? t->seen : "");
        r = -L_EINVAL;
        lock(&ns->l);
        for (int i = ns->n; i-- > 0;) if (!strcmp(ns->m[i].at, abs)) {
            free(ns->m[i].at), free(ns->m[i].to), free(ns->m[i].kind);
            memmove(ns->m + i, ns->m + i + 1, sizeof *ns->m * (size_t)(--ns->n - i)), r = 0;
            break;
        }
        unlock(&ns->l);
    }
    free(t);
    return r;
}
void k_mounts_text(k_process *p, bool info, char **out, size_t *n) {
    FILE *f = open_memstream(out, n);
    k_names *ns = p->names;
    if (ns) {
        lock(&ns->l);
        size_t rl = strlen(ns->root);
        if (!rl) fprintf(f, info ? "21 1 253:0 / / ro,relatime shared:1 - ext4 /dev/block/vda ro\n22 21 253:16 / /system ro,relatime shared:2 - ext4 /dev/block/vda ro\n23 21 253:32 / /vendor ro,relatime shared:3 - ext4 /dev/block/vdb ro\n24 21 253:48 / /data rw,nosuid,nodev,noatime shared:4 - ext4 /dev/block/vdd rw\n"
                                  : "/dev/block/vda / ext4 ro,relatime 0 0\ntmpfs /dev tmpfs rw,nosuid,relatime 0 0\nproc /proc proc rw,relatime 0 0\nsysfs /sys sysfs rw,relatime 0 0\n/dev/block/vdb /vendor ext4 ro,relatime 0 0\n/dev/block/vdd /data ext4 rw,nosuid,nodev,noatime 0 0\n");
        for (int i = 0; i < ns->n; i++) {
            if (rl && !below(ns->m[i].at, ns->root, rl)) continue;
            const char *at = ns->m[i].at + rl, *kind = !strcmp(ns->m[i].kind, "bind") ? "ext4" : ns->m[i].kind;
            if (!*at) at = "/";
            if (info) fprintf(f, "%d 21 0:%d %s %s %s,relatime - %s %s rw\n", 30 + i, 30 + i, !strcmp(ns->m[i].kind, "bind") ? ns->m[i].to : "/", at, ns->m[i].ro ? "ro" : "rw", kind, kind);
            else fprintf(f, "%s %s %s %s,relatime 0 0\n", kind, at, kind, ns->m[i].ro ? "ro" : "rw");
        }
        unlock(&ns->l);
    }
    fclose(f);
}

void k_stat_file(k_file *f, struct l_stat *s) {
    memset(s, 0, sizeof *s);
    s->nlink = 1, s->blksize = 4096, s->dev = 11, s->ino = (uint64_t)f >> 4 & 0xFFFFFFFF, s->mode = 0100600;
    if (f->ops->stat) f->ops->stat(f, s);
    if (s->size && !s->blocks) s->blocks = (s->size + 511) / 512;
}

static int64_t put_statfs(uint64_t to, const char *real) {
    struct statvfs v; statvfs(k_root, &v);
    uint64_t b[15] = { !strncmp(real, "/proc", 5) ? 0x9FA0 : !strncmp(real, "/dev", 4) ? 0x01021994 : 0xEF53, 4096 };
    uint64_t f = v.f_frsize ? v.f_frsize : 4096;
    b[2] = (uint64_t)v.f_blocks * f / 4096, b[3] = (uint64_t)v.f_bfree * f / 4096, b[4] = (uint64_t)v.f_bavail * f / 4096, b[5] = v.f_files, b[6] = v.f_ffree, b[8] = 255, b[9] = 4096;
    memcpy((void *)to, b, 120);
    return 0;
}

struct l_statx { uint32_t mask, blksize; uint64_t attributes; uint32_t nlink, uid, gid; uint16_t mode, pad; uint64_t ino, size, blocks, attributes_mask; struct { int64_t s; uint32_t ns; int32_t pad; } t[4]; uint32_t rdev[2], dev[2]; uint64_t spare[14]; };
static void to_statx(const struct l_stat *s, struct l_statx *x) {
    memset(x, 0, sizeof *x);
    x->mask = 0x7FF, x->blksize = 4096, x->nlink = s->nlink, x->uid = s->uid, x->gid = s->gid, x->mode = (uint16_t)s->mode, x->ino = s->ino, x->size = (uint64_t)s->size, x->blocks = (uint64_t)s->blocks;
    x->t[0].s = s->atime, x->t[0].ns = (uint32_t)s->atime_ns, x->t[1].s = x->t[2].s = s->ctime, x->t[2].ns = (uint32_t)s->ctime_ns, x->t[3].s = s->mtime, x->t[3].ns = (uint32_t)s->mtime_ns;
    x->rdev[0] = (uint32_t)(s->rdev >> 8), x->rdev[1] = (uint32_t)s->rdev & 255, x->dev[0] = (uint32_t)(s->dev >> 8), x->dev[1] = (uint32_t)s->dev & 255;
}

/* Attributes with names: kept with the file; for what is made up or delivered there are none. */
static int64_t xattr(uint64_t nr, const uint64_t *a) {
    int how = (int)(nr - 5) / 3, form = (int)(nr - 5) % 3;     /* set get list remove; path, path without following, descriptor */
    char h[NAME * 2] = "", name[300], full[320];
    k_place *p = malloc(sizeof *p); int64_t r = 0;
    if (form == 2) {
        k_file *f = k_fd((int)a[0]);
        if (!f) { free(p); return -L_EBADF; }
        if (f->ops == &k_host_ops && f->p) host_path(f->p, h);
        else if (f->ops == &k_dir_ops && !fixed_part(((k_dir *)f->p)->real)) host_path(((k_dir *)f->p)->real, h);
        k_put(f);
    } else {
        r = at_place(-100, a[0], 0, form == 0, p);
        if (r >= 0 && !p->kind) r = -L_ENOENT;
        if (r >= 0 && !p->stock && (p->kind == 'F' || p->kind == 'D') && strncmp(p->real, "/proc", 5) && strncmp(p->real, "/sys/", 5)) host_path(p->real, h);
    }
    free(p);
    if (r < 0) return r;
    if (how != 2) { size_t i = 0; while (i < 255 && (name[i] = ((char *)a[1])[i])) i++; name[i] = 0; snprintf(full, sizeof full, THEIRS "%s", name); }
    if (!*h) return how == 0 ? -L_EOPNOTSUPP : how == 2 ? 0 : -L_ENODATA;
    if (how == 0) {
        if ((a[4] & 1) && GETX(h, full, NULL, 0) >= 0) return -L_EEXIST;
        return SETX(h, full, (void *)a[2], a[3]) ? k_errno(errno) : 0;
    }
    if (how == 1) { ssize_t n = GETX(h, full, a[3] ? (void *)a[2] : NULL, a[3]); return n < 0 ? (errno == ERANGE ? -L_ERANGE : -L_ENODATA) : n; }
    if (how == 3) return DELX(h, full) ? -L_ENODATA : 0;
    char all[4096]; ssize_t n = LISTX(h, all, sizeof all); int64_t at = 0;
    for (char *s = all; n > 0 && s < all + n; s += strlen(s) + 1) {
        if (strncmp(s, THEIRS, strlen(THEIRS))) continue;
        size_t l = strlen(s + strlen(THEIRS)) + 1;
        if (a[2]) { if ((uint64_t)at + l > a[2]) return -L_ERANGE; memcpy((char *)a[1] + at, s + strlen(THEIRS), l); }
        at += (int64_t)l;
    }
    return at;
}

static int64_t rename_places(k_place *a, k_place *b, uint64_t flags) {
    if (!a->kind) return -L_ENOENT;
    int64_t e = may_change(a);
    if (!e) e = may_change(b);
    if (e) return e;
    if ((flags & 1) && b->kind) return -L_EEXIST;
    char h[NAME * 2], g[NAME * 2]; host_path(a->real, h), host_path(b->real, g);
    make_parents(b->real);
    if (flags & 2) {
        char t[NAME * 2 + 16]; snprintf(t, sizeof t, "%s.swap%d", g, k_self()->tid);
        if (rename(g, t) || rename(h, g) || rename(t, h)) return k_errno(errno);
        return 0;
    }
    if (rename(h, g)) return errno == EEXIST ? -L_ENOTEMPTY : k_errno(errno);
    static _Atomic uint32_t cookie;
    uint32_t c = atomic_fetch_add(&cookie, 1) + 1, d = a->kind == 'D' ? IN_L_ISDIR : 0;
    k_notify(a->real, IN_L_MOVED_FROM | d, c), k_notify(b->real, IN_L_MOVED_TO | d, c);
    return 0;
}

int64_t k_name_call(uint64_t nr, const uint64_t *a, bool *mine) {
    int64_t r = 0;
    k_process *me = PROC;
    *mine = true;
    if (nr >= 5 && nr <= 16) return xattr(nr, a);
    /* These are large, and a bad address leaves from the middle: so they are part of the thread's stack. */
    k_place p, q;
    struct l_stat s;
    k_file *f;
    switch (nr) {
    case 17: {                              /* getcwd */
        size_t n = strlen(me->cwd) + 1;
        if (n > a[1]) return -L_ERANGE;
        memcpy((void *)a[0], me->cwd, n);
        return (int64_t)n;
    }
    case 33:                                /* mknodat */
        r = at_place((int64_t)a[0], a[1], 0, false, &p);
        if (r >= 0) r = k_make_node(&p, (uint32_t)a[2], (uint32_t)a[3]);
        return r;
    case 34: r = at_place((int64_t)a[0], a[1], 0, false, &p); return r < 0 ? r : make_dir(&p, (uint32_t)a[2]);
    case 35: r = at_place((int64_t)a[0], a[1], 0, false, &p); return r < 0 ? r : remove_place(&p, a[2] & 0x200);
    case 36: {                              /* symlinkat */
        r = at_place((int64_t)a[1], a[2], 0, false, &p);
        if (r < 0) return r;
        if (p.kind) return -L_EEXIST;
        if ((r = may_change(&p))) return r;
        char h[NAME * 2], to[NAME]; host_path(p.real, h); make_parents(p.real);
        size_t i = 0; while (i < NAME - 1 && (to[i] = ((char *)a[0])[i])) i++;
        to[i] = 0;
        if (symlink(to, h)) return k_errno(errno);
        k_notify(p.real, IN_L_CREATE, 0);
        return 0;
    }
    case 37: {                              /* linkat */
        r = at_place((int64_t)a[0], a[1], a[4], a[4] & 0x400, &p);
        if (r >= 0) r = at_place((int64_t)a[2], a[3], 0, false, &q);
        if (r < 0) return r;
        if (!p.kind) return -L_ENOENT;
        if (q.kind) return -L_EEXIST;
        if ((r = may_change(&p)) || (r = may_change(&q))) return r;
        char h[NAME * 2], g[NAME * 2]; host_path(p.real, h), host_path(q.real, g);
        return link(h, g) ? k_errno(errno) : 0;
    }
    case 38: case 276:                      /* renameat, renameat2 */
        r = at_place((int64_t)a[0], a[1], 0, false, &p);
        if (r >= 0) r = at_place((int64_t)a[2], a[3], 0, false, &q);
        return r < 0 ? r : rename_places(&p, &q, nr == 276 ? a[4] : 0);
    case 39: return unmount(a[0]);
    case 40: return mount(a[0], a[1], a[2], a[3]);
    case 41:                                /* pivot_root: the new root, and the old one out of sight */
        r = at_place(-100, a[0], 0, true, &p);
        if (r < 0) return r;
        lock(&me->names->l);
        { char abs[NAME * 2]; snprintf(abs, sizeof abs, "%s%s", me->names->root, strcmp(p.seen, "/") ? p.seen : ""); snprintf(me->names->root, sizeof me->names->root, "%s", abs); }
        unlock(&me->names->l);
        strcpy(me->cwd, "/");
        return 0;
    case 43:                                /* statfs */
        r = at_place(-100, a[0], 0, true, &p);
        return r < 0 ? r : !p.kind ? -L_ENOENT : put_statfs(a[1], p.real);
    case 44:
        if (!(f = k_fd((int)a[0]))) return -L_EBADF;
        snprintf(p.real, sizeof p.real, "%s", f->path ? f->path : "/"); k_put(f);
        return put_statfs(a[1], p.real);
    case 45: {                              /* truncate */
        r = at_place(-100, a[0], 0, true, &p);
        if (r < 0 || !p.kind) return r < 0 ? r : -L_ENOENT;
        if ((r = may_change(&p))) return r;
        char h[NAME * 2]; host_path(p.real, h);
        return truncate(h, (off_t)a[1]) ? k_errno(errno) : 0;
    }
    case 48: case 439:                      /* faccessat */
        r = at_place((int64_t)a[0], a[1], nr == 439 ? a[3] : 0, !(nr == 439 && (a[3] & 0x100)), &p);
        if (r < 0) return r;
        if (!p.kind) return -L_ENOENT;
        if ((a[2] & 2) && fixed_part(p.real)) return -L_EROFS;
        if ((a[2] & 1) && p.kind != 'D' && !(p.st.mode & 0111)) return -L_EACCES;
        return 0;
    case 49:                                /* chdir */
        r = at_place(-100, a[0], 0, true, &p);
        if (r < 0) return r;
        if (p.kind != 'D') return p.kind ? -L_ENOTDIR : -L_ENOENT;
        strcpy(me->cwd, p.seen);
        return 0;
    case 50:
        if (!(f = k_fd((int)a[0]))) return -L_EBADF;
        if (f->ops == &k_dir_ops) strcpy(me->cwd, f->path); else r = -L_ENOTDIR;
        k_put(f);
        return r;
    case 51:                                /* chroot */
        r = at_place(-100, a[0], 0, true, &p);
        if (r < 0) return r;
        if (p.kind != 'D') return p.kind ? -L_ENOTDIR : -L_ENOENT;
        if (!strcmp(p.seen, "/")) return 0;
        k_names_use(me, k_names_copy(me->names));       /* others with this view keep theirs */
        lock(&me->names->l);
        { size_t n = strlen(me->names->root); snprintf(me->names->root + n, sizeof me->names->root - n, "%s", p.seen); }
        unlock(&me->names->l);
        return 0;
    case 52: case 55:                       /* fchmod, fchown */
        if (!(f = k_fd((int)a[0]))) return -L_EBADF;
        if ((f->ops == &k_host_ops && f->p) || f->ops == &k_dir_ops) {
            memset(&p, 0, sizeof p);
            strcpy(p.real, f->ops == &k_dir_ops ? ((k_dir *)f->p)->real : (char *)f->p);
            if (!look(&p, true)) { uint32_t x = (uint32_t)a[1], y = (uint32_t)a[2]; r = nr == 52 ? change_attr(&p, &x, NULL, NULL) : change_attr(&p, NULL, &x, &y); }
        }
        k_put(f);
        return r;
    case 53: case 452: {
        r = at_place((int64_t)a[0], a[1], 0, nr == 53 || !(a[3] & 0x100), &p);
        uint32_t x = (uint32_t)a[2];
        return r < 0 ? r : change_attr(&p, &x, NULL, NULL);
    }
    case 54: {
        r = at_place((int64_t)a[0], a[1], a[4], !(a[4] & 0x100), &p);
        uint32_t x = (uint32_t)a[2], y = (uint32_t)a[3];
        return r < 0 ? r : change_attr(&p, NULL, &x, &y);
    }
    case 56: case 437: {                    /* openat, openat2 */
        uint32_t flags = nr == 56 ? (uint32_t)a[2] : (uint32_t)*(uint64_t *)a[2], mode = nr == 56 ? (uint32_t)a[3] : (uint32_t)((uint64_t *)a[2])[1];
        r = at_place((int64_t)a[0], a[1], 0, !(flags & O_L_NOFOLLOW) && !((flags & O_L_CREAT) && (flags & O_L_EXCL)), &p);
        if (r < 0) return r;
        if ((flags & 020000000) == 020000000 && (flags & O_L_DIRECTORY)) {      /* O_TMPFILE: a file that never had a name */
            char h[NAME * 2]; host_path(p.real, h); snprintf(h + strlen(h), 32, "/.tmpXXXXXX");
            int fd = mkostemp(h, O_CLOEXEC);
            if (fd < 0) return k_errno(errno);
            unlink(h);
            f = k_file_new(&k_host_ops, NULL, flags); f->host = fd;
            return k_fd_new(f, flags & O_L_CLOEXEC, 0);
        }
        r = open_place(&p, flags, mode, &f);
        bool watched = k_trace_name && (!strncmp(k_trace_name, k_self()->name, 15) || !strncmp(k_trace_name, me->comm, 15));
        if (k_verbose > 1 || watched) k_say("%s[%d] open %s%s%s: %lld", me->comm, me->pid, p.seen, strcmp(p.seen, p.real) ? " = " : "", strcmp(p.seen, p.real) ? p.real : "", (long long)r);
        return r < 0 ? r : k_fd_new(f, flags & O_L_CLOEXEC, 0);
    }
    case 61:
        if (!(f = k_fd((int)a[0]))) return -L_EBADF;
        r = getdents(f, (void *)a[1], a[2]);
        k_put(f);
        return r;
    case 78: {                              /* readlinkat */
        char to[NAME];
        r = at_place((int64_t)a[0], a[1], 0x1000, false, &p);
        if (r < 0) return r;
        if (!p.kind) return -L_ENOENT;
        if (p.kind != 'L') return -L_EINVAL;
        int n = read_link(&p, to, sizeof to);
        if (n < 0) return -L_EIO;
        n = (int)MIN((uint64_t)n, a[3]);
        memcpy((void *)a[2], to, (size_t)n);
        return n;
    }
    case 79: case 291: {                    /* newfstatat, statx */
        uint64_t flags = nr == 79 ? a[3] : a[2];
        if ((flags & 0x1000) && (!a[1] || !*(char *)a[1]) && (int)a[0] != -100) {
            if (!(f = k_fd((int)a[0]))) return -L_EBADF;
            k_stat_file(f, &s); k_put(f);
        } else {
            r = at_place((int64_t)a[0], a[1], flags, !(flags & 0x100), &p);
            if (r < 0) return r;
            if (!p.kind) return -L_ENOENT;
            if (p.kind == 'L' && !(flags & 0x100) && !strncmp(p.real, "/proc/", 6)) {
                if ((r = open_place(&p, 0, 0, &f)) < 0) return r;
                k_stat_file(f, &s); k_put(f);
            } else s = p.st;
        }
        if (nr == 79) memcpy((void *)a[2], &s, 128);
        else { struct l_statx x; to_statx(&s, &x); memcpy((void *)a[4], &x, sizeof x); }
        return 0;
    }
    case 80:
        if (!(f = k_fd((int)a[0]))) return -L_EBADF;
        k_stat_file(f, &s); k_put(f);
        memcpy((void *)a[1], &s, 128);
        return 0;
    case 88: {                              /* utimensat */
        char h[NAME * 2]; struct timespec t[2] = { { 0, UTIME_NOW }, { 0, UTIME_NOW } };
        if (a[2]) for (int i = 0; i < 2; i++) {
            const int64_t *u = (int64_t *)a[2] + 2 * i;
            t[i] = (struct timespec){ (time_t)u[0], u[1] == 0x3FFFFFFF ? UTIME_NOW : u[1] == 0x3FFFFFFE ? UTIME_OMIT : (long)u[1] };
        }
        if (!a[1]) {
            if (!(f = k_fd((int)a[0]))) return -L_EBADF;
            r = f->host >= 0 && futimens(f->host, t) ? k_errno(errno) : 0;
            k_put(f);
            return r;
        }
        r = at_place((int64_t)a[0], a[1], 0, !(a[3] & 0x100), &p);
        if (r < 0 || !p.kind) return r < 0 ? r : -L_ENOENT;
        if (p.stock || p.kind == 'C') return fixed_part(p.real) ? -L_EROFS : 0;
        host_path(p.real, h);
        return utimensat(AT_FDCWD, h, t, AT_SYMLINK_NOFOLLOW) ? k_errno(errno) : 0;
    }
    }
    *mine = false;
    return 0;
}

static void clear(const char *path) {       /* what a restart of a real device clears too */
    char h[NAME * 2]; snprintf(h, sizeof h, "%s", path);
    DIR *d = opendir(h); struct dirent *e;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char q[NAME * 2 + 256]; snprintf(q, sizeof q, "%s/%s", h, e->d_name);
        if (e->d_type == DT_DIR) clear(q); else unlink(q);
    }
    if (d) closedir(d);
    rmdir(h);
}

bool k_files_init(const char *system, const char *root) {
    snprintf(k_system, sizeof k_system, "%s", system);
    char full[PATH_MAX];
    if (!realpath(root, full) || strlen(full) >= sizeof k_root) return false;
    strcpy(k_root, full);
    char p[NAME * 2], line[4096];
    snprintf(p, sizeof p, "%s/data.bin", k_system);
    if ((k_data_file = open(p, O_RDONLY | O_CLOEXEC)) < 0) return false;
    snprintf(p, sizeof p, "%s/index", k_system);
    FILE *f = fopen(p, "r");
    if (!f) return false;
    put("/", 'D');
    while (fgets(line, sizeof line, f)) {
        char path[NAME], rest[NAME];
        if (sscanf(line + 2, "%1023s %1023[^\n]", path, rest) < 1) continue;
        node *x = put(path, *line);
        x->kind = *line;
        if (*line == 'L') x->link = strdup(rest);
        else if (*line == 'F') sscanf(rest, "%lld %o", (long long *)&x->size, &x->mode);
        else if (*line == 'I') {
            k_inside i = { 0 }; char name[NAME]; unsigned long long v[3];
            x->kind = 'F';
            if (sscanf(rest, "%llu %llu %llx %1023s", v, v + 1, v + 2, name) != 4) return false;
            node *of = find(name);
            i.at = v[0], i.size = v[1], i.mark = v[2], i.prog = of ? of->prog : NULL;
            if (!i.prog) return false;
            k_inside **list = i.at ? &x->inside : &insides[i.size % LEN(insides)];
            for (int both = 0; both < 2; both++, list = &insides[i.size % LEN(insides)]) {
                k_inside *c = malloc(sizeof *c);
                *c = i, c->next = *list, *list = c;
                if (!i.at) break;
            }
        } else if (*line == 'P') {
            k_program *g = x->prog = calloc(1, sizeof *g);
            unsigned long long v[6];
            if (sscanf(rest, "%d %llu %llu %llu %llu %llu %llu", &g->pack, v, v + 1, v + 2, v + 3, v + 4, v + 5) != 7) return false;
            g->path = x->path, g->code_at = v[0], g->code_size = v[1], g->data_at = v[2], g->data_size = v[3], g->span = v[4], g->entry = v[5];
            x->size = (int64_t)(g->code_size + g->data_size);
        }
    }
    fclose(f);
    static const char *const folders[] = { "/chip_ckm", "/chip_prod", "/config", "/data", "/dev", "/dev/block", "/dev/dri", "/dev/input", "/dev/snd", "/eng_chipset", "/eng_system", "/mnt", "/module_update", "/opt", "/proc", "/run", "/storage", "/sys", "/sys_prod", "/tmp", "/updater", "/usr", "/var" };
    static const char *const links[][2] = { { "/bin", "/system/bin" }, { "/chipset", "/vendor" }, { "/etc", "/system/etc" }, { "/init", "/system/bin/init" }, { "/lib", "/system/lib" }, { "/lib64", "/system/lib64" } };
    for (size_t i = 0; i < LEN(folders); i++) put(folders[i], 'D');
    for (size_t i = 0; i < LEN(links); i++) put(links[i][0], 'L')->link = strdup(links[i][1]);
    static const char *const gone[] = { "/.mounts", "/dev", "/mnt", "/run", "/tmp", "/storage", "/config", "/var" };
    for (size_t i = 0; i < LEN(gone); i++) { snprintf(p, sizeof p, "%s%s", k_root, gone[i]); clear(p); }
    return find("/system/bin/init") != NULL;
}

/* Whether everything arrived whole: a copy of the app that was cut short has holes, which read as zeroes, and its programs would crash without a
 * word of why. Every program begins with the same four bytes; there are 3,300 of them all over the packs. */
bool k_files_whole(char *why, size_t room) {
    int all[64] = { 0 }, bad[64] = { 0 }, holes = 0; uint64_t end = 0; size_t at = 0; const char *first = NULL;
    for (size_t i = 0; i < LEN(table); i++) for (const node *x = table[i]; x; x = x->next) {
        const k_program *g = x->prog;
        if (!g) continue;
        end = MAX(end, g->data_at + g->data_size);
        if (!g->data_size) continue;                    /* ready-made code, which is no program */
        uint32_t head = 0;
        k_port_read_code(g->pack, g->code_at, &head, 4);
        all[g->pack & 63]++;
        if (head != 0x464C457F) { bad[g->pack & 63]++, holes++; if (!first) first = g->path; }
    }
    struct stat s;
    bool data = !fstat(k_data_file, &s) && (uint64_t)s.st_size >= end;
    if (!holes && data) return true;
    at += (size_t)snprintf(why, room, "This copy of Harbor is damaged: parts of it are missing on this device. Please delete it, make sure there are at least 6 GB free, and install it again. (");
    if (!data) at += (size_t)snprintf(why + at, room - at, "data.bin is too short; ");
    for (int i = 0; i < 64 && at < room; i++) if (bad[i]) at += (size_t)snprintf(why + at, room - at, "pack%d: %d of %d programs empty; ", i, bad[i], all[i]);
    if (at < room) snprintf(why + at, room - at, "first: %s)", first ? first : "none");
    return false;
}

int64_t k_real_name(uint64_t path, char real[NAME]) {
    k_place p;
    int64_t r = at_place(-100, path, 0, true, &p);
    if (r < 0 || !p.kind) return r < 0 ? r : -L_ENOENT;
    strcpy(real, p.real);
    return 0;
}
