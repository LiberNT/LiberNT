/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 status word access for the 32-bit CRT math library
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * The 32-bit _statusfp reports the x87 status word, matching the x87-based
 * 32-bit Windows ucrtbase, while the libm implementation family raises
 * floating-point exceptions through _set_statfp. The x87 status word is
 * not directly writable; the environment round trip below stores it with
 * fnstenv, ORs the requested exception bits into the stored status word
 * and loads the environment back with fldenv, which restores the control
 * word exactly as it was.
 */

#include <asm.inc>

PUBLIC _x87_or_status

/* FUNCTIONS ***************************************************************/
.code

/* void __cdecl x87_or_status(unsigned int Bits) — OR Bits into the x87
   status word exception bits (bits 0-5), leaving every other piece of
   the x87 environment untouched. */
_x87_or_status:
    push    ebp
    mov     ebp, esp
    sub     esp, 28                 // x87 environment frame (32-bit layout)
    fnstenv [esp]
    mov     eax, [ebp+8]
    or      word ptr [esp+4], ax    // status word at env+4
    fldenv  [esp]
    add     esp, 28
    pop     ebp
    ret

END
