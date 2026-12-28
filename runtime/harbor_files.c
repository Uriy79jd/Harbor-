/*
 * Files. A program sees one tree: what it may write is in a folder of the app; /system and /vendor are read-only, from the app itself;
 * converted programs and libraries appear in it as the ELF files they were; and a few files under /proc are made up on the spot.
 */
#include "harbor_internal.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#define P(i) ((void *)(uintptr_t)a[i])

/* ---- the read-only part: programs, links, and the folders they are in ---- */

typedef struct { char *path; char type; void *what; } entry;     /* 'P' hb_program, 'L' target text, 'D' nothing */
static entry *table;
static size_t table_cap, table_n;

static size_t hash(const char *s)
{
    uint64_t h = 1469598103934665603ull;
    while (*s) h = (h ^ (uint8_t)*s++) * 1099511628211ull;
    return (size_t)h;
}

static entry *lookup(const char *path)
{
    if (!table_cap) return NULL;
    for (size_t i = hash(path) & (table_cap - 1);; i = (i + 1) & (table_cap - 1)) {
        if (!table[i].path) return NULL;
        if (!strcmp(table[i].path, path)) return &table[i];
    }
}

static void insert(const char *path, char type, void *what)
{
    if (table_n * 2 >= table_cap) {
        entry *old = table;
        size_t n = table_cap;
        table_cap = n ? n * 2 : 1024;
        table = calloc(table_cap, sizeof *table);
        for (size_t i = 0; i < n; i++)
            if (old[i].path) {
                size_t k = hash(old[i].path) & (table_cap - 1);
                while (table[k].path) k = (k + 1) & (table_cap - 1);
                table[k] = old[i];
            }
        free(old);
    }
    entry *e = lookup(path);
    if (e) { if (type != 'D') { e->type = type; e->what = what; } return; }
    size_t k = hash(path) & (table_cap - 1);
    while (table[k].path) k = (k + 1) & (table_cap - 1);
    table[k] = (entry){ strdup(path), type, what };
    table_n++;
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", path);
    char *s = strrchr(dir, '/');
    if (s && s != dir) { *s = 0; insert(dir, 'D', NULL); }
}

void hb_add_program(const char *guest_path, const char *dylib_path)
{
    entry *e = lookup(guest_path);
    if (e && e->type == 'P') return;
    hb_program *p = calloc(1, sizeof *p);
    p->guest_path = strdup(guest_path);
    p->dylib_path = strdup(dylib_path);
    insert(guest_path, 'P', p);
}

void hb_add_link(const char *guest_path, const char *target) { insert(guest_path, 'L', strdup(target)); }

bool hb_add_list(const char *list_path, const char *dylib_format)
{
    FILE *f = fopen(list_path, "r");
    char line[1400], kind, a[600], b[600], dylib[2048];
    if (!f) return false;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%c %599s %599s", &kind, a, b) != 3) continue;
        if (kind == 'L') hb_add_link(a, b);
        if (kind == 'P') {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
#pragma clang diagnostic ignored "-Wformat-extra-args"
            snprintf(dylib, sizeof dylib, dylib_format, b, b);
#pragma clang diagnostic pop
            hb_add_program(a, dylib);
        }
    }
    fclose(f);
    return true;
}

bool hb_load(hb_program *p)
{
    static pthread_mutex_t loading = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&loading);
    if (!p->state) {
        p->state = hb_port_load(p) ? 1 : -1;
        if (p->state > 0) hb_count_library();
    }
    pthread_mutex_unlock(&loading);
    return p->state > 0;
}

hb_program *hb_find_program(const char *canonical)
{
    entry *e = lookup(canonical);
    return e && e->type == 'P' ? e->what : NULL;
}

bool hb_check_program(const char *guest_path, char *err, size_t errlen)
{
    char path[1024];
    hb_program *p = hb_canonical("/", guest_path, true, path) ? hb_find_program(path) : NULL;
    if (!p) { snprintf(err, errlen, "%s is not in this app", guest_path); return false; }
    if (hb_load(p)) return true;
    snprintf(err, errlen, "%s", p->error);
    return false;
}

void hb_program_read(const hb_program *p, uint64_t off, void *to, uint64_t len)
{
    uint8_t *o = to;
    if (off < p->code_size) {
        uint64_t n = p->code_size - off < len ? p->code_size - off : len;
        memcpy(o, p->code + off, n);
        o += n, off += n, len -= n;
    }
    if (len && off >= p->code_size && off - p->code_size < p->data_len) {
        uint64_t n = p->data_len - (off - p->code_size) < len ? p->data_len - (off - p->code_size) : len;
        memcpy(o, p->data + (off - p->code_size), n);
        o += n, len -= n;
    }
    memset(o, 0, len);
}

/* ---- names ---- */

/* One absolute name without ".", ".." or doubled slashes, following the links of the read-only part. ".." stops at the root, so a name
 * can never reach anything outside what programs are meant to see. */
bool hb_canonical(const char *base, const char *path, bool follow_last, char out[1024])
{
    char rest[2048];
    int links = 0;
    if (path[0] == '/') { if (snprintf(rest, sizeof rest, "%s", path) >= (int)sizeof rest) return false; }
    else if (snprintf(rest, sizeof rest, "%s/%s", base, path) >= (int)sizeof rest) return false;
    size_t n = 0;
    char *p = rest;
    for (;;) {
        while (*p == '/') p++;
        size_t len = strcspn(p, "/");
        if (!len) break;
        if (len == 1 && p[0] == '.') { p += len; continue; }
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            while (n && out[--n] != '/') { }
            p += len;
            continue;
        }
        if (n + len + 2 > 1024) return false;
        size_t was = n;
        out[n++] = '/';
        memcpy(out + n, p, len);
        n += len;
        out[n] = 0;
        p += len;
        bool last = !p[strspn(p, "/")];
        entry *e = lookup(out);
        if (e && e->type == 'L' && (!last || follow_last)) {
            char next[2048];
            if (++links > 20 || snprintf(next, sizeof next, "%s%s", (char *)e->what, p) >= (int)sizeof next) return false;
            memcpy(rest, next, sizeof rest);
            p = rest;
            n = ((char *)e->what)[0] == '/' ? 0 : was;
        }
    }
    if (!n) out[n++] = '/';
    out[n] = 0;
    return true;
}

static bool read_only(const char *c) { return !strncmp(c, "/system/", 8) || !strcmp(c, "/system") || !strncmp(c, "/vendor/", 8); }

