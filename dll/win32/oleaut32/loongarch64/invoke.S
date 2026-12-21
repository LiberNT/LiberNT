/*
 * PROJECT:     LiberNT OLE Automation
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Invoke a LoongArch64 Automation method with integer and floating-point arguments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .text
    .balign 4
    .globl invoke_method
    .type invoke_method, @function
invoke_method:
    .cfi_startproc
    addi.d  $sp, $sp, -32
    .cfi_def_cfa_offset 32
    st.d    $ra, $sp, 24
    .cfi_offset 1, -8
    st.d    $fp, $sp, 16
    .cfi_offset 22, -16
    st.d    $a1, $sp, 8
    st.d    $a3, $sp, 0
    move    $fp, $sp
    .cfi_def_cfa_register 22
    move    $t0, $a0
    move    $t1, $a1
    addi.d  $t2, $a2, -8
    bge     $zero, $t2, .Lregisters
    addi.d  $t3, $t2, 1
    srli.d  $t3, $t3, 1
    slli.d  $t3, $t3, 4
    sub.d   $sp, $sp, $t3
    slli.d  $t2, $t2, 3
    addi.d  $t4, $t1, 64
.Lstack:
    addi.d  $t2, $t2, -8
    ldx.d   $t3, $t4, $t2
    stx.d   $t3, $sp, $t2
    bnez    $t2, .Lstack
.Lregisters:
    fld.d   $fa0, $a3, 0
    fld.d   $fa1, $a3, 8
    fld.d   $fa2, $a3, 16
    fld.d   $fa3, $a3, 24
    fld.d   $fa4, $a3, 32
    fld.d   $fa5, $a3, 40
    fld.d   $fa6, $a3, 48
    fld.d   $fa7, $a3, 56
    ld.d    $a0, $t1, 0
    ld.d    $a1, $t1, 8
    ld.d    $a2, $t1, 16
    ld.d    $a3, $t1, 24
    ld.d    $a4, $t1, 32
    ld.d    $a5, $t1, 40
    ld.d    $a6, $t1, 48
    ld.d    $a7, $t1, 56
    jirl    $ra, $t0, 0
    move    $sp, $fp
    .cfi_def_cfa_register 3
    ld.d    $t0, $sp, 8
    ld.d    $t1, $sp, 0
    st.d    $a0, $t0, 0
    st.d    $a1, $t0, 8
    fst.d   $fa0, $t1, 0
    ld.d    $fp, $sp, 16
    .cfi_restore 22
    ld.d    $ra, $sp, 24
    .cfi_restore 1
    addi.d  $sp, $sp, 32
    .cfi_def_cfa_offset 0
    jr      $ra
    .cfi_endproc
    .size invoke_method, .-invoke_method
