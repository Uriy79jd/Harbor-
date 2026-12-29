/* Draws a live wallpaper with OpenGL ES 3 into what is bound as frame buffer 0. All of it on one thread. */
#include "move.h"
enum { WALL_GROUND, WALL_LOW, WALL_MIDDLE, WALL_TOP, WALL_GUST, WALL_PICTURES };
const char *wall_start(void);                                   /* NULL, or what went wrong */
void wall_picture(int which, int w, int h, const void *rgba, int smaller);     /* smaller: the screen is much smaller than the picture */
void wall_about(int glass, int layers, const float *boxes, const float *discs);
void wall_draw(int w, int h);                                   /* after move_step() */
void wall_place(int w, int h, float *x, float *y);              /* from points of the screen to the wallpaper's own units */
void wall_end(void);
