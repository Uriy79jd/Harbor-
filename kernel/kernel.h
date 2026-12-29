/* Harbor's kernel: what OpenHarmony's programs find where they expect Linux. It lives inside one iOS app, and every OpenHarmony program is
 * a group of that app's threads with its own memory, files, signals and names. Program code runs directly on the processor; only what it
 * asks of a kernel arrives here (enter.S, call.c).
 *
 * All programs share one address space. So nothing is copied to pass it on: pipes, sockets and binder hand over memory, and waiting for
 * another program is waiting for another thread.
 *
 * Locks, outermost first: tasks (task.c), a process's memory, its file table, then the locks of single objects, queues, and last a
 * thread's own. Memory of a program is touched with no lock held where that is possible, because the address may be bad: that ends in
 * EFAULT (call.c), and it cannot if a lock would stay behind. */
#pragma once
#include <pthread.h>
#include <setjmp.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/uio.h>
#include "harbor.h"
#ifdef __APPLE__
#include <os/lock.h>
#endif

#define PAGE 16384ull
#define UP(x) (((uint64_t)(x) + PAGE - 1) & ~(PAGE - 1))
#define DOWN(x) ((uint64_t)(x) & ~(PAGE - 1))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define LEN(a) (sizeof(a) / sizeof *(a))

/* Linux's error numbers; Apple's differ from 35 on. */
enum { L_EPERM = 1, L_ENOENT, L_ESRCH, L_EINTR, L_EIO, L_ENXIO, L_E2BIG, L_ENOEXEC, L_EBADF, L_ECHILD, L_EAGAIN, L_ENOMEM, L_EACCES, L_EFAULT, L_EBUSY = 16,
       L_EEXIST, L_EXDEV, L_ENODEV, L_ENOTDIR, L_EISDIR, L_EINVAL, L_ENFILE, L_EMFILE, L_ENOTTY, L_EFBIG = 27, L_ENOSPC, L_ESPIPE, L_EROFS, L_EMLINK, L_EPIPE,
       L_ERANGE = 34, L_ENAMETOOLONG = 36, L_ENOSYS = 38, L_ENOTEMPTY, L_ELOOP, L_ENODATA = 61, L_EOVERFLOW = 75, L_ENOTSOCK = 88, L_EDESTADDRREQ, L_EMSGSIZE, L_EPROTOTYPE,
       L_ENOPROTOOPT, L_EPROTONOSUPPORT, L_EOPNOTSUPP = 95, L_EAFNOSUPPORT = 97, L_EADDRINUSE, L_EADDRNOTAVAIL, L_ENETDOWN, L_ENETUNREACH, L_ECONNABORTED = 103,
       L_ECONNRESET, L_ENOBUFS, L_EISCONN, L_ENOTCONN, L_ETIMEDOUT = 110, L_ECONNREFUSED, L_EHOSTUNREACH = 113, L_EALREADY, L_EINPROGRESS,
       /* Not for programs: the call was interrupted. AGAIN: do it again, unless a handler without SA_RESTART ran. ONCE: again only if none ran. */
       RESTART_AGAIN = 512, RESTART_ONCE = 514 };
int64_t k_errno(int host);                  /* as a negative Linux number */

/* ---- locks ---- */
#ifdef __APPLE__
typedef struct { os_unfair_lock l; } k_lock;
#define K_LOCK_INIT { OS_UNFAIR_LOCK_INIT }
static inline void k_lock_host(k_lock *l) { os_unfair_lock_lock(&l->l); }
static inline void k_unlock_host(k_lock *l) { os_unfair_lock_unlock(&l->l); }
#else
typedef struct { pthread_mutex_t l; } k_lock;
#define K_LOCK_INIT { PTHREAD_MUTEX_INITIALIZER }
static inline void k_lock_host(k_lock *l) { pthread_mutex_lock(&l->l); }
static inline void k_unlock_host(k_lock *l) { pthread_mutex_unlock(&l->l); }
#endif

