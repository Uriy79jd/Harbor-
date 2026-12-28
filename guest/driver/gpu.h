/* The way out of an OpenHarmony program to the phone's graphics: a system call of Harbor's own. */
#pragma once
#include <stdint.h>
#define DRIVER __attribute__((visibility("default")))
static inline int64_t gpu(int64_t n, const uint64_t *args)
{
    register uint64_t x8 __asm__("x8") = 0x4842;
    register uint64_t x0 __asm__("x0") = (uint64_t)n;
    register const uint64_t *x1 __asm__("x1") = args;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return (int64_t)x0;
}
static inline uint64_t bits(float f) { union { float f; uint32_t u; } v = { f }; return v.u; }
/* What the kernel answers to besides OpenGL's own functions. */
enum { GPU_OPEN = 1000, GPU_CONTEXT, GPU_CURRENT, GPU_SHOW, GPU_DROP };
