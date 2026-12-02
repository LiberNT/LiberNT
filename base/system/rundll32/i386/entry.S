/*
 * PROJECT:     LiberNT rundll32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call a DLL entry point whatever stack cleanup it does
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <asm.inc>

.code

PUBLIC _RunDll32CallEntryPoint@20
FUNC _RunDll32CallEntryPoint@20
    push ebp
    mov ebp, esp
    push dword ptr [ebp + 24]
    push dword ptr [ebp + 20]
    push dword ptr [ebp + 16]
    push dword ptr [ebp + 12]
    call dword ptr [ebp + 8]
    mov esp, ebp
    pop ebp
    ret 20
ENDFUNC

END
