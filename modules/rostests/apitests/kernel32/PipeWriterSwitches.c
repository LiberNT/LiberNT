/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how often the writer of a pipe has to wait for the thread that reads it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WRITES 20000
#define MESSAGE_SIZE 14
#define READER_TIMEOUT 30000

static DWORD WINAPI
ReaderThread(PVOID Parameter)
{
    HANDLE Pipe = Parameter;
    DWORD Total = 0, Got;
    CHAR Buffer[4096];

    while (Total < WRITES * MESSAGE_SIZE && ReadFile(Pipe, Buffer, sizeof(Buffer), &Got, NULL))
        Total += Got;
    return Total;
}

static BOOL
GetSwitches(ULONG *Switches)
{
    static ULONG Size = 0x40000;
    SYSTEM_PROCESS_INFORMATION *Process;
    PVOID Buffer;
    NTSTATUS Status;
    BOOL Found = FALSE;
    ULONG i;

    for (;;)
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Buffer)
            return FALSE;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        HeapFree(GetProcessHeap(), 0, Buffer);
        Size *= 2;
    }

    for (Process = Buffer; NT_SUCCESS(Status) && !Found; Process = (PVOID)((PUCHAR)Process + Process->NextEntryOffset))
    {
        const SYSTEM_THREAD_INFORMATION *Threads = (const SYSTEM_THREAD_INFORMATION *)(Process + 1);

        if (HandleToUlong(Process->UniqueProcessId) == GetCurrentProcessId())
        {
            for (i = 0; i < Process->NumberOfThreads && !Found; i++)
            {
                Found = HandleToUlong(Threads[i].ClientId.UniqueThread) == GetCurrentThreadId();
                if (Found)
                    *Switches = Threads[i].ContextSwitches;
            }
        }
        if (!Process->NextEntryOffset)
            break;
    }

    HeapFree(GetProcessHeap(), 0, Buffer);
    return Found;
}

static VOID
WriteMessages(HANDLE Write)
{
    static const CHAR Message[MESSAGE_SIZE] = "0123456789abc";
    ULONG Before = 0, After = 0, i;
    DWORD Written;

    ok(GetSwitches(&Before), "the writer was not found\n");
    for (i = 0; i < WRITES; i++)
    {
        if (!WriteFile(Write, Message, sizeof(Message), &Written, NULL) || Written != sizeof(Message))
            break;
    }
    ok(i == WRITES, "write %lu failed with error %lu\n", i, GetLastError());
    ok(GetSwitches(&After), "the writer was not found\n");

    trace("the writer waited %lu times in %u writes\n", After - Before, WRITES);
    ok(After - Before < WRITES / 2, "the writer waited %lu times in %u writes\n", After - Before, WRITES);
}

START_TEST(PipeWriterSwitches)
{
    HANDLE Read = NULL, Write = NULL, Thread;
    BOOL Ready, Resumed, Ended;
    DWORD_PTR Affinity;
    DWORD Total = 0;
    SYSTEM_INFO Info;

    GetSystemInfo(&Info);
    if (Info.dwNumberOfProcessors < 2)
    {
        skip("The reader and the writer need a processor each\n");
        return;
    }

    Ready = CreatePipe(&Read, &Write, NULL, WRITES * MESSAGE_SIZE);
    ok(Ready, "error %lu\n", GetLastError());
    if (!Ready)
        return;
    Thread = CreateThread(NULL, 0, ReaderThread, Read, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "error %lu\n", GetLastError());
    if (!Thread)
    {
        CloseHandle(Write);
        CloseHandle(Read);
        return;
    }
    Affinity = SetThreadAffinityMask(GetCurrentThread(), 1);
    Ready = Affinity != 0;
    ok(Ready, "error %lu\n", GetLastError());
    if (Ready)
    {
        Ready = SetThreadAffinityMask(Thread, 2) != 0;
        ok(Ready, "error %lu\n", GetLastError());
    }
    Resumed = ResumeThread(Thread) == 1;
    ok(Resumed, "error %lu\n", GetLastError());
    if (!Resumed)
        TerminateThread(Thread, 0);
    else if (Ready)
        WriteMessages(Write);

    CloseHandle(Write);
    Ended = WaitForSingleObject(Thread, READER_TIMEOUT) == WAIT_OBJECT_0;
    ok(Ended, "the reader did not end\n");
    if (!Ended)
    {
        CancelSynchronousIo(Thread);
        Ended = WaitForSingleObject(Thread, READER_TIMEOUT) == WAIT_OBJECT_0;
    }
    if (Ended)
    {
        ok(GetExitCodeThread(Thread, &Total), "error %lu\n", GetLastError());
        ok(Total == (Ready && Resumed ? WRITES * MESSAGE_SIZE : 0), "read %lu bytes\n", Total);
        CloseHandle(Read);
    }
    CloseHandle(Thread);
    if (Affinity)
        ok(SetThreadAffinityMask(GetCurrentThread(), Affinity) != 0, "error %lu\n", GetLastError());
}
