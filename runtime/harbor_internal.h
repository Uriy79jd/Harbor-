/* Shared by the pieces of the stand-in kernel and the two ports: Apple hardware, and the test emulator. */
#ifndef HARBOR_INTERNAL_H
#define HARBOR_INTERNAL_H
#include "harbor.h"
#include <pthread.h>
#include <stdlib.h>
#include <sys/types.h>
#ifdef __APPLE__
static inline bool hb_random(void *p, size_t n) { arc4random_buf(p, n); return true; }      /* iOS keeps getentropy to itself */
#else
#include <sys/random.h>
static inline bool hb_random(void *p, size_t n) { return getrandom(p, n, 0) == (ssize_t)n; }
#endif

#define HB_PAGE 16384ull
#define HB_UP(x) (((uint64_t)(x) + HB_PAGE - 1) & ~(HB_PAGE - 1))

/* Linux's error numbers, which differ from Apple's from 11 upwards. */
enum { L_EPERM = 1, L_ENOENT = 2, L_ESRCH = 3, L_EINTR = 4, L_EIO = 5, L_ENOEXEC = 8, L_EBADF = 9, L_ECHILD = 10, L_EAGAIN = 11,
       L_ENOMEM = 12, L_EACCES = 13, L_EFAULT = 14, L_EBUSY = 16, L_EEXIST = 17, L_EXDEV = 18, L_ENODEV = 19, L_ENOTDIR = 20, L_EISDIR = 21, L_EINVAL = 22,
       L_EMFILE = 24, L_ENOTTY = 25, L_EFBIG = 27, L_ENOSPC = 28, L_ESPIPE = 29, L_EROFS = 30, L_EPIPE = 32, L_ERANGE = 34,
       L_ENAMETOOLONG = 36, L_ENOSYS = 38, L_ENOTEMPTY = 39, L_ELOOP = 40, L_EDESTADDRREQ = 89, L_EMSGSIZE = 90, L_ENOTSOCK = 88,
       L_ENOPROTOOPT = 92, L_EOPNOTSUPP = 95, L_EAFNOSUPPORT = 97, L_EADDRINUSE = 98, L_EADDRNOTAVAIL = 99, L_ENETDOWN = 100,
       L_ENETUNREACH = 101, L_ECONNABORTED = 103, L_ECONNRESET = 104, L_EISCONN = 106, L_ENOTCONN = 107, L_ETIMEDOUT = 110,
       L_ECONNREFUSED = 111, L_EHOSTUNREACH = 113, L_EALREADY = 114, L_EINPROGRESS = 115 };
int64_t hb_errno(int host_errno);           /* ours -> minus theirs */
#define HB_RET(expr) ({ int64_t r_ = (int64_t)(expr); r_ == -1 ? hb_errno(errno) : r_; })
/* Try again when a signal of ours interrupted the call, unless the program has to look at something. */
#define HB_RETRY(expr) ({ int64_t q_; do q_ = (int64_t)(expr); while (q_ == -1 && errno == EINTR && !hb_interrupted()); HB_RET(q_); })

/* What the trampoline saves; the layout is fixed by tools/trampoline.S. */
typedef struct {
    uint64_t x[31];
    uint64_t nzcv, fpcr, fpsr;
    __attribute__((aligned(16))) uint8_t q[32][16];
} hb_frame;

/* The page between a program's code and its data, written by tools/elf2dylib.py. */
typedef struct {
    uint64_t magic, syscall_fn, tp_offset;
    int64_t base_delta;                     /* where the program's address 0 is, from this struct */
    uint64_t entry, phdr, phnum, span, code_size, has_interp, file_size;
} hb_manifest;
#define HB_MAGIC 0x3230524F42524148ull

/* Where a thread starts or continues. The layout is used by harbor_enter.S. */
typedef struct {
    uint64_t x[31], sp, pc, pad;
    uint8_t q[32][16];
} hb_ctx;

/* A program or library as loaded from its file: never run itself, only copied from. */
typedef struct {
    char *guest_path, *dylib_path;
    int state;                              /* 0 not loaded yet, 1 ready, -1 iOS refused it */
    char error[200];
    const uint8_t *code;                    /* [0, code_size) of the image, as signed */
    uint8_t *data;                          /* a pristine copy of the rest, up to data_len; then zeroes up to span */
    uint64_t code_size, data_len, span;
    hb_manifest info;
} hb_program;

typedef struct { uint64_t at, len; bool shared; } hb_region;    /* shared: other programs see what is written here */
typedef struct { uint64_t at; const hb_program *program; } hb_module;
typedef struct hb_snapshot hb_snapshot;

/* One program's memory. A program being started briefly shares its parent's. */
typedef struct {
    int refs;
    const hb_program *program;
    hb_region *regions;                     /* everything it mapped */
    int nregions, capregions;
    hb_module *modules;                     /* the program itself, the dynamic linker, and libraries */
    int nmodules, capmodules;
    uint8_t *brk_base, *brk_now, *brk_end;
} hb_memory;