static bool is_device(const char *c)
{
    return !strcmp(c, "/dev/binder") || !strcmp(c, "/dev/access_token_id") || !strcmp(c, "/dev/null") || !strcmp(c, "/dev/zero") || !strcmp(c, "/dev/random") || !strcmp(c, "/dev/urandom");
}

static bool host_name(const char *c, char *out, size_t cap)
{
    if (is_device(c) && strncmp(c, "/dev/binder", 11) && strncmp(c, "/dev/access", 11)) return snprintf(out, cap, "%s", c) < (int)cap;
    return snprintf(out, cap, "%s%s", read_only(c) ? hb_system : hb_root, !strcmp(c, "/") ? "" : c) < (int)cap;
}

/* The name a call means, given its directory number. Returns 0 or an error. */
static int64_t name_of(uint64_t dirfd, const char *path, bool follow, char out[1024])
{
    char base[1024] = "/";
    if (!path) return -L_EFAULT;
    if (!path[0]) return -L_ENOENT;
    if (path[0] != '/') {
        if ((int)dirfd == -100) snprintf(base, sizeof base, "%s", hb_self->proc->cwd);
        else {
            hb_file *f = hb_file_get(dirfd);
            if (!f) return -L_EBADF;
            bool dir = f->kind == HB_DIR;
            if (dir) snprintf(base, sizeof base, "%s", f->path);
            hb_file_put(f);
            if (!dir) return -L_ENOTDIR;
        }
    }
    return hb_canonical(base, path, follow, out) ? 0 : -L_ENAMETOOLONG;
}

/* ---- open files ---- */

hb_file *hb_file_new(hb_kind kind, int host)
{
    hb_file *f = calloc(1, sizeof *f);
    if (!f) { if (host >= 0) close(host); return NULL; }
    f->refs = 1;
    f->kind = kind;
    f->host = host;
    struct stat s;
    if (kind == HB_HOST && !fstat(host, &s)) f->stream = S_ISFIFO(s.st_mode) || S_ISSOCK(s.st_mode);
    return f;
}

static pthread_mutex_t files_lock = PTHREAD_MUTEX_INITIALIZER;      /* the counts; hb_lock may be held around it, never inside it */

hb_file *hb_file_hold(hb_file *f)
{
    if (!f) return NULL;
    pthread_mutex_lock(&files_lock);
    f->refs++;
    pthread_mutex_unlock(&files_lock);
    return f;
}

bool hb_file_try_hold(hb_file *f)
{
    pthread_mutex_lock(&files_lock);
    bool ok = f->refs > 0;
    if (ok) f->refs++;
    pthread_mutex_unlock(&files_lock);
    return ok;
}

void hb_file_put(hb_file *f)
{
    if (!f) return;
    pthread_mutex_lock(&files_lock);
    bool last = !--f->refs;
    pthread_mutex_unlock(&files_lock);
    if (!last) return;
    hb_event_forget(f);
    if (f->named) hb_name_forget(f);
    if (f->binder) hb_binder_close(f);
    if (f->host >= 0 && f->kind == HB_HOST) close(f->host);
    free(f->text);
    free(f->path);
    free(f);
}

hb_file *hb_file_get(uint64_t fd)
{
    if (fd >= HB_FDS) return NULL;
    pthread_mutex_lock(&hb_lock);
    hb_file *f = hb_file_hold(hb_self->proc->fds[fd]);
    pthread_mutex_unlock(&hb_lock);
    return f;
}

int64_t hb_fd_new(hb_file *f, bool cloexec, int from)
{
    if (!f) return -L_ENOMEM;
    hb_process *p = hb_self->proc;
    pthread_mutex_lock(&hb_lock);
    for (int i = from; i < HB_FDS; i++)
        if (!p->fds[i]) {
            p->fds[i] = f;
            p->cloexec[i] = cloexec;
            pthread_mutex_unlock(&hb_lock);
            return i;
        }
    pthread_mutex_unlock(&hb_lock);
    hb_file_put(f);
    return -L_EMFILE;
}

int64_t hb_fd_give(hb_process *from, uint32_t fd, hb_process *to)
{
    if (fd >= HB_FDS || !from || !to) return -L_EBADF;
    pthread_mutex_lock(&hb_lock);
    int64_t r = from->fds[fd] && !to->zombie ? -L_EMFILE : -L_EBADF;
    for (int i = 0; r == -L_EMFILE && i < HB_FDS; i++)
        if (!to->fds[i]) { to->fds[i] = hb_file_hold(from->fds[fd]); to->cloexec[i] = 1; r = i; }
    pthread_mutex_unlock(&hb_lock);
    return r;
}

int hb_fd_host(uint64_t fd)
{
    hb_file *f = hb_file_get(fd);
    int h = f && f->kind == HB_HOST ? f->host : -1;
    hb_file_put(f);
    return h;
}

static int64_t fd_close(uint64_t fd)
{
    if (fd >= HB_FDS) return -L_EBADF;
    pthread_mutex_lock(&hb_lock);
    hb_file *f = hb_self->proc->fds[fd];
    hb_self->proc->fds[fd] = NULL;
    hb_self->proc->cloexec[fd] = 0;
    pthread_mutex_unlock(&hb_lock);
    if (!f) return -L_EBADF;
    hb_file_put(f);
    return 0;
}

static int64_t sys_dup3(uint64_t from, uint64_t to, uint64_t flags)
{
    if (to >= HB_FDS) return -L_EBADF;
    if (from == to) return -L_EINVAL;
    hb_file *f = hb_file_get(from);
    if (!f) return -L_EBADF;
    pthread_mutex_lock(&hb_lock);
    hb_file *old = hb_self->proc->fds[to];
    hb_self->proc->fds[to] = f;
    hb_self->proc->cloexec[to] = !!(flags & 02000000);
    pthread_mutex_unlock(&hb_lock);
    hb_file_put(old);
    return (int64_t)to;
}

/* Waiting for something to read in short steps, because a signal that arrives just before a blocking read would not interrupt it. */
bool hb_wait_readable(int host)
{
    struct pollfd p = { host, POLLIN, 0 };
    int fl = fcntl(host, F_GETFL);
    if (fl & O_NONBLOCK) return true;
    for (;;) {
        int r = poll(&p, 1, 50);
        if (r > 0) return true;
        if (hb_interrupted()) return false;
    }
}

