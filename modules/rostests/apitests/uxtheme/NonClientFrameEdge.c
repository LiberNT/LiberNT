/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The caption and the borders of a themed frame share one edge
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>

static DWORD *
CaptureWindow(HWND Window, int Width, int Height)
{
    BITMAPINFO Info;
    HDC WindowDc, MemDc;
    HBITMAP Bitmap;
    DWORD *Bits = NULL, *Pixels;
    BOOL Result = FALSE;

    Pixels = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Width * Height * sizeof(DWORD));
    if (!Pixels)
        return NULL;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;

    WindowDc = GetWindowDC(Window);
    MemDc = CreateCompatibleDC(WindowDc);
    Bitmap = CreateDIBSection(WindowDc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    if (WindowDc && MemDc && Bitmap)
    {
        HGDIOBJ Old = SelectObject(MemDc, Bitmap);

        Result = BitBlt(MemDc, 0, 0, Width, Height, WindowDc, 0, 0, SRCCOPY);
        GdiFlush();
        CopyMemory(Pixels, Bits, Width * Height * sizeof(DWORD));
        SelectObject(MemDc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (MemDc)
        DeleteDC(MemDc);
    if (WindowDc)
        ReleaseDC(Window, WindowDc);
    if (!Result)
    {
        HeapFree(GetProcessHeap(), 0, Pixels);
        return NULL;
    }
    return Pixels;
}

static DWORD
PixelAt(const DWORD *Pixels, int Width, int x, int y)
{
    return Pixels[y * Width + x] & 0xFFFFFF;
}

static void
TestFrameEdge(BOOL Extended)
{
    const char *Name = Extended ? "extended" : "plain";
    HWND Window;
    RECT WindowRect, ClientRect;
    POINT Origin = { 0, 0 };
    DWORD *Pixels;
    int Width, Height, Left, Right, Top, Bottom, d, x, y, CaptionRow;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE, L"NonClientFrameEdge", L"",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             60, 60, 360, 240, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "%s: CreateWindowExW failed, error %lu\n", Name, GetLastError());
    if (!Window)
        return;
    if (Extended)
    {
        MARGINS Margins = { 80, 0, 8, 0 };

        ok_hr(DwmExtendFrameIntoClientArea(Window, &Margins), S_OK);
    }
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);

    GetWindowRect(Window, &WindowRect);
    GetClientRect(Window, &ClientRect);
    ClientToScreen(Window, &Origin);
    Width = WindowRect.right - WindowRect.left;
    Height = WindowRect.bottom - WindowRect.top;
    Left = Origin.x - WindowRect.left;
    Top = Origin.y - WindowRect.top;
    Right = Width - Left - ClientRect.right;
    Bottom = Height - Top - ClientRect.bottom;
    ok(Left > 0 && Left == Right && Bottom == Left && Top > Left,
       "%s: frame widths left %d right %d top %d bottom %d\n", Name, Left, Right, Top, Bottom);
    if (Left <= 0 || Right != Left || Bottom != Left || Top <= Left)
    {
        DestroyWindow(Window);
        return;
    }

    Pixels = CaptureWindow(Window, Width, Height);
    ok(Pixels != NULL, "%s: capture failed\n", Name);
    if (!Pixels)
    {
        DestroyWindow(Window);
        return;
    }

    trace("%s: frame %d, caption %d\n", Name, Left, Top);
    CaptionRow = (Top + Left) / 2;
    y = Top + ClientRect.bottom / 2;
    for (d = 0; d < Left; d++)
    {
        ok(PixelAt(Pixels, Width, d, y) == PixelAt(Pixels, Width, d, CaptionRow),
           "%s: left band column %d is %06lx, the caption has %06lx\n", Name, d,
           PixelAt(Pixels, Width, d, y), PixelAt(Pixels, Width, d, CaptionRow));
        ok(PixelAt(Pixels, Width, d, y) == PixelAt(Pixels, Width, Width - 1 - d, y),
           "%s: left band column %d is %06lx, the right band has %06lx\n", Name, d,
           PixelAt(Pixels, Width, d, y), PixelAt(Pixels, Width, Width - 1 - d, y));
    }
    x = Width / 2;
    for (d = 0; d < Bottom; d++)
    {
        ok(PixelAt(Pixels, Width, x, Height - 1 - d) == PixelAt(Pixels, Width, x, d),
           "%s: bottom band row %d is %06lx, the caption top has %06lx\n", Name, d,
           PixelAt(Pixels, Width, x, Height - 1 - d), PixelAt(Pixels, Width, x, d));
    }

    HeapFree(GetProcessHeap(), 0, Pixels);
    DestroyWindow(Window);
}

START_TEST(NonClientFrameEdge)
{
    WNDCLASSW Class;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = L"NonClientFrameEdge";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    TestFrameEdge(FALSE);
    TestFrameEdge(TRUE);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
