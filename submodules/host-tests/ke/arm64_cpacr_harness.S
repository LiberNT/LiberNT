/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The whole ARM64 entry.S and smp_trampoline.S in a bare-metal image that starts them at EL2 and at EL1
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .section .text.start, "ax"
    .globl _start
_start:
    ldr x0, =BootStackTop
    mov sp, x0
    ldr x0, =Vectors
    msr vbar_el2, x0
    isb
    /* The trampoline parks EL2 on vectors of its own: let the hypervisor call of Report leave them */
    ldr x0, =HalpArm64ApParkVectors + 0x400
    ldr x1, =Stop
    sub x1, x1, x0
    ubfx x1, x1, #2, #26
    movz w2, #0x1400, lsl #16
    orr w1, w1, w2
    str w1, [x0]
    dsb sy
    ic iallu
    dsb sy
    isb
    bl HarnessMain
0:  b 0b

    .globl Semihost
Semihost:
    hlt #0xf000
    ret

/* void Run(SCENARIO *Scenario): Routine, El, HcrEl2, CpacrEl1, CptrEl2, SctlrEl1; out CpacrEl1, CptrEl2, El, Vector, Sp, Arg0 */
    .globl Run
Run:
    stp x29, x30, [sp, #-96]!
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    stp x23, x24, [sp, #48]
    stp x25, x26, [sp, #64]
    stp x27, x28, [sp, #80]
    ldr x9, =Saved
    mov x10, sp
    stp x10, x0, [x9]
    ldp x11, x12, [x0]
    ldp x13, x14, [x0, #16]
    ldp x15, x16, [x0, #32]
    mov x17, #0x80000000
    msr hcr_el2, x17
    isb
    msr sctlr_el1, x16
    msr cpacr_el1, x14
    ldr x17, =Vectors
    msr vbar_el1, x17
    ldr x17, =EntryStackTop
    msr sp_el1, x17
    msr hcr_el2, x13
    isb
    msr cptr_el2, x15
    isb
    ldr x30, =Returned
    cmp x12, #1
    b.eq 1f
    mov sp, x17
    br x11
1:  mov x17, #0x3c5
    msr spsr_el2, x17
    msr elr_el2, x11
    isb
    eret

    .globl Returned
Returned:
    mov x3, #0
Report:
    mrs x1, cpacr_el1
    mrs x2, CurrentEL
    mov x4, sp
    hvc #0

/* The status of the scenario is in x0 to x4 */
Stop:
    ldr x9, =Saved
    ldp x10, x11, [x9]
    str x1, [x11, #48]
    mrs x5, cptr_el2
    stp x5, x2, [x11, #56]
    stp x3, x4, [x11, #72]
    str x0, [x11, #88]
    mov sp, x10
    mov x5, #0x80000000
    msr hcr_el2, x5
    isb
    ldr x6, =Vectors
    msr vbar_el2, x6
    msr cptr_el2, xzr
    isb
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x23, x24, [sp, #48]
    ldp x25, x26, [sp, #64]
    ldp x27, x28, [sp, #80]
    ldp x29, x30, [sp], #96
    ret

    .globl __asm_dcache_all, Arm64SyncExceptionHandler, Arm64IrqHandler, Arm64FiqHandler, Arm64SerrorHandler
    .globl Arm64InitializeMMU, EfiEntry
__asm_dcache_all:
    ret
Arm64SyncExceptionHandler:
Arm64IrqHandler:
Arm64FiqHandler:
Arm64SerrorHandler:
Arm64InitializeMMU:
EfiEntry:
    b .

    .balign 2048
Vectors:
    .set Vector, 0
    .rept 16
    .balign 128
    .if Vector == 8
    b Stop
    .else
    mov x3, #(Vector + 1)
    b Report
    .endif
    .set Vector, Vector + 1
    .endr

    .bss
    .balign 16
Saved:
    .space 16
    .space 0x4000
BootStackTop:
    .space 0x1000
EntryStackTop:
    .globl GlobalImageHandle, GlobalSystemTable
GlobalImageHandle:
    .space 8
GlobalSystemTable:
    .space 8

#include "bootloader/arch/arm64/entry.S"
#include "ntos/hal/arm64/smp_trampoline.S"

    .text
    .globl LoaderCommon, ApVhe
LoaderCommon:
    b el2_common
ApVhe:
    b .Lap_el2_vhe

    .data
    .balign 8
    .globl ApDataPhys, ApOffsets
ApDataPhys:
    .quad HalpArm64ApDataPhys
ApOffsets:
    .quad AP_DATA_SCTLR_OFF, AP_DATA_VBAR_OFF, AP_DATA_ENTRY_OFF, AP_DATA_STACK_OFF, AP_DATA_ARG0_OFF, AP_DATA_SYNC_OFF
    .quad AP_DATA_CPACR_OFF, AP_DATA_PROGRESS_OFF
