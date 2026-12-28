/* What the home program asks OpenHarmony and the phone. */
#pragma once
#include <stdint.h>
#include <stddef.h>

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
struct Choices { int light = 4, look = 0, speed = 1; bool effects = true, tilt = true, buzz = true, back_right = false, awake = false; };
extern Choices choice;
void load_choices();
void save_choices();

struct Touch { bool down, began, ended; float x, y, vx, vy; };
bool touch_open(float scale);
int touch_file();
bool touch_read(Touch &t);                              /* false when there is nothing more to read */
