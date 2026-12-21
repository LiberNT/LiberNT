/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Enter mapped kernel execution from the firmware boot mailbox
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

    .text
    .balign 4
    .globl HalpLa64ApEntry
    .type HalpLa64ApEntry, @function
HalpLa64ApEntry:
    li.w    $t1, 4
    csrxchg $zero, $t1, 0
    csrwr   $zero, 0x4
    csrwr   $zero, 0x41
    li.w    $t1, 1
    csrwr   $t1, 0x44
    dbar    0
    la.local $t0, HalpLa64ApState
    ld.d    $t1, $t0, 120
    csrrd   $t2, 0x20
    bne     $t1, $t2, .Lpark
    ld.d    $t1, $t0, 8
    csrwr   $t1, 0x181
    la.local $t1, .Lmapped
    li.d    $t2, 0x9000000000000000
    or      $t1, $t1, $t2
    or      $t0, $t0, $t2
    jr      $t1
.Lmapped:
    li.w    $t1, 0xb0
    csrwr   $t1, 0
    csrwr   $zero, 0x1
    ld.d    $t1, $t0, 128
    csrwr   $t1, 0x2
    li.w    $t1, 0x100
    csrxchg $zero, $t1, 0x80
    .macro restore offset, csr
    ld.d    $t1, $t0, \offset
    csrwr   $t1, \csr
    .endm
    restore 0, 0x180
    restore 16, 0x182
    restore 24, 0x183
    restore 32, 0x19
    restore 40, 0x1a
    restore 48, 0x1c
    restore 56, 0x1d
    restore 64, 0x1e
    restore 72, 0xc
    restore 80, 0x88
    restore 88, 0x8b
    csrwr   $zero, 0x18
    dbar    0
    invtlb  0, $zero, $zero
    ibar    0
    ld.d    $t1, $t0, 96
    ld.d    $sp, $t0, 104
    ld.d    $a0, $t0, 112
    jr      $t1
.Lpark:
    idle    0
    b       .Lpark
    .size HalpLa64ApEntry, . - HalpLa64ApEntry
