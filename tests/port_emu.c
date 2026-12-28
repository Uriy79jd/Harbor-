/*
 * The port to a computer without an Apple chip: the same stand-in kernel, with program code run by the Unicorn arm64 emulator. Each
 * program thread gets an emulator of its own over the same memory; one runs at a time, in short slices. For development only.
 */
#include <errno.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unicorn/unicorn.h>

#include "../runtime/harbor_internal.h"

extern bool hb_gpu_used;
#define TRAP 0x7000000000ull      /* a call to this address is a system call */
static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER;
static __attribute__((aligned(16384))) uint32_t trap_page[4096];

typedef struct { uc_engine *uc; uint64_t *tsd; bool left, crashed, moved; int crash_sig; uint64_t next_pc; } emu;

static uint64_t get(uc_engine *u, int r) { uint64_t v = 0; uc_reg_read(u, r, &v); return v; }
static void set(uc_engine *u, int r, uint64_t v) { uc_reg_write(u, r, &v); }

static int xreg(int i) { return i < 29 ? UC_ARM64_REG_X0 + i : i == 29 ? UC_ARM64_REG_X29 : UC_ARM64_REG_X30; }

bool hb_port_load(hb_program *p)
{
    FILE *f = fopen(p->dylib_path, "rb");
    if (!f) { snprintf(p->error, sizeof p->error, "cannot open %s", p->dylib_path); return false; }
    fseek(f, 0, SEEK_END);
    size_t size = (size_t)ftell(f);
    rewind(f);
    uint8_t *file = calloc(1, size + 1);
    if (fread(file, 1, size, f) != size || size < 4096) { fclose(f); free(file); snprintf(p->error, sizeof p->error, "unreadable"); return false; }
    fclose(f);
    uint32_t ncmds; memcpy(&ncmds, file + 16, 4);
    uint8_t *c = file + 32;
    for (uint32_t i = 0; i < ncmds; i++) {
        uint32_t cmd, sz; memcpy(&cmd, c, 4); memcpy(&sz, c + 4, 4);
        if (cmd == 0x19) {
            uint64_t v[4]; memcpy(v, c + 24, 32);
            if (!strcmp((char *)c + 8, "__HOS_X")) p->code = file + v[2];
            if (!strcmp((char *)c + 8, "__HOS_W")) { p->data = file + v[2]; p->data_len = v[3] < v[1] ? v[3] : v[1]; }
        }
        c += sz;
    }
    if (!p->data) { snprintf(p->error, sizeof p->error, "not converted"); return false; }
    memcpy(&p->info, p->data, sizeof p->info);
    p->code_size = p->info.code_size;
    p->span = p->info.span;
    for (int i = 0; i < 4096; i++) trap_page[i] = 0xd65f03c0;
    return true;
}

bool hb_port_place(const hb_program *p, uint8_t *at)
{
    if (mmap(at, p->code_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) == MAP_FAILED) return false;
    memcpy(at, p->code, p->code_size);
    return !mprotect(at, p->code_size, PROT_READ);
}

void hb_port_slots(hb_manifest *m) { m->syscall_fn = TRAP; m->tp_offset = 40 * 8; }

bool hb_port_writable(uint64_t at)
{
    FILE *f = fopen("/proc/self/maps", "r");
    char line[600], r, w;
    unsigned long lo, hi;
    bool yes = false;
    while (fgets(line, sizeof line, f)) if (sscanf(line, "%lx-%lx %c%c", &lo, &hi, &r, &w) == 4 && at >= lo && at < hi) yes = w == 'w';
    fclose(f);
    return yes;
}

typedef struct { int n; struct { uint64_t at, len; int prot; uint8_t *copy; } part[64]; } saved_memory;

void *hb_port_save(uint64_t at, uint64_t len)
{
    saved_memory *s = calloc(1, sizeof *s);
    FILE *f = fopen("/proc/self/maps", "r");
    char line[600], r, w;
    unsigned long lo, hi;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%lx-%lx %c%c", &lo, &hi, &r, &w) != 4) continue;
        if (lo < at) lo = at;
        if (hi > at + len) hi = at + len;
        if (lo >= hi || s->n == 64) continue;
        int i = s->n++;
        s->part[i].at = lo, s->part[i].len = hi - lo, s->part[i].prot = r != 'r' ? PROT_NONE : w == 'w' ? PROT_READ | PROT_WRITE : PROT_READ;
        if (r == 'r') { s->part[i].copy = malloc(hi - lo); memcpy(s->part[i].copy, (void *)lo, hi - lo); }
    }
    fclose(f);
    return s;
}

