/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the WaitForInputIdle timeout for a process that has not started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>
#include "waitidle.h"

static VOID
TestIdleSteps(VOID)
{
    static const DWORD Expected[] = { WAIT_TIMEOUT, WAIT_TIMEOUT, WAIT_TIMEOUT, 0, 0, 0 };
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Path[MAX_PATH], *Slash;
    HANDLE Step, Wait[2];
    DWORD Result;
    UINT i;

    C_ASSERT(ARRAYSIZE(Expected) == ARRAYSIZE(WAITIDLE_STEPS) - 1);

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Slash = wcsrchr(Path, L'\\');
    if (!Slash || FAILED(StringCchCopyW(Slash + 1, ARRAYSIZE(Path) - (Slash + 1 - Path), L"user32_apitest_waitidle.exe")))
    {
        ok(FALSE, "No path for the helper process\n");
        return;
    }

    Step = CreateEventW(NULL, FALSE, FALSE, WAITIDLE_STEP_EVENT);
    Wait[0] = CreateEventW(NULL, FALSE, FALSE, WAITIDLE_DONE_EVENT);
    if (!Step || !Wait[0])
    {
        ok(FALSE, "CreateEventW failed: %lu\n", GetLastError());
        if (Wait[0])
            CloseHandle(Wait[0]);
        if (Step)
            CloseHandle(Step);
        return;
    }
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(FALSE, "CreateProcessW(%ls) failed: %lu\n", Path, GetLastError());
        CloseHandle(Wait[0]);
        CloseHandle(Step);
        return;
    }
    Wait[1] = ProcessInfo.hProcess;

    for (i = 0; i < ARRAYSIZE(Expected); i++)
    {
        SetEvent(Step);
        if (wcschr(WAITIDLE_BLOCKING_STEPS, WAITIDLE_STEPS[i]))
        {
            Result = WaitForInputIdle(ProcessInfo.hProcess, INFINITE);
            ok(Result == 0, "Step %u: WaitForInputIdle returned 0x%lx for the blocked process\n", i, Result);
            ok(PostThreadMessageW(ProcessInfo.dwThreadId, WAITIDLE_RELEASE, 0, 0),
               "Step %u: PostThreadMessageW failed: %lu\n", i, GetLastError());
        }
        Result = WaitForMultipleObjects(ARRAYSIZE(Wait), Wait, FALSE, INFINITE);
        ok(Result == WAIT_OBJECT_0, "Step %u: the helper process ended early\n", i);
        if (Result != WAIT_OBJECT_0)
            break;
        Result = WaitForInputIdle(ProcessInfo.hProcess, 0);
        ok(Result == Expected[i], "Step %u: WaitForInputIdle returned 0x%lx, expected 0x%lx\n", i, Result, Expected[i]);
    }

    SetEvent(Step);
    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    CloseHandle(Wait[0]);
    CloseHandle(Step);
}

static VOID
TestNotStarted(VOID)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Path[MAX_PATH];
    DWORD Result;
    UINT Length;

    Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    ok(Length != 0 && Length < ARRAYSIZE(Path) - 16, "GetSystemDirectoryW returned %u\n", Length);
    if (Length == 0 || Length >= ARRAYSIZE(Path) - 16)
        return;
    wcscat(Path, L"\\notepad.exe");

    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        skip("CreateProcessW(%ls) failed with %lu\n", Path, GetLastError());
        return;
    }

    Result = WaitForInputIdle(ProcessInfo.hProcess, 500);
    ok(Result == WAIT_TIMEOUT, "WaitForInputIdle returned 0x%lx, error %lu\n", Result, GetLastError());
    /* TODO: that WaitForInputIdle waits its whole timeout needs a non-timing check */

    TerminateProcess(ProcessInfo.hProcess, 0);
    WaitForSingleObject(ProcessInfo.hProcess, 5000);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

START_TEST(WaitForInputIdle)
{
    TestNotStarted();
    TestIdleSteps();
}
