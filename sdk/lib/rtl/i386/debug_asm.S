/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Breakpoints and requests to the kernel debugger on x86
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

/* The kernel steps over the breakpoint that follows a request */
#define DEBUG_SERVICE_INTERRUPT HEX(2D)

.code

PUBLIC _DbgBreakPoint@0
FUNC _DbgBreakPoint@0
    FPO 0, 0, 0, 0, 0, FRAME_FPO
    int 3
    ret
ENDFUNC

PUBLIC _DbgUserBreakPoint@0
FUNC _DbgUserBreakPoint@0
    FPO 0, 0, 0, 0, 0, FRAME_FPO
    int 3
    ret
ENDFUNC

/* VOID NTAPI DbgBreakPointWithStatus(ULONG Status) */
PUBLIC _DbgBreakPointWithStatus@4
PUBLIC _RtlpBreakWithStatusInstruction@0
FUNC _DbgBreakPointWithStatus@4
    FPO 0, 1, 0, 0, 0, FRAME_FPO
    mov eax, [esp + 4]
GLOBAL_LABEL _RtlpBreakWithStatusInstruction@0
    int 3
    ret 4
ENDFUNC

/* ULONG NTAPI DebugService(ULONG Service, PVOID Argument1, PVOID Argument2, PVOID Argument3, PVOID Argument4) */
PUBLIC _DebugService@20
FUNC _DebugService@20
    FPO 0, 5, 3, 2, 1, FRAME_FPO
    push ebp
    mov ebp, esp
    push ebx
    push edi
    mov eax, [ebp + 8]
    mov ecx, [ebp + 12]
    mov edx, [ebp + 16]
    mov ebx, [ebp + 20]
    mov edi, [ebp + 24]
    int DEBUG_SERVICE_INTERRUPT
    int 3
    pop edi
    pop ebx
    pop ebp
    ret 20
ENDFUNC

/* VOID NTAPI DebugService2(PVOID Argument1, PVOID Argument2, ULONG Service) */
PUBLIC _DebugService2@12
FUNC _DebugService2@12
    FPO 0, 3, 0, 0, 0, FRAME_FPO
    mov ecx, [esp + 4]
    mov edx, [esp + 8]
    mov eax, [esp + 12]
    int DEBUG_SERVICE_INTERRUPT
    int 3
    ret 12
ENDFUNC

END
