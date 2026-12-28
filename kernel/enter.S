/* Between a program and the kernel. The converter turned each `svc` into a jump that pushes x16 and x30 on the program's stack and arrives at
 * k_entry with x30 naming the way back. Everything is kept in the thread's k_regs, and the kernel works on the thread's own host stack. */
#ifdef __APPLE__
#define NAME(n) _##n
#else
#define NAME(n) n
#endif
    .text
    .p2align 4
    .globl NAME(k_entry)
NAME(k_entry):
#ifdef __APPLE__
    mrs x16, tpidrro_el0
    and x16, x16, #~7
    ldr x16, [x16, #(510 * 8)]
#else
    mrs x16, tpidr_el0
    ldr x16, [x16, #32]
#endif
    stp x0, x1, [x16]
    stp x2, x3, [x16, #16]
    stp x4, x5, [x16, #32]
    stp x6, x7, [x16, #48]
    stp x8, x9, [x16, #64]
    stp x10, x11, [x16, #80]
    stp x12, x13, [x16, #96]
    stp x14, x15, [x16, #112]
    stp x17, x18, [x16, #136]
    stp x19, x20, [x16, #152]
    stp x21, x22, [x16, #168]
    stp x23, x24, [x16, #184]
    stp x25, x26, [x16, #200]
    stp x27, x28, [x16, #216]
    stp x29, x30, [x16, #232]
    mov x17, sp
    stp x17, x30, [x16, #248]
    mrs x9, nzcv
    mrs x10, fpsr
    mrs x11, fpcr
    stp x9, x10, [x16, #264]
    str x11, [x16, #280]
    add x9, x16, #288
    stp q0, q1, [x9]
    stp q2, q3, [x9, #32]
    stp q4, q5, [x9, #64]
    stp q6, q7, [x9, #96]
    stp q8, q9, [x9, #128]
    stp q10, q11, [x9, #160]
    stp q12, q13, [x9, #192]
    stp q14, q15, [x9, #224]
    stp q16, q17, [x9, #256]
    stp q18, q19, [x9, #288]
    stp q20, q21, [x9, #320]
    stp q22, q23, [x9, #352]
    stp q24, q25, [x9, #384]
    stp q26, q27, [x9, #416]
    stp q28, q29, [x9, #448]
    stp q30, q31, [x9, #480]
    ldr x17, [x16, #800]
    mov sp, x17
    msr fpcr, xzr
    mov x19, x16
    mov x0, x16
    mov x29, #0
    bl NAME(k_syscall)
leave:                                      /* x19: the thread; w0: whether it is over */
    cbnz w0, over
    add x9, x19, #808                       /* in_kernel, and next to it kicked: whoever sets that one looks at the first afterwards */
    stlrb wzr, [x9]
    .globl NAME(k_resume)
NAME(k_resume):                             /* from here to k_resume_end the program's registers are all still in the thread */
    add x9, x9, #1
    ldarb w9, [x9]
    cbnz w9, NAME(k_again_entry)
    mov x16, x19
                                            /* x16 itself becomes the address to go on at, which no program can tell */
    add x9, x16, #288
    ldp q0, q1, [x9]
    ldp q2, q3, [x9, #32]
    ldp q4, q5, [x9, #64]
    ldp q6, q7, [x9, #96]
    ldp q8, q9, [x9, #128]
    ldp q10, q11, [x9, #160]
    ldp q12, q13, [x9, #192]
    ldp q14, q15, [x9, #224]
    ldp q16, q17, [x9, #256]
    ldp q18, q19, [x9, #288]
    ldp q20, q21, [x9, #320]
    ldp q22, q23, [x9, #352]
    ldp q24, q25, [x9, #384]
    ldp q26, q27, [x9, #416]
    ldp q28, q29, [x9, #448]
    ldp q30, q31, [x9, #480]
    ldp x9, x10, [x16, #264]
    ldr x11, [x16, #280]
    msr nzcv, x9
    msr fpsr, x10
    msr fpcr, x11
    ldr x17, [x16, #248]
    mov sp, x17
    ldp x0, x1, [x16]
    ldp x2, x3, [x16, #16]
    ldp x4, x5, [x16, #32]
    ldp x6, x7, [x16, #48]
    ldp x8, x9, [x16, #64]
    ldp x10, x11, [x16, #80]
    ldp x12, x13, [x16, #96]
    ldp x14, x15, [x16, #112]
    ldr x17, [x16, #136]
    ldp x19, x20, [x16, #152]
    ldp x21, x22, [x16, #168]
    ldp x23, x24, [x16, #184]
    ldp x25, x26, [x16, #200]
    ldp x27, x28, [x16, #216]
    ldp x29, x30, [x16, #232]
    ldr x16, [x16, #256]
    br x16
    .globl NAME(k_resume_end)
NAME(k_resume_end):

/* Where a signal of the host puts a thread that ran program code: x19 is the thread, sp its host stack. */
    .globl NAME(k_again_entry)
NAME(k_again_entry):
    mov w9, #1
    strb w9, [x19, #808]
    msr fpcr, xzr
    mov x0, x19
    mov x29, #0
    bl NAME(k_again)
    b leave
over:
    mov x0, x19
    b NAME(k_leave)

    .globl NAME(k_enter)
    .p2align 4
NAME(k_enter):
    stp x29, x30, [sp, #-160]!
    mov x29, sp
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    stp d8, d9, [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mov x9, sp
    str x9, [x0, #800]
    mov x19, x0
    mov w0, #0
    b leave

    .globl NAME(k_leave)
    .p2align 4
NAME(k_leave):
    ldr x9, [x0, #800]
    mov sp, x9
    msr fpcr, xzr
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    ldp d8, d9, [sp, #96]
    ldp d10, d11, [sp, #112]
    ldp d12, d13, [sp, #128]
    ldp d14, d15, [sp, #144]
    ldp x29, x30, [sp], #160
    ret

/* k_switch(from, to): goes on where another k_switch with that stack stopped, and says where this one did. */
    .globl NAME(k_switch)
    .p2align 4
NAME(k_switch):
    stp x29, x30, [sp, #-160]!
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    stp d8, d9, [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mov x9, sp
    str x9, [x0]
    mov sp, x1
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    ldp d8, d9, [sp, #96]
    ldp d10, d11, [sp, #112]
    ldp d12, d13, [sp, #128]
    ldp d14, d15, [sp, #144]
    ldp x29, x30, [sp], #160
    ret
#ifndef __APPLE__
    .section .note.GNU-stack,"",%progbits
#endif
