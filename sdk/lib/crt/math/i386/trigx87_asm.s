/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     x87 hardware evaluation of sin, cos and tan for the 32-bit CRT
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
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

/* FUNCTIONS ***************************************************************/

.code

_x87_hw_sin:
    push    ebp
    mov     ebp, esp
    fld     qword ptr [ebp+8]
    fsin
    pop     ebp
    ret

_x87_hw_cos:
    push    ebp
    mov     ebp, esp
    fld     qword ptr [ebp+8]
    fcos
    pop     ebp
    ret

_x87_hw_tan:
    push    ebp
    mov     ebp, esp
    fld     qword ptr [ebp+8]
    fptan                       /* pushes tan(x), then 1.0 on top */
    fstp    st(0)               /* drop the 1.0, leaving tan(x) in st(0) */
    pop     ebp
    ret

END
