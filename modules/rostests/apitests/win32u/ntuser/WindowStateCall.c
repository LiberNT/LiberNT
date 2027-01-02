/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The state bits of a window belong to win32k
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../win32nt.h"

START_TEST(WindowStateCall)
{
    WCHAR Name[32] = L"";
    LONG Style, ExStyle;
    HWND Window;

    Window = CreateWindowExW(0, L"Static", L"", WS_POPUP, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    Style = GetWindowLongW(Window, GWL_STYLE);
    ExStyle = GetWindowLongW(Window, GWL_EXSTYLE);
    NtUserSetWindowState(Window, ~0u);
    ok(IsWindow(Window), "the window is gone\n");
    ok(!IsWindowVisible(Window), "the window became visible\n");
    ok(IsWindowEnabled(Window), "the window became disabled\n");
    ok(!IsHungAppWindow(Window), "the window hangs\n");
    ok(GetWindowLongW(Window, GWL_STYLE) == Style, "style %lx, was %lx\n", GetWindowLongW(Window, GWL_STYLE), Style);
    ok(GetWindowLongW(Window, GWL_EXSTYLE) == ExStyle, "extended style %lx, was %lx\n",
       GetWindowLongW(Window, GWL_EXSTYLE), ExStyle);
    ok(RealGetWindowClassW(Window, Name, _countof(Name)) && !_wcsicmp(Name, L"Static"), "the class is %ls\n", Name);
    ok(SendMessageW(Window, WM_GETTEXTLENGTH, 0, 0) == 0, "the window does not answer\n");
    NtUserClearWindowState(Window, ~0u);
    ok(IsWindow(Window), "the window is gone\n");
    ok(DestroyWindow(Window), "the window was not destroyed, error %lu\n", GetLastError());
    ok(!IsWindow(Window), "the window is still there\n");
}
