/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that AllocConsole fails when the console host ends before it answers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <ndk/rtlfuncs.h>

#define WATCHDOG 60000

typedef struct _HOST_RUN
{
    BOOL Finished;
    BOOL HostStarted;
    BOOL HostEnded;
    DWORD ExitCode;
} HOST_RUN;

static
DWORD
AllocConsoleError(VOID)
{
    DWORD Error;

    SetLastError(ERROR_SUCCESS);
    if (AllocConsole())
        return ERROR_SUCCESS;
    Error = GetLastError();
    return Error != ERROR_SUCCESS ? Error : MAXDWORD;
}

static
DWORD
AllocRegularConsole(VOID)
{
    CONSOLE_SCREEN_BUFFER_INFO BufferInfo;
    HANDLE Output;

    if (!AllocConsole())
        return GetLastError();
    Output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    if (Output == INVALID_HANDLE_VALUE || !GetConsoleScreenBufferInfo(Output, &BufferInfo))
        return GetLastError();
    CloseHandle(Output);
    return FreeConsole() ? ERROR_SUCCESS : GetLastError();
}

/* The job reports the console host, because it is the only process that the child starts */
static
BOOL
RunChild(
    _In_ PCWSTR Mode,
    _Out_ HOST_RUN *Run)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = { { { 0 } } };
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT Association;
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Info;
    BOOL ChildEnded = FALSE, Started = FALSE;
    DWORD Message, Id, HostId = 0;
    LPOVERLAPPED Overlapped;
    HANDLE Job, Port;
    ULONG_PTR Key;

    ZeroMemory(Run, sizeof(*Run));
    Job = CreateJobObjectW(NULL, NULL);
    Port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    if (!Job || !Port)
    {
        ok(FALSE, "Creating the job failed, error %lu\n", GetLastError());
        goto Cleanup;
    }
    Association.CompletionKey = Job;
    Association.CompletionPort = Port;
    if (!SetInformationJobObject(Job, JobObjectAssociateCompletionPortInformation, &Association, sizeof(Association)))
    {
        ok(FALSE, "Setting the completion port failed, error %lu\n", GetLastError());
        goto Cleanup;
    }
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)))
    {
        ok(FALSE, "Setting the job limits failed, error %lu\n", GetLastError());
        goto Cleanup;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ConsoleHostStart %ls", Path, Mode);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS | CREATE_SUSPENDED, NULL, NULL,
                        &Startup, &Info))
    {
        skip("CreateProcessW failed, error %lu\n", GetLastError());
        goto Cleanup;
    }
    if (!AssignProcessToJobObject(Job, Info.hProcess))
    {
        skip("AssignProcessToJobObject failed, error %lu\n", GetLastError());
        TerminateProcess(Info.hProcess, 0);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
        goto Cleanup;
    }
    Started = TRUE;
    ResumeThread(Info.hThread);

    while (!ChildEnded || (Run->HostStarted && !Run->HostEnded))
    {
        if (!GetQueuedCompletionStatus(Port, &Message, &Key, &Overlapped, WATCHDOG))
            break;
        Id = PtrToUlong(Overlapped);
        if (Message == JOB_OBJECT_MSG_NEW_PROCESS && Id != Info.dwProcessId && !Run->HostStarted)
        {
            HostId = Id;
            Run->HostStarted = TRUE;
        }
        else if (Message == JOB_OBJECT_MSG_EXIT_PROCESS || Message == JOB_OBJECT_MSG_ABNORMAL_EXIT_PROCESS)
        {
            if (Id == Info.dwProcessId)
                ChildEnded = TRUE;
            else if (Run->HostStarted && Id == HostId)
                Run->HostEnded = TRUE;
        }
    }
    Run->Finished = ChildEnded;
    if (!ChildEnded)
        ok(TerminateJobObject(Job, 0), "Ending the job failed, error %lu\n", GetLastError());
    ok_long(WaitForSingleObject(Info.hProcess, WATCHDOG), WAIT_OBJECT_0);
    GetExitCodeProcess(Info.hProcess, &Run->ExitCode);

    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);

Cleanup:
    if (Port)
        CloseHandle(Port);
    if (Job)
        CloseHandle(Job);
    return Started;
}

