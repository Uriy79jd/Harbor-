/* The apps, and what the shell shows of them. */
#pragma once
#include "ui.h"

enum { app_settings, app_gallery, app_browser, app_notes, app_calculator, app_clock, app_calendar, app_files, app_terminal, app_log, app_camera, apps };
struct App { const char *name; Color color; void (*draw)(); bool (*back)(); void (*closed)(); };
extern const App app[apps];
void icon_draw(int a, Vec middle, float size, float opacity);           /* what is on a round icon; its glass is drawn before */
extern bool page_dark;                                  /* the open app is dark, whatever the theme: said in every frame */
extern bool keep_moving;                                /* an app shows something that changes by itself */
void open_app(int a, const Rect *from = nullptr);
void lock_now();
void browser_open(const char *address);
void gallery_open(const char *path);                    /* one picture of a file */
void text_open(const char *path);                       /* in Files */

/* The passcode. */
bool pass_right(const char *code);
void pass_set(const char *code);                        /* null: none */
/* Its keys: gives the digit that was pressed, -1 for none, 10 for erase, 11 for the word at the left. */
int pass_pad(uint32_t id, float top, const char *title, const char *more, int filled, float shake, const char *word, bool over_app);

static inline void date_words(char *out, size_t cap, const Clock &c, bool weekday = true)
{
    static const char *const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char *const months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    if (weekday) snprintf(out, cap, "%s, %s %d", days[c.weekday], months[c.month], c.day); else snprintf(out, cap, "%s %d", months[c.month], c.day);
}
