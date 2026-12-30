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

static VOID
TestLayeredPixels(
    _In_ HWND Below)
{
    BITMAPINFO Info = {0};
    BLENDFUNCTION Blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    POINT Position = {HIT_X, HIT_Y}, Origin = {0, 0};
    POINT First = {HIT_X + 31, HIT_Y + 17};
    POINT Second = {First.x + 1, First.y};
    SIZE Size = {HIT_SIZE, HIT_SIZE};
    DWORD *Pixels = NULL, *Pair;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC Memory;
    HWND Window = CreateHitWindow(0);

    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;
    SetLayered(Window, TRUE);
    Memory = CreateCompatibleDC(NULL);
    ok(Memory != NULL, "CreateCompatibleDC failed with %lu\n", GetLastError());
    if (!Memory)
        goto Destroy;

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = HIT_SIZE;
    Info.bmiHeader.biHeight = -HIT_SIZE;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    ok(Bitmap && Pixels, "CreateDIBSection failed with %lu\n", GetLastError());
    if (!Bitmap || !Pixels)
        goto Cleanup;
    Old = SelectObject(Memory, Bitmap);
    ok(Old != NULL, "SelectObject failed with %lu\n", GetLastError());
    if (!Old)
        goto Cleanup;

    memset(Pixels, 0xff, sizeof(*Pixels) * HIT_SIZE * HIT_SIZE);
    Pair = Pixels + (First.y - HIT_Y) * HIT_SIZE + (First.x - HIT_X);
    Pair[0] = 0;
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Origin, 0, &Blend, ULW_ALPHA),
       "Alpha update failed with %lu\n", GetLastError());
    ShowWindow(Window, SW_SHOWNA);
    ok(WindowFromPoint(First) == Below, "Transparent pixel blocked the window below\n");
    ok(WindowFromPoint(Second) == Window, "Opaque neighbor missed the layered window\n");

    Pair[0] = 0xff000000;
    Pair[1] = 0;
    ok(WindowFromPoint(First) == Below, "Editing the source changed the window before the update\n");
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Origin, 0, &Blend, ULW_ALPHA),
       "Second alpha update failed with %lu\n", GetLastError());
    ok(WindowFromPoint(First) == Window, "Repainted pixel still transparent\n");
    ok(WindowFromPoint(Second) == Below, "New transparent pixel blocked the window below\n");

    Pair[0] = 0x00123456;
    Pair[1] = 0x00563412;
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Origin, RGB(0x12, 0x34, 0x56), NULL, ULW_COLORKEY),
       "Color key update failed with %lu\n", GetLastError());
    ok(WindowFromPoint(First) == Below, "Color key blocked the window below\n");
    ok(WindowFromPoint(Second) == Window, "Non-key pixel missed the layered window\n");

    Pair[0] = 0xff123456;
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Origin, RGB(0x12, 0x34, 0x56), NULL, ULW_COLORKEY),
       "High byte update failed with %lu\n", GetLastError());
    ok(WindowFromPoint(First) == Below, "Matching RGB with a nonzero high byte blocked the window below\n");

    Pair[1] = 0;
    EnableWindow(Window, FALSE);
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Origin, RGB(0, 0, 0), NULL, ULW_COLORKEY),
       "Black key update failed with %lu\n", GetLastError());
    ok(WindowFromPoint(Second) == Below, "Disabled overlay blocked a black key pixel\n");
    EnableWindow(Window, TRUE);
    ok(WindowFromPoint(First) == Window, "Old color key still transparent\n");
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Origin, 0, NULL, ULW_OPAQUE),
       "Opaque update failed with %lu\n", GetLastError());
    ok(WindowFromPoint(Second) == Window, "Opaque black pixel missed the layered window\n");

    SelectObject(Memory, Old);
Cleanup:
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
Destroy:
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
    TestLayeredPixels(Below);

    DestroyWindow(Below);
    UnregisterClassW(HIT_CLASS, GetModuleHandleW(NULL));
}
