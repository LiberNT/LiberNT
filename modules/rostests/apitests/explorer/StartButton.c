/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the taskbar shows the Start button in every theme
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

START_TEST(StartButton)
{
    HWND Tray, Start, Rebar;
    RECT TrayRect, StartRect, RebarRect;

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Tray)
    {
        skip("no taskbar\n");
        return;
    }
    Start = FindWindowExW(Tray, NULL, L"Button", NULL);
    Rebar = FindWindowExW(Tray, NULL, L"ReBarWindow32", NULL);
    ok(Start != NULL, "no Start button\n");
    ok(Rebar != NULL, "no task band\n");
    if (!Start || !Rebar)
        return;

    ok(GetWindowRect(Tray, &TrayRect), "GetWindowRect failed: %lu\n", GetLastError());
    ok(GetWindowRect(Start, &StartRect), "GetWindowRect failed: %lu\n", GetLastError());
    ok(GetWindowRect(Rebar, &RebarRect), "GetWindowRect failed: %lu\n", GetLastError());
    trace("theme %d: Start %ld,%ld-%ld,%ld task band %ld,%ld-%ld,%ld\n", IsThemeActive(), StartRect.left, StartRect.top,
          StartRect.right, StartRect.bottom, RebarRect.left, RebarRect.top, RebarRect.right, RebarRect.bottom);

    ok(IsWindowVisible(Start), "the Start button is hidden\n");
    ok(StartRect.right - StartRect.left >= GetSystemMetrics(SM_CXSMICON),
       "Start button width %ld\n", StartRect.right - StartRect.left);
    ok(StartRect.bottom - StartRect.top >= GetSystemMetrics(SM_CYSMICON),
       "Start button height %ld\n", StartRect.bottom - StartRect.top);
    ok(StartRect.left >= TrayRect.left && StartRect.right <= TrayRect.right, "Start button outside the taskbar\n");
    if (TrayRect.right - TrayRect.left > TrayRect.bottom - TrayRect.top)
        ok(RebarRect.left >= StartRect.right, "task band at %ld covers the Start button ending at %ld\n", RebarRect.left, StartRect.right);
    else
        ok(RebarRect.top >= StartRect.bottom, "task band at %ld covers the Start button ending at %ld\n", RebarRect.top, StartRect.bottom);
}
