/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for how a list view starts and ends a label edit and paints on a focus change
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define MAX_LOG 32

static WNDPROC OldParentProc;
static char Log[MAX_LOG];
static int LogCount;
static int Begins, Ends, Changings;
static BOOL EndHasText;
static char EndText[64];

static void AddLog(char Event)
{
    if (LogCount < MAX_LOG - 1)
    {
        Log[LogCount++] = Event;
        Log[LogCount] = 0;
    }
}

static LRESULT CALLBACK ParentProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_NOTIFY)
    {
        const NMLVDISPINFOA *Info = (const NMLVDISPINFOA *)lParam;

        switch (Info->hdr.code)
        {
            case LVN_BEGINLABELEDITA:
            case LVN_BEGINLABELEDITW:
                Begins++;
                break;

            case LVN_ENDLABELEDITA:
                Ends++;
                EndHasText = Info->item.pszText != NULL;
                if (EndHasText)
                    lstrcpynA(EndText, Info->item.pszText, sizeof(EndText));
                break;

            case LVN_ITEMCHANGING:
                Changings++;
                break;

            case NM_CUSTOMDRAW:
                if (((const NMCUSTOMDRAW *)lParam)->dwDrawStage == CDDS_PREPAINT)
                    AddLog('P');
                break;

            case NM_SETFOCUS:
                AddLog('S');
                break;

            case NM_KILLFOCUS:
                AddLog('K');
                break;
        }
    }

    return CallWindowProcA(OldParentProc, Wnd, Msg, wParam, lParam);
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static HWND StartEdit(HWND List)
{
    HWND Edit;

    SetFocus(List);
    Pump();
    Begins = Ends = Changings = 0;
    EndHasText = FALSE;
    EndText[0] = 0;
    Edit = (HWND)SendMessageA(List, LVM_EDITLABELA, 0, 0);
    ok(Edit != NULL, "LVM_EDITLABELA failed\n");
    ok(Begins == 1, "%d LVN_BEGINLABELEDIT\n", Begins);
    ok(Changings == 0, "%d LVN_ITEMCHANGING for an item that was selected and focused already\n", Changings);
    ok(GetFocus() == Edit, "The edit control does not have the focus\n");
    return Edit;
}

static void CheckEnd_(int Line, const char *Step, HWND Edit, const char *ExpectedText)
{
    ok_(__FILE__, Line)(Ends == 1, "%s: %d LVN_ENDLABELEDIT\n", Step, Ends);
    ok_(__FILE__, Line)(!IsWindow(Edit), "%s: the edit control is still there\n", Step);
    if (ExpectedText)
        ok_(__FILE__, Line)(EndHasText && !lstrcmpA(EndText, ExpectedText), "%s: text %s, expected %s\n", Step, EndHasText ? EndText : "(none)", ExpectedText);
    else
        ok_(__FILE__, Line)(!EndHasText, "%s: text %s, expected none\n", Step, EndText);
    Pump();
}
#define CheckEnd(Step, Edit, Text) CheckEnd_(__LINE__, Step, Edit, Text)

