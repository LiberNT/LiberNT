/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the window next in line for the foreground being destroyed while the foreground passes to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HANDLE OtherReady, DestroyOther, OtherDestroyed;
static HWND OtherWindow;
static BOOL Armed;
static UINT Deactivated;

static LRESULT CALLBACK
LeavingProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE && Armed)
    {
        Armed = FALSE;
        Deactivated++;
        SetEvent(DestroyOther);
        WaitForSingleObject(OtherDestroyed, INFINITE);
    }
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static DWORD WINAPI
OtherThread(PVOID Parameter)
{
    MSG Msg;

    OtherWindow = CreateWindowExW(WS_EX_TOPMOST, L"Static", L"Other", WS_POPUP | WS_VISIBLE, 120, 120, 100, 100, NULL, NULL, NULL,
                                  NULL);
    SetForegroundWindow(OtherWindow);
    SetEvent(OtherReady);
    while (MsgWaitForMultipleObjects(1, &DestroyOther, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    DestroyWindow(OtherWindow);
    SetEvent(OtherDestroyed);
    return 0;
}

START_TEST(ForegroundDyingWindow)
{
    WNDCLASSW Class = { 0 };
    HWND Window;
    HANDLE Thread;
    UINT Round;
    MSG Msg;

    Class.lpfnWndProc = LeavingProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ForegroundDyingWindow";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    OtherReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    DestroyOther = CreateEventW(NULL, FALSE, FALSE, NULL);
    OtherDestroyed = CreateEventW(NULL, FALSE, FALSE, NULL);

    for (Round = 0; Round < 2; Round++)
    {
        Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
        if (!Thread)
            break;
        WaitForSingleObject(OtherReady, INFINITE);
        Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Leaving", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100,
                                 200, 150, NULL, NULL, Class.hInstance, NULL);
        ok(Window != NULL, "CreateWindow failed: %lu\n", GetLastError());
        SetForegroundWindow(Window);
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        ok(GetForegroundWindow() == Window, "The foreground window is %p, expected %p\n", GetForegroundWindow(), Window);

        Deactivated = 0;
        Armed = TRUE;
        if (Round == 0)
            ok(DestroyWindow(Window), "DestroyWindow failed: %lu\n", GetLastError());
        else
            ok(ShowWindow(Window, SW_HIDE) != 0, "The window was hidden\n");
        ok(Deactivated == 1, "round %u: %u deactivations\n", Round, Deactivated);
        if (!Deactivated)
            SetEvent(DestroyOther);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ok(!IsWindow(OtherWindow), "round %u: the other window is still there\n", Round);
        ok(GetForegroundWindow() != OtherWindow, "round %u: a destroyed window has the foreground\n", Round);
        if (Round != 0)
            DestroyWindow(Window);
    }

    CloseHandle(OtherReady);
    CloseHandle(DestroyOther);
    CloseHandle(OtherDestroyed);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
