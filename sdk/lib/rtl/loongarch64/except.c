/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 exception dispatch, unwinding and stack walks over .pdata
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "except.h"

#define RTL_LA_MAX_FRAMES 256

typedef LONG (*PRTL_LA_SCOPE_FILTER)(PEXCEPTION_POINTERS, ULONG_PTR);
typedef VOID (*PRTL_LA_SCOPE_TERMINATION)(BOOLEAN, ULONG_PTR);

typedef struct _RTL_LA_SCOPE
{
    ULONG BeginAddress;
    ULONG EndAddress;
    ULONG HandlerAddress;
    ULONG JumpTarget;
} RTL_LA_SCOPE;

typedef struct _RTL_LA_JUMP_BUFFER
{
    ULONG64 Frame;
    ULONG64 Ra;
    ULONG64 Sp;
    ULONG64 Fp;
    ULONG64 S[9];
    ULONG64 Fcsr;
    ULONG64 F[8];
    ULONG64 Reserved[2];
} RTL_LA_JUMP_BUFFER;

C_ASSERT(sizeof(RTL_LA_JUMP_BUFFER) == 24 * sizeof(ULONG64));

static
DECLSPEC_NORETURN
VOID
RtlpLaCorruption(_In_ NTSTATUS Status)
{
    EXCEPTION_RECORD Record;

    RtlZeroMemory(&Record, sizeof(Record));
    Record.ExceptionCode = Status;
    Record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    RtlRaiseException(&Record);
    __fastfail(FAST_FAIL_INVALID_ARG);
}

BOOLEAN
NTAPI
RtlpLaStepFrame(
    _Inout_ PCONTEXT Context,
    _Out_opt_ RTL_LA_DISPATCH_PREFIX *Dispatcher,
    _Inout_ PULONG_PTR Low,
    _Inout_ PULONG_PTR High)
{
    ULONG_PTR ControlPc = Context->Pc;
    ULONG_PTR CallSite = ControlPc;
    ULONG64 ImageBase = 0;
    PRUNTIME_FUNCTION Function;
    PEXCEPTION_ROUTINE Handler = NULL;
    PVOID HandlerData = NULL;
    ULONG_PTR Establisher = 0;
    NTSTATUS Status;

    if (Dispatcher)
        RtlZeroMemory(Dispatcher, sizeof(*Dispatcher));
    if (!ControlPc || (ControlPc & 3))
        return FALSE;

    if (Context->ContextFlags & CONTEXT_UNWOUND_TO_CALL)
        CallSite -= 4;
    Status = RtlpLaUnwindSpecialFrame(CallSite, *Low, *High, Context);
    if (Status != STATUS_NOT_FOUND)
        return NT_SUCCESS(Status);

    Function = RtlLookupFunctionEntry(CallSite, &ImageBase, NULL);
    if (Function == NULL)
    {
        if (!Context->Ra || (Context->Ra == ControlPc))
            return FALSE;
        Context->Pc = Context->Ra;
        Context->ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
        return TRUE;
    }

    if (Dispatcher)
    {
        Dispatcher->ControlPc = ControlPc;
        Dispatcher->ImageBase = ImageBase;
        Dispatcher->FunctionEntry = Function;
    }
    Status = RtlVirtualUnwind2(0, (ULONG_PTR)ImageBase, CallSite, Function, Context,
                               NULL, &HandlerData, &Establisher, NULL, Low, High, &Handler, 0);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Context->ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
    if (Dispatcher)
    {
        Dispatcher->EstablisherFrame = Establisher;
        Dispatcher->LanguageHandler = Handler;
        Dispatcher->HandlerData = HandlerData;
    }
    return TRUE;
}

static
BOOLEAN
RtlpLaCallerValid(
    _In_ const CONTEXT *Current,
    _In_ const CONTEXT *Caller,
    _In_ ULONG_PTR Low,
    _In_ ULONG_PTR High)
{
    if (!Caller->Pc || (Caller->Sp < Current->Sp) || (Caller->Sp < Low) || (Caller->Sp > High))
        return FALSE;
    return (Caller->Sp != Current->Sp) || (Caller->Pc != Current->Pc);
}

static
BOOLEAN
RtlpLaScopeContains(
    _In_ const RTL_LA_SCOPE *Scope,
    _In_ ULONG_PTR Offset)
{
    return (Offset >= Scope->BeginAddress) && (Offset < Scope->EndAddress);
}

