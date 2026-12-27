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
#include <fcntl.h>
#include <mach-o/loader.h>
#include <mach/mach.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

void hb_enter(const hb_ctx *c, volatile uint64_t *saved_sp);
void hb_leave_to(uint64_t saved_sp) __attribute__((noreturn));
void hb_call_on(uint64_t sp, void (*fn)(void *), void *arg);
void hb_jump(const hb_ctx *c) __attribute__((noreturn));
void hb_return_to(uint64_t sp, uint64_t pc) __attribute__((noreturn));
void hb_syscall(hb_frame *f);

static pthread_key_t tls_key;   /* where a program thread's own register lives; the stubs read it straight from the thread's data block */
static bool tls_ok;
static struct sigaction old_actions[32];
static const int fatal[] = { SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE };

/* Where a crash of Harbor itself is written down, so that it can be read after the app has gone. Nothing here may allocate or lock. */
static int note_fd = -1;
void hb_set_crash_note(const char *path) { note_fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600); }

static void put(const char *s) { if (write(note_fd >= 0 ? note_fd : 2, s, strlen(s)) < 0) return; }
static void put_hex(const char *name, uint64_t v)
{
    char b[24] = "0x0", *p = b + 23;
    *p = 0;
    do *--p = "0123456789abcdef"[v & 15]; while (v >>= 4);
    put(name), put("0x"), put(p);
}
static void put_place(const char *name, uint64_t pc)
{
    Dl_info i;
    put_hex(name, pc);
    if (dladdr((void *)(uintptr_t)pc, &i) && i.dli_fname) {
        const char *f = strrchr(i.dli_fname, '/');
        put(" "), put(f ? f + 1 : i.dli_fname);
        put_hex(" +", pc - (uint64_t)i.dli_fbase);
        if (i.dli_sname) put(" "), put(i.dli_sname), put_hex(" +", pc - (uint64_t)i.dli_saddr);
    }
    put("\n");
}
static bool readable(uint64_t at)
{
    vm_size_t got = 0;
    uint64_t two[2];
    return !(at & 7) && !vm_read_overwrite(mach_task_self(), at, 16, (vm_address_t)two, &got) && got == 16;
}

static void write_note(int sig, const siginfo_t *info, const ucontext_t *uc, const hb_thread *t)
{
    const _STRUCT_ARM_THREAD_STATE64 *r = &uc->uc_mcontext->__ss;
    static volatile bool started;
    if (started) for (;;) pause();          /* one is enough; the first thread's death ends the app */
    started = true;
    sigset_t these;                         /* if this goes wrong too, let it end rather than hang */
    sigemptyset(&these);
    for (size_t i = 0; i < sizeof fatal / sizeof *fatal; i++) { sigaddset(&these, fatal[i]); sigaction(fatal[i], &(struct sigaction){ .sa_handler = SIG_DFL }, NULL); }
    pthread_sigmask(SIG_UNBLOCK, &these, NULL);
    put("\nHARBOR ITSELF CRASHED\n");
    put_hex("signal ", (uint64_t)sig), put_hex(" code ", (uint64_t)info->si_code), put_hex(" address ", (uint64_t)info->si_addr);
    put_hex(" esr ", uc->uc_mcontext->__es.__esr);
    put_hex(" thread ", (uint64_t)t), put("\n");
    if (t && readable((uint64_t)t) && readable((uint64_t)&t->last_call)) {
        put_hex("call ", t->last_call), put_hex(" in_host ", t->in_host), put_hex(" saved_sp ", t->saved_sp), put_hex(" program ", (uint64_t)t->proc);
        if (readable((uint64_t)t->proc)) put_hex(" pid ", (uint64_t)t->proc->pid);
        put("\n");
    }
    put_place("pc ", (uint64_t)arm_thread_state64_get_pc(*r));
    put_place("lr ", (uint64_t)arm_thread_state64_get_lr(*r));
    put_hex("sp ", (uint64_t)arm_thread_state64_get_sp(*r)), put("\n");
    for (int i = 0; i < 29; i++) put(i % 4 ? " " : i ? "\n" : ""), put_hex("", r->__x[i]);
    put("\n");
    uint64_t fp = (uint64_t)arm_thread_state64_get_fp(*r);
    for (int i = 0; i < 24 && readable(fp); i++) {
        const uint64_t *f = (const uint64_t *)fp;
        put_place("  ", f[1] & 0x7fffffffffull);
        if (f[0] <= fp && i) break;
        fp = f[0];
    }
}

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
        uint64_t pc = (uint64_t)arm_thread_state64_get_pc(uc->uc_mcontext->__ss), lr = (uint64_t)arm_thread_state64_get_lr(uc->uc_mcontext->__ss);
        const hb_module *m = t->proc->mem ? hb_module_at(t->proc->mem, pc) : NULL, *from = t->proc->mem ? hb_module_at(t->proc->mem, lr) : NULL;
        /* In our own checked jump, the interesting place is where the jump came from. */
        if (m) hb_say("[harbor] at %#llx in %s, address %p\n", (unsigned long long)(pc - m->at), m->program->guest_path, info->si_addr);
        if (from) hb_say("[harbor] called from %#llx in %s\n", (unsigned long long)(lr - from->at), from->program->guest_path);
        hb_crash(sig == SIGBUS ? 7 : sig);
        leave_from_signal(uc, t);
        return;
    }
    /* Ours, not a program's: let it be the real crash it is. */
    write_note(sig, info, ctx, t);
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