/* An open file, shared by every number that was duplicated from it. */
typedef enum { HB_HOST, HB_OUTPUT, HB_EMPTY, HB_SCREEN, HB_PROGRAM, HB_DIR, HB_TEXT, HB_LOG, HB_EVENT, HB_TIMER, HB_SIGNALS, HB_EPOLL, HB_BINDER, HB_TOKEN, HB_DEVICE } hb_kind;
typedef struct hb_binder hb_binder;
typedef struct hb_event hb_event;
typedef struct {
    int refs;
    hb_kind kind;
    int host;                               /* HB_HOST: ours */
    int64_t pos;                            /* HB_PROGRAM, HB_DIR, HB_TEXT */
    const hb_program *program;
    char *text;                             /* HB_TEXT: contents. HB_DIR: names, each after a type byte, ended by an empty one */
    size_t text_len;
    char *path;                             /* as the program would name it */
    bool named;                             /* a socket that others find by name */
    bool stream;                            /* reading can wait: a pipe or a socket */
    bool nonblock;                          /* for the kinds below, which have no host file */
    hb_binder *binder;                      /* HB_BINDER (harbor_binder.c) */
    hb_event *event;                        /* HB_EVENT, HB_TIMER, HB_SIGNALS, HB_EPOLL (harbor_events.c) */
} hb_file;

#define HB_FDS 4096                         /* open files a program can have */
typedef struct { uint64_t handler, flags, restorer, mask; } hb_action;

typedef struct hb_process {
    int pid, ppid, pgid;
    hb_memory *mem;
    hb_file *fds[HB_FDS];
    uint8_t cloexec[HB_FDS];
    char cwd[512];
    char *cmdline;                          /* the arguments, each ended by a zero */
    size_t cmdline_len;
    unsigned umask;
    uint32_t uid, gid;                      /* what it was told to be; every program can do the same here */
    uint64_t token, first_token;            /* HarmonyOS's name for who is calling */
    hb_action actions[65];
    uint64_t pending;
    int nthreads;
    bool dying, zombie, borrows, stopping, daemon;
    bool booted;                            /* init, or started by it */
    int status;                             /* as wait() reports it */
    struct hb_process *next;
} hb_process;

typedef struct hb_thread {
    hb_process *proc;
#ifdef HB_GUARD
    char guard[HB_PAGE - 8];                /* debugging: the page above is read-only while the thread runs */
#endif
    int tid;
    pthread_t host;
    hb_ctx start;
    uint64_t last_call;                     /* the number of its last system call, for crash notes */
    uint64_t guest_sp;                      /* where the program's stack was at its last system call */
    uint64_t tls, clear_tid;
    uint64_t unmap_at, unmap_len;           /* a thread's own stack, given back only once nothing stands on it */
    hb_memory *exec_mem;                    /* set by execve: the program to continue as */
    uint64_t blocked, pending, suspended;   /* signals */
    bool was_suspended;
    volatile bool in_host;                  /* executing our code, not the program's */
    volatile uint64_t saved_sp;
    void *port;
    struct hb_thread *next;
} hb_thread;

extern pthread_mutex_t hb_lock;
extern pthread_cond_t hb_changed;           /* a process ended or let go of its parent, or a signal arrived */
extern char hb_root[1024], hb_system[1024];
extern hb_output_fn hb_out;
extern void *hb_out_user;
extern _Thread_local hb_thread *hb_self;
extern hb_process *hb_processes;

/* harbor_gpu.c; its hb_gl functions are the port's */
#define HB_GPU_CALL 0x4842                  /* a system call of our own: guest/driver/gpu.h */
int64_t hb_gpu_call(uint64_t n, const uint64_t *a);
bool hb_gl_ready(void);
void *hb_gl_context(void *share);
bool hb_gl_current(void *context);
bool hb_gl_screen(void *context);           /* the renderbuffer that is bound becomes the screen */
void hb_gl_show(void *context, int w, int h);
int64_t hb_gl_camera(void *context, int32_t *size);      /* the camera's newest picture as a texture: gives its name, 0 when there is none */
void hb_gl_drop(void *context);
bool hb_device_read(const char *name, int i, char out[200]);
void hb_device_write(const char *name, const char *text, size_t n);
int hb_input_open(void);

