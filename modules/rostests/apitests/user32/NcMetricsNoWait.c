/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a change of the window metrics does not wait for the windows of other threads
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define WM_FINISHED WM_APP
#define DEADLINE 60000

typedef struct _OWNER
{
    DWORD Style;
    HANDLE Ready;
    HANDLE Resume;
    HANDLE Calculated;
    HWND Window;
    BOOL Watching;
    UINT Changing;
    UINT Waited;
} OWNER;

static OWNER Owner;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Owner.Watching && Message == WM_WINDOWPOSCHANGING)
    {
        Owner.Changing++;
        if (InSendMessageEx(NULL) & ISMEX_SEND)
            Owner.Waited++;
    }
    if (Owner.Watching && Message == WM_NCCALCSIZE)
        SetEvent(Owner.Calculated);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
OwnerThread(PVOID Parameter)
{
    MSG Message;

    Owner.Window = CreateWindowExW(WS_EX_NOACTIVATE, L"NcMetricsNoWait", L"", Owner.Style, 50, 50, 200, 200, NULL,
                                   NULL, GetModuleHandleW(NULL), NULL);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    Owner.Watching = TRUE;
    SetEvent(Owner.Ready);
    if (!Owner.Window)
        return 0;
    WaitForSingleObject(Owner.Resume, INFINITE);
    while (GetMessageW(&Message, NULL, 0, 0) > 0 && Message.message != WM_FINISHED)
        DispatchMessageW(&Message);
    Owner.Watching = FALSE;
    DestroyWindow(Owner.Window);
    return 0;
}

static DWORD WINAPI
CallerThread(PVOID Parameter)
{
    return SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICSW), Parameter, 0);
}

/* FALSE: a thread still runs and uses the static data, so only the end of the process may clean up */
static BOOL
TestStyle(DWORD Style, const NONCLIENTMETRICSW *Saved, INT Change)
{
    static NONCLIENTMETRICSW Metrics;
    HANDLE Thread = NULL, Caller = NULL;
    DWORD Changed = FALSE;
    BOOL Stopped;

    Metrics = *Saved;
    Metrics.iCaptionHeight += Change;
    ZeroMemory(&Owner, sizeof(Owner));
    Owner.Style = Style;
    Owner.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Owner.Resume = CreateEventW(NULL, TRUE, FALSE, NULL);
    Owner.Calculated = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Owner.Ready && Owner.Resume && Owner.Calculated, "The events could not be created: %lu\n", GetLastError());
    if (Owner.Ready && Owner.Resume && Owner.Calculated)
    {
        Thread = CreateThread(NULL, 0, OwnerThread, NULL, 0, NULL);
        ok(Thread != NULL, "The window's thread could not be started: %lu\n", GetLastError());
    }
    if (Thread)
    {
        if (WaitForSingleObject(Owner.Ready, DEADLINE) != WAIT_OBJECT_0)
        {
            ok(0, "Style %lx: the window's thread did not get ready\n", Style);
            return FALSE;
        }
        ok(Owner.Window != NULL, "The window could not be created\n");
    }
    if (Thread && Owner.Window)
    {
        Caller = CreateThread(NULL, 0, CallerThread, &Metrics, 0, NULL);
        ok(Caller != NULL, "The caller's thread could not be started: %lu\n", GetLastError());
        if (Caller)
        {
            ok(WaitForSingleObject(Caller, DEADLINE) == WAIT_OBJECT_0,
               "Style %lx: the caller waits for a window whose thread reads no messages\n", Style);
        }
        ok(SetEvent(Owner.Resume), "The window's thread could not be released: %lu\n", GetLastError());
        if (Caller)
        {
            if (WaitForSingleObject(Caller, DEADLINE) != WAIT_OBJECT_0)
            {
                ok(0, "Style %lx: the caller did not return after the window's thread was released\n", Style);
                return FALSE;
            }
            ok(GetExitCodeThread(Caller, &Changed), "The caller's result could not be read: %lu\n", GetLastError());
            CloseHandle(Caller);
            ok(Changed, "Style %lx: the metrics could not be changed\n", Style);
        }
        if (Changed)
        {
            ok(WaitForSingleObject(Owner.Calculated, DEADLINE) == WAIT_OBJECT_0,
               "Style %lx: the frame was not calculated again\n", Style);
        }
        ok(PostMessageW(Owner.Window, WM_FINISHED, 0, 0), "The thread could not be stopped: %lu\n", GetLastError());
    }
    if (Thread)
    {
        Stopped = WaitForSingleObject(Thread, DEADLINE) == WAIT_OBJECT_0;
        ok(Stopped, "Style %lx: the window's thread did not end\n", Style);
        if (!Stopped)
            return FALSE;
        CloseHandle(Thread);
    }
    if (Changed)
    {
        ok(Owner.Changing != 0, "Style %lx: the window was not told about the new metrics\n", Style);
        ok(Owner.Waited == 0, "Style %lx: the caller waited for %u of %u position messages\n", Style, Owner.Waited,
           Owner.Changing);
    }
    if (Owner.Ready)
        CloseHandle(Owner.Ready);
    if (Owner.Resume)
        CloseHandle(Owner.Resume);
    if (Owner.Calculated)
        CloseHandle(Owner.Calculated);
    return TRUE;
}

static void
TestStyles(const NONCLIENTMETRICSW *Saved)
{
    WNDCLASSW Class = { 0 };
    ATOM Registered;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"NcMetricsNoWait";
    Registered = RegisterClassW(&Class);
    ok(Registered != 0, "The window class could not be registered: %lu\n", GetLastError());
    if (!Registered)
        return;
    if (TestStyle(WS_OVERLAPPEDWINDOW | WS_VISIBLE, Saved, 4) &&
        TestStyle(WS_OVERLAPPEDWINDOW | WS_VISIBLE, Saved, 0) &&
        TestStyle(WS_POPUP, Saved, 4) &&
        TestStyle(WS_POPUP, Saved, 0))
    {
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
    }
}

START_TEST(NcMetricsNoWait)
{
    NONCLIENTMETRICSW Saved = { sizeof(Saved) };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Command[MAX_PATH + 32];
    char **Arguments;
    DWORD Code = MAXDWORD;
    BOOL Result;

    Result = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Saved), &Saved, 0);
    ok(Result, "The metrics could not be read: %lu\n", GetLastError());
    if (!Result)
        return;
    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        TestStyles(&Saved);
        return;
    }
    sprintf(Command, "\"%s\" NcMetricsNoWait child", Arguments[0]);
    Result = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Result, "The test process could not be started: %lu\n", GetLastError());
    if (!Result)
        return;
    if (WaitForSingleObject(Process.hProcess, 5 * DEADLINE) != WAIT_OBJECT_0)
    {
        ok(0, "The test process did not end\n");
        ok(TerminateProcess(Process.hProcess, MAXDWORD), "The test process could not be ended: %lu\n", GetLastError());
        ok(WaitForSingleObject(Process.hProcess, DEADLINE) == WAIT_OBJECT_0, "The test process is still there\n");
    }
    ok(GetExitCodeProcess(Process.hProcess, &Code) && Code == 0, "The test process returned %lu\n", Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Saved), &Saved, 0),
       "The metrics could not be restored: %lu\n", GetLastError());
}
