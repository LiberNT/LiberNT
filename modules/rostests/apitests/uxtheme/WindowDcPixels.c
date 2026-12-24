/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A read of a window DC returns the caption, the borders and the scroll bar that are on screen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>

static HRESULT (WINAPI *pDwmFlush)(void);
static HRESULT (WINAPI *pDwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);

static void
TestPixel(HDC WindowDc, HDC CopyDc, HDC Screen, const RECT *WindowRect, const char *Name, int x, int y)
{
    COLORREF Read = GetPixel(WindowDc, x, y), Copied = GetPixel(CopyDc, x, y);

    ok(Read == Copied, "%s: GetPixel(%d,%d) is %06lx, BitBlt copied %06lx\n", Name, x, y, Read, Copied);
    if (Screen)
    {
        COLORREF Shown = GetPixel(Screen, WindowRect->left + x, WindowRect->top + y);

        ok(Copied == Shown, "%s: BitBlt copied %06lx at (%d,%d), the screen shows %06lx\n", Name, Copied, x, y, Shown);
    }
}

static void
TestWindow(int Backdrop, COLORREF Caption, BOOL Active)
{
    SCROLLBARINFO Info = { sizeof(Info) };
    HDC WindowDc, CopyDc, Screen;
    HGDIOBJ Old;
    HBITMAP Bitmap;
    BOOL Disable = TRUE;
    RECT Rect, Client;
    POINT Origin = {0, 0};
    HWND Window, Cover;
    COLORREF Uncovered;
    char Name[64];
    int Width, Height, Left, Bottom, Middle, x, y;

    sprintf(Name, "caption, backdrop %d, color %08lx, %s", Backdrop, Caption, Active ? "active" : "inactive");
    Window = CreateWindowExW(WS_EX_TOPMOST, L"WindowDcPixels", L"", WS_POPUP | WS_CAPTION | WS_VSCROLL,
                             60, 60, 360, 240, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    ok_hr(pDwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Disable, sizeof(Disable)), S_OK);
    ok_hr(pDwmSetWindowAttribute(Window, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop)), S_OK);
    ok_hr(pDwmSetWindowAttribute(Window, DWMWA_CAPTION_COLOR, &Caption, sizeof(Caption)), S_OK);
    SetScrollRange(Window, SB_VERT, 0, 100, FALSE);
    ShowWindow(Window, Active ? SW_SHOW : SW_SHOWNOACTIVATE);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    ok_hr(pDwmFlush(), S_OK);
    ok_hr(pDwmFlush(), S_OK);

    GetWindowRect(Window, &Rect);
    GetClientRect(Window, &Client);
    ClientToScreen(Window, &Origin);
    ok(GetScrollBarInfo(Window, OBJID_VSCROLL, &Info), "GetScrollBarInfo failed, error %lu\n", GetLastError());
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    Left = Origin.x - Rect.left;
    Bottom = Rect.bottom - Origin.y - Client.bottom;
    Middle = Origin.y - Rect.top + Client.bottom / 2;
    ok(Left > 1 && Bottom > 1, "the frame is %d wide and %d high\n", Left, Bottom);

    Screen = GetDC(NULL);
    WindowDc = GetWindowDC(Window);
    CopyDc = CreateCompatibleDC(WindowDc);
    Bitmap = CreateCompatibleBitmap(WindowDc, Width, Height);
    Old = SelectObject(CopyDc, Bitmap);
    ok(BitBlt(CopyDc, 0, 0, Width, Height, WindowDc, 0, 0, SRCCOPY), "BitBlt failed, error %lu\n", GetLastError());

    for (x = Width / 4; x <= Width / 2; x += 10)
    {
        y = (Origin.y - Rect.top + Left) / 2;
        TestPixel(WindowDc, CopyDc, Screen, &Rect, Name, x, y);
        if (Caption != DWMWA_COLOR_DEFAULT)
            ok(GetPixel(CopyDc, x, y) == Caption, "%s: BitBlt copied %06lx at (%d,%d)\n", Name, GetPixel(CopyDc, x, y), x, y);
    }
    TestPixel(WindowDc, CopyDc, NULL, &Rect, "left border", Left / 2, Middle);
    TestPixel(WindowDc, CopyDc, NULL, &Rect, "right border", Width - 1 - Left / 2, Middle);
    TestPixel(WindowDc, CopyDc, NULL, &Rect, "bottom border", Width / 2, Height - 1 - Bottom / 2);
    TestPixel(WindowDc, CopyDc, Screen, &Rect, "client", Left + Client.right / 2, Middle);
    x = (Info.rcScrollBar.left + Info.rcScrollBar.right) / 2 - Rect.left;
    for (y = Info.rcScrollBar.top + 2; y < Info.rcScrollBar.bottom - 2; y += 8)
        TestPixel(WindowDc, CopyDc, Screen, &Rect, "scroll bar", x, y - Rect.top);

    x = Width / 4;
    y = (Origin.y - Rect.top + Left) / 2;
    Uncovered = GetPixel(CopyDc, x, y);
    Cover = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP | SS_BLACKRECT,
                            Rect.left, Rect.top, Width, Origin.y - Rect.top, NULL, NULL, NULL, NULL);
    ok(Cover != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    ok_hr(pDwmSetWindowAttribute(Cover, DWMWA_TRANSITIONS_FORCEDISABLED, &Disable, sizeof(Disable)), S_OK);
    ShowWindow(Cover, SW_SHOWNOACTIVATE);
    UpdateWindow(Cover);
    ok_hr(pDwmFlush(), S_OK);
    ok_hr(pDwmFlush(), S_OK);
    ok(GetPixel(Screen, Rect.left + x, Rect.top + y) != Uncovered, "%s: the cover is not on screen\n", Name);
    ok(GetPixel(WindowDc, x, y) == Uncovered, "%s: %06lx is read under another window instead of %06lx\n", Name,
       GetPixel(WindowDc, x, y), Uncovered);
    DestroyWindow(Cover);

    SelectObject(CopyDc, Old);
    DeleteObject(Bitmap);
    DeleteDC(CopyDc);
    ReleaseDC(Window, WindowDc);
    ReleaseDC(NULL, Screen);
    DestroyWindow(Window);
}

START_TEST(WindowDcPixels)
{
    HMODULE Dwmapi = LoadLibraryW(L"dwmapi.dll");
    WNDCLASSW Class = {0};
    int Backdrop;

    if (!IsThemeActive())
    {
        skip("Visual styles are not active\n");
        return;
    }
    pDwmFlush = (void *)GetProcAddress(Dwmapi, "DwmFlush");
    pDwmSetWindowAttribute = (void *)GetProcAddress(Dwmapi, "DwmSetWindowAttribute");
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = L"WindowDcPixels";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    for (Backdrop = DWMSBT_AUTO; Backdrop <= DWMSBT_TABBEDWINDOW; Backdrop++)
    {
        TestWindow(Backdrop, DWMWA_COLOR_DEFAULT, FALSE);
        TestWindow(Backdrop, DWMWA_COLOR_DEFAULT, TRUE);
    }
    TestWindow(DWMSBT_NONE, RGB(0x40, 0x80, 0xC0), FALSE);
    TestWindow(DWMSBT_NONE, RGB(0x40, 0x80, 0xC0), TRUE);
    TestWindow(DWMSBT_MAINWINDOW, RGB(0x40, 0x80, 0xC0), TRUE);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
