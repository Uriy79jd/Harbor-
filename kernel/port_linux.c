/* The port to Linux: for trying the kernel on an ordinary machine. The phone uses port_apple.c. */
#ifdef __linux__
#include "kernel.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

/* The first thing in our thread-local memory, 16 bytes from the thread register: where converted code looks (convert/image.py). */
static __thread struct { uint64_t tls; void (*entry)(void); k_thread *thread; uint64_t x18; } slots __attribute__((tls_model("local-exec"), aligned(16))) = { .tls = 1 };       /* with a value: such memory comes first */
static int packs[64];
void k_port_signals(void);

k_thread *k_self(void) { return slots.thread; }

const bool k_port_new_code = true;
bool k_port_init(void) {
    uint64_t base; __asm__("mrs %0, tpidr_el0" : "=r"(base));
    if ((uint64_t)&slots != base + 16) { fprintf(stderr, "thread-local memory is laid out differently: %#lx\n", (uint64_t)&slots - base); return false; }
    k_port_signals();
    return true;
}
void k_port_thread_begin(k_thread *t) { slots.tls = t->tls, slots.x18 = t->x18, slots.entry = k_entry, slots.thread = t; }
void k_port_keep(k_thread *t) { t->tls = slots.tls, t->x18 = slots.x18; }
void k_port_thread_end(void) { slots.thread = NULL; }
void k_port_set_tls(uint64_t v) { slots.tls = v; }
uint64_t k_port_tls(void) { return slots.tls; }

bool k_port_packs(const char *dir) {
    for (int i = 0; i < 64; i++) {
        char p[1200]; snprintf(p, sizeof p, "%s/pack%d.bin", dir, i);
        if ((packs[i] = open(p, O_RDONLY | O_CLOEXEC)) < 0) return i > 0;
    }
    return true;
}

#define NEVER (MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE)
int64_t k_port_shm_picture(int width, int height, int stride, void **surface) { return -1; }
void k_port_picture_free(void *surface) { }
uint64_t k_port_top(void) { return 1ull << 47; }
void *k_port_reserve(uint64_t at, uint64_t len) {
    if (at) {
        void *p = mmap((void *)at, len, PROT_NONE, NEVER | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == MAP_FAILED) return NULL;
        if ((uint64_t)p != at) { munmap(p, len); return NULL; }
        return p;
    }
    uint64_t even = len >= 256 << 20 && !(len & (len - 1)) ? len : PAGE;       /* as on Apple's: a great round piece at a multiple of its size */
    char *p = mmap(NULL, len + even, PROT_NONE, NEVER, -1, 0);
    if (p == MAP_FAILED) return NULL;
    char *q = (char *)(((uint64_t)p + even - 1) & ~(even - 1));
    if (q > p) munmap(p, (size_t)(q - p));
    munmap(q + len, (size_t)(p + even - q));
    return q;
}
void k_port_addresses(void) { }
bool k_port_code(uint64_t at, int pack, uint64_t off, uint64_t len) {
    return mmap((void *)at, len, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_FIXED, packs[pack], (off_t)off) != MAP_FAILED;
}
void k_port_read_code(int pack, uint64_t off, void *to, uint64_t len) {
    while (len) { ssize_t n = pread(packs[pack], to, len, (off_t)off); if (n <= 0) return; to = (char *)to + n, off += (uint64_t)n, len -= (uint64_t)n; }
}
int64_t k_port_shm_new(uint64_t size) {
    int fd = memfd_create("harbor", MFD_CLOEXEC);
    if (fd >= 0 && ftruncate(fd, (off_t)size)) { close(fd); return -1; }
    return fd;
}
void k_port_shm_free(int64_t h) { close((int)h); }
bool k_port_shm_map(int64_t h, uint64_t at, uint64_t len, uint64_t off, int prot) {
    return mmap((void *)at, len, prot, MAP_SHARED | MAP_FIXED, (int)h, (off_t)off) != MAP_FAILED;
}
void *k_port_copy(uint64_t at, uint64_t len) {
    char *p = mmap(NULL, len, PROT_READ | PROT_WRITE, NEVER, -1, 0);
    if (p == MAP_FAILED) return NULL;
    static const char zero[4096];
    char b[4096];                           /* a mapped file may end before its last page does */
    for (uint64_t i = 0; i < len; i += 4096) if (k_copy(b, (char *)at + i, 4096) && memcmp(b, zero, 4096)) memcpy(p + i, b, 4096);
    return p;
}
void k_port_copy_back(void *copy, uint64_t at, uint64_t len) {
    char b[4096];
    for (uint64_t i = 0; i < len; i += 4096) if (k_copy(b, (char *)at + i, 4096) && memcmp(b, (char *)copy + i, 4096)) memcpy((char *)at + i, (char *)copy + i, 4096);
    munmap(copy, len);
}
bool k_port_move(uint64_t from, uint64_t to, uint64_t len) { return mremap((void *)from, len, len, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)to) != MAP_FAILED; }
uint64_t k_port_trim(uint64_t len) { return len; }
uint32_t k_port_name_server(void) {
    FILE *f = fopen("/etc/resolv.conf", "r"); char line[256]; unsigned a, b, c, d; uint32_t r = 0;
    while (f && !r && fgets(line, sizeof line, f)) if (sscanf(line, "nameserver %u.%u.%u.%u", &a, &b, &c, &d) == 4) r = a | b << 8 | c << 16 | d << 24;
    if (f) fclose(f);
    return r;
}
#endif
