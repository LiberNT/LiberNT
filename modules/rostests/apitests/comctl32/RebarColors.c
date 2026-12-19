/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that rebar bands follow a change of the system colors
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

#define OWN_FORE RGB(10, 20, 30)
#define OWN_BACK RGB(40, 50, 60)

static HWND
CreateRebar(HWND Parent, BOOL OwnColors)
{
    REBARBANDINFOW Band = { sizeof(Band) };
    HWND Rebar = CreateWindowExW(0, REBARCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE | CCS_NORESIZE | CCS_NODIVIDER, 0, 0,
                                 300, 40, Parent, NULL, GetModuleHandleW(NULL), NULL);
    HWND Child = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD, 0, 0, 50, 20, Rebar, NULL, GetModuleHandleW(NULL), NULL);

    SetWindowTheme(Rebar, L"", L"");
    Band.fMask = RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_SIZE | (OwnColors ? RBBIM_COLORS : 0);
    Band.hwndChild = Child;
    Band.cxMinChild = 50;
    Band.cyMinChild = 20;
    Band.cx = 300;
    Band.clrFore = OWN_FORE;
    Band.clrBack = OWN_BACK;
    ok(SendMessageW(Rebar, RB_INSERTBANDW, (WPARAM)-1, (LPARAM)&Band) != 0, "No band was added\n");
    ShowWindow(Child, SW_HIDE);
    return Rebar;
}

static void
CheckBand(HWND Rebar, PCSTR When, COLORREF Fore, COLORREF Back)
{
    REBARBANDINFOW Band = { sizeof(Band) };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 300, -40, 1, 32, BI_RGB } };
    HDC hdc = CreateCompatibleDC(NULL);
    PVOID Bits;
    HBITMAP Bitmap = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(hdc, Bitmap);
    COLORREF Drawn;

    Band.fMask = RBBIM_COLORS;
    ok(SendMessageW(Rebar, RB_GETBANDINFOW, 0, (LPARAM)&Band) != 0, "%s: no band information\n", When);
    ok(Band.clrFore == Fore, "%s: the band text is %06lx, expected %06lx\n", When, Band.clrFore, Fore);
    ok(Band.clrBack == Back, "%s: the band background is %06lx, expected %06lx\n", When, Band.clrBack, Back);

    SendMessageW(Rebar, WM_ERASEBKGND, (WPARAM)hdc, 0);
    GdiFlush();
    Drawn = GetPixel(hdc, 150, 10);
    ok(Drawn == Back, "%s: the band is drawn in %06lx, expected %06lx\n", When, Drawn, Back);
    SelectObject(hdc, Old);
    DeleteObject(Bitmap);
    DeleteDC(hdc);
}

START_TEST(RebarColors)
{
    INT Elements[2] = { COLOR_BTNFACE, COLOR_BTNTEXT };
    COLORREF Saved[2] = { GetSysColor(COLOR_BTNFACE), GetSysColor(COLOR_BTNTEXT) };
    COLORREF Changed[2] = { RGB(200, 100, 50), RGB(30, 60, 90) };
    INITCOMMONCONTROLSEX Classes = { sizeof(Classes), ICC_COOL_CLASSES | ICC_STANDARD_CLASSES };
    HWND Parent, Plain, Own;

    InitCommonControlsEx(&Classes);
    Parent = CreateWindowExW(0, WC_STATICW, NULL, WS_POPUP, 0, 0, 300, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "No parent window\n");
    Plain = CreateRebar(Parent, FALSE);
    Own = CreateRebar(Parent, TRUE);
    CheckBand(Plain, "Before the change", Saved[1], Saved[0]);
    CheckBand(Own, "Own colors before the change", OWN_FORE, OWN_BACK);

    ok(SetSysColors(_countof(Elements), Elements, Changed), "SetSysColors failed with %lu\n", GetLastError());
    SendMessageW(Plain, WM_SYSCOLORCHANGE, 0, 0);
    SendMessageW(Own, WM_SYSCOLORCHANGE, 0, 0);
    CheckBand(Plain, "After the change", Changed[1], Changed[0]);
    CheckBand(Own, "Own colors after the change", OWN_FORE, OWN_BACK);

    ok(SetSysColors(_countof(Elements), Elements, Saved), "SetSysColors failed with %lu\n", GetLastError());
    DestroyWindow(Parent);
}
