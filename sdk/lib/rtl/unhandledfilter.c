/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reports on exceptions that no handler took
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <ndk/ldrfuncs.h>

#define NDEBUG
#include <debug.h>

#define REPORTED_FRAMES 32

PRTLP_UNHANDLED_EXCEPTION_FILTER RtlpUnhandledExceptionFilter;

static
VOID
RtlpReportAddress(
    _In_ PCSTR Label,
    _In_ PVOID Address)
{
    static UNICODE_STRING Unknown = RTL_CONSTANT_STRING(L"unknown");
    PUNICODE_STRING Name = &Unknown;
    PLDR_DATA_TABLE_ENTRY Module;
    PVOID Base = NULL;

    if (NT_SUCCESS(LdrFindEntryForAddress(Address, &Module)))
    {
        Name = &Module->BaseDllName;
        Base = Module->DllBase;
    }
    DbgPrint("%s<%wZ:%Ix> (%p)\n", Label, Name, (ULONG_PTR)Address - (ULONG_PTR)Base, Address);
}

static
VOID
RtlpReportException(
    _In_ PEXCEPTION_RECORD Record,
    _In_opt_ PCSTR Function)
{
    PVOID Frames[REPORTED_FRAMES];
    ULONG Count, Index;

    DbgPrint("Unhandled exception 0x%08lx in process %p%s%s\n",
             Record->ExceptionCode,
             NtCurrentTeb()->ClientId.UniqueProcess,
             Function != NULL ? ", seen by " : "",
             Function != NULL ? Function : "");
    RtlpReportAddress("at ", Record->ExceptionAddress);

    if (Record->ExceptionCode == STATUS_ACCESS_VIOLATION && Record->NumberParameters >= 2)
    {
        DbgPrint("It tried to %s address %p\n",
                 Record->ExceptionInformation[0] == EXCEPTION_WRITE_FAULT ? "write to" :
                 Record->ExceptionInformation[0] == EXCEPTION_EXECUTE_FAULT ? "run" : "read",
                 (PVOID)Record->ExceptionInformation[1]);
    }

    Count = RtlWalkFrameChain(Frames, RTL_NUMBER_OF(Frames), 0);
    for (Index = 0; Index < Count; Index++)
        RtlpReportAddress("  ", Frames[Index]);
}

LONG
NTAPI
RtlUnhandledExceptionFilter2(
    _In_ PEXCEPTION_POINTERS ExceptionInfo,
    _In_ PCSTR Function)
{
    PEXCEPTION_RECORD Record = ExceptionInfo->ExceptionRecord;

    RtlpReportException(Record, Function);
    if (RtlpCheckForActiveDebugger())
        DbgBreakPoint();

    /* The wait that raised this one starts over */
    if (Record->ExceptionCode == STATUS_POSSIBLE_DEADLOCK)
        return EXCEPTION_CONTINUE_EXECUTION;
    return EXCEPTION_CONTINUE_SEARCH;
}

LONG
NTAPI
RtlUnhandledExceptionFilter(
    _In_ PEXCEPTION_POINTERS ExceptionInfo)
{
    return RtlUnhandledExceptionFilter2(ExceptionInfo, NULL);
}

VOID
NTAPI
RtlSetUnhandledExceptionFilter(
    _In_ PRTLP_UNHANDLED_EXCEPTION_FILTER TopLevelExceptionFilter)
{
    RtlpUnhandledExceptionFilter = RtlEncodePointer(TopLevelExceptionFilter);
}
