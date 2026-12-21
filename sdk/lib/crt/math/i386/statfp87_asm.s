/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 status word access for the 32-bit CRT math library
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <asm.inc>

PUBLIC _x87_or_status

/* FUNCTIONS ***************************************************************/
.code

_x87_or_status:
    push    ebp
    mov     ebp, esp
    sub     esp, 28
    fnstenv [esp]
    mov     eax, [ebp+8]
    or      word ptr [esp+4], ax
    fldenv  [esp]
    add     esp, 28
    pop     ebp
    ret

END
