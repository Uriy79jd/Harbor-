/*
 * The port to Apple hardware: loading converted programs, making independent copies of them, and entering and leaving their code.
 *
 * A program's code has to stay in signed pages. Every running program still needs its own data next to its own code, so an instance is
 * a second view of the signed code pages (vm_remap, which keeps them signed and executable) with fresh data pages in between.
 */
#if defined(__APPLE__) && defined(__aarch64__)
#include "harbor_internal.h"

#include <dlfcn.h>
#include <errno.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

void hb_enter(const hb_ctx *c, volatile uint64_t *saved_sp);
void hb_leave_to(uint64_t saved_sp) __attribute__((noreturn));
void hb_call_on(uint64_t sp, void (*fn)(void *), void *arg);

static pthread_key_t tls_key;   /* where a program thread's own register lives; the stubs read it straight from the thread's data block */
static bool tls_ok;
static struct sigaction old_actions[32];
static const int fatal[] = { SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE };

static uint8_t *thread_block(void)
{
    uint64_t b;
    __asm__ volatile("mrs %0, tpidrro_el0" : "=r"(b));
    return (uint8_t *)(b & ~7ull);
}

/* ---- signals: stopping a thread, and catching a crash in a program without losing the app ---- */

static void leave_from_signal(ucontext_t *uc, hb_thread *t)
{
    arm_thread_state64_set_pc_fptr(uc->uc_mcontext->__ss, (void *)hb_leave_to);
    uc->uc_mcontext->__ss.__x[0] = t->saved_sp;
}

static void on_nudge(int sig, siginfo_t *info, void *ctx)
{
    (void)sig; (void)info;
    hb_thread *t = hb_self;
    if (t && !t->in_host && t->saved_sp && t->proc->dying) leave_from_signal(ctx, t);
    /* Otherwise a blocked call in our own code has just been interrupted, and will notice by itself. */
}

static void on_crash(int sig, siginfo_t *info, void *ctx)
{
    hb_thread *t = hb_self;
    if (t && !t->in_host && t->saved_sp) {
        t->in_host = true;
        ucontext_t *uc = ctx;
        const hb_program *p = t->proc->mem->program;
        uint64_t image = (uint64_t)t->proc->mem->image, pc = (uint64_t)arm_thread_state64_get_pc(uc->uc_mcontext->__ss) - image;
        uint64_t lr = (uint64_t)arm_thread_state64_get_lr(uc->uc_mcontext->__ss) - image;
        /* In our own checked jump, the interesting place is where the jump came from. */
        if (pc < p->seg[0].len) hb_say("[harbor] bad jump to %p, last call from %#llx in %s\n", info->si_addr, (unsigned long long)lr, p->guest_path);
        else if (pc < p->span) hb_say("[harbor] at %#llx in %s, address %p\n", (unsigned long long)pc, p->guest_path, info->si_addr);
        hb_crash(sig == SIGBUS ? 7 : sig);
        leave_from_signal(uc, t);
        return;
    }
    /* Ours, not a program's: let it be the real crash it is. */
    if (sig < 32) sigaction(sig, &old_actions[sig], NULL);
}

static void setup(void)
{
    if (pthread_key_create(&tls_key, NULL)) return;
    static int probe;
    pthread_setspecific(tls_key, &probe);
    /* The stubs reach the slot without a call, so make sure it is where they will look on this version of iOS. */
    tls_ok = *(void **)(thread_block() + (size_t)tls_key * 8) == &probe;
    pthread_setspecific(tls_key, NULL);

    struct sigaction sa = { .sa_sigaction = on_nudge, .sa_flags = SA_SIGINFO | SA_ONSTACK };
    sigfillset(&sa.sa_mask);
    sigaction(SIGUSR2, &sa, NULL);
    sa.sa_sigaction = on_crash;
    for (size_t i = 0; i < sizeof fatal / sizeof *fatal; i++) sigaction(fatal[i], &sa, &old_actions[fatal[i]]);
}

/* ---- programs ---- */

bool hb_port_load(const char *path, hb_program *p, char *err, size_t errlen)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, setup);
#define FAIL(...) do { snprintf(err, errlen, __VA_ARGS__); return false; } while (0)
    if (!tls_ok) FAIL("this iOS version keeps thread data somewhere new, and Harbor needs an update for it");
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) FAIL("iOS would not load it: %s", dlerror());
    hb_manifest *m = dlsym(lib, "harbor_manifest");
    Dl_info info;
    if (!m || m->magic != HB_MAGIC || !dladdr(m, &info)) FAIL("it was not made by Harbor's converter");
    const struct mach_header_64 *h = info.dli_fbase;
    p->file_base = info.dli_fbase;
    p->manifest_off = (uint64_t)((uint8_t *)m - p->file_base);
    const struct load_command *lc = (const void *)(h + 1);
    for (uint32_t i = 0; i < h->ncmds; i++, lc = (const void *)((const uint8_t *)lc + lc->cmdsize)) {
        const struct segment_command_64 *s = (const void *)lc;
        if (lc->cmd != LC_SEGMENT_64 || !strcmp(s->segname, "__LINKEDIT")) continue;
        if (p->nseg == 12) FAIL("it has too many segments");
        hb_seg *g = &p->seg[p->nseg++];
        *g = (hb_seg){ s->vmaddr, s->vmsize, s->initprot, NULL };
        if (s->initprot & VM_PROT_WRITE) {
            if (!(g->pristine = malloc(s->vmsize))) FAIL("not enough memory");
            memcpy(g->pristine, p->file_base + s->vmaddr, s->vmsize);
        }
        if (s->vmaddr + s->vmsize > p->span) p->span = s->vmaddr + s->vmsize;
    }
    return true;
}

