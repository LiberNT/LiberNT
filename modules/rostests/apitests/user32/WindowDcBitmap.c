/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the bitmap of the device context of a window or display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <dwmapi.h>

#define WIDTH 300
#define HEIGHT 200
#define RED RGB(200, 40, 20)
#define RED_BITS 0x00C82814
#define GREEN RGB(0, 160, 80)
#define GREEN_BITS 0x0000A050
#define UNTOUCHED 0xDEAD

static HRESULT (WINAPI *pDwmFlush)(VOID);
static HRESULT (WINAPI *pDwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);

static LRESULT CALLBACK WindowProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;
    HBRUSH hBrush;
    HDC hDc;

    if (Msg != WM_PAINT)
        return DefWindowProcW(hWnd, Msg, wParam, lParam);
    hDc = BeginPaint(hWnd, &Paint);
    hBrush = CreateSolidBrush(RED);
    FillRect(hDc, &Paint.rcPaint, hBrush);
    DeleteObject(hBrush);
    EndPaint(hWnd, &Paint);
    return 0;
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    GdiFlush();
}

static HWND MakeWindow(DWORD ExStyle, DWORD Style, int Width, int Height)
{
    HWND hWnd = CreateWindowExW(ExStyle, L"WindowDcBitmap", L"", Style, 20, 20, Width, Height, NULL, NULL, NULL, NULL);
    BOOL NoTransitions = TRUE;

    ok(hWnd != NULL, "CreateWindow failed: %lu\n", GetLastError());
    pDwmSetWindowAttribute(hWnd, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransitions, sizeof(NoTransitions));
    Pump();
    return hWnd;
}

