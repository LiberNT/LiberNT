/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native OSF PAL processor-local kernel access
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ksalpha.h>
        .text
        .set noreorder
        .set noat
        .globl KiAlphaGetPcr,KiAlphaPublishPcr,_KeGetCurrentThread
KiAlphaGetPcr:
        call_pal 0x32
        ret $31,($26),1
_KeGetCurrentThread:
        call_pal 0x32
        ldq $0,PCR_PRCB+PRCB_CURRENT($0)
        ret $31,($26),1
KiAlphaPublishPcr:
        mb
        call_pal 0x31
        ret $31,($26),1

        .globl KiAlphaReadIpl,KiAlphaSaveIpl,KiAlphaRestoreIpl
KiAlphaReadIpl:
        call_pal 0x36
        and $0,7,$0
        ret $31,($26),1
KiAlphaSaveIpl:
        lda $16,7($31)
        mb
        call_pal 0x35
        mb
        ret $31,($26),1
KiAlphaRestoreIpl:
        cmpule $16,7,$1
        beq $1,.Lalpha_bad_ipl
        mb
        call_pal 0x35
        mb
        mov $31,$0
        ret $31,($26),1
.Lalpha_bad_ipl:
        ldah $0,-16384($31)
        lda $0,13($0)
        ret $31,($26),1

        .globl KiAlphaReadHardwareCpu,KiAlphaInterruptControlFailure
KiAlphaReadHardwareCpu:
        call_pal 0x3c
        ret $31,($26),1
KiAlphaInterruptControlFailure:
        mov $26,$17
        lda $16,0x1111($31)
        lda $27,KiAlphaDebugHalt
        jsr $26,($27),0
.Lictl_halt:
        call_pal 0
        br $31,.Lictl_halt
