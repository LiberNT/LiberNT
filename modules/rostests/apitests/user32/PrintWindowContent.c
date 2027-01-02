/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests what PrintWindow copies, the flags it accepts and the paint messages it sends
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

static COLORREF FillColor;
static LONG Paints, Erases, NcPaints;
static LONG PaintWidth = MAXLONG;

static LRESULT CALLBACK
PrintWindowProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT ps;
    HBRUSH hBrush;
    HDC hdc;

    switch (Msg)
    {
        case WM_PAINT:
            hdc = BeginPaint(hWnd, &ps);
            hBrush = CreateSolidBrush(FillColor);
            ps.rcPaint.right = min(ps.rcPaint.right, PaintWidth);
            FillRect(hdc, &ps.rcPaint, hBrush);
            DeleteObject(hBrush);
            EndPaint(hWnd, &ps);
            Paints++;
            return 0;
        case WM_ERASEBKGND:
            Erases++;
            return 1;
        case WM_NCPAINT:
            NcPaints++;
            break;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void
PumpMessages(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

static BOOL
PrintPixel(HWND hWnd, UINT Flags, INT x, INT y, COLORREF *Pixel, DWORD *Error)
{
    RECT rc = { 0, 0, 300, 300 };
    HDC hdcScreen, hdcMem;
    HBITMAP hbm, hbmOld;
    BOOL Ret;

    hdcScreen = GetDC(NULL);
    hdcMem = CreateCompatibleDC(hdcScreen);
    hbm = CreateCompatibleBitmap(hdcScreen, 300, 300);
    hbmOld = SelectObject(hdcMem, hbm);
    FillRect(hdcMem, &rc, GetStockObject(WHITE_BRUSH));

    Paints = Erases = NcPaints = 0;
    SetLastError(0xdeadbeef);
    Ret = PrintWindow(hWnd, hdcMem, Flags);
    *Error = GetLastError();
    *Pixel = GetPixel(hdcMem, x, y);

    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
    return Ret;
}

static COLORREF
ScreenPixel(INT x, INT y)
{
    HRESULT (WINAPI *pDwmFlush)(void);
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    COLORREF Pixel;
    HDC hdcScreen;

    pDwmFlush = hDwm ? (PVOID)GetProcAddress(hDwm, "DwmFlush") : NULL;
    if (pDwmFlush)
        pDwmFlush();
    if (hDwm)
        FreeLibrary(hDwm);
    hdcScreen = GetDC(NULL);
    Pixel = GetPixel(hdcScreen, x, y);
    ReleaseDC(NULL, hdcScreen);
    return Pixel;
}

static void
TestUpdateLayered(LPCWSTR ClassName)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 200, -200, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    SIZE Size = { 200, 200 };
    POINT Dest = { 100, 100 }, Source = { 0, 0 };
    RECT Rect = { 0, 0, 200, 200 };
    HWND hWnd, hBeneath;
    HDC hdcMem, hdcWindow;
    PAINTSTRUCT ps;
    HBITMAP hbm;
    HGDIOBJ hOld;
    HBRUSH hBrush;
    PULONG Bits = NULL;
    COLORREF Pixel;
    DWORD Error;
    ULONG Index;
    BOOL Ret;

    FillColor = RGB(200, 0, 0);
    hBeneath = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE | SS_WHITERECT,
                               50, 50, 300, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hBeneath != NULL, "Creating the window beneath failed: %lu\n", GetLastError());
    PumpMessages();
    hWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, ClassName, L"Layered", WS_POPUP,
                           100, 100, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    hdcMem = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdcMem, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(hWnd != NULL && hdcMem != NULL && hbm != NULL, "Creating the layered window failed: %lu\n", GetLastError());
    if (hWnd && hdcMem && hbm)
    {
        for (Index = 0; Index < 200 * 200; Index++)
            Bits[Index] = 0xFF00C800;
        hOld = SelectObject(hdcMem, hbm);
        ok(SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW),
           "SetWindowPos failed: %lu\n", GetLastError());
        for (Index = 0; Index < 2; Index++)
        {
            Ret = UpdateLayeredWindow(hWnd, NULL, &Dest, &Size, hdcMem, &Source, 0, &Blend, ULW_ALPHA);
            ok(Ret, "UpdateLayeredWindow failed: %lu\n", GetLastError());
            PumpMessages();
            Pixel = ScreenPixel(200, 200);
            ok(Pixel == RGB(0, 200, 0), "The screen shows pixel 0x%06lx at the layered window\n", Pixel);
            Pixel = ScreenPixel(75, 75);
            ok(Pixel == GetSysColor(COLOR_WINDOW), "The screen shows pixel 0x%06lx beside the layered window\n", Pixel);
            Ret = PrintPixel(hWnd, 0, 100, 100, &Pixel, &Error);
            ok(Ret, "PrintWindow of the layered window failed: %lu\n", Error);
            ok(Pixel == FillColor, "The layered window copied pixel 0x%06lx\n", Pixel);
            ok(Paints == 1, "PrintWindow of the layered window sent %ld WM_PAINT\n", Paints);

            hdcWindow = GetDC(hWnd);
            hBrush = CreateSolidBrush(RGB(0, 0, 200));
            FillRect(hdcWindow, &Rect, hBrush);
            DeleteObject(hBrush);
            ReleaseDC(hWnd, hdcWindow);
            Ret = PrintPixel(hWnd, 0, 100, 100, &Pixel, &Error);
            ok(Ret, "PrintWindow after drawing failed: %lu\n", Error);
            ok(Pixel == FillColor, "Drawing on the layered window changed its pixel to 0x%06lx\n", Pixel);
            ok(Paints == 1, "After drawing on the layered window, PrintWindow sent %ld WM_PAINT\n", Paints);

            InvalidateRect(hBeneath, NULL, FALSE);
            ok(BeginPaint(hBeneath, &ps) != NULL, "BeginPaint failed: %lu\n", GetLastError());
            Ret = PrintPixel(hWnd, 0, 100, 100, &Pixel, &Error);
            ok(Ret, "PrintWindow during a paint beneath failed: %lu\n", Error);
            ok(Pixel == FillColor, "During a paint beneath, the layered window copied pixel 0x%06lx\n", Pixel);
            ok(Paints == 1, "During a paint beneath, PrintWindow sent %ld WM_PAINT\n", Paints);
            EndPaint(hBeneath, &ps);
            Ret = PrintPixel(hWnd, 0, 100, 100, &Pixel, &Error);
            ok(Ret, "PrintWindow after a paint beneath failed: %lu\n", Error);
            ok(Pixel == FillColor, "After a paint beneath, the layered window copied pixel 0x%06lx\n", Pixel);
            ok(Paints == 1, "After a paint beneath, PrintWindow sent %ld WM_PAINT\n", Paints);
        }
        SelectObject(hdcMem, hOld);
    }
    if (hbm)
        DeleteObject(hbm);
    if (hdcMem)
        DeleteDC(hdcMem);
    if (hWnd)
        DestroyWindow(hWnd);
    if (hBeneath)
        DestroyWindow(hBeneath);
    PumpMessages();
}

