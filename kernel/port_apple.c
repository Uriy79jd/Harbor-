/* The port to iOS, and to macOS on the same processors, where it is tested. */
#ifdef __APPLE__
#include <TargetConditionals.h>
#include "kernel.h"
#include <dlfcn.h>
#include <errno.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOSurface/IOSurfaceRef.h>
#include <mach/mach.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <arpa/nameser.h>
#include <netinet/in.h>
#include <resolv.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

/* On iOS these three are private; the plain ones do the same within one task. */
#define ME mach_task_self()
void k_port_signals(void);
enum { X18 = 507, TLS, ENTRY, THREAD };       /* iOS gives out 256 to 511, macOS up to 767 */
static const char *packs[64];

static inline uint64_t *slots(void) { uint64_t v; __asm__("mrs %0, tpidrro_el0" : "=r"(v)); return (uint64_t *)(v & ~7ull); }
k_thread *k_self(void) { return (k_thread *)slots()[THREAD]; }

const bool k_port_new_code = TARGET_OS_OSX;       /* a Mac lets a program that is signed without further rules do it */
bool k_port_init(void) {
    /* Converted code reads four slots of a thread's keys directly. Make keys until those are ours, and give the others back. */
    pthread_key_t k, other[2048]; int n = 0, got = 0;
    while (got < 4 && n < 2048 && !pthread_key_create(&k, NULL)) {
        if (k >= X18 && k <= THREAD) got++; else other[n++] = k;
        if (k > THREAD) break;
    }
    while (n) pthread_key_delete(other[--n]);
    if (got < 4) { k_say("the thread slots are taken"); return false; }
    pthread_setspecific(TLS, (void *)0x5150);
    if (slots()[TLS] != 0x5150) { k_say("thread slots are somewhere else"); return false; }
    pthread_setspecific(TLS, NULL);
    k_port_signals();
    return true;
}
void k_port_thread_begin(k_thread *t) {
    pthread_setspecific(TLS, (void *)t->tls), pthread_setspecific(X18, (void *)t->x18), pthread_setspecific(ENTRY, (void *)k_entry), pthread_setspecific(THREAD, t);
}
void k_port_keep(k_thread *t) { t->tls = slots()[TLS], t->x18 = slots()[X18]; }
void k_port_thread_end(void) {
    pthread_setspecific(THREAD, NULL), pthread_setspecific(TLS, NULL), pthread_setspecific(X18, NULL);
}
void k_port_set_tls(uint64_t v) { slots()[TLS] = v; }
uint64_t k_port_tls(void) { return slots()[TLS]; }

static void probe(void);
bool k_port_packs(const char *dir) {
    for (int i = 0; i < 64; i++) {
        char p[1200], end[64];
        snprintf(p, sizeof p, "%s/pack%d.dylib", dir, i);
        if (access(p, R_OK)) snprintf(p, sizeof p, "%s/../Frameworks/pack%d.framework/pack%d", dir, i, i);
        if (access(p, R_OK)) { if (i) probe(); return i > 0; }
        if (!dlopen(p, RTLD_NOW | RTLD_LOCAL)) { k_say("%s", dlerror()); return false; }
        snprintf(end, sizeof end, "/%s", strrchr(p, '/') + 1);
        for (uint32_t k = _dyld_image_count(); k-- && !packs[i];) {
            const char *name = _dyld_get_image_name(k);
            size_t a = name ? strlen(name) : 0, b = strlen(end);
            if (a > b && !strcmp(name + a - b, end)) packs[i] = (const char *)_dyld_get_image_header(k) + PAGE;
        }
        if (!packs[i]) return false;
    }
    return true;
}