/* What every bitmap function answers for a bitmap that belongs to the system */
static void TestFunctions(const char *Name, HDC hDc, LONG Width, LONG Height)
{
    HBITMAP hBitmap = (HBITMAP)GetCurrentObject(hDc, OBJ_BITMAP);
    HBITMAP hOther, hMask;
    HGDIOBJ hOld;
    BITMAPINFO Info;
    BITMAP Bitmap;
    DIBSECTION Section;
    DWORD Pixel = GREEN_BITS;
    HDC hMemory;
    SIZE Size;
    int Result;

    ok(hBitmap != NULL, "%s: no bitmap\n", Name);
    ok(GetObjectType(hBitmap) == OBJ_BITMAP, "%s: type %lu\n", Name, GetObjectType(hBitmap));
    ok(!((ULONG_PTR)hBitmap & 0x00800000), "%s: stock handle %p\n", Name, hBitmap);

    SetLastError(UNTOUCHED);
    Result = GetObjectW(hBitmap, 0, NULL);
    ok(Result == sizeof(BITMAP), "%s: GetObject needs %d bytes\n", Name, Result);
    memset(&Bitmap, 0xCC, sizeof(Bitmap));
    Result = GetObjectW(hBitmap, sizeof(Bitmap), &Bitmap);
    ok(Result == sizeof(BITMAP), "%s: GetObject returned %d\n", Name, Result);
    ok(Bitmap.bmType == 0, "%s: type %ld\n", Name, Bitmap.bmType);
    ok(Bitmap.bmWidth == Width, "%s: width %ld, expected %ld\n", Name, Bitmap.bmWidth, Width);
    ok(Bitmap.bmHeight == Height, "%s: height %ld, expected %ld\n", Name, Bitmap.bmHeight, Height);
    ok(Bitmap.bmWidthBytes == Width * 4, "%s: %ld bytes in a row\n", Name, Bitmap.bmWidthBytes);
    ok(Bitmap.bmPlanes == 1, "%s: %u planes\n", Name, Bitmap.bmPlanes);
    ok(Bitmap.bmBitsPixel == 32, "%s: %u bits per pixel\n", Name, Bitmap.bmBitsPixel);
    ok(Bitmap.bmBits == NULL, "%s: bits at %p\n", Name, Bitmap.bmBits);
    Result = GetObjectW(hBitmap, sizeof(Section), &Section);
    ok(Result == sizeof(BITMAP), "%s: GetObject returned %d for a DIB section\n", Name, Result);
    ok(GetLastError() == UNTOUCHED, "%s: GetObject set the error %lu\n", Name, GetLastError());

    SetLastError(UNTOUCHED);
    Size.cx = Size.cy = -1;
    ok(GetBitmapDimensionEx(hBitmap, &Size), "%s: GetBitmapDimensionEx failed\n", Name);
    ok(Size.cx == 0 && Size.cy == 0, "%s: dimension %ldx%ld\n", Name, Size.cx, Size.cy);
    Size.cx = Size.cy = -1;
    ok(SetBitmapDimensionEx(hBitmap, 12, 34, &Size), "%s: SetBitmapDimensionEx failed\n", Name);
    ok(Size.cx == 0 && Size.cy == 0, "%s: previous dimension %ldx%ld\n", Name, Size.cx, Size.cy);
    ok(GetBitmapDimensionEx(hBitmap, &Size), "%s: GetBitmapDimensionEx failed\n", Name);
    ok(Size.cx == 12 && Size.cy == 34, "%s: dimension %ldx%ld\n", Name, Size.cx, Size.cy);
    ok(SetBitmapDimensionEx(hBitmap, 0, 0, NULL), "%s: SetBitmapDimensionEx failed\n", Name);

    Result = GetBitmapBits(hBitmap, 0, NULL);
    ok(Result == Width * Height * 4, "%s: GetBitmapBits needs %d bytes\n", Name, Result);
    Result = GetBitmapBits(hBitmap, sizeof(Pixel), &Pixel);
    ok(Result == sizeof(Pixel), "%s: GetBitmapBits returned %d\n", Name, Result);
    Result = SetBitmapBits(hBitmap, sizeof(Pixel), &Pixel);
    ok(Result == sizeof(Pixel), "%s: SetBitmapBits returned %d\n", Name, Result);
    ok(GetLastError() == UNTOUCHED, "%s: the error is %lu\n", Name, GetLastError());

    hMemory = CreateCompatibleDC(hDc);
    SetLastError(UNTOUCHED);
    hOld = SelectObject(hMemory, hBitmap);
    ok(hOld == NULL, "%s: the bitmap was selected into a memory DC\n", Name);
    ok(GetLastError() == UNTOUCHED, "%s: SelectObject set the error %lu\n", Name, GetLastError());
    if (hOld != NULL)
        SelectObject(hMemory, hOld);

    memset(&Info, 0, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Result = GetDIBits(hMemory, hBitmap, 0, 0, NULL, &Info, DIB_RGB_COLORS);
    ok(Result == 1, "%s: GetDIBits returned %d\n", Name, Result);
    ok(Info.bmiHeader.biWidth == Width, "%s: DIB width %ld\n", Name, Info.bmiHeader.biWidth);
    ok(Info.bmiHeader.biHeight == Height, "%s: DIB height %ld\n", Name, Info.bmiHeader.biHeight);
    ok(Info.bmiHeader.biBitCount == 32, "%s: DIB with %u bits per pixel\n", Name, Info.bmiHeader.biBitCount);
    ok(Info.bmiHeader.biCompression == BI_BITFIELDS, "%s: DIB compression %lu\n", Name, Info.bmiHeader.biCompression);

    memset(&Info, 0, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = 1;
    Info.bmiHeader.biHeight = -1;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Result = SetDIBits(hMemory, hBitmap, 0, 1, &Pixel, &Info, DIB_RGB_COLORS);
    ok(Result == 0, "%s: SetDIBits returned %d\n", Name, Result);

    hOther = CreateCompatibleBitmap(hDc, 20, 20);
    ok(SelectObject(hDc, hOther) == NULL, "%s: the DC took another bitmap\n", Name);
    ok(GetCurrentObject(hDc, OBJ_BITMAP) == hBitmap, "%s: the DC has another bitmap\n", Name);
    hOld = SelectObject(hMemory, hOther);
    hMask = CreateBitmap(20, 20, 1, 1, NULL);
    ok(MaskBlt(hMemory, 0, 0, 10, 10, hMemory, 0, 0, hMask, 0, 0, MAKEROP4(SRCCOPY, 0xAA0029)), "%s: MaskBlt failed\n", Name);
    SetLastError(UNTOUCHED);
    ok(!MaskBlt(hMemory, 0, 0, 10, 10, hMemory, 0, 0, hBitmap, 0, 0, MAKEROP4(SRCCOPY, 0xAA0029)),
       "%s: MaskBlt took the bitmap as a mask\n", Name);
    ok(GetLastError() == ERROR_INVALID_HANDLE, "%s: MaskBlt set the error %lu\n", Name, GetLastError());
    SelectObject(hMemory, hOld);
    DeleteObject(hMask);
    DeleteObject(hOther);
    DeleteDC(hMemory);

    SetLastError(UNTOUCHED);
    ok(DeleteObject(hBitmap), "%s: DeleteObject failed\n", Name);
    ok(GetLastError() == UNTOUCHED, "%s: DeleteObject set the error %lu\n", Name, GetLastError());
    ok(GetCurrentObject(hDc, OBJ_BITMAP) == hBitmap, "%s: another bitmap after DeleteObject\n", Name);
    Result = GetObjectW(hBitmap, sizeof(Bitmap), &Bitmap);
    ok(Result == sizeof(Bitmap), "%s: GetObject returned %d after DeleteObject\n", Name, Result);
}

/* Reading and writing the bits of a window */
static void TestPixels(HWND hWnd, HDC hDc)
{
    const int Index = 100 * WIDTH + 150;
    HBITMAP hBitmap = (HBITMAP)GetCurrentObject(hDc, OBJ_BITMAP);
    HBITMAP hCopy, hTarget;
    HGDIOBJ hOld;
    BITMAPINFO Info;
    HBRUSH hBrush;
    RECT Rect = { 0, 0, WIDTH, HEIGHT };
    DWORD *Bits = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, WIDTH * HEIGHT * 4);
    HDC hMemory = CreateCompatibleDC(hDc);
    int Result, Pixel;

    if (Bits == NULL)
        return;
    InvalidateRect(hWnd, NULL, FALSE);
    UpdateWindow(hWnd);
    GdiFlush();

    Result = GetBitmapBits(hBitmap, WIDTH * HEIGHT * 4, Bits);
    ok(Result == WIDTH * HEIGHT * 4, "GetBitmapBits returned %d\n", Result);
    ok((Bits[Index] & 0xFFFFFF) == RED_BITS, "GetBitmapBits read %08lx\n", Bits[Index]);

    memset(&Info, 0, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = WIDTH;
    Info.bmiHeader.biHeight = -HEIGHT;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    memset(Bits, 0, WIDTH * HEIGHT * 4);
    Result = GetDIBits(hMemory, hBitmap, 0, HEIGHT, Bits, &Info, DIB_RGB_COLORS);
    ok(Result == HEIGHT, "GetDIBits returned %d\n", Result);
    ok((Bits[Index] & 0xFFFFFF) == RED_BITS, "GetDIBits read %08lx\n", Bits[Index]);
    memset(Bits, 0, WIDTH * HEIGHT * 4);
    Result = GetDIBits(hDc, hBitmap, 0, HEIGHT, Bits, &Info, DIB_RGB_COLORS);
    ok(Result == HEIGHT, "GetDIBits with the window DC returned %d\n", Result);
    ok((Bits[Index] & 0xFFFFFF) == RED_BITS, "GetDIBits with the window DC read %08lx\n", Bits[Index]);

    hTarget = CreateCompatibleBitmap(hDc, WIDTH, HEIGHT);
    hOld = SelectObject(hMemory, hTarget);
    hBrush = CreatePatternBrush(hBitmap);
    ok(hBrush != NULL, "CreatePatternBrush failed\n");
    FillRect(hMemory, &Rect, hBrush);
    ok(GetPixel(hMemory, 150, 100) == RED, "the pattern has the color %06lx\n", GetPixel(hMemory, 150, 100));
    DeleteObject(hBrush);
    SelectObject(hMemory, hOld);
    DeleteObject(hTarget);

    hCopy = CopyImage(hBitmap, IMAGE_BITMAP, 0, 0, 0);
    ok(hCopy != NULL, "CopyImage failed\n");
    ok(hCopy != hBitmap, "CopyImage returned the bitmap itself\n");
    memset(Bits, 0, WIDTH * HEIGHT * 4);
    Result = GetBitmapBits(hCopy, WIDTH * HEIGHT * 4, Bits);
    ok(Result == WIDTH * HEIGHT * 4, "the copy has %d bytes\n", Result);
    ok((Bits[Index] & 0xFFFFFF) == RED_BITS, "the copy has the color %08lx\n", Bits[Index]);
    ok(DeleteObject(hCopy), "the copy was not deleted\n");

    for (Pixel = 0; Pixel < WIDTH * HEIGHT; ++Pixel)
        Bits[Pixel] = GREEN_BITS;
    Result = SetBitmapBits(hBitmap, WIDTH * HEIGHT * 4, Bits);
    ok(Result == WIDTH * HEIGHT * 4, "SetBitmapBits returned %d\n", Result);
    ok(GetPixel(hDc, 40, 40) == GREEN, "the window has the color %06lx\n", GetPixel(hDc, 40, 40));
    if (SUCCEEDED(pDwmFlush()))
    {
        POINT Point = { 40, 40 };
        HDC hScreen = GetDC(NULL);
        COLORREF Color;

        pDwmFlush();
        ClientToScreen(hWnd, &Point);
        Color = GetPixel(hScreen, Point.x, Point.y);
        ok(Color == GREEN, "the screen shows %06lx\n", Color);
        ReleaseDC(NULL, hScreen);
    }
    DeleteDC(hMemory);
    HeapFree(GetProcessHeap(), 0, Bits);
}

static void TestLifetime(HWND hWnd, HDC hDc)
{
    HBITMAP hBefore = (HBITMAP)GetCurrentObject(hDc, OBJ_BITMAP);
    HBITMAP hAfter;
    BITMAP Bitmap;
    SIZE Size;
    int Result;

    ok(SetBitmapDimensionEx(hBefore, 5, 6, NULL), "SetBitmapDimensionEx failed\n");
    SetWindowPos(hWnd, NULL, 0, 0, WIDTH + 10, HEIGHT + 20, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Pump();
    hAfter = (HBITMAP)GetCurrentObject(hDc, OBJ_BITMAP);
    ok(hAfter != NULL && hAfter != hBefore, "bitmap %p after a new size, %p before\n", hAfter, hBefore);
    Result = GetObjectW(hBefore, sizeof(Bitmap), &Bitmap);
    trace("GetObject returned %d for the bitmap of the previous size\n", Result);
    ok(GetObjectW(hAfter, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap), "GetObject failed\n");
    ok(Bitmap.bmWidth == WIDTH + 10 && Bitmap.bmHeight == HEIGHT + 20, "the bitmap is %ldx%ld\n", Bitmap.bmWidth, Bitmap.bmHeight);
    ok(GetBitmapDimensionEx(hAfter, &Size), "GetBitmapDimensionEx failed\n");
    ok(Size.cx == 0 && Size.cy == 0, "the new bitmap has the dimension %ldx%ld\n", Size.cx, Size.cy);
}

START_TEST(WindowDcBitmap)
{
    HWND hWnd, hChild, hLayered;
    HDC hDc, hOther, hScreen;
    WNDCLASSW Class = { 0 };
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");

    pDwmFlush = (PVOID)GetProcAddress(hDwm, "DwmFlush");
    pDwmSetWindowAttribute = (PVOID)GetProcAddress(hDwm, "DwmSetWindowAttribute");
    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WindowDcBitmap";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    if (pDwmFlush == NULL || pDwmSetWindowAttribute == NULL || FAILED(pDwmFlush()))
    {
        skip("no compositor\n");
        return;
    }

    hWnd = MakeWindow(0, WS_OVERLAPPEDWINDOW, WIDTH, HEIGHT);
    ShowWindow(hWnd, SW_SHOWNOACTIVATE);
    SetWindowPos(hWnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateWindow(hWnd);
    hChild = CreateWindowExW(0, L"WindowDcBitmap", L"", WS_CHILD | WS_VISIBLE, 200, 10, 50, 40, hWnd, NULL, NULL, NULL);
    ok(hChild != NULL, "no child window\n");
    Pump();

    hDc = GetDC(hWnd);
    TestFunctions("client", hDc, WIDTH, HEIGHT);
    hOther = GetWindowDC(hWnd);
    ok(GetCurrentObject(hOther, OBJ_BITMAP) == GetCurrentObject(hDc, OBJ_BITMAP), "the window DC has another bitmap\n");
    TestFunctions("window", hOther, WIDTH, HEIGHT);
    ReleaseDC(hWnd, hOther);
    hOther = GetDC(hChild);
    ok(GetCurrentObject(hOther, OBJ_BITMAP) == GetCurrentObject(hDc, OBJ_BITMAP), "the DC of the child has another bitmap\n");
    TestFunctions("child", hOther, WIDTH, HEIGHT);
    ReleaseDC(hChild, hOther);
    TestPixels(hWnd, hDc);

    hScreen = GetDC(NULL);
    ok(GetCurrentObject(hScreen, OBJ_BITMAP) != GetCurrentObject(hDc, OBJ_BITMAP), "the screen has the bitmap of the window\n");
    TestFunctions("screen", hScreen, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    hOther = CreateDCW(L"DISPLAY", NULL, NULL, NULL);
    ok(GetCurrentObject(hOther, OBJ_BITMAP) == GetCurrentObject(hScreen, OBJ_BITMAP), "the display DC has another bitmap\n");
    TestFunctions("display", hOther, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    DeleteDC(hOther);
    ReleaseDC(NULL, hScreen);

    hLayered = MakeWindow(WS_EX_LAYERED, WS_POPUP, 90, 70);
    ok(SetLayeredWindowAttributes(hLayered, 0, 200, LWA_ALPHA), "SetLayeredWindowAttributes failed\n");
    ShowWindow(hLayered, SW_SHOWNOACTIVATE);
    Pump();
    hOther = GetDC(hLayered);
    TestFunctions("layered", hOther, 90, 70);
    ReleaseDC(hLayered, hOther);
    DestroyWindow(hLayered);

    TestLifetime(hWnd, hDc);
    ReleaseDC(hWnd, hDc);
    ok(GetCurrentObject(hDc, OBJ_BITMAP) == NULL, "a released DC has a bitmap\n");
    DestroyWindow(hWnd);
    UnregisterClassW(L"WindowDcBitmap", NULL);
}
