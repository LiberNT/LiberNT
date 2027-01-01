/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a thread learns that another thread made its window the foreground window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HANDLE Ready, Go;
static HWND TargetWindow;
static LONG Activated;
static DWORD WaitResult, QueueStatus;
static LONG ActivatedBeforePump, ActivatedAfterPump;

static LRESULT CALLBACK TargetProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
        Activated++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void Pump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static DWORD WINAPI TargetThread(PVOID Parameter)
{
    TargetWindow = CreateWindowExW(0, L"ForegroundEventWakeTarget", L"target", WS_OVERLAPPEDWINDOW, 300, 0, 200, 100,
                                   NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (TargetWindow)
        ShowWindow(TargetWindow, SW_SHOWNOACTIVATE);
    Pump();
    Activated = 0;
    SetEvent(Ready);
    WaitForSingleObject(Go, INFINITE);

    WaitResult = MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_ALLINPUT);
    QueueStatus = GetQueueStatus(QS_ALLINPUT);
    ActivatedBeforePump = Activated;
    Pump();
    ActivatedAfterPump = Activated;
    if (TargetWindow)
        DestroyWindow(TargetWindow);
    return 0;
}

START_TEST(ForegroundEventWake)
{
    WNDCLASSW Class = { 0 };
    HWND Window, Foreground;
    HANDLE Thread;
    BOOL Set;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ForegroundEventWake";
    RegisterClassW(&Class);
    Class.lpfnWndProc = TargetProc;
    Class.lpszClassName = L"ForegroundEventWakeTarget";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, L"ForegroundEventWake", L"source", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (!Window)
        return;
    SetForegroundWindow(Window);
    Pump();
    if (GetForegroundWindow() != Window)
    {
        skip("the window could not take the foreground\n");
        DestroyWindow(Window);
        return;
    }

    Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Go = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, TargetThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;
    while (MsgWaitForMultipleObjects(1, &Ready, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();

    Set = SetForegroundWindow(TargetWindow);
    Foreground = GetForegroundWindow();
    SetEvent(Go);
    while (MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();

    trace("SetForegroundWindow %d, foreground %s, wait %lu, status %#lx, activated %ld then %ld\n", Set,
          Foreground == TargetWindow ? "target" : (Foreground == Window ? "source" : "other"), WaitResult, QueueStatus,
          ActivatedBeforePump, ActivatedAfterPump);
    ok(Set, "SetForegroundWindow failed\n");
    ok(WaitResult == WAIT_OBJECT_0, "MsgWaitForMultipleObjects returned %lu\n", WaitResult);
    ok(HIWORD(QueueStatus) & QS_SENDMESSAGE, "GetQueueStatus returned %#lx\n", QueueStatus);
    ok(LOWORD(QueueStatus) & QS_SENDMESSAGE, "GetQueueStatus returned %#lx\n", QueueStatus);
    ok(ActivatedBeforePump == 0, "the target was activated before it read its queue\n");
    ok(ActivatedAfterPump != 0, "the target was not activated by reading its queue\n");

    CloseHandle(Thread);
    CloseHandle(Go);
    CloseHandle(Ready);
    DestroyWindow(Window);
}
