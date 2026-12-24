/*
 * PROJECT:     LiberNT Direct3D 9 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The instruction sequence programs search d3d9.dll for to find the function table of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

EXTERN __ZTV8D9Device:PROC

.code

PUBLIC _D9DeviceTableSequence
_D9DeviceTableSequence:
    /* mov dword ptr [esi], table; mov [esi + offset], eax; mov [esi + offset], eax */
    .byte HEX(C7), HEX(06)
    .long __ZTV8D9Device + 8
    .byte HEX(89), HEX(86)
    .long HEX(3000)
    .byte HEX(89), HEX(86)
    .long HEX(3004)
    ret

END
