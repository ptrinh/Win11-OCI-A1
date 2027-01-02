#ifdef __aarch64__
// void pn_enter(const uint64_t regs[33]);  x0..x30, sp, pc
// Loads the Windows register state and jumps to it. x16 and x17 are intra-procedure
// scratch registers in the Windows ABI, so they carry no state into the new context.
    .text
    .global pn_enter
    .type pn_enter, %function
    .p2align 2
pn_enter:
    mov     x16, x0
    ldr     x17, [x16, #31*8]
    mov     sp, x17
    ldp     x0, x1, [x16, #0]
    ldp     x2, x3, [x16, #16]
    ldp     x4, x5, [x16, #32]
    ldp     x6, x7, [x16, #48]
    ldp     x8, x9, [x16, #64]
    ldp     x10, x11, [x16, #80]
    ldp     x12, x13, [x16, #96]
    ldr     x14, [x16, #112]
    ldr     x15, [x16, #120]
    ldp     x18, x19, [x16, #144]
    ldp     x20, x21, [x16, #160]
    ldp     x22, x23, [x16, #176]
    ldp     x24, x25, [x16, #192]
    ldp     x26, x27, [x16, #208]
    ldp     x28, x29, [x16, #224]
    ldr     x30, [x16, #240]
    ldr     x17, [x16, #256]
    br      x17
    .size pn_enter, .-pn_enter

// int pn_save(uint64_t regs[23]), void pn_back(const uint64_t regs[23]): Jump in thread.hpp.
    .global pn_save
    .type pn_save, %function
    .p2align 2
pn_save:
    stp     x18, x19, [x0, #0]
    stp     x20, x21, [x0, #16]
    stp     x22, x23, [x0, #32]
    stp     x24, x25, [x0, #48]
    stp     x26, x27, [x0, #64]
    stp     x28, x29, [x0, #80]
    mov     x9, sp
    stp     x30, x9, [x0, #96]
    stp     d8, d9, [x0, #112]
    stp     d10, d11, [x0, #128]
    stp     d12, d13, [x0, #144]
    stp     d14, d15, [x0, #160]
    mov     w0, #0
    ret
    .size pn_save, .-pn_save

    .global pn_back
    .type pn_back, %function
    .p2align 2
pn_back:
    ldp     x18, x19, [x0, #0]
    ldp     x20, x21, [x0, #16]
    ldp     x22, x23, [x0, #32]
    ldp     x24, x25, [x0, #48]
    ldp     x26, x27, [x0, #64]
    ldp     x28, x29, [x0, #80]
    ldp     x30, x9, [x0, #96]
    ldp     d8, d9, [x0, #112]
    ldp     d10, d11, [x0, #128]
    ldp     d12, d13, [x0, #144]
    ldp     d14, d15, [x0, #160]
    mov     sp, x9
    mov     w0, #1
    ret
    .size pn_back, .-pn_back

// Where a stub of ntdll.dll or win32u.dll goes that needs no signal (g_direct in syscall.hpp): x16 is the service's number, x17 is
// free, x18 the TEB, and all else the program's. Its registers go into a ucontext_t, from `regs` on, at the top of a stack of the
// kernel's; the program's own may have no room. They all come back: a program may count on more than the calling convention says.
#define FRAME  0x1FF0   /* kTebDirectFrame */
#define SP_    248      /* from `regs` */
#define PC     256
#define PSTATE 264
#define FPSR   288      /* fpsimd_context: FPSR and FPCR, 32 bits each, and V */
#define V      296
#define REGS   312      /* `regs` from the siginfo_t before it, which the stack begins below */
#define UC     184      /* and from its ucontext_t */
    .global pn_direct_entry
    .type pn_direct_entry, %function
    .p2align 6
pn_direct_entry:
    ldr     x17, [x18, #FRAME]
    stp     x0, x1, [x17, #0]
    stp     x2, x3, [x17, #16]
    stp     x4, x5, [x17, #32]
    stp     x6, x7, [x17, #48]
    stp     x8, x9, [x17, #64]
    stp     x10, x11, [x17, #80]
    stp     x12, x13, [x17, #96]
    stp     x14, x15, [x17, #112]
    stp     x16, xzr, [x17, #128]
    stp     x18, x19, [x17, #144]
    stp     x20, x21, [x17, #160]
    stp     x22, x23, [x17, #176]
    stp     x24, x25, [x17, #192]
    stp     x26, x27, [x17, #208]
    stp     x28, x29, [x17, #224]
    mov     x9, sp
    stp     x30, x9, [x17, #240]
    mrs     x10, nzcv
    str     x10, [x17, #PSTATE]
    mrs     x11, fpsr
    mrs     x12, fpcr
    add     x13, x17, #V
    stp     w11, w12, [x13, #FPSR - V]
    stp     q0, q1, [x13, #0]
    stp     q2, q3, [x13, #32]
    stp     q4, q5, [x13, #64]
    stp     q6, q7, [x13, #96]
    stp     q8, q9, [x13, #128]
    stp     q10, q11, [x13, #160]
    stp     q12, q13, [x13, #192]
    stp     q14, q15, [x13, #224]
    stp     q16, q17, [x13, #256]
    stp     q18, q19, [x13, #288]
    stp     q20, q21, [x13, #320]
    stp     q22, q23, [x13, #352]
    stp     q24, q25, [x13, #384]
    stp     q26, q27, [x13, #416]
    stp     q28, q29, [x13, #448]
    stp     q30, q31, [x13, #480]
    mov     x19, x17
    sub     x9, x17, #REGS
    mov     sp, x9
    mov     x29, #0
    mov     x30, #0
    mov     w0, w16
    sub     x1, x17, #UC
    bl      pn_direct_call
    tbnz    w0, #0, 1f

    mov     x17, x19
    add     x13, x17, #V
    ldp     q0, q1, [x13, #0]
    ldp     q2, q3, [x13, #32]
    ldp     q4, q5, [x13, #64]
    ldp     q6, q7, [x13, #96]
    ldp     q8, q9, [x13, #128]
    ldp     q10, q11, [x13, #160]
    ldp     q12, q13, [x13, #192]
    ldp     q14, q15, [x13, #224]
    ldp     q16, q17, [x13, #256]
    ldp     q18, q19, [x13, #288]
    ldp     q20, q21, [x13, #320]
    ldp     q22, q23, [x13, #352]
    ldp     q24, q25, [x13, #384]
    ldp     q26, q27, [x13, #416]
    ldp     q28, q29, [x13, #448]
    ldp     q30, q31, [x13, #480]
    ldp     w11, w12, [x13, #FPSR - V]
    msr     fpsr, x11
    msr     fpcr, x12
    ldr     x10, [x17, #PSTATE]
    msr     nzcv, x10
    ldp     x30, x9, [x17, #240]
    mov     sp, x9
    ldp     x0, x1, [x17, #0]
    ldp     x2, x3, [x17, #16]
    ldp     x4, x5, [x17, #32]
    ldp     x6, x7, [x17, #48]
    ldp     x8, x9, [x17, #64]
    ldp     x10, x11, [x17, #80]
    ldp     x12, x13, [x17, #96]
    ldp     x14, x15, [x17, #112]
    ldr     x16, [x17, #128]
    ldp     x18, x19, [x17, #144]
    ldp     x20, x21, [x17, #160]
    ldp     x22, x23, [x17, #176]
    ldp     x24, x25, [x17, #192]
    ldp     x26, x27, [x17, #208]
    ldp     x28, x29, [x17, #224]
    ldr     x17, [x17, #PC]
    br      x17

1:  mov     x8, #139            // rt_sigreturn, which finds its frame at sp
    svc     #0
    brk     #1
    .size pn_direct_entry, .-pn_direct_entry

    .section .note.GNU-stack,"",%progbits
#endif
