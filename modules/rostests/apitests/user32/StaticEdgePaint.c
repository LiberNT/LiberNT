/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the colors of the border of a WS_EX_STATICEDGE child window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HOST_WIDTH 100
#define HOST_HEIGHT 60

static void PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static COLORREF PixelAt(const DWORD *Bits, LONG x, LONG y)
{
    DWORD Value = Bits[y * HOST_WIDTH + x];

    return RGB((Value >> 16) & 0xFF, (Value >> 8) & 0xFF, Value & 0xFF);
}

static void CheckPixel(const DWORD *Bits, LONG x, LONG y, int Index, const char *Where)
{
    COLORREF Expected = GetSysColor(Index);
    COLORREF Color = PixelAt(Bits, x, y);

    ok(Color == Expected, "%s (%ld,%ld) is %06lx, expected %06lx\n", Where, x, y, Color, Expected);
}

START_TEST(StaticEdgePaint)
{
    WNDCLASSW Class;
    BITMAPINFO Info;
    HWND Host, Box, Line;
    HDC Dc;
    HBITMAP Bitmap, OldBitmap;
    DWORD *Bits = NULL;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = L"StaticEdgePaint";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    Host = CreateWindowExW(WS_EX_TOOLWINDOW, L"StaticEdgePaint", NULL, WS_POPUP | WS_VISIBLE,
                           0, 0, HOST_WIDTH, HOST_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Host != NULL, "the host window was not created\n");
    if (!Host)
        goto Cleanup;
    Box = CreateWindowExW(WS_EX_STATICEDGE, L"StaticEdgePaint", NULL, WS_CHILD | WS_VISIBLE,
                          10, 10, 40, 20, Host, NULL, Class.hInstance, NULL);
    Line = CreateWindowExW(WS_EX_STATICEDGE, L"StaticEdgePaint", NULL, WS_CHILD | WS_VISIBLE,
                           10, 40, 80, 2, Host, NULL, Class.hInstance, NULL);
    ok(Box != NULL && Line != NULL, "the child windows were not created\n");
    UpdateWindow(Host);
    PumpMessages();

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = HOST_WIDTH;
    Info.bmiHeader.biHeight = -HOST_HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    if (!Dc)
        goto Destroy;
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    OldBitmap = Bitmap && Bits ? SelectObject(Dc, Bitmap) : NULL;
    ok(OldBitmap != NULL, "the capture bitmap was not selected\n");
    if (OldBitmap && PrintWindow(Host, Dc, PW_CLIENTONLY))
    {
        GdiFlush();

        CheckPixel(Bits, 30, 10, COLOR_BTNSHADOW, "the top of the box");
        CheckPixel(Bits, 10, 20, COLOR_BTNSHADOW, "the left of the box");
        CheckPixel(Bits, 30, 29, COLOR_BTNHIGHLIGHT, "the bottom of the box");
        CheckPixel(Bits, 49, 20, COLOR_BTNHIGHLIGHT, "the right of the box");
        ok(PixelAt(Bits, 30, 20) == RGB(0, 0, 0), "the inside of the box is %06lx\n", PixelAt(Bits, 30, 20));
        CheckPixel(Bits, 50, 40, COLOR_BTNSHADOW, "the top of the line");
        CheckPixel(Bits, 50, 41, COLOR_BTNHIGHLIGHT, "the bottom of the line");
    }
    else if (OldBitmap)
    {
        ok(0, "PrintWindow failed with %lu\n", GetLastError());
    }
    if (OldBitmap)
        SelectObject(Dc, OldBitmap);
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Dc);

Destroy:
    DestroyWindow(Host);
    PumpMessages();
Cleanup:
    UnregisterClassW(L"StaticEdgePaint", Class.hInstance);
}