/* ---- threads ---- */
typedef struct {                            /* enter.S knows these offsets */
    uint64_t x[31], sp, pc, pstate, fpsr, fpcr;
    __uint128_t q[32];
} k_regs;

typedef struct k_process k_process;
typedef struct k_file k_file;
typedef struct k_memory k_memory;
typedef struct k_timer { uint64_t when; void (*fn)(void *); void *arg; struct k_timer *next; bool on; } k_timer;
typedef struct k_thread k_thread;
struct k_thread {
    k_regs r;
    uint64_t host_sp;                       /* where our own stack continues while the program runs */
    /* ---- */
    _Atomic bool in_kernel;
    _Atomic bool kicked;                    /* something wants its attention before it runs more of the program */
    bool full;                              /* every register counts on the way out, not only those a call keeps */
    /* ---- */
    int held;                               /* locks */
    jmp_buf *bad_address;                   /* where to go on when memory of the program turns out not to be there */
    int fault_sig, fault_code; uint64_t fault_at;
    k_process *proc;
    int tid;
    pthread_t host;
    uint64_t x0, deadline;                  /* of the call in progress; a deadline survives the call being done again */
    uint64_t tls, clear_tid;
    uint64_t late_unmap[2];                 /* its own stack: given back when it no longer stands on it */
    _Atomic uint64_t blocked, pending;      /* signals: bit n-1 */
    uint64_t saved_mask; bool has_saved_mask;
    uint64_t alt_sp, alt_size; uint32_t alt_flags;
    bool over;
    int64_t info[65][4];                    /* si_code and what follows, per signal */
    char name[16];
    pthread_mutex_t m; pthread_cond_t c; bool woken, asleep;      /* asleep: it touches no memory of the program until k_sleep returns */
    uint64_t token, first_token;             /* who it is to services (dev.c) */
    _Atomic bool wants;                     /* it stands still, and would go on if it could */
    struct k_binder_thread *binder;
    uint64_t last_call;
    void *stack, *on; uint64_t at;          /* host.c: our own stack; the host thread it is on; where to go on */
    bool dozing, pinned;                    /* asleep without a host thread; never to be so, because something belongs to the host thread */
    k_thread *next_ready; k_timer nap; uint64_t x18;
    _Atomic uint64_t used; uint64_t used_before, clock;      /* processor time until it last slept, all in ns; its host thread's clock when it began to run */
    k_thread *next;                         /* of the same process */
};
k_thread *k_self(void);
void k_grade(int want);                    /* the calling host thread: 1 before most others, 0, or -1 after them */
static inline void lock(k_lock *l) { k_lock_host(l); k_thread *t = k_self(); if (t) t->held++; }
static inline void unlock(k_lock *l) { k_thread *t = k_self(); if (t) t->held--; k_unlock_host(l); }

/* ---- waiting ---- */
typedef struct k_waiter k_waiter;
typedef struct { k_lock l; k_waiter *first; } k_queue;
struct k_waiter { k_waiter *next, **prev; k_queue *q; void (*fn)(k_waiter *); void *arg; };
void k_queue_init(k_queue *q);
void k_queue_add(k_queue *q, k_waiter *w);
void k_queue_del(k_waiter *w);
void k_wake(k_queue *q);
void k_wake_thread(k_thread *t);
void k_wake_waiter(k_waiter *w);            /* fn for a waiting thread, which is arg */
int k_sleep(uint64_t deadline);             /* until woken: 0; -L_ETIMEDOUT; or -L_EINTR. Deadlines are k_now() times, 0 for none */
bool k_must_stop(k_thread *t);
uint64_t k_now(void);
uint64_t k_wall(void);                      /* since 1970 */                       /* nanoseconds, monotonic */
#define K_WAIT(queue, until, cond) ({ k_waiter w_ = { .fn = k_wake_waiter, .arg = k_self() }; int r_ = 0; k_queue_add(queue, &w_); \
    while (!(cond) && !(r_ = k_sleep(until))) { } k_queue_del(&w_); r_; })

