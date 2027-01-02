/* SPDX-License-Identifier: GPL-3.0-only */
#include <ksalpha.h>
#include <ke/alpha/seh-format.h>
        .text
        .set noreorder
        .set noat
        .globl KiAlphaInstallExceptionEntries
KiAlphaInstallExceptionEntries:
        call_pal 0x37
        lda $16,KiAlphaArithmeticEntry
        lda $17,1($31)
        call_pal 0x34
        lda $16,KiAlphaMemoryEntry
        lda $17,2($31)
        call_pal 0x34
        lda $16,KiAlphaInstructionEntry
        lda $17,3($31)
        call_pal 0x34
        lda $16,KiAlphaUnalignedEntry
        lda $17,4($31)
        call_pal 0x34
        ret $31,($26),1

        .macro ENTRY name,kind
        .globl \name
\name:
        lda $30,-TF_BYTES($30)
        stq $0,CX_R($30)
        lda $0,\kind
        stl $0,TF_KIND($30)
        br alpha_save_frame
        .endm
        ENTRY KiAlphaInterruptEntry,0
        ENTRY KiAlphaArithmeticEntry,1
        ENTRY KiAlphaMemoryEntry,2
        ENTRY KiAlphaInstructionEntry,3
        ENTRY KiAlphaUnalignedEntry,4
        ENTRY KiAlphaSyscallEntry,5
alpha_save_frame:
        .irp n,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28
        stq $\n,CX_R+8*\n($30)
        .endr
        stq $31,CX_R+248($30)
        stq $16,TF_ARGS($30)
        stq $17,TF_ARGS+8($30)
        stq $18,TF_ARGS+16($30)
        ldl $1,TF_KIND($30)
        cmpeq $1,5,$1
        beq $1,.Lalpha_pal_frame_ready
        /* Syscall a0-a2 are an OS save obligation. Poison first so QEMU's
         * extra PAL saves cannot hide an omitted operation. */
        lda $1,0x5a7a
        stq $1,TF_BYTES+24($30)
        stq $1,TF_BYTES+32($30)
        stq $1,TF_BYTES+40($30)
        .ifndef OMIT_ALPHA_SYSCALL_SAVE
        ldq $1,TF_ARGS($30)
        stq $1,TF_BYTES+24($30)
        ldq $1,TF_ARGS+8($30)
        stq $1,TF_BYTES+32($30)
        ldq $1,TF_ARGS+16($30)
        stq $1,TF_BYTES+40($30)
        .endif
.Lalpha_pal_frame_ready:      .irp n,0,8,16,24,32,40
        ldq $1,TF_BYTES+\n($30)
        stq $1,TF_PAL+\n($30)
        .endr
        ldq $1,TF_BYTES($30)
        stl $1,CX_PS($30)
        ldq $1,TF_BYTES+8($30)
        stq $1,CX_PC($30)
        ldq $1,TF_BYTES+16($30)
        stq $1,CX_R+232($30)
        .irp n,0,1,2
        ldq $1,TF_BYTES+24+8*\n($30)
        stq $1,CX_R+128+8*\n($30)
        .endr
        call_pal 0x3a
        stq $0,TF_USP($30)
        ldq $1,TF_PAL($30)
        and $1,8,$1
        bne $1,.Lalpha_stack_ready
        lda $0,TF_BYTES+48($30)
.Lalpha_stack_ready:      stq $0,CX_R+240($30)
        call_pal 0x9e
        stq $0,TF_UNIQUE($30)
        lda $16,1
        call_pal 0x2b                  /* Eager-FP profile, all registers saved. */
        trapb
        .irp n,0,1,2,3,4,5,6,7,8,9,10,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
        stt $f\n,CX_F+8*\n($30)
        .endr
        stq $31,CX_F+88($30)
        .ifndef OMIT_ALPHA_FP11_SAVE
        stt $f11,CX_F+88($30)
        .endif
        stq $31,CX_F+248($30)
        mf_fpcr $f0
        stt $f0,CX_FPCR($30)
        ldt $f0,CX_F($30)
        stq $31,CX_SOFT($30)
        stq $31,CX_FILL($30)
        stq $31,CX_FILL+8($30)
        stq $31,TF_PREV($30)
        stl $31,TF_FLAGS($30)
        lda $1,1
        stq $1,TF_FEN($30)
        ldah $1,2
        lda $1,7($1)
        stl $1,CX_FLAGS($30)
        mov $30,$16
        lda $27,KiAlphaTrapHandler
        jsr $26,($27),KiAlphaTrapHandler
        ldgp $29,0($26)
        beq $0,alpha_trap_failed
        br alpha_restore_frame

        .globl KiAlphaReturnFromTrap
KiAlphaReturnFromTrap:
        mov $16,$30
alpha_restore_frame:
        ldq $1,TF_PAL($30)
        and $1,8,$1
        ldq $16,TF_USP($30)
        beq $1,.Lalpha_user_sp_ready
        ldq $16,CX_R+240($30)
.Lalpha_user_sp_ready:      call_pal 0x38
        ldq $16,TF_UNIQUE($30)
        call_pal 0x9f
        ldq $1,TF_PAL($30)
        and $1,8,$1
        lda $2,TF_BYTES($30)
        bne $1,.Lalpha_return_stack_ready
        ldq $2,CX_R+240($30)
        lda $2,-48($2)
.Lalpha_return_stack_ready:
        stq $2,TF_USP($30)
        ldl $1,CX_PS($30)
        stq $1,0($2)
        ldq $1,CX_PC($30)
        stq $1,8($2)
        ldq $1,CX_R+232($30)
        stq $1,16($2)
        .irp n,0,1,2
        ldq $1,CX_R+128+8*\n($30)
        stq $1,24+8*\n($2)
        .endr
        ldt $f0,CX_FPCR($30)
        mt_fpcr $f0
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
        ldt $f\n,CX_F+8*\n($30)
        .endr
        trapb
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28
        ldq $\n,CX_R+8*\n($30)
        .endr
        ldq $30,TF_USP($30)
        call_pal 0x3f
        .globl KiAlphaTrapFailure,KiAlphaTrapFailureHalt
KiAlphaTrapFailure:
alpha_trap_failed:
        mov $26,$17
        lda $16,7($31)
        call_pal 0x35
        mb
        lda $16,0x7777($31)
        lda $27,KiAlphaDebugHalt
        jsr $26,($27),0
KiAlphaTrapFailureHalt:
        call_pal 0
        br $31,KiAlphaTrapFailureHalt
        .globl KiAlphaRaiseStatus,KiAlphaRaiseStatusTrap
KiAlphaRaiseStatus:
        addl $16,0,$16
KiAlphaRaiseStatusTrap:
        call_pal 0xaa
        br $31,KiAlphaRaiseStatusTrap
.Lalpha_raise_status_trap_end:
#ifdef __ELF__
        .section .note.GNU-stack,"",@progbits
#else
        .section .pdata,"dr"
        .align 3
        .quad KiAlphaRaiseStatus,.Lalpha_raise_status_trap_end,0,0,KiAlphaRaiseStatus
        .section .aunwind,"dr"
        .align 3
        .quad ALPHA_UNWIND_MAGIC,KiAlphaRaiseStatus,0,0,0,30
#endif
