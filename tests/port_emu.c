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

#define TRAP 0x7000000000ull      /* a call to this address is a system call */
static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER;
static __attribute__((aligned(16384))) uint32_t trap_page[4096];

typedef struct { uc_engine *uc; uint64_t *tsd; bool left, crashed; int crash_sig; } emu;

static uint64_t get(uc_engine *u, int r) { uint64_t v = 0; uc_reg_read(u, r, &v); return v; }
static void set(uc_engine *u, int r, uint64_t v) { uc_reg_write(u, r, &v); }

static int xreg(int i) { return i < 29 ? UC_ARM64_REG_X0 + i : i == 29 ? UC_ARM64_REG_X29 : UC_ARM64_REG_X30; }

bool hb_port_load(const char *path, hb_program *p, char *err, size_t errlen)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errlen, "cannot open %s", path); return false; }
    uint8_t *file = calloc(1, 8 << 20);
    size_t n = fread(file, 1, 8 << 20, f);
    fclose(f);
    if (n < 4096) { snprintf(err, errlen, "too small"); return false; }
    uint32_t ncmds; memcpy(&ncmds, file + 16, 4);
    uint8_t *c = file + 32;
    uint64_t base_off[12];
    for (uint32_t i = 0; i < ncmds; i++) {
        uint32_t cmd, sz; memcpy(&cmd, c, 4); memcpy(&sz, c + 4, 4);
        if (cmd == 0x19 && strcmp((char *)c + 8, "__LINKEDIT")) {
            uint64_t v[4]; uint32_t prot; memcpy(v, c + 24, 32); memcpy(&prot, c + 60, 4);
            if (!strcmp((char *)c + 8, "__HSLOTS")) p->manifest_off = v[0];
            base_off[p->nseg] = v[2];
            hb_seg *s = &p->seg[p->nseg++];
            *s = (hb_seg){ v[0], v[1], (int)prot, calloc(1, v[1]) };
            memcpy(s->pristine, file + base_off[p->nseg - 1], v[3]);
            if (v[0] + v[1] > p->span) p->span = v[0] + v[1];
        }
        c += sz;
    }
    free(file);
    for (int i = 0; i < 4096; i++) trap_page[i] = 0xd65f03c0;
    return true;
}

uint8_t *hb_port_instance(const hb_program *p)
{
    uint8_t *raw = mmap(NULL, p->span + HB_PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (raw == MAP_FAILED) return NULL;
    uint8_t *at = (uint8_t *)(((uintptr_t)raw + HB_PAGE - 1) & ~(HB_PAGE - 1));
    if (at > raw) munmap(raw, (size_t)(at - raw));
    if (at < raw + HB_PAGE) munmap(at + p->span, (size_t)(raw + HB_PAGE - at));
    for (int i = 0; i < p->nseg; i++) memcpy(at + p->seg[i].off, p->seg[i].pristine, p->seg[i].len);
    hb_manifest *m = (hb_manifest *)(at + p->manifest_off);
    m->syscall_fn = TRAP;
    m->tp_offset = 40 * 8;
    return at;
}

void hb_port_free_instance(const hb_program *p, uint8_t *image) { munmap(image, p->span); }

/* Memory appears in the emulator when the program first touches it, at the address it has here. */
static bool on_unmapped(uc_engine *u, uc_mem_type type, uint64_t addr, int size, int64_t v, void *arg)
{
    (void)size; (void)v;
    hb_thread *t = arg;
    hb_memory *m = t->proc->mem;
    uint64_t image = (uint64_t)m->image, page = addr & ~4095ull, lo = 0, len = 0;
    int prot = 3;
    if (addr >= image && addr < image + m->program->span) {
        for (int i = 0; i < m->program->nseg; i++) {
            const hb_seg *s = &m->program->seg[i];
            if (addr - image >= s->off && addr - image < s->off + s->len) { lo = image + s->off; len = s->len; prot = s->prot; }
        }
    } else {
        pthread_mutex_lock(&hb_lock);
        for (int i = 0; i < m->nregions; i++)
            if (addr >= m->regions[i].at && addr < m->regions[i].at + m->regions[i].len) { lo = m->regions[i].at; len = m->regions[i].len; }
        pthread_mutex_unlock(&hb_lock);
        uint64_t sc = (uint64_t)hb_screen;
        if (!len && sc && addr >= sc && addr < sc + 2ull * HB_SCREEN_W * HB_SCREEN_H * 4) { lo = page; len = 4096; }
    }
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
    if (getenv("HB_TRACE")) fprintf(stderr, "bad access %d at %#lx pc %#lx\n", type, addr, get(u, UC_ARM64_REG_PC));
    return false;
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
    hb_syscall_body(f);
    t->in_host = false;
    pthread_mutex_lock(&turn);
    if (getenv("HB_TRACE")) fprintf(stderr, "[%d/%d] %lu(%#lx, %#lx, %#lx) = %#lx\n", t->proc->pid, t->tid, nr, a0, a1, a2, f->x[0]);
    if (e->left || t->proc->dying) { e->left = true; uc_emu_stop(u); return; }
    /* A real C function may leave anything in these. */
    uint64_t junk = 0xdeadbeefdeadbeef, q[2] = { junk, junk };
    for (int r = 0; r <= 17; r++) set(u, xreg(r), junk);
    for (int r = 0; r < 32; r++) uc_reg_write(u, UC_ARM64_REG_Q0 + r, q);
    uint32_t flags = 0xf0000000; uc_reg_write(u, UC_ARM64_REG_NZCV, &flags);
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
    CHECK(uc_mem_map_ptr(u, TRAP, 16384, UC_PROT_READ | UC_PROT_EXEC, trap_page));
    CHECK(uc_mem_map_ptr(u, (uint64_t)e->tsd, 4096, 3, e->tsd));
    set(u, UC_ARM64_REG_TPIDRRO_EL0, (uint64_t)e->tsd + 3);     /* the low bits hold a CPU number on real devices */
    set(u, UC_ARM64_REG_TPIDR_EL0, 0x1234);                     /* iOS changes this register under us: nothing may rely on it */
    uint32_t fp = 3 << 20; CHECK(uc_reg_write(u, UC_ARM64_REG_CPACR_EL1, &fp));
    for (int i = 0; i < 31; i++) set(u, xreg(i), c->x[i]);
    set(u, UC_ARM64_REG_X18, 0);
    for (int i = 0; i < 32; i++) uc_reg_write(u, UC_ARM64_REG_Q0 + i, c->q[i]);
    set(u, UC_ARM64_REG_SP, c->sp);
    uc_hook h1, h2, h3;
    CHECK(uc_hook_add(u, &h1, UC_HOOK_CODE, on_trap, t, TRAP, TRAP + 16));
    CHECK(uc_hook_add(u, &h2, UC_HOOK_MEM_UNMAPPED, on_unmapped, t, 1, 0));
    CHECK(uc_hook_add(u, &h3, UC_HOOK_INTR, on_exception, t, 1, 0));
    uint64_t pc = c->pc;
    while (!e->left && !t->proc->dying) {
        uc_err r = uc_emu_start(u, pc, 0, 0, 20000);
        if (e->left || t->proc->dying) break;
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

uint64_t hb_port_resume_pc(const hb_frame *f)
{
    const uint32_t *b = (const uint32_t *)f->x[30] + 1;
    return (uint64_t)b + (uint64_t)((int64_t)((uint64_t)*b << 38) >> 36);
}
