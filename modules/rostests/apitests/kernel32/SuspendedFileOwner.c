/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread stopped or ended inside a synchronous request does not keep the file from other threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/psfuncs.h>

typedef struct
{
    HANDLE Pipe;
    char Byte;
    DWORD Count;
    BOOL Result;
} READER;

static DWORD WINAPI Reader(PVOID Parameter)
{
    READER *Read = Parameter;

    Read->Result = ReadFile(Read->Pipe, &Read->Byte, 1, &Read->Count, NULL);
    return 0;
}

static HANDLE StartBlockedReader(READER *Read)
{
    HANDLE Thread = CreateThread(NULL, 0, Reader, Read, 0, NULL);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Pending = FALSE;

    ok(Thread != NULL, "CreateThread: %lu\n", GetLastError());
    while (Thread != NULL && NT_SUCCESS(Status) && !Pending)
    {
        Status = NtQueryInformationThread(Thread, ThreadIsIoPending, &Pending, sizeof(Pending), NULL);
        SwitchToThread();
    }
    ok_ntstatus(Status, STATUS_SUCCESS);
    return Thread;
}

static void TestOwner(BOOL Terminate)
{
    READER First = {0}, Second = {0};
    CONTEXT Context = {0};
    HANDLE Read, Write, Owner, Other;
    DWORD Written;

    ok(CreatePipe(&Read, &Write, NULL, 0), "CreatePipe: %lu\n", GetLastError());
    First.Pipe = Second.Pipe = Read;
    Owner = StartBlockedReader(&First);
    if (Terminate)
    {
        ok(TerminateThread(Owner, 7), "TerminateThread: %lu\n", GetLastError());
        ok(WaitForSingleObject(Owner, INFINITE) == WAIT_OBJECT_0, "The reader did not end\n");
    }
    else
    {
        ok(SuspendThread(Owner) == 0, "SuspendThread: %lu\n", GetLastError());
        Context.ContextFlags = CONTEXT_CONTROL;
        ok(GetThreadContext(Owner, &Context), "GetThreadContext: %lu\n", GetLastError());
    }

    ok(WriteFile(Write, "xy", 2, &Written, NULL) && Written == 2, "WriteFile: %lu\n", GetLastError());
    Other = CreateThread(NULL, 0, Reader, &Second, 0, NULL);
    ok(WaitForSingleObject(Other, INFINITE) == WAIT_OBJECT_0, "The second reader did not end\n");
    ok(Second.Result && Second.Count == 1, "The second reader got %d, %lu bytes\n", Second.Result, Second.Count);
    ok(Second.Byte == (Terminate ? 'x' : 'y'), "The second reader got '%c'\n", Second.Byte);

    if (!Terminate)
    {
        ok(First.Count == 0, "The suspended reader went on\n");
        ok(ResumeThread(Owner) == 1, "ResumeThread: %lu\n", GetLastError());
        ok(WaitForSingleObject(Owner, INFINITE) == WAIT_OBJECT_0, "The first reader did not end\n");
        ok(First.Result && First.Count == 1 && First.Byte == 'x', "The first reader got %d, %lu bytes, '%c'\n",
           First.Result, First.Count, First.Byte);
    }
    CloseHandle(Other);
    CloseHandle(Owner);
    CloseHandle(Read);
    CloseHandle(Write);
}

START_TEST(SuspendedFileOwner)
{
    TestOwner(TRUE);
    TestOwner(FALSE);
}