void hb_port_restore(void *saved, uint64_t at, uint64_t len)
{
    saved_memory *s = saved;
    (void)at; (void)len;
    for (int i = 0; i < s->n; i++) {
        void *p = (void *)s->part[i].at;
        mmap(p, s->part[i].len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
        if (s->part[i].copy) memcpy(p, s->part[i].copy, s->part[i].len);
        mprotect(p, s->part[i].len, s->part[i].prot);
        free(s->part[i].copy);
    }
    free(s);
}

/* Memory appears in the emulator when the program first touches it, at the address it has here. */
static bool on_unmapped(uc_engine *u, uc_mem_type type, uint64_t addr, int size, int64_t v, void *arg)
{
    (void)size; (void)v;
    hb_thread *t = arg;
    hb_memory *m = t->proc->mem;
    uint64_t page = addr & ~4095ull, lo = 0, len = 0;
    int prot = 3;
    pthread_mutex_lock(&hb_lock);
    const hb_module *in = hb_module_at(m, addr);
    if (in) {
        bool code = addr < in->at + in->program->code_size;
        lo = code ? in->at : in->at + in->program->code_size;
        len = code ? in->program->code_size : in->program->span - in->program->code_size;
        prot = code ? 5 : 3;
    } else
        for (int i = 0; i < m->nregions; i++)
            if (addr >= m->regions[i].at && addr < m->regions[i].at + m->regions[i].len) {
                uint64_t hi = m->regions[i].at + m->regions[i].len;
                lo = m->regions[i].at;
                for (int k = 0; k < m->nmodules; k++) {
                    uint64_t a = m->modules[k].at, b = a + m->modules[k].program->span;
                    if (b <= addr && b > lo) lo = b;
                    if (a > addr && a < hi) hi = a;
                }
                len = hi - lo;
            }
    pthread_mutex_unlock(&hb_lock);
    if (type == UC_MEM_FETCH_PROT) {            /* a library now lies where there was data before */
        (void)page;
        return false;
    }
    /* What the graphics library answers with lies in its own memory (the name of the processor, for one). */
    if (!len && type == UC_MEM_READ_UNMAPPED && hb_gpu_used) {
        FILE *f = fopen("/proc/self/maps", "r");
        char line[600], r;
        unsigned long a, b;
        while (fgets(line, sizeof line, f)) if (sscanf(line, "%lx-%lx %c", &a, &b, &r) == 3 && addr >= a && addr < b && r == 'r') { lo = page; len = 4096; prot = 1; }
        fclose(f);
    }
    uint64_t sc = (uint64_t)hb_screen;
    if (!len && sc && addr >= sc && addr < sc + 2ull * HB_SCREEN_W * HB_SCREEN_H * 4) { lo = page; len = 4096; }
    if (len) {
        if (!uc_mem_map_ptr(u, lo, len, (uint32_t)prot, (void *)lo)) return true;
        for (uint64_t at = page; at < page + 4096; at += 4096) {
            uc_mem_unmap(u, at, 4096);
            if (!uc_mem_map_ptr(u, at, 4096, (uint32_t)prot, (void *)at)) return true;
        }
    }
    if (type == UC_MEM_FETCH_UNMAPPED) {        /* a real iPhone ends the whole app here (handle_user_abort in Apple's kernel) */
        printf("the program ran code at %#lx, where there is none: iOS would have closed the app\n", addr);
        exit(9);
    }
    if (getenv("HB_TRACE")) {
        fprintf(stderr, "bad access %d at %#lx pc %#lx lr %#lx\n", type, addr, get(u, UC_ARM64_REG_PC), get(u, UC_ARM64_REG_X30));
        for (int i = 0; i < 31; i++) fprintf(stderr, "x%d=%#lx%s", i, get(u, xreg(i)), i % 6 == 5 ? "\n" : " ");
        fprintf(stderr, "\nmapped here: %d, found len %#lx\n", hb_region_owned(m, page, 4096), len);
        for (int i = 0; i < m->nmodules; i++) fprintf(stderr, "  %#lx +%#lx (code %#lx) %s\n", m->modules[i].at, m->modules[i].program->span, m->modules[i].program->code_size, m->modules[i].program->guest_path);
    }
    return false;
}

static void set_all(uc_engine *u, const hb_ctx *c)
{
    for (int i = 0; i < 31; i++) set(u, xreg(i), c->x[i]);
    set(u, UC_ARM64_REG_X18, 0);
    for (int i = 0; i < 32; i++) uc_reg_write(u, UC_ARM64_REG_Q0 + i, c->q[i]);
    set(u, UC_ARM64_REG_SP, c->sp);
}

/* The program changed what lies in this range: forget what the emulator knew about it. */
static void renew(uc_engine *u, uint64_t at, uint64_t len)
{
    uc_mem_region *r;
    uint32_t n;
    uint64_t end = at + ((len + HB_PAGE - 1) & ~(uint64_t)(HB_PAGE - 1));
    if (uc_mem_regions(u, &r, &n)) return;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t lo = r[i].begin > at ? r[i].begin : at, hi = r[i].end + 1 < end ? r[i].end + 1 : end;
        if (lo < hi) { uc_ctl_remove_cache(u, lo, hi); uc_mem_unmap(u, lo, hi - lo); }
    }
    uc_free(r);
}