uint64_t k_port_top(void) {                 /* no address is higher */
    static uint64_t top;
    if (!top) {
        task_vm_info_data_t v; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
        top = !task_info(ME, TASK_VM_INFO, (task_info_t)&v, &n) && v.max_address ? v.max_address : 1ull << 47;
    }
    return top;
}
void *k_port_reserve(uint64_t at, uint64_t len) {
    vm_address_t a = at;
    /* Who asks for a great round piece wants it at a multiple of its size, and would otherwise take twice as much to find one in there. */
    if (!at && len >= 256 << 20 && !(len & (len - 1)) &&
        !vm_map(ME, &a, len, len - 1, VM_FLAGS_ANYWHERE, MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_NONE, VM_PROT_ALL, VM_INHERIT_NONE)) return (void *)a;
    a = at;
    if (vm_allocate(ME, &a, len, at ? VM_FLAGS_FIXED : VM_FLAGS_ANYWHERE)) return NULL;
    vm_protect(ME, a, len, FALSE, VM_PROT_NONE);
    return (void *)a;
}
/* The great free and taken parts of the app's addresses, for the report. */
void k_port_addresses(void) {
    char text[900]; size_t n = 0;
    uint64_t end = 0, whole = 0, longest = 0;
    #define FREE(to) if ((to) > end) { uint64_t l = (to) - end; whole += l, longest = MAX(longest, l); \
        if (l >= 1ull << 30 && n < sizeof text - 60) n += (size_t)snprintf(text + n, sizeof text - n, " free %#llx+%lluM", end, l >> 20); }
    for (vm_address_t a = 0; ;) {
        vm_size_t len; vm_region_basic_info_data_64_t i; mach_msg_type_number_t c = VM_REGION_BASIC_INFO_COUNT_64; mach_port_t o;
        if (vm_region_64(ME, &a, &len, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&i, &c, &o)) break;
        FREE(a)
        if (len >= 1ull << 30 && n < sizeof text - 60) n += (size_t)snprintf(text + n, sizeof text - n, " taken %#llx+%lluM/%d", (uint64_t)a, (uint64_t)len >> 20, i.protection);
        end = a + len, a = end;
    }
    FREE(k_port_top())
    k_say("address space: %llu MB free, %llu MB in one piece:%s", whole >> 20, longest >> 20, n ? text : "");
}
static bool share(uint64_t at, const void *from, uint64_t len, boolean_t copy) {
    vm_address_t a = at; vm_prot_t now, most;
    kern_return_t e = vm_remap(ME, &a, len, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, ME, (vm_address_t)from, copy, &now, &most, VM_INHERIT_NONE);
    if (!e) return true;
    /* Some things cannot be replaced in one step. */
    kern_return_t f = vm_deallocate(ME, at, len);
    a = at;
    kern_return_t g = vm_remap(ME, &a, len, 0, VM_FLAGS_FIXED, ME, (vm_address_t)from, copy, &now, &most, VM_INHERIT_NONE);
    k_say("mapping %#llx+%#llx again: %d, then %d and %d", (unsigned long long)at, (unsigned long long)len, e, f, g);
    return !g;
}
/* What this version of iOS lets an app do with its memory, for the report. */
static void probe(void) {
    enum { N = 4 * PAGE };
    vm_address_t a = 0; vm_prot_t now, most;
    int r[12]; memset(r, -1, sizeof r);
    r[0] = vm_allocate(ME, &a, N, VM_FLAGS_ANYWHERE);
    r[1] = vm_protect(ME, a, N, FALSE, VM_PROT_NONE);
    #define MAP(prot) (mmap((void *)a, N, prot, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_NORESERVE, -1, 0) == MAP_FAILED ? errno : 0)
    #define CODE(flags) vm_remap(ME, &a, N, 0, VM_FLAGS_FIXED | (flags), ME, (vm_address_t)packs[0], FALSE, &now, &most, VM_INHERIT_NONE)
    r[2] = CODE(VM_FLAGS_OVERWRITE);
    int first = now * 10 + most;
    r[3] = vm_deallocate(ME, a, N);
    r[4] = vm_allocate(ME, &a, N, VM_FLAGS_FIXED);
    r[5] = MAP(PROT_NONE);
    r[6] = CODE(VM_FLAGS_OVERWRITE);
    r[7] = CODE(VM_FLAGS_OVERWRITE);
    r[8] = MAP(PROT_READ | PROT_WRITE);
    if (!r[8]) *(volatile int *)a = 1;
    r[9] = CODE(VM_FLAGS_OVERWRITE);
    r[10] = munmap((void *)a, N) ? errno : 0;
    r[11] = vm_allocate(ME, &a, N, VM_FLAGS_FIXED);
    if (!r[11]) vm_deallocate(ME, a, N);
    k_say("memory rules: %d %d %d(%d) %d %d %d %d %d %d %d %d %d", r[0], r[1], r[2], first, r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11]);
}
bool k_port_code(uint64_t at, int pack, uint64_t off, uint64_t len) { return share(at, packs[pack] + off, len, FALSE); }
void k_port_read_code(int pack, uint64_t off, void *to, uint64_t len) { memcpy(to, packs[pack] + off, len); }