/* harbor_files.c */
hb_file *hb_binder_open(void);                                  /* harbor_binder.c */
int64_t hb_binder_map(hb_file *f, uint64_t len);
int64_t hb_binder_ioctl(hb_file *f, uint64_t cmd, void *arg);
bool hb_binder_ready(hb_file *f);
void hb_binder_close(hb_file *f);
int64_t hb_fd_give(hb_process *from, uint32_t fd, hb_process *to);  /* the same open file, as a number of the other program */
void hb_name_forget(const hb_file *f);
int64_t hb_events_call(uint64_t nr, const uint64_t *a);         /* harbor_events.c; or HB_NOT_MINE */
int64_t hb_event_read(hb_file *f, void *to, uint64_t len);
int64_t hb_event_write(hb_file *f, const void *from, uint64_t len);
void hb_event_forget(hb_file *f);
int hb_poll_files(hb_file **f, const short *want, short *got, int n, int64_t left);
int64_t hb_files_call(uint64_t nr, const uint64_t *a);          /* or HB_NOT_MINE */
#define HB_NOT_MINE INT64_MIN
hb_program *hb_find_program(const char *canonical);
bool hb_canonical(const char *base, const char *path, bool follow_last, char out[1024]);
bool hb_load(hb_program *p);
hb_file *hb_file_new(hb_kind kind, int host);
void hb_file_put(hb_file *f);
hb_file *hb_file_hold(hb_file *f);
bool hb_file_try_hold(hb_file *f);          /* not if it is just being closed */
hb_file *hb_file_get(uint64_t fd);          /* borrowed for the length of a call: give it back with hb_file_put */
int64_t hb_fd_new(hb_file *f, bool cloexec, int from);
int hb_fd_host(uint64_t fd);                /* ours, or -1; stays open only as long as the program keeps it so */
bool hb_wait_readable(int host);            /* false: interrupted */
void hb_program_read(const hb_program *p, uint64_t off, void *to, uint64_t len);

/* harbor_calls.c */
int64_t hb_dispatch(hb_frame *f);
void hb_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void hb_futex_nudge(hb_process *p);         /* with hb_lock held */
int hb_futex_wake(uint64_t addr, int n);
extern uint32_t *hb_screen;                 /* two frames; made on first use */
bool hb_screen_ready(void);
int64_t hb_screen_ioctl(uint64_t cmd, void *arg);

/* harbor_kernel.c */
/* Runs a system call. Afterwards the thread goes on: from the frame it came with, from another (a signal handler finished), or at a new
 * place (a signal handler begins). */
typedef enum { HB_GO_ON, HB_GO_FRAME, HB_GO_CTX, HB_GO_AWAY } hb_next;
hb_next hb_syscall_body(hb_frame *f, hb_frame **other, hb_ctx *c);
int64_t hb_sigreturn(void);
int64_t hb_sigsuspend(uint64_t mask);
bool hb_interrupted(void);                  /* does this thread have to stop waiting? */
void hb_end_process(hb_process *p, int status);     /* with hb_lock held */
int64_t hb_clone(hb_frame *f);
int64_t hb_execve(const char *path, char *const *argv, char *const *envp);
int64_t hb_wait4(int pid, int *status, int options);
int64_t hb_kill(int pid, int tid, int sig);
void hb_crash(int sig);                     /* the running program did something fatal; then leave */
void *hb_map_new(uint64_t len, int prot);   /* new zeroed memory on 16 KiB pages, or MAP_FAILED */
void hb_region_add(hb_memory *m, uint64_t at, uint64_t len);
bool hb_region_owned(hb_memory *m, uint64_t at, uint64_t len);
void hb_region_unmap(hb_memory *m, uint64_t at, uint64_t len);
const hb_module *hb_module_at(const hb_memory *m, uint64_t at);
bool hb_place(hb_memory *m, const hb_program *p, uint64_t at);      /* put a program into memory this one already owns */
extern _Atomic uint64_t hb_n_syscalls;
bool hb_note_missing(int nr);
void hb_count_library(void);

/* The port: how program code is actually loaded, copied, entered and left. */
bool hb_port_load(hb_program *p);
bool hb_port_place(const hb_program *p, uint8_t *at);   /* code only; data is ordinary memory */
void hb_port_enter(hb_thread *t, const hb_ctx *c);      /* returns once the thread has left */
void hb_port_leave(hb_thread *t);                       /* on real hardware this does not return */
void hb_port_interrupt(hb_thread *t);                   /* make a blocked call return, and a dying thread leave; with hb_lock held */
bool hb_port_thread_begin(hb_thread *t);
void hb_port_thread_end(hb_thread *t);
void hb_port_set_tls(hb_thread *t, uint64_t tls);
uint64_t hb_port_get_tls(hb_thread *t);                 /* programs set their main thread's themselves */
void hb_port_slots(hb_manifest *m);                     /* fill in what the stubs use */
bool hb_port_writable(uint64_t at);
/* A copy of memory to put back later, for fork(). */
void *hb_port_save(uint64_t at, uint64_t len);
void hb_port_restore(void *saved, uint64_t at, uint64_t len);

/* The stub that made a call ends with a branch back into the program; that is where a new thread carries on. */
static inline uint64_t hb_resume_pc(const hb_frame *f)
{
    const uint32_t *b = (const uint32_t *)(uintptr_t)f->x[30] + 1;
    return (uint64_t)(uintptr_t)b + (uint64_t)((int64_t)((uint64_t)*b << 38) >> 36);
}
/* The stub came here with a bl to the trampoline; this is the place in it right after our function returned. */
static inline uint64_t hb_trampoline_tail(const hb_frame *f)
{
    const uint32_t *bl = (const uint32_t *)(uintptr_t)f->x[30] - 1;
    return (uint64_t)(uintptr_t)bl + (uint64_t)((int64_t)((uint64_t)*bl << 38) >> 36) + 42 * 4;
}
#endif
