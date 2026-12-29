/* Draws a live wallpaper without a phone: try WIDTH HEIGHT PICTURES(per second) SECONDS TOUCHES < DATA > RAW RGB. TOUCHES: "t,x,y,down;..." or "t,wake;..."; try.py makes DATA. */
#include "wall.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void get(void *p, size_t n) { if (fread(p, 1, n, stdin) != n) exit(3); }
int main(int argc, char **a) {
    int w = atoi(a[1]), h = atoi(a[2]), rate = atoi(a[3]); double secs = atof(a[4]); char *todo = a[5];
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(d, NULL, NULL)) return fputs("no EGL\n", stderr), 1;
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLConfig c; EGLint k, want[] = { EGL_SURFACE_TYPE, 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE }, three[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    eglChooseConfig(d, want, &c, 1, &k); eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, eglCreateContext(d, k ? c : NULL, EGL_NO_CONTEXT, three));
    GLuint f, r; glGenFramebuffers(1, &f), glGenRenderbuffers(1, &r), glBindFramebuffer(GL_FRAMEBUFFER, f), glBindRenderbuffer(GL_RENDERBUFFER, r);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h), glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, r);
    const char *wrong = wall_start(); if (wrong) return fprintf(stderr, "%s\n", wrong), 1;
    int head[3]; float wind[2], boxes[12], discs[9]; get(head, 12), get(wind, 8), get(boxes, 48), get(discs, 36), get(move_sources, sizeof(float) * 8 * (size_t)head[2]);
    for (int i = 0; i < WALL_PICTURES; i++) { int s[2]; get(s, 8); if (!s[0]) continue; void *b = malloc((size_t)s[0] * (size_t)s[1] * 4); get(b, (size_t)s[0] * (size_t)s[1] * 4), wall_picture(i, s[0], s[1], b, w < 900), free(b); }
    wall_about(head[0], head[1], boxes, discs), move_start(head[0], head[1], head[2], wind[0], wind[1]);
    unsigned char *b = malloc((size_t)(w * h * 4)); double t_move = 0, t_draw = 0; int n = 0, last = 0;
    for (double t = 0; t < secs; t += 1.0 / rate, n++) {
        for (double when; *todo && (when = strtod(todo, NULL)) <= t; ) {
            char *q = strchr(todo, ','); float x, y; int down;
            if (!strncmp(q, ",wake", 5)) move_wake(1); else if (sscanf(q, ",%f,%f,%d", &x, &y, &down) == 3) x *= (float)w, y *= (float)h, wall_place(w, h, &x, &y), move_touch(x, y, down);
            todo = strchr(todo, ';') ? strchr(todo, ';') + 1 : todo + strlen(todo);
        }
        double t0 = now(); int m = move_step(1.0f / (float)rate); double t1 = now(); t_move += t1 - t0;
        if (m != last) fprintf(stderr, "%.2f s: %s\n", t, m == 2 ? "quick" : m ? "slow" : "at rest");
        last = m;
        wall_draw(w, h), glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, b); t_draw += now() - t1;
        for (int y = h - 1; y >= 0; y--) { static unsigned char line[3 * 4096]; for (int x = 0; x < w; x++) memcpy(line + 3 * x, b + 4 * (y * w + x), 3); fwrite(line, 3, (size_t)w, stdout); }
    }
    fprintf(stderr, "%d pictures, moving %.2f ms and drawing %.0f ms each, %d grains, error %x\n", n, t_move / n * 1e3, t_draw / n * 1e3, move.grains, glGetError());
}