bool hb_port_load(hb_program *p)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, setup);
#define FAIL(...) do { snprintf(p->error, sizeof p->error, __VA_ARGS__); return false; } while (0)
    if (!tls_ok) FAIL("this iOS version keeps thread data somewhere new, and Harbor needs an update for it");
    void *lib = dlopen(p->dylib_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) FAIL("iOS would not load it: %s", dlerror());
    hb_manifest *m = dlsym(lib, "harbor_manifest");
    Dl_info info;
    if (!m || m->magic != HB_MAGIC || !dladdr(m, &info)) FAIL("it was not made by this version of Harbor's converter");
    p->info = *m;
    p->code = (const uint8_t *)m + m->base_delta;
    p->code_size = m->code_size;
    p->span = m->span;
    const struct mach_header_64 *h = info.dli_fbase;
    const struct load_command *lc = (const void *)(h + 1);
    for (uint32_t i = 0; i < h->ncmds; i++, lc = (const void *)((const uint8_t *)lc + lc->cmdsize)) {
        const struct segment_command_64 *s = (const void *)lc;
        if (lc->cmd == LC_SEGMENT_64 && !strcmp(s->segname, "__HOS_W")) p->data_len = s->filesize < s->vmsize ? s->filesize : s->vmsize;
    }
    if (!(p->data = malloc(p->data_len))) FAIL("not enough memory");
    memcpy(p->data, m, p->data_len);
    return true;
}

bool hb_port_place(const hb_program *p, uint8_t *at)
{
    vm_address_t to = (vm_address_t)at;
    vm_prot_t cur = 0, max = 0;
    kern_return_t k = vm_remap(mach_task_self(), &to, p->code_size, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(),
                               (vm_address_t)p->code, FALSE, &cur, &max, VM_INHERIT_SHARE);
    if (!k && (cur & 5) == 5) return true;
    hb_say("[harbor] iOS would not share the code of %s (%d, protection %d)\n", p->guest_path, k, cur);
    return false;
}

void hb_port_slots(hb_manifest *m)
{
    m->syscall_fn = (uint64_t)hb_syscall;
    m->tp_offset = (uint64_t)tls_key * 8;
}

bool hb_port_writable(uint64_t at)
{
    vm_address_t a = (vm_address_t)at;
    vm_size_t len;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t n = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object = MACH_PORT_NULL;
    return !vm_region_64(mach_task_self(), &a, &len, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &n, &object) && a <= at &&
           info.protection & VM_PROT_WRITE;
}

/* Copies that share their pages until one side writes: quick, whatever the size. */
void *hb_port_save(uint64_t at, uint64_t len)
{
    vm_address_t to = 0;
    vm_prot_t cur = 0, max = 0;
    kern_return_t k = vm_remap(mach_task_self(), &to, len, 0, VM_FLAGS_ANYWHERE, mach_task_self(), at, TRUE, &cur, &max, VM_INHERIT_COPY);
    if (k) hb_say("[harbor] could not put memory aside (%d)\n", k);
    return k ? NULL : (void *)to;
}

void hb_port_restore(void *saved, uint64_t at, uint64_t len)
{
    if (!saved) return;
    vm_address_t to = at;
    vm_prot_t cur = 0, max = 0;
    kern_return_t k = vm_remap(mach_task_self(), &to, len, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(), (vm_address_t)saved, FALSE,
                               &cur, &max, VM_INHERIT_COPY);
    if (k) hb_say("[harbor] could not put memory back (%d)\n", k);
    vm_deallocate(mach_task_self(), (vm_address_t)saved, len);
}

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

void hb_port_leave(hb_thread *t) { t->in_host = true; hb_leave_to(t->saved_sp); }

static void body(void *arg)
{
    hb_thread *t = hb_self;
    hb_frame *f = arg, *other = NULL;
    hb_ctx c;
    hb_next n = hb_syscall_body(f, &other, &c);
    if (n == HB_GO_AWAY) hb_port_leave(t);
    if (n == HB_GO_ON) return;
    t->in_host = false;
    if (t->proc->dying) hb_port_leave(t);
    if (n == HB_GO_CTX) hb_jump(&c);
    hb_return_to((uint64_t)other, hb_trampoline_tail(other));
}

/* Every system call of every program arrives here, on the program's stack. */
void hb_syscall(hb_frame *f)
{
    hb_thread *t = hb_self;
    t->in_host = true;
    hb_call_on((t->saved_sp - 64) & ~15ull, body, f);
    t->in_host = false;
    /* A nudge that came while in_host was set did nothing, so look once more now that it is clear. */
    if (t->proc->dying) hb_port_leave(t);
}

void hb_port_interrupt(hb_thread *t) { pthread_kill(t->host, SIGUSR2); }
#endif
