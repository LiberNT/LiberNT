
#if defined(_M_ARM64) || defined(_M_ARM64EC)
#define SYSCALLS_ARM64_STUBS 1
#else
#define SYSCALLS_ARM64_STUBS 0
#endif

#ifdef _M_ARM

/* STUB_K, STUB_U and STUB_WRAP are GNU as macros taking the argument count. */
#define SYSCALLS_GNU_AS_STUBS

    .syntax unified
    .thumb
    .set SyscallId, 0

    /* The service number travels in r12; arguments past r3 stay on the caller's stack. */
    .macro STUB_U Name, ArgCount
    .text
    .p2align 2
    .global Nt\Name
    .global Zw\Name
    .thumb_func
Nt\Name:
    .thumb_func
Zw\Name:
    movw r12, #SyscallId
    svc #1
    bx lr
    .set SyscallId, SyscallId + 1
    .endm

    .macro STUB_WRAP Name, ArgCount
    STUB_U \Name, \ArgCount
    .endm

    /* SVC from SVC mode replaces lr: keep it, which moves the stack arguments by 8. */
    .macro STUB_K Name, ArgCount
    .text
    .p2align 2
    .global Zw\Name
    .thumb_func
Zw\Name:
    push {r4, lr}
    movw r12, #SyscallId
    svc #1
    pop {r4, pc}
    .set SyscallId, SyscallId + 1
    .endm

#elif SYSCALLS_ARM64_STUBS

#include <ksarm64.h>