/* ---- threads of the host (host.c) ---- */
bool k_host_run(k_thread *t);               /* sets it going; k_first is where it starts */
void k_host_leave(void) __attribute__((noreturn));
void k_used(k_thread *t);                /* counts the processor time it used since it last slept */
bool k_can_doze(const k_thread *t);
void k_doze(k_thread *t, uint64_t deadline);        /* sleeps, for no reason sometimes; with t->m held, like k_rouse */
void k_rouse(k_thread *t);
int k_host_tell(char *text, size_t room);
void k_timer_set(k_timer *t, uint64_t when);        /* 0: off. fn runs on the timer thread */
void k_timer_drop(k_timer *t);                      /* off, and fn is not running any more */

/* ---- files ---- */
typedef struct k_poll { void (*add)(struct k_poll *, k_queue *); } k_poll;
enum { P_IN = 1, P_PRI = 2, P_OUT = 4, P_ERR = 8, P_HUP = 16, P_NVAL = 32, P_RDHUP = 0x2000 };
enum { O_L_CREAT = 0100, O_L_EXCL = 0200, O_L_TRUNC = 01000, O_L_APPEND = 02000, O_L_NONBLOCK = 04000, O_L_DIRECTORY = 040000, O_L_NOFOLLOW = 0100000,
       O_L_CLOEXEC = 02000000, O_L_PATH = 010000000 };
struct l_stat {
    uint64_t dev, ino; uint32_t mode, nlink, uid, gid; uint64_t rdev, pad1; int64_t size; int32_t blksize, pad2; int64_t blocks;
    int64_t atime, atime_ns, mtime, mtime_ns, ctime, ctime_ns; uint32_t unused[2];
};
typedef struct {
    const char *name;
    int64_t (*read)(k_file *, void *, uint64_t, int64_t at);         /* at < 0: from the file's own position */
    int64_t (*write)(k_file *, const void *, uint64_t, int64_t at);
    int (*poll)(k_file *, k_poll *);                                 /* what is possible now; tells k_poll which queues would say more */
    int64_t (*ioctl)(k_file *, uint64_t cmd, uint64_t arg);
    int64_t (*map)(k_file *, uint64_t at, uint64_t len, int prot, uint64_t flags, uint64_t off);  /* at the address given, which is reserved */
    int64_t (*seek)(k_file *, int64_t, int);
    void (*stat)(k_file *, struct l_stat *);
    void (*close)(k_file *);
} k_ops;
struct k_file {
    const k_ops *ops;
    _Atomic int refs;
    _Atomic uint32_t flags;                 /* as in open */
    int host;                               /* a file of iOS, or -1 */
    int64_t pos;
    uint64_t size;
    char *path;                             /* the name it was opened by, or NULL */
    const struct k_inside *inside;          /* an app package: the libraries that lie in it (vfs.c) */
    void *p;                                /* what the kind of file keeps */
    k_lock l;
    struct k_item *items;                   /* epolls that watch it */
    _Atomic bool locks;                     /* it may have some (lock.c) */
};
k_file *k_file_new(const k_ops *ops, void *p, uint32_t flags);
k_file *k_hold(k_file *f);
void k_put(k_file *f);
k_file *k_fd(int64_t fd);                   /* give it back with k_put */
int64_t k_fd_new(k_file *f, bool cloexec, int from);         /* takes the reference over, also when it fails */
int64_t k_fd_in(k_process *p, k_file *f, bool cloexec, int from);
void k_text_file(char *text, size_t n, k_file **out);        /* a read-only file with this content, which it owns */
bool k_blocking(const k_file *f);
int64_t k_lock_part(k_file *f, int cmd, uint64_t arg);       /* lock.c */
int64_t k_lock_whole(k_file *f, uint64_t how);
void k_locks_drop(const void *owner, k_file *f);

