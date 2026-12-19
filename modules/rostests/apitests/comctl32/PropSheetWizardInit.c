/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where and when a property sheet is placed after PSCB_INITIALIZED
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wine/test.h"
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>

typedef struct _PAGE_TEMPLATE
{
    DLGTEMPLATE Header;
    WORD Menu;
    WORD Class;
    WORD Title;
    WORD Padding;
} PAGE_TEMPLATE;

static WNDPROC OldSheetProc;
static BOOL InitFocusInSheet;
static INT Moves, Sizes;
static INT CallbackMoveX = -1;

static INT_PTR CALLBACK
PageProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return FALSE;
}

static LRESULT CALLBACK
SheetProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_MOVE)
        Moves++;
    else if (Msg == WM_SIZE)
        Sizes++;
    return CallWindowProcW(OldSheetProc, hWnd, Msg, wParam, lParam);
}

static void
CheckChildOrder(HWND Sheet, DWORD Flags)
{
    static const INT WizardIds[] = { 0, 0x3020, 0x3026, 0x3023, 0x3024, 0x3025, IDCANCEL, IDHELP, 0x3027 };
    static const INT SheetIds[] = { 0, IDOK, IDCANCEL, 0x3021, IDHELP, 0x3020 };
    const INT *Ids = (Flags & (PSH_WIZARD | PSH_WIZARD97)) ? WizardIds : SheetIds;
    UINT Count = (Flags & (PSH_WIZARD | PSH_WIZARD97)) ? ARRAYSIZE(WizardIds) : ARRAYSIZE(SheetIds);
    HWND Child;
    UINT i = 0;

    for (Child = GetWindow(Sheet, GW_CHILD); Child; Child = GetWindow(Child, GW_HWNDNEXT), i++)
    {
        if (i < Count)
            ok(GetDlgCtrlID(Child) == Ids[i], "flags 0x%lx: child %u has id 0x%x, expected 0x%x\n",
               Flags, i, GetDlgCtrlID(Child), Ids[i]);
    }
    ok(i == Count, "flags 0x%lx: %u children, expected %u\n", Flags, i, Count);
}

static int CALLBACK
SheetCallback(HWND hWnd, UINT Msg, LPARAM lParam)
{
    if (Msg == PSCB_INITIALIZED)
    {
        HWND Focus = GetFocus();

        InitFocusInSheet = Focus && (Focus == hWnd || IsChild(hWnd, Focus));
        OldSheetProc = (WNDPROC)SetWindowLongPtrW(hWnd, GWLP_WNDPROC, (LONG_PTR)SheetProc);
        if (CallbackMoveX >= 0)
        {
            SetWindowPos(hWnd, NULL, CallbackMoveX, 150, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            Moves = 0;
        }
    }
    return 0;
}

static void
RunSheet(DWORD Flags, HWND Parent, INT MoveX)
{
    PAGE_TEMPLATE Template;
    PROPSHEETPAGEW Page;
    PROPSHEETHEADERW Header;
    HPROPSHEETPAGE hPage;
    POINT Origin = { 16, 16 };
    RECT Rect;
    HWND Sheet;

    ZeroMemory(&Template, sizeof(Template));
    Template.Header.style = WS_CHILD | WS_DISABLED | WS_CAPTION | DS_3DLOOK;
    Template.Header.cx = 200;
    Template.Header.cy = 100;
    ZeroMemory(&Page, sizeof(Page));
    Page.dwSize = sizeof(Page);
    Page.dwFlags = PSP_DLGINDIRECT;
    Page.hInstance = GetModuleHandleW(NULL);
    Page.pResource = &Template.Header;
    Page.pfnDlgProc = PageProc;
    hPage = CreatePropertySheetPageW(&Page);
    ok(hPage != NULL, "CreatePropertySheetPageW failed\n");

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = PROPSHEETHEADERW_V1_SIZE;
    Header.dwFlags = Flags | PSH_USECALLBACK | PSH_MODELESS;
    Header.pszCaption = L"test caption";
    Header.nPages = 1;
    Header.hwndParent = Parent;
    CallbackMoveX = MoveX;
    Moves = Sizes = 0;
    Header.phpage = &hPage;
    Header.pfnCallback = SheetCallback;
    Sheet = (HWND)PropertySheetW(&Header);
    ok(Sheet != NULL && Sheet != INVALID_HANDLE_VALUE, "PropertySheetW failed\n");
    if (!Sheet || Sheet == INVALID_HANDLE_VALUE)
        return;

    GetWindowRect(Sheet, &Rect);
    if (Parent != GetDesktopWindow())
        ClientToScreen(Parent, &Origin);
    ok(!InitFocusInSheet, "flags 0x%lx: the sheet had the focus at PSCB_INITIALIZED\n", Flags);
    ok(Rect.left == Origin.x && Rect.top == Origin.y, "flags 0x%lx movex %d: sheet at %s, expected %ld,%ld\n",
       Flags, MoveX, wine_dbgstr_rect(&Rect), Origin.x, Origin.y);
    ok(GetFocus() != NULL && IsChild(Sheet, GetFocus()), "flags 0x%lx: focus %p is not in the sheet\n", Flags, GetFocus());
    ok(Moves == 1, "flags 0x%lx movex %d: sheet moved %d times after PSCB_INITIALIZED\n", Flags, MoveX, Moves);
    CheckChildOrder(Sheet, Flags);
    if (Flags & (PSH_WIZARD | PSH_WIZARD97))
        ok(Sizes == 1, "flags 0x%lx: sheet sized %d times after PSCB_INITIALIZED\n", Flags, Sizes);
    DestroyWindow(Sheet);
}

START_TEST(PropSheetWizardInit)
{
    HWND Owner;

    RunSheet(PSH_NOAPPLYNOW | PSH_WIZARD, GetDesktopWindow(), -1);
    RunSheet(PSH_NOAPPLYNOW | PSH_WIZARD, GetDesktopWindow(), 300);
    RunSheet(PSH_NOAPPLYNOW, GetDesktopWindow(), -1);
    RunSheet(PSH_NOAPPLYNOW | PSH_WIZARD97 | PSH_WIZARD_LITE, GetDesktopWindow(), -1);
    Owner = CreateWindowExW(0, L"STATIC", NULL, WS_POPUP | WS_VISIBLE, 400, 300, 300, 200, NULL, NULL, NULL, NULL);
    RunSheet(PSH_NOAPPLYNOW | PSH_WIZARD, Owner, -1);
    RunSheet(PSH_NOAPPLYNOW, Owner, -1);
    DestroyWindow(Owner);
}
