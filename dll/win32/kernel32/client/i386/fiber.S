/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Switching x86 fibers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

EXTERN _BaseThreadStartup@8:PROC

#define CONTEXT_WITH_FLOATING_POINT (CONTEXT_FULL OR CONTEXT_FLOATING_POINT)
#define EMPTY_REGISTER_STACK HEX(0FFFF)

.code

/* VOID WINAPI BaseFiberStartup(VOID) */
PUBLIC _BaseFiberStartup@0
FUNC _BaseFiberStartup@0
    FPO 0, 0, 0, 0, 0, FRAME_FPO
    mov eax, fs:[TEB_FIBER_DATA]
    sub esp, 12
    push dword ptr [eax + FIBER_CONTEXT_EBX]
    push dword ptr [eax + FIBER_CONTEXT_EAX]
    call _BaseThreadStartup@8
    int 3
ENDFUNC

/* Copies a field that the thread environment block and the fiber share, through ebx */
MACRO(SAVE_TEB_FIELD, FiberOffset, TebOffset)
    mov ebx, [edx + TebOffset]
    mov [eax + FiberOffset], ebx
ENDM

MACRO(LOAD_TEB_FIELD, FiberOffset, TebOffset)
    mov ebx, [ecx + FiberOffset]
    mov [edx + TebOffset], ebx
ENDM

/* VOID WINAPI SwitchToFiber(LPVOID Fiber) */
PUBLIC _SwitchToFiber@4
FUNC _SwitchToFiber@4
    FPO 0, 1, 0, 0, 0, FRAME_FPO
    mov edx, fs:[TEB_SELF]
    mov eax, [edx + TEB_FIBER_DATA]
    mov ecx, [esp + 4]

    mov [eax + FIBER_CONTEXT_EBX], ebx
    mov [eax + FIBER_CONTEXT_ESI], esi
    mov [eax + FIBER_CONTEXT_EDI], edi
    mov [eax + FIBER_CONTEXT_EBP], ebp
    mov ebx, [esp]
    mov [eax + FIBER_CONTEXT_EIP], ebx
    lea ebx, [esp + 8]
    mov [eax + FIBER_CONTEXT_ESP], ebx

    SAVE_TEB_FIELD FIBER_EXCEPTION_LIST, TEB_EXCEPTION_LIST
    SAVE_TEB_FIELD FIBER_STACK_LIMIT, TEB_STACK_LIMIT
    SAVE_TEB_FIELD FIBER_GUARANTEED_STACK_BYTES, TEB_GUARANTEED_STACK_BYTES
    SAVE_TEB_FIELD FIBER_ACTIVATION_CONTEXT_STACK, TEB_ACTIVATION_CONTEXT_STACK_POINTER
    SAVE_TEB_FIELD FIBER_FLS_DATA, TEB_FLS_DATA

    /* Calls leave the x87 register stack empty, so the control and the status word are its whole state */
    cmp dword ptr [eax + FIBER_CONTEXT_FLAGS], CONTEXT_WITH_FLOATING_POINT
    jne FloatSaved
    fnstcw word ptr [eax + FIBER_CONTEXT_FLOAT_SAVE_CONTROL_WORD]
    fnstsw word ptr [eax + FIBER_CONTEXT_FLOAT_SAVE_STATUS_WORD]
    mov dword ptr [eax + FIBER_CONTEXT_FLOAT_SAVE_TAG_WORD], EMPTY_REGISTER_STACK
    stmxcsr dword ptr [eax + FIBER_CONTEXT_DR6]
FloatSaved:

    mov [edx + TEB_FIBER_DATA], ecx
    LOAD_TEB_FIELD FIBER_EXCEPTION_LIST, TEB_EXCEPTION_LIST
    LOAD_TEB_FIELD FIBER_STACK_BASE, TEB_STACK_BASE
    LOAD_TEB_FIELD FIBER_STACK_LIMIT, TEB_STACK_LIMIT
    LOAD_TEB_FIELD FIBER_DEALLOCATION_STACK, TEB_DEALLOCATION_STACK
    LOAD_TEB_FIELD FIBER_GUARANTEED_STACK_BYTES, TEB_GUARANTEED_STACK_BYTES
    LOAD_TEB_FIELD FIBER_ACTIVATION_CONTEXT_STACK, TEB_ACTIVATION_CONTEXT_STACK_POINTER
    LOAD_TEB_FIELD FIBER_FLS_DATA, TEB_FLS_DATA

    cmp dword ptr [ecx + FIBER_CONTEXT_FLAGS], CONTEXT_WITH_FLOATING_POINT
    jne FloatLoaded
    ldmxcsr dword ptr [ecx + FIBER_CONTEXT_DR6]
    fnstsw ax
    cmp ax, word ptr [ecx + FIBER_CONTEXT_FLOAT_SAVE_STATUS_WORD]
    jne LoadEnvironment
    fldcw word ptr [ecx + FIBER_CONTEXT_FLOAT_SAVE_CONTROL_WORD]
    jmp FloatLoaded
LoadEnvironment:
    fldenv [ecx + FIBER_CONTEXT_FLOAT_SAVE_CONTROL_WORD]
FloatLoaded:

    mov ebx, [ecx + FIBER_CONTEXT_EBX]
    mov esi, [ecx + FIBER_CONTEXT_ESI]
    mov edi, [ecx + FIBER_CONTEXT_EDI]
    mov ebp, [ecx + FIBER_CONTEXT_EBP]
    mov esp, [ecx + FIBER_CONTEXT_ESP]
    jmp dword ptr [ecx + FIBER_CONTEXT_EIP]
ENDFUNC

END