/* ---- memory ---- */
typedef struct { uint64_t at, len, off; uint32_t prot; bool shared; const void *obj; char *name; } k_region;       /* obj, off: the same memory for others too */
typedef struct k_saved { struct k_saved *next; k_process *owner; int n; k_region *r; void **copy; } k_saved;      /* a process's memory while another uses its place */
struct k_memory {
    _Atomic int refs; k_lock l; k_region *r; int n, cap; uint64_t total; uint64_t args[2], brk;
    k_saved *out; k_process *live; int sharers; uint64_t rests, cost; k_memory *next_shared;       /* copies made by fork (share.c) */
};
typedef struct k_program {                  /* one converted file (convert/pack.py) */
    char *path; int pack; uint64_t code_at, code_size, data_at, data_size, span, entry; bool raw;
} k_program;
typedef struct k_inside {                   /* a library inside an app package */
    struct k_inside *next; const struct k_program *prog; uint64_t at, size, mark;
} k_inside;
#define INSIDE (1ull << 40)                 /* such a library's parts seem to lie this far behind the package's end */
extern const k_ops k_program_ops, k_shm_ops, k_host_ops;
k_memory *k_memory_new(void);
void k_memory_put(k_memory *m);
void k_rooms_keep(void);                    /* sets the web engine's addresses aside */
int64_t k_mmap(uint64_t at, uint64_t len, uint64_t prot, uint64_t flags, k_file *f, uint64_t off);
int64_t k_munmap(k_memory *m, uint64_t at, uint64_t len);
int64_t k_mprotect(uint64_t at, uint64_t len, uint64_t prot);
int64_t k_mremap(uint64_t at, uint64_t old, uint64_t len, uint64_t flags, uint64_t to);
bool k_region_find(k_memory *m, uint64_t at, k_region *out);
void k_region_add(k_memory *m, uint64_t at, uint64_t len, int prot, const char *name);
void k_region_name(uint64_t at, uint64_t len, const char *name);
const k_inside *k_inside_at(k_file *f, uint64_t off);
int64_t k_load(k_memory *m, const k_program *p);             /* a whole program at a new place: its address */
k_file *k_shm_new(const char *name, uint64_t size);
int64_t k_shm_resize(k_file *f, uint64_t size);
void *k_shm_memory(k_file *f);                               /* our own view of it */
k_saved *k_save_memory(k_memory *m, k_process *owner);
void k_restore_memory(k_memory *m, k_saved *saved);
void k_forget_saved(k_memory *m, k_saved *saved);
void k_share(k_process *p, k_process *c, k_saved *saved);    /* share.c: fork */
void k_share_leave(k_process *p);
void k_share_poke(void);

/* ---- names ---- */
typedef struct k_names k_names;             /* what a process sees as its file tree: mounts and its root */
k_names *k_names_copy(k_names *n);
void k_names_put(k_names *n);
k_names *k_names_hold(k_names *n);
void k_names_use(k_process *p, k_names *n);
int64_t k_names_enter(int fd);               /* setns */
extern k_names k_first_names;
const k_program *k_program_at(const char *path);
bool k_files_init(const char *system, const char *root);
int64_t k_open(const char *path, uint32_t flags, uint32_t mode, k_file **out);      /* for ourselves: a full path */
int64_t k_name_call(uint64_t nr, const uint64_t *a, bool *mine);
int64_t k_proc_open(const char *path, uint32_t flags, k_file **out);                /* what is below /proc and /sys; -L_ENOENT */
int k_proc_kind(const char *path, char *link, size_t cap);                          /* 0 nothing, 'f', 'd' or 'l' */
int k_proc_list(const char *path, void (*add)(void *, char, const char *), void *arg);
int64_t k_dev_open(const char *path, uint32_t flags, k_file **out);
bool k_dev_known(const char *path);
void k_dev_list(const char *dir, void (*add)(void *, char, const char *), void *arg);
extern char k_root[1024], k_system[1024];
void k_stat_file(k_file *f, struct l_stat *s);

