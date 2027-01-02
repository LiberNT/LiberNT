/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window that SetWindowPos shows and moves in one call has to be painted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static ULONG Paints;
static ULONG Erases;

static LRESULT CALLBACK
ShowMovedProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_PAINT)
        Paints++;
    if (Message == WM_ERASEBKGND)
        Erases++;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID
TestShow(PCWSTR Name, DWORD Style, INT X, INT Y, INT Width, INT Height, UINT Flags)
{
    HWND Window;
    RECT Update;
    RECT Client;

    Window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST, L"ShowMoved", L"ShowMoved", Style, 100, 100, 300, 200,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%ls: CreateWindowExW failed, error %lu\n", Name, GetLastError());
    if (Window == NULL)
        return;
    Paints = Erases = 0;
    ok(!GetUpdateRect(Window, &Update, FALSE), "%ls: the hidden window has an update region\n", Name);
    ok(SetWindowPos(Window, NULL, X, Y, Width, Height, Flags | SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOZORDER),
       "%ls: SetWindowPos failed, error %lu\n", Name, GetLastError());
    ok(IsWindowVisible(Window), "%ls: the window is not visible\n", Name);
    ok(Erases == 1, "%ls: %lu WM_ERASEBKGND while the window was shown\n", Name, Erases);
    ok(GetUpdateRect(Window, &Update, FALSE), "%ls: the shown window has no update region\n", Name);
    GetClientRect(Window, &Client);
    ok(EqualRect(&Update, &Client), "%ls: update rectangle %s instead of %s\n", Name, wine_dbgstr_rect(&Update),
       wine_dbgstr_rect(&Client));
    ok(UpdateWindow(Window), "%ls: UpdateWindow failed\n", Name);
    ok(Paints == 1, "%ls: %lu WM_PAINT for the shown window\n", Name, Paints);

    /* A visible window that only moves keeps its picture */
    Paints = Erases = 0;
    ok(SetWindowPos(Window, NULL, X + 20, Y + 20, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER),
       "%ls: SetWindowPos failed, error %lu\n", Name, GetLastError());
    UpdateWindow(Window);
    ok(Paints == 0, "%ls: %lu WM_PAINT after a move\n", Name, Paints);

    ok(SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_HIDEWINDOW),
       "%ls: SetWindowPos failed, error %lu\n", Name, GetLastError());
    Paints = Erases = 0;
    ok(SetWindowPos(Window, NULL, X, Y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW),
       "%ls: SetWindowPos failed, error %lu\n", Name, GetLastError());
    UpdateWindow(Window);
    ok(Paints == 1, "%ls: %lu WM_PAINT after the window was hidden and shown elsewhere\n", Name, Paints);
    DestroyWindow(Window);
}

START_TEST(ShowMoved)
{
    WNDCLASSW Class = {0};

    Class.lpfnWndProc = ShowMovedProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ShowMoved";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    TestShow(L"frame in place", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    TestShow(L"frame moved", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 160, 140, 0, 0, SWP_NOSIZE);
    TestShow(L"frame resized", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 160, 140, 320, 240, 0);
    TestShow(L"popup in place", WS_POPUP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    TestShow(L"popup moved", WS_POPUP, 160, 140, 0, 0, SWP_NOSIZE);
    TestShow(L"popup resized", WS_POPUP, 160, 140, 320, 240, 0);
    UnregisterClassW(L"ShowMoved", GetModuleHandleW(NULL));
}