EXCEPTION_DISPOSITION
NTAPI
__C_specific_handler(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PVOID DispatcherContext)
{
    RTL_LA_DISPATCHER *Dispatcher = DispatcherContext;
    const RTL_LA_SCOPE *Scopes;
    const ULONG *Table;
    ULONG_PTR Base, ControlPc, Offset, TargetOffset;
    ULONG Count, Index;

    if (!ExceptionRecord || !ContextRecord || !Dispatcher || !Dispatcher->Prefix.ContextRecord)
        return ExceptionContinueSearch;
    Table = Dispatcher->Prefix.HandlerData;
    Base = Dispatcher->Prefix.ImageBase;
    ControlPc = Dispatcher->Prefix.ControlPc;
    if (!Table || !Base || (ControlPc < Base))
        return ExceptionContinueSearch;
    if (Dispatcher->Prefix.ContextRecord->ContextFlags & CONTEXT_UNWOUND_TO_CALL)
        ControlPc -= 4;
    Offset = ControlPc - Base;
    Count = Table[0];
    Scopes = (const RTL_LA_SCOPE *)&Table[1];

    if (!(ExceptionRecord->ExceptionFlags & EXCEPTION_UNWIND))
    {
        for (Index = 0; Index < Count; ++Index)
        {
            const RTL_LA_SCOPE *Scope = &Scopes[Index];
            EXCEPTION_POINTERS Pointers;
            LONG Filter;

            if (!Scope->JumpTarget || !RtlpLaScopeContains(Scope, Offset))
                continue;
            if (Scope->HandlerAddress == EXCEPTION_EXECUTE_HANDLER)
            {
                Filter = EXCEPTION_EXECUTE_HANDLER;
            }
            else
            {
                Pointers.ExceptionRecord = ExceptionRecord;
                Pointers.ContextRecord = ContextRecord;
                Filter = ((PRTL_LA_SCOPE_FILTER)(Base + Scope->HandlerAddress))(&Pointers,
                                                                                (ULONG_PTR)EstablisherFrame);
            }
            if (Filter < 0)
                return ExceptionContinueExecution;
            if (Filter > 0)
            {
                RtlUnwindEx(EstablisherFrame,
                            (PVOID)(Base + Scope->JumpTarget),
                            ExceptionRecord,
                            (PVOID)(LONG_PTR)ExceptionRecord->ExceptionCode,
                            Dispatcher->Prefix.ContextRecord,
                            Dispatcher->Prefix.HistoryTable);
            }
        }
        return ExceptionContinueSearch;
    }

    TargetOffset = Dispatcher->Prefix.TargetPc - Base;
    for (Index = Dispatcher->ScopeIndex; Index < Count; ++Index)
    {
        const RTL_LA_SCOPE *Scope = &Scopes[Index];

        if (!RtlpLaScopeContains(Scope, Offset))
            continue;
        if ((ExceptionRecord->ExceptionFlags & EXCEPTION_TARGET_UNWIND) &&
            (Dispatcher->Prefix.TargetPc >= Base) && RtlpLaScopeContains(Scope, TargetOffset))
        {
            break;
        }
        if ((ExceptionRecord->ExceptionFlags & EXCEPTION_TARGET_UNWIND) && Scope->JumpTarget &&
            (TargetOffset == Scope->JumpTarget))
        {
            break;
        }
        if (Scope->JumpTarget)
            continue;
        Dispatcher->ScopeIndex = Index + 1;
        ((PRTL_LA_SCOPE_TERMINATION)(Base + Scope->HandlerAddress))(TRUE, (ULONG_PTR)EstablisherFrame);
    }
    return ExceptionContinueSearch;
}

