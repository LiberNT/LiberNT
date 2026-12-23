/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for what an edit control sends while it is created and when its font is set
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <imm.h>

#define MAX_LOG 16

static WNDPROC OldParentProc, OldOtherProc, OldEditProc;
static UINT Log[MAX_LOG];
static int LogCount;
static int OtherImeNotifies, EditFontNotifies;

static LRESULT CALLBACK ParentProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (LogCount < MAX_LOG)
    {
        if (Msg == WM_COMMAND)
            Log[LogCount++] = MAKELONG(WM_COMMAND, HIWORD(wParam));
        else if (Msg == WM_PARENTNOTIFY)
            Log[LogCount++] = MAKELONG(WM_PARENTNOTIFY, LOWORD(wParam));
    }
    return CallWindowProcA(OldParentProc, Wnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK OtherProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_IME_NOTIFY)
        OtherImeNotifies++;
    return CallWindowProcA(OldOtherProc, Wnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK EditProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_IME_NOTIFY && wParam == IMN_SETCOMPOSITIONFONT)
        EditFontNotifies++;
    return CallWindowProcA(OldEditProc, Wnd, Msg, wParam, lParam);
}

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageA(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&Msg);
}

static void TestEdit(const char *Title, DWORD Style, BOOL ExpectText)
{
    HWND Parent, Other, Edit;

    winetest_push_context("title \"%s\" style %08lx", Title, Style);
    Parent = CreateWindowExA(WS_EX_TOPMOST, "static", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 300, 260, NULL, NULL, NULL, NULL);
    Other = CreateWindowExA(0, "button", "other", WS_CHILD | WS_VISIBLE, 0, 200, 60, 20, Parent, NULL, NULL, NULL);
    SetFocus(Other);
    Pump();
    OldParentProc = (WNDPROC)SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)ParentProc);
    OldOtherProc = (WNDPROC)SetWindowLongPtrA(Other, GWLP_WNDPROC, (LONG_PTR)OtherProc);
    LogCount = OtherImeNotifies = EditFontNotifies = 0;

    Edit = CreateWindowExA(0, "edit", Title, WS_CHILD | WS_BORDER | Style, 0, 0, 100, 22, Parent, NULL, NULL, NULL);
    ok(Edit != NULL, "CreateWindowExA failed, error %lu\n", GetLastError());
    if (ExpectText)
    {
        ok(LogCount == 3, "%d messages to the parent\n", LogCount);
        if (LogCount == 3)
        {
            ok(Log[0] == MAKELONG(WM_COMMAND, EN_UPDATE), "First message %08x\n", Log[0]);
            ok(Log[1] == MAKELONG(WM_COMMAND, EN_CHANGE), "Second message %08x\n", Log[1]);
            ok(Log[2] == MAKELONG(WM_PARENTNOTIFY, WM_CREATE), "Third message %08x\n", Log[2]);
        }
    }
    else
    {
        ok(LogCount == 1 && Log[0] == MAKELONG(WM_PARENTNOTIFY, WM_CREATE), "%d messages to the parent, first %08x\n", LogCount, Log[0]);
    }
    ok(OtherImeNotifies == 0, "%d WM_IME_NOTIFY to the focus window while the control is created\n", OtherImeNotifies);

    OldEditProc = (WNDPROC)SetWindowLongPtrA(Edit, GWLP_WNDPROC, (LONG_PTR)EditProc);
    SendMessageA(Edit, WM_SETFONT, (WPARAM)GetStockObject(ANSI_VAR_FONT), FALSE);
    ok(OtherImeNotifies == 0, "%d WM_IME_NOTIFY to the focus window for a font set without the focus\n", OtherImeNotifies);
    ok(EditFontNotifies == 0, "%d font notifications to the control without the focus\n", EditFontNotifies);

    if (ImmGetDefaultIMEWnd(Edit))
    {
        SetFocus(Edit);
        ok(EditFontNotifies >= 1, "No font notification to the control that took the focus\n");
        EditFontNotifies = 0;
        SendMessageA(Edit, WM_SETFONT, (WPARAM)GetStockObject(SYSTEM_FONT), FALSE);
        ok(EditFontNotifies == 1, "%d font notifications for a font set with the focus\n", EditFontNotifies);
        ok(OtherImeNotifies == 0, "%d WM_IME_NOTIFY to the window that had the focus before\n", OtherImeNotifies);
    }
    else
    {
        skip("No default IME window\n");
    }

    SetWindowLongPtrA(Parent, GWLP_WNDPROC, (LONG_PTR)OldParentProc);
    DestroyWindow(Parent);
    Pump();
    winetest_pop_context();
}

static void TestAll(void)
{
    TestEdit("", ES_AUTOHSCROLL, FALSE);
    TestEdit("abc", ES_AUTOHSCROLL, TRUE);
    TestEdit("abc", 0, TRUE);
    TestEdit("abc", ES_MULTILINE, FALSE);
}

START_TEST(EditCreateNotify)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    winetest_push_context("version 6");
    TestAll();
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
    TestAll();
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
