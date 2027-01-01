/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Capturing x86 registers, and calling exception handlers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

EXTERN _RtlpExceptionHandler@16:PROC
EXTERN _RtlpUnwindHandler@16:PROC
EXTERN _RtlpRaiseCapturedException@8:PROC
EXTERN _RtlpUnwindToCaller@16:PROC

.code

/*
 * Stores the registers of the caller of a routine with a frame pointer. eax
 * points to the context, the caller's eax and flags are on the stack at ebp-4
 * and ebp-8. ReturnBytes is what the routine removes from the stack when it
 * returns.
 */
MACRO(CAPTURE_CALLER, ReturnBytes)
    mov [eax + CONTEXT_EBX], ebx
    mov [eax + CONTEXT_ECX], ecx
    mov [eax + CONTEXT_EDX], edx
    mov [eax + CONTEXT_ESI], esi
    mov [eax + CONTEXT_EDI], edi
    mov ecx, [ebp - 4]
    mov [eax + CONTEXT_EAX], ecx
    mov ecx, [ebp - 8]
    mov [eax + CONTEXT_EFLAGS], ecx
    mov ecx, [ebp]
    mov [eax + CONTEXT_EBP], ecx
    mov ecx, [ebp + 4]
    mov [eax + CONTEXT_EIP], ecx
    lea ecx, [ebp + 8 + ReturnBytes]
    mov [eax + CONTEXT_ESP], ecx
    xor ecx, ecx
    mov cx, cs
    mov [eax + CONTEXT_SEGCS], ecx
    mov cx, ds
    mov [eax + CONTEXT_SEGDS], ecx
    mov cx, es
    mov [eax + CONTEXT_SEGES], ecx
    mov cx, fs
    mov [eax + CONTEXT_SEGFS], ecx
    mov cx, gs
    mov [eax + CONTEXT_SEGGS], ecx
    mov cx, ss
    mov [eax + CONTEXT_SEGSS], ecx
    mov dword ptr [eax + CONTEXT_FLAGS], CONTEXT_FULL
ENDM

/*
 * VOID NTAPI RtlCaptureContext(PCONTEXT ContextRecord)
 *
 * ebp, eip and esp are those of the caller's caller, whose frame ebp links to.
 */
PUBLIC _RtlCaptureContext@4
FUNC _RtlCaptureContext@4
    FPO 0, 1, 0, 0, 0, FRAME_FPO
    pushfd
    push eax
    mov eax, [esp + 12]
    mov [eax + CONTEXT_EBX], ebx
    mov [eax + CONTEXT_ECX], ecx
    mov [eax + CONTEXT_EDX], edx
    mov [eax + CONTEXT_ESI], esi
    mov [eax + CONTEXT_EDI], edi
    pop dword ptr [eax + CONTEXT_EAX]
    pop dword ptr [eax + CONTEXT_EFLAGS]
    push ecx
    mov ecx, [ebp]
    mov [eax + CONTEXT_EBP], ecx
    mov ecx, [ebp + 4]
    mov [eax + CONTEXT_EIP], ecx
    lea ecx, [ebp + 8]
    mov [eax + CONTEXT_ESP], ecx
    xor ecx, ecx
    mov cx, cs
    mov [eax + CONTEXT_SEGCS], ecx
    mov cx, ds
    mov [eax + CONTEXT_SEGDS], ecx
    mov cx, es
    mov [eax + CONTEXT_SEGES], ecx
    mov cx, fs
    mov [eax + CONTEXT_SEGFS], ecx
    mov cx, gs
    mov [eax + CONTEXT_SEGGS], ecx
    mov cx, ss
    mov [eax + CONTEXT_SEGSS], ecx
    mov dword ptr [eax + CONTEXT_FLAGS], CONTEXT_FULL
    pop ecx
    mov eax, [eax + CONTEXT_EAX]
    ret 4
ENDFUNC

/* VOID NTAPI RtlRaiseException(PEXCEPTION_RECORD ExceptionRecord) */
PUBLIC _RtlRaiseException@4
FUNC _RtlRaiseException@4
    FPO 0, 1, 3, 0, 1, FRAME_FPO
    push ebp
    mov ebp, esp
    push eax
    pushfd
    sub esp, CONTEXT_FRAME_LENGTH
    mov eax, esp
    CAPTURE_CALLER 4
    push eax
    push dword ptr [ebp + 8]
    call _RtlpRaiseCapturedException@8
    int 3
ENDFUNC

/* VOID NTAPI RtlUnwind(PVOID TargetFrame, PVOID TargetIp, PEXCEPTION_RECORD ExceptionRecord, PVOID ReturnValue) */
PUBLIC _RtlUnwind@16
FUNC _RtlUnwind@16
    FPO 0, 4, 3, 0, 1, FRAME_FPO
    push ebp
    mov ebp, esp
    push eax
    pushfd
    sub esp, CONTEXT_FRAME_LENGTH
    mov eax, esp
    CAPTURE_CALLER 16
    push eax
    push dword ptr [ebp + 20]
    push dword ptr [ebp + 16]
    push dword ptr [ebp + 8]
    call _RtlpUnwindToCaller@16
    int 3
ENDFUNC

/*
 * EXCEPTION_DISPOSITION
 * NTAPI
 * RtlpExecuteHandlerForException(
 *     PEXCEPTION_RECORD ExceptionRecord,
 *     PEXCEPTION_REGISTRATION_RECORD RegistrationFrame,
 *     PCONTEXT Context,
 *     PVOID DispatcherContext,
 *     PEXCEPTION_ROUTINE ExceptionHandler);
 */
PUBLIC _RtlpExecuteHandlerForException@20
FUNC _RtlpExecuteHandlerForException@20
    FPO 0, 5, 0, 0, 0, FRAME_FPO
    mov edx, offset _RtlpExceptionHandler@16
    jmp _RtlpCallHandler
ENDFUNC

PUBLIC _RtlpExecuteHandlerForUnwind@20
FUNC _RtlpExecuteHandlerForUnwind@20
    FPO 0, 5, 0, 0, 0, FRAME_FPO
    mov edx, offset _RtlpUnwindHandler@16
    jmp _RtlpCallHandler
ENDFUNC

/* The arguments of the two routines above, with the handler of the call's own registration in edx */
FUNC _RtlpCallHandler
    FPO 0, 5, 3, 0, 1, FRAME_FPO
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi

    /* HANDLER_CALL_REGISTRATION */
    push dword ptr [ebp + 12]
    push edx
    push dword ptr fs:[TEB_EXCEPTION_LIST]
    mov fs:[TEB_EXCEPTION_LIST], esp

    /* The handler gets no values of ours in its registers, and it can use either calling convention */
    mov ecx, [ebp + 24]
    push dword ptr [ebp + 20]
    push dword ptr [ebp + 16]
    push dword ptr [ebp + 12]
    push dword ptr [ebp + 8]
    xor eax, eax
    xor ebx, ebx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    call ecx

    lea esp, [ebp - 24]
    pop dword ptr fs:[TEB_EXCEPTION_LIST]
    add esp, 8
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret 20
ENDFUNC

END