BOOLEAN
NTAPI
RtlDispatchException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context)
{
    RTL_LA_DISPATCHER Dispatcher;
    CONTEXT Current, Caller;
    ULONG_PTR Low, High;
    ULONG Frame;

    if (RtlCallVectoredExceptionHandlers(ExceptionRecord, Context))
    {
        RtlCallVectoredContinueHandlers(ExceptionRecord, Context);
        return TRUE;
    }

    RtlpLaGetStackLimits(&Low, &High);
    Current = *Context;
    for (Frame = 0; Frame < RTL_LA_MAX_FRAMES; ++Frame)
    {
        Caller = Current;
        if (!RtlpLaStepFrame(&Caller, &Dispatcher.Prefix, &Low, &High))
            break;

        if (Dispatcher.Prefix.LanguageHandler)
        {
            EXCEPTION_DISPOSITION Disposition;

            Dispatcher.Prefix.ContextRecord = &Current;
            Dispatcher.ScopeIndex = 0;
            Disposition = Dispatcher.Prefix.LanguageHandler(ExceptionRecord,
                                                            (PVOID)Dispatcher.Prefix.EstablisherFrame,
                                                            Context,
                                                            &Dispatcher);
            if (Disposition == ExceptionContinueExecution)
            {
                if (ExceptionRecord->ExceptionFlags & EXCEPTION_NONCONTINUABLE)
                    RtlpLaCorruption(STATUS_NONCONTINUABLE_EXCEPTION);
                RtlCallVectoredContinueHandlers(ExceptionRecord, Context);
                return TRUE;
            }
            if (Disposition != ExceptionContinueSearch)
                RtlpLaCorruption(STATUS_INVALID_DISPOSITION);
        }

        if (!RtlpLaCallerValid(&Current, &Caller, Low, High))
            break;
        Current = Caller;
    }
    return FALSE;
}

VOID
NTAPI
RtlRestoreContext(
    _In_ PCONTEXT ContextRecord,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord)
{
    CONTEXT Context = *ContextRecord;
    ULONG_PTR Low, High;

    if (ExceptionRecord && (ExceptionRecord->ExceptionCode == STATUS_LONGJUMP))
    {
        const RTL_LA_JUMP_BUFFER *Jump;
        ULONG Index;

        if (ExceptionRecord->NumberParameters < 1)
            RtlpLaCorruption(STATUS_INVALID_PARAMETER);
        Jump = (const RTL_LA_JUMP_BUFFER *)ExceptionRecord->ExceptionInformation[0];
        Context.Pc = Jump->Ra;
        Context.Ra = Jump->Ra;
        Context.Sp = Jump->Sp;
        Context.Fp = Jump->Fp;
        Context.S0 = Jump->S[0];
        Context.S1 = Jump->S[1];
        Context.S2 = Jump->S[2];
        Context.S3 = Jump->S[3];
        Context.S4 = Jump->S[4];
        Context.S5 = Jump->S[5];
        Context.S6 = Jump->S[6];
        Context.S7 = Jump->S[7];
        Context.S8 = Jump->S[8];
        Context.Fcsr = (ULONG)Jump->Fcsr;
        for (Index = 0; Index < RTL_NUMBER_OF(Jump->F); ++Index)
            Context.F[24 + Index] = Jump->F[Index];
    }

    RtlpLaGetStackLimits(&Low, &High);
    if (!Context.Pc || (Context.Pc & 3) || (Context.Sp & 15) || (Context.Sp < Low) || (Context.Sp > High))
        RtlpLaCorruption(STATUS_INVALID_PARAMETER);
    RtlpLaRestoreContext(&Context);
}

