/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Taskbar auto-hide survives a reload of the shell preferences
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>

static void
CheckState(APPBARDATA *Bar, UINT State)
{
    UINT Actual;

    Bar->lParam = State;
    ok(SHAppBarMessage(ABM_SETSTATE, Bar), "ABM_SETSTATE failed for %#x\n", State);
    Actual = (UINT)SHAppBarMessage(ABM_GETSTATE, Bar);
    ok_hex(Actual & ABS_AUTOHIDE, State & ABS_AUTOHIDE);
    SendMessageW(Bar->hWnd, WM_SETTINGCHANGE, 0, (LPARAM)L"TraySettings");
    Actual = (UINT)SHAppBarMessage(ABM_GETSTATE, Bar);
    ok(Actual == State, "Taskbar reload returned %#x, expected %#x\n", Actual, State);
}

START_TEST(TaskbarAutoHide)
{
    APPBARDATA Bar = { sizeof(Bar) };
    UINT Original;

    Bar.hWnd = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Bar.hWnd)
    {
        skip("No taskbar is running\n");
        return;
    }
    Original = (UINT)SHAppBarMessage(ABM_GETSTATE, &Bar);
    CheckState(&Bar, Original ^ ABS_AUTOHIDE);
    CheckState(&Bar, Original);
}
