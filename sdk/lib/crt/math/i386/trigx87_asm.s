/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 hardware evaluation of sin, cos and tan for the 32-bit CRT
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Measured on Windows 11 WoW64 (trigx87probe x276): the 32-bit ucrtbase
 * evaluates sin, cos and tan through the x87 hardware instructions, and
 * the results are bit-identical to raw fsin/fcos/fptan output rounded to
 * double precision. These entry points wrap exactly those instructions;
 * the dispatch range check stays in libm_crt.c. The double result returns
 * in st(0) per the i386 calling convention, as the CRT entry points do.
 */

#include <asm.inc>

PUBLIC _x87_hw_sin
PUBLIC _x87_hw_cos
PUBLIC _x87_hw_tan
PUBLIC _x87_rc_nearest
PUBLIC _x87_raise_invalid
PUBLIC _x87_raise_inexact

/* FUNCTIONS ***************************************************************/

.code

_x87_hw_sin:
    push    ebp
    mov     ebp, esp
    sub     esp, 16
    fnstcw  word ptr [ebp-4]    /* caller control word */
    movzx   eax, word ptr [ebp-4]
    and     eax, HEX(f3ff)      /* clear RC bits 10-11: round-to-nearest */
    mov     word ptr [ebp-8], ax
    fldcw   word ptr [ebp-8]
    fld     qword ptr [ebp+8]
    fsin
    fstp    qword ptr [ebp-16]  /* convert to double while RC=nearest */
    fldcw   word ptr [ebp-4]    /* restore caller control word */
    fld     qword ptr [ebp-16]  /* exact double: the return store is exact in any mode */
    mov     esp, ebp
    pop     ebp
    ret


_x87_hw_cos:
    push    ebp
    mov     ebp, esp
    sub     esp, 16
    fnstcw  word ptr [ebp-4]    /* caller control word */
    movzx   eax, word ptr [ebp-4]
    and     eax, HEX(f3ff)      /* clear RC bits 10-11: round-to-nearest */
    mov     word ptr [ebp-8], ax
    fldcw   word ptr [ebp-8]
    fld     qword ptr [ebp+8]
    fcos
    fstp    qword ptr [ebp-16]  /* convert to double while RC=nearest */
    fldcw   word ptr [ebp-4]    /* restore caller control word */
    fld     qword ptr [ebp-16]  /* exact double: the return store is exact in any mode */
    mov     esp, ebp
    pop     ebp
    ret


_x87_hw_tan:
    push    ebp
    mov     ebp, esp
    sub     esp, 16
    fnstcw  word ptr [ebp-4]    /* caller control word */
    movzx   eax, word ptr [ebp-4]
    and     eax, HEX(f3ff)      /* clear RC bits 10-11: round-to-nearest */
    mov     word ptr [ebp-8], ax
    fldcw   word ptr [ebp-8]
    fld     qword ptr [ebp+8]
    fptan
    fstp    st(0)
    fstp    qword ptr [ebp-16]  /* convert to double while RC=nearest */
    fldcw   word ptr [ebp-4]    /* restore caller control word */
    fld     qword ptr [ebp-16]  /* exact double: the return store is exact in any mode */
    mov     esp, ebp
    pop     ebp
    ret

_x87_rc_nearest:
    push    ebp
    mov     ebp, esp
    sub     esp, 4
    fnstcw  word ptr [ebp-4]
    movzx   eax, word ptr [ebp-4]
    and     eax, HEX(0c00)      /* RC bits: zero selects round-to-nearest */
    xor     ecx, ecx
    test    eax, eax
    sete    cl
    mov     eax, ecx
    mov     esp, ebp
    pop     ebp
    ret


_x87_raise_invalid:
    fldz
    fldz
    fdiv    st, st(1)         /* zero divided by zero raises invalid */
    fstp    st(0)
    fstp    st(0)
    ret


_x87_raise_inexact:
    fldpi
    fld1
    fadd    st, st(1)         /* pi + 1 is inexact in every x87 precision */
    fstp    st(0)
    fstp    st(0)
    ret


END
