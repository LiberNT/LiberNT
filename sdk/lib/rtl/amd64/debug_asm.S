/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Breakpoints and requests to the kernel debugger on x64
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ksamd64.inc>

/* The kernel steps over the breakpoint that follows a request */
#define DEBUG_SERVICE_INTERRUPT HEX(2D)

.code64

PUBLIC DbgBreakPoint
FUNC DbgBreakPoint
    .ENDPROLOG
    int 3
    ret
ENDFUNC

PUBLIC DbgUserBreakPoint
FUNC DbgUserBreakPoint
    .ENDPROLOG
    int 3
    ret
ENDFUNC

/* VOID NTAPI DbgBreakPointWithStatus(ULONG Status) */
PUBLIC DbgBreakPointWithStatus
PUBLIC RtlpBreakWithStatusInstruction
FUNC DbgBreakPointWithStatus
    .ENDPROLOG
    mov eax, ecx
GLOBAL_LABEL RtlpBreakWithStatusInstruction
    int 3
    ret
ENDFUNC

/* ULONG NTAPI DebugService(ULONG Service, PVOID Argument1, PVOID Argument2, PVOID Argument3, PVOID Argument4) */
PUBLIC DebugService
FUNC DebugService
    .ENDPROLOG
    mov eax, ecx
    mov rcx, rdx
    mov rdx, r8
    mov r8, r9
    mov r9, [rsp + 40]
    int DEBUG_SERVICE_INTERRUPT
    int 3
    ret
ENDFUNC

/* VOID NTAPI DebugService2(PVOID Argument1, PVOID Argument2, ULONG Service) */
PUBLIC DebugService2
FUNC DebugService2
    .ENDPROLOG
    mov eax, r8d
    int DEBUG_SERVICE_INTERRUPT
    int 3
    ret
ENDFUNC

END
