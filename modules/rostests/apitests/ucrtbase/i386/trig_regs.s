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

PUBLIC _x87_clear_status
_x87_clear_status:
    fnclex
    ret

PUBLIC _trig_call_boundary
_trig_call_boundary:
    push    ebp
    mov     ebp, esp
    sub     esp, 20
    fnclex
    stmxcsr [ebp-4]
    and     dword ptr [ebp-4], HEX(ffffffc0)
    ldmxcsr [ebp-4]
    push    dword ptr [ebp+16]
    push    dword ptr [ebp+12]
    call    dword ptr [ebp+8]
    add     esp, 8
    fnstsw  ax
    movzx   eax, ax
    mov     [ebp-8], eax
    stmxcsr [ebp-4]
    fstp    qword ptr [ebp-16]
    mov     ecx, [ebp+20]
    mov     eax, [ebp-16]
    mov     [ecx], eax
    mov     eax, [ebp-12]
    mov     [ecx+4], eax
    mov     eax, [ebp-8]
    mov     [ecx+8], eax
    mov     eax, [ebp-4]
    mov     [ecx+12], eax
    mov     esp, ebp
    pop     ebp
    ret

PUBLIC _mxcsr_clear_status
_mxcsr_clear_status:
    push    ebp
    mov     ebp, esp
    sub     esp, 4
    stmxcsr [ebp-4]
    and     dword ptr [ebp-4], HEX(ffffffc0)
    ldmxcsr [ebp-4]
    mov     esp, ebp
    pop     ebp
    ret

END
