/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a status bar takes new system colors with a theme change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>

#define WIDTH 300
#define HEIGHT 40

static UINT
CountTextPixels(HWND Status, COLORREF Color)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    DWORD Wanted = RGB(GetBValue(Color), GetGValue(Color), GetRValue(Color));
    HDC hdc = CreateCompatibleDC(NULL);
    DWORD *Bits;
    HBITMAP Bitmap = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(hdc, Bitmap);
    UINT Count = 0;

    SendMessageW(Status, WM_PRINTCLIENT, (WPARAM)hdc, PRF_CLIENT | PRF_ERASEBKGND);
    GdiFlush();
    for (UINT i = 0; i < WIDTH * HEIGHT; i++)
        Count += (Bits[i] & 0xffffff) == Wanted;
    SelectObject(hdc, Old);
    DeleteObject(Bitmap);
    DeleteDC(hdc);
    return Count;
}

START_TEST(ThemeChangeColors)
{
    INT Element = COLOR_BTNTEXT;
    COLORREF Saved = GetSysColor(COLOR_BTNTEXT), Changed = RGB(255, 0, 128);
    INITCOMMONCONTROLSEX Classes = { sizeof(Classes), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    HFONT Font = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, L"Tahoma");
    WNDCLASSW Class = { 0, DefWindowProcW, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"ThemeChangeColors" };
    HWND Parent, Status;
    UINT Count;

    InitCommonControlsEx(&Classes);
    /* A plain parent does not forward WM_SYSCOLORCHANGE */
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Parent = CreateWindowExW(WS_EX_NOACTIVATE, Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT,
                             NULL, NULL, Class.hInstance, NULL);
    Status = CreateWindowExW(0, STATUSCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, Parent, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Status != NULL, "No status bar: %lu\n", GetLastError());
    SendMessageW(Status, WM_SETFONT, (WPARAM)Font, FALSE);
    ok(SendMessageW(Status, SB_SETTEXTW, 0, (LPARAM)L"HHHHHHHH") != 0, "The text was not set\n");
    Count = CountTextPixels(Status, Saved);
    ok(Count != 0 && Count < WIDTH * HEIGHT / 2, "%u pixels are drawn in the text color %06lx\n", Count, Saved);
    ok(CountTextPixels(Status, Changed) == 0, "The text is already drawn in the color %06lx\n", Changed);

    ok(SetSysColors(1, &Element, &Changed), "SetSysColors failed with %lu\n", GetLastError());
    SendMessageW(Status, WM_THEMECHANGED, 0, 0);
    ok(CountTextPixels(Status, Changed) != 0, "The text is not drawn in the new color %06lx\n", Changed);

    ok(SetSysColors(1, &Element, &Saved), "SetSysColors failed with %lu\n", GetLastError());
    SendMessageW(Status, WM_THEMECHANGED, 0, 0);
    ok(CountTextPixels(Status, Changed) == 0, "The text is still drawn in the color %06lx\n", Changed);
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    DeleteObject(Font);
}
