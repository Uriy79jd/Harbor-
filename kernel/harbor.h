/* Harbor's kernel as the app sees it. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* What programs write to standard output (1, 2) and what the system logs (3). Called from any thread, several at once. */
typedef void (*harbor_output)(void *user, int fd, const char *text, size_t length);

/* system: the folder made by convert/pack.py. root: a folder of the app, where everything a program writes ends up. */
bool harbor_init(const char *system, const char *root, harbor_output out, void *user, char *why, size_t room);

/* Start a program by its OpenHarmony name; argv ends with NULL. Its number, or -1. */
int harbor_start(const char *path, const char *const *argv, char *why, size_t room);
/* Its exit code, or 128 + the signal that ended it; 124 if it took longer than this and was ended. 0: no limit. */
int harbor_wait(int pid, int milliseconds);

/* OpenHarmony itself: process 1. */
int harbor_boot(char *why, size_t room);
void harbor_shutdown(void);
int harbor_running(void);                   /* how many programs run */
void harbor_list(char *text, size_t room);  /* a line for each: number, parent, threads, memory in MB, name */
void harbor_missing(char *text, size_t room);        /* what programs asked for that the kernel does not know */

/* The phone. */
void harbor_screen(int width, int height, int refresh);     /* in pixels, before booting */
void harbor_touch(int finger, int phase, int x, int y);     /* 0 down, 1 moved, 2 up */
#ifdef __cplusplus
}
#endif
