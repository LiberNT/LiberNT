/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the WaitForInputIdle timeout for a process that has not started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>
#include "waitidle.h"

typedef enum _IDLE_FAULT
{
    NoFault,
    StepSignalFault,
    ReleasePostFault
} IDLE_FAULT;

static BOOL
RunIdleStep(
    _In_ UINT Step,
    _In_ HANDLE StepEvent,
    _In_ HANDLE DoneEvent,
    _In_ const PROCESS_INFORMATION *Helper,
    _In_ DWORD ReleaseThreadId,
    _In_ IDLE_FAULT Fault)
{
    HANDLE Wait[] = { DoneEvent, Helper->hProcess };
    DWORD Result, Error, ExitCode = 0;
    BOOL Ret;

    SetLastError(ERROR_SUCCESS);
    Ret = SetEvent(StepEvent);
    Error = GetLastError();
    if (Fault == StepSignalFault)
        ok(!Ret && Error == ERROR_ACCESS_DENIED, "Step %u: SetEvent returned %d, error %lu\n", Step, Ret, Error);
    else
        ok(Ret, "Step %u: SetEvent failed: %lu\n", Step, Error);
    if (!Ret)
        return FALSE;

    if (wcschr(WAITIDLE_BLOCKING_STEPS, WAITIDLE_STEPS[Step]))
    {
        Result = WaitForInputIdle(Helper->hProcess, INFINITE);
        ok(Result == 0, "Step %u: WaitForInputIdle returned 0x%lx for the blocked process\n", Step, Result);
        if (Result != 0)
            return FALSE;

        SetLastError(ERROR_SUCCESS);
        Ret = PostThreadMessageW(ReleaseThreadId, WAITIDLE_RELEASE, 0, 0);
        Error = GetLastError();
        if (Fault == ReleasePostFault)
            ok(!Ret, "Step %u: PostThreadMessageW returned %d, error %lu\n", Step, Ret, Error);
        else
            ok(Ret, "Step %u: PostThreadMessageW failed: %lu\n", Step, Error);
        if (!Ret)
            return FALSE;
    }

    Result = WaitForMultipleObjects(ARRAYSIZE(Wait), Wait, FALSE, INFINITE);
    if (Result != WAIT_OBJECT_0)
        GetExitCodeProcess(Helper->hProcess, &ExitCode);
    ok(Result == WAIT_OBJECT_0, "Step %u: the wait returned 0x%lx, helper exit code %lu\n", Step, Result, ExitCode);
    return Result == WAIT_OBJECT_0;
}

static VOID
RunIdleSteps(
    _In_ PCWSTR Path,
    _In_ HANDLE StepEvent,
    _In_ HANDLE DoneEvent,
    _In_ IDLE_FAULT Fault)
{
    static const DWORD Expected[] = { WAIT_TIMEOUT, WAIT_TIMEOUT, WAIT_TIMEOUT, 0, 0, 0 };
    static const UINT Completed[] = { ARRAYSIZE(Expected), 0, 1 };
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION Helper;
    DWORD Result, ExitCode = 0;
    BOOL Finished;
    UINT i;

    C_ASSERT(ARRAYSIZE(Expected) == ARRAYSIZE(WAITIDLE_STEPS) - 1);

    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &Helper))
    {
        ok(FALSE, "CreateProcessW(%ls) failed: %lu\n", Path, GetLastError());
        return;
    }

    for (i = 0; i < ARRAYSIZE(Expected); i++)
    {
        if (!RunIdleStep(i, StepEvent, DoneEvent, &Helper, Fault == ReleasePostFault ? 0 : Helper.dwThreadId, Fault))
            break;
        Result = WaitForInputIdle(Helper.hProcess, 0);
        ok(Result == Expected[i], "Step %u: WaitForInputIdle returned 0x%lx, expected 0x%lx\n", i, Result, Expected[i]);
    }
    ok(i == Completed[Fault], "Fault %d: %u steps completed, expected %u\n", Fault, i, Completed[Fault]);

    Finished = i == ARRAYSIZE(Expected);
    if (Finished)
    {
        Finished = SetEvent(StepEvent);
        ok(Finished, "The last SetEvent failed: %lu\n", GetLastError());
    }
    if (!Finished && !TerminateProcess(Helper.hProcess, WAITIDLE_STOPPED))
    {
        Result = GetLastError();
        ok(WaitForSingleObject(Helper.hProcess, 0) == WAIT_OBJECT_0, "TerminateProcess failed: %lu\n", Result);
    }
    else
    {
        Result = WaitForSingleObject(Helper.hProcess, INFINITE);
        ok(Result == WAIT_OBJECT_0, "Waiting for the helper process returned 0x%lx\n", Result);
        ok(GetExitCodeProcess(Helper.hProcess, &ExitCode), "GetExitCodeProcess failed: %lu\n", GetLastError());
        ok(ExitCode == (Finished ? 0 : WAITIDLE_STOPPED), "The helper process ended with %lu\n", ExitCode);
    }
    CloseHandle(Helper.hThread);
    CloseHandle(Helper.hProcess);
}

static VOID
TestIdleSteps(
    _In_ IDLE_FAULT Fault)
{
    HANDLE StepEvent, DoneEvent, WaitOnlyEvent;
    WCHAR Path[MAX_PATH], *Slash;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Slash = wcsrchr(Path, L'\\');
    if (!Slash || FAILED(StringCchCopyW(Slash + 1, ARRAYSIZE(Path) - (Slash + 1 - Path), L"user32_apitest_waitidle.exe")))
    {
        ok(FALSE, "No path for the helper process\n");
        return;
    }

    StepEvent = CreateEventW(NULL, FALSE, FALSE, WAITIDLE_STEP_EVENT);
    ok(StepEvent != NULL, "Creating the step event failed: %lu\n", GetLastError());
    DoneEvent = CreateEventW(NULL, FALSE, FALSE, WAITIDLE_DONE_EVENT);
    ok(DoneEvent != NULL, "Creating the done event failed: %lu\n", GetLastError());
    WaitOnlyEvent = OpenEventW(SYNCHRONIZE, FALSE, WAITIDLE_STEP_EVENT);
    ok(WaitOnlyEvent != NULL, "Opening the step event failed: %lu\n", GetLastError());

    if (StepEvent && DoneEvent && WaitOnlyEvent)
        RunIdleSteps(Path, Fault == StepSignalFault ? WaitOnlyEvent : StepEvent, DoneEvent, Fault);

    if (WaitOnlyEvent)
        CloseHandle(WaitOnlyEvent);
    if (DoneEvent)
        CloseHandle(DoneEvent);
    if (StepEvent)
        CloseHandle(StepEvent);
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
    TestIdleSteps(NoFault);
    TestIdleSteps(StepSignalFault);
    TestIdleSteps(ReleasePostFault);
}
