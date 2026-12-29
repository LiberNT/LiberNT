/*
 * PROJECT:     LiberNT vcruntime library
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 longjmp register restore
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .text
    .p2align 2

    .globl __longjmp_noframe
__longjmp_noframe:
    move $t0, $a0
    move $a0, $a1
    bnez $a0, .Lrestore_context
    addi.d $a0, $zero, 1

.Lrestore_context:
    ld.d $ra, $t0, 8
    ld.d $sp, $t0, 16
    ld.d $fp, $t0, 24
    ld.d $s0, $t0, 32
    ld.d $s1, $t0, 40
    ld.d $s2, $t0, 48
    ld.d $s3, $t0, 56
    ld.d $s4, $t0, 64
    ld.d $s5, $t0, 72
    ld.d $s6, $t0, 80
    ld.d $s7, $t0, 88
    ld.d $s8, $t0, 96
    ld.d $t1, $t0, 104
    movgr2fcsr $fcsr0, $t1
    fld.d $fs0, $t0, 112
    fld.d $fs1, $t0, 120
    fld.d $fs2, $t0, 128
    fld.d $fs3, $t0, 136
    fld.d $fs4, $t0, 144
    fld.d $fs5, $t0, 152
    fld.d $fs6, $t0, 160
    fld.d $fs7, $t0, 168
    jr $ra
