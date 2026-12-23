/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call fabs with the exact input representation
 * COPYRIGHT:   Copyright 2026 Vivyy <21315274+enginelesscc@users.noreply.github.com>
 */

#include <asm.inc>

.code
PUBLIC _CallFabsBits
_CallFabsBits:
    // Copy both words to the cdecl argument without quieting a signaling NaN in x87.
    mov eax, [esp + 4]
    push dword ptr [esp + 12]
    push dword ptr [esp + 12]
    call eax
    fstp qword ptr [esp]
    pop eax
    pop edx
    ret

END