/* ---- made-up files ---- */

typedef struct { char *p; size_t n, cap; } text;

static void put(text *t, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void put(text *t, const char *fmt, ...)
{
    char b[1500];
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (k <= 0) return;
    if (t->n + (size_t)k + 1 > t->cap) { t->cap = (t->cap + (size_t)k) * 2 + 256; t->p = realloc(t->p, t->cap); }
    memcpy(t->p + t->n, b, (size_t)k + 1);
    t->n += (size_t)k;
}

static hb_process *process_named(const char **p)
{
    if (!strncmp(*p, "self", 4) && (!(*p)[4] || (*p)[4] == '/')) { *p += 4; return hb_self->proc; }
    if (!strncmp(*p, "thread-self", 11)) { *p += 11; return hb_self->proc; }
    char *e;
    long id = strtol(*p, &e, 10);
    if (e == *p || (*e && *e != '/')) return NULL;
    *p = e;
    for (hb_process *q = hb_processes; q; q = q->next) if (q->pid == id && !q->zombie) return q;
    return NULL;
}

static const char *program_name(const hb_process *p) { return p->mem && p->mem->program ? p->mem->program->guest_path : "?"; }

/* The contents of a file under /proc, or false. */
static bool proc_text(const char *c, text *t)
{
    if (strncmp(c, "/proc/", 6)) return false;
    c += 6;
    if (!strcmp(c, "uptime")) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        put(t, "%lld.%02ld 0.00\n", (long long)now.tv_sec, now.tv_nsec / 10000000);
        return true;
    }
    if (!strcmp(c, "version")) { put(t, "Harbor version 1.0\n"); return true; }
    if (!strcmp(c, "cpuinfo")) {
        for (long i = 0; i < sysconf(_SC_NPROCESSORS_ONLN); i++)
            put(t, "processor\t: %ld\nBogoMIPS\t: 48.00\nFeatures\t: fp asimd aes pmull sha1 sha2 crc32 atomics\nCPU architecture: 8\n\n", i);
        return true;
    }
    if (!strcmp(c, "meminfo")) {
        long long kb = (long long)sysconf(_SC_PHYS_PAGES) * sysconf(_SC_PAGESIZE) / 1024;
        put(t, "MemTotal: %15lld kB\nMemFree: %16lld kB\nMemAvailable: %11lld kB\nBuffers: 0 kB\nCached: 0 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n", kb, kb / 4, kb / 3);
        return true;
    }
    if (!strcmp(c, "cmdline")) { put(t, "ohos.boot.hardware=emulator ohos.boot.sn=0123456789 ohos.required_mount.system=/dev/block/harbor@/usr@ext4@ro@wait,required hardware=emulator\n"); return true; }
    if (!strcmp(c, "loadavg")) { put(t, "0.00 0.00 0.00 1/1 1\n"); return true; }
    if (!strcmp(c, "mounts") || !strcmp(c, "self/mounts")) { put(t, "harbor / harbor rw 0 0\nharbor /system harbor ro 0 0\n"); return true; }
    if (!strcmp(c, "filesystems")) { put(t, "nodev\tharbor\n"); return true; }

    bool ok = true;
    pthread_mutex_lock(&hb_lock);
    hb_process *p = process_named(&c);
    if (!p || *c != '/') ok = false;
    else if (!strcmp(c, "/cmdline")) {
        t->p = malloc(p->cmdline_len + 1);
        memcpy(t->p, p->cmdline, p->cmdline_len);
        t->n = p->cmdline_len;
    } else if (!strcmp(c, "/comm")) {
        const char *s = strrchr(program_name(p), '/');
        put(t, "%.15s\n", s ? s + 1 : "?");
    } else if (!strcmp(c, "/stat") || !strcmp(c, "/status")) {
        const char *s = strrchr(program_name(p), '/');
        uint64_t size = 0;
        for (int i = 0; p->mem && i < p->mem->nregions; i++) size += p->mem->regions[i].len;
        if (!strcmp(c, "/stat"))
            put(t, "%d (%.15s) S %d %d %d 0 0 0 0 0 0 0 1 1 0 0 20 0 %d 0 1 %llu %llu 18446744073709551615 0 0 0 0 0 0 0 0 0 0 0 0 17 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n",
                p->pid, s ? s + 1 : "?", p->ppid, p->pgid, p->pgid, p->nthreads, (unsigned long long)size, (unsigned long long)size / HB_PAGE);
        else
            put(t, "Name:\t%.15s\nUmask:\t%04o\nState:\tS (sleeping)\nTgid:\t%d\nPid:\t%d\nPPid:\t%d\nTracerPid:\t0\nUid:\t0\t0\t0\t0\nGid:\t0\t0\t0\t0\nVmSize:\t%llu kB\nVmRSS:\t%llu kB\nThreads:\t%d\n",
                s ? s + 1 : "?", p->umask, p->pid, p->pid, p->ppid, (unsigned long long)size / 1024, (unsigned long long)size / 1024, p->nthreads);
    } else if (!strcmp(c, "/maps")) {
        for (int i = 0; p->mem && i < p->mem->nmodules; i++) {
            const hb_module *m = &p->mem->modules[i];
            put(t, "%llx-%llx r-xp 00000000 00:01 %d %s\n", (unsigned long long)m->at, (unsigned long long)(m->at + m->program->code_size), i + 1, m->program->guest_path);
            put(t, "%llx-%llx rw-p %08llx 00:01 %d %s\n", (unsigned long long)(m->at + m->program->code_size), (unsigned long long)(m->at + m->program->span),
                (unsigned long long)m->program->code_size, i + 1, m->program->guest_path);
        }
    } else ok = false;
    pthread_mutex_unlock(&hb_lock);
    return ok;
}

static bool is_process_dir(const char *c)
{
    if (strncmp(c, "/proc/", 6)) return false;
    c += 6;
    pthread_mutex_lock(&hb_lock);
    bool ok = process_named(&c) && !*c;
    pthread_mutex_unlock(&hb_lock);
    return ok;
}

/* ---- folders ---- */

static void add_name(text *t, char type, const char *name)
{
    size_t n = strlen(name) + 2;
    for (char *q = t->p; q && q < t->p + t->n; q += strlen(q) + 1) if (!strcmp(q + 1, name)) return;
    if (t->n + n > t->cap) { t->cap = (t->cap + n) * 2 + 256; t->p = realloc(t->p, t->cap); }
    t->p[t->n] = type;
    memcpy(t->p + t->n + 1, name, n - 1);
    t->n += n;
}

