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
AllocConsoleOnMissingDesktop(VOID)
{
    DWORD Error;

    RtlInitUnicodeString(&NtCurrentPeb()->ProcessParameters->DesktopInfo, L"WinSta0\\ConsoleHostStartMissing");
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
    BOOL ChildEnded = FALSE;
    DWORD Message, Id, HostId = 0;
    LPOVERLAPPED Overlapped;
    HANDLE Job, Port;
    ULONG_PTR Key;

    ZeroMemory(Run, sizeof(*Run));
    Job = CreateJobObjectW(NULL, NULL);
    Port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    ok(Job != NULL && Port != NULL, "Creating the job failed, error %lu\n", GetLastError());
    Association.CompletionKey = Job;
    Association.CompletionPort = Port;
    ok(SetInformationJobObject(Job, JobObjectAssociateCompletionPortInformation, &Association, sizeof(Association)),
       "Setting the completion port failed, error %lu\n", GetLastError());
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    ok(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)),
       "Setting the job limits failed, error %lu\n", GetLastError());

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ConsoleHostStart %ls", Path, Mode);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS | CREATE_SUSPENDED, NULL, NULL,
                        &Startup, &Info))
    {
        skip("CreateProcessW failed, error %lu\n", GetLastError());
        CloseHandle(Port);
        CloseHandle(Job);
        return FALSE;
    }
    if (!AssignProcessToJobObject(Job, Info.hProcess))
    {
        skip("AssignProcessToJobObject failed, error %lu\n", GetLastError());
        TerminateProcess(Info.hProcess, 0);
        ChildEnded = TRUE;
    }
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
        TerminateJobObject(Job, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Run->ExitCode);

    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    CloseHandle(Port);
    CloseHandle(Job);
    return TRUE;
}

START_TEST(ConsoleHostStart)
{
    char **Arguments;
    HOST_RUN Run;

    if (winetest_get_mainargs(&Arguments) >= 3)
        ExitProcess(strcmp(Arguments[2], "regular") ? AllocConsoleOnMissingDesktop() : AllocRegularConsole());

    if (RunChild(L"missing", &Run))
    {
        ok(Run.HostStarted, "No console host was started\n");
        ok(Run.HostEnded, "The console host did not end\n");
        ok(Run.Finished, "AllocConsole still waits for a console host that ended\n");
        if (Run.Finished)
            ok(Run.ExitCode == ERROR_FILE_NOT_FOUND, "AllocConsole ended with error %lu\n", Run.ExitCode);
    }
    if (RunChild(L"regular", &Run))
    {
        ok(Run.HostStarted, "No regular console host was started\n");
        ok(Run.Finished, "The regular console did not start\n");
        if (Run.Finished)
            ok(Run.ExitCode == ERROR_SUCCESS, "The regular console failed with error %lu\n", Run.ExitCode);
    }
}
