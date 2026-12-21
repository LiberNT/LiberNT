/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System services put no kernel stack contents in the padding of the structures they return
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define ROUNDS 32

static HANDLE Timer, Mutant, Port, File;

/* Leaves a pattern on this thread's kernel stack: the handles are captured there before the first one is refused */
static
VOID
FillKernelStack(
    UCHAR Pattern)
{
    HANDLE Handles[MAXIMUM_WAIT_OBJECTS];
    LARGE_INTEGER Timeout = { { 0 } };

    RtlFillMemory(Handles, sizeof(Handles), Pattern);
    NtWaitForMultipleObjects(MAXIMUM_WAIT_OBJECTS, Handles, WaitAny, FALSE, &Timeout);
}

static NTSTATUS QueryTimer(PVOID Buffer)
{
    return NtQueryTimer(Timer, TimerBasicInformation, Buffer, sizeof(TIMER_BASIC_INFORMATION), NULL);
}

static NTSTATUS QueryMutant(PVOID Buffer)
{
    return NtQueryMutant(Mutant, MutantBasicInformation, Buffer, sizeof(MUTANT_BASIC_INFORMATION), NULL);
}

static NTSTATUS CancelIoFile(PVOID Buffer)
{
    return NtCancelIoFile(File, Buffer);
}

static NTSTATUS RemoveIoCompletion(PVOID Buffer)
{
    LARGE_INTEGER Timeout = { { 0 } };
    PVOID Key, Context;

    return NtRemoveIoCompletion(Port, &Key, &Context, Buffer, &Timeout);
}

static NTSTATUS RemoveIoCompletionEx(PVOID Buffer)
{
    FILE_IO_COMPLETION_INFORMATION Entry;
    LARGE_INTEGER Timeout = { { 0 } };
    ULONG Removed = 0;
    NTSTATUS Status;

    RtlFillMemory(&Entry, sizeof(Entry), *(PUCHAR)Buffer);
    Status = NtRemoveIoCompletionEx(Port, &Entry, 1, &Removed, &Timeout, FALSE);
    RtlCopyMemory(Buffer, &Entry.IoStatusBlock, sizeof(Entry.IoStatusBlock));
    return Status;
}

static
VOID
TestPadding(
    PCSTR Name,
    NTSTATUS (*Service)(PVOID),
    BOOL Completion,
    ULONG Offset,
    ULONG Length)
{
    ULONG_PTR Buffer[4];
    PUCHAR Bytes = (PUCHAR)Buffer;
    ULONG Round, i, Leaked = 0;
    UCHAR Pattern, Fill, Example = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    for (Round = 0; Round < ROUNDS && NT_SUCCESS(Status); Round++)
    {
        Pattern = (UCHAR)(0x41 + 4 * Round);
        Fill = (UCHAR)~Pattern;
        if (Completion)
        {
            Status = NtSetIoCompletion(Port, NULL, NULL, STATUS_SUCCESS, 0);
            ok(Status == STATUS_SUCCESS, "NtSetIoCompletion returned 0x%lx\n", Status);
        }
        RtlFillMemory(Buffer, sizeof(Buffer), Fill);
        FillKernelStack(Pattern);
        Status = Service(Buffer);
        for (i = Offset; i < Offset + Length; i++)
        {
            /* The service clears these bytes or leaves the caller's own */
            if (Bytes[i] != 0 && Bytes[i] != Fill)
            {
                Leaked++;
                Example = Bytes[i];
            }
        }
    }
    ok(Status == STATUS_SUCCESS, "%s returned 0x%lx\n", Name, Status);
    ok(Leaked == 0, "%s returned %lu foreign bytes in the padding, such as 0x%02x\n", Name, Leaked, Example);
}

START_TEST(QueryPadding)
{
    WCHAR FileName[MAX_PATH];
    NTSTATUS Status;

    Status = NtCreateTimer(&Timer, TIMER_ALL_ACCESS, NULL, NotificationTimer);
    ok(Status == STATUS_SUCCESS, "NtCreateTimer returned 0x%lx\n", Status);
    Status = NtCreateMutant(&Mutant, MUTANT_ALL_ACCESS, NULL, FALSE);
    ok(Status == STATUS_SUCCESS, "NtCreateMutant returned 0x%lx\n", Status);
    Status = NtCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, NULL, 0);
    ok(Status == STATUS_SUCCESS, "NtCreateIoCompletion returned 0x%lx\n", Status);
    GetModuleFileNameW(NULL, FileName, ARRAYSIZE(FileName));
    File = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());

    TestPadding("NtQueryTimer", QueryTimer, FALSE, FIELD_OFFSET(TIMER_BASIC_INFORMATION, SignalState) + 1,
                sizeof(TIMER_BASIC_INFORMATION) - FIELD_OFFSET(TIMER_BASIC_INFORMATION, SignalState) - 1);
    TestPadding("NtQueryMutant", QueryMutant, FALSE, FIELD_OFFSET(MUTANT_BASIC_INFORMATION, AbandonedState) + 1,
                sizeof(MUTANT_BASIC_INFORMATION) - FIELD_OFFSET(MUTANT_BASIC_INFORMATION, AbandonedState) - 1);
    TestPadding("NtCancelIoFile", CancelIoFile, FALSE, sizeof(NTSTATUS), sizeof(PVOID) - sizeof(NTSTATUS));
    TestPadding("NtRemoveIoCompletion", RemoveIoCompletion, TRUE, sizeof(NTSTATUS), sizeof(PVOID) - sizeof(NTSTATUS));
    TestPadding("NtRemoveIoCompletionEx", RemoveIoCompletionEx, TRUE, sizeof(NTSTATUS),
                sizeof(PVOID) - sizeof(NTSTATUS));

    CloseHandle(File);
    NtClose(Port);
    NtClose(Mutant);
    NtClose(Timer);
}