static hb_file *open_dir(const char *c)
{
    char h[2048];
    text t = { 0 };
    entry *e = lookup(c);
    bool found = e && e->type == 'D', procs = !strcmp(c, "/proc");
    add_name(&t, 4, ".");
    add_name(&t, 4, "..");
    DIR *d = host_name(c, h, sizeof h) ? opendir(h) : NULL;
    if (d) {
        found = true;
        for (struct dirent *x; (x = readdir(d));)
            if (strcmp(x->d_name, ".") && strcmp(x->d_name, ".."))
                add_name(&t, x->d_type == DT_DIR ? 4 : x->d_type == DT_LNK ? 10 : 8, x->d_name);
        closedir(d);
    }
    size_t len = strcmp(c, "/") ? strlen(c) : 0;
    for (size_t i = 0; i < table_cap; i++) {
        const char *q = table[i].path;
        if (q && !strncmp(q, c, len) && q[len] == '/' && !strchr(q + len + 1, '/'))
            add_name(&t, table[i].type == 'D' ? 4 : table[i].type == 'L' ? 10 : 8, q + len + 1);
    }
    if (!strcmp(c, "/")) { add_name(&t, 4, "proc"); add_name(&t, 4, "dev"); }
    if (procs) {
        static const char *const names[] = { "cpuinfo", "meminfo", "uptime", "version", "mounts", "loadavg" };
        found = true;
        for (size_t i = 0; i < sizeof names / sizeof *names; i++) add_name(&t, 8, names[i]);
        pthread_mutex_lock(&hb_lock);
        for (hb_process *p = hb_processes; p; p = p->next)
            if (!p->zombie) { char n[16]; snprintf(n, sizeof n, "%d", p->pid); add_name(&t, 4, n); }
        pthread_mutex_unlock(&hb_lock);
    }
    if (!strcmp(c, "/dev")) { found = true; add_name(&t, 2, "null"); add_name(&t, 2, "zero"); add_name(&t, 2, "urandom"); }
    hb_file *f = found ? hb_file_new(HB_DIR, -1) : NULL;
    if (!f) { free(t.p); return NULL; }
    f->text = t.p;
    f->text_len = t.n;
    return f;
}

static int64_t sys_getdents(uint64_t fd, uint8_t *out, uint64_t cap)
{
    hb_file *f = hb_file_get(fd);
    if (!f) return -L_EBADF;
    if (f->kind != HB_DIR) { hb_file_put(f); return -L_ENOTDIR; }
    uint64_t n = 0;
    while ((size_t)f->pos < f->text_len) {
        const char *e = f->text + f->pos, *name = e + 1;
        size_t len = strlen(name) + 1, rec = (19 + len + 7) & ~(size_t)7;
        if (n + rec > cap) { if (!n) n = (uint64_t)-L_EINVAL; break; }
        uint64_t ino = hash(name) | 1, next = (uint64_t)f->pos + 1 + len;
        uint16_t r16 = (uint16_t)rec;
        memset(out + n, 0, rec);
        memcpy(out + n, &ino, 8);
        memcpy(out + n + 8, &next, 8);
        memcpy(out + n + 16, &r16, 2);
        out[n + 18] = (uint8_t)e[0];
        memcpy(out + n + 19, name, len);
        n += rec;
        f->pos = (int64_t)next;
    }
    hb_file_put(f);
    return (int64_t)n;
}

/* ---- opening ---- */

static int64_t sys_openat(uint64_t dirfd, const char *path, uint64_t lf, uint64_t mode)
{
    char c[1024], h[2048];
    int64_t r = name_of(dirfd, path, !(lf & 0100000), c);
    if (r) return r;
    bool cloexec = lf & 02000000, writes = (lf & 3) || lf & (0100 | 01000);
    hb_file *f = NULL;
    text t = { 0 };
    entry *e = lookup(c);
    if (!strcmp(c, "/dev/graphics/fb0")) f = hb_screen_ready() ? hb_file_new(HB_SCREEN, -1) : NULL;
    else if (!strcmp(c, "/dev/tty")) return -6;
    else if (!strcmp(c, "/dev/binder")) f = hb_binder_open();
    else if (writes && !strncmp(c, "/proc/", 6) && strlen(c) > 14 && !strcmp(c + strlen(c) - 14, "/oom_score_adj")) f = hb_file_new(HB_HOST, open("/dev/null", O_RDWR | O_CLOEXEC));
    else if (!strcmp(c, "/dev/input/event0")) f = hb_file_new(HB_HOST, hb_input_open());
    else if (!strncmp(c, "/sys/class/harbor/", 18)) {
        char now[200] = "";
        if (!hb_device_read(c + 18, 0, now) && !writes) return -L_ENOENT;
        f = hb_file_new(HB_DEVICE, -1);
        if (f) { f->text = strdup(now); f->text_len = strlen(now); }
    } else if (!strcmp(c, "/dev/access_token_id")) f = hb_file_new(HB_TOKEN, -1);
    else if (!strcmp(c, "/dev/kmsg") || !strcmp(c, "/dev/console")) f = hb_file_new(HB_LOG, -1);
    else if (e && e->type == 'P') {
        if (writes) return -L_EROFS;
        if (!hb_load(e->what)) return -L_EACCES;
        f = hb_file_new(HB_PROGRAM, -1);
        if (f) f->program = e->what;
    } else if (proc_text(c, &t)) {
        f = hb_file_new(HB_TEXT, -1);
        if (f) { f->text = t.p; f->text_len = t.n; } else free(t.p);
    } else {
        struct stat s;
        bool there = host_name(c, h, sizeof h) && !stat(h, &s);
        if ((there && S_ISDIR(s.st_mode)) || (e && e->type == 'D') || !strcmp(c, "/proc") || !strcmp(c, "/dev") || is_process_dir(c)) {
            if (writes) return -L_EISDIR;
            f = open_dir(c);
            if (!f && is_process_dir(c)) { f = hb_file_new(HB_DIR, -1); }
            if (!f) return -L_ENOENT;
        } else {
            if (lf & 040000) return there ? -L_ENOTDIR : -L_ENOENT;
            if (writes && read_only(c)) return there ? -L_EROFS : -L_ENOENT;
            int fl = (int)(lf & 3) | O_CLOEXEC | (lf & 0100 ? O_CREAT : 0) | (lf & 0200 ? O_EXCL : 0) | (lf & 01000 ? O_TRUNC : 0) |
                     (lf & 02000 ? O_APPEND : 0) | (lf & 04000 ? O_NONBLOCK : 0) | (lf & 0100000 ? O_NOFOLLOW : 0);
            int host = open(h, fl, (mode_t)(mode & 0777 & ~hb_self->proc->umask) | 0600);
            if (host < 0) return hb_errno(errno);
            f = hb_file_new(HB_HOST, host);
        }
    }
    if (!f) return -L_ENOMEM;
    f->path = strdup(c);
    return hb_fd_new(f, cloexec, 0);
}

