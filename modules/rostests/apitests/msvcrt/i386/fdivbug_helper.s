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
    sub esp, 144

    fnsave [esp]
    mov ax, [ebp + 24]
    mov [esp + 140], ax
    fldcw [esp + 140]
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

    fnstenv [esp + 112]
    mov dx, [esp + 112]
    mov [edi + 12], dx
    mov dx, [esp + 116]
    mov [edi + 14], dx
    mov dx, [esp + 120]
    mov [edi + 16], dx
    mov dx, [esp + 130]
    mov [edi + 18], dx
    fstp qword ptr [edi]
    frstor [esp]

    add esp, 144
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
    sub esp, 144

    fnsave [esp]
    mov ax, [ebp + 28]
    mov [esp + 140], ax
    fldcw [esp + 140]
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

    fnstenv [esp + 112]
    mov dx, [esp + 112]
    mov [edi + 12], dx
    mov dx, [esp + 116]
    mov [edi + 14], dx
    mov dx, [esp + 120]
    mov [edi + 16], dx
    mov dx, [esp + 130]
    mov [edi + 18], dx
    fstp qword ptr [edi]
    frstor [esp]

    add esp, 144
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
    sub esp, 160

    fnsave [esp]
    mov ax, [ebp + 24]
    mov [esp + 148], ax
    fldcw [esp + 148]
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
    mov eax, [ebp + 20]
    mov ecx, [ebp + 28]
    and ecx, 7
    cmp ecx, 5
    je pop_result
    cmp ecx, 7
    jne store_output_count
pop_result:
    test eax, eax
    jz store_output_count
    dec eax
store_output_count:
    mov [esp + 152], eax
    mov ebx, esp
    mov eax, [ebp + 28]
    call esi
    mov ecx, esp
    sub ecx, ebx
    mov esp, ebx
    mov [edi + 32], ecx

    fnstenv [esp + 112]
    mov dx, [esp + 112]
    mov [edi + 36], dx
    mov dx, [esp + 116]
    mov [edi + 38], dx
    mov dx, [esp + 120]
    mov [edi + 40], dx
    mov dx, [esp + 130]
    mov [edi + 42], dx

    mov ecx, [esp + 152]
    test ecx, ecx
    jz outputs_done
    fstp qword ptr [edi]
    dec ecx
    jz outputs_done
    fstp qword ptr [edi + 8]
    dec ecx
    jz outputs_done
    fstp qword ptr [edi + 16]
    dec ecx
    jz outputs_done
    fstp qword ptr [edi + 24]
    dec ecx
    jz outputs_done
    fstp qword ptr [edi + 48]
    dec ecx
    jz outputs_done
    fstp qword ptr [edi + 56]
    dec ecx
    jz outputs_done
    fstp qword ptr [edi + 64]
    dec ecx
    jz outputs_done
    fstp qword ptr [edi + 72]
outputs_done:
    frstor [esp]
    add esp, 160
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

/* cdecl: control word, input double pointer. */
PUBLIC _seed_x87_probe
_seed_x87_probe:
    fninit
    fldcw [esp + 4]
    mov edx, [esp + 8]
    fld qword ptr [edx]
    ret

/* cdecl: 108-byte x87 save buffer pointer. */
PUBLIC _save_x87_probe
_save_x87_probe:
    mov edx, [esp + 4]
    fnsave [edx]
    ret

/* cdecl: 108-byte x87 save buffer pointer. */
PUBLIC _restore_x87_probe
_restore_x87_probe:
    mov edx, [esp + 4]
    frstor [edx]
    ret

/* cdecl: probe state output pointer. */
PUBLIC _probe_x87_state
_probe_x87_state:
    push edi
    sub esp, 32
    mov edi, [esp + 40]
    fnstenv [esp]
    mov ax, [esp]
    mov [edi], ax
    mov ax, [esp + 4]
    mov [edi + 2], ax
    mov ax, [esp + 8]
    mov [edi + 4], ax
    mov ax, [esp + 18]
    mov [edi + 6], ax
    fst qword ptr [edi + 8]
    fldcw [esp]
    add esp, 32
    pop edi
    ret

END
