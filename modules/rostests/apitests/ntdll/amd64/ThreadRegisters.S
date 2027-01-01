/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run a loop or a system call with known values in the nonvolatile registers
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <asm.inc>

.code64

/* VOID RunWithRegisters(PRUN_STATE State@<rcx>) */
PUBLIC RunWithRegisters
.PROC RunWithRegisters
    push rbx
    .PUSHREG rbx
    push rbp
    .PUSHREG rbp
    push rsi
    .PUSHREG rsi
    push rdi
    .PUSHREG rdi
    push r12
    .PUSHREG r12
    push r13
    .PUSHREG r13
    push r14
    .PUSHREG r14
    push r15
    .PUSHREG r15
    sub rsp, HEX(D8)
    .ALLOCSTACK HEX(D8)
    movaps [rsp + HEX(30)], xmm6
    .SAVEXMM128 xmm6, HEX(30)
    movaps [rsp + HEX(40)], xmm7
    .SAVEXMM128 xmm7, HEX(40)
    movaps [rsp + HEX(50)], xmm8
    .SAVEXMM128 xmm8, HEX(50)
    movaps [rsp + HEX(60)], xmm9
    .SAVEXMM128 xmm9, HEX(60)
    movaps [rsp + HEX(70)], xmm10
    .SAVEXMM128 xmm10, HEX(70)
    movaps [rsp + HEX(80)], xmm11
    .SAVEXMM128 xmm11, HEX(80)
    movaps [rsp + HEX(90)], xmm12
    .SAVEXMM128 xmm12, HEX(90)
    movaps [rsp + HEX(A0)], xmm13
    .SAVEXMM128 xmm13, HEX(A0)
    movaps [rsp + HEX(B0)], xmm14
    .SAVEXMM128 xmm14, HEX(B0)
    movaps [rsp + HEX(C0)], xmm15
    .SAVEXMM128 xmm15, HEX(C0)
    .ENDPROLOG

    mov [rsp + HEX(20)], rcx
    mov rax, rcx
    mov rbx, [rax + HEX(00)]
    mov rbp, [rax + HEX(08)]
    mov rsi, [rax + HEX(10)]
    mov rdi, [rax + HEX(18)]
    mov r12, [rax + HEX(20)]
    mov r13, [rax + HEX(28)]
    mov r14, [rax + HEX(30)]
    mov r15, [rax + HEX(38)]
    movups xmm6, [rax + HEX(40)]
    movups xmm7, [rax + HEX(50)]
    movups xmm8, [rax + HEX(60)]
    movups xmm9, [rax + HEX(70)]
    movups xmm10, [rax + HEX(80)]
    movups xmm11, [rax + HEX(90)]
    movups xmm12, [rax + HEX(A0)]
    movups xmm13, [rax + HEX(B0)]
    movups xmm14, [rax + HEX(C0)]
    movups xmm15, [rax + HEX(D0)]

    cmp qword ptr [rax + HEX(1C8)], 0
    jne CallService

PUBLIC LoopStart
GLOBAL_LABEL LoopStart
    lock inc dword ptr [rax + HEX(1C0)]
    cmp dword ptr [rax + HEX(1C4)], 0
    je LoopStart
PUBLIC LoopEnd
GLOBAL_LABEL LoopEnd
    jmp StoreRegisters

CallService:
    mov rcx, [rax + HEX(1D0)]
    mov rdx, [rax + HEX(1D8)]
    xor r8d, r8d
    xor r9d, r9d
    call qword ptr [rax + HEX(1C8)]
    mov rax, [rsp + HEX(20)]

StoreRegisters:
    mov [rax + HEX(E0)], rbx
    mov [rax + HEX(E8)], rbp
    mov [rax + HEX(F0)], rsi
    mov [rax + HEX(F8)], rdi
    mov [rax + HEX(100)], r12
    mov [rax + HEX(108)], r13
    mov [rax + HEX(110)], r14
    mov [rax + HEX(118)], r15
    movups [rax + HEX(120)], xmm6
    movups [rax + HEX(130)], xmm7
    movups [rax + HEX(140)], xmm8
    movups [rax + HEX(150)], xmm9
    movups [rax + HEX(160)], xmm10
    movups [rax + HEX(170)], xmm11
    movups [rax + HEX(180)], xmm12
    movups [rax + HEX(190)], xmm13
    movups [rax + HEX(1A0)], xmm14
    movups [rax + HEX(1B0)], xmm15

    movaps xmm6, [rsp + HEX(30)]
    movaps xmm7, [rsp + HEX(40)]
    movaps xmm8, [rsp + HEX(50)]
    movaps xmm9, [rsp + HEX(60)]
    movaps xmm10, [rsp + HEX(70)]
    movaps xmm11, [rsp + HEX(80)]
    movaps xmm12, [rsp + HEX(90)]
    movaps xmm13, [rsp + HEX(A0)]
    movaps xmm14, [rsp + HEX(B0)]
    movaps xmm15, [rsp + HEX(C0)]
    add rsp, HEX(D8)
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret
.ENDP

END
