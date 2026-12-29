/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a process with an unanswered hard error can be terminated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>
#include <ndk/extypes.h>
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>

#ifndef HARDERROR_OVERRIDE_ERRORMODE
#define HARDERROR_OVERRIDE_ERRORMODE 0x10000000
#endif

#define EXIT_ANSWERED   7
#define EXIT_TERMINATED 0x4c4e54
#define BOX_LIFETIME    8000
#define HANG_GUARD      4000

static VOID
RaiseUnanswered(VOID)
{
    UNICODE_STRING Text = RTL_CONSTANT_STRING(L"This box belongs to a process that is being terminated");
    UNICODE_STRING Caption = RTL_CONSTANT_STRING(L"LiberNT hard error test");
    ULONG_PTR Parameters[4] = { (ULONG_PTR)&Text, (ULONG_PTR)&Caption, MB_OK, BOX_LIFETIME };
    ULONG Response;

    NtRaiseHardError(STATUS_SERVICE_NOTIFICATION | HARDERROR_OVERRIDE_ERRORMODE,
                     ARRAYSIZE(Parameters), 3, Parameters, OptionOk, &Response);
    ExitProcess(EXIT_ANSWERED);
}

static BOOL
IsWaitingForReply(DWORD ProcessId, DWORD ThreadId)
{
    PSYSTEM_PROCESS_INFORMATION Process;
    ULONG Size = 0x40000, i;
    BOOL Found = FALSE;
    NTSTATUS Status;
    PBYTE Buffer;

    for (;;)
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Buffer) return FALSE;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH) break;
        HeapFree(GetProcessHeap(), 0, Buffer);
        Size *= 2;
    }

    for (Process = (PSYSTEM_PROCESS_INFORMATION)Buffer; NT_SUCCESS(Status);
         Process = (PSYSTEM_PROCESS_INFORMATION)((PBYTE)Process + Process->NextEntryOffset))
    {
        PSYSTEM_THREAD_INFORMATION Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);

        if (Process->UniqueProcessId == UlongToHandle(ProcessId))
        {
            for (i = 0; i < Process->NumberOfThreads; i++)
            {
                if (Threads[i].ClientId.UniqueThread == UlongToHandle(ThreadId))
                    Found = Threads[i].ThreadState == Waiting && Threads[i].WaitReason == WrLpcReply;
            }
            break;
        }
        if (Process->NextEntryOffset == 0) break;
    }

    HeapFree(GetProcessHeap(), 0, Buffer);
    return Found;
}

START_TEST(HardErrorTerminate)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Child;
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 40];
    DWORD Code = 0;
    HANDLE Raising, Handles[2];
    PCHAR *Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Raising = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"LntHardErrorRaising");
        SetEvent(Raising);
        RaiseUnanswered();
        return;
    }

    Raising = CreateEventW(NULL, TRUE, FALSE, L"LntHardErrorRaising");
    ok(Raising != NULL, "Error %lu\n", GetLastError());
    if (!Raising) return;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" HardErrorTerminate child", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Child))
    {
        ok(FALSE, "Error %lu\n", GetLastError());
        CloseHandle(Raising);
        return;
    }

    Handles[0] = Raising;
    Handles[1] = Child.hProcess;
    ok(WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0, "The child ended early\n");

    while (WaitForSingleObject(Child.hProcess, 0) == WAIT_TIMEOUT &&
           !IsWaitingForReply(Child.dwProcessId, Child.dwThreadId))
    {
        SwitchToThread();
    }
    ok(WaitForSingleObject(Child.hProcess, 0) == WAIT_TIMEOUT, "The hard error did not wait for an answer\n");

    ok(TerminateProcess(Child.hProcess, EXIT_TERMINATED), "Error %lu\n", GetLastError());
    ok(WaitForSingleObject(Child.hProcess, HANG_GUARD) == WAIT_OBJECT_0,
       "The process is still there after it was terminated\n");
    ok(GetExitCodeProcess(Child.hProcess, &Code) && Code == EXIT_TERMINATED, "Exit code 0x%lx\n", Code);

    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
    CloseHandle(Raising);
}
