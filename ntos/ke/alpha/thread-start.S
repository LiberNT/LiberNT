/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <ksalpha.h>
        .text
        .set noreorder
        .set noat
        .globl KiAlphaEnterInitialThread,KiAlphaThreadStart
KiAlphaEnterInitialThread:
        mov $16,$30
        .irp n,9,10,11,12,13,14,15
        ldq $\n,SW_S+8*(\n-9)($30)
        .endr
        ldq $26,SW_RA($30)
        ldq $29,SW_GP($30)
        ldt $f0,SW_FPCR($30)
        mt_fpcr $f0
        .irp n,2,3,4,5,6,7,8,9
        ldt $f\n,SW_F+8*(\n-2)($30)
        .endr
        lda $30,SW_BYTES($30)
        ret $31,($26),1
KiAlphaThreadStart:
        ldq $18,START_RETURN($30)
        bne $18,.Lalpha_user_thread_start
        ldq $27,START_SYSTEM($30)
        ldq $16,START_ROUTINE($30)
        .ifndef OBJECTS_OMIT_START_CONTEXT
        ldq $17,START_CONTEXT($30)
        .else
        mov $31,$17
        .endif
        lda $30,START_BYTES-48($30)
        jsr $26,($27),0
        br $31,.Lalpha_thread_return_gp
.Lalpha_user_thread_start:
        mov $18,$27
        ldq $16,START_ROUTINE($30)
        ldq $17,START_CONTEXT($30)
        ldq $18,START_SYSTEM($30)
        lda $30,START_BYTES-48($30)
        jsr $26,($27),0
.Lalpha_thread_return_gp:
        br $29,.Lalpha_thread_return_ldgp
.Lalpha_thread_return_ldgp:
        ldgp $29,0($29)
        lda $27,KiAlphaInitialStackFailure
        jsr $26,($27),KiAlphaInitialStackFailure
        call_pal 0
#ifdef __ELF__
        .section .note.GNU-stack,"",@progbits
#endif
