/* Drawing for Harbor's home program: the light, panes of glass, shapes, letters. Everything is in points of the screen. */
#pragma once
#include <stdint.h>
#include "symbols.h"

struct Vec { float x, y; };
struct Color { float r, g, b, a; };
struct Rect {
    float x, y, w, h;
    float mx() const { return x + w / 2; }
    float my() const { return y + h / 2; }
    bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Rect inset(float d) const { return { x + d, y + d, w - 2 * d, h - 2 * d }; }
    Rect scaled(float s) const { return { x + w * (1 - s) / 2, y + h * (1 - s) / 2, w * s, h * s }; }
    Rect moved(float dx, float dy) const { return { x + dx, y + dy, w, h }; }
};

/* The colours of one time of day. */
struct Palette { float top[3], mid[3], low[3], sun[3], deep[3], height, size, dark, style; };
enum { wallpapers = 8, wall_clock = 4, wall_photo = 7 };
extern const Palette palettes[wallpapers];  /* the first four follow the clock; the fifth is the clock itself */
Palette blend(const Palette &a, const Palette &b, float t);

struct Light {                              /* how the scene is lit and seen at this moment */
    Palette palette;
    float time, tilt, mist, zoom, strength, shade, drop;
    float ripples[4][4];
    bool sea;                               /* the harbour; otherwise the wallpaper */
    float photo, swell;                     /* how much of the photo shows; how far the sheets have come apart, as on the lock screen */
};
extern Light light;

enum Face { Regular, Medium, Bold, Large, Signs_, Huge, Mono };
enum Align { Left, Center, Right };

struct State { float s, ox, oy, alpha; Rect clip; float clip_radius; bool live; };       /* live: what is drawn can be touched */
extern State now;
extern float W, H, PX;                      /* the screen in points, and pixels per point */
extern bool choice_effects;                 /* glass that bends light, or plain */
extern bool moving_picture;                 /* something was drawn that never rests: the sea */

bool gfx_open(int w, int h, float scale, const char *letters);
bool load_emoji(const char *order, const uint8_t *rgba, int w, int h);
extern char emoji_all[4096];                /* every emoji there is, one after the other */
extern int emoji_groups[12], emoji_ngroups, emoji_count;
uint32_t next(const char *&s);              /* the next character of a text */
float width_to(Face f, float size, const char *s, const char *end);
int lay_out(Face f, float size, float room, const char *s, int *starts, int cap);        /* where its lines begin */
void gfx_scale(float scale);                 /* pixels per point */
void gfx_begin();                           /* a black screen */
void gfx_end();
State enter(float x, float y, float scale); /* what follows is drawn there; put `now` back when done */

void scene(float opacity);                                          /* the whole screen */
void scene_in(Rect r, float radius, const Palette &p, Rect part, float opacity);  /* a part of a scene, a screen wide, in a frame */
struct Glass { float radius, frost = 1, strength = 1, opacity = 1; Color tint = { 0, 0, 0, 0 }; float glow = 0; Vec shift = { 0, 0 }; float map = 1; Vec origin = { 0, 0 }; };
void glass(Rect r, const Glass &g);

/* Glass over what has been drawn so far, in an app: first take a picture of a part of the screen, then look at it through the glass. */
void behind(Rect r);
struct Lens { float radius, blur = 5, strength = 1, opacity = 1; Color tint = { 1, 1, 1, .20f }; float glow = 0, shadow = 1; };
void lens(Rect r, const Lens &g);
void backdrop(float blur, Color tint, float opacity);               /* everything drawn so far, blurred */
void glass_text(float size, float x, float base, const char *s, float strength, float opacity);      /* digits made of glass, over the wallpaper; x: their middle */

/* Pictures. */
unsigned image_make(const uint8_t *rgba, int w, int h);
void image_free(unsigned id);
void image(unsigned id, Rect r, float radius, Rect part, float opacity = 1);      /* part: of the picture, 0 to 1 */
void photo_wallpaper(unsigned id);

void box(Rect r, float radius, Color c);
void box(Rect r, float radius, Color top, Color bottom);
void ring(Rect r, float radius, float width, Color c);
void arc(Vec m, float radius, float width, float from, float turn, Color c);        /* in turns, from the top */
void line(Vec a, Vec b, float width, Color c);
void glow(Vec m, float radius, Color c);
void spark(Vec m, float radius, Color c);                           /* light added to what is there; on the screen itself */
void symbol(Symbol s, Vec m, float size, Color c);
float text(Face f, float size, float x, float base, Color c, const char *s, Align a = Left);       /* returns how wide it is */
float width(Face f, float size, const char *s);
void text_in(Face f, float size, float x, float base, float room, Color c, const char *s, Align a = Left);   /* shortened with … if it must be */
int wrap(Face f, float size, float x, float base, float room, float leading, Color c, const char *s, bool draw = true);    /* returns the lines */

static inline Color with(Color c, float a) { return { c.r, c.g, c.b, c.a * a }; }
static inline Color mix(Color a, Color b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t }; }
static inline Color hex(uint32_t v, float a = 1) { return { (v >> 16 & 255) / 255.f, (v >> 8 & 255) / 255.f, (v & 255) / 255.f, a }; }