/* ---- reading and writing ---- */

static int64_t text_read(hb_file *f, int64_t *pos, const struct iovec *v, uint64_t n)
{
    int64_t total = 0, size = f->kind == HB_TEXT ? (int64_t)f->text_len : (int64_t)(f->program->code_size + f->program->data_len);
    for (uint64_t i = 0; i < n && *pos < size; i++) {
        int64_t k = size - *pos < (int64_t)v[i].iov_len ? size - *pos : (int64_t)v[i].iov_len;
        if (f->kind == HB_TEXT) memcpy(v[i].iov_base, f->text + *pos, (size_t)k);
        else hb_program_read(f->program, (uint64_t)*pos, v[i].iov_base, (uint64_t)k);
        *pos += k;
        total += k;
    }
    return total;
}

static int64_t sys_readv(uint64_t fd, const struct iovec *v, uint64_t n, int64_t at)
{
    if (n > 1024) return -L_EINVAL;
    hb_file *f = hb_file_get(fd);
    if (!f) return -L_EBADF;
    int64_t r;
    switch (f->kind) {
    case HB_HOST:
        if (at >= 0) r = HB_RETRY(preadv(f->host, v, (int)n, (off_t)at));
        else if (f->stream && !hb_wait_readable(f->host)) r = -L_EINTR;
        else r = HB_RETRY(readv(f->host, v, (int)n));
        break;
    case HB_EMPTY: case HB_LOG: r = 0; break;
    case HB_DEVICE: {                                                /* always what it is now, once per reading from the start */
        int64_t p = at >= 0 ? at : f->pos;
        r = 0;
        if (n && p < (int64_t)f->text_len) { r = (int64_t)f->text_len - p; if (r > (int64_t)v[0].iov_len) r = (int64_t)v[0].iov_len; memcpy(v[0].iov_base, f->text + p, (size_t)r); }
        if (at < 0) f->pos = p + r;
        break;
    }
    case HB_EVENT: case HB_TIMER: case HB_SIGNALS: r = n ? hb_event_read(f, v[0].iov_base, v[0].iov_len) : -L_EINVAL; break;
    case HB_DIR: r = -L_EISDIR; break;
    case HB_TEXT: case HB_PROGRAM: r = text_read(f, at >= 0 ? &at : &f->pos, v, n); break;
    default: r = -L_EBADF;
    }
    hb_file_put(f);
    return r;
}

static int64_t sys_writev(uint64_t fd, const struct iovec *v, uint64_t n, int64_t at)
{
    if (n > 1024) return -L_EINVAL;
    hb_file *f = hb_file_get(fd);
    if (!f) return -L_EBADF;
    int64_t r = -L_EBADF;
    if (f->kind == HB_HOST) {
        r = at >= 0 ? HB_RETRY(pwritev(f->host, v, (int)n, (off_t)at)) : HB_RETRY(writev(f->host, v, (int)n));
        if (r == -L_EPIPE) hb_kill(hb_self->proc->pid, 0, 13);
    } else if (f->kind == HB_EVENT) r = n ? hb_event_write(f, v[0].iov_base, v[0].iov_len) : -L_EINVAL;
    else if (f->kind == HB_DEVICE) {
        r = 0;
        for (uint64_t i = 0; i < n; i++) { hb_device_write(f->path + 18, v[i].iov_base, v[i].iov_len); r += (int64_t)v[i].iov_len; }
    } else if (f->kind == HB_OUTPUT || f->kind == HB_LOG) {
        r = 0;
        for (uint64_t i = 0; i < n; i++) {
            const char *s = v[i].iov_base;
            size_t len = v[i].iov_len;
            if (f->kind == HB_LOG) {                    /* one record a write, with a number for its importance in front */
                char line[1100];
                r += (int64_t)len;
                if (len > 3 && s[0] == '<') { const char *e = memchr(s, '>', len < 8 ? len : 8); if (e) len -= (size_t)(e + 1 - s), s = e + 1; }
                while (len && (s[len - 1] == '\n' || !s[len - 1])) len--;
                int k = snprintf(line, sizeof line, "%.*s\n", len > 1000 ? 1000 : (int)len, s);
                if (hb_out && len) hb_out(hb_out_user, HB_BOOT_LOG, line, (size_t)k);
                continue;
            }
            if (hb_out && len) hb_out(hb_out_user, f->host, s, len);
            r += (int64_t)v[i].iov_len;
        }
    }
    hb_file_put(f);
    return r;
}

static int64_t sys_sendfile(uint64_t to, uint64_t from, int64_t *off, uint64_t n)
{
    char b[65536];
    int64_t total = 0;
    while (n) {
        struct iovec v = { b, n < sizeof b ? n : sizeof b };
        int64_t r = sys_readv(from, &v, 1, off ? *off : -1);
        if (r <= 0) return total ? total : r;
        if (off) *off += r;
        v.iov_len = (size_t)r;
        int64_t w = sys_writev(to, &v, 1, -1);
        if (w < 0) return total ? total : w;
        total += w;
        n -= (uint64_t)w;
    }
    return total;
}

static int64_t sys_lseek(uint64_t fd, int64_t off, uint64_t whence)
{
    hb_file *f = hb_file_get(fd);
    if (!f) return -L_EBADF;
    int64_t r = -L_ESPIPE;
    if (whence > 2) r = -L_EINVAL;
    else if (f->kind == HB_HOST) r = HB_RET(lseek(f->host, (off_t)off, (int)whence));
    else if (f->kind == HB_TEXT || f->kind == HB_PROGRAM || f->kind == HB_DIR) {
        int64_t size = f->kind == HB_PROGRAM ? (int64_t)(f->program->code_size + f->program->data_len) : (int64_t)f->text_len;
        int64_t to = whence == 0 ? off : whence == 1 ? f->pos + off : size + off;
        r = to < 0 ? -L_EINVAL : (f->pos = to);
    }
    hb_file_put(f);
    return r;
}

