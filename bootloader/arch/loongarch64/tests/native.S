/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Invoke a generated native service and check unknown-service dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .text
    .p2align 2
    .globl KiNativeProbeStart
KiNativeProbeStart:
    addi.d $sp, $sp, -240
    bl NtGetCurrentProcessorNumber
    st.w $a0, $sp, 0
    syscall 0x7fff
    st.w $a0, $sp, 4
    bl RtlGetCurrentPeb
    st.d $tp, $sp, 32
    st.d $a0, $sp, 40
    ld.d $t1, $a0, 0x10
    st.d $t1, $sp, 48
    ld.d $t1, $tp, 0x30
    bne $t1, $tp, 2f
    ld.d $t1, $tp, 8
    st.d $t1, $sp, 56
    ld.d $t2, $tp, 16
    bltu $sp, $t2, 2f
    bgeu $sp, $t1, 2f
    addi.d $a0, $sp, 64
    addi.d $a1, $sp, 68
    addi.d $a2, $sp, 72
    bl RtlGetNtVersionNumbers
    bl CheckProcessParameters
    st.w $a0, $sp, 76
    addi.d $a0, $sp, 96
    bl CheckNativeClocks
    beqz $a0, 2f
    bl CheckNativeRuntime
    beqz $a0, 2f
    addi.d $a0, $sp, 176
    bl CheckNativeSystem
    beqz $a0, 2f
    bl CheckNativeMemory
    st.d $a0, $sp, 128
    lu12i.w $t0, 1
    sub.d $sp, $sp, $t0
    st.d $sp, $sp, 0
    lu12i.w $t1, 2
    sub.d $sp, $sp, $t1
    st.d $sp, $sp, 0
    ld.d $t2, $sp, 0
    bne $t2, $sp, 2f
    add.d $sp, $sp, $t0
    ld.d $t2, $sp, 0
    bnez $t2, 2f
    add.d $sp, $sp, $t0
    ld.d $t2, $sp, 0
    bne $t2, $sp, 2f
    add.d $sp, $sp, $t0
    move $a0, $tp
    bl CheckNativeStack
    beqz $a0, 2f
    move $a0, $tp
    addi.d $a1, $sp, 136
    bl CheckNativeHeap
    beqz $a0, 2f
    addi.d $sp, $sp, -0x520
    move $a0, $sp
    la.local $a1, UnwindReturn
    move $a2, $sp
    bl CheckNativeUnwind
UnwindReturn:
    st.d $a0, $sp, 0x520+80
    la.local $t0, UnwindReturn
    st.d $t0, $sp, 0x520+88
    move $a0, $sp
    bl RtlCaptureContext
    move $a0, $sp
    bl CheckNativeContinuation
    beqz $a0, 2f
    la.local $t0, ContinueReturn
    st.d $t0, $sp, 0x108
    addi.d $t0, $zero, 0x345
    st.d $t0, $sp, 40
    st.d $t0, $sp, 104
    st.d $t0, $sp, 256
    st.d $t0, $sp, 0x110+31*8
    movgr2fr.d $f31, $zero
    move $s8, $zero
    move $t0, $zero
    move $a0, $sp
    move $a1, $zero
    addi.d $sp, $sp, -16
    bl NtContinue
    b 2f
ContinueReturn:
    addi.d $t1, $zero, 0x345
    bne $a0, $t1, 2f
    bne $t0, $t1, 2f
    bne $s8, $t1, 2f
    movfr2gr.d $t2, $f31
    bne $t2, $t1, 2f
    ld.d $t2, $sp, 32
    bne $t2, $sp, 2f
    ld.d $t2, $sp, 24
    bne $t2, $tp, 2f
    lu12i.w $a0, 0x7ffe0
    addi.d $a0, $a0, 0x300
    bl CheckNativeExceptions
    beqz $a0, 2f
    .irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    addi.d $t0, $zero, 0x100+\i
    movgr2fr.d $f\i, $t0
    .endr
    addi.d $t0, $zero, 0x100
    movgr2fcsr $fcsr0, $t0
    .irp i,0,1,2,3,4,5,6,7
    addi.d $t0, $zero, \i
    movgr2cf $fcc\i, $t0
    .endr
    bl NtGetCurrentProcessorNumber
    move $a0, $sp
    la.local $a1, CaptureReturn
    addi.d $a7, $zero, 0x77
    addi.d $s0, $zero, 0x66
    addi.d $s8, $zero, 0x55
    bl RtlCaptureContext
CaptureReturn:
    addi.d $sp, $sp, 0x520
    lu12i.w $t0, 0x7ffe0
    ld.w $t1, $t0, 0x260
    st.w $t1, $sp, 8
    ld.w $t1, $t0, 0x3c0
    st.w $t1, $sp, 12
    ld.d $t1, $t0, 0x300
    st.d $t1, $sp, 16
1:
    ld.w $t1, $t0, 0x18
    dbar 0
    ld.w $t2, $t0, 0x14
    dbar 0
    ld.w $t3, $t0, 0x1c
    bne $t1, $t3, 1b
    st.w $t2, $sp, 24
    st.w $t1, $sp, 28
    ld.d $a0, $sp, 40
    addi.d $sp, $sp, -0x520
    bl NtProcessStartup
    .globl NativeStartupReturn
NativeStartupReturn:
2:
    break 1
