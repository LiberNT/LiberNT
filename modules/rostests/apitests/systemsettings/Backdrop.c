/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A plain window behind Settings, so that its glass has one colour everywhere
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include "backdrop.h"

static HWND
NextVisibleWindow(HWND Window)
{
    do
    {
        Window = GetWindow(Window, GW_HWNDNEXT);
    } while (Window && !IsWindowVisible(Window));
    return Window;
}

HWND
PlaceBackdrop(HWND Window, LONG Margin)
{
    RECT Box;
    HWND Backdrop;

    if (!GetWindowRect(Window, &Box))
    {
        ok(FALSE, "The Settings window has no rectangle: %lu\n", GetLastError());
        return NULL;
    }
    InflateRect(&Box, Margin, Margin);
    Backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP | SS_BLACKRECT,
                               Box.left, Box.top, Box.right - Box.left, Box.bottom - Box.top, NULL, NULL, NULL, NULL);
    if (!Backdrop)
    {
        ok(FALSE, "The plain window could not be created: %lu\n", GetLastError());
        return NULL;
    }
    if (!SetWindowPos(Backdrop, Window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW))
        ok(FALSE, "The plain window could not be shown behind Settings: %lu\n", GetLastError());
    else if (NextVisibleWindow(Window) != Backdrop)
        ok(FALSE, "The plain window is not visible right behind Settings\n");
    else if (!UpdateWindow(Backdrop))
        ok(FALSE, "The plain window could not be painted: %lu\n", GetLastError());
    else
        return Backdrop;
    DestroyWindow(Backdrop);
    return NULL;
}

BOOL
WaitForFrames(VOID)
{
    BOOL Composed = FALSE;
    HRESULT Hr = DwmIsCompositionEnabled(&Composed);

    if (SUCCEEDED(Hr) && Composed)
    {
        Hr = DwmFlush();
        if (SUCCEEDED(Hr))
            Hr = DwmFlush();
    }
    ok(SUCCEEDED(Hr), "The compositor did not finish a frame: 0x%08lx\n", Hr);
    return SUCCEEDED(Hr);
}