/* STUB_K, STUB_U and STUB_WRAP are GNU as macros taking the argument count. */
#define SYSCALLS_GNU_AS_STUBS

    .set SyscallId, 0

    .macro ARM64_ZW_CALL_NT Name, CookieOff
    /* Load current thread pointer from per-CPU PCR (tpidr_el1) */
    mrs     x19, tpidr_el1
    cbz     x19, .LZw\Name\()_call
    add     x19, x19, #PcCurrentThread
    ldr     x19, [x19]
    cbz     x19, .LZw\Name\()_call

    /* Save old PreviousMode and set to KernelMode (0) */
    ldrb    w20, [x19, #ThPreviousMode]
    strb    wzr, [x19, #ThPreviousMode]

    /*
     * Store PreviousMode in Thread->TrapFrame->Reserved with a cookie for
     * exception-unwind safety.  If Nt\Name raises or unwinds out (e.g.,
     * NtContinue via KiExceptionExit), the w20-based restore below is
     * skipped.  The cookie lets KiTrapReturn/trapc.c restore PreviousMode
     * from the trap frame after unwind.
     *
     * Preserve any outer cookie already in Reserved by spilling it to
     * the extra stack slot at sp + CookieOff.  The adjacent word at
     * CookieOff + 4 records whether the spill is valid.  On unwind the
     * slot is freed, but the new cookie survives in Reserved for the
     * trap-return path.
     */
    str     wzr, [sp, #(\CookieOff + 4)]
    ldr     x16, [x19, #ThTrapFrame]
    cbz     x16, .LZw\Name\()_no_cookie
    ldr     w17, [x16, #TfReserved]
    str     w17, [sp, #\CookieOff]
    mov     w17, #1
    str     w17, [sp, #(\CookieOff + 4)]
    movz    w17, #0x4D00
    movk    w17, #0x5056, lsl #16
    orr     w17, w17, w20
    str     w17, [x16, #TfReserved]
.LZw\Name\()_no_cookie:

.LZw\Name\()_call:
    /* Call the Nt function via indirect branch, avoiding bl's 128 MB range. */
    adrp    x16, Nt\Name
    add     x16, x16, #:lo12:Nt\Name
    blr     x16

    /* Restore PreviousMode if thread pointer was valid */
    cbz     x19, .LZw\Name\()_ret
    strb    w20, [x19, #ThPreviousMode]

    /* Restore outer cookie to TrapFrame->Reserved */
    ldr     w17, [sp, #(\CookieOff + 4)]
    cbz     w17, .LZw\Name\()_ret
    ldr     x16, [x19, #ThTrapFrame]
    cbz     x16, .LZw\Name\()_ret
    ldr     w17, [sp, #\CookieOff]
    str     w17, [x16, #TfReserved]
.LZw\Name\()_ret:
    .endm

    .macro STUB_K Name, ArgCount
    .align 2
    .global Zw\Name
Zw\Name:
    /*
     * ARM64 Zw* kernel wrapper: call Nt* with PreviousMode = KernelMode.
     *
     * Many Nt* functions check KeGetPreviousMode() and redirect via Zw*
     * when called from UserMode.  Without setting PreviousMode to KernelMode
     * here, the Nt* function would see UserMode, call Zw* again, which
     * branches back to Nt*, creating infinite recursion.
     *
     * Both paths (<=8 args and >8 args) save the old PreviousMode into a
     * callee-saved register, set KernelMode, call Nt\Name, and restore the
     * original PreviousMode before returning.
     *
     * The Nt\Name call uses adrp/add/blr to avoid the +/-128 MB range
     * limitation of the bl instruction.
     */
.if \ArgCount > 8
    /*
     * >8 args path.
     *
     * The caller placed stack arguments at [sp+0] .. [sp+(N-1)*8] where
     * N = ArgCount - 8.  We need frame space for callee-saved registers
     * (x29/x30 and x19/x20 = 32 bytes) while keeping the stack arguments
     * visible at [sp+0] for the Nt\Name callee.
     *
     * Strategy:
     *   1. Lower SP by frame_size = save_off + 48, where
     *      save_off = N*8 rounded up to 16-byte alignment.
     *   2. Save x29/x30 and x19/x20 at [sp + save_off] (prolog).
     *   3. Copy each stack argument from [sp + frame_size + i*8]
     *      down to [sp + i*8] (post-prologue, no SEH annotations needed).
     *   4. Save old PreviousMode, set KernelMode, store cookie in
     *      TrapFrame->Reserved, call, restore, return.
     *
     * Frame layout after setup (SP points to the bottom):
     *
     *   old sp + (N-1)*8   : original stack_arg[N-1]  (from caller)
     *   ...
     *   old sp + 0         : original stack_arg[0]
     *   sp + save_off + 32 : [cookie spill, valid flag]
     *   sp + save_off + 16 : [saved x19, x20]
     *   sp + save_off      : [saved x29, x30]
     *   sp + (N-1)*8       : stack_arg[N-1]  (copied for callee)
     *   ...
     *   sp + 0             : stack_arg[0]     (copied for callee)
     */
    .set _nstk, (\ArgCount - 8)
    .set _save_off, ((_nstk * 8 + 15) & ~15)
    .set _frame, (_save_off + 48)
    .set _cookie_off, (_save_off + 32)

    /* SEH unwind: begin procedure */
    .seh_proc Zw\Name

    /* Allocate frame: room for copied stack args + register save area
     * + cookie spill slot */
    sub     sp, sp, #_frame
    .seh_stackalloc _frame

    /* Save frame pointer, link register, and callee-saved registers */
    stp     x29, x30, [sp, #_save_off]
    .seh_save_fplr _save_off
    stp     x19, x20, [sp, #(_save_off + 16)]
    .seh_save_regp x19, (_save_off + 16)
    add     x29, sp, #_save_off
    .seh_add_fp _save_off
    .seh_endprologue

    /* Copy stack arguments down (unrolled, count known at assembly time).
     * This runs after seh_endprologue so no SEH annotations are needed.
     * Uses only x16 (IP0 scratch register). */
    .set _i, 0
    .rept _nstk
        ldr     x16, [sp, #(_frame + _i * 8)]
        str     x16, [sp, #(_i * 8)]
        .set _i, _i + 1
    .endr

    ARM64_ZW_CALL_NT \Name, _cookie_off
    ldp     x19, x20, [sp, #(_save_off + 16)]
    ldp     x29, x30, [sp, #_save_off]
    add     sp, sp, #_frame
    ret
    .seh_endproc
.else
    /*
     * <=8 args path.
     *
     * Kernel Zw* calls must not re-enter the SVC path. Same-EL SVC makes the
     * return path depend on a synthetic trap/exception frame even for ordinary
     * kernel calls, and a yielding service can resume with a corrupted LR.
     * Match the >8-argument path: save the caller frame, force KernelMode for
     * the Nt* body, call it directly, then restore PreviousMode and return.
     *
     * Frame layout: x29/x30 at sp+0, x19/x20 at sp+16,
     * cookie spill/valid flag at sp+32.
     */
    .seh_proc Zw\Name
    sub     sp, sp, #48
    .seh_stackalloc 48
    stp     x29, x30, [sp]
    .seh_save_fplr 0
    stp     x19, x20, [sp, #16]
    .seh_save_regp x19, 16
    add     x29, sp, #0
    .seh_add_fp 0
    .seh_endprologue

    ARM64_ZW_CALL_NT \Name, 32
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp]
    add     sp, sp, #48
    ret
    .seh_endproc
.endif
    .set SyscallId, SyscallId + 1
    .endm

    .macro STUB_WRAP Name, ArgCount
    .align 4
    .global Nt\Name
Nt\Name:
    svc #SyscallId
    ret
    .quad 0
    /* Keep the raw service callable after CHPE patches the Nt entry. */
    .global Zw\Name
Zw\Name:
    svc #SyscallId
    ret
    .quad 0
    .set SyscallId, SyscallId + 1
    .endm

#ifdef __arm64ec__
    /* From x64: x9 is the function, x4 the stack of the caller with argument 5 at 32, x8 takes the result. */
    .macro ARM64EC_ENTRY_THUNK ArgCount
    .ifndef SyscallEntryThunk\ArgCount
    .set _frame, 176
    .if \ArgCount > 8
    .set _frame, 176 + (((\ArgCount - 8) * 8 + 15) & ~15)
    .endif
    .pushsection .wowthk$aa, "xr"
    .p2align 2
SyscallEntryThunk\ArgCount:
    .seh_proc SyscallEntryThunk\ArgCount
    sub     sp, sp, #_frame
    .seh_stackalloc _frame
    stp     q6, q7, [sp, #_frame - 176]
    .seh_save_any_reg_p q6, _frame - 176
    stp     q8, q9, [sp, #_frame - 144]
    .seh_save_any_reg_p q8, _frame - 144
    stp     q10, q11, [sp, #_frame - 112]
    .seh_save_any_reg_p q10, _frame - 112
    stp     q12, q13, [sp, #_frame - 80]
    .seh_save_any_reg_p q12, _frame - 80
    stp     q14, q15, [sp, #_frame - 48]
    .seh_save_any_reg_p q14, _frame - 48
    stp     x29, x30, [sp, #_frame - 16]
    .seh_save_fplr _frame - 16
    add     x29, sp, #_frame - 16
    .seh_add_fp _frame - 16
    .seh_endprologue
    .if \ArgCount > 8
    .set _arg, 8
    .rept \ArgCount - 8
    ldr     x10, [x4, #_arg * 8]
    str     x10, [sp, #(_arg - 8) * 8]
    .set _arg, _arg + 1
    .endr
    .endif
    .if \ArgCount > 7
    ldr     x7, [x4, #56]
    .endif
    .if \ArgCount > 6
    ldr     x6, [x4, #48]
    .endif
    .if \ArgCount > 5
    ldr     x5, [x4, #40]
    .endif
    .if \ArgCount > 4
    ldr     x4, [x4, #32]
    .endif
    blr     x9
    mov     x8, x0
    adrp    x1, __os_arm64x_dispatch_ret
    ldr     x1, [x1, :lo12:__os_arm64x_dispatch_ret]
    .seh_startepilogue
    ldp     x29, x30, [sp, #_frame - 16]
    .seh_save_fplr _frame - 16
    ldp     q14, q15, [sp, #_frame - 48]
    .seh_save_any_reg_p q14, _frame - 48
    ldp     q12, q13, [sp, #_frame - 80]
    .seh_save_any_reg_p q12, _frame - 80
    ldp     q10, q11, [sp, #_frame - 112]
    .seh_save_any_reg_p q10, _frame - 112
    ldp     q8, q9, [sp, #_frame - 144]
    .seh_save_any_reg_p q8, _frame - 144
    ldp     q6, q7, [sp, #_frame - 176]
    .seh_save_any_reg_p q6, _frame - 176
    add     sp, sp, #_frame
    .seh_stackalloc _frame
    .seh_endepilogue
    br      x1
    .seh_endproc
    .popsection
    .endif
    .endm

    /* The word before an ARM64EC function is the offset of its entry thunk plus 1. */
    .macro STUB_U Name, ArgCount
    ARM64EC_ENTRY_THUNK \ArgCount
    .align 4
    .word 0, 0, 0
    .word SyscallEntryThunk\ArgCount - (. + 4) + 1
    .global Nt\Name
    .global Zw\Name
Nt\Name:
Zw\Name:
    svc #SyscallId
    ret
    .quad 0
    .set SyscallId, SyscallId + 1
    .endm
#else
    .macro STUB_U Name, ArgCount
    .align 4
    .global Nt\Name
    .global Zw\Name
Nt\Name:
Zw\Name:
    /* Native ARM64 service veneers occupy one patchable 16-byte slot. */
    svc #SyscallId
    ret
    .quad 0
    .set SyscallId, SyscallId + 1
    .endm
#endif

#elif defined(_M_RISCV64)

#include <asm/ksriscv64.h>

#define SYSCALLS_GNU_AS_STUBS

    /*
     * Kernel-mode Zw* wrappers. Like the ARM64 wrapper above, a
     * Zw* call from kernel code does not trap: it saves the caller's
     * PreviousMode, forces KernelMode, calls Nt* directly and restores
     * PreviousMode. The current thread is read with interrupts masked, so
     * a migration cannot pair one hart's PCR with another hart's thread.
     * Calls with more than eight arguments copy the caller's stack arguments
     * below the wrapper frame so the callee sees them at sp+0.
     */
    .set SyscallId, 0

    .macro STUB_K Name, ArgCount
    .p2align 2
    .globl Zw\Name
Zw\Name:
.if \ArgCount > 8
    .set _nstk, (\ArgCount - 8)
    .set _save_off, ((_nstk * 8 + 15) & ~15)
    .set _frame, (_save_off + 32)
    addi sp, sp, -_frame
    sd ra, _save_off + 0(sp)
    sd s0, _save_off + 8(sp)
    sd s1, _save_off + 16(sp)
    .set _i, 0
    .rept _nstk
    ld t0, _frame + _i * 8(sp)
    sd t0, _i * 8(sp)
    .set _i, _i + 1
    .endr
    csrrci t0, sstatus, 2
    csrr s0, sscratch
    ld s0, PcCurrentThread(s0)
    andi t0, t0, 2
    csrs sstatus, t0
    lbu s1, ThPreviousMode(s0)
    sb zero, ThPreviousMode(s0)
    call Nt\Name
    sb s1, ThPreviousMode(s0)
    ld s1, _save_off + 16(sp)
    ld s0, _save_off + 8(sp)
    ld ra, _save_off + 0(sp)
    addi sp, sp, _frame
    ret
.else
    addi sp, sp, -32
    sd ra, 24(sp)
    sd s0, 16(sp)
    sd s1, 8(sp)
    csrrci t0, sstatus, 2
    csrr s0, sscratch
    ld s0, PcCurrentThread(s0)
    andi t0, t0, 2
    csrs sstatus, t0
    lbu s1, ThPreviousMode(s0)
    sb zero, ThPreviousMode(s0)
    call Nt\Name
    sb s1, ThPreviousMode(s0)
    ld s1, 8(sp)
    ld s0, 16(sp)
    ld ra, 24(sp)
    addi sp, sp, 32
    ret
.endif
    .set SyscallId, SyscallId + 1
    .endm

    /* x64 code of an RV64X process calls this service through an x64 stub, as on ARM64X. */
    .macro STUB_X64 Name
    .pushsection .x64svc, "dr"
    .p2align 5
.Lx64svc\Name:
    .byte 0x4c, 0x8b, 0xd1, 0xb8
    .long SyscallId
    .byte 0x0f, 0x05, 0xc3
    .fill 21, 1, 0x90
    .popsection
    .pushsection .x64svm, "dr"
    .p2align 2
    .rva Nt\Name, Zw\Name, .Lx64svc\Name
    .popsection
    .endm

    .macro STUB_WRAP Name, ArgCount
    .p2align 3
    .globl Nt\Name
Nt\Name:
    /* Emulation hosts patch this 24-byte slot; Zw stays the raw service. */
    .option push
    .option norvc
    li t0, SyscallId
    ecall
    ret
    nop
    .option pop
    .quad 0
    .globl Zw\Name
Zw\Name:
    li t0, SyscallId
    ecall
    ret
    STUB_X64 \Name
    .set SyscallId, SyscallId + 1
    .endm

    .macro STUB_U Name, ArgCount
    .p2align 2
    .globl Nt\Name
    .globl Zw\Name
Nt\Name:
Zw\Name:
    li t0, SyscallId
    ecall
    ret
    STUB_X64 \Name
    .set SyscallId, SyscallId + 1
    .endm

#elif defined(_LOONGARCH64_)

#include <asm/ksloongarch64.h>

#define SYSCALLS_GNU_AS_STUBS

    /*
     * LoongArch64 system-service convention: $t0 carries the service id, the
     * arguments travel in $a0-$a7 and the rest on the caller's stack. $r21
     * holds the KPCR base (the psABI reserves it and no compiler touches it),
     * and $s0-$s8, $fp, $ra are callee-saved.
     *
     * A kernel-mode Zw* call must not execute `syscall`: trap.c has no service
     * to dispatch for a kernel-mode exception and no user frame to return to.
     * As in the RISCV64 wrapper, Zw* therefore saves the caller's
     * PreviousMode, forces KernelMode, calls Nt* directly and restores
     * PreviousMode afterwards.
     */
    .set SyscallId, 0

    .macro STUB_K Name, ArgCount
    .p2align 2
    .globl Zw\Name
Zw\Name:
.if \ArgCount > 8
    /*
     * Copy the caller's stack arguments below this frame so Nt\Name, which
     * takes them at $sp + 0, sees them where its C prototype expects. The
     * frame is 16-byte aligned and holds the copied arguments at
     * $sp + 0..(_nstk * 8), then $ra/$s0/$s1 at $sp + _save_off.
     */
    .set _nstk, (\ArgCount - 8)
    .set _save_off, ((_nstk * 8 + 15) & ~15)
    .set _frame, (_save_off + 32)
    addi.d  $sp, $sp, -_frame
    st.d    $ra, $sp, _save_off + 0
    st.d    $s0, $sp, _save_off + 8
    st.d    $s1, $sp, _save_off + 16
    .set _i, 0
    .rept _nstk
    ld.d    $t0, $sp, (_frame + _i * 8)
    st.d    $t0, $sp, (_i * 8)
    .set _i, _i + 1
    .endr
.else
    addi.d  $sp, $sp, -32
    st.d    $ra, $sp, 0
    st.d    $s0, $sp, 8
    st.d    $s1, $sp, 16
.endif
    ld.d    $s0, $r21, PcPrcbCurrentThread
    ld.bu   $s1, $s0, ThPreviousMode
    st.b    $zero, $s0, ThPreviousMode
    bl      Nt\Name
    st.b    $s1, $s0, ThPreviousMode
.if \ArgCount > 8
    ld.d    $s1, $sp, _save_off + 16
    ld.d    $s0, $sp, _save_off + 8
    ld.d    $ra, $sp, _save_off + 0
    addi.d  $sp, $sp, _frame
.else
    ld.d    $s1, $sp, 16
    ld.d    $s0, $sp, 8
    ld.d    $ra, $sp, 0
    addi.d  $sp, $sp, 32
.endif
    jr      $ra
    .set SyscallId, SyscallId + 1
    .endm

    .macro STUB_WRAP Name, ArgCount
    .p2align 3
    .globl Nt\Name
Nt\Name:
    /* Emulation hosts patch this slot; Zw stays the raw service. */
    li.d    $t0, SyscallId
    syscall 0
    jr      $ra
    .quad 0
    .globl Zw\Name
Zw\Name:
    li.d    $t0, SyscallId
    syscall 0
    jr      $ra
    .set SyscallId, SyscallId + 1
    .endm

    .macro STUB_U Name, ArgCount
    .p2align 2
    .globl Nt\Name
    .globl Zw\Name
Nt\Name:
Zw\Name:
    li.d    $t0, SyscallId
    syscall 0
    jr      $ra
    .set SyscallId, SyscallId + 1
    .endm

#elif defined(_M_PPC)

#include <asm/ksppc.h>

#define SYSCALLS_GNU_AS_STUBS

    /*
     * Windows NT PowerPC user system call stubs: r0 selects the service,
     * r3-r10 carry the first eight arguments and the rest stay in the
     * caller's parameter area at 56(r1). Each stub has a code entry ..NtName
     * for direct calls and a {code, TOC} descriptor NtName.
     */
    .set SyscallId, 0

    .macro STUB_U Name, ArgCount
    .text
    .p2align 2
    .globl ..Nt\Name
    .globl ..Zw\Name
..Nt\Name:
..Zw\Name:
    li 0, SyscallId
    sc
    blr
    .section .rdata,"dr"
    .p2align 2
    .globl Nt\Name
    .globl Zw\Name
Nt\Name:
Zw\Name:
    .long ..Nt\Name
    .long .toc
    .text
    .set SyscallId, SyscallId + 1
    .endm

    .macro STUB_WRAP Name, ArgCount
    STUB_U \Name, \ArgCount
    .endm

    /*
     * Kernel Zw entry: call Nt directly with PreviousMode set to KernelMode.
     * Arguments beyond the eighth are copied to this frame's parameter area.
     */
    .macro STUB_K Name, ArgCount
    .text
    .p2align 2
    .globl ..Zw\Name
..Zw\Name:
/* The PowerPC assembler reads a single < or > as a shift, so compare with .ifgt. */
.ifgt \ArgCount - 8
    .set _nstk, (\ArgCount - 8)
.else
    .set _nstk, 0
.endif
    .set _frame, ((56 + _nstk * 4 + 8 + 15) & ~15)
    mflr 0
    stw 0, 8(1)
    stwu 1, -_frame(1)
    stw 30, _frame - 8(1)
    stw 31, _frame - 4(1)
    .set _i, 0
    .rept _nstk
    lwz 0, _frame + 56 + _i * 4(1)
    stw 0, 56 + _i * 4(1)
    .set _i, _i + 1
    .endr
    mfsprg 31, 0
    lwz 31, PcCurrentThread(31)
    lbz 30, ThPreviousMode(31)
    li 0, 0
    stb 0, ThPreviousMode(31)
    bl ..Nt\Name
    stb 30, ThPreviousMode(31)
    lwz 30, _frame - 8(1)
    lwz 31, _frame - 4(1)
    addi 1, 1, _frame
    lwz 0, 8(1)
    mtlr 0
    blr
    .section .rdata,"dr"
    .p2align 2
    .globl Zw\Name
Zw\Name:
    .long ..Zw\Name
    .long .toc
    .text
    .endm

#else

#include <asm.inc>

SyscallId = 0

#ifdef _M_IX86
#define KUSER_SHARED_SYSCALL HEX(7ffe0308)
#define KGDT_R0_CODE 8
MACRO(STUBCODE_U, Name, SyscallId, ArgCount)
    StackBytes = 4 * ArgCount
    FPO 0, 0, 0, 0, 0, FRAME_FPO
    mov eax, SyscallId
    mov edx, KUSER_SHARED_SYSCALL
    call dword ptr [edx]
    ret StackBytes
ENDM
MACRO(STUBCODE_K, Name, SyscallId, ArgCount)
#ifdef _USE_ML
    StackBytes = 4 * &ArgCount
#else
    StackBytes = 4 * ArgCount
#endif
    FPO 0, 0, 0, 0, 0, FRAME_FPO
    mov eax, SyscallId
    lea edx, [esp + 4]
    pushfd
    push KGDT_R0_CODE
    call _KiSystemService
    ret StackBytes
ENDM
#elif defined(_M_AMD64)
MACRO(STUBCODE_U, Name, SyscallId, ArgCount)
    .ENDPROLOG
    .byte HEX(4c), HEX(8b), HEX(d1)
    mov eax, SyscallId
    .byte HEX(f6), HEX(04), HEX(25), HEX(08), HEX(03), HEX(fe), HEX(7f), HEX(01)
    .byte HEX(75), HEX(03)
    syscall
    ret
    /* TODO: the kernel has no int 2Eh system service vector; SharedUserData->SystemCall stays 0 */
    .byte HEX(cd), HEX(2e)
    ret
    ALIGN 32
ENDM
MACRO(STUBCODE_K, Name, SyscallId, ArgCount)
    .ENDPROLOG
    .byte HEX(48), HEX(8b), HEX(c4)
    cli
    sub rsp, 16
    push rax
    pushfq
    push KGDT64_R0_CODE
    lea rax, KiServiceLinkage[rip]
    push rax
    mov eax, SyscallId
    jmp KiServiceInternal
    ret
    ALIGN 32
ENDM
#elif defined(_M_PPC)
MACRO(STUBCODE_U, Name, SyscallId, ArgCount)
    stwu 1,-16(1)
    mflr 0
    stw  0,0(1)
    li   0, SyscallId
    sc
    lwz 0,0(1)
    mtlr 0
    addi 1,1,16
    blr
ENDM
#define STUBCODE_K STUBCODE_U
#elif defined(_M_MIPS)
MACRO(STUBCODE_U, Name, SyscallId, ArgCount)
    li $8, KUSER_SHARED_SYSCALL
    lw $8,0($8)
    j $8
    nop
ENDM
MACRO(STUBCODE_K, Name, SyscallId, ArgCount)
    j KiSystemService
    nop
ENDM
#else
#error unsupported architecture
#endif

#ifdef _M_IX86
#ifdef _USE_ML
MACRO(MAKE_LABEL, Name, StackBytes)
    PUBLIC _&Name&@&StackBytes
    _&Name&@&StackBytes:
ENDM
MACRO(START_PROC, Name, StackBytes)
    PUBLIC _&Name&@&StackBytes
    .PROC _&Name&@&StackBytes
ENDM
#else
MACRO(MAKE_LABEL, Name, StackBytes)
    PUBLIC _\Name\()@\StackBytes
    _\Name\()@\StackBytes:
ENDM
MACRO(START_PROC, Name, StackBytes)
    PUBLIC _\Name\()@\StackBytes
    .PROC _\Name\()@\StackBytes
ENDM
#endif
#elif defined(_USE_ML)
MACRO(MAKE_LABEL, Name, StackBytes)
    PUBLIC Name
    Name:
ENDM
MACRO(START_PROC, Name, StackBytes)
    PUBLIC Name
    .PROC Name
ENDM
#else
MACRO(MAKE_LABEL, Name, StackBytes)
    PUBLIC \Name
    \Name:
ENDM
MACRO(START_PROC, Name, StackBytes)
    PUBLIC \Name
    .PROC \Name
ENDM
#endif

#ifdef _USE_ML
MACRO(STUB_U, Name, ArgCount)
#ifdef _M_AMD64
SYSCALL_STUBS SEGMENT ALIGN(32) READ EXECUTE ALIAS(".text") 'CODE'
#endif
    MAKE_LABEL Zw&Name, %ArgCount * 4
    START_PROC Nt&Name, %ArgCount * 4
    STUBCODE_U Name, SyscallId, %ArgCount
    .ENDP
    SyscallId = SyscallId + 1
#ifdef _M_AMD64
SYSCALL_STUBS ENDS
#endif
ENDM

MACRO(STUB_K, Name, ArgCount)
#ifdef _M_AMD64
SYSCALL_STUBS SEGMENT ALIGN(32) READ EXECUTE ALIAS(".text") 'CODE'
#endif
    START_PROC Zw&Name, %ArgCount * 4
    STUBCODE_K Name, SyscallId, %ArgCount
    .ENDP
    SyscallId = SyscallId + 1
#ifdef _M_AMD64
SYSCALL_STUBS ENDS
#endif
ENDM
#else
MACRO(STUB_U, Name, ArgCount)
    MAKE_LABEL Zw\Name, %ArgCount * 4
    START_PROC Nt\Name, %ArgCount * 4
    STUBCODE_U Name, SyscallId, %ArgCount
    .ENDP
    SyscallId = SyscallId + 1
ENDM

MACRO(STUB_K, Name, ArgCount)
    START_PROC Zw\Name, %ArgCount * 4
    STUBCODE_K Name, SyscallId, %ArgCount
    .ENDP
    SyscallId = SyscallId + 1
ENDM
#endif

#endif
