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

static void
TestStyle(DWORD Style, const NONCLIENTMETRICSW *Saved, INT Change)
{
    NONCLIENTMETRICSW Metrics = *Saved;
    HANDLE Thread = NULL, Caller = NULL;
    DWORD Changed = FALSE;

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
        WaitForSingleObject(Owner.Ready, INFINITE);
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
        SetEvent(Owner.Resume);
        if (Caller)
        {
            WaitForSingleObject(Caller, INFINITE);
            GetExitCodeThread(Caller, &Changed);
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
        WaitForSingleObject(Thread, INFINITE);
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
}

START_TEST(NcMetricsNoWait)
{
    NONCLIENTMETRICSW Saved = { sizeof(Saved) }, Restore;
    WNDCLASSW Class = { 0 };
    BOOL Read;

    Read = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Saved), &Saved, 0);
    ok(Read, "The metrics could not be read: %lu\n", GetLastError());
    if (!Read)
        return;
    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"NcMetricsNoWait";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered: %lu\n", GetLastError());
    TestStyle(WS_OVERLAPPEDWINDOW | WS_VISIBLE, &Saved, 4);
    TestStyle(WS_OVERLAPPEDWINDOW | WS_VISIBLE, &Saved, 0);
    TestStyle(WS_POPUP, &Saved, 4);
    TestStyle(WS_POPUP, &Saved, 0);
    Restore = Saved;
    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Restore), &Restore, 0),
       "The metrics could not be restored: %lu\n", GetLastError());
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