VOID
NTAPI
RtlUnwindEx(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue,
    _Out_ PCONTEXT Context,
    _In_opt_ PUNWIND_HISTORY_TABLE HistoryTable)
{
    RTL_LA_DISPATCHER Dispatcher;
    EXCEPTION_RECORD LocalRecord;
    CONTEXT Caller;
    ULONG_PTR Target = (ULONG_PTR)TargetFrame;
    ULONG_PTR Low, High;
    ULONG Frame;

    if (!Context)
        RtlpLaCorruption(STATUS_INVALID_PARAMETER);
    RtlpLaGetStackLimits(&Low, &High);
    RtlCaptureContext(Context);
    Context->ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
    if (TargetFrame && ((Target < Low) || (Target > High) || !TargetIp || ((ULONG_PTR)TargetIp & 3)))
        RtlpLaCorruption(STATUS_INVALID_UNWIND_TARGET);

    if (!ExceptionRecord)
    {
        RtlZeroMemory(&LocalRecord, sizeof(LocalRecord));
        LocalRecord.ExceptionCode = STATUS_UNWIND;
        LocalRecord.ExceptionAddress = (PVOID)Context->Pc;
        ExceptionRecord = &LocalRecord;
    }
    ExceptionRecord->ExceptionFlags |= EXCEPTION_UNWINDING;
    if (!TargetFrame)
        ExceptionRecord->ExceptionFlags |= EXCEPTION_EXIT_UNWIND;

    for (Frame = 0; Frame < RTL_LA_MAX_FRAMES; ++Frame)
    {
        BOOLEAN AtTarget;

        Caller = *Context;
        if (!RtlpLaStepFrame(&Caller, &Dispatcher.Prefix, &Low, &High))
            break;
        AtTarget = TargetFrame && (Dispatcher.Prefix.EstablisherFrame == Target);
        if (TargetFrame && !AtTarget && (Context->Sp > Target))
            RtlpLaCorruption(STATUS_INVALID_UNWIND_TARGET);

        if (Dispatcher.Prefix.LanguageHandler)
        {
            EXCEPTION_DISPOSITION Disposition;

            if (AtTarget)
                ExceptionRecord->ExceptionFlags |= EXCEPTION_TARGET_UNWIND;
            Dispatcher.Prefix.TargetPc = (ULONG_PTR)TargetIp;
            Dispatcher.Prefix.ContextRecord = Context;
            Dispatcher.Prefix.HistoryTable = HistoryTable;
            Dispatcher.ScopeIndex = 0;
            Disposition = Dispatcher.Prefix.LanguageHandler(ExceptionRecord,
                                                            (PVOID)Dispatcher.Prefix.EstablisherFrame,
                                                            Context,
                                                            &Dispatcher);
            ExceptionRecord->ExceptionFlags &= ~(EXCEPTION_TARGET_UNWIND | EXCEPTION_COLLIDED_UNWIND);
            /* TODO: handle collided unwinds once termination handlers run here */
            if (Disposition != ExceptionContinueSearch)
                RtlpLaCorruption(STATUS_INVALID_DISPOSITION);
        }

        if (AtTarget)
        {
            Context->Pc = (ULONG_PTR)TargetIp;
            Context->A0 = (ULONG_PTR)ReturnValue;
            Context->ContextFlags &= ~CONTEXT_UNWOUND_TO_CALL;
            RtlRestoreContext(Context, ExceptionRecord);
        }

        if (!RtlpLaCallerValid(Context, &Caller, Low, High))
            break;
        *Context = Caller;
    }
    RtlpLaCorruption(TargetFrame ? STATUS_INVALID_UNWIND_TARGET : STATUS_BAD_STACK);
}

VOID
NTAPI
RtlUnwind(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue)
{
    CONTEXT Context;

    RtlUnwindEx(TargetFrame, TargetIp, ExceptionRecord, ReturnValue, &Context, NULL);
}

ULONG
NTAPI
RtlWalkFrameChain(
    _Out_writes_to_(Count, return) PVOID *Callers,
    _In_ ULONG Count,
    _In_ ULONG Flags)
{
    ULONG Skip = Flags >> RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT;
    ULONG Index, Written = 0;
    ULONG_PTR Low, High;
    CONTEXT Context, Caller;

    if (!Callers || !Count || (Flags & 1))
        return 0;

    RtlpLaGetStackLimits(&Low, &High);
    RtlCaptureContext(&Context);
    Context.ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
    for (Index = 0; Index < Count + Skip + 1; ++Index)
    {
        Caller = Context;
        if (!RtlpLaStepFrame(&Caller, NULL, &Low, &High) || !RtlpLaCallerValid(&Context, &Caller, Low, High))
            break;
        Context = Caller;
        if (Index >= Skip + 1)
        {
            Callers[Written++] = (PVOID)Context.Pc;
            if (Written == Count)
                break;
        }
    }
    return Written;
}

VOID
NTAPI
RtlGetCallersAddress(
    _Out_ PVOID *CallersAddress,
    _Out_ PVOID *CallersCaller)
{
    PVOID Callers[2] = {NULL, NULL};

    RtlWalkFrameChain(Callers, RTL_NUMBER_OF(Callers), 1 << RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT);
    if (CallersAddress)
        *CallersAddress = Callers[0];
    if (CallersCaller)
        *CallersCaller = Callers[1];
}

VOID
__cdecl
_local_unwind(
    _In_ PVOID TargetFrame,
    _In_ PVOID TargetIp)
{
    RtlUnwind(TargetFrame, TargetIp, NULL, NULL);
}

BOOLEAN
NTAPI
RtlpGetCurrentProcessorNumberFast(_Out_ PPROCESSOR_NUMBER ProcessorNumber)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    return FALSE;
}

BOOLEAN
NTAPI
RtlpIsProcessorFeaturePresentArch(
    _In_ ULONG ProcessorFeature,
    _Out_ PBOOLEAN Present)
{
    UNREFERENCED_PARAMETER(ProcessorFeature);
    UNREFERENCED_PARAMETER(Present);
    return FALSE;
}
