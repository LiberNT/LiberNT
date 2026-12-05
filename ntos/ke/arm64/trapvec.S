#include <asm.h>
#include <ksarm64.h>
#include "trapstate.inc"

    .text
    .align  4

    .extern KiArm64HandleSynchronousException
    .extern KiArm64HandleSystemService
    .extern KiArm64BugCheckEntry
    .extern KiTrapReturn

.equ ARM64_SYNC_CALLER_OFFSET,         0x590
.equ ARM64_SYNC_ENTRY_FRAME_SIZE,      0x60
.equ ARM64_VECTOR_KERNEL_STACK_FAULT,  16

.equ ARM64_IRQ_NEON,                  0xE0
.equ ARM64_IRQ_FPCR,                  0x2E0
.equ ARM64_IRQ_FPSR,                  0x2E8
.equ ARM64_IRQ_FRAME_SIZE,            0x3D0

.equ ARM64_PARTIAL_VFP_LINK,          1
.equ ARM64_SERVICE_VFP_LINK,          2
.equ ARM64_SERVICE_FRAME_SIZE,        0x1F0
.equ ARM64_SERVICE_VFP,               0x150
.equ ARM64_SERVICE_NONVOLATILE_X,     0x160
.equ ARM64_SERVICE_NONVOLATILE_D,     0x1B0
.equ ARM64_SERVICE_CONTEXT_SIZE,      0x2E0
.equ ARM64_SERVICE_CONTEXT_V,         0xE0

/*
 * Dispatch hardware interrupts on the per-processor ISR stack.
 * The vector has already captured the interrupted state in IrqFrame, so x9-x11
 * are available as scratch registers here.  Nested interrupts already running
 * within the ISR stack range stay on their current stack.  Only the outermost
 * interrupt may run dispatcher exit work after returning to the thread stack.
 */
    .global KiArm64InterruptDispatchOnIsrStack
    .seh_proc KiArm64InterruptDispatchOnIsrStack
