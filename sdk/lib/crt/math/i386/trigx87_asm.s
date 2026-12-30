/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 hardware evaluation of sin, cos and tan for the 32-bit CRT
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Measured on Windows 11 WoW64 (trigx87probe x276): the 32-bit ucrtbase
 * evaluates sin, cos and tan through the x87 hardware instructions, and
 * the results are bit-identical to raw fsin/fcos/fptan output rounded to
 * double precision. Inputs outside the hardware reduction range are first
 * reduced with fprem1 against pi scaled by 2^62; because that modulus is
 * 2^61 times the 2*pi period and its half-range stays below 2^63, the
 * second hardware evaluation reproduces the oracle CRT bit-for-bit.
 * These entry points wrap that hardware sequence; the dispatch range check
 * stays in libm_crt.c. The double result returns in st(0) per the i386
 * calling convention, as the CRT entry points do.
 */

#include <asm.inc>

PUBLIC _x87_hw_sin
PUBLIC _x87_hw_cos
PUBLIC _x87_hw_tan
PUBLIC _x87_rc_nearest

/* pi * 2^62 in the oracle CRT's x87 double-extended encoding:
   exponent 0x403e, significand c90fdaa22168c235. */
.const
ASSUME cs:nothing
x87_pi_times_2p62:
    .byte HEX(35), HEX(c2), HEX(68), HEX(21), HEX(a2), HEX(da), HEX(0f), HEX(c9), HEX(3e), HEX(40)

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
    fnstsw  word ptr [ebp-8]
    movzx   eax, word ptr [ebp-8]
    test    eax, HEX(0400)      /* C2: input outside the hardware reduction range */
    je      _x87_hw_sin_reduced
    fld     tbyte ptr [x87_pi_times_2p62]
    fxch    st(1)
_x87_hw_sin_fprem:
    fprem1
    fnstsw  word ptr [ebp-8]
    movzx   eax, word ptr [ebp-8]
    test    eax, HEX(0400)      /* repeat while the partial remainder is incomplete */
    jne     _x87_hw_sin_fprem
    fstp    st(1)               /* discard the modulus, keep the remainder */
    fsin
_x87_hw_sin_reduced:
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
    fnstsw  word ptr [ebp-8]
    movzx   eax, word ptr [ebp-8]
    test    eax, HEX(0400)      /* C2: input outside the hardware reduction range */
    je      _x87_hw_cos_reduced
    fld     tbyte ptr [x87_pi_times_2p62]
    fxch    st(1)
_x87_hw_cos_fprem:
    fprem1
    fnstsw  word ptr [ebp-8]
    movzx   eax, word ptr [ebp-8]
    test    eax, HEX(0400)      /* repeat while the partial remainder is incomplete */
    jne     _x87_hw_cos_fprem
    fstp    st(1)               /* discard the modulus, keep the remainder */
    fcos
_x87_hw_cos_reduced:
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
    fnstsw  word ptr [ebp-8]
    movzx   eax, word ptr [ebp-8]
    test    eax, HEX(0400)      /* C2: input outside the hardware reduction range */
    je      _x87_hw_tan_reduced
    fld     tbyte ptr [x87_pi_times_2p62]
    fxch    st(1)
_x87_hw_tan_fprem:
    fprem1
    fnstsw  word ptr [ebp-8]
    movzx   eax, word ptr [ebp-8]
    test    eax, HEX(0400)      /* repeat while the partial remainder is incomplete */
    jne     _x87_hw_tan_fprem
    fstp    st(1)               /* discard the modulus, keep the remainder */
    fptan
_x87_hw_tan_reduced:
    fstp    st(0)               /* discard the 1.0 pushed by fptan */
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


END