static int64_t sys_pipe2(int32_t *out, uint64_t flags)
{
    int p[2];
    if (pipe(p)) return hb_errno(errno);
    for (int i = 0; i < 2; i++) {
        fcntl(p[i], F_SETFD, FD_CLOEXEC);
        if (flags & 04000) fcntl(p[i], F_SETFL, O_NONBLOCK);
    }
    int64_t r = hb_fd_new(hb_file_new(HB_HOST, p[0]), flags & 02000000, 0), w;
    if (r < 0) { close(p[1]); return r; }
    if ((w = hb_fd_new(hb_file_new(HB_HOST, p[1]), flags & 02000000, 0)) < 0) { fd_close((uint64_t)r); return w; }
    out[0] = (int32_t)r;
    out[1] = (int32_t)w;
    return 0;
}

static int64_t sys_fcntl(uint64_t fd, uint64_t cmd, uint64_t arg)
{
    hb_file *f = hb_file_get(fd);
    if (!f) return -L_EBADF;
    int64_t r = -L_EINVAL;
    switch (cmd) {
    case 0: case 1030: return arg >= HB_FDS ? (hb_file_put(f), -L_EINVAL) : hb_fd_new(f, cmd == 1030, (int)arg);
    case 1: r = hb_self->proc->cloexec[fd]; break;
    case 2: hb_self->proc->cloexec[fd] = arg & 1; r = 0; break;
    case 3:
        r = (f->kind == HB_OUTPUT ? 1 : f->event ? 2 : 0) | (f->nonblock ? 04000 : 0);
        if (f->kind == HB_HOST) {
            int h = fcntl(f->host, F_GETFL);
            r = (h & 3) | (h & O_APPEND ? 02000 : 0) | (h & O_NONBLOCK ? 04000 : 0);
        }
        break;
    case 4: r = f->kind == HB_HOST ? HB_RET(fcntl(f->host, F_SETFL, (arg & 02000 ? O_APPEND : 0) | (arg & 04000 ? O_NONBLOCK : 0))) : 0; f->nonblock = arg & 04000; break;
    case 5: case 6: case 7: case 36: case 37: case 38: {        /* locks: nobody else is here */
        if (cmd == 5 || cmd == 36) *(int16_t *)(uintptr_t)arg = 2;
        r = 0;
        break;
    }
    case 9: r = 0; break;
    }
    hb_file_put(f);
    return r;
}

/* ---- facts about files ---- */

struct l_stat {
    uint64_t dev, ino; uint32_t mode, nlink, uid, gid; uint64_t rdev, pad1; int64_t size; int32_t blksize, pad2; int64_t blocks;
    int64_t atime, atime_ns, mtime, mtime_ns, ctime, ctime_ns; uint32_t unused[2];
};
_Static_assert(sizeof(struct l_stat) == 128, "Linux arm64 struct stat");
struct l_statx {
    uint32_t mask, blksize; uint64_t attributes; uint32_t nlink, uid, gid; uint16_t mode, pad0; uint64_t ino, size, blocks, amask;
    struct { int64_t s; uint32_t ns, pad; } atime, btime, ctime, mtime; uint32_t rdev[2], dev[2]; uint64_t spare[14];
};
_Static_assert(sizeof(struct l_statx) == 256, "Linux struct statx");

static void from_host(const struct stat *s, struct l_stat *o)
{
#ifdef __APPLE__
#define TS(w) s->st_##w##timespec
#else
#define TS(w) s->st_##w##tim
#endif
    *o = (struct l_stat){ .dev = 1, .ino = s->st_ino, .mode = s->st_mode, .nlink = (uint32_t)s->st_nlink, .size = s->st_size,
        .blksize = 4096, .blocks = s->st_blocks, .atime = TS(a).tv_sec, .atime_ns = TS(a).tv_nsec, .mtime = TS(m).tv_sec,
        .mtime_ns = TS(m).tv_nsec, .ctime = TS(c).tv_sec, .ctime_ns = TS(c).tv_nsec };
}

static void made_up(struct l_stat *o, uint32_t mode, int64_t size, const char *name)
{
    *o = (struct l_stat){ .dev = 2, .ino = hash(name) | 1, .mode = mode, .nlink = 1, .size = size, .blksize = 4096, .blocks = (size + 511) / 512,
                          .atime = 1766361600, .mtime = 1766361600, .ctime = 1766361600 };
}

static int64_t stat_fd(uint64_t fd, struct l_stat *o);
static int64_t stat_name(const char *c, bool follow, struct l_stat *o)
{
    if (follow && !strncmp(c, "/proc/self/fd/", 14)) return stat_fd((uint64_t)atoi(c + 14), o);
    char h[2048];
    struct stat s;
    entry *e = lookup(c);
    text t = { 0 };
    if (e && e->type == 'P') {
        const hb_program *p = e->what;
        made_up(o, 0100755, p->state > 0 ? (int64_t)(p->code_size + p->data_len) : 1, c);
        return 0;
    }
    if (e && e->type == 'L') { made_up(o, 0120777, (int64_t)strlen(e->what), c); return 0; }
    if (is_device(c)) { made_up(o, 0020666, 0, c); o->rdev = 0x103; return 0; }
    if (e || !strcmp(c, "/dev") || !strcmp(c, "/proc") || is_process_dir(c)) { made_up(o, 040755, 4096, c); return 0; }
    if (proc_text(c, &t)) { free(t.p); made_up(o, 0100444, 0, c); return 0; }
    if (!host_name(c, h, sizeof h)) return -L_ENAMETOOLONG;
    if (follow ? stat(h, &s) : lstat(h, &s)) return hb_errno(errno);
    from_host(&s, o);
    if (read_only(c)) o->mode &= ~0222u;
    return 0;
}

static int64_t stat_fd(uint64_t fd, struct l_stat *o)
{
    hb_file *f = hb_file_get(fd);
    struct stat s;
    int64_t r = 0;
    if (!f) return -L_EBADF;
    switch (f->kind) {
    case HB_HOST: if (fstat(f->host, &s)) r = hb_errno(errno); else from_host(&s, o); break;
    case HB_PROGRAM: made_up(o, 0100755, (int64_t)(f->program->code_size + f->program->data_len), f->program->guest_path); break;
    case HB_TEXT: made_up(o, 0100444, 0, f->path); break;
    case HB_DIR: r = stat_name(f->path, true, o); break;
    default: *o = (struct l_stat){ .dev = 3, .ino = (uint64_t)f->kind, .mode = 0020620, .nlink = 1, .rdev = 0x8800, .blksize = 1024 };
    }
    hb_file_put(f);
    return r;
}

