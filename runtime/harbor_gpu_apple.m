/* The iPhone's side of the graphics driver: Apple's OpenGL ES, drawing into the layer of the app's one view. */
#import <TargetConditionals.h>
#if TARGET_OS_IPHONE
#define GLES_SILENCE_DEPRECATION
#import <OpenGLES/EAGL.h>
#import <OpenGLES/ES3/gl.h>
#import <QuartzCore/QuartzCore.h>
#include "harbor_internal.h"

static CAEAGLLayer *screen;

void hb_set_screen(void *layer)
{
    screen = (__bridge CAEAGLLayer *)layer;
}

bool hb_gl_ready(void) { return screen != nil; }

void *hb_gl_context(void *share)
{
    EAGLContext *with = (__bridge EAGLContext *)share;
    EAGLContext *c = with ? [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3 sharegroup:with.sharegroup] : [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    return c ? (void *)CFBridgingRetain(c) : NULL;
}

bool hb_gl_current(void *c) { return [EAGLContext setCurrentContext:(__bridge EAGLContext *)c]; }
bool hb_gl_screen(void *c) { return [(__bridge EAGLContext *)c renderbufferStorage:GL_RENDERBUFFER fromDrawable:screen]; }
void hb_gl_drop(void *c) { CFBridgingRelease(c); }

void hb_gl_show(void *c, int w, int h)
{
    (void)w; (void)h;
    [(__bridge EAGLContext *)c presentRenderbuffer:GL_RENDERBUFFER];
}
#endif
