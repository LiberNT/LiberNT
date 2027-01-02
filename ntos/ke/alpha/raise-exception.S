#include <ksalpha.h>
#include "seh-format.h"
        .text
        .set noreorder
        .set noat
        .globl ExRaiseException,RtlRaiseException,KiAlphaRaiseExceptionTrap,KiAlphaRestoreContext

ExRaiseException:
RtlRaiseException:
KiAlphaRaiseExceptionTrap:
        call_pal 0xaa
        ret $31,($26),1
.Lalpha_raise_exception_end:

KiAlphaRestoreContext:
        ldt $f0,CX_FPCR($16)
        mt_fpcr $f0
        trapb
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
        ldt $f\n,CX_F+8*\n($16)
        .endr
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,17,18,19,20,21,22,23,24,25,26,28,29,30
        ldq $\n,CX_R+8*\n($16)
        .endr
        ldq $27,CX_PC($16)
        ldq $16,CX_R+128($16)
        jmp $31,($27),0
.Lalpha_restore_context_end:

        .section .pdata,"dr"
        .align 3
        .quad ExRaiseException,.Lalpha_raise_exception_end,0,0,ExRaiseException
        .quad KiAlphaRestoreContext,.Lalpha_restore_context_end,0,0,KiAlphaRestoreContext

        .section .aunwind,"dr"
        .align 3
        .quad ALPHA_UNWIND_MAGIC,ExRaiseException,0,0,0,30
        .quad ALPHA_UNWIND_MAGIC,KiAlphaRestoreContext,0,0,0,30

#ifdef __ELF__
        .section .note.GNU-stack,"",@progbits
#endif