/* ---- processes ---- */
typedef struct { uint64_t handler, flags, restorer, mask; } k_action;
#define FDS 32768
struct k_process {
    int pid, ppid, pgid, sid;
    _Atomic int refs;
    k_memory *mem;
    k_lock files_l; k_file **fd; uint8_t *cloexec; int nfd; _Atomic bool locks;
    k_names *names; char cwd[1024]; uint32_t umask;
    uint32_t uid, euid, suid, gid, egid, sgid, groups[32]; int ngroups;
    uint64_t caps;
    k_action act[65];
    _Atomic uint64_t pending; int64_t info[65][4];
    k_thread *threads; int nthreads;
    _Atomic bool dying;
    _Atomic(k_thread *) freezer; int parked;      /* everybody but this thread stands still */
    bool zombie, released, stopped, replaced;       /* released: it no longer uses its parent's memory (vfork). replaced: it runs another program now */
    bool kernel_only;
    int status;
    int end_signal;                               /* what its parent gets when it ends */
    int parent_dies;                              /* and it, when its parent ends */
    k_queue children, ended;
    char comm[16]; char *exe, *cmdline; size_t cmdline_len;
    char oom[8]; uint64_t started;
    k_memory *sharing; k_saved *away; _Atomic bool leaving; uint64_t since; _Atomic int pins;    /* share.c. pins: children by vfork that use the memory now */
    k_timer alarm; uint64_t alarm_every;
    struct { k_timer t; bool used; int sig, tid; uint64_t value, every; k_process *p; } timers[32];
    struct k_binder *binders[4];
    k_process *next;
};
extern k_lock k_tasks;
extern k_process *k_processes;
extern k_queue k_task_changed;
#define PROC (k_self()->proc)
k_thread *k_thread_new(k_process *p);
k_process *k_process_find(int pid);         /* with k_tasks held */
int64_t k_clone(k_thread *t);
int64_t k_execve(const char *path, char *const *argv, char *const *envp);
void k_exit_process(k_process *p, int status);              /* with k_tasks held */
typedef struct { int pid, uid, status; } k_ended;
int64_t k_wait(int pid, int options, k_ended *out);
int64_t k_exit_thread(int status);
int k_task_id(void);
int64_t k_kill(int pid, int tid, int sig, int code, uint64_t value);
void k_signal_process(k_process *p, int sig, const int64_t info[4]);     /* with k_tasks held */
void k_signal_thread(k_thread *t, int sig, const int64_t info[4]);
void k_fault(k_thread *t, int sig, uint64_t address, int code);          /* the program did something it may not; its registers are in t->r */
int64_t k_sigreturn(k_thread *t);
int k_way_out(k_thread *t, bool call, int64_t result);                   /* signals, stopping, and the call's result; 1 if it is over */
void k_park(k_thread *t);                                                 /* while somebody else has the process to itself */
bool k_freeze(k_process *p);                                              /* everybody else stands still until k_thaw; false: we are to end */
void k_thaw(k_process *p);
void k_interrupt(k_thread *t);                                            /* look at yourself: kicks it, or wakes it */

/* ---- the kinds of files there are ---- */
int64_t k_pipe_call(uint64_t nr, const uint64_t *a, bool *mine);         /* pipe.c: pipes and local sockets */
int64_t k_net_socket(int domain, int type, int proto);                   /* net.c: the internet */
int64_t k_event_call(uint64_t nr, const uint64_t *a, bool *mine);        /* event.c: poll, epoll, eventfd, timerfd, signalfd, inotify */
void k_forget_items(k_file *f);
void k_signal_arrived(k_process *p);
int64_t k_binder_open(int which, k_file **out);                          /* binder.c */
void k_binder_thread_gone(k_thread *t);
int64_t k_futex(uint64_t at, uint64_t op, uint64_t val, uint64_t arg, uint64_t at2, uint64_t val3);     /* futex.c */
void k_futex_wake(uint64_t at, int n);
int64_t k_gpu(k_thread *t, uint64_t nr);                                 /* gpu_apple.m */
void k_gpu_gone(int pid);
void k_gpu_thread_gone(void);
k_file *k_shm_picture(const char *name, int width, int height, int stride);   /* memory that the GPU can see too, where there is one */
void *k_shm_surface(k_file *f);                                          /* its IOSurface, or NULL */
int64_t k_input_open(int which, k_file **out);                           /* input.c */
bool k_camera_there(void);                                               /* camera.c */
int64_t k_camera_open(int which, k_file **out);
bool k_bluetooth_there(void);                                            /* bluetooth.c */
int64_t k_bluetooth_open(k_file **out);
bool k_sound_there(void);                                                /* sound.c */
int64_t k_sound_open(int which, k_file **out);
bool k_vibrator_there(void);                                             /* vibrator.c */
int64_t k_vibrator_open(k_file **out);
bool k_movie_there(void);                                                /* movie.c */
int64_t k_movie_open(k_file **out);
void k_input_size(int width, int height);
int64_t k_drm_open(int minor, k_file **out);                                        /* display.c */
void k_drawn(uint64_t from, uint64_t to);            /* how long the GPU took for a picture */
void k_fence_open(k_file **out);                                         /* a finished fence */

