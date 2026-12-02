/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the focus and accelerator cue state a window starts with
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define HIDDEN (UISF_HIDEFOCUS | UISF_HIDEACCEL)

static LRESULT InitDialogState = -1;

static INT_PTR CALLBACK DialogProc(HWND Dlg, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_INITDIALOG)
        InitDialogState = SendMessageW(Dlg, WM_QUERYUISTATE, 0, 0);
    return FALSE;
}

static void CheckState_(int Line, HWND Wnd, LRESULT Expected)
{
    LRESULT State = SendMessageW(Wnd, WM_QUERYUISTATE, 0, 0);

    ok_(__FILE__, Line)(State == Expected, "State is %#lx, expected %#lx\n", (long)State, (long)Expected);
}
#define CheckState(Wnd, Expected) CheckState_(__LINE__, Wnd, Expected)

START_TEST(UiStateDefault)
{
    struct
    {
        DLGTEMPLATE Template;
        WORD Menu, Class, Title;
    } Dialog = { { WS_POPUP | WS_CAPTION | DS_MODALFRAME, 0, 0, 10, 10, 100, 50 } };
    HWND Top, Child, Grandchild, Popup, Owned, Message, Dlg, Late;

    Top = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW, 10, 10, 200, 100, NULL, NULL, NULL, NULL);
    ok(Top != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Top)
        return;
    CheckState(Top, 0);
    Child = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 0, 0, 50, 20, Top, NULL, NULL, NULL);
    CheckState(Child, 0);
    Grandchild = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 0, 0, 20, 10, Child, NULL, NULL, NULL);
    CheckState(Grandchild, 0);
    Popup = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 10, 10, 200, 100, NULL, NULL, NULL, NULL);
    CheckState(Popup, 0);
    Owned = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 10, 10, 200, 100, Top, NULL, NULL, NULL);
    CheckState(Owned, 0);
    Message = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    CheckState(Message, 0);

    Dlg = CreateDialogIndirectParamW(GetModuleHandleW(NULL), &Dialog.Template, NULL, DialogProc, 0);
    ok(Dlg != NULL, "CreateDialogIndirectParamW failed, error %lu\n", GetLastError());
    ok(InitDialogState == 0, "State in WM_INITDIALOG is %#lx\n", (long)InitDialogState);

    SendMessageW(Top, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, HIDDEN), 0);
    CheckState(Top, HIDDEN);
    CheckState(Child, HIDDEN);
    CheckState(Grandchild, HIDDEN);
    CheckState(Popup, 0);
    Late = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 0, 0, 50, 20, Top, NULL, NULL, NULL);
    CheckState(Late, HIDDEN);
    SendMessageW(Top, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, HIDDEN), 0);
    CheckState(Top, 0);
    CheckState(Child, 0);
    CheckState(Late, 0);

    if (Dlg)
        DestroyWindow(Dlg);
    DestroyWindow(Message);
    DestroyWindow(Owned);
    DestroyWindow(Popup);
    DestroyWindow(Top);
}
