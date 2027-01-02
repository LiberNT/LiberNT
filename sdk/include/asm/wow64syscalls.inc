/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode system call stubs of the 32-bit half of WoW64
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

SyscallId = 0

/* The WoW64 layer writes the address of the 32-to-64-bit transition here when it maps the image */
.data
PUBLIC _Wow64Transition
#ifdef _USE_ML
_Wow64Transition DWORD 0
#else
_Wow64Transition:
    .long 0
#endif

.code
Wow64SystemServiceCall:
    jmp dword ptr [_Wow64Transition]

MACRO(W64_STUBCODE, Id, StackBytes)
    FPO 0, 0, 0, 0, 0, FRAME_FPO
    mov eax, Id
    mov edx, offset Wow64SystemServiceCall
    call edx
    ret StackBytes
ENDM

#ifdef _USE_ML
MACRO(W64_LABEL, Name, StackBytes)
    PUBLIC _&Name&@&StackBytes
    _&Name&@&StackBytes:
ENDM
MACRO(W64_START, Name, StackBytes)
    PUBLIC _&Name&@&StackBytes
    .PROC _&Name&@&StackBytes
ENDM
MACRO(STUB_U, Name, ArgCount)
    W64_LABEL Zw&Name, %ArgCount * 4
    W64_START Nt&Name, %ArgCount * 4
    W64_STUBCODE SyscallId, %ArgCount * 4
    .ENDP
    SyscallId = SyscallId + 1
ENDM
#else
MACRO(W64_LABEL, Name, StackBytes)
    PUBLIC _\Name\()@\StackBytes
    _\Name\()@\StackBytes:
ENDM
MACRO(W64_START, Name, StackBytes)
    PUBLIC _\Name\()@\StackBytes
    .PROC _\Name\()@\StackBytes
ENDM
MACRO(STUB_U, Name, ArgCount)
    W64_LABEL Zw\Name, %ArgCount * 4
    W64_START Nt\Name, %ArgCount * 4
    W64_STUBCODE SyscallId, %ArgCount * 4
    .ENDP
    SyscallId = SyscallId + 1
ENDM
#endif
