/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha64 raw register save and restore primitives
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <reactos/alpha/jump.h>
        .text
        .set noreorder
        .set noat
        .globl _setjmp,__longjmp_noframe
        .weak longjmp
        .weak __intrinsic_setjmp
        .weak __intrinsic_setjmpex
_setjmp:
__intrinsic_setjmp:
__intrinsic_setjmpex:
        stq $31,0($16)
        stq $31,8($16)
        stq $31,16($16)
        stq $31,24($16)
        .irp n,2,3,4,5,6,7,8,9
        stt $f\n,ALPHA_JUMP_F2+8*(\n-2)($16)
        .endr
        .irp n,9,10,11,12,13,14,15
        stq $\n,ALPHA_JUMP_S0+8*(\n-9)($16)
        .endr
        stq $30,ALPHA_JUMP_SP($16)
        stq $26,ALPHA_JUMP_PC($16)
        mov $31,$0
        ret $31,($26),1
.Lalpha_setjmp_end:
longjmp:
__longjmp_noframe:
        mov $16,$1
        addl $17,0,$0
        bne $0,.Lalpha_jump_value
        lda $0,1
.Lalpha_jump_value:
        .irp n,2,3,4,5,6,7,8,9
        ldt $f\n,ALPHA_JUMP_F2+8*(\n-2)($1)
        .endr
        .irp n,9,10,11,12,13,14,15
        ldq $\n,ALPHA_JUMP_S0+8*(\n-9)($1)
        .endr
        ldq $26,ALPHA_JUMP_PC($1)
        ldq $30,ALPHA_JUMP_SP($1)
        ret $31,($26),1
.Lalpha_longjmp_end:
        .section .pdata,"dr"
        .align 3
        .quad _setjmp,.Lalpha_setjmp_end,0,0,_setjmp
        .quad __longjmp_noframe,.Lalpha_longjmp_end,0,0,__longjmp_noframe
        .section .aunwind,"dr"
        .align 3
        .quad 0x31574e5541505841,_setjmp,0,0,0,30
        .section .astate,"dr"
        .align 3
        .quad 0x3153435041505841,_setjmp,_setjmp,.Lalpha_setjmp_end
