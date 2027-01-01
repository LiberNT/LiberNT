/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Capturing and restoring x64 registers, and calling exception handlers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ksamd64.inc>

EXTERN RtlpExceptionHandler:PROC
EXTERN RtlpUnwindHandler:PROC
EXTERN RtlpSetUnwindContext:PROC

#ifdef _USE_ML
#define FUNC_WITH_HANDLER(name, handler) name PROC FRAME:handler
#define ENDFUNC_WITH_HANDLER(name) name ENDP
#else
#define FUNC_WITH_HANDLER(name, handler) FUNC name; .seh_handler handler, @except, @unwind
#define ENDFUNC_WITH_HANDLER(name) ENDFUNC
#endif

.code64

/* VOID NTAPI RtlCaptureContext(PCONTEXT ContextRecord) */
PUBLIC RtlCaptureContext
FUNC RtlCaptureContext
    pushfq
    .ALLOCSTACK 8
    .ENDPROLOG

    mov [rcx + CxRax], rax
    mov [rcx + CxRcx], rcx
    mov [rcx + CxRdx], rdx
    mov [rcx + CxRbx], rbx
    mov [rcx + CxRbp], rbp
    mov [rcx + CxRsi], rsi
    mov [rcx + CxRdi], rdi
    mov [rcx + CxR8], r8
    mov [rcx + CxR9], r9
    mov [rcx + CxR10], r10
    mov [rcx + CxR11], r11
    mov [rcx + CxR12], r12
    mov [rcx + CxR13], r13
    mov [rcx + CxR14], r14
    mov [rcx + CxR15], r15
    lea rax, [rsp + 16]
    mov [rcx + CxRsp], rax
    mov rax, [rsp + 8]
    mov [rcx + CxRip], rax
    mov eax, [rsp]
    mov [rcx + CxEFlags], eax
    mov word ptr [rcx + CxSegCs], cs
    mov word ptr [rcx + CxSegDs], ds
    mov word ptr [rcx + CxSegEs], es
    mov word ptr [rcx + CxSegFs], fs
    mov word ptr [rcx + CxSegGs], gs
    mov word ptr [rcx + CxSegSs], ss
    mov dword ptr [rcx + CxContextFlags], CONTEXT_FULL OR CONTEXT_SEGMENTS
    stmxcsr [rcx + CxMxCsr]

    test byte ptr [rcx + CxSegCs], RPL_MASK
    jz CaptureKernelVectors
    fxsave [rcx + CxFltSave]
    jmp CaptureDone

CaptureKernelVectors:
    /* The kernel does not use the x87 registers, so it reports their initial state */
    mov eax, [rcx + CxMxCsr]
    mov dword ptr [rcx + CxFltSave + LfControlWord], INITIAL_FPCSR
    mov word ptr [rcx + CxFltSave + LfTagWord], 0
    mov [rcx + CxFltSave + LfMxCsr], eax
    movaps [rcx + CxXmm0], xmm0
    movaps [rcx + CxXmm1], xmm1
    movaps [rcx + CxXmm2], xmm2
    movaps [rcx + CxXmm3], xmm3
    movaps [rcx + CxXmm4], xmm4
    movaps [rcx + CxXmm5], xmm5
    movaps [rcx + CxXmm6], xmm6
    movaps [rcx + CxXmm7], xmm7
    movaps [rcx + CxXmm8], xmm8
    movaps [rcx + CxXmm9], xmm9
    movaps [rcx + CxXmm10], xmm10
    movaps [rcx + CxXmm11], xmm11
    movaps [rcx + CxXmm12], xmm12
    movaps [rcx + CxXmm13], xmm13
    movaps [rcx + CxXmm14], xmm14
    movaps [rcx + CxXmm15], xmm15

CaptureDone:
    mov eax, [rcx + CxEFlags]
    add rsp, 8
    ret
ENDFUNC

/* VOID NTAPI RtlpRestoreContextInternal(PCONTEXT ContextRecord) */
PUBLIC RtlpRestoreContextInternal
FUNC RtlpRestoreContextInternal
    sub rsp, HEX(28)
    .ALLOCSTACK HEX(28)
    .ENDPROLOG

    /* One instruction has to load the last registers, an interrupt could overwrite the record after a stack switch */
    mov rax, [rcx + CxRip]
    mov [rsp], rax
    movzx eax, word ptr [rcx + CxSegCs]
    mov [rsp + 8], rax
    mov eax, [rcx + CxEFlags]
    mov [rsp + 16], rax
    mov rax, [rcx + CxRsp]
    mov [rsp + 24], rax
    movzx eax, word ptr [rcx + CxSegSs]
    mov [rsp + 32], rax

    test byte ptr [rcx + CxSegCs], RPL_MASK
    jz RestoreVectors
    fxrstor [rcx + CxFltSave]
RestoreVectors:
    ldmxcsr [rcx + CxMxCsr]
    movaps xmm0, [rcx + CxXmm0]
    movaps xmm1, [rcx + CxXmm1]
    movaps xmm2, [rcx + CxXmm2]
    movaps xmm3, [rcx + CxXmm3]
    movaps xmm4, [rcx + CxXmm4]
    movaps xmm5, [rcx + CxXmm5]
    movaps xmm6, [rcx + CxXmm6]
    movaps xmm7, [rcx + CxXmm7]
    movaps xmm8, [rcx + CxXmm8]
    movaps xmm9, [rcx + CxXmm9]
    movaps xmm10, [rcx + CxXmm10]
    movaps xmm11, [rcx + CxXmm11]
    movaps xmm12, [rcx + CxXmm12]
    movaps xmm13, [rcx + CxXmm13]
    movaps xmm14, [rcx + CxXmm14]
    movaps xmm15, [rcx + CxXmm15]

    mov rax, [rcx + CxRax]
    mov rdx, [rcx + CxRdx]
    mov rbx, [rcx + CxRbx]
    mov rbp, [rcx + CxRbp]
    mov rsi, [rcx + CxRsi]
    mov rdi, [rcx + CxRdi]
    mov r8, [rcx + CxR8]
    mov r9, [rcx + CxR9]
    mov r10, [rcx + CxR10]
    mov r11, [rcx + CxR11]
    mov r12, [rcx + CxR12]
    mov r13, [rcx + CxR13]
    mov r14, [rcx + CxR14]
    mov r15, [rcx + CxR15]
    mov rcx, [rcx + CxRcx]
    iretq
