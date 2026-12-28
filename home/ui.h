/* The parts screens are made of: springs, things that can be touched, lists that scroll. */
#pragma once
#include "gfx.h"
#include "sys.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static inline float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static inline float smooth(float x, float a, float b) { float t = clamp01((x - a) / (b - a)); return t * t * (3 - 2 * t); }
static inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
/* How far something gives when it is pulled past its end. */
static inline float rubber(float x, float limit) { return x <= 0 ? 0 : limit * (1 - 1 / (x * .55f / limit + 1)); }

/* A value on a spring. It can be given a new target at any moment and carries on with the speed it has: every movement can be interrupted. */
struct Spring {
    float value = 0, target = 0, speed = 0, response = .4f, damping = .9f, fine = .002f;
    Spring() { }
    Spring(float v, float r, float d, float f = .002f) : value(v), target(v), response(r), damping(d), fine(f) { }
    bool moving() const { return value != target || speed != 0; }
    void snap(float v) { value = target = v; speed = 0; }
    void aim(float v) { target = v; }
    void aim(float v, float r, float d) { target = v; response = r; damping = d; }
    bool step(float dt);                                /* whether it still moves */
};

extern double clock_now;                                /* seconds, at this frame */
extern float dt;
extern float pace;                                      /* how long animations take: 1 is normal */

/* ---- touching ---- */

struct Scroll { float y = 0, v = 0, most = 0; bool held = false; };
enum { hot_button = 0, hot_scroll, hot_level, hot_wall, hot_glass, hot_key };       /* glass can be pulled out of shape; keys can be slid over */
void hot(uint32_t id, Rect r, int kind = hot_button, void *what = nullptr);     /* this can be touched, as it is drawn now */
bool clicked(uint32_t id);                              /* it was, once */
float pressed(uint32_t id);                             /* 0 to 1, on a spring */
Vec pulled(uint32_t id);                                /* how far a finger has pulled it out of its place */
double held(uint32_t id);                               /* for how long a finger has been on it */
/* Glass that swells under a finger and follows it like something soft, with light under it. Gives the shape it has now. */
Rect stretch(uint32_t id, Rect r);
Rect glass_button(uint32_t id, Rect r, float radius, Color tint, bool over_app);      /* over_app: call behind() first */
void burst(Vec at, int n, float speed, Vec along = { 0, 0 });      /* sparks */
bool sparks_draw();                                     /* whether there are any */
extern bool on_light;                                   /* sparks that must show on a bright page */
extern Vec press_at;                                    /* where on the screen the finger went down */
/* The light of a touch: it starts under the finger, runs through the glass of the button, and is gone soon after the finger is. */
void shine(uint32_t id, Rect r, float radius, Color c);
static inline bool button(uint32_t id, Rect r) { hot(id, r); return clicked(id); }
/* A level that is pulled up or along: gives the new value while it is. */
struct Pull { bool held; float value, past; };
Pull level(uint32_t id, Rect r, float value, bool upright);

/* ---- colours inside apps ---- */

struct Theme { Color page, card, text, quiet, line, accent, on_accent, soft, warn; bool dark; };
extern Theme theme;
Theme theme_for(bool dark);

/* ---- a page of an app ---- */

/* ---- typing ---- */

struct Field { char *text; int cap, len, caret; };
enum { type_text, type_plain, type_line, type_command };                /* sentences with corrections; exactly as typed; a single line of words */
void keyboard_for(Field *f, int kind, const char *enter);              /* call in every frame in which the field is being written in */
bool keyboard_entered();                                /* the enter key of a single line */
float keyboard_top();                                   /* where it begins now; H when there is none */
bool keyboard_draw();                                   /* whether it moves */
bool keyboard_hide();                                   /* was it there? */
void keyboard_forget();
void field_set(Field &f, const char *s);
void field_insert(Field &f, const char *s);

struct Page {
    float y, room, x, wide;                             /* where the next thing goes; the width of the cards */
    Scroll *scroll;
    float top;
    uint32_t id;
};
Page page_begin(uint32_t id, Scroll &s, const char *title, bool back, float bottom);
void page_end(Page &p);
bool page_back(const Page &p);
void card_begin(Page &p, float height);
void card_end(Page &p);
void note(Page &p, const char *s);
void fact(Page &p, const char *name, const char *value, bool first);
bool row(Page &p, uint32_t id, Symbol s, Color c, const char *name, const char *value, bool first);
bool toggle(Page &p, uint32_t id, const char *name, bool &on, bool first);
bool wide_button(Page &p, uint32_t id, const char *name, bool strong);
int choices(Rect r, uint32_t id, const char *const *names, int n, int chosen);      /* returns the chosen one */
void page_level(Page &p, uint32_t id, Symbol s, const char *device_name, float &value);

/* ---- shared by the apps and the shell ---- */

extern float safe_top, safe_bottom, nav_top;
void settings_open(int page);                           /* 0: the first page */
extern int light_now;                                   /* the wallpaper: 0 to 7 */
int light_for(int choice);
void choices_changed();
void page_top(const Page &p, const char *title, bool back);
Lens control(float radius, float k);                    /* the glass of controls inside apps */
Rect top_button(uint32_t id, float x, Symbol s, bool &hit);          /* a round one in the bar at the top; x: its middle; negative: from the right */
void keyboard_show();                                   /* after it was put away */
void field_line(Field &f, uint32_t id, Rect r, const char *hint, bool on, bool &tapped);       /* a field of one line */
