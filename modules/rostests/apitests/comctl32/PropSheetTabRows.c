/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A property sheet has the height that its tabs need at its final width
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>

#define PAGE_WIDTH 252
#define PAGE_HEIGHT 218

typedef struct _PAGE_TEMPLATE
{
    DLGTEMPLATE Header;
    WORD Menu;
    WORD Class;
    WORD Title;
    WORD Padding;
} PAGE_TEMPLATE;

static INT_PTR CALLBACK PageProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return FALSE;
}

static void TestSheet(UINT Pages, int Rows, int *Height)
{
    static const WCHAR *Titles[] = { L"General", L"Levels", L"Enhancements", L"Advanced", L"Spatial sound", L"Another long title", L"The last of the titles", L"One more title" };
    PROPSHEETPAGEW Sheets[ARRAYSIZE(Titles)];
    PAGE_TEMPLATE Template;
    PROPSHEETHEADERW Header;
    RECT Display;
    HWND Sheet, Tab;
    UINT i;

    ZeroMemory(&Template, sizeof(Template));
    Template.Header.style = WS_CHILD | WS_DISABLED | WS_CAPTION | DS_3DLOOK;
    Template.Header.cx = PAGE_WIDTH;
    Template.Header.cy = PAGE_HEIGHT;
    ZeroMemory(Sheets, sizeof(Sheets));
    for (i = 0; i < Pages; i++)
    {
        Sheets[i].dwSize = sizeof(Sheets[i]);
        Sheets[i].dwFlags = PSP_DLGINDIRECT | PSP_USETITLE;
        Sheets[i].hInstance = GetModuleHandleW(NULL);
        Sheets[i].pResource = &Template.Header;
        Sheets[i].pszTitle = Titles[i];
        Sheets[i].pfnDlgProc = PageProc;
    }
    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_MODELESS | PSH_PROPSHEETPAGE;
    Header.hInstance = GetModuleHandleW(NULL);
    Header.pszCaption = L"PropSheetTabRows";
    Header.nPages = Pages;
    Header.ppsp = Sheets;
    Sheet = (HWND)PropertySheetW(&Header);
    ok(Sheet != NULL && IsWindow(Sheet), "%u pages: no sheet\n", Pages);
    if (!Sheet)
        return;
    Tab = (HWND)SendMessageW(Sheet, PSM_GETTABCONTROL, 0, 0);
    ok((int)SendMessageW(Tab, TCM_GETROWCOUNT, 0, 0) == Rows, "%u pages: %d rows, expected %d\n", Pages, (int)SendMessageW(Tab, TCM_GETROWCOUNT, 0, 0), Rows);
    GetClientRect(Tab, &Display);
    SendMessageW(Tab, TCM_ADJUSTRECT, FALSE, (LPARAM)&Display);
    *Height = Display.bottom - Display.top;
    trace("%u pages: display %ldx%ld\n", Pages, Display.right - Display.left, Display.bottom - Display.top);
    DestroyWindow(Sheet);
}

START_TEST(PropSheetTabRows)
{
    int One = 0, Five = 0, All = 0;

    TestSheet(1, 1, &One);
    TestSheet(5, 1, &Five);
    TestSheet(8, 2, &All);
    ok(Five == One, "The page is %d high with five tabs and %d with one\n", Five, One);
    ok(All == One, "The page is %d high with two rows of tabs and %d with one\n", All, One);
}
