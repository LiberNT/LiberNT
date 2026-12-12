/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which window a point hits after a transparent layered window stops being layered
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define HIT_X 200
#define HIT_Y 150
#define HIT_SIZE 200

#define HIT_CLASS L"LayeredHitTest"

static HWND ClickedWindow;

static LRESULT CALLBACK
HitWindowProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    if (Message == WM_LBUTTONDOWN)
        ClickedWindow = Window;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
CreateHitWindow(
    _In_ DWORD Style)
{
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, HIT_CLASS, NULL, WS_POPUP | Style,
                           HIT_X, HIT_Y, HIT_SIZE, HIT_SIZE, NULL, NULL, NULL, NULL);
}

static HWND
HitWindow(VOID)
{
    POINT Point = {HIT_X + HIT_SIZE / 2, HIT_Y + HIT_SIZE / 2};

    return WindowFromPoint(Point);
}

static HWND
ClickWindow(VOID)
{
    INPUT Input[2] = {0};
    MSG Message;

    ClickedWindow = NULL;
    ok_int(SetCursorPos(HIT_X + HIT_SIZE / 2, HIT_Y + HIT_SIZE / 2), TRUE);
    Input[0].type = INPUT_MOUSE;
    Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[1].type = INPUT_MOUSE;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    ok_int(SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)), ARRAYSIZE(Input));
    while (!ClickedWindow && MsgWaitForMultipleObjects(0, NULL, FALSE, 1000, QS_ALLINPUT) == WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return ClickedWindow;
}

static VOID
SetLayered(
    _In_ HWND Window,
    _In_ BOOL Layered)
{
    LONG ExStyle = GetWindowLongW(Window, GWL_EXSTYLE);

    SetWindowLongW(Window, GWL_EXSTYLE, Layered ? (ExStyle | WS_EX_LAYERED) : (ExStyle & ~WS_EX_LAYERED));
    ok_int(!!(GetWindowLongW(Window, GWL_EXSTYLE) & WS_EX_LAYERED), !!Layered);
}

static VOID
TestTransparentBeforeShow(
    _In_ HWND Below)
{
    HWND Window = CreateHitWindow(0), Hit, Clicked;

    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;

    SetLayered(Window, TRUE);
    ok_int(SetLayeredWindowAttributes(Window, 0, 0, LWA_ALPHA), TRUE);
    ShowWindow(Window, SW_SHOWNA);
    Hit = HitWindow();
    ok(Hit == Below, "Transparent window: hit %p, expected the window below %p\n", Hit, Below);

    SetLayered(Window, FALSE);
    Hit = HitWindow();
    ok(Hit == Window, "No longer layered: hit %p, expected %p\n", Hit, Window);
    Clicked = ClickWindow();
    ok(Clicked == Window, "No longer layered: click went to %p, expected %p\n", Clicked, Window);

    DestroyWindow(Window);
}

static VOID
TestTransparentWhileShown(
    _In_ HWND Below)
{
    HWND Window = CreateHitWindow(WS_VISIBLE), Hit, Clicked;

    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;

    Hit = HitWindow();
    ok(Hit == Window, "Opaque window: hit %p, expected %p\n", Hit, Window);
    SetLayered(Window, TRUE);
    ok_int(SetLayeredWindowAttributes(Window, 0, 0, LWA_ALPHA), TRUE);
    Hit = HitWindow();
    ok(Hit == Below, "Transparent window: hit %p, expected the window below %p\n", Hit, Below);

    SetLayered(Window, FALSE);
    Hit = HitWindow();
    ok(Hit == Window, "No longer layered: hit %p, expected %p\n", Hit, Window);
    Clicked = ClickWindow();
    ok(Clicked == Window, "No longer layered: click went to %p, expected %p\n", Clicked, Window);

    SetLayered(Window, TRUE);
    Hit = HitWindow();
    ok(Hit == Window, "Layered again without attributes: hit %p, expected %p\n", Hit, Window);
    Clicked = ClickWindow();
    ok(Clicked == Window, "Layered again without attributes: click went to %p, expected %p\n", Clicked, Window);

    DestroyWindow(Window);
}

START_TEST(LayeredHitTest)
{
    WNDCLASSW Class = {0};
    HWND Below, Hit;

    Class.lpfnWndProc = HitWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = HIT_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    Below = CreateHitWindow(WS_VISIBLE);

    ok(Below != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Below)
        return;
    Hit = HitWindow();
    ok(Hit == Below, "Hit %p, expected the window below %p\n", Hit, Below);

    TestTransparentBeforeShow(Below);
    TestTransparentWhileShown(Below);

    DestroyWindow(Below);
    UnregisterClassW(HIT_CLASS, GetModuleHandleW(NULL));
}