static int64_t sys_fstatat(uint64_t dirfd, const char *path, struct l_stat *o, uint64_t flags)
{
    char c[1024];
    if (path && !path[0] && flags & 0x1000) return stat_fd(dirfd, o);
    int64_t r = name_of(dirfd, path, !(flags & 0x100), c);
    return r ? r : stat_name(c, !(flags & 0x100), o);
}

static int64_t sys_statx(uint64_t dirfd, const char *path, uint64_t flags, struct l_statx *o)
{
    struct l_stat s;
    int64_t r = sys_fstatat(dirfd, path, &s, flags);
    if (r) return r;
    memset(o, 0, sizeof *o);
    o->mask = 0x7ff;
    o->blksize = (uint32_t)s.blksize, o->nlink = s.nlink, o->mode = (uint16_t)s.mode, o->ino = s.ino;
    o->size = (uint64_t)s.size, o->blocks = (uint64_t)s.blocks;
    o->atime.s = s.atime, o->mtime.s = s.mtime, o->ctime.s = s.ctime;
    return 0;
}

static int64_t sys_readlinkat(uint64_t dirfd, const char *path, char *out, uint64_t cap)
{
    char c[1024], h[2048], b[1024];
    int64_t r = name_of(dirfd, path, false, c);
    if (r) return r;
    const char *t = NULL;
    entry *e = lookup(c);
    if (e && e->type == 'L') t = e->what;
    else if (!strcmp(c, "/proc/self")) { snprintf(b, sizeof b, "%d", hb_self->proc->pid); t = b; }
    else if (!strcmp(c, "/proc/self/exe")) t = program_name(hb_self->proc);
    else if (!strcmp(c, "/proc/self/cwd")) t = hb_self->proc->cwd;
    else if (!strncmp(c, "/proc/self/fd/", 14)) {
        hb_file *f = hb_file_get((uint64_t)atoi(c + 14));
        if (!f) return -L_ENOENT;
        snprintf(b, sizeof b, "%s", f->path ? f->path : "pipe:[1]");
        hb_file_put(f);
        t = b;
    } else if (!e && host_name(c, h, sizeof h)) {
        ssize_t n = readlink(h, b, sizeof b - 1);
        struct l_stat there;
        if (n < 0) { int e2 = errno; return !stat_name(c, false, &there) ? -L_EINVAL : hb_errno(e2); }
        b[n] = 0;
        t = b;
    }
    if (!t) return -L_EINVAL;
    size_t n = strlen(t) < cap ? strlen(t) : cap;
    memcpy(out, t, n);
    return (int64_t)n;
}

static int64_t sys_access(uint64_t dirfd, const char *path, uint64_t mode)
{
    char c[1024], h[2048];
    struct l_stat s;
    int64_t r = name_of(dirfd, path, true, c);
    if (r || (r = stat_name(c, true, &s))) return r;
    if (read_only(c) || lookup(c)) return mode & 2 ? -L_EROFS : mode & 1 && !(s.mode & 0111) ? -L_EACCES : 0;
    if (!host_name(c, h, sizeof h)) return -L_ENAMETOOLONG;
    return !strncmp(c, "/proc", 5) ? 0 : HB_RET(access(h, (int)(mode & 7)));
}

/* Calls that change the tree: only in the part programs may write. */
static int64_t change(uint64_t nr, const uint64_t *a)
{
    char c[1024], c2[1024], h[2048], h2[2048];
    int64_t r;
    bool two = nr == 38 || nr == 276 || nr == 37, symbolic = nr == 36;
    if ((r = symbolic ? name_of(a[1], P(2), false, c) : name_of(a[0], P(1), nr != 35 && !two, c))) return r;
    if (two && (r = name_of(a[2], P(3), false, c2))) return r;
    if (read_only(c) || (two && read_only(c2)) || lookup(c) || !strcmp(c, "/")) return -L_EROFS;
    if (!host_name(c, h, sizeof h) || (two && !host_name(c2, h2, sizeof h2))) return -L_ENAMETOOLONG;
    unsigned um = hb_self->proc->umask;
    switch (nr) {
    case 33:                                                         /* mknod: devices we have are always there; for others a name is left */
        if (S_ISFIFO((mode_t)a[2])) return HB_RET(mkfifo(h, (mode_t)(a[2] & 0777 & ~um)));
        if (is_device(c)) return 0;
        { int d = open(h, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600); return d < 0 ? hb_errno(errno) : close(d); }
    case 34: return HB_RET(mkdir(h, (mode_t)((a[2] & 0777 & ~um) | 0700)));
    case 35: return HB_RET(a[2] & 0x200 ? rmdir(h) : unlink(h));
    case 36: return HB_RET(symlink(P(0), h));
    case 37: return HB_RET(link(h, h2));
    case 38: case 276: return HB_RET(rename(h, h2));
    case 53: return is_device(c) || !strncmp(c, "/proc/", 6) ? 0 : HB_RET(chmod(h, (mode_t)((a[2] & 0777) | 0600)));
    case 54: return 0;
    case 88: {
        const struct timespec *t = P(2);
        struct timespec v[2] = { { 0, UTIME_NOW }, { 0, UTIME_NOW } };
        for (int i = 0; t && i < 2; i++) v[i] = t[i].tv_nsec == 0x3fffffff ? v[i] : t[i].tv_nsec == 0x3ffffffe ? (struct timespec){ 0, UTIME_OMIT } : t[i];
        return HB_RET(utimensat(AT_FDCWD, h, v, 0));
    }
    }
    return -L_ENOSYS;
}

static int64_t sys_chdir(const char *path, uint64_t fd)
{
    char c[1024];
    struct l_stat s;
    int64_t r;
    if (path) { if ((r = name_of((uint64_t)-100, path, true, c))) return r; }
    else {
        hb_file *f = hb_file_get(fd);
        if (!f) return -L_EBADF;
        bool dir = f->kind == HB_DIR;
        if (dir) snprintf(c, sizeof c, "%s", f->path);
        hb_file_put(f);
        if (!dir) return -L_ENOTDIR;
    }
    if ((r = stat_name(c, true, &s))) return r;
    if ((s.mode & 0170000) != 040000) return -L_ENOTDIR;
    if (strlen(c) >= sizeof hb_self->proc->cwd) return -L_ENAMETOOLONG;
    strcpy(hb_self->proc->cwd, c);
    return 0;
}