static void on_trap(uc_engine *u, uint64_t addr, uint32_t size, void *arg)
{
    (void)size;
    if (addr != TRAP) return;
    hb_thread *t = arg;
    emu *e = t->port;
    hb_frame *f = (hb_frame *)get(u, UC_ARM64_REG_X0);
    uint64_t nr = f->x[8], a0 = f->x[0], a1 = f->x[1], a2 = f->x[2];
    pthread_mutex_unlock(&turn);
    t->in_host = true;
    hb_frame *other = NULL;
    static _Thread_local hb_ctx c;
    hb_next n = hb_syscall_body(f, &other, &c);
    t->in_host = false;
    pthread_mutex_lock(&turn);
    if (getenv("HB_TRACE")) fprintf(stderr, "[%d/%d] %lu(%#lx, %#lx, %#lx) = %#lx%s\n", t->proc->pid, t->tid, nr, a0, a1, a2, n == HB_GO_AWAY ? 0 : f->x[0], n == HB_GO_CTX ? " signal" : "");
    if (e->left || n == HB_GO_AWAY || t->proc->dying) { e->left = true; uc_emu_stop(u); return; }
    if (n != HB_GO_CTX && (int64_t)f->x[0] >= 0) {
        if (nr == 215) renew(u, a0, a1);
        if (nr == 222) renew(u, f->x[0], a1);
        if (nr == 216) { renew(u, a0, a1); renew(u, f->x[0], a2); }
    }
    if (n == HB_GO_CTX) {
        set_all(u, &c);
        e->moved = true, e->next_pc = c.pc;
        uc_emu_stop(u);
        return;
    }
    /* A real C function may leave anything in these. */
    uint64_t junk = 0xdeadbeefdeadbeef, q[2] = { junk, junk };
    for (int r = 0; r <= 17; r++) set(u, xreg(r), junk);
    for (int r = 0; r < 32; r++) uc_reg_write(u, UC_ARM64_REG_Q0 + r, q);
    uint32_t flags = 0xf0000000; uc_reg_write(u, UC_ARM64_REG_NZCV, &flags);
    if (n == HB_GO_FRAME) {
        set(u, UC_ARM64_REG_SP, (uint64_t)other);
        e->moved = true, e->next_pc = hb_trampoline_tail(other);
        uc_emu_stop(u);
    }
}

/* HB_BLOCKS=<file>: where every piece of code that ran was, for finding out how a program came to a decision. */
static FILE *blocks;
static void on_block(uc_engine *u, uint64_t addr, uint32_t size, void *arg)
{
    (void)size;
    hb_thread *t = arg;
    const hb_module *m = t->proc->mem ? hb_module_at(t->proc->mem, addr) : NULL;
    if (m) fprintf(blocks, "%d %s %lx %lx\n", t->tid, strrchr(m->program->guest_path, '/') + 1, addr - m->at, get(u, UC_ARM64_REG_X0));
}

