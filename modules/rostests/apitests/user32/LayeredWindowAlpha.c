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
LayerFlush(VOID)
{
    HRESULT (WINAPI *pDwmFlush)(VOID) = NULL;
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    MSG Message;
    HRESULT hr;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    if (Dwm)
        pDwmFlush = (PVOID)GetProcAddress(Dwm, "DwmFlush");
    if (pDwmFlush)
    {
        hr = pDwmFlush();
        ok(hr == S_OK || hr == DWM_E_COMPOSITIONDISABLED, "DwmFlush returned %#lx\n", hr);
    }
    if (Dwm)
        FreeLibrary(Dwm);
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
    LayerFlush();
    Before = LayerScreenPixel(LAYER_X + LAYER_WIDTH / 4, LAYER_Y + LAYER_HEIGHT / 2);
    if (ShowFirst)
    {
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        LayerFlush();
    }
    ok(UpdateLayeredWindow(Window, Screen, &Position, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA),
       "UpdateLayeredWindow failed, error %lu\n", GetLastError());
    if (!ShowFirst)
        ShowWindow(Window, SW_SHOWNOACTIVATE);
    LayerFlush();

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

static void
TestBlendWithoutSource(void)
{
    WNDCLASSW Class = {0};
    BITMAPINFO Info = {0};
    BLENDFUNCTION Blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    POINT Position = {LAYER_X, LAYER_Y}, Source = {0, 0};
    POINT Inside = {LAYER_X + LAYER_WIDTH / 2, LAYER_Y + LAYER_HEIGHT / 2};
    SIZE Size = {LAYER_WIDTH, LAYER_HEIGHT};
    PULONG Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    HDC Memory;
    HWND Window;
    LONG i;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LayeredBlendTest";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LayeredBlendTest", NULL, WS_POPUP,
                             LAYER_X, LAYER_Y, LAYER_WIDTH, LAYER_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = LAYER_WIDTH;
    Info.bmiHeader.biHeight = -LAYER_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Memory = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (!Bitmap || !Bits)
    {
        DeleteDC(Memory);
        DestroyWindow(Window);
        return;
    }
    for (i = 0; i < LAYER_WIDTH * LAYER_HEIGHT; i++)
        Bits[i] = 0xFFFF0000;
    Old = SelectObject(Memory, Bitmap);

    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA),
       "UpdateLayeredWindow with content failed, error %lu\n", GetLastError());
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    ok(WindowFromPoint(Inside) == Window, "An opaque layered window is not hit at its centre, %p is\n",
       WindowFromPoint(Inside));

    Blend.SourceConstantAlpha = 0;
    ok(UpdateLayeredWindow(Window, NULL, NULL, NULL, NULL, NULL, 0, &Blend, ULW_ALPHA),
       "UpdateLayeredWindow without content failed, error %lu\n", GetLastError());
    ok(WindowFromPoint(Inside) != Window, "A layered window updated to constant alpha 0 is still hit\n");

    Blend.SourceConstantAlpha = 255;
    ok(UpdateLayeredWindow(Window, NULL, NULL, NULL, NULL, NULL, 0, &Blend, ULW_ALPHA),
       "UpdateLayeredWindow without content failed, error %lu\n", GetLastError());
    ok(WindowFromPoint(Inside) == Window, "A layered window updated back to constant alpha 255 is not hit, %p is\n",
       WindowFromPoint(Inside));

    Blend.SourceConstantAlpha = 0;
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA),
       "UpdateLayeredWindow with content failed, error %lu\n", GetLastError());
    ok(WindowFromPoint(Inside) != Window, "A layered window drawn with constant alpha 0 is still hit\n");

    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    DestroyWindow(Window);
    UnregisterClassW(L"LayeredBlendTest", Class.hInstance);
}

static void
TestContentWithNewSize(
    _In_ BOOL ShowFirst)
{
    WNDCLASSW Class = {0};
    BITMAPINFO Info = {0};
    BLENDFUNCTION Blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    POINT Position = {LAYER_X, LAYER_Y}, Source = {0, 0};
    SIZE Size = {LAYER_WIDTH, LAYER_HEIGHT};
    static const POINT Points[] = {{2, 2}, {LAYER_WIDTH / 2, LAYER_HEIGHT / 2}, {LAYER_WIDTH - 1, LAYER_HEIGHT - 1}};
    PULONG Bits = NULL, Printed = NULL;
    HBITMAP Bitmap, Print;
    HGDIOBJ Old, OldPrint;
    HDC Memory, PrintDc;
    HWND Window;
    RECT Rect = {0};
    LONG i;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LayeredSizeTest";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LayeredSizeTest", NULL, WS_POPUP,
                             LAYER_X, LAYER_Y, 8, 8, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = LAYER_WIDTH;
    Info.bmiHeader.biHeight = -LAYER_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Memory = CreateCompatibleDC(NULL);
    PrintDc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    Print = CreateDIBSection(PrintDc, &Info, DIB_RGB_COLORS, (PVOID *)&Printed, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL && Print != NULL && Printed != NULL, "CreateDIBSection failed\n");
    if (!Bitmap || !Bits || !Print || !Printed)
    {
        DeleteDC(PrintDc);
        DeleteDC(Memory);
        DestroyWindow(Window);
        return;
    }
    for (i = 0; i < LAYER_WIDTH * LAYER_HEIGHT; i++)
        Bits[i] = 0xFFFF0000;
    Old = SelectObject(Memory, Bitmap);
    OldPrint = SelectObject(PrintDc, Print);

    if (ShowFirst)
        ShowWindow(Window, SW_SHOWNOACTIVATE);
    ok(UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA),
       "show first %d: UpdateLayeredWindow with a new size failed, error %lu\n", ShowFirst, GetLastError());
    if (!ShowFirst)
        ShowWindow(Window, SW_SHOWNOACTIVATE);
    GetWindowRect(Window, &Rect);
    ok(Rect.right - Rect.left == LAYER_WIDTH && Rect.bottom - Rect.top == LAYER_HEIGHT,
       "show first %d: the layered window is %ldx%ld, expected %dx%d\n", ShowFirst, Rect.right - Rect.left,
       Rect.bottom - Rect.top, LAYER_WIDTH, LAYER_HEIGHT);
    ok(PrintWindow(Window, PrintDc, 0), "show first %d: PrintWindow failed, error %lu\n", ShowFirst, GetLastError());
    for (i = 0; i < (LONG)_countof(Points); i++)
    {
        ULONG Pixel = Printed[Points[i].y * LAYER_WIDTH + Points[i].x];

        ok((Pixel & 0xFFFFFF) == 0xFF0000,
           "show first %d: the layered window shows %08lx at (%ld,%ld), expected the red it was given with its new size\n",
           ShowFirst, Pixel, Points[i].x, Points[i].y);
    }

    SelectObject(PrintDc, OldPrint);
    SelectObject(Memory, Old);
    DeleteObject(Print);
    DeleteObject(Bitmap);
    DeleteDC(PrintDc);
    DeleteDC(Memory);
    DestroyWindow(Window);
    UnregisterClassW(L"LayeredSizeTest", Class.hInstance);
}

START_TEST(LayeredWindowAlpha)
{
    TestContentWithNewSize(FALSE);
    TestContentWithNewSize(TRUE);
    TestBlendWithoutSource();
    TestLayeredAlpha(FALSE);
    TestLayeredAlpha(TRUE);
}
