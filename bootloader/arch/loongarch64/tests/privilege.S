/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Enter PLV3 and retry handled memory faults on the boot processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "float.inc"
#include <loongarch64/ketypes.h>

    .text
    .p2align 2
    .globl KiUserProbeStart
    .globl KiUserProbeSyscall
    .globl KiUserProbeEnd
KiUserProbeStart:
    addi.d $t0, $zero, 42
    st.d $t0, $sp, -8
    ld.d $a0, $sp, -8
KiUserProbeSyscall:
    syscall 0
KiUserProbeEnd:

    .globl KiRunUserProbe
KiRunUserProbe:
    addi.d $sp, $sp, -416
    st.d $ra, $sp, 0
    st.d $tp, $sp, 8
    st.d $fp, $sp, 16
    st.d $s0, $sp, 24
    st.d $s1, $sp, 32
    st.d $s2, $sp, 40
    st.d $s3, $sp, 48
    st.d $s4, $sp, 56
    st.d $s5, $sp, 64
    st.d $s6, $sp, 72
    st.d $s7, $sp, 80
    st.d $s8, $sp, 88
    st.d $a2, $sp, 96
    st.d $zero, $a2, 40
    st.d $a3, $sp, 136
    csrrd $t0, 0xC
    st.d $t0, $sp, 104
    ld.d $t0, $r21, LA64_KPCR_INITIAL_STACK
    st.d $t0, $sp, 112
    csrrd $t0, 0x2
    st.d $t0, $sp, 120
    st.d $r21, $sp, 128
    addi.d $t0, $zero, 1
    csrwr $t0, 0x2
    LaSaveFloat $sp, 144, 400
    movgr2fcsr $fcsr0, $zero
    .irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    movgr2fr.d $f\i, $zero
    .endr
    .irp i,0,1,2,3,4,5,6,7
    movgr2cf $fcc\i, $zero
    .endr
    st.d $sp, $r21, LA64_KPCR_INITIAL_STACK
    la.local $t0, KiProbeVector
    csrwr $t0, 0xC
    csrwr $a0, 0x6
    slli.d $t0, $a3, 2
    ori $t0, $t0, 3
    csrwr $t0, 0x1
    move $sp, $a1
    move $ra, $zero
    move $tp, $a4
    move $fp, $zero
    move $s0, $zero
    move $s1, $zero
    move $s2, $zero
    move $s3, $zero
    move $s4, $zero
    move $s5, $zero
    move $s6, $zero
    move $s7, $zero
    move $s8, $zero
    move $a0, $zero
    move $a1, $zero
    move $a2, $zero
    move $a3, $zero
    move $a4, $zero
    move $a5, $zero
    move $a6, $zero
    move $a7, $zero
    move $t0, $zero
    move $t1, $zero
    move $t2, $zero
    move $t3, $zero
    move $t4, $zero
    move $t5, $zero
    move $t6, $zero
    move $t7, $zero
    move $t8, $zero
    move $r21, $zero
    ertn

    .p2align 12
KiProbeVector:
    csrwr $t0, LA64_CSR_SCRATCH
    csrrd $t0, 0x8
    csrwr $r21, LA64_CSR_PCR
    st.d $t0, $r21, LA64_KPCR_TRAP_SCRATCH+40
    st.d $sp, $r21, LA64_KPCR_TRAP_SCRATCH+32
    ld.d $sp, $r21, LA64_KPCR_INITIAL_STACK
    addi.d $sp, $sp, -0x520
    csrrd $t0, LA64_CSR_SCRATCH
    st.d $t0, $sp, 104
    csrrd $t0, LA64_CSR_PCR
    st.d $t0, $sp, 8+8*21
    move $t0, $r21
    csrwr $t0, LA64_CSR_PCR
    ld.d $t0, $sp, 0x520+104
    csrwr $t0, 0xC
    ld.d $t0, $sp, 0x520+136
    beqz $t0, KiProbeUnhandled
    csrrd $t0, 0x1
    andi $t0, $t0, 7
    addi.d $t0, $t0, -7
    bnez $t0, KiProbeUnhandled
    .irp i,0,1,2,4,5,6,7,8,9,10,11,13,14,15,16,17,18,19,20,22,23,24,25,26,27,28,29,30,31
    st.d $r\i, $sp, 8+8*\i
    .endr
    ld.d $t0, $r21, LA64_KPCR_TRAP_SCRATCH+32
    st.d $t0, $sp, 32
    csrrd $t0, 0x6
    st.d $t0, $sp, 0x108
    lu12i.w $t0, 0x800
    ori $t0, $t0, 7
    st.d $t0, $sp, 0
    st.d $zero, $sp, 0x518
    LaSaveFloat $sp, 0x110, 0x510
    movgr2fcsr $fcsr0, $zero
    ld.d $tp, $sp, 0x520+8
    csrrd $a0, 0x5
    bstrpick.d $a0, $a0, 21, 16
    addi.d $t0, $a0, -11
    beqz $t0, KiProbeService
    csrrd $a1, 0x7
    ld.d $a2, $sp, 0x520+96
    move $a3, $sp
    bl KiDispatchBootFault
    beqz $a0, KiProbeExit
    b KiProbeResume
KiProbeService:
    move $a0, $sp
    ld.d $a1, $sp, 0x520+96
    ld.d $a2, $r21, LA64_KPCR_TRAP_SCRATCH+40
    bstrpick.d $a2, $a2, 14, 0
    bl KiDispatchBootService
    beqz $a0, KiProbeExit
KiProbeResume:
    ld.d $t0, $sp, 0x108
    csrwr $t0, 0x6
    addi.d $t0, $zero, 7
    csrwr $t0, 0x1
    la.local $t0, KiProbeVector
    csrwr $t0, 0xC
    LaRestoreFloat $sp, 0x110, 0x510
    .irp i,1,2,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    ld.d $r\i, $sp, 8+8*\i
    .endr
    ld.d $sp, $sp, 32
    ertn
KiProbeExit:
    ld.d $t0, $sp, 0x108
    csrwr $t0, 0x6
    addi.d $t0, $zero, 7
    csrwr $t0, 0x1
    ld.d $a0, $sp, 40
KiProbeUnhandled:
    addi.d $sp, $sp, 0x520
KiProbeDone:
    ld.d $t1, $sp, 96
    ld.d $t0, $r21, LA64_KPCR_TRAP_SCRATCH+32
    st.d $t0, $t1, 48
    csrrd $t0, 0x1
    st.d $t0, $t1, 0
    csrrd $t0, 0x5
    st.d $t0, $t1, 8
    csrrd $t0, 0x6
    st.d $t0, $t1, 16
    csrrd $t0, 0x7
    st.d $t0, $t1, 24
    st.d $a0, $t1, 32
    ld.d $t0, $sp, 112
    st.d $t0, $r21, LA64_KPCR_INITIAL_STACK
    LaRestoreFloat $sp, 144, 400
    ld.d $t0, $sp, 120
    csrwr $t0, 0x2
    ld.d $r21, $sp, 128
    ld.d $ra, $sp, 0
    ld.d $tp, $sp, 8
    ld.d $fp, $sp, 16
    ld.d $s0, $sp, 24
    ld.d $s1, $sp, 32
    ld.d $s2, $sp, 40
    ld.d $s3, $sp, 48
    ld.d $s4, $sp, 56
    ld.d $s5, $sp, 64
    ld.d $s6, $sp, 72
    ld.d $s7, $sp, 80
    ld.d $s8, $sp, 88
    addi.d $sp, $sp, 416
    move $t0, $ra
    csrwr $t0, 0x6
    csrwr $zero, 0x1
    ertn
