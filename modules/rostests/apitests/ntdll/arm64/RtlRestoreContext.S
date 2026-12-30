/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Observe restored x18 without losing the live TEB
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <asm.h>
#include <ksarm64.h>

    .text
    .align 4
    .global RtlRestoreContextProbe
    .seh_proc RtlRestoreContextProbe
RtlRestoreContextProbe:
    stp     x29, x30, [sp, #-64]!
    .seh_save_fplr_x 64
    stp     x19, x20, [sp, #16]
    .seh_save_regp x19, 16
    stp     x21, x22, [sp, #32]
    .seh_save_regp x21, 32
    stp     x23, x24, [sp, #48]
    .seh_save_regp x23, 48
    mov     x29, sp
    .seh_set_fp
    .seh_endprologue

    mov     x19, x0
    mov     w20, w1
    mov     x21, x2
    mov     x22, x18
    mov     x23, x3
    mov     x24, x4
    bl      RtlCaptureContext
    str     w20, [x19, #CxContextFlags]
    str     x21, [x19, #CxX18]
    adr     x8, RtlRestoreContextProbeResumed
    str     x8, [x19, #CxPc]
    mov     x0, x19
    mov     x1, x23
    blr     x24
RtlRestoreContextProbeResumed:
    mov     x0, x18
    mov     x18, x22
    ldp     x23, x24, [sp, #48]
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #64
    ret
    .seh_endproc

    .global RtlRestoreContextProbeCallback
    .seh_proc RtlRestoreContextProbeCallback
RtlRestoreContextProbeCallback:
    .seh_endprologue
    adr     x0, RtlRestoreContextProbeResumed
    ret
    .seh_endproc