ENDFUNC

/*
 * PVOID
 * RtlpCallConsolidateCallback(
 *     _In_ PCONTEXT ContextRecord@<rcx>,
 *     _In_ PVOID (*Callback)(PEXCEPTION_RECORD)@<rdx>,
 *     _In_ PEXCEPTION_RECORD ExceptionRecord@<r8>);
 */
PUBLIC RtlpCallConsolidateCallback
.PROC RtlpCallConsolidateCallback

    /* Unwinding this frame resumes at the target context, past the frames already unwound */
    sub rsp, HEX(28)
    lea rax, [rcx + HEX(80)]
    mov r10, [rax + CxRip - HEX(80)]
    mov [rsp], r10
    mov r10, [rax + CxRsp - HEX(80)]
    mov [rsp + HEX(18)], r10
    .PUSHFRAME

    sub rsp, HEX(110)
    .ALLOCSTACK HEX(110)
    mov r10, [rax + CxRbx - HEX(80)]
    mov [rsp + HEX(20)], r10
    .SAVEREG rbx, HEX(20)
    mov r10, [rax + CxRsi - HEX(80)]
    mov [rsp + HEX(28)], r10
    .SAVEREG rsi, HEX(28)
    mov r10, [rax + CxRdi - HEX(80)]
    mov [rsp + HEX(30)], r10
    .SAVEREG rdi, HEX(30)
    mov r10, [rax + CxR12 - HEX(80)]
    mov [rsp + HEX(38)], r10
    .SAVEREG r12, HEX(38)
    mov r10, [rax + CxR13 - HEX(80)]
    mov [rsp + HEX(40)], r10
    .SAVEREG r13, HEX(40)
    mov r10, [rax + CxR14 - HEX(80)]
    mov [rsp + HEX(48)], r10
    .SAVEREG r14, HEX(48)
    mov r10, [rax + CxR15 - HEX(80)]
    mov [rsp + HEX(50)], r10
    .SAVEREG r15, HEX(50)
    mov r10, [rax + CxRbp - HEX(80)]
    mov [rsp + HEX(100)], r10
    .SAVEREG rbp, HEX(100)
    push rsi
    push rdi
    lea rsi, [rcx + CxXmm6]
    lea rdi, [rsp + HEX(70)]
    mov ecx, 20
    cld
    rep movsq
    pop rdi
    pop rsi
    .SAVEXMM128 xmm6, HEX(60)
    .SAVEXMM128 xmm7, HEX(70)
    .SAVEXMM128 xmm8, HEX(80)
    .SAVEXMM128 xmm9, HEX(90)
    .SAVEXMM128 xmm10, HEX(A0)
    .SAVEXMM128 xmm11, HEX(B0)
    .SAVEXMM128 xmm12, HEX(C0)
    .SAVEXMM128 xmm13, HEX(D0)
    .SAVEXMM128 xmm14, HEX(E0)
    .SAVEXMM128 xmm15, HEX(F0)
    .ENDPROLOG

    mov rcx, r8
    call rdx
    nop
    add rsp, HEX(138)
    ret
.ENDP

/*
 * EXCEPTION_DISPOSITION
 * NTAPI
 * RtlpExecuteHandlerForException(
 *     PEXCEPTION_RECORD ExceptionRecord@<rcx>,
 *     PVOID EstablisherFrame@<rdx>,
 *     PCONTEXT ContextRecord@<r8>,
 *     PDISPATCHER_CONTEXT DispatcherContext@<r9>,
 *     PEXCEPTION_ROUTINE ExceptionRoutine);
 *
 * RtlpExceptionHandler and RtlpUnwindHandler find DispatcherContext at offset 20h of these frames.
 */
PUBLIC RtlpExecuteHandlerForException
FUNC_WITH_HANDLER(RtlpExecuteHandlerForException, RtlpExceptionHandler)
    sub rsp, HEX(28)
    .ALLOCSTACK HEX(28)
    .ENDPROLOG
    mov [rsp + HEX(20)], r9
    call qword ptr [rsp + HEX(50)]
    nop
    add rsp, HEX(28)
    ret
ENDFUNC_WITH_HANDLER(RtlpExecuteHandlerForException)

PUBLIC RtlpExecuteHandlerForUnwind
FUNC_WITH_HANDLER(RtlpExecuteHandlerForUnwind, RtlpUnwindHandler)
    sub rsp, HEX(28)
    .ALLOCSTACK HEX(28)
    .ENDPROLOG
    mov [rsp + HEX(20)], r9
    call qword ptr [rsp + HEX(50)]
    nop
    add rsp, HEX(28)
    ret
ENDFUNC_WITH_HANDLER(RtlpExecuteHandlerForUnwind)

/* VOID RtlSetUnwindContext(PCONTEXT Context, DWORD64 TargetFrame) */
PUBLIC RtlSetUnwindContext
FUNC RtlSetUnwindContext
    GENERATE_EXCEPTION_FRAME
    call RtlpSetUnwindContext
    RESTORE_EXCEPTION_STATE
    ret
ENDFUNC

END
