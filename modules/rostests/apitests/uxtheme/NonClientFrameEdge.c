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
        int Backdrop = DWMSBT_NONE;

        ok_hr(DwmExtendFrameIntoClientArea(Window, &Margins), S_OK);
        ok_hr(DwmSetWindowAttribute(Window, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop)), S_OK);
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

static LRESULT CALLBACK
OwnCaptionProc(HWND Window, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_NCCALCSIZE && wParam)
    {
        NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)lParam;
        LONG Top = Params->rgrc[0].top;
        LRESULT Result = DefWindowProcW(Window, Msg, wParam, lParam);

        Params->rgrc[0].top = Top;
        return Result;
    }
    return DefWindowProcW(Window, Msg, wParam, lParam);
}

static DWORD *
CaptureOwnCaption(BOOL Extended, int *Width, int *Height, int *Border)
{
    HWND Window;
    RECT WindowRect;
    POINT Origin = { 0, 0 };
    DWORD *Pixels;

    *Width = *Height = *Border = 0;
    Window = CreateWindowExW(WS_EX_TOPMOST, L"NonClientOwnCaption", L"", WS_OVERLAPPEDWINDOW, 60, 60, 360, 240, NULL,
                             NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return NULL;
    if (Extended)
    {
        MARGINS Margins = { 0, 0, 40, 0 };

        ok_hr(DwmExtendFrameIntoClientArea(Window, &Margins), S_OK);
    }
    SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    GetWindowRect(Window, &WindowRect);
    ClientToScreen(Window, &Origin);
    ok(Origin.y == WindowRect.top, "the client starts at %ld instead of the window top %ld\n", Origin.y, WindowRect.top);
    *Width = WindowRect.right - WindowRect.left;
    *Height = WindowRect.bottom - WindowRect.top;
    *Border = Origin.x - WindowRect.left;
    Pixels = CaptureWindow(Window, *Width, *Height);
    ok(Pixels != NULL, "capture failed\n");
    DestroyWindow(Window);
    return Pixels;
}

static void
TestOwnCaptionBorders(void)
{
    int Width, Height, Border, GlassWidth, GlassHeight, GlassBorder, d;
    DWORD *Plain, *Glass;

    Plain = CaptureOwnCaption(FALSE, &Width, &Height, &Border);
    Glass = CaptureOwnCaption(TRUE, &GlassWidth, &GlassHeight, &GlassBorder);
    ok(Border > 0 && GlassWidth == Width && GlassHeight == Height && GlassBorder == Border,
       "the windows are %dx%d with a %d pixel border and %dx%d with %d\n", Width, Height, Border, GlassWidth,
       GlassHeight, GlassBorder);
    if (Plain && Glass && Border > 0 && GlassWidth == Width && GlassHeight == Height && GlassBorder == Border)
    {
        for (d = 0; d < Border; d++)
        {
            ok(PixelAt(Glass, Width, d, Height / 2) == PixelAt(Plain, Width, d, Height / 2),
               "left border column %d of a frame extended under its own caption is %06lx instead of the theme "
               "frame's %06lx\n", d, PixelAt(Glass, Width, d, Height / 2), PixelAt(Plain, Width, d, Height / 2));
            ok(PixelAt(Glass, Width, Width - 1 - d, Height / 2) == PixelAt(Plain, Width, Width - 1 - d, Height / 2),
               "right border column %d of a frame extended under its own caption is %06lx instead of the theme "
               "frame's %06lx\n", d, PixelAt(Glass, Width, Width - 1 - d, Height / 2),
               PixelAt(Plain, Width, Width - 1 - d, Height / 2));
            ok(PixelAt(Glass, Width, Width / 2, Height - 1 - d) == PixelAt(Plain, Width, Width / 2, Height - 1 - d),
               "bottom border row %d of a frame extended under its own caption is %06lx instead of the theme "
               "frame's %06lx\n", d, PixelAt(Glass, Width, Width / 2, Height - 1 - d),
               PixelAt(Plain, Width, Width / 2, Height - 1 - d));
        }
    }
    if (Plain)
        HeapFree(GetProcessHeap(), 0, Plain);
    if (Glass)
        HeapFree(GetProcessHeap(), 0, Glass);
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
    Class.lpfnWndProc = OwnCaptionProc;
    Class.lpszClassName = L"NonClientOwnCaption";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    TestOwnCaptionBorders();
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