/* ---- saying things ---- */
void k_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void k_out(int fd, const char *s, size_t n);
void k_missing(const char *what, uint64_t a, uint64_t b);                /* once each */
extern int k_verbose; extern const char *k_trace_name;           /* HARBOR_WATCH: the program or thread whose calls to tell */

/* ---- calls ---- */
int k_syscall(k_thread *t);                 /* from enter.S; 1 if the thread is over */
int k_again(k_thread *t);
extern char k_resume[], k_resume_end[], k_again_entry[];
bool k_try(void (*fn)(void *), void *arg);                   /* false if it touched memory that is not there */
bool k_copy(void *to, const void *from, uint64_t n);         /* to or from a program; false if it is not there. Works with locks held */
int64_t k_dispatch(k_thread *t);

/* ---- the port: what differs between Apple systems and Linux ---- */
bool k_port_init(void);
void k_port_thread_begin(k_thread *t);      /* this host thread is now that one: t->tls and x18 are where its code looks */
void k_port_keep(k_thread *t);              /* remembers those */
void k_port_thread_end(void);
void *k_port_signal_stack(void);
void k_port_signal_stack_end(void *s);
void k_port_set_tls(uint64_t v);
uint64_t k_port_tls(void);
void k_port_kick(k_thread *t);              /* interrupts whatever its host thread is doing */
void k_port_full(k_thread *t);              /* leave with every register from t->r */
bool k_files_whole(char *why, size_t room);
bool k_port_packs(const char *dir);
uint64_t k_port_top(void);
extern const bool k_port_new_code;         /* may programs make machine code while they run? not on iOS; the test machine is faster with it */
extern const bool k_port_new_code;         /* may programs make machine code while they run? Not on iOS; elsewhere it makes trying things faster */
void *k_port_reserve(uint64_t at, uint64_t len);     /* exactly there if at is not 0; NULL if something is there. No access yet */
void k_port_addresses(void);                /* says which great parts are free */
bool k_port_code(uint64_t at, int pack, uint64_t off, uint64_t len);
void k_port_read_code(int pack, uint64_t off, void *to, uint64_t len);
int64_t k_port_shm_new(uint64_t size);      /* a handle */
int64_t k_port_shm_picture(int width, int height, int stride, void **surface);
void k_port_picture_free(void *surface);
void k_port_shm_free(int64_t h);
bool k_port_shm_map(int64_t h, uint64_t at, uint64_t len, uint64_t off, int prot);
void *k_port_copy(uint64_t at, uint64_t len);        /* the memory as it is now */
void k_port_copy_back(void *copy, uint64_t at, uint64_t len);
uint32_t k_port_name_server(void);          /* an IPv4 address as it goes over the wire, or 0 */
bool k_port_move(uint64_t from, uint64_t to, uint64_t len);     /* in one step: who reads there sees the old or the new, never nothing */
uint64_t k_port_trim(uint64_t len);         /* how much of a large empty reservation to really set aside */
void k_enter(k_thread *t);                  /* enter.S: runs the program from t->r until k_leave */
void k_leave(k_thread *t) __attribute__((noreturn));
void k_entry(void);
