/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 calling-convention helpers for the /QIfdiv apitest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

.code

/* cdecl wrapper: out, proc, input double pointer, 32-bit operand, cw. */
PUBLIC _call_adj_mem4cw
_call_adj_mem4cw:
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi
    sub esp, 40

    fninit
    mov ax, [ebp + 24]
    mov [esp + 34], ax
    fldcw [esp + 34]
    fnclex
    mov esi, [ebp + 12]
    mov edi, [ebp + 8]
    mov edx, [ebp + 16]
    fld qword ptr [edx]
    mov ebx, esp
    push dword ptr [ebp + 20]
    call esi
    mov ecx, esp
    sub ecx, ebx
    mov esp, ebx
    mov [edi + 8], ecx

    fnstenv [esp]
    mov dx, [esp]
    mov [edi + 12], dx
    mov dx, [esp + 4]
    mov [edi + 14], dx
    mov dx, [esp + 8]
    mov [edi + 16], dx
    mov dx, [esp + 18]
    mov [edi + 18], dx
    fstp qword ptr [edi]

    add esp, 40
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

/* cdecl wrapper: out, proc, input double pointer, 64-bit operand, cw. */
PUBLIC _call_adj_mem8cw
_call_adj_mem8cw:
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi
    sub esp, 40

    fninit
    mov ax, [ebp + 28]
    mov [esp + 34], ax
    fldcw [esp + 34]
    fnclex
    mov esi, [ebp + 12]
    mov edi, [ebp + 8]
    mov edx, [ebp + 16]
    fld qword ptr [edx]
    mov ebx, esp
    push dword ptr [ebp + 24]
    push dword ptr [ebp + 20]
    call esi
    mov ecx, esp
    sub ecx, ebx
    mov esp, ebx
    mov [edi + 8], ecx

    fnstenv [esp]
    mov dx, [esp]
    mov [edi + 12], dx
    mov dx, [esp + 4]
    mov [edi + 14], dx
    mov dx, [esp + 8]
    mov [edi + 16], dx
    mov dx, [esp + 18]
    mov [edi + 18], dx
    fstp qword ptr [edi]

    add esp, 40
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

/* cdecl wrapper: out, proc, input array, input count, cw, selector.
   Array values are loaded in order, so the final array value is st(0). */
PUBLIC _call_adj_regncw
_call_adj_regncw:
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi
    sub esp, 40

    fninit
    mov ax, [ebp + 24]
    mov [esp + 34], ax
    fldcw [esp + 34]
    fnclex
    mov esi, [ebp + 12]
    mov edi, [ebp + 8]
    mov edx, [ebp + 16]
    mov ecx, [ebp + 20]
load_input:
    test ecx, ecx
    jz inputs_done
    fld qword ptr [edx]
    add edx, 8
    dec ecx
    jmp load_input
inputs_done:
    mov ebx, esp
    mov eax, [ebp + 28]
    call esi
    mov ecx, esp
    sub ecx, ebx
    mov esp, ebx
    mov [edi + 32], ecx

    fnstenv [esp]
    mov dx, [esp]
    mov [edi + 36], dx
    mov dx, [esp + 4]
    mov [edi + 38], dx
    mov dx, [esp + 8]
    mov [edi + 40], dx
    mov dx, [esp + 18]
    mov [edi + 42], dx
    fstp qword ptr [edi]
    fstp qword ptr [edi + 8]
    fstp qword ptr [edi + 16]
    fstp qword ptr [edi + 24]
    fstp qword ptr [edi + 48]
    fstp qword ptr [edi + 56]
    fstp qword ptr [edi + 64]
    fstp qword ptr [edi + 72]

    add esp, 40
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

END
