/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that menu text and background colors of a dark window match
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <vssym32.h>

#define SURFACE 32

typedef BOOLEAN (WINAPI *PFN_ALLOWDARK)(HWND, BOOLEAN);
typedef int (WINAPI *PFN_SETAPPMODE)(int);

static DWORD Luma(COLORREF Color)
{
    return (GetRValue(Color) + GetGValue(Color) + GetBValue(Color)) / 3;
}

static const struct
{
    int Part;
    int State;
    int Row;
    const char *Name;
} Layers[] =
{
    { MENU_POPUPITEM, MPI_NORMAL, SURFACE / 2, "item" },
    { MENU_POPUPITEM, MPI_HOT, SURFACE / 2, "hot item" },
    { MENU_POPUPITEM, MPI_DISABLED, SURFACE / 2, "disabled item" },
    { MENU_POPUPGUTTER, 0, SURFACE / 2, "gutter" },
    { MENU_POPUPSEPARATOR, 0, 2, "separator" },
    { MENU_POPUPBORDERS, 0, SURFACE / 2, "borders" },
    { MENU_POPUPSUBMENU, MSM_NORMAL, 2, "submenu arrow" },
    { MENU_POPUPCHECKBACKGROUND, MCB_NORMAL, 2, "check background" },
    { MENU_POPUPCHECK, MC_CHECKMARKNORMAL, 2, "check mark" },
};

static void CheckMenu(HWND Window, BOOL Dark, const char *Name)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), SURFACE, -SURFACE, 1, 32, BI_RGB}};
    RECT Rect = {0, 0, SURFACE, SURFACE};
    COLORREF Text = 0xdeadbe;
    HBITMAP Bitmap, OldBitmap;
    HTHEME Theme;
    DWORD *Bits, Background;
    HRESULT hr;
    HDC Dc;
    UINT i;

    Theme = OpenThemeData(Window, VSCLASS_MENU);
    ok(Theme != NULL, "%s: OpenThemeData failed with %lu\n", Name, GetLastError());
    if (!Theme)
        return;

    hr = GetThemeColor(Theme, MENU_POPUPITEM, MPI_NORMAL, TMT_TEXTCOLOR, &Text);
    ok(hr == S_OK, "%s: GetThemeColor returned %#lx\n", Name, hr);

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Dc && Bitmap, "%s: cannot create the surface\n", Name);
    if (Dc && Bitmap)
    {
        OldBitmap = SelectObject(Dc, Bitmap);
        for (i = 0; i < SURFACE * SURFACE; i++)
            Bits[i] = 0x00ff00ff;
        hr = DrawThemeBackground(Theme, Dc, MENU_POPUPBACKGROUND, 0, &Rect, NULL);
        ok(hr == S_OK, "%s: DrawThemeBackground returned %#lx\n", Name, hr);
        GdiFlush();
        Background = Bits[SURFACE * SURFACE / 2 + SURFACE / 2] & 0xffffff;
        trace("%s: text %06lx, popup background %06lx\n", Name, Text, Background);
        ok((Luma(Text) > 127) == Dark, "%s: text %06lx for a %s menu\n", Name, Text, Dark ? "dark" : "light");
        ok((Luma(Background) < 128) == Dark, "%s: background %06lx for a %s menu\n", Name, Background,
           Dark ? "dark" : "light");
        for (i = 0; i < ARRAYSIZE(Layers); i++)
        {
            DrawThemeBackground(Theme, Dc, MENU_POPUPBACKGROUND, 0, &Rect, NULL);
            hr = DrawThemeBackground(Theme, Dc, Layers[i].Part, Layers[i].State, &Rect, NULL);
            ok(hr == S_OK, "%s: drawing the %s returned %#lx\n", Name, Layers[i].Name, hr);
            GdiFlush();
            Background = Bits[SURFACE * Layers[i].Row + SURFACE / 2] & 0xffffff;
            trace("%s: %s background %06lx\n", Name, Layers[i].Name, Background);
            ok((Luma(Background) < 128) == Dark, "%s: %s background %06lx for a %s menu\n", Name, Layers[i].Name,
               Background, Dark ? "dark" : "light");
        }
        SelectObject(Dc, OldBitmap);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    CloseThemeData(Theme);
}

START_TEST(DarkMenu)
{
    HMODULE Module = GetModuleHandleW(L"uxtheme.dll");
    PFN_ALLOWDARK AllowDark = (PFN_ALLOWDARK)GetProcAddress(Module, MAKEINTRESOURCEA(133));
    PFN_SETAPPMODE SetAppMode = (PFN_SETAPPMODE)GetProcAddress(Module, MAKEINTRESOURCEA(135));
    HWND Frame, Owned, Other;
    int OldMode;

    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        return;
    }
    ok(AllowDark && SetAppMode, "Dark mode entry points are missing\n");
    if (!AllowDark || !SetAppMode)
        return;

    OldMode = SetAppMode(2);
    Frame = CreateWindowExW(0, L"STATIC", L"frame", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    Owned = CreateWindowExW(0, L"STATIC", L"owned", WS_POPUP, 0, 0, 100, 100, Frame, NULL, NULL, NULL);
    Other = CreateWindowExW(0, L"STATIC", L"other", WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    ok(Frame && Owned && Other, "CreateWindowExW failed with %lu\n", GetLastError());
    AllowDark(Frame, TRUE);

    CheckMenu(NULL, TRUE, "no window");
    CheckMenu(Frame, TRUE, "allowed window");
    CheckMenu(Owned, FALSE, "owned popup");
    CheckMenu(Other, FALSE, "other window");
    CheckMenu(Frame, TRUE, "allowed window again");

    SetWindowTheme(Frame, L"Explorer", NULL);
    SetWindowTheme(Frame, NULL, NULL);
    CheckMenu(Frame, TRUE, "after SetWindowTheme");

    AllowDark(Owned, TRUE);
    CheckMenu(Owned, TRUE, "allowed popup");

    DestroyWindow(Other);
    DestroyWindow(Owned);
    DestroyWindow(Frame);
    SetAppMode(OldMode);
}
