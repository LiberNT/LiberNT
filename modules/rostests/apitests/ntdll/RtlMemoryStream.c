/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the memory stream exports and RtlCopyMappedMemory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define STREAM_NOT_IMPLEMENTED ((HRESULT)0x80004001L)
#define FILL 0x5A

typedef HRESULT (NTAPI *STREAM_CALL)(PVOID, PVOID, ULONG_PTR, PVOID, PVOID);
typedef VOID (NTAPI *STREAM_VOID)(PVOID);
typedef ULONG (NTAPI *STREAM_COUNT)(PVOID);

static ULONG RaisedParameters;
static NTSTATUS RaisedStatus;

static
BOOL
IsFilled(const VOID *Buffer, SIZE_T Size)
{
    const UCHAR *Bytes = Buffer;
    SIZE_T Index;

    for (Index = 0; Index < Size; Index++)
    {
        if (Bytes[Index] != FILL)
            return FALSE;
    }
    return TRUE;
}

START_TEST(RtlMemoryStream)
{
    static const PCSTR Initializers[] =
    {
        "RtlInitMemoryStream", "RtlInitOutOfProcessMemoryStream", "RtlFinalReleaseOutOfProcessMemoryStream",
    };
    static const PCSTR Counters[] = { "RtlAddRefMemoryStream", "RtlReleaseMemoryStream" };
    static const PCSTR Calls[] =
    {
        "RtlQueryInterfaceMemoryStream", "RtlReadMemoryStream", "RtlReadOutOfProcessMemoryStream",
        "RtlSeekMemoryStream", "RtlCopyMemoryStreamTo", "RtlCopyOutOfProcessMemoryStreamTo",
        "RtlStatMemoryStream", "RtlWriteMemoryStream", "RtlSetMemoryStreamSize", "RtlCommitMemoryStream",
        "RtlRevertMemoryStream", "RtlCloneMemoryStream", "RtlLockMemoryStreamRegion",
        "RtlUnlockMemoryStreamRegion",
    };
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    ULONG_PTR Stream[32], Output[96];
    PVOID Routine;
    ULONG Index;

    memset(Stream, FILL, sizeof(Stream));
    memset(Output, FILL, sizeof(Output));

    for (Index = 0; Index < RTL_NUMBER_OF(Initializers); Index++)
    {
        Routine = (PVOID)GetProcAddress(Ntdll, Initializers[Index]);
        ok(Routine != NULL, "%s is not exported\n", Initializers[Index]);
        if (!Routine || !IsFilled(Stream, sizeof(Stream)))
            continue;
        ((STREAM_VOID)Routine)(Stream);
        ok(IsFilled(Stream, sizeof(Stream)), "%s changed the stream\n", Initializers[Index]);
    }
    if (!IsFilled(Stream, sizeof(Stream)))
    {
        skip("the streams are implemented\n");
        return;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Counters); Index++)
    {
        Routine = (PVOID)GetProcAddress(Ntdll, Counters[Index]);
        ok(Routine != NULL, "%s is not exported\n", Counters[Index]);
        if (!Routine)
            continue;
        ok_int(((STREAM_COUNT)Routine)(Stream), 0);
        ok(IsFilled(Stream, sizeof(Stream)), "%s changed the stream\n", Counters[Index]);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Calls); Index++)
    {
        HRESULT Result;

        Routine = (PVOID)GetProcAddress(Ntdll, Calls[Index]);
        ok(Routine != NULL, "%s is not exported\n", Calls[Index]);
        if (!Routine)
            continue;
        Result = ((STREAM_CALL)Routine)(Stream, &Output[0], 4, &Output[32], &Output[64]);
        ok(Result == STREAM_NOT_IMPLEMENTED, "%s returned %lx\n", Calls[Index], Result);
        ok(IsFilled(Stream, sizeof(Stream)), "%s changed the stream\n", Calls[Index]);
        ok(IsFilled(Output, sizeof(Output)), "%s wrote output\n", Calls[Index]);
    }
}

static
LONG
CALLBACK
TurnIntoPageError(PEXCEPTION_POINTERS Pointers)
{
    PEXCEPTION_RECORD Record = Pointers->ExceptionRecord;

    if (Record->ExceptionCode == STATUS_ACCESS_VIOLATION)
    {
        Record->ExceptionCode = STATUS_IN_PAGE_ERROR;
        Record->NumberParameters = RaisedParameters;
        Record->ExceptionInformation[2] = (ULONG_PTR)RaisedStatus;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

START_TEST(RtlCopyMappedMemoryError)
{
    NTSTATUS (NTAPI *pRtlCopyMappedMemory)(PVOID, const VOID *, SIZE_T);
    UCHAR Buffer[8];
    PVOID Handler;

    pRtlCopyMappedMemory = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlCopyMappedMemory");
    if (!pRtlCopyMappedMemory)
    {
        skip("RtlCopyMappedMemory is not exported\n");
        return;
    }

    Handler = AddVectoredExceptionHandler(1, TurnIntoPageError);
    ok(Handler != NULL, "no handler\n");
    if (!Handler)
        return;

    RaisedParameters = 3;
    RaisedStatus = STATUS_FILE_CLOSED;
    ok_ntstatus(pRtlCopyMappedMemory(Buffer, (PVOID)8, 4), STATUS_FILE_CLOSED);
    RaisedStatus = STATUS_DISK_CORRUPT_ERROR;
    ok_ntstatus(pRtlCopyMappedMemory(Buffer, (PVOID)8, 4), STATUS_DISK_CORRUPT_ERROR);
    RaisedParameters = 2;
    ok_ntstatus(pRtlCopyMappedMemory(Buffer, (PVOID)8, 4), STATUS_IN_PAGE_ERROR);

    RemoveVectoredExceptionHandler(Handler);
}
