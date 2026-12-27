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

/* Set up once, before anything runs. root_dir is what programs see as "/". */
void hb_init(const char *root_dir, hb_output_fn out, void *user);

/* Make a converted program available to run, and to other programs, as guest_path (such as /system/bin/hello). */
bool hb_add_program(const char *guest_path, const char *dylib_path, char *err, size_t errlen);

/*
 * Run a program and wait until it ends. Returns its exit code, 128 + the signal number if it crashed, or -1 with a reason in err.
 * After timeout_ms it is stopped and the result is 124.
 */
int hb_run(const char *guest_path, int argc, const char *const *argv, int timeout_ms, char *err, size_t errlen);

/* Facts for the report. */
typedef struct { uint64_t syscalls, programs, threads, peak_programs, bytes_mapped; int live_programs; } hb_stats;
void hb_get_stats(hb_stats *s);
/* System calls programs asked for that do not exist yet, as "123 291"; empty if none. */
void hb_missing_calls(char *buf, size_t len);

/* The screen programs draw on (/dev/graphics/fb0). Copies the latest frame, RGBA, if it is newer than *seen. */
#define HB_SCREEN_W 540
#define HB_SCREEN_H 960
bool hb_copy_frame(void *rgba, uint64_t *seen);

#ifdef __cplusplus
}
#endif
#endif
