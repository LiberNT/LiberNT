/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a property sheet sizes a page from the font of its template
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>

#define IDC_SUNKEN_LINE 0x3026
#define PAGE_WIDTH 323
#define PAGE_HEIGHT 155

typedef struct _PAGE_FONT
{
    const char *Name;
    DWORD Style;
    WORD PointSize;
    const WCHAR *Face;
} PAGE_FONT;

static const PAGE_FONT PageFonts[] =
{
    { "MS Shell Dlg 8", DS_SETFONT | DS_FIXEDSYS, 8, L"MS Shell Dlg" },
    { "MS Shell Dlg 9", DS_SETFONT | DS_FIXEDSYS, 9, L"MS Shell Dlg" },
    { "Tahoma 12", DS_SETFONT, 12, L"Tahoma" },
    { "no font", 0, 0, NULL },
};

static WORD *PutString(WORD *Cursor, const WCHAR *String)
{
    do
        *Cursor++ = *String;
    while (*String++);
    return Cursor;
}

static void BuildTemplate(WORD *Buffer, const PAGE_FONT *Font)
{
    WORD *Cursor = Buffer;
    DWORD Style = WS_CHILD | Font->Style;

    *Cursor++ = 1;
    *Cursor++ = 0xFFFF;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = LOWORD(Style);
    *Cursor++ = HIWORD(Style);
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = 0;
    *Cursor++ = PAGE_WIDTH;
    *Cursor++ = PAGE_HEIGHT;
    *Cursor++ = 0;
    *Cursor++ = 0;
    Cursor = PutString(Cursor, L"Page");
    if (Font->Style & DS_SETFONT)
    {
        *Cursor++ = Font->PointSize;
        *Cursor++ = FW_NORMAL;
        *Cursor++ = MAKEWORD(FALSE, DEFAULT_CHARSET);
        PutString(Cursor, Font->Face);
    }
}

static INT_PTR CALLBACK PageProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return FALSE;
}

static void PumpMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static void TestPageFont(const PAGE_FONT *Font, BOOL Wizard)
{
    WORD Template[128];
    PROPSHEETPAGEW Page;
    PROPSHEETHEADERW Header;
    HWND Sheet, PageWindow, Container;
    RECT PageRect, Expected, Area;

    ZeroMemory(Template, sizeof(Template));
    BuildTemplate(Template, Font);

    ZeroMemory(&Page, sizeof(Page));
    Page.dwSize = sizeof(Page);
    Page.dwFlags = PSP_DLGINDIRECT;
    Page.hInstance = GetModuleHandleW(NULL);
    Page.pResource = (const DLGTEMPLATE *)Template;
    Page.pfnDlgProc = PageProc;
    if (Wizard)
    {
        Page.dwFlags |= PSP_USEHEADERTITLE;
        Page.pszHeaderTitle = L"Header";
    }

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_MODELESS | PSH_PROPSHEETPAGE | (Wizard ? PSH_WIZARD97 | PSH_HEADER : PSH_NOAPPLYNOW);
    Header.hInstance = GetModuleHandleW(NULL);
    Header.pszCaption = L"PropSheetPageFont";
    Header.nPages = 1;
    Header.ppsp = &Page;

    Sheet = (HWND)PropertySheetW(&Header);
    ok(Sheet != NULL && IsWindow(Sheet), "%s: the sheet was not created\n", Font->Name);
    if (!Sheet || !IsWindow(Sheet))
        return;
    PumpMessages();

    PageWindow = PropSheet_GetCurrentPageHwnd(Sheet);
    ok(PageWindow != NULL, "%s: the sheet has no page\n", Font->Name);
    if (PageWindow)
    {
        BOOL Measured;

        Measured = GetWindowRect(PageWindow, &PageRect);
        ok(Measured, "%s: GetWindowRect failed: %lu\n", Font->Name, GetLastError());
        if (!Measured)
            goto Done;
        MapWindowPoints(NULL, Sheet, (POINT *)&PageRect, 2);
        SetRect(&Expected, 0, 0, PAGE_WIDTH, PAGE_HEIGHT);
        Measured = MapDialogRect((Font->Style & DS_SETFONT) ? PageWindow : Sheet, &Expected);
        ok(Measured, "%s: MapDialogRect failed: %lu\n", Font->Name, GetLastError());
        if (!Measured)
            goto Done;
        ok(PageRect.right - PageRect.left == Expected.right && PageRect.bottom - PageRect.top == Expected.bottom,
           "%s: the page is %ldx%ld, its template is %ldx%ld\n", Font->Name,
           PageRect.right - PageRect.left, PageRect.bottom - PageRect.top, Expected.right, Expected.bottom);

        if (Wizard)
        {
            RECT Line;

            Container = GetDlgItem(Sheet, IDC_SUNKEN_LINE);
            ok(Container != NULL, "%s: the wizard has no line above its buttons\n", Font->Name);
            if (!Container)
                goto Done;
            Measured = GetClientRect(Sheet, &Area) && GetWindowRect(Container, &Line);
            ok(Measured, "%s: the wizard could not be measured: %lu\n", Font->Name, GetLastError());
            if (!Measured)
                goto Done;
            MapWindowPoints(NULL, Sheet, (POINT *)&Line, 2);
            Area.bottom = Line.top;
        }
        else
        {
            Container = PropSheet_GetTabControl(Sheet);
            ok(Container != NULL, "%s: the sheet has no tab control\n", Font->Name);
            if (!Container)
                goto Done;
            Measured = GetClientRect(Container, &Area);
            ok(Measured, "%s: GetClientRect failed on the tab control: %lu\n", Font->Name, GetLastError());
            if (!Measured)
                goto Done;
            TabCtrl_AdjustRect(Container, FALSE, &Area);
            MapWindowPoints(Container, Sheet, (POINT *)&Area, 2);
        }
        ok(PageRect.left >= Area.left && PageRect.top >= Area.top &&
           PageRect.right <= Area.right && PageRect.bottom <= Area.bottom,
           "%s: the page (%ld,%ld)-(%ld,%ld) is outside the page area (%ld,%ld)-(%ld,%ld)\n", Font->Name,
           PageRect.left, PageRect.top, PageRect.right, PageRect.bottom,
           Area.left, Area.top, Area.right, Area.bottom);
    }

Done:
    DestroyWindow(Sheet);
    PumpMessages();
}

START_TEST(PropSheetPageFont)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(PageFonts); i++)
    {
        TestPageFont(&PageFonts[i], TRUE);
        TestPageFont(&PageFonts[i], FALSE);
    }
}
