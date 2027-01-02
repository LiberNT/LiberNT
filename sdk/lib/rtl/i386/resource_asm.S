/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The x86 entry of LdrAccessResource
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

EXTERN _LdrpAccessResource@16:PROC

.code

/*
 * NTSTATUS NTAPI LdrAccessResource(PVOID, PIMAGE_RESOURCE_DATA_ENTRY, PVOID *, PULONG)
 *
 * Executable packers patch this function and need a frame pointer in it.
 */
PUBLIC _LdrAccessResource@16
FUNC _LdrAccessResource@16
    FPO 0, 4, 3, 0, 1, FRAME_FPO
    push ebp
    mov ebp, esp
    push dword ptr [ebp + 20]
    push dword ptr [ebp + 16]
    push dword ptr [ebp + 12]
    push dword ptr [ebp + 8]
    call _LdrpAccessResource@16
    leave
    ret 16
ENDFUNC

END
