/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run a loop or a system call with known values in the nonvolatile registers
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <asm.inc>

.code

/* VOID __cdecl RunWithRegisters(PRUN_STATE State) */
PUBLIC _RunWithRegisters
_RunWithRegisters:
    push ebx
    push ebp
    push esi
    push edi
    mov eax, [esp + 20]
    mov ebx, [eax + HEX(00)]
    mov ebp, [eax + HEX(04)]
    mov esi, [eax + HEX(08)]
    mov edi, [eax + HEX(0C)]

    cmp dword ptr [eax + HEX(28)], 0
    jne CallService

PUBLIC _LoopStart
_LoopStart:
    lock inc dword ptr [eax + HEX(20)]
    cmp dword ptr [eax + HEX(24)], 0
    je _LoopStart
PUBLIC _LoopEnd
_LoopEnd:
    jmp StoreRegisters

CallService:
    push 0
    push 0
    push dword ptr [eax + HEX(30)]
    push dword ptr [eax + HEX(2C)]
    call dword ptr [eax + HEX(28)]
    mov eax, [esp + 20]

StoreRegisters:
    mov [eax + HEX(10)], ebx
    mov [eax + HEX(14)], ebp
    mov [eax + HEX(18)], esi
    mov [eax + HEX(1C)], edi

    pop edi
    pop esi
    pop ebp
    pop ebx
    ret

END
