/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests that a per-pixel alpha layered window composes its transparent pixels as the desktop beneath
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>
#include <versionhelpers.h>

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
    LayerFlush();
    for (i = 0; i < (LONG)_countof(Points); i++)
    {
        COLORREF Pixel = LayerScreenPixel(LAYER_X + Points[i].x, LAYER_Y + Points[i].y);

        ok(LayerColorNear(Pixel, RGB(255, 0, 0)),
           "show first %d: the layered window shows %#lx at (%ld,%ld), expected the red it was given with its new size\n",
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

static BOOL
IsComposed(VOID)
{
    HRESULT (WINAPI *pDwmIsCompositionEnabled)(BOOL *) = NULL;
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    BOOL Enabled = FALSE;

    if (Dwm)
        pDwmIsCompositionEnabled = (PVOID)GetProcAddress(Dwm, "DwmIsCompositionEnabled");
    if (pDwmIsCompositionEnabled && FAILED(pDwmIsCompositionEnabled(&Enabled)))
        Enabled = FALSE;
    if (Dwm)
        FreeLibrary(Dwm);
    return Enabled;
}

#define BACKDROP_COLOR RGB(0, 160, 0)
#define BLENDED_COLOR RGB(128, 80, 0)
#define CHANGED_COLOR RGB(0, 0, 160)
#define CHANGED_BLENDED_COLOR RGB(128, 0, 80)
#define HUGE_SIZE 30000
#define HALF_RED 0x80800000
#define HALF_BLUE 0x80000080

static void
CheckLayerPixel(
    _In_ int X,
    _In_ int Y,
    _In_ COLORREF Expected,
    _In_ PCSTR Step)
{
    COLORREF Color;

    LayerFlush();
    Color = LayerScreenPixel(X, Y);
    ok(LayerColorNear(Color, Expected), "%s: the pixel at %d,%d is %#lx instead of %#lx\n", Step, X, Y, Color, Expected);
}

static BOOL
UpdateLayer(
    _In_ HWND Window,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ ULONG Pixel)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 100, -80, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    POINT Position = {X, Y}, Source = {0, 0};
    SIZE Size = {100, 80};
    HDC Memory = CreateCompatibleDC(NULL);
    PULONG Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    BOOL Result = FALSE;
    HGDIOBJ Old;

    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (Bitmap && Bits)
    {
        for (LONG i = 0; i < Size.cx * Size.cy; i++)
            Bits[i] = Pixel;
        Old = SelectObject(Memory, Bitmap);
        Result = UpdateLayeredWindow(Window, NULL, &Position, &Size, Memory, &Source, 0, &Blend, ULW_ALPHA);
        ok(Result, "UpdateLayeredWindow failed, error %lu\n", GetLastError());
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Result;
}

static BOOL
UpdateHalfRed(
    _In_ HWND Window,
    _In_ LONG X,
    _In_ LONG Y)
{
    return UpdateLayer(Window, X, Y, HALF_RED);
}

static HWND
CreateLayer(VOID)
{
    HWND Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"static", NULL,
                                  WS_POPUP, 180, 140, 100, 80, NULL, NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    return Window;
}

/* The picture needs one bit per pixel and fits in memory, the copy with the screen's format does not have to.
   A refused update has to leave the window with its old picture and place */
static void
TestHugeUpdate(
    _In_ HWND Window)
{
    RECT Expected, Rect;
    POINT Source = {0, 0};
    SIZE Size = {HUGE_SIZE, HUGE_SIZE};
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateBitmap(HUGE_SIZE, HUGE_SIZE, 1, 1, NULL);
    HGDIOBJ Old;
    BOOL Result;
    DWORD Error;

    ok(Bitmap != NULL, "CreateBitmap failed, error %lu\n", GetLastError());
    if (!Bitmap)
    {
        DeleteDC(Memory);
        return;
    }
    Old = SelectObject(Memory, Bitmap);
    ok(PatBlt(Memory, 0, 0, HUGE_SIZE, HUGE_SIZE, BLACKNESS), "PatBlt failed\n");
    GetWindowRect(Window, &Expected);
    SetLastError(0xdeadbeef);
    Result = UpdateLayeredWindow(Window, NULL, NULL, &Size, Memory, &Source, 0, NULL, ULW_OPAQUE);
    Error = GetLastError();
    trace("The huge update returned %d, error %lu\n", Result, Error);
    if (Result)
        SetRect(&Expected, Expected.left, Expected.top, Expected.left + HUGE_SIZE, Expected.top + HUGE_SIZE);
    else
        ok(Error == ERROR_NOT_ENOUGH_MEMORY, "The refused update returned error %lu\n", Error);
    GetWindowRect(Window, &Rect);
    ok(EqualRect(&Rect, &Expected), "The window is at %ld,%ld-%ld,%ld after the huge update\n", Rect.left, Rect.top,
       Rect.right, Rect.bottom);
    if (!Result)
        CheckLayerPixel(230, 180, BLENDED_COLOR, "refused update");
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ShowWindow(Window, SW_HIDE);
    CheckLayerPixel(230, 180, BACKDROP_COLOR, "hidden after the huge update");
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateHalfRed(Window, 180, 140);
    CheckLayerPixel(230, 180, BLENDED_COLOR, "updated after the huge update");
    CheckLayerPixel(300, 180, BACKDROP_COLOR, "beside the window after the huge update");
}

static void
TestChangedBackdrop(
    _In_ HWND Backdrop)
{
    HBRUSH Changed = CreateSolidBrush(CHANGED_COLOR), Old;

    Old = (HBRUSH)SetClassLongPtrW(Backdrop, GCLP_HBRBACKGROUND, (LONG_PTR)Changed);
    InvalidateRect(Backdrop, NULL, TRUE);
    UpdateWindow(Backdrop);
    CheckLayerPixel(300, 180, CHANGED_COLOR, "backdrop changed, beside the window");
    CheckLayerPixel(230, 180, CHANGED_BLENDED_COLOR, "backdrop changed");
    SetClassLongPtrW(Backdrop, GCLP_HBRBACKGROUND, (LONG_PTR)Old);
    InvalidateRect(Backdrop, NULL, TRUE);
    UpdateWindow(Backdrop);
    CheckLayerPixel(230, 180, BLENDED_COLOR, "backdrop changed back");
    DeleteObject(Changed);
}

static HWND
CreatePlainWindow(
    _In_ LONG X,
    _In_ LONG Y)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"LayeredWindowPlain", NULL,
                                  WS_POPUP, X, Y, 60, 60, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    return Window;
}

static void
CheckOverlap(
    _In_ COLORREF Lower,
    _In_ COLORREF Both,
    _In_ COLORREF Upper,
    _In_ PCSTR Step)
{
    CheckLayerPixel(200, 150, Lower, Step);
    CheckLayerPixel(250, 190, Both, Step);
    CheckLayerPixel(310, 230, Upper, Step);
}

/* The upper window shows the lower one through it, whichever of the two or the window beneath them changes */
static void
TestOverlappingLayers(
    _In_ HWND Backdrop)
{
    const COLORREF Red = BLENDED_COLOR, Blue = RGB(0, 80, 128), BlueOnRed = RGB(64, 40, 128), RedOnBlue = RGB(128, 40, 64);
    HBRUSH Changed = CreateSolidBrush(CHANGED_COLOR), Old;
    HWND Lower = CreateLayer(), Upper = CreateLayer();

    if (Lower && Upper && UpdateLayer(Lower, 180, 140, HALF_RED) && UpdateLayer(Upper, 220, 160, HALF_BLUE))
    {
        ShowWindow(Lower, SW_SHOWNOACTIVATE);
        SetWindowPos(Upper, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        CheckOverlap(Red, BlueOnRed, Blue, "two layers");

        Old = (HBRUSH)SetClassLongPtrW(Backdrop, GCLP_HBRBACKGROUND, (LONG_PTR)Changed);
        InvalidateRect(Backdrop, NULL, TRUE);
        UpdateWindow(Backdrop);
        CheckOverlap(RGB(128, 0, 80), RGB(64, 0, 168), RGB(0, 0, 208), "two layers, backdrop changed");
        SetClassLongPtrW(Backdrop, GCLP_HBRBACKGROUND, (LONG_PTR)Old);
        InvalidateRect(Backdrop, NULL, TRUE);
        UpdateWindow(Backdrop);
        CheckOverlap(Red, BlueOnRed, Blue, "two layers, backdrop changed back");

        UpdateLayer(Lower, 180, 140, HALF_BLUE);
        CheckOverlap(Blue, RGB(0, 40, 192), Blue, "lower layer updated");
        UpdateLayer(Lower, 180, 140, HALF_RED);
        CheckOverlap(Red, BlueOnRed, Blue, "lower layer updated again");

        SetWindowPos(Lower, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        CheckOverlap(Red, RedOnBlue, Blue, "lower layer raised");
        SetWindowPos(Upper, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        CheckOverlap(Red, BlueOnRed, Blue, "upper layer raised");

        SetWindowPos(Lower, NULL, 320, 240, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        CheckOverlap(BACKDROP_COLOR, Blue, Blue, "lower layer moved away");
        SetWindowPos(Lower, NULL, 180, 140, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        CheckOverlap(Red, BlueOnRed, Blue, "lower layer moved back");
        ShowWindow(Upper, SW_HIDE);
        CheckOverlap(Red, Red, BACKDROP_COLOR, "upper layer hidden");
        ShowWindow(Upper, SW_SHOWNOACTIVATE);
        ShowWindow(Lower, SW_HIDE);
        CheckOverlap(BACKDROP_COLOR, Blue, Blue, "lower layer hidden");
    }
    if (Upper)
        DestroyWindow(Upper);
    if (Lower)
        DestroyWindow(Lower);
    CheckOverlap(BACKDROP_COLOR, BACKDROP_COLOR, BACKDROP_COLOR, "two layers destroyed");
    DeleteObject(Changed);
}

/* A plain window appears, moves and disappears beneath the layered window */
static void
TestPlainWindowBeneath(
    _In_ HWND Backdrop,
    _In_ HWND Window)
{
    HWND Plain = CreatePlainWindow(200, 150);

    if (!Plain)
        return;
    SetWindowPos(Plain, Window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    UpdateWindow(Plain);
    CheckLayerPixel(230, 180, CHANGED_BLENDED_COLOR, "plain window shown beneath");
    SetWindowPos(Plain, NULL, 320, 260, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateWindow(Plain);
    UpdateWindow(Backdrop);
    CheckLayerPixel(230, 180, BLENDED_COLOR, "plain window moved away");
    CheckLayerPixel(350, 290, CHANGED_COLOR, "plain window moved away, new place");
    SetWindowPos(Plain, NULL, 200, 150, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateWindow(Plain);
    UpdateWindow(Backdrop);
    CheckLayerPixel(230, 180, CHANGED_BLENDED_COLOR, "plain window moved back");
    DestroyWindow(Plain);
    UpdateWindow(Backdrop);
    CheckLayerPixel(230, 180, BLENDED_COLOR, "plain window destroyed");
}

/* Two windows beneath the layered window paint at the same time, and the first one finishes first */
static void
TestTwoPainters(
    _In_ HWND Backdrop,
    _In_ HWND Window)
{
    HBRUSH Changed = CreateSolidBrush(RGB(160, 160, 0));
    HWND Plain = CreatePlainWindow(200, 150);
    PAINTSTRUCT First, Second;
    RECT Rect;

    if (Plain)
    {
        SetWindowPos(Plain, Window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        UpdateWindow(Plain);
        InvalidateRect(Backdrop, NULL, TRUE);
        InvalidateRect(Plain, NULL, TRUE);
        ok(BeginPaint(Backdrop, &First) != NULL, "BeginPaint failed, error %lu\n", GetLastError());
        ok(BeginPaint(Plain, &Second) != NULL, "BeginPaint failed, error %lu\n", GetLastError());
        EndPaint(Backdrop, &First);
        GetClientRect(Plain, &Rect);
        FillRect(Second.hdc, &Rect, Changed);
        EndPaint(Plain, &Second);
        CheckLayerPixel(230, 180, RGB(208, 80, 0), "two windows painted at once");
        CheckLayerPixel(190, 180, BLENDED_COLOR, "two windows painted at once, beside the upper one");
        DestroyWindow(Plain);
        UpdateWindow(Backdrop);
        CheckLayerPixel(230, 180, BLENDED_COLOR, "two windows painted at once, upper one destroyed");
    }
    DeleteObject(Changed);
}

/* A window that nobody can see paints beneath the layered window without touching the screen */
static void
TestCoveredPainter(VOID)
{
    PAINTSTRUCT Paint;
    HWND Covered = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"LayeredWindowBackdrop", NULL, WS_POPUP, 180, 140,
                                   100, 80, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Covered != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Covered)
        return;
    ShowWindow(Covered, SW_SHOWNOACTIVATE);
    ok(BeginPaint(Covered, &Paint) != NULL, "BeginPaint failed, error %lu\n", GetLastError());
    CheckLayerPixel(230, 180, BLENDED_COLOR, "a covered window paints");
    EndPaint(Covered, &Paint);
    CheckLayerPixel(230, 180, BLENDED_COLOR, "a covered window has painted");
    DestroyWindow(Covered);
}

static void
TestMovedByAnotherProcess(
    _In_ HWND Window)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Info;
    DWORD ExitCode = 0;
    MSG Message;

    GetModuleFileNameW(NULL, Path, _countof(Path));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%ls\" LayeredWindowAlpha move %Iu", Path, (UINT_PTR)Window);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "CreateProcessW failed, error %lu\n", GetLastError());
        return;
    }
    while (MsgWaitForMultipleObjects(1, &Info.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(GetExitCodeProcess(Info.hProcess, &ExitCode) && ExitCode == TRUE, "The other process did not move the window\n");
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    CheckLayerPixel(200, 260, BACKDROP_COLOR, "moved by another process, old place");
    CheckLayerPixel(200, 180, BLENDED_COLOR, "moved by another process, new place");
    UpdateHalfRed(Window, 180, 200);
}

/* The window keeps its picture, and what lies beneath it stays intact, when it is updated, moved and hidden.
   The backdrop keeps windows of other processes from painting beneath it */
static void
TestLayeredPicture(VOID)
{
    WNDCLASSW Class = {0}, Plain;
    HWND Backdrop, Window;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LayeredWindowBackdrop";
    Class.hbrBackground = CreateSolidBrush(BACKDROP_COLOR);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Plain = Class;
    Plain.lpszClassName = L"LayeredWindowPlain";
    Plain.hbrBackground = CreateSolidBrush(CHANGED_COLOR);
    ok(RegisterClassW(&Plain) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Backdrop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, Class.lpszClassName, NULL, WS_POPUP,
                               140, 100, 300, 240, NULL, NULL, Class.hInstance, NULL);
    ok(Backdrop != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Backdrop)
    {
        ShowWindow(Backdrop, SW_SHOWNOACTIVATE);
        UpdateWindow(Backdrop);
        CheckLayerPixel(230, 180, BACKDROP_COLOR, "backdrop");
        TestContentWithNewSize(FALSE);
        TestContentWithNewSize(TRUE);
        TestBlendWithoutSource();
        TestLayeredAlpha(FALSE);
        TestLayeredAlpha(TRUE);

        Window = CreateLayer();
        if (Window)
        {
            ShowWindow(Window, SW_SHOWNOACTIVATE);
            if (IsReactOS() && IsComposed())
            {
                /* FIXME: the compositor shows a layered window that has no picture yet */
                skip("The compositor shows a layered window without a picture\n");
            }
            else
            {
                CheckLayerPixel(230, 180, BACKDROP_COLOR, "shown without a picture");
                InvalidateRect(Backdrop, NULL, TRUE);
                UpdateWindow(Backdrop);
                CheckLayerPixel(230, 180, BACKDROP_COLOR, "backdrop painted again");
            }
            if (UpdateHalfRed(Window, 180, 140))
            {
                CheckLayerPixel(230, 180, BLENDED_COLOR, "first update");
                UpdateHalfRed(Window, 180, 140);
                CheckLayerPixel(230, 180, BLENDED_COLOR, "second update");
                TestChangedBackdrop(Backdrop);
                TestCoveredPainter();
                TestPlainWindowBeneath(Backdrop, Window);
                TestTwoPainters(Backdrop, Window);
                TestHugeUpdate(Window);
                SetWindowPos(Window, NULL, 220, 140, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                CheckLayerPixel(200, 180, BACKDROP_COLOR, "moved, old place");
                CheckLayerPixel(250, 180, BLENDED_COLOR, "moved, shared place");
                CheckLayerPixel(300, 180, BLENDED_COLOR, "moved, new place");
                UpdateHalfRed(Window, 180, 200);
                CheckLayerPixel(300, 180, BACKDROP_COLOR, "moved by an update, old place");
                CheckLayerPixel(200, 260, BLENDED_COLOR, "moved by an update, new place");
                TestMovedByAnotherProcess(Window);
                ShowWindow(Window, SW_HIDE);
                CheckLayerPixel(200, 260, BACKDROP_COLOR, "hidden");
                ShowWindow(Window, SW_SHOWNOACTIVATE);
                CheckLayerPixel(200, 260, BLENDED_COLOR, "shown again");
            }
            DestroyWindow(Window);
            CheckLayerPixel(200, 260, BACKDROP_COLOR, "destroyed");
        }
        Window = CreateLayer();
        if (Window)
        {
            if (UpdateHalfRed(Window, 180, 140))
            {
                CheckLayerPixel(230, 180, BACKDROP_COLOR, "updated while hidden");
                ShowWindow(Window, SW_SHOWNOACTIVATE);
                CheckLayerPixel(230, 180, BLENDED_COLOR, "shown after the update");
            }
            DestroyWindow(Window);
        }
        TestOverlappingLayers(Backdrop);
        SetWindowLongW(Backdrop, GWL_EXSTYLE, GetWindowLongW(Backdrop, GWL_EXSTYLE) | WS_EX_LAYERED);
        CheckLayerPixel(230, 180, BACKDROP_COLOR, "layered while visible");
        InvalidateRect(Backdrop, NULL, TRUE);
        UpdateWindow(Backdrop);
        CheckLayerPixel(230, 180, BACKDROP_COLOR, "layered while visible, painted again");
        DestroyWindow(Backdrop);
    }
    UnregisterClassW(Plain.lpszClassName, Plain.hInstance);
    DeleteObject(Plain.hbrBackground);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    DeleteObject(Class.hbrBackground);
}

START_TEST(LayeredWindowAlpha)
{
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 4 && !strcmp(Arguments[2], "move"))
    {
        ExitProcess(SetWindowPos((HWND)(UINT_PTR)_strtoui64(Arguments[3], NULL, 10), NULL, 180, 140, 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) ? TRUE : FALSE);
    }

    TestLayeredPicture();
}