static void
TestUpdateLayeredPart(LPCWSTR ClassName)
{
    static const UINT Flags[] = { 0, PW_CLIENTONLY };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 200, -200, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    SIZE Size = { 200, 200 };
    POINT Dest = { 100, 100 }, Source = { 0, 0 };
    HWND hWnd, hBeneath;
    HDC hdcMem;
    HBITMAP hbm;
    HGDIOBJ hOld;
    PULONG Bits = NULL;
    COLORREF Pixel, Beneath, Painted;
    DWORD Error;
    ULONG Index;
    BOOL Ret;

    hBeneath = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE | SS_BLACKRECT,
                               50, 50, 300, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    PumpMessages();
    Beneath = ScreenPixel(150, 200);
    /* GDI leaves the alpha at zero, so the painted color is added to what lies beneath */
    Painted = RGB(min(200 + GetRValue(Beneath), 255), GetGValue(Beneath), GetBValue(Beneath));
    ok(Painted != RGB(0, 200, 0) && Painted != Beneath, "The window beneath has the color 0x%06lx\n", Beneath);
    hWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, ClassName, L"Layered part", WS_POPUP,
                           100, 100, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    hdcMem = CreateCompatibleDC(NULL);
    hbm = CreateDIBSection(hdcMem, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(hBeneath && hWnd && hdcMem && hbm, "Creating the windows and the picture failed: %lu\n", GetLastError());
    if (hBeneath && hWnd && hdcMem && hbm)
    {
        for (Index = 0; Index < 200 * 200; Index++)
            Bits[Index] = 0xFF00C800;
        hOld = SelectObject(hdcMem, hbm);
        ok(SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW),
           "SetWindowPos failed: %lu\n", GetLastError());
        FillColor = RGB(200, 0, 0);
        for (Index = 0; Index < RTL_NUMBER_OF(Flags); Index++)
        {
            Ret = UpdateLayeredWindow(hWnd, NULL, &Dest, &Size, hdcMem, &Source, 0, &Blend, ULW_ALPHA);
            ok(Ret, "UpdateLayeredWindow failed: %lu\n", GetLastError());
            PumpMessages();
            PaintWidth = 100;
            Ret = PrintPixel(hWnd, Flags[Index], 150, 100, &Pixel, &Error);
            ok(Ret, "Flags 0x%x: PrintWindow failed: %lu\n", Flags[Index], Error);
            ok(Pixel == RGB(0, 0, 0), "Flags 0x%x: a part that was not painted is 0x%06lx\n", Flags[Index], Pixel);
            Pixel = ScreenPixel(150, 200);
            ok(Pixel == Painted, "Flags 0x%x: the screen shows 0x%06lx where the window painted, expected 0x%06lx\n",
               Flags[Index], Pixel, Painted);
            Pixel = ScreenPixel(250, 200);
            ok(Pixel == RGB(0, 200, 0), "Flags 0x%x: the screen shows 0x%06lx where the window did not paint\n",
               Flags[Index], Pixel);
            PaintWidth = 0;
            Ret = PrintPixel(hWnd, Flags[Index], 50, 100, &Pixel, &Error);
            ok(Ret, "Flags 0x%x: PrintWindow without a paint failed: %lu\n", Flags[Index], Error);
            ok(Pixel == RGB(0, 0, 0), "Flags 0x%x: PrintWindow copied 0x%06lx of an earlier paint\n",
               Flags[Index], Pixel);
            Pixel = ScreenPixel(150, 200);
            ok(Pixel == Painted, "Flags 0x%x: the painted pixel became 0x%06lx\n", Flags[Index], Pixel);
            PaintWidth = MAXLONG;
            Ret = UpdateLayeredWindow(hWnd, NULL, &Dest, &Size, hdcMem, &Source, 0, &Blend, ULW_ALPHA);
            ok(Ret, "The second UpdateLayeredWindow failed: %lu\n", GetLastError());
            Pixel = ScreenPixel(150, 200);
            ok(Pixel == RGB(0, 200, 0), "Flags 0x%x: the new picture shows 0x%06lx\n", Flags[Index], Pixel);
        }
        SelectObject(hdcMem, hOld);
    }
    if (hbm)
        DeleteObject(hbm);
    if (hdcMem)
        DeleteDC(hdcMem);
    if (hWnd)
        DestroyWindow(hWnd);
    if (hBeneath)
        DestroyWindow(hBeneath);
    PumpMessages();
}

