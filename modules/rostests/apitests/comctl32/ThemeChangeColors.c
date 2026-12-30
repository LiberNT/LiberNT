/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a status bar takes new system colors with a theme change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

#define WIDTH 300
#define HEIGHT 40
#define PIXELS (WIDTH * HEIGHT)
#define UNPAINTED RGB(18, 52, 86)

typedef struct _CANVAS
{
    HDC hdc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    DWORD *Bits;
} CANVAS;

static BOOL
CreateCanvas(CANVAS *Canvas)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), WIDTH, -HEIGHT, 1, 32, BI_RGB } };

    Canvas->hdc = CreateCompatibleDC(NULL);
    ok(Canvas->hdc != NULL, "CreateCompatibleDC failed\n");
    if (!Canvas->hdc)
        return FALSE;
    Canvas->Bitmap = CreateDIBSection(Canvas->hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Canvas->Bits, NULL, 0);
    ok(Canvas->Bitmap != NULL && Canvas->Bits != NULL, "CreateDIBSection failed with %lu\n", GetLastError());
    if (!Canvas->Bitmap || !Canvas->Bits)
        return FALSE;
    Canvas->Old = SelectObject(Canvas->hdc, Canvas->Bitmap);
    ok(Canvas->Old != NULL, "The bitmap could not be selected\n");
    return Canvas->Old != NULL;
}

static void
DeleteCanvas(CANVAS *Canvas)
{
    if (Canvas->Old)
        SelectObject(Canvas->hdc, Canvas->Old);
    if (Canvas->Bitmap)
        DeleteObject(Canvas->Bitmap);
    if (Canvas->hdc)
        DeleteDC(Canvas->hdc);
}

static UINT
CountPixels(const CANVAS *Canvas, COLORREF Color)
{
    DWORD Wanted = RGB(GetBValue(Color), GetGValue(Color), GetRValue(Color));
    UINT Count = 0;

    for (UINT i = 0; i < PIXELS; i++)
        Count += (Canvas->Bits[i] & 0xffffff) == Wanted;
    return Count;
}

static void
DrawStatus(CANVAS *Canvas, HWND Status)
{
    const DWORD Unpainted = RGB(GetBValue(UNPAINTED), GetGValue(UNPAINTED), GetRValue(UNPAINTED));

    GdiFlush();
    for (UINT i = 0; i < PIXELS; i++)
        Canvas->Bits[i] = Unpainted;
    SendMessageW(Status, WM_PRINT, (WPARAM)Canvas->hdc, PRF_CLIENT | PRF_ERASEBKGND);
    GdiFlush();
}

/* Returns whether the drawing can tell the text color apart from everything else */
static BOOL
CheckDrawing(CANVAS *Canvas, HWND Status, COLORREF Color)
{
    UINT Empty, Text, Unpainted, Area;
    RECT Client;

    if (!GetClientRect(Status, &Client))
    {
        ok(FALSE, "GetClientRect failed with %lu\n", GetLastError());
        return FALSE;
    }
    Area = min(Client.right, WIDTH) * min(Client.bottom, HEIGHT);
    DrawStatus(Canvas, Status);
    Empty = CountPixels(Canvas, Color);
    Unpainted = CountPixels(Canvas, UNPAINTED);
    ok(Area != 0 && Unpainted <= PIXELS - Area, "%u of %u pixels are not painted, the client area has %u\n",
       Unpainted, PIXELS, Area);
    if (!Area || Unpainted > PIXELS - Area)
        return FALSE;

    if (!SendMessageW(Status, SB_SETTEXTW, 0, (LPARAM)L"HHHHHHHH"))
    {
        ok(FALSE, "The text was not set\n");
        return FALSE;
    }
    DrawStatus(Canvas, Status);
    Text = CountPixels(Canvas, Color);
    ok(Text > Empty, "The text adds nothing to the %u pixels in its color %06lx\n", Empty, Color);
    return Text > Empty;
}

static void
TestColorChange(CANVAS *Canvas, HWND Status)
{
    INT Element = COLOR_BTNTEXT;
    COLORREF Saved = GetSysColor(COLOR_BTNTEXT), Changed = RGB(255, 0, 128);
    UINT Count;

    if (!CheckDrawing(Canvas, Status, Saved))
        return;
    Count = CountPixels(Canvas, Changed);
    ok(Count == 0, "%u pixels already have the color %06lx\n", Count, Changed);
    if (Count)
        return;

    if (SetSysColors(1, &Element, &Changed))
    {
        SendMessageW(Status, WM_THEMECHANGED, 0, 0);
        DrawStatus(Canvas, Status);
        ok(CountPixels(Canvas, Changed) != 0, "The text is not drawn in the new color %06lx\n", Changed);
    }
    else
    {
        ok(FALSE, "SetSysColors failed with %lu\n", GetLastError());
    }

    ok(SetSysColors(1, &Element, &Saved), "SetSysColors failed with %lu\n", GetLastError());
    ok(GetSysColor(COLOR_BTNTEXT) == Saved, "The color is %06lx instead of %06lx\n", GetSysColor(COLOR_BTNTEXT), Saved);
    SendMessageW(Status, WM_THEMECHANGED, 0, 0);
    DrawStatus(Canvas, Status);
    ok(CountPixels(Canvas, Changed) == 0, "The text is still drawn in the color %06lx\n", Changed);
}

START_TEST(ThemeChangeColors)
{
    INITCOMMONCONTROLSEX Classes = { sizeof(Classes), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    HFONT Font = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, L"Tahoma");
    WNDCLASSW Class = { 0, DefWindowProcW, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"ThemeChangeColors" };
    HWND Parent = NULL, Status = NULL;
    CANVAS Canvas = { 0 };
    ATOM Registered;

    ok(Font != NULL, "CreateFontW failed\n");
    ok(InitCommonControlsEx(&Classes), "InitCommonControlsEx failed\n");
    /* A plain parent does not forward WM_SYSCOLORCHANGE */
    Registered = RegisterClassW(&Class);
    ok(Registered != 0, "RegisterClassW failed with %lu\n", GetLastError());
    if (Registered)
        Parent = CreateWindowExW(WS_EX_NOACTIVATE, Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT,
                                 NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "No parent window: %lu\n", GetLastError());
    if (Parent)
        Status = CreateWindowExW(0, STATUSCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, Parent, NULL,
                                 Class.hInstance, NULL);
    ok(Status != NULL, "No status bar: %lu\n", GetLastError());
    if (Font && Status && CreateCanvas(&Canvas))
    {
        /* A theme can bring a text color of its own */
        ok(SetWindowTheme(Status, L"", L"") == S_OK, "SetWindowTheme failed\n");
        SendMessageW(Status, WM_SETFONT, (WPARAM)Font, FALSE);
        TestColorChange(&Canvas, Status);
    }

    DeleteCanvas(&Canvas);
    if (Parent)
        DestroyWindow(Parent);
    if (Registered)
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (Font)
        DeleteObject(Font);
}
