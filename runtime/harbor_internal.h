/* Shared by the stand-in kernel (harbor_kernel.c, harbor_calls.c) and the two ports: Apple hardware, and the test emulator. */
#ifndef HARBOR_INTERNAL_H
#define HARBOR_INTERNAL_H
#include "harbor.h"
#include <pthread.h>
#include <stdlib.h>
#ifdef __APPLE__
static inline bool hb_random(void *p, size_t n) { arc4random_buf(p, n); return true; }      /* iOS keeps getentropy to itself */
#else
#include <sys/random.h>
static inline bool hb_random(void *p, size_t n) { return getrandom(p, n, 0) == (ssize_t)n; }
#endif

/* What the trampoline saves; the layout is fixed by tools/trampoline.S. */
typedef struct {
    uint64_t x[31];
    uint64_t nzcv, fpcr, fpsr;
    __attribute__((aligned(16))) uint8_t q[32][16];
} hb_frame;

/* The first bytes of the __HSLOTS segment, written by tools/elf2dylib.py. */
typedef struct {
    uint64_t magic, syscall_fn, tp_offset;
    int64_t base_delta;                 /* where the program's address 0 is, from this struct */
    uint64_t entry, phdr, phnum, image_size, n_svc, n_tls;
} hb_manifest;
#define HB_MAGIC 0x3130524F42524148ull

/* Where a thread starts or continues. The layout is used by harbor_enter.S. */
typedef struct {
    uint64_t x[31], sp, pc, pad;
    uint8_t q[32][16];
} hb_ctx;

/* A program as loaded from its file: never run itself, only copied from. */
typedef struct { uint64_t off, len; int prot; uint8_t *pristine; } hb_seg;      /* prot: 1 read, 3 read-write, 5 read-execute */
typedef struct {
    char guest_path[128];
    uint8_t *file_base;                 /* where the loaded file is */
    uint64_t span, manifest_off;
    int nseg;
    hb_seg seg[12];
} hb_program;

typedef struct { uint64_t at, len; } hb_region;

/* One program's memory. A program being started briefly shares its parent's. */
typedef struct {
    int refs;
    const hb_program *program;
    uint8_t *image;                     /* this instance's own copy of the program */
    hb_region *regions;                 /* everything it mapped */
    int nregions, capregions;
    uint8_t *brk_base, *brk_now, *brk_end;
} hb_memory;

typedef struct hb_process {
    int pid, ppid;
    hb_memory *mem;
    int fds[256];                       /* the program's file numbers -> ours; -1 is free, others below -1 are special */
    uint8_t cloexec[256];
    int nthreads;
    bool dying, zombie, reaped, vfork_child, stopping;
    int status;                         /* as wait() reports it */
    struct hb_process *next;
} hb_process;

typedef struct hb_thread {
    hb_process *proc;
    int tid;
    pthread_t host;
    hb_ctx start;
    uint64_t tls, clear_tid;
    uint64_t unmap_at, unmap_len;       /* a thread's own stack, given back only once nothing stands on it */
    hb_memory *exec_mem;                /* set by execve: the program to continue as */
    volatile bool in_host;              /* executing our code, not the program's */
    volatile uint64_t saved_sp;
    void *port;
    struct hb_thread *next;
} hb_thread;

extern pthread_mutex_t hb_lock;
extern pthread_cond_t hb_children;      /* a process ended, or let go of its parent */
extern char hb_root[1024];
extern hb_output_fn hb_out;
extern void *hb_out_user;
extern _Thread_local hb_thread *hb_self;

enum { HB_FD_FREE = -1, HB_FD_OUTPUT = -2, HB_FD_EMPTY = -3, HB_FD_SCREEN = -4 };
#define HB_PAGE 16384ull

/* harbor_calls.c */
int64_t hb_dispatch(hb_frame *f);
void hb_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void hb_futex_wake_all_of(hb_process *p);       /* with hb_lock held */
int hb_futex_wake(uint64_t addr, int n);
/* harbor_kernel.c */
void hb_syscall_body(hb_frame *f);
void hb_end_process(hb_process *p, int status); /* with hb_lock held */
int64_t hb_clone(hb_frame *f);
int64_t hb_execve(const char *path, char *const *argv, char *const *envp);
int64_t hb_wait4(int pid, int *status, int options);
int64_t hb_kill(int pid, int sig);
void hb_crash(int sig);                         /* the running program did something fatal; then leave */
void hb_region_add(hb_memory *m, uint64_t at, uint64_t len);
bool hb_region_owned(hb_memory *m, uint64_t at, uint64_t len);
int hb_region_unmap(hb_memory *m, uint64_t at, uint64_t len);
extern uint32_t *hb_screen;                     /* two frames; made on first use */
bool hb_screen_ready(void);
void hb_screen_show(int which);
extern _Atomic uint64_t hb_n_syscalls;
void hb_note_missing(int nr);

/* The port: how program code is actually entered, left and copied. */
bool hb_port_load(const char *path, hb_program *p, char *err, size_t errlen);
uint8_t *hb_port_instance(const hb_program *p);
void hb_port_free_instance(const hb_program *p, uint8_t *image);
void hb_port_enter(hb_thread *t, const hb_ctx *c);      /* returns once the thread has left */
void hb_port_leave(hb_thread *t);                       /* on real hardware this does not return */
void hb_port_interrupt(hb_thread *t);                   /* make it notice proc->dying soon; with hb_lock held */
bool hb_port_thread_begin(hb_thread *t);
void hb_port_thread_end(hb_thread *t);
void hb_port_set_tls(hb_thread *t, uint64_t tls);
uint64_t hb_port_get_tls(hb_thread *t);                 /* programs set their main thread's themselves */
void *hb_map_new(uint64_t len, int prot);               /* new zeroed memory on 16 KiB pages, or MAP_FAILED */
uint64_t hb_port_resume_pc(const hb_frame *f);
#endif
