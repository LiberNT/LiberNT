/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call floating-point APIs with exact input representations
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <asm.inc>

.code
PUBLIC _CallFpclassBits
_CallFpclassBits:
    mov eax, [esp + 4]
    push dword ptr [esp + 12]
    push dword ptr [esp + 12]
    call eax
    add esp, 8
    ret

PUBLIC _CallChgsignBits
_CallChgsignBits:
    mov eax, [esp + 4]
    push dword ptr [esp + 12]
    push dword ptr [esp + 12]
    call eax
    fstp qword ptr [esp]
    pop eax
    pop edx
    ret

END
