/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <ksalpha.h>
#include "switch-budget.h"
        .ifndef SWITCH_CONTROL
        .equ SWITCH_CONTROL,0
        .endif
        .text
        .set noreorder
        .set noat
        .globl KiAlphaSwapKernelStack
KiAlphaSwapKernelStack:
        lda $30,-SW_BYTES($30)
        .irp n,9,10,11,12,13,14,15
        .if SWITCH_CONTROL != 1 || \n != 12
        stq $\n,SW_S+8*(\n-9)($30)
        .else
        stq $31,SW_S+8*(\n-9)($30)
        .endif
        .endr
        mov $16,$9
        stq $26,SW_RA($30)
        stq $29,SW_GP($30)
        .irp n,2,3,4,5,6,7,8,9
        .if SWITCH_CONTROL != 2 || \n != 7
        stt $f\n,SW_F+8*(\n-2)($30)
        .else
        stq $31,SW_F+8*(\n-2)($30)
        .endif
        .endr
        mf_fpcr $f0
        .if SWITCH_CONTROL != 3
        stt $f0,SW_FPCR($30)
        .else
        stq $31,SW_FPCR($30)
        .endif
        call_pal 0x9e
        .if SWITCH_CONTROL != 4
        stq $0,SW_UNIQUE($30)
        .else
        stq $31,SW_UNIQUE($30)
        .endif
        call_pal 0x3a
        .if SWITCH_CONTROL != 5
        stq $0,SW_USP($30)
        .else
        stq $31,SW_USP($30)
        .endif
        stq $30,THREAD_KERNEL_STACK($16)
        mb
        stq $17,PCR_PRCB+PRCB_CURRENT($18)
        ldq $30,THREAD_KERNEL_STACK($17)
        ldq $1,THREAD_STACK_LIMIT($17)
        lda $1,ALPHA_SWITCH_COMPLETION_RESERVE($1)
        cmpult $30,$1,$1
        bne $1,.Lswitch_stack_failure
        mb
        ldq $16,SW_UNIQUE($30)
        call_pal 0x9f
        ldq $16,SW_USP($30)
        call_pal 0x38
        br $29,.Lswitch_gp
.Lswitch_gp:
        ldgp $29,0($29)
        mov $9,$16
        lda $30,-48($30)
        lda $27,KiAlphaPsehCompleteSwitch
        jsr $26,($27),KiAlphaPsehCompleteSwitch
        lda $30,48($30)
        ldt $f0,SW_FPCR($30)
        mt_fpcr $f0
        .irp n,2,3,4,5,6,7,8,9
        ldt $f\n,SW_F+8*(\n-2)($30)
        .endr
        .irp n,9,10,11,12,13,14,15
        ldq $\n,SW_S+8*(\n-9)($30)
        .endr
        ldq $26,SW_RA($30)
        .if SWITCH_CONTROL != 6
        ldq $29,SW_GP($30)
        .endif
        lda $30,SW_BYTES($30)
        mov $31,$0
        ret $31,($26),1
        .globl KiAlphaSwitchStackFailure
KiAlphaSwitchStackFailure:
.Lswitch_stack_failure:
        call_pal 0
        br $31,.Lswitch_stack_failure
#ifdef __ELF__
        .section .note.GNU-stack,"",@progbits
#endif