START_TEST(PrintWindowContent)
{
    static const UINT ValidFlags[] = { 0, PW_CLIENTONLY, PW_RENDERFULLCONTENT, PW_CLIENTONLY | PW_RENDERFULLCONTENT };
    static const UINT InvalidFlags[] = { 4, 0x80000000 };
    WNDCLASSW wc = { 0 };
    HWND hWnd, hFramed, hCover;
    COLORREF Pixel;
    DWORD Error;
    ULONG Index;
    BOOL Ret;

    SetProcessDPIAware();
    wc.lpfnWndProc = PrintWindowProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"PrintWindowContent";
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    FillColor = RGB(0, 200, 0);
    hWnd = CreateWindowExW(0, wc.lpszClassName, L"Popup", WS_POPUP | WS_VISIBLE,
                           100, 100, 200, 200, NULL, NULL, wc.hInstance, NULL);
    hFramed = CreateWindowExW(0, wc.lpszClassName, L"Framed", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                              400, 100, 250, 200, NULL, NULL, wc.hInstance, NULL);
    ok(hWnd != NULL && hFramed != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd || !hFramed)
        return;
    UpdateWindow(hWnd);
    UpdateWindow(hFramed);
    PumpMessages();
    ScreenPixel(150, 150);

    for (Index = 0; Index < RTL_NUMBER_OF(ValidFlags); Index++)
    {
        Ret = PrintPixel(hWnd, ValidFlags[Index], 100, 100, &Pixel, &Error);
        ok(Ret, "PrintWindow with flags 0x%x failed: %lu\n", ValidFlags[Index], Error);
        ok(Pixel == RGB(0, 200, 0), "Flags 0x%x copied pixel 0x%06lx\n", ValidFlags[Index], Pixel);
        ok(Paints == 1, "Flags 0x%x sent %ld WM_PAINT\n", ValidFlags[Index], Paints);
        ok(Erases == 1, "Flags 0x%x sent %ld WM_ERASEBKGND\n", ValidFlags[Index], Erases);
        ok(NcPaints == 1, "Flags 0x%x sent %ld WM_NCPAINT\n", ValidFlags[Index], NcPaints);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(InvalidFlags); Index++)
    {
        Ret = PrintPixel(hWnd, InvalidFlags[Index], 100, 100, &Pixel, &Error);
        ok(!Ret, "PrintWindow with flags 0x%x succeeded\n", InvalidFlags[Index]);
        ok(Error == ERROR_INVALID_PARAMETER, "Flags 0x%x set error %lu\n", InvalidFlags[Index], Error);
        ok(Pixel == RGB(255, 255, 255), "Flags 0x%x wrote pixel 0x%06lx\n", InvalidFlags[Index], Pixel);
        ok(Paints == 0, "Flags 0x%x sent %ld WM_PAINT\n", InvalidFlags[Index], Paints);
    }

    Ret = PrintPixel(hFramed, 0, 5, 5, &Pixel, &Error);
    ok(Ret, "PrintWindow of the framed window failed: %lu\n", Error);
    ok(Pixel != RGB(0, 200, 0) && Pixel != RGB(255, 255, 255), "The frame corner copied pixel 0x%06lx\n", Pixel);
    Ret = PrintPixel(hFramed, PW_CLIENTONLY, 5, 5, &Pixel, &Error);
    ok(Ret, "PrintWindow of the framed client failed: %lu\n", Error);
    ok(Pixel == RGB(0, 200, 0), "The client corner copied pixel 0x%06lx\n", Pixel);

    hCover = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"", WS_POPUP | WS_VISIBLE | SS_BLACKRECT,
                             100, 100, 200, 200, NULL, NULL, NULL, NULL);
    ok(hCover != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    PumpMessages();
    FillColor = RGB(200, 0, 0);
    Ret = PrintPixel(hWnd, 0, 100, 100, &Pixel, &Error);
    ok(Ret, "PrintWindow of the covered window failed: %lu\n", Error);
    ok(Pixel == RGB(200, 0, 0), "The covered window copied pixel 0x%06lx\n", Pixel);
    ok(Paints == 1, "The covered window got %ld WM_PAINT\n", Paints);
    if (hCover)
    {
        COLORREF Uncovered;
        Ret = PrintPixel(hFramed, 0, 12, 12, &Uncovered, &Error);
        ok(Ret, "Reading the uncovered frame failed: %lu\n", Error);
        ok(SetWindowPos(hCover, HWND_TOPMOST, 400, 100, 250, 200, SWP_NOACTIVATE),
           "Could not cover the frame: %lu\n", GetLastError());
        PumpMessages();
        Ret = PrintPixel(hFramed, 0, 12, 12, &Pixel, &Error);
        ok(Ret && Pixel == Uncovered, "The covered frame changed from %#lx to %#lx, error %lu\n",
           Uncovered, Pixel, Error);
        DestroyWindow(hCover);
    }
    PumpMessages();

    ShowWindow(hWnd, SW_HIDE);
    PumpMessages();
    for (Index = 0; Index < RTL_NUMBER_OF(ValidFlags); Index++)
    {
        Ret = PrintPixel(hWnd, ValidFlags[Index], 100, 100, &Pixel, &Error);
        ok(Ret, "PrintWindow of the hidden window with flags 0x%x failed: %lu\n", ValidFlags[Index], Error);
        ok(Pixel == RGB(0, 0, 0), "Flags 0x%x copied pixel 0x%06lx of the hidden window\n", ValidFlags[Index], Pixel);
        ok(Paints == 1, "Flags 0x%x sent the hidden window %ld WM_PAINT\n", ValidFlags[Index], Paints);
        ok(NcPaints == 1, "Flags 0x%x sent the hidden window %ld WM_NCPAINT\n", ValidFlags[Index], NcPaints);
        ok(Erases == 0, "Flags 0x%x sent the hidden window %ld WM_ERASEBKGND\n", ValidFlags[Index], Erases);
        ok(!GetUpdateRect(hWnd, NULL, FALSE), "Flags 0x%x left an update region\n", ValidFlags[Index]);
    }
    ok(PrintWindow(hWnd, NULL, 0), "PrintWindow without a DC failed: %lu\n", GetLastError());

    TestUpdateLayered(wc.lpszClassName);
    TestUpdateLayeredPart(wc.lpszClassName);

    Ret = PrintPixel(NULL, 0, 1, 1, &Pixel, &Error);
    ok(!Ret, "PrintWindow of NULL succeeded\n");
    ok(Error == ERROR_INVALID_WINDOW_HANDLE, "PrintWindow of NULL set error %lu\n", Error);

    Ret = PrintPixel(GetDesktopWindow(), 0, 1, 1, &Pixel, &Error);
    ok(!Ret, "PrintWindow of the desktop succeeded\n");
    ok(Error == 0xdeadbeef, "PrintWindow of the desktop set error %lu\n", Error);

    DestroyWindow(hFramed);
    DestroyWindow(hWnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
}