KiArm64InterruptDispatchOnIsrStack:
    stp x29, x30, [sp, #-32]!
    .seh_save_fplr_x 32
    mov x29, sp
    .seh_set_fp
    .seh_endprologue

    /* Preserve the vector and the thread-stack IRQ frame across C dispatch. */
    str w0, [sp, #16]
    str x1, [sp, #24]

    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentPrcb]
    cbz x9, .Ldispatch_interrupt_current_stack
    ldrb w11, [x9, #PbNestingLevel]
    add w11, w11, #1
    strb w11, [x9, #PbNestingLevel]
    ldr x10, [x9, #PbIsrStack]
    cbz x10, .Ldispatch_interrupt_current_stack
    sub x11, x10, #KERNEL_STACK_SIZE
    cmp x29, x11
    b.lo .Ldispatch_interrupt_switch_stack
    cmp x29, x10
    b.lo .Ldispatch_interrupt_current_stack

.Ldispatch_interrupt_switch_stack:
    mov sp, x10
    sub sp, sp, #16

.Ldispatch_interrupt_current_stack:
    bl KiArm64InterruptDispatchEntry
    msr daifset, #0xF
    mov sp, x29
    mov w12, w0
    ldr w13, [sp, #16]
    ldr x14, [sp, #24]

    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentPrcb]
    cbz x9, .Ldispatch_interrupt_no_prcb
    ldr x10, [x9, #PbIsrStack]
    cbz x10, .Ldispatch_interrupt_by_level
    sub x11, x10, #KERNEL_STACK_SIZE
    cmp x29, x11
    b.lo .Ldispatch_interrupt_outermost
    cmp x29, x10
    b.hs .Ldispatch_interrupt_outermost
    ldrb w11, [x9, #PbNestingLevel]
    cmp w11, #1
    b.ls .Ldispatch_interrupt_nested_done
    sub w11, w11, #1
    strb w11, [x9, #PbNestingLevel]
    b .Ldispatch_interrupt_done

.Ldispatch_interrupt_nested_done:
    mov w11, #1
    strb w11, [x9, #PbNestingLevel]
    b .Ldispatch_interrupt_done

.Ldispatch_interrupt_by_level:
    ldrb w11, [x9, #PbNestingLevel]
    cmp w11, #1
    b.ls .Ldispatch_interrupt_outermost
    sub w11, w11, #1
    strb w11, [x9, #PbNestingLevel]
    b .Ldispatch_interrupt_done

.Ldispatch_interrupt_outermost:
    strb wzr, [x9, #PbNestingLevel]
    mov w0, w12
    mov w1, w13
    mov x2, x14
    bl KiArm64InterruptDispatchExit
    b .Ldispatch_interrupt_done

.Ldispatch_interrupt_no_prcb:
    mov w0, w12
    cbz w0, .Ldispatch_interrupt_done
    mov w1, w13
    mov x2, x14
    bl KiArm64InterruptDispatchExit

.Ldispatch_interrupt_done:
    ldp x29, x30, [sp], #32
    ret
    .seh_endproc

/*
 * A normal system call follows the Windows ARM64 service-frame convention:
 * vector registers volatile across a call are not spilled on entry. Keep the
 * complete nonvolatile Q8-Q15 bank in the trap-owned buffer so the context
 * helpers can still materialize a complete CONTEXT when requested.
 */
.equ KI_ARM64_BHB_LOOP_MASK,          0xFFFF
.equ KI_ARM64_BHB_FIRMWARE_BIT,       17
.equ KI_ARM64_BHB_FIRMWARE_HVC_BIT,   18

.macro ARM64_CLEAR_BRANCH_HISTORY Xreg, Wreg
    adrp \Xreg, KiArm64BhbMitigation
    ldr \Wreg, [\Xreg, :lo12:KiArm64BhbMitigation]
    cbz \Wreg, .Lbhb_done\@
    tbz \Wreg, #KI_ARM64_BHB_FIRMWARE_BIT, .Lbhb_local\@
    bl KiArm64BranchHistoryFirmwareWorkaround
.Lbhb_local\@:
    and \Wreg, \Wreg, #KI_ARM64_BHB_LOOP_MASK
    cbz \Wreg, .Lbhb_clear\@
.Lbhb_loop\@:
    b .Lbhb_next\@
.Lbhb_next\@:
    subs \Wreg, \Wreg, #1
    b.ne .Lbhb_loop\@
.Lbhb_clear\@:
    hint #22
    dsb nsh
    isb
.Lbhb_done\@:
.endm

.macro ARM64_SAVE_SERVICE_NEON Base, Offset
    add x9, \Base, #\Offset
    stp q8,  q9,  [x9, #0x080]
    stp q10, q11, [x9, #0x0A0]
    stp q12, q13, [x9, #0x0C0]
    stp q14, q15, [x9, #0x0E0]
.endm

.macro ARM64_SAVE_FP_CONTROL FpcrOffset, FpsrOffset
    mrs x9, fpcr
    str w9, [sp, #\FpcrOffset]
    mrs x9, fpsr
    str w9, [sp, #\FpsrOffset]
.endm

.macro ARM64_RESTORE_FP_CONTROL FpcrOffset, FpsrOffset
    ldr w9, [sp, #\FpcrOffset]
    msr fpcr, x9
    ldr w9, [sp, #\FpsrOffset]
    msr fpsr, x9
.endm

/* Preserve the nonvolatile GPRs that are otherwise invisible to the C IRQ
 * dispatcher. X20-X21 and FP/LR already have slots in the original frame.
 * Keep 0x3C0..0x3CF untouched: it is the interrupted SP's 16-byte red zone. */
.macro ARM64_SAVE_IRQ_EXTRA Base
    add x9, \Base, #0x2F0
    stp x22, x23, [x9, #0x00]
    stp x24, x25, [x9, #0x10]
    stp x26, x27, [x9, #0x20]
    str x28,      [x9, #0x30]
.endm

.macro ARM64_RESTORE_IRQ_EXTRA Base
    add x9, \Base, #0x2F0
    ldp x22, x23, [x9, #0x00]
    ldp x24, x25, [x9, #0x10]
    ldp x26, x27, [x9, #0x20]
    ldr x28,      [x9, #0x30]
.endm

/* Emit a private copy in each unwindable synchronous-entry procedure. */
.macro ARM64_FINISH_SYNC_ENTRY
    cbz x0, .Lsync_bugcheck\@

    ldr x2, [sp, #ARM64_EARLY_STATE_TRAP_PTR]
    ldr x3, [sp, #ARM64_EARLY_STATE_EXC_PTR]

    /*
     * Keep the embedded frames allocated until KiTrapReturn has consumed
     * them.  KiTrapReturn restores IRQL through a C/HAL call before loading
     * the saved GPR and SIMD state, so releasing this block here would leave
     * it reading from active call-stack storage.
     */
    msr daifset, #0xF
    isb

    mov x0, x2
    mov x1, x3
    b KiTrapReturn

.Lsync_bugcheck\@:
    mov x0, sp
    b KiArm64SyncBugcheckLoop
.endm

/*
 * ============================================================================
 * FUNCTION DEFINITIONS
 * All functions with SEH directives must be defined BEFORE the vector table
 * because .space directives interfere with SEH function size calculation.
 * ============================================================================
 */

/*
 * KiArm64SyncBugcheckLoop - Bugcheck loop for unrecoverable sync exceptions.
 * Entry: x0 = pointer to early state on stack
 * This function never returns.
 */
    .global KiArm64SyncBugcheckLoop
    .seh_proc KiArm64SyncBugcheckLoop
KiArm64SyncBugcheckLoop:
    .seh_endprologue
.Lbugcheck_loop:
    bl KiArm64BugCheckEntry
    b .Lbugcheck_loop
    .seh_endproc

/*
 * KiArm64SyncVectorCommon - Common synchronous exception handler
 *
 * Entry:
 *   x0 = ORIGINAL x0 from faulting code (PRESERVED by caller!)
 *   x1 = vector ID (caller set this after saving original x1)
 *   x2-x8, x12-x27 = original values from faulting code (unchanged by caller)
 *   x9, x10, x11, x28, x29, x30 = saved by caller to stack
 *
 *   Caller's stack frame at [sp] (96 bytes):
 *     [sp+0]  = saved original x0
 *     [sp+8]  = saved original x1
 *     [sp+16] = saved original x9
 *     [sp+24] = saved original x10
 *     [sp+32] = saved original x11
 *     [sp+40] = saved original x28
 *     [sp+48] = padding
 *     [sp+56] = padding
 *     [sp+64] = saved original x29
 *     [sp+72] = saved original x30
 *   Original SP = current SP + 80
 *
 * This function sets up the early state and dispatches to C handler.
 * Never returns - either goes to KiTrapReturn or bugcheck loop.
 *
 * BUG FIX: x9, x10, x11 are now saved by the caller BEFORE this function
 * can clobber them. This ensures page fault retries have correct register
 * values even when the faulting instruction uses volatile registers x9-x11.
 */
    .global KiArm64SyncVectorCommon
    .seh_proc KiArm64SyncVectorCommon
KiArm64SyncVectorCommon:
    stp x29, x30, [sp, #-16]!
    .seh_save_fplr_x 16
    mov x29, sp
    .seh_set_fp
    sub sp, sp, #ARM64_EARLY_STATE_SIZE
    .seh_stackalloc ARM64_EARLY_STATE_SIZE
    .seh_endprologue

    /*
     * Entry state:
     *   x1 = vector ID (caller set this)
     *   x2-x8, x12-x27 = original values from faulting code (unchanged by caller)
     *   x0 = ALSO original (caller preserved it by saving to stack before mov w1, #id)
     *   x9, x10, x11, x28, x29, x30 = caller saved these to stack
     *
     *   Caller's stack frame at [sp] (96 bytes):
     *     [sp+0]  = saved original x0
     *     [sp+8]  = saved original x1
     *     [sp+16] = saved original x9
     *     [sp+24] = saved original x10
     *     [sp+32] = saved original x11
     *     [sp+40] = saved original x28
     *     [sp+48] = padding
     *     [sp+56] = padding
     *     [sp+64] = saved original x29
     *     [sp+72] = saved original x30
     *
     * x0 is still original. x1 is vector ID.
     * x9/x10/x11/x28 can be freely used as scratch (originals on stack).
     */

    /* Save vector ID (currently in x1) to x28 temp register.
     * x28's original was already saved by caller at [sp+40].
     */
    mov x28, x1                  /* Temporarily save vector ID */

    str xzr, [sp, #ARM64_EARLY_STATE_VFP] /* KARM64_VFP_STATE.Link */
    ARM64_SAVE_NEON sp, ARM64_EARLY_STATE_NEON
    ARM64_SAVE_FP_CONTROL ARM64_EARLY_STATE_FPCR, ARM64_EARLY_STATE_FPSR

    /* Store vector ID */
    str x28, [sp, #ARM64_EARLY_STATE_VECTORID]

    /*
     * Save x0 - this is the ORIGINAL value from faulting code!
     * The caller saved it to stack but didn't clobber x0 itself.
     */
    str x0,  [sp, #(ARM64_EARLY_STATE_REGS + 0 * 8)]

    /*
     * Get original x1 from caller's stack frame.
     * Caller's frame follows the early state and this routine's FP/LR pair.
     */
    add x9, sp, #ARM64_SYNC_CALLER_OFFSET
    ldr x10, [x9, #8]            /* Load original x1 from [caller_sp + 8] */
    str x10, [sp, #(ARM64_EARLY_STATE_REGS + 1 * 8)]

    /* Save x2-x8 (these are original, untouched by caller) */
    str x2,  [sp, #(ARM64_EARLY_STATE_REGS + 2 * 8)]
    str x3,  [sp, #(ARM64_EARLY_STATE_REGS + 3 * 8)]
    str x4,  [sp, #(ARM64_EARLY_STATE_REGS + 4 * 8)]
    str x5,  [sp, #(ARM64_EARLY_STATE_REGS + 5 * 8)]
    str x6,  [sp, #(ARM64_EARLY_STATE_REGS + 6 * 8)]
    str x7,  [sp, #(ARM64_EARLY_STATE_REGS + 7 * 8)]
    str x8,  [sp, #(ARM64_EARLY_STATE_REGS + 8 * 8)]

    /*
     * x9-x11 are volatile/caller-saved but CRITICAL for page fault handling!
     * The caller has saved their original values to the stack frame.
     * Load them from caller's frame and save to early state.
     * x9 currently points to caller's frame.
     */
    ldr x10, [x9, #16]           /* Load original x9 from caller's frame */
    str x10, [sp, #(ARM64_EARLY_STATE_REGS + 9 * 8)]
    ldr x10, [x9, #24]           /* Load original x10 from caller's frame */
    str x10, [sp, #(ARM64_EARLY_STATE_REGS + 10 * 8)]
    ldr x10, [x9, #32]           /* Load original x11 from caller's frame */
    str x10, [sp, #(ARM64_EARLY_STATE_REGS + 11 * 8)]

    /* Save x12-x18 (original, untouched by caller) */
    str x12, [sp, #(ARM64_EARLY_STATE_REGS + 12 * 8)]
    str x13, [sp, #(ARM64_EARLY_STATE_REGS + 13 * 8)]
    str x14, [sp, #(ARM64_EARLY_STATE_REGS + 14 * 8)]
    str x15, [sp, #(ARM64_EARLY_STATE_REGS + 15 * 8)]
    str x16, [sp, #(ARM64_EARLY_STATE_REGS + 16 * 8)]
    str x17, [sp, #(ARM64_EARLY_STATE_REGS + 17 * 8)]
    str x18, [sp, #(ARM64_EARLY_STATE_REGS + 18 * 8)]

    mrs x18, tpidr_el1

    /* Save x19-x27 (callee-saved, original - these were NOT touched by caller) */
    str x19, [sp, #(ARM64_EARLY_STATE_REGS + 19 * 8)]
    str x20, [sp, #(ARM64_EARLY_STATE_REGS + 20 * 8)]
    str x21, [sp, #(ARM64_EARLY_STATE_REGS + 21 * 8)]
    str x22, [sp, #(ARM64_EARLY_STATE_REGS + 22 * 8)]
    str x23, [sp, #(ARM64_EARLY_STATE_REGS + 23 * 8)]
    str x24, [sp, #(ARM64_EARLY_STATE_REGS + 24 * 8)]
    str x25, [sp, #(ARM64_EARLY_STATE_REGS + 25 * 8)]
    str x26, [sp, #(ARM64_EARLY_STATE_REGS + 26 * 8)]
    str x27, [sp, #(ARM64_EARLY_STATE_REGS + 27 * 8)]

    /* Get original x28 from caller's frame - at offset 40 in 96-byte frame */
    ldr x11, [x9, #40]           /* Load original x28 from [caller_sp + 40] */
    str x11, [sp, #(ARM64_EARLY_STATE_REGS + 28 * 8)]

    /* Get original x29/x30 from caller's frame - at offsets 64, 72 */
    ldr x10, [x9, #64]           /* Original x29 at [caller_sp + 64] */
    str x10, [sp, #(ARM64_EARLY_STATE_REGS + 29 * 8)]
    ldr x11, [x9, #72]           /* Original x30 at [caller_sp + 72] */
    str x11, [sp, #(ARM64_EARLY_STATE_REGS + 30 * 8)]

    /*
     * Save the interrupted code's stack pointer.
     *
     * For lower-EL exceptions (vectors 8+), the CPU switched from EL0 to
     * EL1 on entry.  The user stack pointer lives in SP_EL0 — the kernel
     * stack (SP_EL1) that we have been using is irrelevant for the saved
     * user context.
     *
     * For same-EL exceptions (vectors 0-7), the interrupted code was
     * running at EL1 using SP_ELx, so the original SP is the kernel
     * stack pointer before the caller's 96-byte frame was pushed.
     *
     * BUG FIX: Previously this always computed the kernel SP, causing
     * user-mode TrapFrame->Sp to contain a kernel address.  After the
     * page fault handler returned, KiTrapReturn wrote the kernel SP
     * into SP_EL0, corrupting the user stack pointer.
     */
    cmp x28, #8
    b.lt .Lsave_kernel_sp
    cmp x28, #ARM64_VECTOR_KERNEL_STACK_FAULT
    b.eq .Lsave_faulted_sp
    mrs x12, sp_el0
    b .Lstore_saved_sp
.Lsave_faulted_sp:
    ldr x12, [x9, #ARM64_SYNC_ENTRY_FRAME_SIZE]
    b .Lstore_saved_sp
.Lsave_kernel_sp:
    add x12, x9, #ARM64_SYNC_ENTRY_FRAME_SIZE
.Lstore_saved_sp:
    str x12, [sp, #ARM64_EARLY_STATE_REG_SP]

    /* Save exception registers */
    mrs x13, elr_el1
    str x13, [sp, #ARM64_EARLY_STATE_ELR]
    str x13, [sp, #ARM64_EARLY_STATE_REG_PC]
    mrs x14, spsr_el1
    str x14, [sp, #ARM64_EARLY_STATE_SPSR]
    str x14, [sp, #ARM64_EARLY_STATE_REG_PSTATE]
    mrs x15, esr_el1
    str x15, [sp, #ARM64_EARLY_STATE_ESR]
    mrs x16, far_el1
    str x16, [sp, #ARM64_EARLY_STATE_FAR]

    /* Initialize trap/exc pointers to NULL */
    str xzr, [sp, #ARM64_EARLY_STATE_TRAP_PTR]
    str xzr, [sp, #ARM64_EARLY_STATE_EXC_PTR]

    /* C releases its per-CPU recursion guard after constructing the frames,
     * then restores the interrupted IRQ mask. Do not allow scheduling while
     * that guard belongs to an unfinished frame on this CPU. */

    /* Call C handler */
    mov x0, sp
    bl KiArm64HandleSynchronousException
    ARM64_FINISH_SYNC_ENTRY
    .seh_endproc

/*
 * SVC fast path. The caller has already captured the volatile registers that
 * this routine uses as scratch in its 96-byte frame. Build the architectural
 * trap and exception frames directly instead of first materializing the full
 * early-register image and then copying it again in C.
 */
    .global KiArm64SvcVectorCommon
    .seh_proc KiArm64SvcVectorCommon
KiArm64SvcVectorCommon:
    stp x29, x30, [sp, #-16]!
    .seh_save_fplr_x 16
    mov x29, sp
    .seh_set_fp
    sub sp, sp, #ARM64_EARLY_STATE_SIZE
    .seh_stackalloc ARM64_EARLY_STATE_SIZE
    .seh_endprologue
    str x1, [sp, #ARM64_EARLY_STATE_VECTORID]
    mov x9, #ARM64_PARTIAL_VFP_LINK
    str x9, [sp, #ARM64_EARLY_STATE_VFP] /* KARM64_VFP_STATE.Link */
    ARM64_SAVE_SERVICE_NEON sp, ARM64_EARLY_STATE_NEON
    /* Windows' service frame preserves FPCR, while FPSR is call-clobbered. */
    mrs x9, fpcr
    str w9, [sp, #ARM64_EARLY_STATE_FPCR]
    str wzr, [sp, #ARM64_EARLY_STATE_FPSR]
    msr fpcr, xzr

    /* Keep frame bases in scratch registers; x28 points at the caller save. */
    add x28, sp, #ARM64_SYNC_CALLER_OFFSET
    add x9, sp, #ARM64_EARLY_STATE_TRAP_FRAME
    add x10, sp, #ARM64_EARLY_STATE_EXC_FRAME

    /* Debug state is absent unless a context operation explicitly supplies it. */
    str xzr, [x9]
    mov w11, #KEXCEPTION_ACTIVE_SERVICE_FRAME
    strb w11, [x9, #TfExceptionActive]

    add x11, sp, #ARM64_EARLY_STATE_VFP
    str x11, [x9, #TfVfpState]

    /* Volatile state used by the system-service dispatcher. */
    str x0, [x9, #TfX0]
    stp x2, x3, [x9, #TfX2]
    stp x4, x5, [x9, #TfX4]
    stp x6, x7, [x9, #TfX6]
    str x8, [x9, #TfX8]
    stp x12, x13, [x9, #TfX12]
    stp x14, x15, [x9, #TfX14]
    stp x16, x17, [x9, #TfX16]
    str x18, [x9, #TfX18]
    ldr x12, [x28, #8]
    str x12, [x9, #TfX1]

    /* Nonvolatile state is restored from the exception frame. */
    stp x19, x20, [x10, #ExX19]
    stp x21, x22, [x10, #ExX21]
    stp x23, x24, [x10, #ExX23]
    stp x25, x26, [x10, #ExX25]
    stp x27, xzr, [x10, #ExX27]

    /* Recover the registers used as scratch after their live values are safe. */
    ldp x12, x13, [x28, #16]
    stp x12, x13, [x9, #TfX9]
    ldr x14, [x28, #32]
    str x14, [x9, #TfX11]
    ldr x11, [x28, #40]
    str x11, [x10, #ExX28]
    ldp x12, x13, [x28, #64]
    stp x12, x13, [x10, #ExFp]
    str x12, [x9, #TfFp]
    str x13, [x9, #TfLr]

    /* Capture only the early-state fields used by the shared return path. */
    mrs x11, esr_el1
    str x11, [sp, #ARM64_EARLY_STATE_ESR]
    ldr x15, [sp, #ARM64_EARLY_STATE_VECTORID]
    cmp x15, #8
    b.ne .Lsvc_same_el
    mrs x14, sp_el0
    b .Lsvc_saved_sp
.Lsvc_same_el:
    add x14, x28, #ARM64_SYNC_ENTRY_FRAME_SIZE
.Lsvc_saved_sp:
    str xzr, [sp, #ARM64_EARLY_STATE_FAR]
    str x14, [x9, #TfSp]
    mrs x12, elr_el1
    str x12, [sp, #ARM64_EARLY_STATE_ELR]
    str x12, [x9, #TfPc]
    mrs x13, spsr_el1
    str x13, [sp, #ARM64_EARLY_STATE_SPSR]
    str w13, [x9, #TfSpsr]
    str w11, [x9, #TfEsr]

    stp x9, x10, [sp, #ARM64_EARLY_STATE_TRAP_PTR]
    str x9, [x10, #ExTrapFrame]
    ldr w11, [sp, #ARM64_EARLY_STATE_FPCR]
    ldr w12, [sp, #ARM64_EARLY_STATE_FPSR]
    stp x11, x12, [x10, #ExFpcr]

    mrs x18, tpidr_el1
    cmp x15, #8
    b.ne .Lsvc_debug_saved
    ldr x0, [sp, #ARM64_EARLY_STATE_TRAP_PTR]
    bl KiArm64SaveUserDebugState
    ldr x13, [sp, #ARM64_EARLY_STATE_SPSR]
.Lsvc_debug_saved:
    tbnz x13, #7, .Lsvc_keep_irq_masked
    msr daifclr, #0x3
.Lsvc_keep_irq_masked:
    isb

    mov x0, sp
    bl KiArm64HandleSystemService
    ARM64_FINISH_SYNC_ENTRY
    .seh_endproc

/*
 * A first win32k call moves the thread to a large kernel stack. The switch
 * copies the stack and relocates only frame records and trap frames, so it
 * runs here, with the service trap frame at sp + 16 and no C frame live.
 */
    .seh_proc KiArm64UserServiceConvertToGui
KiArm64UserServiceConvertToGui:
    stp x29, x30, [sp, #-16]!
    .seh_save_fplr_x 16
    mov x29, sp
    .seh_set_fp
    .seh_endprologue
    ldp x19, x20, [sp, #(16 + TfX0)]
    ldp x21, x22, [sp, #(16 + TfX2)]
    ldp x23, x24, [sp, #(16 + TfX4)]
    ldp x25, x26, [sp, #(16 + TfX6)]
    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentThread]
    ldrb w9, [x9, #ThLargeStack]
    cbnz w9, .Lgui_large_stack
    mov w0, #1
    mov w1, #0
    bl MmCreateKernelStack
    cbz x0, .Lgui_no_stack
    sub x1, x0, #KERNEL_LARGE_STACK_COMMIT
    bl KeSwitchKernelStack
    mov w1, #0
    bl MmDeleteKernelStack
.Lgui_large_stack:
    bl PsConvertToGuiThread
    stp x19, x20, [sp, #(16 + TfX0)]
    stp x21, x22, [sp, #(16 + TfX2)]
    stp x23, x24, [sp, #(16 + TfX4)]
    stp x25, x26, [sp, #(16 + TfX6)]
    b .Lgui_done
.Lgui_no_stack:
    movz w0, #0x009A
    movk w0, #0xC000, lsl #16
.Lgui_done:
    .seh_startepilogue
    ldp x29, x30, [sp], #16
    .seh_save_fplr_x 16
    .seh_endepilogue
    ret
    .seh_endproc

    .global KiArm64UserServiceEntry
    .seh_proc KiArm64UserServiceEntry
KiArm64UserServiceEntry:
    sub sp, sp, #ARM64_SERVICE_FRAME_SIZE
    .seh_stackalloc ARM64_SERVICE_FRAME_SIZE
    stp x19, x20, [sp, #ARM64_SERVICE_NONVOLATILE_X]
    .seh_save_regp x19, ARM64_SERVICE_NONVOLATILE_X
    stp x21, x22, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x10)]
    .seh_save_regp x21, (ARM64_SERVICE_NONVOLATILE_X + 0x10)
    stp x23, x24, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x20)]
    .seh_save_regp x23, (ARM64_SERVICE_NONVOLATILE_X + 0x20)
    stp x25, x26, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x30)]
    .seh_save_regp x25, (ARM64_SERVICE_NONVOLATILE_X + 0x30)
    stp x27, x28, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x40)]
    .seh_save_regp x27, (ARM64_SERVICE_NONVOLATILE_X + 0x40)
    stp d8, d9, [sp, #ARM64_SERVICE_NONVOLATILE_D]
    .seh_save_fregp d8, ARM64_SERVICE_NONVOLATILE_D
    stp d10, d11, [sp, #(ARM64_SERVICE_NONVOLATILE_D + 0x10)]
    .seh_save_fregp d10, (ARM64_SERVICE_NONVOLATILE_D + 0x10)
    stp d12, d13, [sp, #(ARM64_SERVICE_NONVOLATILE_D + 0x20)]
    .seh_save_fregp d12, (ARM64_SERVICE_NONVOLATILE_D + 0x20)
    stp d14, d15, [sp, #(ARM64_SERVICE_NONVOLATILE_D + 0x30)]
    .seh_save_fregp d14, (ARM64_SERVICE_NONVOLATILE_D + 0x30)
    str x30, [sp, #TfLr]
    .seh_save_reg x30, TfLr
    str x29, [sp, #TfFp]
    .seh_save_reg x29, TfFp
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x19, w19
    stp x0, x1, [sp, #TfX0]
    stp x2, x3, [sp, #TfX2]
    stp x4, x5, [sp, #TfX4]
    stp x6, x7, [sp, #TfX6]
    str x8, [sp, #TfX8]
    str x11, [sp, #TfX11]
    stp x12, x13, [sp, #TfX12]
    stp x14, x15, [sp, #TfX14]
    stp x16, x17, [sp, #TfX16]
    str x18, [sp, #TfX18]
    mrs x9, sp_el0
    mrs x10, elr_el1
    str x9, [sp, #TfSp]
    str x10, [sp, #TfPc]
    mrs x9, spsr_el1
    mrs x10, esr_el1
    stp w9, w10, [sp, #TfSpsr]
    mov x11, #KEXCEPTION_ACTIVE_SERVICE_FRAME
    orr x11, x11, #0x1000000
    str x11, [sp, #TfExceptionActive]
    add x12, sp, #ARM64_SERVICE_VFP
    str x12, [sp, #TfVfpState]
    mov x13, #ARM64_SERVICE_VFP_LINK
    str x13, [x12]
    mrs x14, fpcr
    mrs x15, fpsr
    stp w14, w15, [x12, #8]
    msr fpcr, xzr
    mrs x18, tpidr_el1
    mov x29, xzr
    mov x0, sp
    bl KiArm64SaveUserDebugState
    ldr w9, [sp, #TfSpsr]
    tbnz x9, #7, .Luser_service_irq_masked
    msr daifclr, #0x3
.Luser_service_irq_masked:
    mov x0, sp
    bl KiArm64UserServiceDispatch
    cbz w0, .Luser_service_dispatched
    bl KiArm64UserServiceConvertToGui
    mov w1, w0
    mov x0, sp
    bl KiArm64UserServiceRedispatch
.Luser_service_dispatched:
    mov x0, sp
    bl KiArm64UserServiceComplete
    cmp w0, #0
    ldp x19, x20, [sp, #ARM64_SERVICE_NONVOLATILE_X]
    ldp x21, x22, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x10)]
    ldp x23, x24, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x20)]
    ldp x25, x26, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x30)]
    ldp x27, x28, [sp, #(ARM64_SERVICE_NONVOLATILE_X + 0x40)]
    ldp d8, d9, [sp, #ARM64_SERVICE_NONVOLATILE_D]
    ldp d10, d11, [sp, #(ARM64_SERVICE_NONVOLATILE_D + 0x10)]
    ldp d12, d13, [sp, #(ARM64_SERVICE_NONVOLATILE_D + 0x20)]
    ldp d14, d15, [sp, #(ARM64_SERVICE_NONVOLATILE_D + 0x30)]
    b.ne KiArm64UserServiceApcExit
    msr daifset, #0xF
    isb
    ldr x9, [sp, #TfVfpState]
    ldp w10, w11, [x9, #8]
    msr fpcr, x10
    msr fpsr, x11
    ARM64_ZERO_VOLATILE_NEON
    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentPrcb]
    ldr w9, [x9, #PbNumber]
    ldr x10, =KiArm64UserDebugArmed
    ldrb w9, [x10, x9]
    ldrb w10, [sp, #TfDebugRegistersValid]
    orr w9, w9, w10
    cbz w9, .Luser_service_debug_done
    mov x0, sp
    bl KiArm64LoadUserDebugState
.Luser_service_debug_done:
    ldr x9, [sp, #TfSp]
    msr sp_el0, x9
    ldr x10, [sp, #TfPc]
    msr elr_el1, x10
    ldr w11, [sp, #TfSpsr]
    and w11, w11, #0xFFFFFFE0
    orr w11, w11, #0x100
    mrs x12, tpidr_el1
    ldr x12, [x12, #PcCurrentPrcb]
    ldr w12, [x12, #PbNumber]
    ldr x13, =KiArm64UserStepArmed
    add x13, x13, x12
    tbnz w11, #21, .Luser_service_step_arm
    ldrb w12, [x13]
    cbz w12, .Luser_service_step_done
    mrs x12, mdscr_el1
    bic x12, x12, #1
    msr mdscr_el1, x12
    strb wzr, [x13]
    b .Luser_service_step_done
.Luser_service_step_arm:
    mrs x12, mdscr_el1
    orr x12, x12, #1
    msr mdscr_el1, x12
    mov w12, #1
    strb w12, [x13]
.Luser_service_step_done:
    msr spsr_el1, x11
    mrs x16, tpidr_el1
    ldr x16, [x16, #PcCurrentThread]
    ldr x17, [x16, #ThTeb]
    str x17, [sp, #TfX18]
    ldr x16, [x16, #ThInitialStack]
    ldp x0, x1, [sp, #TfX0]
    ldp x2, x3, [sp, #TfX2]
    ldp x4, x5, [sp, #TfX4]
    ldp x6, x7, [sp, #TfX6]
    ldp x8, x9, [sp, #TfX8]
    ldp x10, x11, [sp, #TfX10]
    ldp x12, x13, [sp, #TfX12]
    ldp x14, x15, [sp, #TfX14]
    ldr x30, [sp, #TfLr]
    ldr x29, [sp, #TfFp]
    mov x18, sp
    mov sp, x16
    b KiArm64ReturnToUserFrameX18
    .seh_endproc

    .global KiArm64UserServiceApcExit
    .seh_proc KiArm64UserServiceApcExit
KiArm64UserServiceApcExit:
    stp x29, x30, [sp, #-16]!
    .seh_save_fplr_x 16
    sub sp, sp, #ARM64_SERVICE_CONTEXT_SIZE
    .seh_stackalloc ARM64_SERVICE_CONTEXT_SIZE
    .seh_endprologue
    stp x19, x20, [sp, #ExX19]
    stp x21, x22, [sp, #ExX21]
    stp x23, x24, [sp, #ExX23]
    stp x25, x26, [sp, #ExX25]
    stp x27, x28, [sp, #ExX27]
    str d8, [sp, #(ARM64_SERVICE_CONTEXT_V + 0x80)]
    str d9, [sp, #(ARM64_SERVICE_CONTEXT_V + 0x90)]
    str d10, [sp, #(ARM64_SERVICE_CONTEXT_V + 0xA0)]
    str d11, [sp, #(ARM64_SERVICE_CONTEXT_V + 0xB0)]
    str d12, [sp, #(ARM64_SERVICE_CONTEXT_V + 0xC0)]
    str d13, [sp, #(ARM64_SERVICE_CONTEXT_V + 0xD0)]
    str d14, [sp, #(ARM64_SERVICE_CONTEXT_V + 0xE0)]
    str d15, [sp, #(ARM64_SERVICE_CONTEXT_V + 0xF0)]
    mov x0, sp
    add x1, sp, #(ARM64_SERVICE_CONTEXT_SIZE + 16)
    bl KiArm64DeliverServiceUserApc
    brk #0xf000
    .seh_endproc

/*
 * Sync handler: SyncSp0 (vector 0)
 *
 * CRITICAL: We must save ALL volatile registers that the common handler uses
 * as scratch BEFORE the common handler can clobber them. This includes:
 * - x0, x1: Used by common handler for vector ID and frame pointer
 * - x9, x10, x11: Used as scratch registers in common handler
 * - x28: Used as temp to hold vector ID
 * - x29, x30: Frame pointer and link register
 *
 * Stack frame layout (96 bytes, 16-byte aligned):
 *   [sp+0]  = original x0
 *   [sp+8]  = original x1
 *   [sp+16] = original x9  (volatile, used as scratch in common handler)
 *   [sp+24] = original x10 (volatile, used as scratch in common handler)
 *   [sp+32] = original x11 (volatile, used as scratch in common handler)
 *   [sp+40] = original x28 (callee-saved, used as temp for vector ID)
 *   [sp+48] = interrupted SP (machine frame)
 *   [sp+56] = interrupted PC (machine frame)
 *   [sp+64] = original x29
 *   [sp+72] = original x30
 *   [sp+80..95] = untouched Windows ARM64 red zone
 *
 * BUG FIX: Previously x9-x11 were not saved by the caller, so when the common
 * handler used them as scratch, their original values were lost. This caused
 * page fault retries to fail when the faulting instruction used x9-x11.
 */
    .global KiArm64PermVectorSyncSp0_Handler
    .seh_proc KiArm64PermVectorSyncSp0_Handler
KiArm64PermVectorSyncSp0_Handler:
    msr daifset, #0x3
    .seh_nop
    .seh_pushframe
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc 48
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_save_reg x28, 40
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    mrs x9, sp_el0
    mrs x10, elr_el1
    stp x9, x10, [sp, #48]
    mov w1, #0                    /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
    .seh_endproc

/* Sync handler: SyncSpx (vector 4) - MAIN KERNEL SYNC EXCEPTION VECTOR
 *
 * Stack frame layout (96 bytes, 16-byte aligned):
 *   [sp+0]  = original x0
 *   [sp+8]  = original x1
 *   [sp+16] = original x9  (volatile, used as scratch in common handler)
 *   [sp+24] = original x10 (volatile, used as scratch in common handler)
 *   [sp+32] = original x11 (volatile, used as scratch in common handler)
 *   [sp+40] = original x28 (callee-saved, used as temp for vector ID)
 *   [sp+48] = interrupted SP (machine frame)
 *   [sp+56] = interrupted PC (machine frame)
 *   [sp+64] = original x29
 *   [sp+72] = original x30
 *   [sp+80..95] = untouched Windows ARM64 red zone
 */
    .global KiArm64PermVectorSyncSpx_Handler
    .seh_proc KiArm64PermVectorSyncSpx_Handler
KiArm64PermVectorSyncSpx_Handler:
    msr daifset, #0x3
    .seh_nop
    /* The frame is only built on a stack that takes it: a fault here would be taken again at this same instruction, forever */
    msr tpidrro_el0, x0
    .seh_nop
    sub x0, sp, #ARM64_SYNC_ENTRY_FRAME_SIZE
    .seh_nop
    tst x0, #0xF
    .seh_nop
    b.ne .Lsync_spx_stack_fault
    .seh_nop
    at s1e1w, x0
    .seh_nop
    isb
    .seh_nop
    mrs x0, par_el1
    .seh_nop
    tbnz x0, #0, .Lsync_spx_stack_fault
    .seh_nop
    sub x0, sp, #1
    .seh_nop
    at s1e1w, x0
    .seh_nop
    isb
    .seh_nop
    mrs x0, par_el1
    .seh_nop
    tbnz x0, #0, .Lsync_spx_stack_fault
    .seh_nop
    mrs x0, tpidrro_el0
    .seh_nop
    .seh_pushframe
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc 48
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_save_reg x28, 40
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentPrcb]
    ldr w9, [x9, #PbNumber]
    msr tpidrro_el0, x9
    add x9, sp, #ARM64_SYNC_ENTRY_FRAME_SIZE
    mrs x10, elr_el1
    stp x9, x10, [sp, #48]
    mrs x9, esr_el1
    lsr x10, x9, #26
    cmp x10, #0x15               /* SVC from the current EL */
    b.ne .Lsync_spx_generic
    mov w1, #4
    bl KiArm64SvcVectorCommon
    brk #0xf001
.Lsync_spx_generic:
    mov w1, #4                    /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
.Lsync_spx_stack_fault:
    mrs x0, tpidr_el1
    ldr x0, [x0, #PcPanicStackBase]
    cbz x0, .Lsync_spx_no_stack
    add sp, sp, x0
    sub x0, sp, x0
    sub sp, sp, x0
    str x0, [sp, #-16]!
    mrs x0, tpidrro_el0
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]!
    stp x9, x10, [sp, #16]
    stp x11, x28, [sp, #32]
    stp x29, x30, [sp, #64]
    add x29, sp, #64
    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentPrcb]
    ldr w9, [x9, #PbNumber]
    msr tpidrro_el0, x9
    ldr x9, [sp, #ARM64_SYNC_ENTRY_FRAME_SIZE]
    mrs x10, elr_el1
    stp x9, x10, [sp, #48]
    mov w1, #ARM64_VECTOR_KERNEL_STACK_FAULT
    bl KiArm64SyncVectorCommon
    brk #0xf001
.Lsync_spx_no_stack:
    wfe
    b .Lsync_spx_no_stack
    .seh_endproc

/* Sync handler: SyncLowerA64 (vector 8) - same 96-byte frame as SyncSpx */
    .global KiArm64PermVectorSyncLowerA64_Handler
    .seh_proc KiArm64PermVectorSyncLowerA64_Handler
KiArm64PermVectorSyncLowerA64_Handler:
    msr daifset, #0x3
    .seh_nop
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc ARM64_SYNC_ENTRY_FRAME_SIZE
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_nop
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x9, w9

    mov w1, #8                    /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
    .seh_endproc

/* Sync handler: SyncLowerA32 (vector 12) - same 96-byte frame as SyncSpx */
    .global KiArm64PermVectorSyncLowerA32_Handler
    .seh_proc KiArm64PermVectorSyncLowerA32_Handler
KiArm64PermVectorSyncLowerA32_Handler:
    msr daifset, #0x3
    .seh_nop
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc ARM64_SYNC_ENTRY_FRAME_SIZE
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_nop
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x9, w9
    mov w1, #12                   /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
    .seh_endproc

/* SError handler: SErrorSp0 (vector 3) - same 96-byte frame as SyncSpx */
    .global KiArm64PermVectorSErrorSp0_Handler
    .seh_proc KiArm64PermVectorSErrorSp0_Handler
KiArm64PermVectorSErrorSp0_Handler:
    msr daifset, #0x3
    .seh_nop
    .seh_pushframe
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc 48
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_save_reg x28, 40
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    mrs x9, sp_el0
    mrs x10, elr_el1
    stp x9, x10, [sp, #48]
    mov w1, #3                    /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
    .seh_endproc

/* SError handler: SErrorSpx (vector 7) - same 96-byte frame as SyncSpx */
    .global KiArm64PermVectorSErrorSpx_Handler
    .seh_proc KiArm64PermVectorSErrorSpx_Handler
KiArm64PermVectorSErrorSpx_Handler:
    msr daifset, #0x3
    .seh_nop
    .seh_pushframe
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc 48
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_save_reg x28, 40
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    add x9, sp, #ARM64_SYNC_ENTRY_FRAME_SIZE
    mrs x10, elr_el1
    stp x9, x10, [sp, #48]
    mov w1, #7                    /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
    .seh_endproc

/* SError handler: SErrorLowerA64 (vector 11) - same 96-byte frame as SyncSpx */
    .global KiArm64PermVectorSErrorLowerA64_Handler
    .seh_proc KiArm64PermVectorSErrorLowerA64_Handler
KiArm64PermVectorSErrorLowerA64_Handler:
    msr daifset, #0x3
    .seh_nop
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc ARM64_SYNC_ENTRY_FRAME_SIZE
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_nop
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x9, w9
    mov w1, #11                   /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
    .seh_endproc

/* SError handler: SErrorLowerA32 (vector 15) - same 96-byte frame as SyncSpx */
    .global KiArm64PermVectorSErrorLowerA32_Handler
    .seh_proc KiArm64PermVectorSErrorLowerA32_Handler
KiArm64PermVectorSErrorLowerA32_Handler:
    msr daifset, #0x3
    .seh_nop
    stp x0, x1, [sp, #-ARM64_SYNC_ENTRY_FRAME_SIZE]! /* Save original x0, x1 FIRST */
    .seh_stackalloc ARM64_SYNC_ENTRY_FRAME_SIZE
    stp x9, x10, [sp, #16]        /* Save x9, x10 before common handler uses them */
    .seh_nop
    stp x11, x28, [sp, #32]       /* Save x11, x28 */
    .seh_nop
    stp x29, x30, [sp, #64]       /* Save x29, x30 */
    .seh_save_fplr 64
    add x29, sp, #64
    .seh_add_fp 64
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x9, w9
    mov w1, #15                   /* Vector ID in x1, preserving x0 */
    bl KiArm64SyncVectorCommon
    brk #0xf001
    .seh_endproc

/* IRQ handler: IrqSp0 (vector 1) */
    .global KiArm64PermVectorIrqSp0_Handler
    .seh_proc KiArm64PermVectorIrqSp0_Handler
KiArm64PermVectorIrqSp0_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp
    mov w0, #1
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    /*
     * CRITICAL: Mask ALL exceptions before restoring ELR_EL1/SPSR_EL1.
     * If an IRQ fires between msr elr_el1 and eret, the hardware overwrites
     * ELR_EL1/SPSR_EL1 with the current context, losing the return-to-user
     * values. The nested handler's eret would return here, but our subsequent
     * eret would use wrong ELR/SPSR — causing return to a garbage address.
    */
    msr daifset, #0xF
    isb
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    ldp x20, x21, [sp, #0xA0]
    add sp, sp, #ARM64_IRQ_FRAME_SIZE
    mrs x18, tpidr_el1
    eret
    .seh_endproc

/* FIQ handler: FiqSp0 (vector 2) */
    .global KiArm64PermVectorFiqSp0_Handler
    .seh_proc KiArm64PermVectorFiqSp0_Handler
KiArm64PermVectorFiqSp0_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp
    mov w0, #2
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    msr daifset, #0xF
    isb
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    ldp x20, x21, [sp, #0xA0]
    add sp, sp, #ARM64_IRQ_FRAME_SIZE
    mrs x18, tpidr_el1
    eret
    .seh_endproc

/* IRQ handler: IrqSpx (vector 5) - MAIN KERNEL IRQ VECTOR */
    .global KiArm64PermVectorIrqSpx_Handler
    .seh_proc KiArm64PermVectorIrqSpx_Handler
KiArm64PermVectorIrqSpx_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp
    mov w0, #5
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    msr daifset, #0xF
    isb
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    ldp x20, x21, [sp, #0xA0]
    add sp, sp, #ARM64_IRQ_FRAME_SIZE
    mrs x18, tpidr_el1
    eret
    .seh_endproc

/* FIQ handler: FiqSpx (vector 6) */
    .global KiArm64PermVectorFiqSpx_Handler
    .seh_proc KiArm64PermVectorFiqSpx_Handler
KiArm64PermVectorFiqSpx_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp
    mov w0, #6
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    msr daifset, #0xF
    isb
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    ldp x20, x21, [sp, #0xA0]
    add sp, sp, #ARM64_IRQ_FRAME_SIZE
    mrs x18, tpidr_el1
    eret
    .seh_endproc

/* IRQ handler: IrqLowerA64 (vector 9)
 *
 * CRITICAL: This is a lower-EL handler — the interrupted code was running
 * at EL0 using SP_EL0 as its stack pointer.  SP_EL0 is NOT part of the
 * normal GPR save set but MUST be preserved across context switches.
 *
 * If a timer IRQ triggers a scheduler context switch while we're in
 * KiArm64InterruptDispatchEntry, the new thread may write a different
 * value to SP_EL0 (via KiTrapReturn's `msr sp_el0`).  When we resume
 * and eret back to EL0, the CPU would use the WRONG SP_EL0 — causing
 * the non-deterministic SP corruption observed in smss.exe.
 *
 * Save the interrupted GPRs before reading SP_EL0 through a scratch GPR,
 * otherwise the scratch register itself is corrupted on return to EL0.
 * Restore SP_EL0 before restoring the saved GPRs.
 */
    .global KiArm64PermVectorIrqLowerA64_Handler
    .seh_proc KiArm64PermVectorIrqLowerA64_Handler
KiArm64PermVectorIrqLowerA64_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x20, w20
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, sp_el0
    str x9, [sp, #0xD0]           /* Save user SP_EL0 after preserving x9 */
    mrs x18, tpidr_el1
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp

    mov x0, sp
    bl KiArm64SaveIrqUserDebugState
    mov w0, #9
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    msr daifset, #0xF
    isb
    mov x0, sp
    bl KiArm64LoadIrqUserDebugState
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldr x9, [sp, #0xD0]           /* Restore user SP_EL0 BEFORE GPRs */
    msr sp_el0, x9
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    b KiArm64ReturnToUserIrqFrame
    .seh_endproc

/* FIQ handler: FiqLowerA64 (vector 10) — save/restore SP_EL0 (see vector 9) */
    .global KiArm64PermVectorFiqLowerA64_Handler
    .seh_proc KiArm64PermVectorFiqLowerA64_Handler
KiArm64PermVectorFiqLowerA64_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x20, w20
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, sp_el0
    str x9, [sp, #0xD0]           /* Save user SP_EL0 after preserving x9 */
    mrs x18, tpidr_el1
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp

    mov x0, sp
    bl KiArm64SaveIrqUserDebugState
    mov w0, #10
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    msr daifset, #0xF
    isb
    mov x0, sp
    bl KiArm64LoadIrqUserDebugState
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldr x9, [sp, #0xD0]           /* Restore user SP_EL0 BEFORE GPRs */
    msr sp_el0, x9
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    b KiArm64ReturnToUserIrqFrame
    .seh_endproc

/* IRQ handler: IrqLowerA32 (vector 13) — save/restore SP_EL0 (see vector 9) */
    .global KiArm64PermVectorIrqLowerA32_Handler
    .seh_proc KiArm64PermVectorIrqLowerA32_Handler
KiArm64PermVectorIrqLowerA32_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x20, w20
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, sp_el0
    str x9, [sp, #0xD0]           /* Save user SP_EL0 after preserving x9 */
    mrs x18, tpidr_el1
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp
    mov w0, #13
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    msr daifset, #0xF
    isb
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldr x9, [sp, #0xD0]           /* Restore user SP_EL0 BEFORE GPRs */
    msr sp_el0, x9
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    b KiArm64ReturnToUserIrqFrame
    .seh_endproc

/* FIQ handler: FiqLowerA32 (vector 14) — save/restore SP_EL0 (see vector 9) */
    .global KiArm64PermVectorFiqLowerA32_Handler
    .seh_proc KiArm64PermVectorFiqLowerA32_Handler
KiArm64PermVectorFiqLowerA32_Handler:
    sub sp, sp, #ARM64_IRQ_FRAME_SIZE
    .seh_stackalloc ARM64_IRQ_FRAME_SIZE
    stp x20, x21, [sp, #0xA0]
    .seh_save_regp x20, 0xA0
    stp x29, x30, [sp, #0xB0]
    .seh_save_fplr 0xB0
    .seh_endprologue
    ARM64_CLEAR_BRANCH_HISTORY x20, w20
    mrs x20, elr_el1
    mrs x21, spsr_el1
    stp x20, x21, [sp, #0xC0]
    stp x0,  x1,  [sp, #0x00]
    stp x2,  x3,  [sp, #0x10]
    stp x4,  x5,  [sp, #0x20]
    stp x6,  x7,  [sp, #0x30]
    stp x8,  x9,  [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x19, [sp, #0x90]
    mrs x9, sp_el0
    str x9, [sp, #0xD0]           /* Save user SP_EL0 after preserving x9 */
    mrs x18, tpidr_el1
    mrs x9, cntvct_el0
    str x9, [sp, #0x330]
    ARM64_SAVE_NEON sp, ARM64_IRQ_NEON
    ARM64_SAVE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_SAVE_IRQ_EXTRA sp
    mov w0, #14
    mov x1, sp
    bl KiArm64InterruptDispatchOnIsrStack
    msr daifset, #0xF
    isb
    ARM64_RESTORE_FP_CONTROL ARM64_IRQ_FPCR, ARM64_IRQ_FPSR
    ARM64_RESTORE_NEON sp, ARM64_IRQ_NEON
    /* Temporary audit: elapsed vector envelope, including dispatcher exit work. */
    ldr x9, [sp, #0xD8]
    cbz x9, 91f
    mrs x10, cntvct_el0
    ldr x11, [sp, #0x330]
    sub x10, x10, x11
    ldr x11, [x9, #16]
    add x11, x11, x10
    str x11, [x9, #16]
91:
    ARM64_RESTORE_IRQ_EXTRA sp
    ldr x9, [sp, #0xD0]           /* Restore user SP_EL0 BEFORE GPRs */
    msr sp_el0, x9
    ldp x18, x19, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8,  x9,  [sp, #0x40]
    ldp x6,  x7,  [sp, #0x30]
    ldp x4,  x5,  [sp, #0x20]
    ldp x2,  x3,  [sp, #0x10]
    ldp x0,  x1,  [sp, #0x00]
    ldp x29, x30, [sp, #0xB0]
    ldp x20, x21, [sp, #0xC0]
    msr elr_el1, x20
    msr spsr_el1, x21
    b KiArm64ReturnToUserIrqFrame
    .seh_endproc

/* Legacy symbols for external references */
.global KiArm64PermVectorSyncSp0
.set KiArm64PermVectorSyncSp0, KiArm64PermVectorSyncSp0_Handler
.global KiArm64PermVectorSyncSpx
.set KiArm64PermVectorSyncSpx, KiArm64PermVectorSyncSpx_Handler

/*
 * ============================================================================
 * ARM64 EXCEPTION VECTOR TABLE
 * This MUST come AFTER all SEH functions because .space interferes with
 * SEH function size calculations.
 *
 * CRITICAL: Each vector entry MUST be at a 0x80 (128) byte boundary!
 * The ARM64 architecture requires vectors to be aligned at 128-byte intervals.
 * Total table size = 16 entries * 128 bytes = 0x800 bytes
 *
 * The vector table is placed in a separate section ".pvec" with 2048-byte
 * alignment to ensure VBAR_EL1 requirements are met (bits [10:0] must be 0).
 * ============================================================================
 */

    .seh_proc KiArm64BranchHistoryFirmwareWorkaround
KiArm64BranchHistoryFirmwareWorkaround:
    sub sp, sp, #32
    .seh_stackalloc 32
    stp x0, x1, [sp]
    .seh_nop
    stp x2, x3, [sp, #16]
    .seh_nop
    .seh_endprologue
    adrp x1, KiArm64BhbMitigation
    ldr w1, [x1, :lo12:KiArm64BhbMitigation]
    mov w0, #0x3FFF
    movk w0, #0x8000, lsl #16
    tbnz w1, #KI_ARM64_BHB_FIRMWARE_HVC_BIT, 1f
    smc #0
    b 2f
1:
    hvc #0
2:
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp]
    .seh_startepilogue
    add sp, sp, #32
    .seh_stackalloc 32
    .seh_endepilogue
    ret
    .seh_endproc


    .text
    .global KiArm64ReturnToUserIrqFrame
KiArm64ReturnToUserIrqFrame:
    adrp x20, KiArm64KvaShadowActive
    ldrb w20, [x20, :lo12:KiArm64KvaShadowActive]
    cbnz w20, 1f
    ldp x20, x21, [sp, #0xA0]
    add sp, sp, #ARM64_IRQ_FRAME_SIZE
    eret
1:
    mrs x20, tpidr_el1
    ldr x20, [x20, #PcCurrentPrcb]
    ldr w20, [x20, #PbNumber]
    msr tpidrro_el0, x20
    ldr x21, [sp, #0xA8]
    msr far_el1, x21
    adrp x20, KiArm64KvaShadowTtbr1
    ldr x20, [x20, :lo12:KiArm64KvaShadowTtbr1]
    mrs x21, ttbr0_el1
    and x21, x21, #0xFFFF000000000000
    orr x21, x21, #0x0001000000000000
    orr x21, x21, x20
    ldr x20, [sp, #0xA0]
    add sp, sp, #ARM64_IRQ_FRAME_SIZE
    b KiArm64KvaExitX21

    .global KiArm64ReturnToUserFrameX18
KiArm64ReturnToUserFrameX18:
    adrp x16, KiArm64KvaShadowActive
    ldrb w16, [x16, :lo12:KiArm64KvaShadowActive]
    cbnz w16, 1f
    ldp x16, x17, [x18, #TfX16]
    ldr x18, [x18, #TfX18]
    eret
1:
    mrs x16, tpidr_el1
    ldr x16, [x16, #PcCurrentPrcb]
    ldr w16, [x16, #PbNumber]
    msr tpidrro_el0, x16
    ldr x17, [x18, #(TfX16 + 8)]
    msr far_el1, x17
    adrp x16, KiArm64KvaShadowTtbr1
    ldr x16, [x16, :lo12:KiArm64KvaShadowTtbr1]
    mrs x17, ttbr0_el1
    and x17, x17, #0xFFFF000000000000
    orr x17, x17, #0x0001000000000000
    orr x17, x17, x16
    ldr x16, [x18, #TfX16]
    ldr x18, [x18, #TfX18]
    b KiArm64KvaExitX17

    .section .pvec, "ax"
    .balign 2048   /* Ensure 2048-byte alignment for VBAR_EL1 */

    .global KiArm64VectorTable
KiArm64VectorTable:

/* Entry 0 - 0x000: Sync, Current EL SP0 */
    b KiArm64PermVectorSyncSp0_Handler
    .space 0x7C

/* Entry 1 - 0x080: IRQ, Current EL SP0 */
    b KiArm64PermVectorIrqSp0_Handler
    .space 0x7C

/* Entry 2 - 0x100: FIQ, Current EL SP0 */
    b KiArm64PermVectorFiqSp0_Handler
    .space 0x7C

/* Entry 3 - 0x180: SError, Current EL SP0 */
    b KiArm64PermVectorSErrorSp0_Handler
    .space 0x7C

/* Entry 4 - 0x200: Sync, Current EL SPx */
    b KiArm64PermVectorSyncSpx_Handler
    .space 0x7C

/* Entry 5 - 0x280: IRQ, Current EL SPx - MAIN KERNEL IRQ VECTOR */
    b KiArm64PermVectorIrqSpx_Handler
    .space 0x7C

/* Entry 6 - 0x300: FIQ, Current EL SPx */
    b KiArm64PermVectorFiqSpx_Handler
    .space 0x7C

/* Entry 7 - 0x380: SError, Current EL SPx */
    b KiArm64PermVectorSErrorSpx_Handler
    .space 0x7C

/* Entry 8 - 0x400: Sync, Lower EL A64 */
    stp x9, x10, [sp, #(TfX9 - ARM64_SERVICE_FRAME_SIZE)]
    mrs x9, esr_el1
    lsr x10, x9, #26
    cmp x10, #0x15
    b.ne 1f
    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentThread]
    ldrb w9, [x9, #ThDebugActive]
    tbnz w9, #2, 1f
    b KiArm64UserServiceEntry
1:
    ldp x9, x10, [sp, #(TfX9 - ARM64_SERVICE_FRAME_SIZE)]
    b KiArm64PermVectorSyncLowerA64_Handler
    .space 0x50

/* Entry 9 - 0x480: IRQ, Lower EL A64 */
    b KiArm64PermVectorIrqLowerA64_Handler
    .space 0x7C

/* Entry 10 - 0x500: FIQ, Lower EL A64 */
    b KiArm64PermVectorFiqLowerA64_Handler
    .space 0x7C

/* Entry 11 - 0x580: SError, Lower EL A64 */
    b KiArm64PermVectorSErrorLowerA64_Handler
    .space 0x7C

/* Entry 12 - 0x600: Sync, Lower EL A32 */
    b KiArm64PermVectorSyncLowerA32_Handler
    .space 0x7C

/* Entry 13 - 0x680: IRQ, Lower EL A32 */
    b KiArm64PermVectorIrqLowerA32_Handler
    .space 0x7C

/* Entry 14 - 0x700: FIQ, Lower EL A32 */
    b KiArm64PermVectorFiqLowerA32_Handler
    .space 0x7C

/* Entry 15 - 0x780: SError, Lower EL A32 */
    b KiArm64PermVectorSErrorLowerA32_Handler
    .space 0x7C

.macro ARM64_KVA_ENTER
    msr tpidrro_el0, x30
    mrs x30, ttbr0_el1
    orr x30, x30, #0x800
    msr ttbr1_el1, x30
    isb
    mrs x30, tpidrro_el0
.endm

    .section .kvatr, "ax"
    .balign 4096

    .global KiArm64KvaVectorTable
KiArm64KvaVectorTable:
    b KiArm64PermVectorSyncSp0_Handler
    .balign 128
    b KiArm64PermVectorIrqSp0_Handler
    .balign 128
    b KiArm64PermVectorFiqSp0_Handler
    .balign 128
    b KiArm64PermVectorSErrorSp0_Handler
    .balign 128
    b KiArm64PermVectorSyncSpx_Handler
    .balign 128
    b KiArm64PermVectorIrqSpx_Handler
    .balign 128
    b KiArm64PermVectorFiqSpx_Handler
    .balign 128
    b KiArm64PermVectorSErrorSpx_Handler
    .balign 128
    ARM64_KVA_ENTER
    stp x9, x10, [sp, #(TfX9 - ARM64_SERVICE_FRAME_SIZE)]
    mrs x9, esr_el1
    lsr x10, x9, #26
    cmp x10, #0x15
    b.ne 1f
    mrs x9, tpidr_el1
    ldr x9, [x9, #PcCurrentThread]
    ldrb w9, [x9, #ThDebugActive]
    tbnz w9, #2, 1f
    b KiArm64UserServiceEntry
1:
    ldp x9, x10, [sp, #(TfX9 - ARM64_SERVICE_FRAME_SIZE)]
    b KiArm64PermVectorSyncLowerA64_Handler
    .balign 128
    ARM64_KVA_ENTER
    b KiArm64PermVectorIrqLowerA64_Handler
    .balign 128
    ARM64_KVA_ENTER
    b KiArm64PermVectorFiqLowerA64_Handler
    .balign 128
    ARM64_KVA_ENTER
    b KiArm64PermVectorSErrorLowerA64_Handler
    .balign 128
    ARM64_KVA_ENTER
    b KiArm64PermVectorSyncLowerA32_Handler
    .balign 128
    ARM64_KVA_ENTER
    b KiArm64PermVectorIrqLowerA32_Handler
    .balign 128
    ARM64_KVA_ENTER
    b KiArm64PermVectorFiqLowerA32_Handler
    .balign 128
    ARM64_KVA_ENTER
    b KiArm64PermVectorSErrorLowerA32_Handler
    .balign 128

    .global KiArm64KvaExitX17
KiArm64KvaExitX17:
    msr ttbr1_el1, x17
    isb
    mrs x17, far_el1
    eret

    .global KiArm64KvaExitX21
KiArm64KvaExitX21:
    msr ttbr1_el1, x21
    isb
    mrs x21, far_el1
    eret

    .global KiArm64KvaTrampolineEnd
KiArm64KvaTrampolineEnd:
