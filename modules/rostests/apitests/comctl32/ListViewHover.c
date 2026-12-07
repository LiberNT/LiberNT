/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for what a list view does with WM_MOUSEHOVER
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static HWND Parent;
static LRESULT DlgCode;
static BOOL BlockHover;
static int DlgCodeAsked, HoverSeen, HoverBeforeDlgCode;

static LRESULT CALLBACK ParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_GETDLGCODE)
    {
        DlgCodeAsked++;
        return DlgCode;
    }
    if (Message == WM_NOTIFY && ((NMHDR *)lParam)->code == NM_HOVER)
    {
        if (!DlgCodeAsked)
            HoverBeforeDlgCode++;
        HoverSeen++;
        return BlockHover;
    }
    return DefWindowProcA(Window, Message, wParam, lParam);
}

static WNDPROC OldListProc;
static int ListDlgCodeAsked;

static LRESULT CALLBACK ListProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_GETDLGCODE)
        ListDlgCodeAsked++;
    return CallWindowProcA(OldListProc, Window, Message, wParam, lParam);
}

static HWND CreateList(DWORD ExStyle, int Items)
{
    HWND List = CreateWindowExA(0, WC_LISTVIEWA, "", WS_CHILD | WS_VISIBLE | LVS_ICON, 0, 0, 300, 200, Parent, (HMENU)1, NULL, NULL);
    LVITEMA Item = { LVIF_TEXT };
    char Text[] = "item";

    Item.pszText = Text;
    while (Items--)
        SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item);
    if (ExStyle)
        SendMessageA(List, LVM_SETEXTENDEDLISTVIEWSTYLE, ExStyle, ExStyle);
    UpdateWindow(Parent);
    return List;
}

static void SetState(HWND List, int Index, UINT State)
{
    LVITEMA Item = { LVIF_STATE };

    Item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    Item.state = State;
    SendMessageA(List, LVM_SETITEMSTATE, Index, (LPARAM)&Item);
}

static LPARAM OverItem(HWND List, int Index)
{
    RECT Label = { LVIR_LABEL };

    SendMessageA(List, LVM_GETITEMRECT, Index, (LPARAM)&Label);
    return MAKELPARAM((Label.left + Label.right) / 2, (Label.top + Label.bottom) / 2);
}

static void Hover_(int Line, HWND List, HWND Focus, LPARAM Point, int ExpectDlgCode, int ExpectHover, int ExpectSelected, HWND ExpectFocus)
{
    LRESULT Result;
    int Selected;

    SetFocus(Focus);
    DlgCodeAsked = HoverSeen = HoverBeforeDlgCode = 0;
    Result = SendMessageA(List, WM_MOUSEHOVER, 0, Point);
    Selected = (int)SendMessageA(List, LVM_GETSELECTEDCOUNT, 0, 0);
    ok_(__FILE__, Line)(Result == 0, "WM_MOUSEHOVER returned %Id\n", (ptrdiff_t)Result);
    ok_(__FILE__, Line)(DlgCodeAsked == ExpectDlgCode, "The parent was asked for its dialog code %d times, expected %d\n", DlgCodeAsked, ExpectDlgCode);
    ok_(__FILE__, Line)(HoverSeen == ExpectHover, "The parent got NM_HOVER %d times, expected %d\n", HoverSeen, ExpectHover);
    ok_(__FILE__, Line)(!ExpectDlgCode || !HoverBeforeDlgCode, "NM_HOVER came before WM_GETDLGCODE\n");
    ok_(__FILE__, Line)(Selected == ExpectSelected, "%d items are selected, expected %d\n", Selected, ExpectSelected);
    ok_(__FILE__, Line)(GetFocus() == ExpectFocus, "The focus is on %p, expected %p\n", GetFocus(), ExpectFocus);
}
#define Hover(List, Focus, Point, ExpectDlgCode, ExpectHover, ExpectSelected, ExpectFocus) \
    Hover_(__LINE__, List, Focus, Point, ExpectDlgCode, ExpectHover, ExpectSelected, ExpectFocus)

