/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a change of the window metrics does not wait for the windows of other threads
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define WM_FINISHED WM_APP

typedef struct _OWNER
{
    DWORD Style;
    HANDLE Ready;
    HWND Window;
    BOOL Watching;
    UINT Changing;
    UINT Waited;
    UINT Calculated;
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
        Owner.Calculated++;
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
    while (GetMessageW(&Message, NULL, 0, 0) > 0 && Message.message != WM_FINISHED)
        DispatchMessageW(&Message);
    Owner.Watching = FALSE;
    DestroyWindow(Owner.Window);
    return 0;
}

static void
TestStyle(DWORD Style, INT Change)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    HANDLE Thread;

    ZeroMemory(&Owner, sizeof(Owner));
    Owner.Style = Style;
    Owner.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = Owner.Ready ? CreateThread(NULL, 0, OwnerThread, NULL, 0, NULL) : NULL;
    ok(Thread != NULL, "The window's thread could not be started: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Owner.Ready, INFINITE);
        ok(Owner.Window != NULL, "The window could not be created\n");
    }
    if (Thread && Owner.Window)
    {
        ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0),
           "The metrics could not be read: %lu\n", GetLastError());
        Metrics.iCaptionHeight += Change;
        ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0),
           "The metrics could not be changed: %lu\n", GetLastError());
        ok(PostMessageW(Owner.Window, WM_FINISHED, 0, 0), "The thread could not be stopped: %lu\n", GetLastError());
    }
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    if (Owner.Window)
    {
        ok(Owner.Changing != 0, "Style %lx: the window was not told about the new metrics\n", Style);
        ok(Owner.Waited == 0, "Style %lx: the caller waited for %u of %u position messages\n", Style, Owner.Waited,
           Owner.Changing);
        ok(Owner.Calculated != 0, "Style %lx: the frame was not calculated again\n", Style);
    }
    if (Owner.Ready)
        CloseHandle(Owner.Ready);
}

START_TEST(NcMetricsNoWait)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"NcMetricsNoWait";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered: %lu\n", GetLastError());
    TestStyle(WS_OVERLAPPEDWINDOW | WS_VISIBLE, 4);
    TestStyle(WS_OVERLAPPEDWINDOW | WS_VISIBLE, -4);
    TestStyle(WS_POPUP, 4);
    TestStyle(WS_POPUP, -4);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
