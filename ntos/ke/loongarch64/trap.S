/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 exception entry and exit through KTRAP_FRAME
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <loongarch64/ketypes.h>
#include "float.inc"

#define TF(n) LA64_KTRAP_FRAME_GPR(n)
#define TS LA64_KPCR_TRAP_SCRATCH

    .section .text$KiLaTrapEntry, "xr"
    .p2align 12
    .globl KiLaTrapEntry
KiLaTrapEntry:
    csrwr $t0, LA64_CSR_SCRATCH
    csrrd $t0, 0x8
    csrwr $r21, LA64_CSR_PCR
    st.d $t0, $r21, TS + 16
    csrrd $t0, LA64_CSR_PCR
    st.d $t0, $r21, TS + 0
    move $t0, $r21
    csrwr $t0, LA64_CSR_PCR
    st.d $sp, $r21, TS + 8
    csrrd $t0, 0x1
    andi $t0, $t0, 3
    beqz $t0, 1f
    ld.d $sp, $r21, LA64_KPCR_INITIAL_STACK
1:
    addi.d $sp, $sp, -LA64_KTRAP_FRAME_LENGTH
    .irp i,1,2,4,5,6,7,8,9,10,11,13,14,15,16,17,18,19,20,22,23,24,25,26,27,28,29,30,31
    st.d $r\i, $sp, TF(\i)
    .endr
    csrrd $t0, LA64_CSR_SCRATCH
    st.d $t0, $sp, TF(12)
    ld.d $t0, $r21, TS + 8
    st.d $t0, $sp, TF(3)
    ld.d $t0, $r21, TS + 0
    st.d $t0, $sp, TF(21)
    ld.d $t0, $r21, TS + 16
    st.d $t0, $sp, LA64_KTRAP_FRAME_BADI
    csrrd $t0, 0x6
    st.d $t0, $sp, LA64_KTRAP_FRAME_ERA
    csrrd $t0, 0x1
    st.d $t0, $sp, LA64_KTRAP_FRAME_PRMD
    csrrd $t0, 0x5
    st.d $t0, $sp, LA64_KTRAP_FRAME_ESTAT
    csrrd $t0, 0x7
    st.d $t0, $sp, LA64_KTRAP_FRAME_BADV
    csrrd $t0, 0x2
    st.d $t0, $sp, LA64_KTRAP_FRAME_EUEN
    st.d $zero, $sp, 0
    st.d $zero, $sp, LA64_KTRAP_FRAME_LINK
    ld.bu $t0, $r21, LA64_KPCR_CURRENT_IRQL
    st.b $t0, $sp, LA64_KTRAP_FRAME_PREVIOUS_IRQL
    LaSaveFloat $sp, LA64_KTRAP_FRAME_F, LA64_KTRAP_FRAME_FCC
    move $a0, $sp
    bl KiLaTrapDispatch
    beqz $a0, 3f
    move $a0, $sp
    bl KiLaMoveToLargeStack
    move $sp, $a0
    move $a0, $a1
    move $a1, $sp
    bl KiLaConvertToGuiThread
3:
    move $a0, $sp

    .globl KiLaExitToTrapFrame
KiLaExitToTrapFrame:
    move $t0, $zero
    ori $t1, $zero, 4
    csrxchg $t0, $t1, 0x0
    move $sp, $a0
    LaRestoreFloat $sp, LA64_KTRAP_FRAME_F, LA64_KTRAP_FRAME_FCC
    ld.d $t0, $sp, LA64_KTRAP_FRAME_ERA
    csrwr $t0, 0x6
    ld.d $t0, $sp, LA64_KTRAP_FRAME_PRMD
    csrwr $t0, 0x1
    ld.d $t0, $sp, LA64_KTRAP_FRAME_PRMD
    andi $t0, $t0, 3
    beqz $t0, 2f
    ld.d $r21, $sp, TF(21)
2:
    .irp i,1,2,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,22,23,24,25,26,27,28,29,30,31
    ld.d $r\i, $sp, TF(\i)
    .endr
    ld.d $sp, $sp, TF(3)
    ertn

    .section .text$KiLaCallService, "xr"
    .p2align 2
    .globl KiLaCallService
KiLaCallService:
    addi.d $sp, $sp, -208
    st.d $ra, $sp, 200
    st.d $fp, $sp, 192
    addi.d $fp, $sp, 208
    move $t0, $a0
    move $t1, $a1
    .set Slot, 0
    .rept 24
    ld.d $t2, $t1, 64 + Slot * 8
    st.d $t2, $sp, Slot * 8
    .set Slot, Slot + 1
    .endr
    ld.d $a0, $t1, 0
    ld.d $a1, $t1, 8
    ld.d $a2, $t1, 16
    ld.d $a3, $t1, 24
    ld.d $a4, $t1, 32
    ld.d $a5, $t1, 40
    ld.d $a6, $t1, 48
    ld.d $a7, $t1, 56
    jirl $ra, $t0, 0
    ld.d $ra, $sp, 200
    ld.d $fp, $sp, 192
    addi.d $sp, $sp, 208
    jr $ra

    .section .text$KiLaUserCopy, "xr"
    .p2align 2
    .globl KiLaUserCopy
    .globl KiLaUserCopyStart
    .globl KiLaUserCopyEnd
    .globl KiLaUserCopyFault
KiLaUserCopy:
    move $t0, $zero
KiLaUserCopyStart:
    beq $t0, $a2, 3f
    ldx.bu $t1, $a1, $t0
    stx.b $t1, $a0, $t0
    addi.d $t0, $t0, 1
    b KiLaUserCopyStart
KiLaUserCopyEnd:
3:
    move $a0, $zero
    jr $ra
KiLaUserCopyFault:
    lu12i.w $a0, -0x40000
    ori $a0, $a0, 5
    jr $ra
