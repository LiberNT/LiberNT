/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests NtUserMessageCall default window procedure calls without a window
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "../win32nt.h"

static void
TestDefWindowProc(UINT Msg, WPARAM wParam, LPARAM lParam, BOOL Ansi)
{
    ULONG_PTR Result = 0x55;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = NtUserMessageCall(NULL, Msg, wParam, lParam, (ULONG_PTR)&Result, FNID_DEFWINDOWPROC, Ansi);
    ok(Ret == FALSE, "0x%04x/%d: Ret = %d\n", Msg, Ansi, Ret);
    ok(Result == 0x55, "0x%04x/%d: Result = %p\n", Msg, Ansi, (PVOID)Result);
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "0x%04x/%d: GetLastError() = %lu\n",
       Msg, Ansi, GetLastError());
}

START_TEST(NtUserMessageCall)
{
    RECT Rect = { 10, 20, 110, 220 };
    WINDOWPOS Pos;
    BOOL Ansi;

    ZeroMemory(&Pos, sizeof(Pos));
    for (Ansi = FALSE; Ansi <= TRUE; Ansi++)
    {
        TestDefWindowProc(WM_NCCALCSIZE, FALSE, (LPARAM)&Rect, Ansi);
        ok(Rect.left == 10 && Rect.top == 20 && Rect.right == 110 && Rect.bottom == 220,
           "%d: NCCALCSIZE rect changed\n", Ansi);
        TestDefWindowProc(WM_CLOSE, 0, 0, Ansi);
        TestDefWindowProc(WM_SHOWWINDOW, TRUE, 0, Ansi);
        TestDefWindowProc(WM_SYSCOMMAND, SC_CLOSE, 0, Ansi);
        TestDefWindowProc(WM_SETTEXT, 0, Ansi ? (LPARAM)"abc" : (LPARAM)L"abc", Ansi);
        TestDefWindowProc(WM_WINDOWPOSCHANGING, 0, (LPARAM)&Pos, Ansi);
        TestDefWindowProc(WM_QUERYUISTATE, 0, 0, Ansi);
        TestDefWindowProc(WM_GETICON, ICON_SMALL, 0, Ansi);
        TestDefWindowProc(WM_DEVICECHANGE, 0, 0, Ansi);
        TestDefWindowProc(WM_GETTEXTLENGTH, 0, 0, Ansi);
    }
}
