/* The graphics driver on a computer without an iPhone's screen: Mesa draws, and frames can be kept as pictures (HB_SHOTS=<folder>). */
#include "../runtime/harbor_internal.h"
#include <stdio.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
static EGLDisplay d;
static EGLConfig cfg;
static int frame;
bool hb_gpu_used;

bool hb_gl_ready(void)
{
    hb_gpu_used = true;
    if (d) return true;
    d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint n;
    return eglInitialize(d, NULL, NULL) && eglBindAPI(EGL_OPENGL_ES_API) && eglChooseConfig(d, (EGLint[]){ EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, 0x40, EGL_NONE }, &cfg, 1, &n) && n;
}
void *hb_gl_context(void *share) { return eglCreateContext(d, cfg, share, (EGLint[]){ EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE }); }
bool hb_gl_current(void *c)
{
    if (!d) return !c;
    bool ok = eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c);
    return ok || !c;
}
bool hb_gl_screen(void *c) { (void)c; return false; }
void hb_gl_drop(void *c) { eglDestroyContext(d, c); }
void hb_gl_show(void *c, int w, int h)
{
    (void)c;
    const char *to = getenv("HB_SHOTS"), *every = getenv("HB_EVERY");
    int e = every ? atoi(every) : 1;
    if (!to || frame++ % e) return;
    char name[500];
    snprintf(name, sizeof name, "%s/%05d.ppm", to, frame - 1);
    uint8_t *p = malloc((size_t)w * (size_t)h * 4);
    GLint was;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &was);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p);
    FILE *f = fopen(name, "wb");
    if (f) {
        fprintf(f, "P6 %d %d 255\n", w, h);
        for (int y = h - 1; y >= 0; y--) for (int x = 0; x < w; x++) fwrite(p + (y * w + x) * 4, 1, 3, f);
        fclose(f);
    }
    free(p);
}

int64_t hb_gl_camera(void *c, int32_t *size) { (void)c; (void)size; return 0; }
