/* How a live wallpaper moves. No system functions and no graphics in here, so that the phone, a computer and a web page (as WebAssembly) all use the same.
 * Places are in units of the wallpaper's width; y goes down to about 2.17. */
enum { GX = 40, GY = 84, GRAINS = 900, SOURCES = 2100 };
#define CELL (1 / 37.0f)                    /* between two points of the field; point (1, 1) is the screen's upper left corner */
typedef struct {
    float field[GY][GX][4];                 /* how far things are pushed (x, y), how much they are pressed together there, light under the finger */
    float offset[3][2];                     /* of every layer */
    float light[2];                         /* where the light comes from, length 1 */
    float phase;                            /* the time of what moves by itself: runs slower and stops when nobody has touched for a while */
    float grain[GRAINS][8]; int grains;     /* flying: x, y, size, cover, red, green, blue, 0 */
} moving;
extern moving move;
extern float move_sources[SOURCES][8];      /* where grains come from: x, y, gust, layer, red, green, blue (0..1), 0 */
void move_start(int glass, int layers, int sources, float wind_x, float wind_y);
void move_touch(float x, float y, int down);
void move_wake(float how_much);             /* the screen went on or was unlocked: a gust for the sand, the glass slides together */
int move_step(float seconds);               /* 0: at rest, 1: moves a little by itself, 2: moves quickly */
