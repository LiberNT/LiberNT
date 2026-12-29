/*
 * PROJECT:     LiberNT LoongArch64 HAL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Application processor entry from the firmware mailbox
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define AP_PARAMETERS 0x400
#define AP_CRMD       0x00
#define AP_PWCL       0x08
#define AP_PWCH       0x10
#define AP_STLBPS     0x18
#define AP_TLBREHI    0x20
#define AP_TLBRENTRY  0x28
#define AP_PGDL       0x30
#define AP_PGDH       0x38
#define AP_ASID       0x40
#define AP_PCR        0x48
#define AP_EENTRY     0x50
#define AP_SP         0x58
#define AP_A0         0x60
#define AP_PC         0x68

    .section .text$HalpLaApTrampoline, "xr"
    .p2align 3
    .globl HalpLaApTrampoline
    .globl HalpLaApTrampolineEnd
HalpLaApTrampoline:
    pcaddi $t8, 0
    addi.d $t8, $t8, AP_PARAMETERS
    li.w $t0, 0xa8
    csrwr $t0, 0x0
    li.w $t0, 0x11
    csrwr $t0, 0x180
    ld.d $t0, $t8, AP_PWCL
    csrwr $t0, 0x1c
    ld.d $t0, $t8, AP_PWCH
    csrwr $t0, 0x1d
    ld.d $t0, $t8, AP_STLBPS
    csrwr $t0, 0x1e
    ld.d $t0, $t8, AP_TLBREHI
    csrwr $t0, 0x8e
    ld.d $t0, $t8, AP_TLBRENTRY
    csrwr $t0, 0x88
    ld.d $t0, $t8, AP_PGDL
    csrwr $t0, 0x19
    ld.d $t0, $t8, AP_PGDH
    csrwr $t0, 0x1a
    ld.d $t0, $t8, AP_ASID
    csrwr $t0, 0x18
    ld.d $t0, $t8, AP_PCR
    csrwr $t0, 0x30
    ld.d $t0, $t8, AP_EENTRY
    csrwr $t0, 0xc
    li.w $t0, 0
    csrwr $t0, 0x4
    invtlb 0, $zero, $zero
    ld.d $t0, $t8, AP_CRMD
    csrwr $t0, 0x0
    ld.d $sp, $t8, AP_SP
    ld.d $r21, $t8, AP_PCR
    ld.d $a0, $t8, AP_A0
    ld.d $t0, $t8, AP_PC
    ibar 0
    jirl $zero, $t0, 0
HalpLaApTrampolineEnd:
