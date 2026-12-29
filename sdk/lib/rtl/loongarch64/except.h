/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 frame walks shared by kernel and user mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "dispatch.h"

typedef struct _RTL_LA_DISPATCHER
{
    RTL_LA_DISPATCH_PREFIX Prefix;
    ULONG ScopeIndex;
    ULONG Reserved;
} RTL_LA_DISPATCHER;

C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCHER, ScopeIndex) == sizeof(RTL_LA_DISPATCH_PREFIX));
C_ASSERT(sizeof(RTL_LA_DISPATCHER) == sizeof(DISPATCHER_CONTEXT));
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCHER, ScopeIndex) == FIELD_OFFSET(DISPATCHER_CONTEXT, ScopeIndex));

NTSTATUS
NTAPI
RtlVirtualUnwind2(ULONG HandlerType, ULONG_PTR ImageBase, ULONG_PTR ControlPc,
                  PRUNTIME_FUNCTION FunctionEntry, PCONTEXT Context, PBOOLEAN MachineFrameUnwound,
                  PVOID *HandlerData, PULONG_PTR EstablisherFrame,
                  PKNONVOLATILE_CONTEXT_POINTERS ContextPointers, PULONG_PTR LowLimit,
                  PULONG_PTR HighLimit, PEXCEPTION_ROUTINE *HandlerRoutine, ULONG UnwindFlags);

NTSYSAPI
VOID
NTAPI
RtlUnwindEx(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ struct _EXCEPTION_RECORD *ExceptionRecord,
    _In_ PVOID ReturnValue,
    _In_ struct _CONTEXT *ContextRecord,
    _In_opt_ PUNWIND_HISTORY_TABLE HistoryTable);

VOID
NTAPI
RtlpLaGetStackLimits(_Out_ PULONG_PTR Low, _Out_ PULONG_PTR High);

NTSTATUS
NTAPI
RtlpLaUnwindSpecialFrame(
    _In_ ULONG_PTR ControlPc,
    _In_ ULONG_PTR Low,
    _In_ ULONG_PTR High,
    _Inout_ PCONTEXT Context);

BOOLEAN
NTAPI
RtlpLaStepFrame(
    _Inout_ PCONTEXT Context,
    _Out_opt_ RTL_LA_DISPATCH_PREFIX *Dispatcher,
    _Inout_ PULONG_PTR Low,
    _Inout_ PULONG_PTR High);

DECLSPEC_NORETURN
VOID
NTAPI
RtlpLaRestoreContext(_In_ PCONTEXT Context);
