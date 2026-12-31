/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM64 entry point for the boot loader
 * COPYRIGHT:   Copyright 2024 Ahmed ARIF (contact@eotics.com)
 */

/* No x86 asm includes on ARM64 */

.extern EfiEntry
.extern GlobalImageHandle
.extern GlobalSystemTable
.extern Arm64InitializeMMU
/* Exception trampolines implemented in except.S */
.extern Arm64SyncExceptionHandler
.extern Arm64IrqHandler
.extern Arm64FiqHandler
.extern Arm64SerrorHandler

.text

/* PSTATE/PSR bits used when transitioning from EL2 */
.equ PSR_MODE_EL1H, 0x00000005
.equ PSR_F_BIT,     0x00000040
.equ PSR_I_BIT,     0x00000080
.equ PSR_A_BIT,     0x00000100
.equ PSR_D_BIT,     0x00000200

.globl Arm64EnsureEl1EntryState
Arm64EnsureEl1EntryState:
    /* Determine current exception level */
    mrs x0, CurrentEL
    lsr x0, x0, #2
    cmp x0, #1
    b.eq .Lloader_el1_fp
    cmp x0, #2
    b.ne 1f

    /*
     * TODO: test this :)
     * Drop from EL2 to EL1.
     */
    mrs x3, hcr_el2
    mov x4, #1
    lsl x4, x4, #34       /* HCR_E2H */
    tst x3, x4
    b.eq el2_no_vhe

    /* VHE is enabled: snapshot effective EL1 state via VHE aliases */
    mrs x10, sctlr_el1
    mrs x11, tcr_el1
    mrs x12, ttbr0_el1
    mrs x13, ttbr1_el1
    mrs x14, mair_el1
    mrs x15, vbar_el1
    mrs x16, cpacr_el1

    /* Clear E2H and TGE before entering EL1 */
    mov x3, #0x80000000
    movk x3, #0x300, lsl #32
    msr hcr_el2, x3
    isb

    mrs x3, hcr_el2
    tbnz x3, #34, el2_e2h_res1

    /* Now the *_EL1 mnemonics target the real EL1 registers. Restore. */
    msr sctlr_el1, x10
    msr tcr_el1, x11
    msr ttbr0_el1, x12
    msr ttbr1_el1, x13
    msr mair_el1, x14
    msr vbar_el1, x15
    msr cpacr_el1, x16
    isb
    b el2_common

el2_e2h_res1:
    msr S3_5_C1_C0_0, x10
    msr S3_5_C2_C0_2, x11
    msr S3_5_C2_C0_0, x12
    msr S3_5_C2_C0_1, x13
    msr S3_5_C10_C2_0, x14
    msr S3_5_C12_C0_0, x15
    msr S3_5_C1_C0_2, x16
    isb
    b el2_common

el2_no_vhe:
    /* Non-VHE EL2: set RW=1 and clear TGE before entering EL1 */
    mov x3, #0x80000000
    movk x3, #0x300, lsl #32
    msr hcr_el2, x3
    isb

el2_common:
    /* CNTVOFF_EL2 resets UNKNOWN; every processor's virtual counter must match the secondary processors' zero offset */
    msr cntvoff_el2, xzr
    /* Allow EL1 access to the generic timer and system registers. */
    mrs x1, midr_el1
    msr vpidr_el2, x1
    mrs x1, mpidr_el1
    msr vmpidr_el2, x1

    mrs x5, hcr_el2
    mrs x1, cnthctl_el2
    mov x2, #3
    tbz x5, #34, .Lloader_cnthctl_e2h0
    lsl x2, x2, #10
.Lloader_cnthctl_e2h0:
    orr x1, x1, x2        /* EL1PCEN | EL1PCTEN */
    msr cnthctl_el2, x1

    /* Permit SIMD/FPU and system instructions at EL1 */
    mov x1, xzr
    tbz x5, #34, .Lloader_cptr_e2h0
    mov x1, #0x300000
.Lloader_cptr_e2h0:
    msr cptr_el2, x1
    msr hstr_el2, xzr

    /*
     * Base FP/SIMD is part of the EL1 ABI. Enable CPACR_EL1.FPEN=0b11 and
     * clear ZEN/SMEN at EL1 even when firmware left FPEN=0.
     *
     * At EL2 with HCR_EL2.E2H=1 (the VHE path above), CPACR_EL1 accesses
     * CPTR_EL2 instead of the real EL1 register. Use CPACR_EL12 via its
     * encoding for the actual CPACR_EL1 in that case.
     */
