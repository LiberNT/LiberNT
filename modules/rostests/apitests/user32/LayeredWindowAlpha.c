/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests that a per-pixel alpha layered window composes its transparent pixels as the desktop beneath
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define LAYER_X 160
#define LAYER_Y 120
#define LAYER_WIDTH 240
#define LAYER_HEIGHT 160

static COLORREF
LayerScreenPixel(
    _In_ int X,
    _In_ int Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = GetPixel(Screen, X, Y);

    ReleaseDC(NULL, Screen);
    return Color;
}

static BOOL
LayerColorNear(
    _In_ COLORREF Left,
    _In_ COLORREF Right)
{
    return abs(GetRValue(Left) - GetRValue(Right)) <= 24 &&
           abs(GetGValue(Left) - GetGValue(Right)) <= 24 &&
           abs(GetBValue(Left) - GetBValue(Right)) <= 24;
}

static void
LayerPump(
    _In_ DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Message;

    while (GetTickCount() - Start < Milliseconds)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        Sleep(10);
    }
}

static void
TestLayeredAlpha(
    _In_ BOOL ShowFirst)
{
    BITMAPINFO Info = {0};
    BLENDFUNCTION Blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    POINT Position = {LAYER_X, LAYER_Y}, Source = {0, 0};
    SIZE Size = {LAYER_WIDTH, LAYER_HEIGHT};
    COLORREF Before, Transparent, Opaque;
    PULONG Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC Screen, Memory;
    HWND Window;
    LONG X, Y;

    Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"static", NULL, WS_POPUP,
                             LAYER_X, LAYER_Y, LAYER_WIDTH, LAYER_HEIGHT, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = LAYER_WIDTH;
    Info.bmiHeader.biHeight = -LAYER_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Screen = GetDC(NULL);
    Memory = CreateCompatibleDC(Screen);
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (!Bitmap || !Bits)
    {
        DeleteDC(Memory);
        ReleaseDC(NULL, Screen);
        DestroyWindow(Window);
        return;
    }
    for (Y = 0; Y < LAYER_HEIGHT; Y++)
    {
        for (X = 0; X < LAYER_WIDTH; X++)
            Bits[Y * LAYER_WIDTH + X] = (X < LAYER_WIDTH / 2) ? 0x00000000 : 0xFFFF0000;
    }
    Old = SelectObject(Memory, Bitmap);
    LayerPump(200);
    Before = LayerScreenPixel(LAYER_X + LAYER_WIDTH / 4, LAYER_Y + LAYER_HEIGHT / 2);
    if (ShowFirst)
    {
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        LayerPump(200);
    }
    ok(UpdateLayeredWindow(Window, Screen, &Position, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA),
       "UpdateLayeredWindow failed, error %lu\n", GetLastError());
    if (!ShowFirst)
        ShowWindow(Window, SW_SHOWNOACTIVATE);
    LayerPump(600);

    Transparent = LayerScreenPixel(LAYER_X + LAYER_WIDTH / 4, LAYER_Y + LAYER_HEIGHT / 2);
    Opaque = LayerScreenPixel(LAYER_X + 3 * LAYER_WIDTH / 4, LAYER_Y + LAYER_HEIGHT / 2);
    ok(LayerColorNear(Transparent, Before), "show first %d: transparent pixel is %#lx, the desktop was %#lx\n", ShowFirst, Transparent, Before);
    ok(GetRValue(Opaque) >= 200 && GetGValue(Opaque) <= 60 && GetBValue(Opaque) <= 60, "show first %d: opaque pixel is %#lx\n", ShowFirst, Opaque);

    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    DestroyWindow(Window);
}

START_TEST(LayeredWindowAlpha)
{
    TestLayeredAlpha(FALSE);
    TestLayeredAlpha(TRUE);
}
