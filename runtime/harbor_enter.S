/* Crossing between this app's code and a program's. Apple arm64 only. Offsets follow hb_ctx in harbor_internal.h. */
#if defined(__APPLE__) && defined(__aarch64__)
.text
.p2align 2

/* void hb_enter(const hb_ctx *c, uint64_t *saved_sp): go to the program; comes back through hb_leave_to. */
.globl _hb_enter
_hb_enter:
    sub sp, sp, #176
    stp x19, x20, [sp, #0]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
    stp d8,  d9,  [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mrs x9, fpcr
    str x9, [sp, #160]
    mov x9, sp
    str x9, [x1]

/* void hb_jump(const hb_ctx *c): go there for good. */
.globl _hb_jump
_hb_jump:
    mov x16, x0
    add x9, x16, #272
    ldp q0,  q1,  [x9, #0]
    ldp q2,  q3,  [x9, #32]
    ldp q4,  q5,  [x9, #64]
    ldp q6,  q7,  [x9, #96]
    ldp q8,  q9,  [x9, #128]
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
    ldr x9, [x16, #248]
    ldr x17, [x16, #256]
    mov sp, x9
    ldp x0,  x1,  [x16, #0]
    ldp x2,  x3,  [x16, #16]
    ldp x4,  x5,  [x16, #32]
    ldp x6,  x7,  [x16, #48]
    ldp x8,  x9,  [x16, #64]
    ldp x10, x11, [x16, #80]
    ldp x12, x13, [x16, #96]
    ldp x14, x15, [x16, #112]
    ldr x19,      [x16, #152]
    ldp x20, x21, [x16, #160]
    ldp x22, x23, [x16, #176]
    ldp x24, x25, [x16, #192]
    ldp x26, x27, [x16, #208]
    ldp x28, x29, [x16, #224]
    ldr x30,      [x16, #240]
    br x17

/* void hb_leave_to(uint64_t saved_sp): drop whatever stack we are on and return from hb_enter. */
.globl _hb_leave_to
_hb_leave_to:
    mov sp, x0
    ldr x9, [sp, #160]
    msr fpcr, x9
    ldp x19, x20, [sp, #0]
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x25, x26, [sp, #48]
    ldp x27, x28, [sp, #64]
    ldp x29, x30, [sp, #80]
    ldp d8,  d9,  [sp, #96]
    ldp d10, d11, [sp, #112]
    ldp d12, d13, [sp, #128]
    ldp d14, d15, [sp, #144]
    add sp, sp, #176
    ret

/* void hb_return_to(uint64_t sp, uint64_t pc): the rest of the trampoline, for a frame that is not the newest. The trampoline counts on
 * our C code to leave x19 to x29 alone, but the C code that ran for this frame never returned: they have to come from the frame. */
.globl _hb_return_to
_hb_return_to:
    mov sp, x0
    mov x16, x1
    ldr x19,      [sp, #152]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    br x16

/* void hb_call_on(uint64_t sp, void (*fn)(void *), void *arg): call fn on another stack. Program stacks can be very small. */
.globl _hb_call_on
_hb_call_on:
    stp x29, x30, [sp, #-32]!
    str x19, [sp, #16]
    mov x29, sp
    mov x19, sp
    mov sp, x0
    mov x0, x2
    blr x1
    mov sp, x19
    ldr x19, [sp, #16]
    ldp x29, x30, [sp], #32
    ret
#endif