/* The host is ended at its first breakpoint, which the loader raises before any code of the host runs */
static
BOOL
RunChildWithKilledHost(
    _Out_ HOST_RUN *Run)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    DWORD Status, HostId = 0;
    HANDLE Host = NULL;
    BOOL Continued = TRUE;

    ZeroMemory(Run, sizeof(*Run));
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ConsoleHostStart killed", Path);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS | DEBUG_PROCESS, NULL, NULL,
                        &Startup, &Info))
    {
        skip("CreateProcessW failed, error %lu\n", GetLastError());
        return FALSE;
    }

    while (Continued && (!Run->Finished || (Run->HostStarted && !Run->HostEnded)))
    {
        if (!WaitForDebugEvent(&Event, WATCHDOG))
            break;
        Status = DBG_CONTINUE;
        switch (Event.dwDebugEventCode)
        {
            case CREATE_PROCESS_DEBUG_EVENT:
                if (Event.dwProcessId != Info.dwProcessId && !Run->HostStarted)
                {
                    HostId = Event.dwProcessId;
                    Host = Event.u.CreateProcessInfo.hProcess;
                    Run->HostStarted = TRUE;
                }
                if (Event.u.CreateProcessInfo.hFile)
                    CloseHandle(Event.u.CreateProcessInfo.hFile);
                break;
            case LOAD_DLL_DEBUG_EVENT:
                if (Event.u.LoadDll.hFile)
                    CloseHandle(Event.u.LoadDll.hFile);
                break;
            case EXCEPTION_DEBUG_EVENT:
                if (Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
                {
                    Status = DBG_EXCEPTION_NOT_HANDLED;
                }
                else if (Run->HostStarted && Event.dwProcessId == HostId)
                {
                    ok(TerminateProcess(Host, 1), "Ending the console host failed, error %lu\n", GetLastError());
                }
                break;
            case EXIT_PROCESS_DEBUG_EVENT:
                if (Event.dwProcessId == Info.dwProcessId)
                {
                    Run->Finished = TRUE;
                    Run->ExitCode = Event.u.ExitProcess.dwExitCode;
                }
                else if (Run->HostStarted && Event.dwProcessId == HostId)
                {
                    Run->HostEnded = TRUE;
                }
                break;
        }
        Continued = ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
        ok(Continued, "Continuing debug event %lu failed, error %lu\n", Event.dwDebugEventCode, GetLastError());
    }
    if (Run->HostStarted && !Run->HostEnded)
        ok(TerminateProcess(Host, 1), "Ending the console host failed, error %lu\n", GetLastError());
    if (Run->HostStarted && (!Run->HostEnded || (!Continued && Event.dwProcessId == HostId)))
        ok(DebugActiveProcessStop(HostId), "Detaching from the console host failed, error %lu\n", GetLastError());
    if (!Run->Finished)
        ok(TerminateProcess(Info.hProcess, 0), "Ending the child failed, error %lu\n", GetLastError());
    if (!Run->Finished || (!Continued && Event.dwProcessId == Info.dwProcessId))
        ok(DebugActiveProcessStop(Info.dwProcessId), "Detaching from the child failed, error %lu\n", GetLastError());
    ok_long(WaitForSingleObject(Info.hProcess, WATCHDOG), WAIT_OBJECT_0);

    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return TRUE;
}

START_TEST(ConsoleHostStart)
{
    char **Arguments;
    HOST_RUN Run;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        if (!strcmp(Arguments[2], "regular"))
            ExitProcess(AllocRegularConsole());
        if (!strcmp(Arguments[2], "missing"))
            RtlInitUnicodeString(&NtCurrentPeb()->ProcessParameters->DesktopInfo,
                                 L"WinSta0\\ConsoleHostStartMissing");
        ExitProcess(AllocConsoleError());
    }

    if (RunChild(L"missing", &Run))
    {
        ok(Run.HostStarted, "No console host was started\n");
        ok(Run.HostEnded, "The console host did not end\n");
        ok(Run.Finished, "AllocConsole still waits for a console host that ended\n");
        if (Run.Finished)
            ok(Run.ExitCode == ERROR_FILE_NOT_FOUND, "AllocConsole ended with error %lu\n", Run.ExitCode);
    }
    if (RunChildWithKilledHost(&Run))
    {
        ok(Run.HostStarted, "No console host was started to be ended\n");
        ok(Run.HostEnded, "The console host is still there\n");
        ok(Run.Finished, "AllocConsole still waits for a console host that never answered\n");
        if (Run.Finished)
        {
            trace("AllocConsole without an answer ended with error %lu\n", Run.ExitCode);
            ok(Run.ExitCode != ERROR_SUCCESS, "AllocConsole succeeded without a console host\n");
        }
    }
    if (RunChild(L"regular", &Run))
    {
        ok(Run.HostStarted, "No regular console host was started\n");
        ok(Run.Finished, "The regular console did not start\n");
        if (Run.Finished)
            ok(Run.ExitCode == ERROR_SUCCESS, "The regular console failed with error %lu\n", Run.ExitCode);
    }
}
