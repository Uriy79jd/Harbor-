/* What the home program asks OpenHarmony and the phone. */
#pragma once
#include <stdint.h>
#include <stddef.h>

/* A value that two threads use. */
template <class T> struct Shared {
    T v;
    operator T() const { return __atomic_load_n(&v, __ATOMIC_SEQ_CST); }
    T operator=(T n) { __atomic_store_n(&v, n, __ATOMIC_SEQ_CST); return n; }
    T operator++() { return __atomic_add_fetch(&v, 1, __ATOMIC_SEQ_CST); }
    void operator++(int) { __atomic_add_fetch(&v, 1, __ATOMIC_SEQ_CST); }
    void operator--(int) { __atomic_sub_fetch(&v, 1, __ATOMIC_SEQ_CST); }
    T exchange(T n) { return __atomic_exchange_n(&v, n, __ATOMIC_SEQ_CST); }
};

double seconds();
void say(const char *form, ...) __attribute__((format(printf, 1, 2)));    /* into the system's log */                                       /* a clock that only goes forward */
bool read_file(const char *path, char *out, size_t cap);
/* The phone's switches and facts are files in /sys/class/harbor. */
bool device(const char *name, char *out, size_t cap);
void set_device(const char *name, const char *text);
void set_level(const char *name, float v);
void buzz(const char *kind);

struct Service { int pid, threads; char name[48]; };
extern Service services[128];
extern int nservices;
void find_services();                                   /* OpenHarmony's programs that run now, by name */
const char *system_parameter(const char *key, const char *otherwise);      /* from OpenHarmony's parameter service */

struct Phone { int battery; bool charging, low_power, wifi, cell, torch, dark; float brightness, volume, tilt; char address[48], model[48], ios[24]; long used, left, free_mb, app_mb; };
extern Phone phone;
void look_at_phone();
struct Clock { int hour, minute, weekday, day, month; bool is24; };
Clock tell_time();

/* The person's choices, kept in /data/harbor. */
struct Choices { char pass[40] = ""; bool correct = true; int size = 1; int light = 4, look = 0, speed = 1; bool effects = true, tilt = true, buzz = true, back_right = false, awake = false; };
extern Choices choice;
void load_choices();
void save_choices();

bool write_file(const char *path, const void *data, size_t n);
extern bool touch_many;                                 /* a second finger takes over from the first, as when typing */
void work(void (*f)(void *), void *what);                /* on a thread of its own */
struct Pixels { uint8_t *data; int w, h; };
Pixels read_picture(const uint8_t *data, size_t n, int most);          /* JPEG, PNG, GIF; no side longer than most */
Pixels read_picture_file(const char *path, int most);
char *whole_file(const char *path, size_t *n, size_t most);            /* to be given to free() */
#ifndef PLACES
#define PLACES ""
#endif
#define HOMES PLACES "/data/harbor/"
struct Touch { bool down, began, ended; float x, y, vx, vy; };
bool touch_open(float scale);
void touch_scale(float scale);
int touch_file();
bool touch_read(Touch &t);                              /* false when there is nothing more to read */
