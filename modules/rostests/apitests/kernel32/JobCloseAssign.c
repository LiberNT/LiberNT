/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test process creation inside a job whose last handle is closed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(JobCloseAssign)
{
    WCHAR Shell[MAX_PATH];
    WCHAR CommandLine[] = L"cmd.exe /c cmd.exe /c exit 7";
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    HANDLE Job;
    BOOL InJob;
    DWORD ExitCode;

    GetSystemDirectoryW(Shell, ARRAYSIZE(Shell));
    StringCchCatW(Shell, ARRAYSIZE(Shell), L"\\cmd.exe");

    Job = CreateJobObjectW(NULL, NULL);
    ok(Job != NULL, "CreateJobObjectW failed: %lu\n", GetLastError());
    if (!Job)
        return;

    if (!CreateProcessW(Shell, CommandLine, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcessW failed: %lu\n", GetLastError());
        CloseHandle(Job);
        return;
    }

    ok(AssignProcessToJobObject(Job, ProcessInfo.hProcess), "AssignProcessToJobObject failed: %lu\n", GetLastError());
    ok(CloseHandle(Job), "CloseHandle failed: %lu\n", GetLastError());

    InJob = FALSE;
    ok(IsProcessInJob(ProcessInfo.hProcess, NULL, &InJob), "IsProcessInJob failed: %lu\n", GetLastError());
    ok(InJob, "The process left the job when its last handle was closed\n");

    ResumeThread(ProcessInfo.hThread);
    ok_int(WaitForSingleObject(ProcessInfo.hProcess, 5000), WAIT_OBJECT_0);
    ExitCode = 0xdeadbeef;
    ok(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode), "GetExitCodeProcess failed: %lu\n", GetLastError());
    ok(ExitCode == 7, "A process in the job could not create a child: exit code %lu\n", ExitCode);

    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}
