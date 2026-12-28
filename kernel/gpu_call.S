/* gpu_call(function, x, q, stack, bytes, sp): calls it with x0-x7 and q0-q7 from there (q may be NULL) and that much more on the stack, which is
 * the one below sp if that is not NULL. */
#ifdef __APPLE__
    .text
    .p2align 4
    .globl _k_gpu_call
_k_gpu_call:
    stp x29, x30, [sp, #-32]!
    mov x29, sp
    str x19, [sp, #16]
    mov x19, x0
    mov x9, x1
    cbz x5, 1f
    mov sp, x5
1:  cbz x4, 3f
    add x10, x4, #15
    and x10, x10, #~15
    sub sp, sp, x10
    mov x10, #0
2:  ldr w11, [x3, x10]
    str w11, [sp, x10]
    add x10, x10, #4
    cmp x10, x4
    b.lo 2b
3:  cbz x2, 4f
    ldp q0, q1, [x2]
    ldp q2, q3, [x2, #32]
    ldp q4, q5, [x2, #64]
    ldp q6, q7, [x2, #96]
4:  ldp x0, x1, [x9]
    ldp x2, x3, [x9, #16]
    ldp x4, x5, [x9, #32]
    ldp x6, x7, [x9, #48]
    blr x19
    mov sp, x29
    ldr x19, [sp, #16]
    ldp x29, x30, [sp], #32
    ret
#endif
