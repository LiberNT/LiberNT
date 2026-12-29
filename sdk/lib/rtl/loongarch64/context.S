/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Capture the scalar LoongArch64 caller context
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "float.inc"

    .text
    .p2align 2
    .globl RtlCaptureContext
RtlCaptureContext:
    .irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    st.d $r\i, $a0, 8+8*\i
    .endr
    st.d $ra, $a0, 0x108
    LaSaveFloat $a0, 0x110, 0x510
    lu12i.w $t0, 0x800
    ori $t0, $t0, 7
    st.w $t0, $a0, 0
    jr $ra

    .p2align 2
    .globl RtlpLaRestoreContext
RtlpLaRestoreContext:
    move $t1, $a0
    ld.d $t2, $t1, 0x108
    ld.w $t3, $t1, 0
    lu12i.w $t4, 0x800
    ori $t4, $t4, 4
    and $t3, $t3, $t4
    bne $t3, $t4, 1f
    LaRestoreFloat $t1, 0x110, 0x510
1:
    .irp i,1,2,4,5,6,7,8,9,10,11,12,15,16,17,18,19,20,22,23,24,25,26,27,28,29,30,31
    ld.d $r\i, $t1, 8+8*\i
    .endr
    ld.d $sp, $t1, 8+8*3
    jr $t2
