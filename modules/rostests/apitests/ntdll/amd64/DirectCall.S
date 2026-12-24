/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call a function with known values in all nonvolatile registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

#define CallFunction    0
#define CallArguments   8
#define CallVectors     144
#define CallRegisters   304

#define FrameArguments  0
#define FrameVectors    176
#define FrameCall       336
#define FrameSize       344

.code64

PUBLIC CallWithRegisters
FUNC CallWithRegisters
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
    sub rsp, FrameSize
    .ALLOCSTACK FrameSize
    movaps [rsp + FrameVectors + 0], xmm6
    .SAVEXMM128 xmm6, FrameVectors + 0
    movaps [rsp + FrameVectors + 16], xmm7
    .SAVEXMM128 xmm7, FrameVectors + 16
    movaps [rsp + FrameVectors + 32], xmm8
    .SAVEXMM128 xmm8, FrameVectors + 32
    movaps [rsp + FrameVectors + 48], xmm9
    .SAVEXMM128 xmm9, FrameVectors + 48
    movaps [rsp + FrameVectors + 64], xmm10
    .SAVEXMM128 xmm10, FrameVectors + 64
    movaps [rsp + FrameVectors + 80], xmm11
    .SAVEXMM128 xmm11, FrameVectors + 80
    movaps [rsp + FrameVectors + 96], xmm12
    .SAVEXMM128 xmm12, FrameVectors + 96
    movaps [rsp + FrameVectors + 112], xmm13
    .SAVEXMM128 xmm13, FrameVectors + 112
    movaps [rsp + FrameVectors + 128], xmm14
    .SAVEXMM128 xmm14, FrameVectors + 128
    movaps [rsp + FrameVectors + 144], xmm15
    .SAVEXMM128 xmm15, FrameVectors + 144
    .ENDPROLOG

    mov [rsp + FrameCall], rcx
    mov r10, rcx
    mov ecx, 16
CopyArgument:
    mov rax, [r10 + CallArguments + rcx * 8]
    mov [rsp + FrameArguments + rcx * 8], rax
    dec ecx
    cmp ecx, 4
    jae CopyArgument

    movaps xmm6, [r10 + CallVectors + 0]
    movaps xmm7, [r10 + CallVectors + 16]
    movaps xmm8, [r10 + CallVectors + 32]
    movaps xmm9, [r10 + CallVectors + 48]
    movaps xmm10, [r10 + CallVectors + 64]
    movaps xmm11, [r10 + CallVectors + 80]
    movaps xmm12, [r10 + CallVectors + 96]
    movaps xmm13, [r10 + CallVectors + 112]
    movaps xmm14, [r10 + CallVectors + 128]
    movaps xmm15, [r10 + CallVectors + 144]
    mov rbx, [r10 + CallRegisters + 0]
    mov rbp, [r10 + CallRegisters + 8]
    mov rsi, [r10 + CallRegisters + 16]
    mov rdi, [r10 + CallRegisters + 24]
    mov r12, [r10 + CallRegisters + 32]
    mov r13, [r10 + CallRegisters + 40]
    mov r14, [r10 + CallRegisters + 48]
    mov r15, [r10 + CallRegisters + 56]
    mov rcx, [r10 + CallArguments]
    mov rdx, [r10 + CallArguments + 8]
    mov r8, [r10 + CallArguments + 16]
    mov r9, [r10 + CallArguments + 24]
    call qword ptr [r10 + CallFunction]

    mov r10, [rsp + FrameCall]
    movaps [r10 + CallVectors + 0], xmm6
    movaps [r10 + CallVectors + 16], xmm7
    movaps [r10 + CallVectors + 32], xmm8
    movaps [r10 + CallVectors + 48], xmm9
    movaps [r10 + CallVectors + 64], xmm10
    movaps [r10 + CallVectors + 80], xmm11
    movaps [r10 + CallVectors + 96], xmm12
    movaps [r10 + CallVectors + 112], xmm13
    movaps [r10 + CallVectors + 128], xmm14
    movaps [r10 + CallVectors + 144], xmm15
    mov [r10 + CallRegisters + 0], rbx
    mov [r10 + CallRegisters + 8], rbp
    mov [r10 + CallRegisters + 16], rsi
    mov [r10 + CallRegisters + 24], rdi
    mov [r10 + CallRegisters + 32], r12
    mov [r10 + CallRegisters + 40], r13
    mov [r10 + CallRegisters + 48], r14
    mov [r10 + CallRegisters + 56], r15

    movaps xmm6, [rsp + FrameVectors + 0]
    movaps xmm7, [rsp + FrameVectors + 16]
    movaps xmm8, [rsp + FrameVectors + 32]
    movaps xmm9, [rsp + FrameVectors + 48]
    movaps xmm10, [rsp + FrameVectors + 64]
    movaps xmm11, [rsp + FrameVectors + 80]
    movaps xmm12, [rsp + FrameVectors + 96]
    movaps xmm13, [rsp + FrameVectors + 112]
    movaps xmm14, [rsp + FrameVectors + 128]
    movaps xmm15, [rsp + FrameVectors + 144]
    add rsp, FrameSize
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret
ENDFUNC

END
