/* Harbor: runs HarmonyOS programs natively, inside this app's own process. */
#ifndef HARBOR_H
#define HARBOR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Text a program prints (fd 1 or 2). Called on the program's thread; several may call at once. */
typedef void (*hb_output_fn)(void *user, int fd, const char *text, size_t len);

/* Set up once, before anything runs. root_dir is what programs see as "/" and may write to; system_dir, which may be NULL, holds the
 * read-only files under /system and /vendor. */
void hb_init(const char *root_dir, const char *system_dir, hb_output_fn out, void *user);

/* Make a converted program or library known at guest_path (such as /system/bin/sh). It is loaded when first used. */
void hb_add_program(const char *guest_path, const char *dylib_path);
/* A symbolic link in the read-only part of the file system. */
void hb_add_link(const char *guest_path, const char *target);
/* Read both from a file: lines of "P <guest path> <name>" and "L <guest path> <target>". dylib_format has one %s or two for the name. */
bool hb_add_list(const char *list_path, const char *dylib_format);
/* Load it now, to find out whether iOS accepts it. */
bool hb_check_program(const char *guest_path, char *err, size_t errlen);

/* Start a program. input is a file number of ours it reads from, or -1; Harbor closes it. Returns its number, or -1 with a reason. */
int hb_start(const char *guest_path, int argc, const char *const *argv, int input, char *err, size_t errlen);
/* Wait for it to end: its exit code, 128 + the signal number if it was stopped or crashed, or 124 when timeout_ms (if not 0) passed and
 * it was stopped for that. */
int hb_wait(int pid, int timeout_ms);
void hb_signal(int pid, int sig);
/* The shell's prompt is its current folder between these two, so that the app can tell it from output. */
#define HB_PROMPT_START "\035"
#define HB_PROMPT_END "#\036"           /* a root shell insists on a # in its prompt */
/* Stop everything a terminal started, but not its shell. */
void hb_interrupt_children(int pid);
/* The two together. */
int hb_run(const char *guest_path, int argc, const char *const *argv, int timeout_ms, char *err, size_t errlen);

/* Facts for the report. */
typedef struct { uint64_t syscalls, programs, threads, peak_programs, bytes_mapped, libraries; int live_programs; } hb_stats;
void hb_get_stats(hb_stats *s);
/* System calls programs asked for that do not exist yet, as "123 291"; empty if none. */
void hb_missing_calls(char *buf, size_t len);

/* The screen programs draw on (/dev/graphics/fb0). Copies the latest frame, RGBA, if it is newer than *seen. */
#define HB_SCREEN_W 540
#define HB_SCREEN_H 960
bool hb_copy_frame(void *rgba, uint64_t *seen);

/* The phone, as programs find it. */
void hb_set_screen(void *layer);            /* the CAEAGLLayer that programs draw on, before the first of them starts */
void hb_vsync(void);                        /* the screen is ready for another frame */
uint64_t hb_frames(void);                   /* how many frames programs have shown */
void hb_gpu_pause(bool on);                 /* no drawing while the app is in the background */
void hb_gpu_reset(void);                    /* forget everything programs drew with, once they have all ended */
const char *hb_gpu_name(void);
void hb_touch(int phase, int finger, int x, int y, double seconds);     /* 0 down, 1 moved, 2 up; in pixels */
/* Facts and switches, which programs read and write as files in /sys/class/harbor. */
typedef void (*hb_device_fn)(void *user, const char *name, const char *text);
void hb_set_device(const char *name, const char *text);
void hb_camera_frame(void *pixels);                                    /* a CVPixelBuffer (BGRA) with what the camera sees now, or NULL when it is off */
void hb_on_device(hb_device_fn written, void *user);                    /* called on the program's thread */

/* What HarmonyOS writes to its kernel log arrives at the output function as this file number. */
#define HB_BOOT_LOG 3
/* Boot: start HarmonyOS's init as process 1. Returns 1, or -1 and why not. */
int hb_boot(char *err, size_t errlen);
bool hb_booted(void);
void hb_shutdown(void);                     /* ends init and everything it started; collect 1 with hb_wait */
int hb_services(void);                      /* how many programs that init started are running */

/* The same programs, a line each: number, threads, and the first two words they were started with, with tabs between. */
void hb_service_list(char *buf, size_t len);

/* If Harbor itself crashes, where and why is added to this file. */
void hb_set_crash_note(const char *path);

/* The checks the app runs, in order (harbor_tasks.c). */
typedef struct {
    const char *id, *title, *detail;
    const char *argv[8];
    const char *expect;                     /* what the output has to contain, or NULL */
} hb_task;
int hb_task_count(void);
const hb_task *hb_task_at(int i);

#ifdef __cplusplus
}
#endif
#endif
