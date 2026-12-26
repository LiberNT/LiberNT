/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Search LoongArch64 user exception filters before unwinding termination scopes
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <ntdll.h>
#include <setjmp.h>
#include <pseh/pseh2.h>

BOOLEAN NTAPI RtlCallVectoredExceptionHandlers(PEXCEPTION_RECORD, PCONTEXT);
VOID NTAPI RtlCallVectoredContinueHandlers(PEXCEPTION_RECORD, PCONTEXT);
VOID NTAPI RtlpGetStackLimits(PULONG_PTR, PULONG_PTR);

C_ASSERT(sizeof(((_SEH2Frame *)0)->Jump) == sizeof(_JUMP_BUFFER));
C_ASSERT(FIELD_OFFSET(NT_TIB, ExceptionList) == 0);

static
EXCEPTION_DISPOSITION
RtlpSearchFilters(PEXCEPTION_RECORD Record, PCONTEXT Context, PVOID EstablisherFrame)
{
    EXCEPTION_POINTERS Info = {Record, Context};
    _SEH2Frame *Frame;
    ULONG_PTR Low, High, Remaining;

    RtlpGetStackLimits(&Low, &High);
    if (Low >= High || High - Low < sizeof(*Frame))
        return ExceptionContinueSearch;

    Remaining = (High - Low) / sizeof(*Frame);
    for (Frame = *_SEH2Head(); Frame; Frame = Frame->Previous)
    {
        LONG Result;
        if (!Remaining-- || (ULONG_PTR)Frame % __alignof__(*Frame) ||
            (ULONG_PTR)Frame < Low || (ULONG_PTR)Frame > High - sizeof(*Frame) ||
            Frame->Jump[2] < Low || Frame->Jump[2] > (ULONG_PTR)Frame || (Frame->Jump[2] & 15))
        {
            Record->ExceptionFlags |= EXCEPTION_STACK_INVALID;
            return ExceptionContinueSearch;
        }
        Low = Frame->Jump[2];
        if (EstablisherFrame && (PVOID)Frame->Jump[2] != EstablisherFrame)
            continue;
        if (!Frame->Filter)
            continue;
        Result = Frame->Filter(&Info, Record->ExceptionCode);
        if (Result > 0)
            _SEH2Transfer(Frame, Record->ExceptionCode);
        if (Result < 0)
            return ExceptionContinueExecution;
    }
    return ExceptionContinueSearch;
}

EXCEPTION_DISPOSITION
__cdecl
__C_specific_handler(PEXCEPTION_RECORD Record, PVOID Frame, PCONTEXT Context, PDISPATCHER_CONTEXT Dispatcher)
{
    UNREFERENCED_PARAMETER(Dispatcher);
    if (!Frame || (Record->ExceptionFlags & EXCEPTION_UNWIND))
        return ExceptionContinueSearch;
    return RtlpSearchFilters(Record, Context, Frame);
}

BOOLEAN
NTAPI
RtlDispatchException(PEXCEPTION_RECORD Record, PCONTEXT Context)
{
    if (!RtlCallVectoredExceptionHandlers(Record, Context) &&
        RtlpSearchFilters(Record, Context, NULL) != ExceptionContinueExecution)
        return FALSE;

    if (Record->ExceptionFlags & EXCEPTION_NONCONTINUABLE)
        RtlRaiseStatus(STATUS_NONCONTINUABLE_EXCEPTION);
    RtlCallVectoredContinueHandlers(Record, Context);
    return TRUE;
}
