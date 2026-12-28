/* libGLESv2: each function hands its arguments to the kernel just as they came. */
    .text
    .set number, 0x10000
    .macro GL name
    .globl \name
    .type \name, %function
    .p2align 2
\name:
    movz w8, #(number & 0xffff)
    movk w8, #(number >> 16), lsl #16
    svc #0
    ret
    .size \name, . - \name
    .set number, number + 1
    .endm
#define GL(name, stack) GL name
#include "names.inc"
    .section .note.GNU-stack,"",%progbits
