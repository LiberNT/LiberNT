/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the x87 status word and MXCSR for the trig assertions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

.code
PUBLIC _x87_status_word
_x87_status_word:
    fnstsw  ax
    movzx   eax, ax
    ret

PUBLIC _mxcsr_bits
_mxcsr_bits:
    push    ebp
    mov     ebp, esp
    sub     esp, 4
    stmxcsr [ebp-4]
    mov     eax, [ebp-4]
    mov     esp, ebp
    pop     ebp
    ret

END