uint8_t *hb_port_instance(const hb_program *p)
{
    vm_address_t at = 0;
    if (vm_allocate(mach_task_self(), &at, p->span, VM_FLAGS_ANYWHERE)) { errno = ENOMEM; return NULL; }
    for (int i = 0; i < p->nseg; i++) {
        const hb_seg *s = &p->seg[i];
        if (s->pristine) { memcpy((uint8_t *)at + s->off, s->pristine, s->len); continue; }
        vm_address_t to = at + s->off;
        vm_prot_t cur = 0, max = 0;
        kern_return_t k = vm_remap(mach_task_self(), &to, s->len, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(),
                                   (vm_address_t)p->file_base + s->off, FALSE, &cur, &max, VM_INHERIT_SHARE);
        if (k || (cur & s->prot) != s->prot) {
            hb_say("[harbor] iOS would not share the program's code pages (%d, protection %d)\n", k, cur);
            vm_deallocate(mach_task_self(), at, p->span);
            errno = EPERM;
            return NULL;
        }
    }
    hb_manifest *m = (hb_manifest *)((uint8_t *)at + p->manifest_off);
    extern void hb_syscall(hb_frame *f);
    m->syscall_fn = (uint64_t)hb_syscall;
    m->tp_offset = (uint64_t)tls_key * 8;
    return (uint8_t *)at;
}

void hb_port_free_instance(const hb_program *p, uint8_t *image) { vm_deallocate(mach_task_self(), (vm_address_t)image, p->span); }

/* ---- running ---- */

bool hb_port_thread_begin(hb_thread *t)
{
    stack_t s = { .ss_size = 65536 };
    if (!(s.ss_sp = malloc(s.ss_size))) return false;
    t->port = s.ss_sp;
    /* A thread starts with its creator's blocked signals, and an app's threads can have ours blocked. */
    sigset_t ours;
    sigemptyset(&ours);
    sigaddset(&ours, SIGUSR2);
    for (size_t i = 0; i < sizeof fatal / sizeof *fatal; i++) sigaddset(&ours, fatal[i]);
    pthread_sigmask(SIG_UNBLOCK, &ours, NULL);
    return !sigaltstack(&s, NULL);
}

void hb_port_thread_end(hb_thread *t)
{
    stack_t off = { .ss_flags = SS_DISABLE };
    sigaltstack(&off, NULL);
    free(t->port);
}

void hb_port_set_tls(hb_thread *t, uint64_t tls) { (void)t; pthread_setspecific(tls_key, (void *)tls); }

uint64_t hb_port_get_tls(hb_thread *t) { (void)t; return (uint64_t)pthread_getspecific(tls_key); }

/* Our own code runs with in_host set. It is cleared last on the way in and set first on the way out. */
void hb_port_enter(hb_thread *t, const hb_ctx *c)
{
    t->saved_sp = 0;
    t->in_host = false;
    hb_enter(c, &t->saved_sp);
    t->in_host = true;
    t->saved_sp = 0;
}

void hb_port_leave(hb_thread *t) { hb_leave_to(t->saved_sp); }

static void body(void *f)
{
    hb_syscall_body(f);
    if (hb_self->proc->dying) hb_port_leave(hb_self);
}

/* Every system call of every program arrives here, on the program's stack. */
void hb_syscall(hb_frame *f)
{
    hb_thread *t = hb_self;
    t->in_host = true;
    hb_call_on((t->saved_sp - 64) & ~15ull, body, f);
    t->in_host = false;
    /* A nudge that came while in_host was set did nothing, so look once more now that it is clear. */
    if (t->proc->dying) { t->in_host = true; hb_port_leave(t); }
}

void hb_port_interrupt(hb_thread *t) { pthread_kill(t->host, SIGUSR2); }

/* The stub that made the call ends with a branch back into the program; that is where a new thread carries on. */
uint64_t hb_port_resume_pc(const hb_frame *f)
{
    const uint32_t *b = (const uint32_t *)f->x[30] + 1;
    return (uint64_t)b + (uint64_t)((int64_t)((uint64_t)*b << 38) >> 36);
}
#endif