static void on_exception(uc_engine *u, uint32_t no, void *arg)
{
    emu *e = ((hb_thread *)arg)->port;
    e->crashed = true;
    e->crash_sig = no == 7 ? 5 : 4;     /* EXCP_BKPT, otherwise an instruction it cannot run */
    uc_emu_stop(u);
}

bool hb_port_thread_begin(hb_thread *t)
{
    emu *e = calloc(1, sizeof *e);
    t->port = e;
    if (posix_memalign((void **)&e->tsd, 4096, 4096)) return false;
    memset(e->tsd, 0, 4096);
    return true;
}

void hb_port_thread_end(hb_thread *t) { emu *e = t->port; free(e->tsd); free(e); }
void hb_port_set_tls(hb_thread *t, uint64_t tls) { ((emu *)t->port)->tsd[40] = tls; }

uint64_t hb_port_get_tls(hb_thread *t) { return ((emu *)t->port)->tsd[40]; }

#define CHECK(x) do { uc_err e_ = (x); if (e_) { fprintf(stderr, "%s: %s\n", #x, uc_strerror(e_)); abort(); } } while (0)

void hb_port_enter(hb_thread *t, const hb_ctx *c)
{
    emu *e = t->port;
    e->left = e->crashed = false;
    pthread_mutex_lock(&turn);
    CHECK(uc_open(UC_ARCH_ARM64, UC_MODE_ARM, &e->uc));
    uc_engine *u = e->uc;
    CHECK(uc_ctl_set_cpu_model(u, UC_CPU_ARM64_MAX));
    CHECK(uc_mem_map_ptr(u, TRAP, 16384, UC_PROT_READ | UC_PROT_EXEC, trap_page));
    CHECK(uc_mem_map_ptr(u, (uint64_t)e->tsd, 4096, 3, e->tsd));
    set(u, UC_ARM64_REG_TPIDRRO_EL0, (uint64_t)e->tsd + 3);     /* the low bits hold a CPU number on real devices */
    set(u, UC_ARM64_REG_TPIDR_EL0, 0x1234);                     /* iOS changes this register under us: nothing may rely on it */
    uint32_t fp = 3 << 20; CHECK(uc_reg_write(u, UC_ARM64_REG_CPACR_EL1, &fp));
    set_all(u, c);
    uc_hook h1, h2, h3;
    CHECK(uc_hook_add(u, &h1, UC_HOOK_CODE, on_trap, t, TRAP, TRAP + 16));
    CHECK(uc_hook_add(u, &h2, UC_HOOK_MEM_UNMAPPED | UC_HOOK_MEM_FETCH_PROT, on_unmapped, t, 1, 0));
    CHECK(uc_hook_add(u, &h3, UC_HOOK_INTR, on_exception, t, 1, 0));
    uc_hook h4;
    if (getenv("HB_BLOCKS")) { if (!blocks) blocks = fopen(getenv("HB_BLOCKS"), "w"); CHECK(uc_hook_add(u, &h4, UC_HOOK_BLOCK, on_block, t, 1, 0)); }
    uint64_t pc = c->pc;
    while (!e->left && !t->proc->dying) {
        uc_err r = uc_emu_start(u, pc, 0, 0, 20000);
        if (e->left || t->proc->dying) break;
        if (e->moved && !r) { e->moved = false; pc = e->next_pc; continue; }
        if (r || e->crashed) {
            if (getenv("HB_TRACE")) fprintf(stderr, "stopped: %s pc %#lx\n", uc_strerror(r), get(u, UC_ARM64_REG_PC));
            pthread_mutex_unlock(&turn);
            hb_crash(e->crashed ? e->crash_sig : r == UC_ERR_INSN_INVALID ? 4 : 11);
            pthread_mutex_lock(&turn);
            break;
        }
        pc = get(u, UC_ARM64_REG_PC);
        pthread_mutex_unlock(&turn);
        sched_yield();
        pthread_mutex_lock(&turn);
    }
    uc_close(u);
    pthread_mutex_unlock(&turn);
}

void hb_port_leave(hb_thread *t) { ((emu *)t->port)->left = true; }
/* The slice loop looks at proc->dying by itself; a blocked call needs the signal. */
void hb_port_interrupt(hb_thread *t) { pthread_kill(t->host, SIGUSR2); }
