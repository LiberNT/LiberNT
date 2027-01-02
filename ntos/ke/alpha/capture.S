/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Capture the caller register bank for the native eager-FP kernel profile
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ksalpha.h>
        .text
        .set noreorder
        .set noat
        .globl RtlCaptureContext
RtlCaptureContext:
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
        stq $\n,CX_R+8*\n($16)
        .endr
        stq $31,CX_R+248($16)
        stq $26,CX_PC($16)
        trapb
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
        stt $f\n,CX_F+8*\n($16)
        .endr
        stq $31,CX_F+248($16)
        mf_fpcr $f0
        stt $f0,CX_FPCR($16)
        ldt $f0,CX_F($16)
        stq $31,CX_SOFT($16)
        stq $31,CX_FILL($16)
        stq $31,CX_FILL+8($16)
        call_pal 0x36
        stl $0,CX_PS($16)
        ldah $0,2($31)
        lda $0,7($0)
        stl $0,CX_FLAGS($16)
        ret $31,($26),1