static void TestList(BOOL Version6)
{
    HWND Parent, Other, List, Edit;
    LVCOLUMNA Column = { LVCF_WIDTH | LVCF_TEXT };
    LVITEMA Item = { LVIF_TEXT | LVIF_STATE };
    char ColumnText[] = "column", ItemText[] = "item", Buffer[32];

    Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 320, 260, NULL, NULL, NULL, NULL);
    Other = CreateWindowExA(0, "button", "other", WS_CHILD | WS_VISIBLE, 0, 200, 60, 20, Parent, NULL, NULL, NULL);
    OldParentProc = (WNDPROC)SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)ParentProc);
    List = CreateWindowExA(0, WC_LISTVIEWA, "", WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_EDITLABELS, 0, 0, 200, 150, Parent, NULL, NULL, NULL);
    ok(List != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (!List)
    {
        DestroyWindow(Parent);
        return;
    }

    Column.cx = 100;
    Column.pszText = ColumnText;
    SendMessageA(List, LVM_INSERTCOLUMNA, 0, (LPARAM)&Column);
    Item.pszText = ItemText;
    Item.state = Item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item);
    Pump();

    SetFocus(Other);
    Pump();
    Begins = 0;
    Edit = (HWND)SendMessageA(List, LVM_EDITLABELA, 0, 0);
    ok(Edit == NULL && Begins == 0, "An edit started while another window had the focus (%d notifications)\n", Begins);
    SetFocus(NULL);
    Edit = (HWND)SendMessageA(List, LVM_EDITLABELA, 0, 0);
    ok(Edit == NULL && Begins == 0, "An edit started while no window had the focus (%d notifications)\n", Begins);

    Edit = StartEdit(List);
    SendMessageA(Edit, WM_KEYDOWN, VK_RETURN, 0);
    ok(GetFocus() == List, "The focus did not return to the list\n");
    CheckEnd("untouched, Return", Edit, NULL);

    Edit = StartEdit(List);
    SetWindowTextA(Edit, "item");
    SendMessageA(Edit, WM_KEYDOWN, VK_RETURN, 0);
    CheckEnd("same text set, Return", Edit, "item");

    Edit = StartEdit(List);
    SetWindowTextA(Edit, "new");
    SendMessageA(Edit, WM_KEYDOWN, VK_RETURN, 0);
    CheckEnd("new text, Return", Edit, "new");
    Item.mask = LVIF_TEXT;
    Item.pszText = Buffer;
    Item.cchTextMax = sizeof(Buffer);
    Buffer[0] = 0;
    SendMessageA(List, LVM_GETITEMTEXTA, 0, (LPARAM)&Item);
    ok(!lstrcmpA(Buffer, "item"), "A text the parent did not accept was stored: %s\n", Buffer);

    Edit = StartEdit(List);
    SetWindowTextA(Edit, "new");
    SendMessageA(Edit, WM_KEYDOWN, VK_ESCAPE, 0);
    CheckEnd("new text, Escape", Edit, NULL);

    Edit = StartEdit(List);
    SetFocus(Other);
    CheckEnd("untouched, focus lost", Edit, NULL);

    Edit = StartEdit(List);
    SetWindowTextA(Edit, "new");
    SetFocus(Other);
    CheckEnd("new text, focus lost", Edit, "new");

    Edit = StartEdit(List);
    SendMessageA(List, WM_COMMAND, MAKEWPARAM(0, EN_KILLFOCUS), (LPARAM)Edit);
    CheckEnd("untouched, EN_KILLFOCUS", Edit, NULL);

    Edit = StartEdit(List);
    SendMessageA(List, LVM_CANCELEDITLABEL, 0, 0);
    if (Version6)
    {
        CheckEnd("untouched, LVM_CANCELEDITLABEL", Edit, NULL);

        Edit = StartEdit(List);
        SetWindowTextA(Edit, "new");
        SendMessageA(List, LVM_CANCELEDITLABEL, 0, 0);
        CheckEnd("new text, LVM_CANCELEDITLABEL", Edit, "new");
    }
    else
    {
        ok(Ends == 0 && IsWindow(Edit), "LVM_CANCELEDITLABEL ended the edit of a version 5 control (%d notifications)\n", Ends);
        SendMessageA(Edit, WM_KEYDOWN, VK_ESCAPE, 0);
        Pump();
    }

    SetFocus(List);
    Pump();
    LogCount = 0;
    Log[0] = 0;
    SetFocus(Other);
    ok(!lstrcmpA(Log, Version6 ? "K" : "PK"), "Focus lost: %s\n", Log);
    Pump();
    LogCount = 0;
    Log[0] = 0;
    SetFocus(List);
    ok(!lstrcmpA(Log, Version6 ? "S" : "PS"), "Focus gained: %s\n", Log);

    SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)OldParentProc);
    DestroyWindow(Parent);
    Pump();
}

START_TEST(ListViewLabelEdit)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestList(TRUE);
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
    TestList(FALSE);
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
