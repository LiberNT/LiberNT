/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how often the writer of a pipe has to wait for the thread that reads it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WRITES 20000
#define MESSAGE_SIZE 14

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

START_TEST(PipeWriterSwitches)
{
    static const CHAR Message[MESSAGE_SIZE] = "0123456789abc";
    HANDLE Read, Write, Thread;
    ULONG Before = 0, After = 0;
    DWORD Written, Total = 0;
    SYSTEM_INFO Info;
    ULONG i;

    GetSystemInfo(&Info);
    if (Info.dwNumberOfProcessors < 2)
    {
        skip("The reader and the writer need a processor each\n");
        return;
    }

    /* The buffer takes everything, so only the locks of the pipe can make the writer wait */
    ok(CreatePipe(&Read, &Write, NULL, WRITES * MESSAGE_SIZE), "error %lu\n", GetLastError());
    Thread = CreateThread(NULL, 0, ReaderThread, Read, 0, NULL);
    ok(Thread != NULL, "error %lu\n", GetLastError());
    SetThreadAffinityMask(GetCurrentThread(), 1);
    SetThreadAffinityMask(Thread, 2);

    ok(GetSwitches(&Before), "the writer was not found\n");
    for (i = 0; i < WRITES; i++)
    {
        if (!WriteFile(Write, Message, sizeof(Message), &Written, NULL) || Written != sizeof(Message))
            break;
    }
    ok(GetSwitches(&After), "the writer was not found\n");
    ok(i == WRITES, "write %lu failed with error %lu\n", i, GetLastError());

    CloseHandle(Write);
    ok(WaitForSingleObject(Thread, 30000) == WAIT_OBJECT_0, "the reader did not finish\n");
    GetExitCodeThread(Thread, &Total);
    ok(Total == WRITES * MESSAGE_SIZE, "read %lu bytes\n", Total);

    trace("the writer waited %lu times in %u writes\n", After - Before, WRITES);
    ok(After - Before < WRITES / 10, "the writer waited %lu times in %u writes\n", After - Before, WRITES);

    CloseHandle(Thread);
    CloseHandle(Read);
}
