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
#define CHILD_TIMEOUT 90000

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

static VOID
RunChild(VOID)
{
    HANDLE Read, Write, Thread;
    DWORD Total = 0;
    BOOL Success;

    Success = CreatePipe(&Read, &Write, NULL, WRITES * MESSAGE_SIZE);
    ok(Success, "CreatePipe failed, error %lu\n", GetLastError());
    if (!Success)
        return;
    Thread = CreateThread(NULL, 0, ReaderThread, Read, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (!Thread)
        return;
    Success = SetThreadAffinityMask(GetCurrentThread(), 1) && SetThreadAffinityMask(Thread, 2);
    ok(Success, "SetThreadAffinityMask failed, error %lu\n", GetLastError());
    if (!Success)
        return;
    Success = ResumeThread(Thread) == 1;
    ok(Success, "ResumeThread failed, error %lu\n", GetLastError());
    if (!Success)
        return;

    WriteMessages(Write);

    CloseHandle(Write);
    Success = WaitForSingleObject(Thread, READER_TIMEOUT) == WAIT_OBJECT_0;
    ok(Success, "the reader did not end\n");
    if (!Success)
        return;
    ok(GetExitCodeThread(Thread, &Total), "GetExitCodeThread failed, error %lu\n", GetLastError());
    ok(Total == WRITES * MESSAGE_SIZE, "read %lu bytes\n", Total);
}

START_TEST(PipeWriterSwitches)
{
    WCHAR Program[MAX_PATH], CommandLine[MAX_PATH + 40];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION Child;
    SYSTEM_INFO Info;
    CHAR **Arguments;
    DWORD Length;
    BOOL Success;

    if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "child"))
    {
        RunChild();
        return;
    }

    GetSystemInfo(&Info);
    if (Info.dwNumberOfProcessors < 2)
    {
        skip("The reader and the writer need a processor each\n");
        return;
    }

    Length = GetModuleFileNameW(NULL, Program, _countof(Program));
    Success = Length != 0 && Length < _countof(Program);
    ok(Success, "GetModuleFileNameW gave %lu, error %lu\n", Length, GetLastError());
    if (!Success)
        return;
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" PipeWriterSwitches child", Program);
    Success = CreateProcessW(Program, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &Child);
    ok(Success, "CreateProcessW failed, error %lu\n", GetLastError());
    if (!Success)
        return;

    Success = WaitForSingleObject(Child.hProcess, CHILD_TIMEOUT) == WAIT_OBJECT_0;
    ok(Success, "the child did not end\n");
    if (Success)
        winetest_wait_child_process(Child.hProcess);
    else
        ok(TerminateProcess(Child.hProcess, 1), "TerminateProcess failed, error %lu\n", GetLastError());
    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
}
