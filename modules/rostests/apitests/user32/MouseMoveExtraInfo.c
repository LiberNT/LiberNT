/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the extra information of mouse moves that replace each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FIRST_EXTRA 0x4c4e0001
#define SECOND_EXTRA 0x4c4e0002
#define MESSAGE_TIMEOUT 10000
#define RESIZE_FLAGS (SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)

static BOOL
WaitForMove(
    _In_ HWND Window,
    _In_ INT X,
    _In_ INT Y,
    _In_ BOOL Remove)
{
    ULONGLONG End = GetTickCount64() + MESSAGE_TIMEOUT, Now;
    MSG Msg;

    for (Now = GetTickCount64(); Now < End; Now = GetTickCount64())
    {
        while (PeekMessageW(&Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_NOREMOVE))
        {
            if (Msg.lParam == MAKELPARAM(X, Y) && !Remove)
                return TRUE;
            if (PeekMessageW(&Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE) && Msg.lParam == MAKELPARAM(X, Y))
                return TRUE;
        }
        while (PeekMessageW(&Msg, NULL, 0, WM_MOUSEMOVE - 1, PM_REMOVE))
            DispatchMessageW(&Msg);
        MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
    }
    return FALSE;
}

static VOID
MoveTo(
    _In_ HWND Window,
    _In_ INT X,
    _In_ INT Y,
    _In_ ULONG_PTR Extra)
{
    POINT Point = { X, Y };
    INPUT Input = { INPUT_MOUSE };

    ClientToScreen(Window, &Point);
    Input.mi.dx = (Point.x * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
    Input.mi.dy = (Point.y * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input.mi.dwExtraInfo = Extra;
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed, error %lu\n", GetLastError());
}

static VOID
CheckMove(
    _In_ HWND Window,
    _In_ PCSTR Case,
    _In_ INT X,
    _In_ INT Y,
    _In_ LPARAM Extra)
{
    BOOL Found = WaitForMove(Window, X, Y, TRUE);

    ok(Found, "%s: no mouse move to %d,%d\n", Case, X, Y);
    if (Found)
    {
        ok(GetMessageExtraInfo() == Extra, "%s: the extra information is %p, not %p\n", Case,
           (PVOID)GetMessageExtraInfo(), (PVOID)Extra);
    }
}

static VOID
CheckBothMoves(
    _In_ HWND Window,
    _In_ PCSTR Case,
    _In_ LPARAM System,
    _In_ LPARAM Injected)
{
    ULONGLONG End = GetTickCount64() + MESSAGE_TIMEOUT, Now = GetTickCount64();
    ULONG SystemMoves = 0, InjectedMoves = 0;
    INPUT_MESSAGE_SOURCE Source;
    MSG Msg;

    while (Now < End && (!SystemMoves || !InjectedMoves))
    {
        while (PeekMessageW(&Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE))
        {
            if (GetCurrentInputMessageSource(&Source) && Source.originId == IMO_SYSTEM)
            {
                SystemMoves += Msg.lParam == System;
                if (GetMessageExtraInfo() != 0)
                    ok(FALSE, "%s: the move of the system has %p\n", Case, (PVOID)GetMessageExtraInfo());
            }
            else
            {
                InjectedMoves++;
                ok(Msg.lParam == Injected, "%s: the injected move is to 0x%lx\n", Case, (ULONG)Msg.lParam);
                ok(GetMessageExtraInfo() == FIRST_EXTRA, "%s: the injected move has %p\n", Case,
                   (PVOID)GetMessageExtraInfo());
            }
        }
        while (PeekMessageW(&Msg, NULL, 0, WM_MOUSEMOVE - 1, PM_REMOVE))
            DispatchMessageW(&Msg);
        if (!SystemMoves || !InjectedMoves)
            MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
        Now = GetTickCount64();
    }
    ok(SystemMoves != 0, "%s: no move of the system\n", Case);
    ok(InjectedMoves == 1, "%s: %lu injected moves\n", Case, InjectedMoves);
}

static VOID
Resize(
    _In_ HWND Window,
    _In_ INT Width)
{
    ok(SetWindowPos(Window, NULL, 0, 0, Width, 200, RESIZE_FLAGS), "SetWindowPos failed, error %lu\n", GetLastError());
}

START_TEST(MouseMoveExtraInfo)
{
    HWND Window;
    POINT Old;

    GetCursorPos(&Old);
    ok(SetCursorPos(60, 60), "SetCursorPos failed, error %lu\n", GetLastError());
    Window = CreateWindowExW(WS_EX_TOPMOST, L"static", NULL, WS_POPUP | WS_VISIBLE | SS_NOTIFY, 50, 50, 200, 200, NULL,
                             NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    CheckMove(Window, "a new window", 10, 10, 0);

    MoveTo(Window, 30, 30, FIRST_EXTRA);
    CheckMove(Window, "one move", 30, 30, FIRST_EXTRA);

    MoveTo(Window, 40, 40, FIRST_EXTRA);
    MoveTo(Window, 50, 50, SECOND_EXTRA);
    CheckMove(Window, "two moves", 50, 50, SECOND_EXTRA);

    MoveTo(Window, 60, 60, FIRST_EXTRA);
    ok(WaitForMove(Window, 60, 60, FALSE), "no mouse move to 60,60\n");
    MoveTo(Window, 70, 70, SECOND_EXTRA);
    CheckMove(Window, "a move after a look at the first", 70, 70, SECOND_EXTRA);

    MoveTo(Window, 80, 80, FIRST_EXTRA);
    Resize(Window, 210);
    CheckBothMoves(Window, "a new size after a move", MAKELPARAM(80, 80), MAKELPARAM(80, 80));

    MoveTo(Window, 90, 90, FIRST_EXTRA);
    ok(WaitForMove(Window, 90, 90, FALSE), "no mouse move to 90,90\n");
    Resize(Window, 220);
    CheckBothMoves(Window, "a new size after a look at the move", MAKELPARAM(90, 90), MAKELPARAM(90, 90));

    Resize(Window, 230);
    ok(WaitForMove(Window, 90, 90, FALSE), "no mouse move after the new size\n");
    MoveTo(Window, 100, 100, FIRST_EXTRA);
    CheckBothMoves(Window, "a move after a new size", MAKELPARAM(90, 90), MAKELPARAM(100, 100));

    DestroyWindow(Window);
    SetCursorPos(Old.x, Old.y);
}