.Lloader_cpacr_start:
    mov x1, #3
    tbnz x5, #34, .Lloader_cpacr_e2h
    mrs x2, cpacr_el1
    orr x2, x2, x1, lsl #20
    bic x2, x2, x1, lsl #16
    bic x2, x2, x1, lsl #24
    msr cpacr_el1, x2
    b .Lloader_cpacr_done
.Lloader_cpacr_e2h:
    mrs x2, S3_5_C1_C0_2
    orr x2, x2, x1, lsl #20
    bic x2, x2, x1, lsl #16
    bic x2, x2, x1, lsl #24
    msr S3_5_C1_C0_2, x2
.Lloader_cpacr_done:
    isb
.Lloader_cpacr_end:

    tbz x5, #34, .Lloader_vm_timer_done
    mrs x4, midr_el1
    ubfx x4, x4, #24, #8
    cmp x4, #0x61
    b.ne .Lloader_vm_timer_done
    mrs x4, S3_5_C15_C1_3
    orr x4, x4, #3
    msr S3_5_C15_C1_3, x4
.Lloader_vm_timer_done:
    /* Expose implemented event counters to EL1 instead of reserving all for EL2. */
    mov x2, xzr
    mrs x1, id_aa64dfr0_el1
    sbfx x1, x1, #8, #4
    cmp x1, #1
    b.lt .Lloader_pmu_ready
    mrs x2, pmcr_el0
    ubfx x2, x2, #11, #5
.Lloader_pmu_ready:
    msr mdcr_el2, x2

    /* Propagate current stack pointer to EL1 */
    mov x1, sp
    msr sp_el1, x1

    /* Mask interrupts during transition */
    mov x1, #(PSR_MODE_EL1H | PSR_F_BIT | PSR_I_BIT | PSR_A_BIT | PSR_D_BIT)
    msr spsr_el2, x1

    /* Resume execution in EL1 right after this block */
    adr x1, 2f
    msr elr_el2, x1
    isb
    eret

/*
 * Direct EL1 entry: the loader can be entered at EL1 (for example as a UEFI
 * application on firmware that runs at EL1). Apply the same base FP/SIMD
 * guarantee here so a firmware FPEN=0 cannot trap the first NEON instruction.
 */
.Lloader_el1_fp:
    mov x1, #3
    mrs x2, cpacr_el1
    orr x2, x2, x1, lsl #20
    bic x2, x2, x1, lsl #16
    bic x2, x2, x1, lsl #24
    msr cpacr_el1, x2
    isb
.Lloader_el1_fp_end:
    b 2f

1:
    /* Unsupported EL (e.g. EL3) – just align stack and return */

2:
    /* Ensure 16-byte aligned stack for C ABI compliance */
    mov x1, sp
    mov x2, #0xF
    and x1, x1, x2
    cbz x1, 3f
    sub sp, sp, x1
3:
    ret

.globl Arm64DropToEl1KeepState
Arm64DropToEl1KeepState:
    mrs x0, CurrentEL
    lsr x0, x0, #2
    cmp x0, #2
    b.ne .Lloader_keep_state_done
    /* EL1 runs uncached until it enables its MMU: write EL2's dirty lines back now, or a later set/way clean stores them over EL1's uncached writes */
    mov x17, x30
    mov x0, #0
    bl __asm_dcache_all
    mov x30, x17
    mov x3, #0x80000000
    movk x3, #0x300, lsl #32
    msr hcr_el2, x3
    isb
    b el2_common
.Lloader_keep_state_done:
    ret

