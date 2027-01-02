/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window whose program has not drawn into it yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <dwmapi.h>

#define WIDTH 300
#define HEIGHT 200
#define STRIP 200

static LRESULT CALLBACK UndrawnProc(HWND Wnd, UINT Msg, WPARAM WParam, LPARAM LParam)
{
    return Msg == WM_ERASEBKGND ? 1 : DefWindowProcW(Wnd, Msg, WParam, LParam);
}

static void ReadRow(HDC Source, int X, int Y, COLORREF *Row)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), STRIP, -1, 1, 32, BI_RGB}};
    HDC Memory = CreateCompatibleDC(Source);
    HBITMAP Bitmap, Old;
    COLORREF *Bits;
    int Index;

    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "No bitmap\n");
    Old = SelectObject(Memory, Bitmap);
    ok(BitBlt(Memory, 0, 0, STRIP, 1, Source, X, Y, SRCCOPY), "BitBlt failed\n");
    GdiFlush();
    for (Index = 0; Index < STRIP; Index++)
        Row[Index] = Bits[Index] & 0xFFFFFF;
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
}

static HWND CreateStill(LPCWSTR Class, DWORD Style, int X, int Y, int Width, int Height)
{
    BOOL Still = TRUE;
    HWND Wnd;

    Wnd = CreateWindowExW(WS_EX_TOPMOST, Class, L"", Style, X, Y, Width, Height, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Wnd != NULL, "No window of class %ls\n", Class);
    ok(DwmSetWindowAttribute(Wnd, DWMWA_TRANSITIONS_FORCEDISABLED, &Still, sizeof(Still)) == S_OK,
       "The transitions could not be turned off\n");
    ShowWindow(Wnd, SW_SHOWNOACTIVATE);
    return Wnd;
}

/* Counts the pixels of the screen that differ from those of the window below, a frame at a time while none does */
static int CountOwn(HDC ScreenDc, const COLORREF *Below, int Frames)
{
    COLORREF Row[STRIP];
    int Index, Own = 0;

    while (Own == 0 && Frames-- > 0)
    {
        DwmFlush();
        ReadRow(ScreenDc, 140, 108, Row);
        for (Index = 0; Index < STRIP; Index++)
            Own += Row[Index] != Below[Index];
    }
    return Own;
}

static void TestUndrawn(LPCWSTR Class, DWORD Style, BOOL Shown)
{
    COLORREF Below[STRIP], Row[STRIP];
    HDC ScreenDc = GetDC(NULL), Dc;
    HWND Under, Wnd;
    int Index, Own;

    Under = CreateStill(L"UndrawnUnder", WS_POPUP, 90, 90, WIDTH + 20, HEIGHT + 20);
    UpdateWindow(Under);
    GdiFlush();
    for (Index = 0; Index < STRIP; Index++)
        Below[Index] = 0;
    CountOwn(ScreenDc, Below, 100);
    DwmFlush();
    ReadRow(ScreenDc, 140, 108, Below);
    for (Index = 0, Own = 0; Index < STRIP; Index++)
        Own += Below[Index] == RGB(255, 0, 255);
    ok(Own == STRIP, "%d pixels of the window below are on the screen, the first is 0x%06lx\n", Own, Below[0]);

    Wnd = CreateStill(Class, Style, 100, 100, WIDTH, HEIGHT);
    Own = CountOwn(ScreenDc, Below, Shown ? 1000 : 20);
    ok(Own == (Shown ? STRIP : 0), "%ls 0x%lx: %d pixels of the screen are the window's\n", Class, Style, Own);
    if (Shown)
    {
        Dc = GetWindowDC(Wnd);
        ReadRow(Dc, 40, 8, Row);
        ReleaseDC(Wnd, Dc);
        for (Index = 0, Own = 0; Index < STRIP; Index++)
            Own += Row[Index] != Below[Index];
        ok(Own == STRIP, "%ls 0x%lx: %d pixels of the title bar are the window's\n", Class, Style, Own);
    }

    DestroyWindow(Wnd);
    DestroyWindow(Under);
    ReleaseDC(NULL, ScreenDc);
}

START_TEST(UndrawnWindow)
{
    WNDCLASSW Class = {0};
    BOOL Composed = FALSE;

    if (FAILED(DwmIsCompositionEnabled(&Composed)) || !Composed)
    {
        skip("No compositor\n");
        return;
    }
    Class.lpfnWndProc = UndrawnProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"Undrawn";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed\n");
    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = CreateSolidBrush(RGB(255, 0, 255));
    Class.lpszClassName = L"UndrawnUnder";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed\n");

    TestUndrawn(L"Undrawn", WS_OVERLAPPEDWINDOW, TRUE);
    TestUndrawn(L"Static", WS_OVERLAPPEDWINDOW, TRUE);
    TestUndrawn(L"Undrawn", WS_POPUP | WS_CAPTION, TRUE);
    TestUndrawn(L"Undrawn", WS_POPUP, FALSE);
}
