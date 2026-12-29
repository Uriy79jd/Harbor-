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
/* Its exit code, or 128 + the signal that ended it; 124 if it took longer than this and was ended. 0: no limit; below 0: only look. */
int harbor_wait(int pid, int milliseconds);

/* OpenHarmony itself: process 1. */
int harbor_boot(char *why, size_t room);
int harbor_settle(const char *zone, const char *locale, bool hours24, char *why, size_t room);     /* right after that: the time zone, like "Europe/London", the region, like "en-Latn-GB", and what suits an iPhone */
void harbor_shutdown(void);
int harbor_running(void);                   /* how many programs run */
void harbor_list(char *text, size_t room);  /* a line for each: number, parent, threads, memory in MB, name */
void harbor_memory(uint64_t of[4]);         /* bytes of address space: all, code, closed reservations, writable */
void harbor_busy(char *text, size_t room);  /* one line: which threads used the processor since the last call */
void harbor_sample(void);                    /* looks at what every busy thread does right now; harbor_sampled tells what was found, in shares of one core */
void harbor_sampled(char *text, size_t room);
void harbor_uses(char *text, size_t room);  /* what the address space goes to */
void harbor_missing(char *text, size_t room);        /* what programs asked for that the kernel does not know */

/* The phone. */
void harbor_screen(int width, int height, int refresh);     /* in pixels, before booting */
/* What the system shows now, if it is not the picture `last`. Give it back when it is drawn. */
typedef struct { uint64_t number; int width, height, stride; bool swapped; const void *pixels; void *surface, *held; } harbor_frame;      /* 4 bytes each: blue, green, red, unused; swapped: red first; surface: its IOSurface */
bool harbor_frame_get(harbor_frame *f, uint64_t last);
void harbor_frame_put(harbor_frame *f);
void harbor_beat(uint64_t ago);              /* the screen has begun a new picture so many ns ago */
int harbor_brightness(void);
void harbor_drawing(double of[3]);           /* of the last pictures: milliseconds the GPU took on average, the longest, and from one to the next while they came quickly */                /* 0 to 255, as the system wants it */
void harbor_touch(int finger, int phase, int x, int y);     /* 0 down, 1 moved, 2 up */
void harbor_button(int code, bool pressed);                 /* 114 volume down, 115 volume up, 116 power, 158 back, 172 home, 640 recent apps */
/* The cameras: 0 at the back, 1 at the front. Before booting, say how to turn one on, with the size and pictures a second that are wanted, or off
 * (width 0); without this there are none. Then give pictures as the sensor of a phone held upright sees them, the top at the left: brightness, and colour (blue, red) for each 2 by 2 pixels. Any size does. */
typedef void (*harbor_camera_switch)(int which, int width, int height, int fps);
void harbor_cameras(harbor_camera_switch f);
void harbor_camera_picture(int which, const uint8_t *y, size_t y_stride, const uint8_t *uv, size_t uv_stride, int width, int height);
/* Sound: samples of 16 bits, those of one moment together. Before booting, say how to begin to play or to record at a rate, or to stop (rate 0);
 * without this there is no sound card. From then on take what is to be heard, or give what the microphone hears, as fast as time goes; NULL only
 * lets time go. Neither ever waits. */
typedef void (*harbor_sound_switch)(int record, int rate, int channels);
void harbor_sound(harbor_sound_switch f);
void harbor_sound_take(int16_t *to, int frames, int channels);
void harbor_sound_give(const int16_t *from, int frames, int channels);
/* Vibration: for so many milliseconds (0: stop), its strength and sharpness from 0 to 100. Set before booting. */
typedef void (*harbor_vibrate)(int ms, int strength, int sharpness);
void harbor_vibrator(harbor_vibrate f);
/* Videos (H.264): the app makes them with the iPhone's own encoder. Set before booting; without this no video can be recorded. */
typedef struct { int32_t width, height, fps, bitrate, key_every, profile; bool steady; } harbor_movie;    /* bitrate 0: what fits. key_every: so many pictures; 0: each stands for itself. profile: 0 baseline, 1 main, 2 high */
typedef struct {
    const uint8_t *plane[3]; int32_t stride[3];     /* brightness, blue, red. None at all: give what a player must know first (SPS and PPS) */
    int32_t bitrate; int64_t at; bool key;          /* at: millionths of a second. key: this one must stand for itself, and in the answer: it does */
    uint8_t *to; uint32_t room, bytes;              /* the answer, each part after 0 0 0 1 */
} harbor_movie_picture;
typedef struct { void *(*begin)(const harbor_movie *); bool (*picture)(void *movie, harbor_movie_picture *); void (*end)(void *movie); } harbor_movie_maker;
void harbor_movies(const harbor_movie_maker *m);
/* Bluetooth, as far as iOS lets an app use it: low-energy devices, each with an address that we give it. Before booting, say how to use it; without
 * this there is none. What is asked is answered with the functions below, from any thread, also at once. */
typedef struct { uint8_t kind, properties, uuid[16]; } harbor_gatt;      /* what a device offers, in order: 1 service, 2 characteristic, 3 descriptor; the identifier begins with its last byte */
typedef struct {
    void (*scan)(bool on);
    void (*connect)(const uint8_t address[6]);              /* and find out what it offers */
    void (*disconnect)(const uint8_t address[6]);           /* or stop trying to connect */
    void (*read)(const uint8_t address[6], int entry);
    void (*write)(const uint8_t address[6], int entry, const uint8_t *data, size_t n, bool answer);
    void (*notify)(const uint8_t address[6], int entry, bool on);
} harbor_radio;
void harbor_bluetooth(const harbor_radio *r);
void harbor_radio_seen(const uint8_t address[6], bool connectable, int rssi, const uint8_t *advertisement, size_t n);       /* at most 31 bytes */
void harbor_radio_connected(const uint8_t address[6], const harbor_gatt *offers, int n);
void harbor_radio_gone(const uint8_t address[6]);           /* or it could not be connected */
void harbor_radio_answer(const uint8_t address[6], int entry, int error, const uint8_t *data, size_t n);       /* to read, write and notify; error: 0, or of the ATT protocol */
void harbor_radio_news(const uint8_t address[6], int entry, const uint8_t *data, size_t n);
#ifdef __cplusplus
}
#endif