/* ARM64 UEFI entry point */
.globl RealEntryPoint
RealEntryPoint:
    /* x0 = ImageHandle, x1 = SystemTable (UEFI parameters) */

    /* Preserve UEFI parameters prior to EL transition */
    mov x19, x0
    mov x20, x1

    /* Match Windows loader by ensuring we execute in EL1 with aligned SP */
    bl Arm64EnsureEl1EntryState

    /* Save UEFI parameters on stack for later use */
    stp x29, x30, [sp, #-32]!
    stp x19, x20, [sp, #16]
    mov x29, sp

    /* UEFI parameters already preserved in x19/x20 */

    /* Disable interrupts during initialization */
    msr daifset, #0xF
    
    /* Initialize exception vectors */
    bl Arm64SetupExceptionVectors
    
    /* Initialize BSS section */
#if !defined(_MSC_VER) || defined(__clang__)
    ldr x0, =__bss_start__
    ldr x1, =__bss_end__
    sub x2, x1, x0
    cbz x2, bss_done
    
clear_bss:
    str xzr, [x0], #8
    subs x2, x2, #8
    b.ne clear_bss
    
bss_done:
#endif
    /* Publish UEFI handles before we touch MM services */
    ldr x0, =GlobalImageHandle
    str x19, [x0]

    ldr x0, =GlobalSystemTable
    str x20, [x0]

    /* Initialize cache and memory management */
    bl Arm64InitializeCache
    bl Arm64InitializeMMU

    /* Restore UEFI parameters for EfiEntry */
    mov x0, x19  /* ImageHandle */
    mov x1, x20  /* SystemTable */

    /* Keep interrupts masked; the OS/loader enables them when ready */

    /* Call EfiEntry with UEFI parameters */
    bl EfiEntry
    
    /* Should never return, but if it does, loop */
stop:
    b stop

/* ARM64 cache and MMU initialization */
.globl Arm64InitializeCache
Arm64InitializeCache:
    /* Ensure all previous memory operations complete before cache maintenance */
    dsb sy
    isb

    /* Invalidate entire instruction cache to the point of unification */
    ic iallu
    dsb sy
    isb

    /* Optional D-cache maintenance (clean+invalidate by set/way) can be added here if needed */
    ret

/* Setup ARM64 exception vectors */
.globl Arm64SetupExceptionVectors
Arm64SetupExceptionVectors:
    /* Install exception vector table for current EL */
    ldr x0, =arm64_exception_vectors
    mrs x1, CurrentEL
    lsr x1, x1, #2
    cmp x1, #3
    b.eq 1f
    cmp x1, #2
    b.eq 2f
    /* EL1 */
    msr vbar_el1, x0
    isb
    ret
1:  /* EL3 */
    msr vbar_el3, x0
    isb
    ret
2:  /* EL2 */
    msr vbar_el2, x0
    isb
    ret


/* ARM64 equivalent functions - not applicable but needed for compatibility */
.globl Relocator16Boot
Relocator16Boot:
    /* Not supported on ARM64 UEFI */
    b stop

.globl PxeCallApi
PxeCallApi:
    /* PXE not supported on ARM64 for now */
    mov x0, #0
    ret

.globl CallRealMode
CallRealMode:
    /* Real mode not applicable on ARM64 */
    ret

/* Exception vector table for ARM64 */
.align 11
.globl arm64_exception_vectors
arm64_exception_vectors:
    /* Current EL with SP0 */
    .align 7
    b Arm64SyncExceptionHandler     /* Synchronous */
    .align 7
    b Arm64IrqHandler               /* IRQ */
    .align 7
    b Arm64FiqHandler               /* FIQ */
    .align 7
    b Arm64SerrorHandler            /* SError */

    /* Current EL with SPx */
    .align 7
    b Arm64SyncExceptionHandler     /* Synchronous */
    .align 7
    b Arm64IrqHandler               /* IRQ */
    .align 7
    b Arm64FiqHandler               /* FIQ */
    .align 7
    b Arm64SerrorHandler            /* SError */

    /* Lower EL using AArch64 */
    .align 7
    b Arm64SyncExceptionHandler     /* Synchronous */
    .align 7
    b Arm64IrqHandler               /* IRQ */
    .align 7
    b Arm64FiqHandler               /* FIQ */
    .align 7
    b Arm64SerrorHandler            /* SError */

    /* Lower EL using AArch32 */
    .align 7
    b Arm64SyncExceptionHandler     /* Synchronous */
    .align 7
    b Arm64IrqHandler               /* IRQ */
    .align 7
    b Arm64FiqHandler               /* FIQ */
    .align 7
    b Arm64SerrorHandler            /* SError */

/* Boot drive and partition are defined in UEFI disk layer */

/* End of file */
