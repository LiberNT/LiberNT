/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test PSM_RECALCPAGESIZES after a larger page is added to a property sheet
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

static INT_PTR CALLBACK PageProc(HWND hDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return FALSE;
}

static void InitTemplate(PAGE_TEMPLATE *Template, short Width, short Height)
{
    ZeroMemory(Template, sizeof(*Template));
    Template->Header.style = WS_CHILD | WS_DISABLED | WS_CAPTION | DS_3DLOOK;
    Template->Header.cx = Width;
    Template->Header.cy = Height;
}

static void InitPage(PROPSHEETPAGEW *Page, PAGE_TEMPLATE *Template)
{
    ZeroMemory(Page, sizeof(*Page));
    Page->dwSize = sizeof(*Page);
    Page->dwFlags = PSP_DLGINDIRECT;
    Page->hInstance = GetModuleHandleW(NULL);
    Page->pResource = &Template->Header;
    Page->pfnDlgProc = PageProc;
}

static INT_PTR CALLBACK
ResultPageProc(HWND Window, UINT Message, WPARAM Word, LPARAM Param)
{
    UNREFERENCED_PARAMETER(Word);

    if (Message == WM_INITDIALOG)
        SetWindowLongPtrW(Window, DWLP_USER, ((LPCPROPSHEETPAGEW)Param)->lParam);
    if (Message == WM_NOTIFY && ((LPNMHDR)Param)->code == PSN_APPLY &&
        GetWindowLongPtrW(Window, DWLP_USER))
    {
        SetWindowLongPtrW(Window, DWLP_MSGRESULT, PSNRET_INVALID_NOCHANGEPAGE);
        return TRUE;
    }
    return FALSE;
}

static void
TestApplyResult(void)
{
    static const struct
    {
        UINT Request;
        BOOL Apply, Reject, Press;
        INT Expected;
    } Cases[] = {
        {0, FALSE, FALSE, FALSE, 0},
        {0, TRUE, FALSE, FALSE, IDOK},
        {0, TRUE, FALSE, TRUE, IDOK},
        {0, TRUE, TRUE, FALSE, 0},
        {PSM_REBOOTSYSTEM, FALSE, FALSE, FALSE, 0},
        {PSM_RESTARTWINDOWS, TRUE, TRUE, FALSE, 0},
        {PSM_RESTARTWINDOWS, TRUE, FALSE, FALSE, ID_PSRESTARTWINDOWS},
        {PSM_REBOOTSYSTEM, TRUE, FALSE, TRUE, ID_PSREBOOTSYSTEM},
    };
    PAGE_TEMPLATE Template;
    PROPSHEETPAGEW Page;
    PROPSHEETHEADERW Header = {0};
    UINT Index;

    InitTemplate(&Template, 120, 80);
    InitPage(&Page, &Template);
    Page.pfnDlgProc = ResultPageProc;
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_MODELESS | PSH_PROPSHEETPAGE;
    Header.hInstance = Page.hInstance;
    Header.pszCaption = L"Apply result";
    Header.nPages = 1;
    Header.ppsp = &Page;
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        HWND Sheet, Current;
        LRESULT Result;

        Page.lParam = Cases[Index].Reject;
        Sheet = (HWND)PropertySheetW(&Header);
        ok(IsWindow(Sheet), "Case %u failed to create the sheet\n", Index);
        if (!IsWindow(Sheet))
            continue;

        Current = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
        ok(IsWindow(Current), "Case %u has no current page\n", Index);
        SendMessageW(Sheet, PSM_CHANGED, (WPARAM)Current, 0);
        if (Cases[Index].Request)
            SendMessageW(Sheet, Cases[Index].Request, 0, 0);
        Result = SendMessageW(Sheet, PSM_GETRESULT, 0, 0);
        ok(Result == -1, "Case %u has an early result %ld\n", Index, (LONG)Result);
        if (Cases[Index].Apply)
        {
            if (Cases[Index].Press)
                SendMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_APPLYNOW, 0);
            else
            {
                Result = SendMessageW(Sheet, PSM_APPLY, 0, 0);
                ok(Result == !Cases[Index].Reject, "Case %u apply returned %ld\n", Index, (LONG)Result);
            }
        }
        Current = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
        if (Cases[Index].Expected > IDOK)
            ok(!Current, "Case %u still active after a restart request\n", Index);
        else
        {
            ok(IsWindow(Current), "Case %u closed too early\n", Index);
            Result = SendMessageW(Sheet, PSM_GETRESULT, 0, 0);
            ok(Result == -1, "Case %u returned %ld before cancel\n", Index, (LONG)Result);
            SendMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
        }
        Current = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
        ok(!Current, "Case %u still active after closing\n", Index);
        Result = SendMessageW(Sheet, PSM_GETRESULT, 0, 0);
        ok(Result == Cases[Index].Expected, "Case %u returned %ld, expected %d\n",
           Index, (LONG)Result, Cases[Index].Expected);
        DestroyWindow(Sheet);
    }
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

START_TEST(PropSheetRecalc)
{
    PAGE_TEMPLATE SmallTemplate, LargeTemplate;
    PROPSHEETPAGEW SmallPage, LargePage;
    PROPSHEETHEADERW Header;
    HPROPSHEETPAGE LargeHandle;
    HWND Sheet, Tab;
    RECT Display, Needed;
    LRESULT Result;

    TestApplyResult();
    InitTemplate(&SmallTemplate, 100, 50);
    InitTemplate(&LargeTemplate, 300, 200);
    InitPage(&SmallPage, &SmallTemplate);
    InitPage(&LargePage, &LargeTemplate);

    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_MODELESS | PSH_PROPSHEETPAGE | PSH_NOAPPLYNOW;
    Header.hInstance = GetModuleHandleW(NULL);
    Header.pszCaption = L"PropSheetRecalc";
    Header.nPages = 1;
    Header.ppsp = &SmallPage;

    Sheet = (HWND)PropertySheetW(&Header);
    ok(Sheet != NULL && IsWindow(Sheet), "The modeless property sheet was not created\n");
    if (!Sheet || !IsWindow(Sheet))
        return;
    PumpMessages();

    LargeHandle = CreatePropertySheetPageW(&LargePage);
    ok(LargeHandle != NULL, "The large page was not created\n");
    ok(PropSheet_AddPage(Sheet, LargeHandle), "The large page was not added\n");

    Result = SendMessageW(Sheet, PSM_RECALCPAGESIZES, 0, 0);
    ok(Result == TRUE, "PSM_RECALCPAGESIZES returned %Id\n", (ptrdiff_t)Result);
    PumpMessages();

    Tab = PropSheet_GetTabControl(Sheet);
    ok(Tab != NULL, "The sheet has no tab control\n");
    GetClientRect(Tab, &Display);
    TabCtrl_AdjustRect(Tab, FALSE, &Display);
    SetRect(&Needed, 0, 0, LargeTemplate.Header.cx, LargeTemplate.Header.cy);
    MapDialogRect(Sheet, &Needed);
    ok(Display.right - Display.left >= Needed.right && Display.bottom - Display.top >= Needed.bottom,
       "The page area is %ldx%ld, the large page needs %ldx%ld\n", Display.right - Display.left,
       Display.bottom - Display.top, Needed.right, Needed.bottom);

    DestroyWindow(Sheet);
    PumpMessages();
}
