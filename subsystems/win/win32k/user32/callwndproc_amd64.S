/*
 * PROJECT:     LiberNT user32.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls a window procedure that may not preserve the nonvolatile registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ksamd64.inc>

.code64

/*
 * LRESULT
 * CALL_EXTERN_WNDPROC(
 *     WNDPROC WndProc<rcx>,
 *     HWND hWnd<rdx>,
 *     UINT Msg<r8d>,
 *     WPARAM wParam<r9>,
 *     LPARAM lParam<[rsp+28h]>);
 */
PUBLIC CALL_EXTERN_WNDPROC
.PROC CALL_EXTERN_WNDPROC
    push rbp
    .pushreg rbp
    push rbx
    .pushreg rbx
    push rsi
    .pushreg rsi
    push rdi
    .pushreg rdi
    push r12
    .pushreg r12
    push r13
    .pushreg r13
    push r14
    .pushreg r14
    push r15
    .pushreg r15
    sub rsp, 40
    .allocstack 40
    .endprolog

    mov rax, rcx
    mov rcx, rdx
    mov edx, r8d
    mov r8, r9
    mov r9, [rsp + 40 + 64 + 8 + 32]
    call rax

    add rsp, 40
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret
.ENDP

END
