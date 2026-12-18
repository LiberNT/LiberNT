/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that SPI_SETWORKAREA leaves a maximized window where it is
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static LONG s_PosChanged;
static LONG s_SettingChange;

static LRESULT CALLBACK
WorkAreaProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_WINDOWPOSCHANGED)
        s_PosChanged++;
    if (Message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA)
        s_SettingChange++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
DrainMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static VOID
SetWorkArea(const RECT *Work, UINT Flags, PLONG Moves, PLONG Notices)
{
    s_PosChanged = 0;
    s_SettingChange = 0;
    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, (PVOID)Work, Flags), "SPI_SETWORKAREA failed, error %lu\n",
       GetLastError());
    DrainMessages();
    *Moves = s_PosChanged;
    *Notices = s_SettingChange;
}

START_TEST(WorkAreaMaximized)
{
    WNDCLASSW Class = { 0, WorkAreaProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"WorkAreaMaximized" };
    RECT Original, Smaller, Work, Before, Rect;
    LONG Overhang, Moves, Notices;
    HWND Window;

    ok(SystemParametersInfoW(SPI_GETWORKAREA, 0, &Original, 0), "SPI_GETWORKAREA failed, error %lu\n", GetLastError());
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, L"WorkAreaMaximized", L"Work area", WS_OVERLAPPEDWINDOW, 100, 100, 300, 200, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ShowWindow(Window, SW_SHOWMAXIMIZED);
    DrainMessages();
    GetWindowRect(Window, &Before);
    Overhang = Before.bottom - Original.bottom;
    trace("work area %ld,%ld-%ld,%ld, maximized window %ld,%ld-%ld,%ld\n", Original.left, Original.top, Original.right,
          Original.bottom, Before.left, Before.top, Before.right, Before.bottom);
    ok(IsZoomed(Window), "The window is not maximized\n");

    Smaller = Original;
    Smaller.bottom -= 50;
    SetWorkArea(&Smaller, 0, &Moves, &Notices);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    GetWindowRect(Window, &Rect);
    trace("smaller, no notice: window %ld,%ld-%ld,%ld, %ld moves, %ld notices\n", Rect.left, Rect.top, Rect.right,
          Rect.bottom, Moves, Notices);
    ok(EqualRect(&Work, &Smaller), "The work area is %ld,%ld-%ld,%ld\n", Work.left, Work.top, Work.right, Work.bottom);
    ok(Notices == 0, "%ld WM_SETTINGCHANGE without SPIF_SENDCHANGE\n", Notices);
    ok(EqualRect(&Rect, &Before) && Moves == 0,
       "Without SPIF_SENDCHANGE the maximized window moved to %ld,%ld-%ld,%ld (overhang %ld) after %ld moves\n", Rect.left,
       Rect.top, Rect.right, Rect.bottom, Overhang, Moves);

    SetWorkArea(&Original, 0, &Moves, &Notices);
    GetWindowRect(Window, &Rect);
    trace("original, no notice: window %ld,%ld-%ld,%ld, %ld moves\n", Rect.left, Rect.top, Rect.right, Rect.bottom,
          Moves);
    ok(EqualRect(&Rect, &Before) && Moves == 0,
       "Restoring the work area moved the maximized window to %ld,%ld-%ld,%ld after %ld moves\n", Rect.left, Rect.top,
       Rect.right, Rect.bottom, Moves);

    SetWorkArea(&Smaller, SPIF_SENDCHANGE, &Moves, &Notices);
    GetWindowRect(Window, &Rect);
    trace("smaller, notice: window %ld,%ld-%ld,%ld, %ld moves, %ld notices\n", Rect.left, Rect.top, Rect.right,
          Rect.bottom, Moves, Notices);
    ok(Notices == 1, "%ld WM_SETTINGCHANGE with SPIF_SENDCHANGE\n", Notices);
    ok(EqualRect(&Rect, &Before) && Moves == 0,
       "With SPIF_SENDCHANGE the maximized window moved to %ld,%ld-%ld,%ld after %ld moves\n", Rect.left, Rect.top,
       Rect.right, Rect.bottom, Moves);

    SetWorkArea(&Original, SPIF_SENDCHANGE, &Moves, &Notices);
    GetWindowRect(Window, &Rect);
    trace("original, notice: window %ld,%ld-%ld,%ld, %ld moves\n", Rect.left, Rect.top, Rect.right, Rect.bottom, Moves);
    ok(EqualRect(&Rect, &Before) && Moves == 0,
       "Growing the work area back moved the maximized window to %ld,%ld-%ld,%ld after %ld moves\n", Rect.left,
       Rect.top, Rect.right, Rect.bottom, Moves);
    ok(IsZoomed(Window), "The window is no longer maximized\n");

    DestroyWindow(Window);
    UnregisterClassW(L"WorkAreaMaximized", GetModuleHandleW(NULL));
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &Original, SPIF_SENDCHANGE);
}
