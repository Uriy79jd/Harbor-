/* Draws a night harbour straight to the screen device, 60 times a second if it can. */
#include <fcntl.h>
#include <linux/fb.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "check.h"

#ifndef FBIO_WAITFORVSYNC
#define FBIO_WAITFORVSYNC _IOW('F', 0x20, uint32_t)
#endif
#ifndef FRAMES
#define FRAMES 180
#endif

static inline uint32_t rgb(float r, float g, float b)
{
    int R = r > 255 ? 255 : r, G = g > 255 ? 255 : g, B = b > 255 ? 255 : b;
    return 0xff000000u | (uint32_t)B << 16 | (uint32_t)G << 8 | (uint32_t)R;
}

int main(void)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    int fd = open("/dev/graphics/fb0", O_RDWR);
    int good = fd >= 0 && !ioctl(fd, FBIOGET_VSCREENINFO, &v) && !ioctl(fd, FBIOGET_FSCREENINFO, &f) && v.bits_per_pixel == 32;
    check("open the screen", good);
    if (!good) return finish();
    int w = v.xres, h = v.yres, sea = h * 58 / 100, stride = f.line_length / 4;
    uint32_t *mem = mmap(NULL, (size_t)f.line_length * v.yres_virtual, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    check("map its memory", mem != MAP_FAILED);
    if (mem == MAP_FAILED) return finish();

    double t0 = now_ms();
    for (int n = 0; n < FRAMES; n++) {
        float t = n / 60.0f;
        uint32_t *px = mem + (size_t)(n & 1) * h * stride;
        float mx = w * 0.68f, my = h * 0.2f, r = w * 0.09f;
        for (int y = 0; y < sea; y++) {
            float k = (float)y / sea;
            uint32_t sky = rgb(8 + 60 * k * k, 14 + 62 * k * k, 40 + 82 * k);
            for (int x = 0; x < w; x++) px[y * stride + x] = sky;
        }
        for (int y = my - r; y <= my + r; y++)
            for (int x = mx - r; x <= mx + r; x++) {
                float d = sqrtf((x - mx) * (x - mx) + (y - my) * (y - my)), a = r - d;
                if (a > 0) { a = a > 1 ? 1 : a; px[y * stride + x] = rgb(20 + 230 * a, 30 + 212 * a, 60 + 160 * a); }
            }
        for (int y = sea; y < h; y++) {
            float k = (float)(y - sea) / (h - sea), dist = 6 + 60 * k;
            float shift = sinf(y * 0.9f / (1 + 3 * k) - t * 3.0f);
            for (int x = 0; x < w; x++) {
                float g = 1 - fabsf(x - mx - shift * dist * 0.5f) / (dist + 14);
                float s = g > 0 ? g * (0.55f + 0.45f * shift) : 0;
                px[y * stride + x] = rgb(10 + 10 * (1 - k) + 200 * s, 24 + 26 * (1 - k) + 180 * s, 54 + 40 * (1 - k) + 110 * s);
            }
        }
        /* A small boat, rising and falling. */
        int bx = (int)(w * 0.3f + 40 * sinf(t * 0.5f)), by = sea + h / 14 + (int)(5 * sinf(t * 2));
        for (int y = 0; y < 26; y++)
            for (int x = -58 + y; x <= 58 - y; x++) px[(by + y) * stride + bx + x] = rgb(196, 84, 60);
        for (int y = 0; y < 110; y++)
            for (int x = 4; x < 4 + (y * 52) / 110; x++) px[(by - 116 + y) * stride + bx + x] = rgb(238, 232, 218);
        for (int y = 0; y < 120; y++)
            for (int x = -1; x <= 1; x++) px[(by - 120 + y) * stride + bx + x] = rgb(120, 90, 70);
        v.yoffset = (n & 1) * h;
        good &= !ioctl(fd, FBIOPAN_DISPLAY, &v);
        uint32_t zero = 0;
        ioctl(fd, FBIO_WAITFORVSYNC, &zero);
    }
    double ms = now_ms() - t0;
    check("draw an animation", good);
    printf("  frames_per_second=%.1f\n", FRAMES * 1000.0 / ms);
    close(fd);
    return finish();
}
