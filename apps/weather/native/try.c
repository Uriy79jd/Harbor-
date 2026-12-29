/* Draws one picture of the sky without a phone: try WIDTH HEIGHT SECONDS OUT.ppm VALUE... (the values of sky.h). build.sh try makes it. */
#include "sky.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

int main(int n, char **a) {
    int w = atoi(a[1]), h = atoi(a[2]); float v[SKY_VALUES] = { 0 };
    for (int i = 5; i < n && i - 5 < SKY_VALUES; i++) v[i - 5] = (float)atof(a[i]);
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(d, NULL, NULL)) return puts("no EGL"), 1;
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLConfig c; EGLint k, want[] = { EGL_SURFACE_TYPE, 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE }, three[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    eglChooseConfig(d, want, &c, 1, &k); eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, eglCreateContext(d, k ? c : NULL, EGL_NO_CONTEXT, three));
    GLuint f, r; glGenFramebuffers(1, &f), glGenRenderbuffers(1, &r), glBindFramebuffer(GL_FRAMEBUFFER, f), glBindRenderbuffer(GL_RENDERBUFFER, r);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h), glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, r);
    const char *wrong = sky_start(); if (wrong) return puts(wrong), 1;
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
    sky_draw(w, h, atof(a[3]), v); unsigned char *b = malloc((size_t)(w * h * 4)); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, b); clock_gettime(CLOCK_MONOTONIC, &t1);
    FILE *o = fopen(a[4], "wb"); fprintf(o, "P6 %d %d 255\n", w, h);
    for (int y = h - 1; y >= 0; y--) for (int x = 0; x < w; x++) fwrite(b + (y * w + x) * 4, 1, 3, o);
    fclose(o); printf("%s: %.0f ms, error %x\n", a[4], (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6, glGetError());
}
