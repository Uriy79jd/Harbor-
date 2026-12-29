/* The weather app's sky. It is drawn by the graphics processor alone: sky.c knows only OpenGL ES 3, so it can be tried anywhere (try.c). */
enum { SKY_CLOUD, SKY_RAIN, SKY_SNOW, SKY_FOG, SKY_THUNDER, SKY_WIND, SKY_SUN, SKY_MOON, SKY_LEDGE, SKY_LEFT, SKY_RIGHT, SKY_CALM, SKY_VALUES };
/* cloud, rain, snow, fog, thunder: 0 to 1. wind: -1 to 1, the way things drift. sun: its height, -1 (midnight) to 1 (noon), 0 at sunrise and sunset.
 * moon: its age, 0 to 1 (0.5 is full). ledge, left, right: the upper edge of the first card, in parts of the screen from above and from the left,
 * on which rain splashes and snow settles (ledge < 0: none). calm: 0 to 1, how much text lies over the sky; it then gets darker and quieter. */
const char *sky_start(void);                                        /* NULL, or what went wrong */
void sky_draw(int w, int h, double seconds, const float *values);   /* onto what is bound as frame buffer 0 */
void sky_end(void);
