/* SPDX-License-Identifier: GPL-3.0-only */
#include <ksalpha.h>
        .text
        .set noat
        .set noreorder
        .globl KiAlphaSaveFloatingState,KiAlphaRestoreFloatingState
KiAlphaSaveFloatingState:
        trapb
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
        stt $f\n,CX_F+8*\n($16)
        .endr
        stq $31,CX_F+248($16)
        mf_fpcr $f0
        stt $f0,CX_FPCR($16)
        ldt $f0,CX_F($16)
        ret $31,($26),1
/* Changes all FP registers intentionally. Call from integer-only kernel
 * state-management code, not ordinary code expecting ABI FP preservation. */
KiAlphaRestoreFloatingState:
        mov $16,$2
        lda $16,1
        call_pal 0x2b
        ldt $f0,CX_FPCR($2)
        mt_fpcr $f0
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
        ldt $f\n,CX_F+8*\n($2)
        .endr
        trapb
        ret $31,($26),1
#ifdef __ELF__
        .section .note.GNU-stack,"",@progbits
#endif