/* /dev/access_token_id: _IOR 1 get, _IOW 2 set, _IOR 3 get first caller, _IOW 4 set first caller; others need the real thing. */
static int64_t token_ioctl(uint64_t cmd, uint64_t *v)
{
    hb_process *p = hb_self->proc;
    if ((cmd >> 8 & 255) != 'A' || !v) return -L_EINVAL;
    switch (cmd & 255) {
    case 1: *v = p->token; return 0;
    case 2: p->token = *v; return 0;
    case 3: *v = p->first_token; return 0;
    case 4: p->first_token = *v; return 0;
    default: return 0;
    }
}

int64_t hb_files_call(uint64_t nr, const uint64_t *a)
{
    struct iovec one = { P(1), a[2] };
    int h;
    switch (nr) {
    case 17: {                                                       /* getcwd */
        size_t n = strlen(hb_self->proc->cwd) + 1;
        if (a[1] < n) return -L_ERANGE;
        memcpy(P(0), hb_self->proc->cwd, n);
        return (int64_t)n;
    }
    case 23: {                                                       /* dup */
        hb_file *f = hb_file_get(a[0]);
        return f ? hb_fd_new(f, false, 0) : -L_EBADF;
    }
    case 24: return sys_dup3(a[0], a[1], a[2]);
    case 25: return sys_fcntl(a[0], a[1], a[2]);
    case 29: {                                                       /* ioctl */
        hb_file *f = hb_file_get(a[0]);
        if (!f) return -L_EBADF;
        int64_t r = f->kind == HB_SCREEN ? hb_screen_ioctl(a[1], P(2)) : f->kind == HB_BINDER ? hb_binder_ioctl(f, a[1], P(2)) : f->kind == HB_TOKEN ? token_ioctl(a[1], P(2)) : -L_ENOTTY;
        hb_file_put(f);
        return r;
    }
    case 32: return hb_fd_host(a[0]) < 0 ? -L_EBADF : 0;             /* flock: nobody else is here */
    case 33: case 34: case 35: case 36: case 37: case 38: case 53: case 54: case 88: case 276:
        if (nr == 88 && !P(1)) return 0;
        return change(nr, a);
    case 43: case 44: {                                              /* statfs, fstatfs */
        int64_t *o = P(1);
        memset(o, 0, 120);
        o[0] = 0x01021994, o[1] = 4096, o[2] = 1 << 24, o[3] = o[4] = 1 << 22, o[5] = o[6] = 1 << 20, o[8] = 255, o[9] = 4096;
        return 0;
    }
    case 39: case 40: case 41: return 0;                             /* umount, mount, pivot_root: one tree, as it is */
    case 51: return 0;                                               /* chroot */
    case 5: case 6: case 7: return 0;                                /* setxattr */
    case 8: case 9: case 10: return -61;                             /* getxattr: no such */
    case 11: case 12: case 13: return 0;                             /* listxattr */
    case 14: case 15: case 16: return -61;                           /* removexattr */
    case 45: {                                                       /* truncate */
        char c[1024], n[2048];
        int64_t r = name_of((uint64_t)-100, P(0), true, c);
        if (r) return r;
        if (read_only(c)) return -L_EROFS;
        return host_name(c, n, sizeof n) ? HB_RET(truncate(n, (off_t)a[1])) : -L_ENAMETOOLONG;
    }
    case 46: return (h = hb_fd_host(a[0])) < 0 ? -L_EINVAL : HB_RET(ftruncate(h, (off_t)a[1]));
    case 48: case 439: return sys_access(a[0], P(1), a[2]);
    case 49: return P(0) ? sys_chdir(P(0), 0) : -L_EFAULT;
    case 50: return sys_chdir(NULL, a[0]);
    case 52: case 55: return hb_fd_host(a[0]) < 0 ? -L_EBADF : 0;    /* fchmod, fchown */
    case 56: return sys_openat(a[0], P(1), a[2], a[3]);
    case 57: return fd_close(a[0]);
    case 59: return sys_pipe2(P(0), a[1]);
    case 61: return sys_getdents(a[0], P(1), a[2]);
    case 62: return sys_lseek(a[0], (int64_t)a[1], a[2]);
    case 63: return sys_readv(a[0], &one, 1, -1);
    case 64: return sys_writev(a[0], &one, 1, -1);
    case 65: return sys_readv(a[0], P(1), a[2], -1);
    case 66: return sys_writev(a[0], P(1), a[2], -1);
    case 67: return (int64_t)a[3] < 0 ? -L_EINVAL : sys_readv(a[0], &one, 1, (int64_t)a[3]);
    case 68: return (int64_t)a[3] < 0 ? -L_EINVAL : sys_writev(a[0], &one, 1, (int64_t)a[3]);
    case 69: return (int64_t)a[3] < 0 ? -L_EINVAL : sys_readv(a[0], P(1), a[2], (int64_t)a[3]);
    case 70: return (int64_t)a[3] < 0 ? -L_EINVAL : sys_writev(a[0], P(1), a[2], (int64_t)a[3]);
    case 71: return sys_sendfile(a[0], a[1], P(2), a[3]);
    case 78: return sys_readlinkat(a[0], P(1), P(2), a[3]);
    case 79: return sys_fstatat(a[0], P(1), P(2), a[3]);
    case 80: return stat_fd(a[0], P(1));
    case 81: return 0;                                               /* sync */
    case 82: case 83: return (h = hb_fd_host(a[0])) < 0 ? -L_EINVAL : HB_RET(fsync(h));
    case 166: { unsigned was = hb_self->proc->umask; hb_self->proc->umask = (unsigned)a[0] & 0777; return was; }
    case 291: return sys_statx(a[0], P(1), a[2], P(4));
    case 436:                                                        /* close_range */
        for (uint64_t i = a[0]; i <= a[1] && i < HB_FDS; i++) { if (a[2] & 4) hb_self->proc->cloexec[i] = 1; else fd_close(i); }
        return 0;
    }
    return HB_NOT_MINE;
}