static void TestHover(BOOL Version6)
{
    static const LRESULT Codes[] = { DLGC_WANTARROWS, DLGC_WANTTAB, DLGC_WANTALLKEYS, DLGC_DEFPUSHBUTTON, DLGC_UNDEFPUSHBUTTON,
                                     DLGC_RADIOBUTTON, DLGC_WANTCHARS, DLGC_STATIC, DLGC_BUTTON };
    WNDCLASSA Class = { 0 };
    HWND List;
    LPARAM Beside = MAKELPARAM(280, 180);
    int i;

    Class.lpfnWndProc = ParentProc;
    Class.lpszClassName = "ListViewHoverParent";
    Class.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    RegisterClassA(&Class);
    Parent = CreateWindowExA(0, "ListViewHoverParent", "", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 400, 300, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!Parent)
        return;
    SetForegroundWindow(Parent);
    SetFocus(Parent);
    if (GetFocus() != Parent)
    {
        skip("The test window cannot take the focus\n");
        DestroyWindow(Parent);
        UnregisterClassA("ListViewHoverParent", NULL);
        return;
    }

    DlgCode = 0;
    BlockHover = FALSE;

    List = CreateList(0, 0);
    Hover(List, Parent, 0, 1, 1, 0, Parent);
    Hover(List, NULL, 0, 0, 1, 0, NULL);
    Hover(List, List, 0, 0, 1, 0, List);
    DestroyWindow(List);

    List = CreateList(LVS_EX_ONECLICKACTIVATE, 2);
    Hover(List, Parent, Beside, 1, 1, 0, Parent);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
    ok(SendMessageA(List, LVM_GETITEMSTATE, 0, LVIS_SELECTED | LVIS_FOCUSED) == (LVIS_SELECTED | LVIS_FOCUSED), "The item under the point is not selected and focused\n");
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, Parent);
    SetState(List, 0, 0);
    SetState(List, 1, LVIS_SELECTED | LVIS_FOCUSED);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, Parent);
    ok(SendMessageA(List, LVM_GETITEMSTATE, 0, LVIS_SELECTED) == 0, "A second hover selected the item again\n");
    Hover(List, Parent, Beside, 1, 1, 1, Parent);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, Parent);
    Hover(List, Parent, OverItem(List, 1), 1, 1, 1, Version6 ? Parent : List);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, Version6 ? Parent : List);
    SendMessageA(List, WM_MOUSEMOVE, 0, Beside);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
    ok(SendMessageA(List, LVM_GETITEMSTATE, 0, LVIS_SELECTED | LVIS_FOCUSED) == (LVIS_SELECTED | LVIS_FOCUSED), "The item under the point is not selected and focused\n");
    ok(SendMessageA(List, LVM_GETITEMSTATE, 1, LVIS_SELECTED | LVIS_FOCUSED) == 0, "The other item kept a state\n");
    SendMessageA(List, WM_MOUSEMOVE, 0, OverItem(List, 1));
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
    SendMessageA(List, WM_MOUSEMOVE, 0, OverItem(List, 0));
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, Parent);
    SendMessageA(List, WM_MOUSELEAVE, 0, 0);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
    DestroyWindow(List);

    if (!Version6)
    {
        List = CreateList(LVS_EX_ONECLICKACTIVATE, 1);
        Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
        SendMessageA(List, WM_MOUSELEAVE, 0, 0);
        Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
        DestroyWindow(List);
    }

    List = CreateList(LVS_EX_ONECLICKACTIVATE, 2);
    SetState(List, 0, LVIS_SELECTED);
    SetState(List, 1, LVIS_SELECTED | LVIS_FOCUSED);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 2, List);
    ok(SendMessageA(List, LVM_GETITEMSTATE, 0, LVIS_SELECTED | LVIS_FOCUSED) == (LVIS_SELECTED | LVIS_FOCUSED), "The item under the point is not selected and focused\n");
    ok(SendMessageA(List, LVM_GETITEMSTATE, 1, LVIS_SELECTED | LVIS_FOCUSED) == LVIS_SELECTED, "The other item did not stay selected\n");
    DestroyWindow(List);

    List = CreateList(LVS_EX_ONECLICKACTIVATE, 2);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
    SendMessageA(List, LVM_DELETEITEM, 0, 0);
    Hover(List, Parent, OverItem(List, 0), 1, 1, 0, Parent);
    DestroyWindow(List);

    List = CreateList(LVS_EX_ONECLICKACTIVATE, 1);
    Hover(List, NULL, OverItem(List, 0), 0, 1, 1, List);
    DestroyWindow(List);

    List = CreateList(LVS_EX_ONECLICKACTIVATE, 1);
    Hover(List, List, OverItem(List, 0), 0, 1, 1, List);
    DestroyWindow(List);

    List = CreateList(LVS_EX_ONECLICKACTIVATE, 1);
    BlockHover = TRUE;
    Hover(List, Parent, OverItem(List, 0), 1, 1, 0, Parent);
    BlockHover = FALSE;
    DlgCode = DLGC_HASSETSEL;
    Hover(List, Parent, OverItem(List, 0), 1, 0, 0, Parent);
    DlgCode = DLGC_HASSETSEL | DLGC_WANTALLKEYS;
    Hover(List, Parent, OverItem(List, 0), 1, 0, 0, Parent);
    DlgCode = 0;
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
    DestroyWindow(List);

    DlgCode = 0;
    List = CreateList(LVS_EX_ONECLICKACTIVATE, 1);
    SetCapture(Parent);
    Hover(List, Parent, OverItem(List, 0), 0, 0, 0, Parent);
    ReleaseCapture();
    Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
    DestroyWindow(List);

    List = CreateList(LVS_EX_ONECLICKACTIVATE, 1);
    OldListProc = (WNDPROC)SetWindowLongPtrA(List, GWLP_WNDPROC, (LONG_PTR)ListProc);
    ListDlgCodeAsked = 0;
    Hover(List, List, Beside, 0, 1, 0, List);
    ok(ListDlgCodeAsked == 1, "The focused list was asked for its dialog code %d times\n", ListDlgCodeAsked);
    DestroyWindow(List);

    List = CreateWindowExA(0, WC_LISTVIEWA, "", WS_CHILD | WS_VISIBLE | LVS_REPORT, 0, 0, 300, 200, Parent, (HMENU)1, NULL, NULL);
    {
        LVCOLUMNA Column = { LVCF_WIDTH };
        LVITEMA Item = { LVIF_TEXT };
        LVHITTESTINFO Hit = { { 0 } };
        RECT Label = { LVIR_LABEL };
        char Text[] = "item";

        Column.cx = 200;
        SendMessageA(List, LVM_INSERTCOLUMNA, 0, (LPARAM)&Column);
        SendMessageA(List, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_ONECLICKACTIVATE | LVS_EX_CHECKBOXES, LVS_EX_ONECLICKACTIVATE | LVS_EX_CHECKBOXES);
        Item.pszText = Text;
        SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item);
        UpdateWindow(Parent);
        SendMessageA(List, LVM_GETITEMRECT, 0, (LPARAM)&Label);
        Hit.pt.y = (Label.top + Label.bottom) / 2;
        for (Hit.pt.x = 0; Hit.pt.x < Label.left; Hit.pt.x++)
        {
            if (SendMessageA(List, LVM_HITTEST, 0, (LPARAM)&Hit) == 0 && Hit.flags == LVHT_ONITEMSTATEICON)
                break;
        }
        ok(Hit.pt.x < Label.left, "No point of the state image found\n");
        Hover(List, Parent, MAKELPARAM(Hit.pt.x, Hit.pt.y), 1, 1, 0, Parent);
        Hover(List, Parent, MAKELPARAM((Label.left + Label.right) / 2, Hit.pt.y), 1, 1, 0, Parent);
    }
    DestroyWindow(List);

    for (i = 0; i < ARRAYSIZE(Codes); i++)
    {
        winetest_push_context("dialog code 0x%Ix", (size_t)Codes[i]);
        DlgCode = Codes[i];
        List = CreateList(LVS_EX_ONECLICKACTIVATE, 1);
        Hover(List, Parent, OverItem(List, 0), 1, 1, 1, List);
        DestroyWindow(List);
        winetest_pop_context();
    }

    DestroyWindow(Parent);
    UnregisterClassA("ListViewHoverParent", NULL);
}

START_TEST(ListViewHover)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestHover(TRUE);
    winetest_pop_context();

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx == INVALID_HANDLE_VALUE || !ActivateActCtx(ActCtx, &Cookie))
    {
        skip("comctl32v5.manifest is not next to the test\n");
        return;
    }

    winetest_push_context("version 5");
    TestHover(FALSE);
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
