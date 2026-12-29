/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 kernel stack switch and thread start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <loongarch64/ketypes.h>

#define SW(n) (LA64_KSWITCH_FRAME_S0 + 8 * (n))
#define SWF(n) (LA64_KSWITCH_FRAME_F + 8 * (n))

    .section .text$KiLaSwitchStacks, "xr"
    .p2align 2
    .globl KiLaSwitchStacks
KiLaSwitchStacks:
    addi.d $sp, $sp, -LA64_KSWITCH_FRAME_LENGTH
    st.d $s0, $sp, SW(0)
    st.d $s1, $sp, SW(1)
    st.d $s2, $sp, SW(2)
    st.d $s3, $sp, SW(3)
    st.d $s4, $sp, SW(4)
    st.d $s5, $sp, SW(5)
    st.d $s6, $sp, SW(6)
    st.d $s7, $sp, SW(7)
    st.d $s8, $sp, SW(8)
    st.d $fp, $sp, LA64_KSWITCH_FRAME_FP
    st.d $ra, $sp, LA64_KSWITCH_FRAME_RA
    fst.d $fs0, $sp, SWF(0)
    fst.d $fs1, $sp, SWF(1)
    fst.d $fs2, $sp, SWF(2)
    fst.d $fs3, $sp, SWF(3)
    fst.d $fs4, $sp, SWF(4)
    fst.d $fs5, $sp, SWF(5)
    fst.d $fs6, $sp, SWF(6)
    fst.d $fs7, $sp, SWF(7)
    st.b $a0, $sp, LA64_KSWITCH_FRAME_APC_BYPASS
    st.d $sp, $a3, 0
    move $sp, $a4
    ld.bu $a0, $sp, LA64_KSWITCH_FRAME_APC_BYPASS
    bl KiSwapContextResume
    ld.d $s0, $sp, SW(0)
    ld.d $s1, $sp, SW(1)
    ld.d $s2, $sp, SW(2)
    ld.d $s3, $sp, SW(3)
    ld.d $s4, $sp, SW(4)
    ld.d $s5, $sp, SW(5)
    ld.d $s6, $sp, SW(6)
    ld.d $s7, $sp, SW(7)
    ld.d $s8, $sp, SW(8)
    ld.d $fp, $sp, LA64_KSWITCH_FRAME_FP
    ld.d $ra, $sp, LA64_KSWITCH_FRAME_RA
    fld.d $fs0, $sp, SWF(0)
    fld.d $fs1, $sp, SWF(1)
    fld.d $fs2, $sp, SWF(2)
    fld.d $fs3, $sp, SWF(3)
    fld.d $fs4, $sp, SWF(4)
    fld.d $fs5, $sp, SWF(5)
    fld.d $fs6, $sp, SWF(6)
    fld.d $fs7, $sp, SWF(7)
    addi.d $sp, $sp, LA64_KSWITCH_FRAME_LENGTH
    jr $ra

#define EX(n) (LA64_KEXCEPTION_FRAME_S0 + 8 * (n))
#define EXF(n) (LA64_KEXCEPTION_FRAME_F + 8 * (n))

.macro LaRestoreCalloutFrame
    ld.d $s0, $sp, EX(0)
    ld.d $s1, $sp, EX(1)
    ld.d $s2, $sp, EX(2)
    ld.d $s3, $sp, EX(3)
    ld.d $s4, $sp, EX(4)
    ld.d $s5, $sp, EX(5)
    ld.d $s6, $sp, EX(6)
    ld.d $s7, $sp, EX(7)
    ld.d $s8, $sp, EX(8)
    ld.d $fp, $sp, LA64_KEXCEPTION_FRAME_FP
    ld.d $ra, $sp, LA64_KEXCEPTION_FRAME_RA
    fld.d $fs0, $sp, EXF(0)
    fld.d $fs1, $sp, EXF(1)
    fld.d $fs2, $sp, EXF(2)
    fld.d $fs3, $sp, EXF(3)
    fld.d $fs4, $sp, EXF(4)
    fld.d $fs5, $sp, EXF(5)
    fld.d $fs6, $sp, EXF(6)
    fld.d $fs7, $sp, EXF(7)
    addi.d $sp, $sp, LA64_KCALLOUT_FRAME_LENGTH