int64_t k_port_shm_new(uint64_t size) {
    mach_port_t h = MACH_PORT_NULL; memory_object_size_t n = size;
    if (mach_make_memory_entry_64(ME, &n, 0, MAP_MEM_NAMED_CREATE | VM_PROT_READ | VM_PROT_WRITE, &h, MACH_PORT_NULL)) return -1;
    return h;
}
/* Memory that is a picture as well: the GPU draws on it and reads it as it is. */
int64_t k_port_shm_picture(int width, int height, int stride, void **surface) {
    const int bytes = 4, format = 'BGRA'; int64_t size = UP((int64_t)stride * height);
    const void *k[] = { kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfaceBytesPerRow, kIOSurfacePixelFormat, kIOSurfaceAllocSize }, *v[6];
    v[0] = CFNumberCreate(NULL, kCFNumberIntType, &width), v[1] = CFNumberCreate(NULL, kCFNumberIntType, &height), v[2] = CFNumberCreate(NULL, kCFNumberIntType, &bytes);
    v[3] = CFNumberCreate(NULL, kCFNumberIntType, &stride), v[4] = CFNumberCreate(NULL, kCFNumberIntType, &format), v[5] = CFNumberCreate(NULL, kCFNumberSInt64Type, &size);
    CFDictionaryRef d = CFDictionaryCreate(NULL, k, v, 6, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    IOSurfaceRef s = IOSurfaceCreate(d);
    CFRelease(d);
    for (int i = 0; i < 6; i++) CFRelease(v[i]);
    if (!s) { k_say("no picture of %dx%d, %d a line", width, height, stride); return -1; }
    mach_port_t h = MACH_PORT_NULL; memory_object_size_t n = (memory_object_size_t)size;
    kern_return_t e = mach_make_memory_entry_64(ME, &n, (memory_object_offset_t)IOSurfaceGetBaseAddress(s), VM_PROT_READ | VM_PROT_WRITE, &h, MACH_PORT_NULL);
    if (e || n < (uint64_t)size || IOSurfaceGetBytesPerRow(s) != (size_t)stride) {
        k_say("a picture of %dx%d cannot be shared: %d, %llu of %lld bytes, %zu a line", width, height, e, (unsigned long long)n, size, IOSurfaceGetBytesPerRow(s));
        if (!e) mach_port_deallocate(ME, h);
        CFRelease(s);
        return -1;
    }
    *surface = s;
    return h;
}
void k_port_picture_free(void *surface) { CFRelease(surface); }
void k_port_shm_free(int64_t h) { mach_port_deallocate(ME, (mach_port_t)h); }
bool k_port_shm_map(int64_t h, uint64_t at, uint64_t len, uint64_t off, int prot) {
    vm_address_t a = at;
    return !vm_map(ME, &a, len, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, (mach_port_t)h, off, FALSE, prot, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE);
}
void *k_port_copy(uint64_t at, uint64_t len) {
    vm_address_t a = 0; vm_prot_t now, most;
    if (vm_remap(ME, &a, len, 0, VM_FLAGS_ANYWHERE, ME, at, TRUE, &now, &most, VM_INHERIT_NONE)) return NULL;
    return (void *)a;
}
void k_port_copy_back(void *copy, uint64_t at, uint64_t len) {
    if (!share(at, copy, len, TRUE)) memcpy((void *)at, copy, len);
    vm_deallocate(ME, (vm_address_t)copy, len);
}
bool k_port_move(uint64_t from, uint64_t to, uint64_t len) {
    if (!share(to, (const void *)from, len, TRUE)) return false;
    vm_deallocate(ME, from, len);
    return true;
}
uint64_t k_port_trim(uint64_t len) { return len; }
/* The first name server of the phone that speaks IPv4. The resolver's library is asked for by name, so that nothing depends on it. */
uint32_t k_port_name_server(void) {
    static int (*start)(res_state); static int (*servers)(res_state, union res_sockaddr_union *, int); static void (*stop)(res_state);
    if (!start) {
        void *l = dlopen("/usr/lib/libresolv.9.dylib", RTLD_LAZY);
        if (!l) return 0;
        start = (int (*)(res_state))dlsym(l, "res_9_ninit"), servers = (int (*)(res_state, union res_sockaddr_union *, int))dlsym(l, "res_9_getservers"), stop = (void (*)(res_state))dlsym(l, "res_9_ndestroy");
    }
    if (!start || !servers || !stop) return 0;
    struct __res_state r; memset(&r, 0, sizeof r);
    union res_sockaddr_union u[8]; uint32_t ip = 0;
    if (start(&r)) return 0;
    int n = servers(&r, u, 8);
    for (int i = 0; i < n && !ip; i++) if (u[i].sin.sin_family == AF_INET) ip = u[i].sin.sin_addr.s_addr;
    stop(&r);
    return ip;
}
#endif
