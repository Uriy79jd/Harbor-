/* Between the graphics driver that programs load (driver.c, driver.S) and the kernel (kernel/gpu_apple.m). A call has its number in x8. */
#pragma once
enum {
    GPU_GL = 0x10000,                       /* + the place in names.h: that function of OpenGL ES, all its arguments where they are */
    GPU_CONTEXT = 0x20000,                  /* another context to share with or 0: a context */
    GPU_CONTEXT_END,                        /* context */
    GPU_SURFACE,                            /* width, height, bits (1 depth, 2 stencil): something to draw on */
    GPU_SURFACE_END,                        /* surface */
    GPU_CURRENT,                            /* context or 0, surface or 0 */
    GPU_SHOW,                               /* surface, buffer's fd, width, height, stride, swapped: copy it there */
    GPU_IMAGE,                              /* fd, width, height, stride, swapped, the system's number for its format: a buffer to use as a texture */
    GPU_IMAGE_END,                          /* image */
    GPU_FENCE,                              /* everything so far on its way; an fd that says when, or -1 if there is nothing to wait for */
    GPU_LAST
};