.endm

    .section .text$KiCallUserMode, "xr"
    .p2align 2
    .globl KiCallUserMode
KiCallUserMode:
    addi.d $sp, $sp, -LA64_KCALLOUT_FRAME_LENGTH
    st.d $s0, $sp, EX(0)
    st.d $s1, $sp, EX(1)
    st.d $s2, $sp, EX(2)
    st.d $s3, $sp, EX(3)
    st.d $s4, $sp, EX(4)
    st.d $s5, $sp, EX(5)
    st.d $s6, $sp, EX(6)
    st.d $s7, $sp, EX(7)
    st.d $s8, $sp, EX(8)
    st.d $fp, $sp, LA64_KEXCEPTION_FRAME_FP
    st.d $ra, $sp, LA64_KEXCEPTION_FRAME_RA
    fst.d $fs0, $sp, EXF(0)
    fst.d $fs1, $sp, EXF(1)
    fst.d $fs2, $sp, EXF(2)
    fst.d $fs3, $sp, EXF(3)
    fst.d $fs4, $sp, EXF(4)
    fst.d $fs5, $sp, EXF(5)
    fst.d $fs6, $sp, EXF(6)
    fst.d $fs7, $sp, EXF(7)
    st.d $a0, $sp, LA64_KCALLOUT_FRAME_OUTPUT_BUFFER
    st.d $a1, $sp, LA64_KCALLOUT_FRAME_OUTPUT_LENGTH
    move $a0, $sp
    bl KiLaUserModeCallout
    LaRestoreCalloutFrame
    jr $ra

    .section .text$KiCallbackReturn, "xr"
    .p2align 2
    .globl KiCallbackReturn
KiCallbackReturn:
    move $sp, $a0
    move $a0, $a1
    LaRestoreCalloutFrame
    jr $ra

    .section .text$KiThreadStartup, "xr"
    .p2align 2
    .globl KiThreadStartup
KiThreadStartup:
    ld.d $s0, $sp, LA64_KSTART_FRAME_SYSTEM_ROUTINE
    ld.d $s1, $sp, LA64_KSTART_FRAME_START_ROUTINE
    ld.d $s2, $sp, LA64_KSTART_FRAME_START_CONTEXT
    addi.d $sp, $sp, LA64_KSTART_FRAME_LENGTH
    ori $a0, $zero, 1
    bl KfLowerIrql
    ori $t0, $zero, 4
    csrxchg $t0, $t0, 0x0
    move $a0, $s1
    move $a1, $s2
    move $t0, $s0
    move $s0, $zero
    move $s1, $zero
    move $s2, $zero
    jirl $ra, $t0, 0
    b KiLaStartUserThread

    .section .text$KiRetireDpcListInDpcStack, "xr"
    .p2align 2
    .globl KiRetireDpcListInDpcStack
KiRetireDpcListInDpcStack:
    move $t0, $sp
    move $sp, $a1
    addi.d $sp, $sp, -16
    st.d $t0, $sp, 0
    st.d $ra, $sp, 8
    bl KiRetireDpcList
    ld.d $t0, $sp, 0
    ld.d $ra, $sp, 8
    move $sp, $t0
    jr $ra

    .section .text$KiCallOnKernelStack, "xr"
    .p2align 2
    .globl KiCallOnKernelStack
KiCallOnKernelStack:
    move $t0, $sp
    move $sp, $a1
    addi.d $sp, $sp, -16
    st.d $t0, $sp, 0
    st.d $ra, $sp, 8
    bl KiRunStackCallout
    ld.d $t0, $sp, 0
    ld.d $ra, $sp, 8
    move $sp, $t0
    jr $ra
