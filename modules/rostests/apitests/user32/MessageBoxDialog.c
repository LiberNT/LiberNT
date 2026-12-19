/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test modal dialogs: when DialogBox shows them, and the class, controls, owner, activation and result of a message box
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND Owner;
static BOOL Checked;
static UINT ActivateCount;
static BOOL Shown;
static WNDPROC OldDialogProc;

static void CheckControl(HWND Dialog, int Id, const WCHAR *Class, const WCHAR *Text)
{
    WCHAR Buffer[64] = { 0 };
    HWND Control = GetDlgItem(Dialog, Id);

    ok(Control != NULL, "control %d missing\n", Id);
    if (!Control)
        return;
    GetClassNameW(Control, Buffer, RTL_NUMBER_OF(Buffer));
    ok(!_wcsicmp(Buffer, Class), "control %d class '%ls', expected '%ls'\n", Id, Buffer, Class);
    GetWindowTextW(Control, Buffer, RTL_NUMBER_OF(Buffer));
    ok(!wcscmp(Buffer, Text), "control %d text '%ls', expected '%ls'\n", Id, Buffer, Text);
    ok(IsWindowVisible(Control), "control %d is hidden\n", Id);
    ok(GetParent(Control) == Dialog, "control %d parent %p\n", Id, GetParent(Control));
}

static void CheckDialog(HWND Dialog)
{
    WCHAR Buffer[64] = { 0 };
    RECT Rect;

    GetClassNameW(Dialog, Buffer, RTL_NUMBER_OF(Buffer));
    ok(!wcscmp(Buffer, L"#32770"), "class '%ls'\n", Buffer);
    GetWindowTextW(Dialog, Buffer, RTL_NUMBER_OF(Buffer));
    ok(!wcscmp(Buffer, L"Caption"), "caption '%ls'\n", Buffer);
    ok(IsWindowVisible(Dialog), "the dialog is hidden\n");
    ok(GetWindow(Dialog, GW_OWNER) == Owner, "owner %p, expected %p\n", GetWindow(Dialog, GW_OWNER), Owner);
    ok(GetParent(Dialog) == Owner, "parent %p, expected %p\n", GetParent(Dialog), Owner);
    ok(!IsWindowEnabled(Owner), "the owner is enabled during the message box\n");
    ok(GetActiveWindow() == Dialog, "active %p, expected %p\n", GetActiveWindow(), Dialog);
    ok(GetForegroundWindow() == Dialog, "foreground %p, expected %p\n", GetForegroundWindow(), Dialog);
    ok(GetFocus() == GetDlgItem(Dialog, IDOK), "focus %p, expected the OK button %p\n", GetFocus(), GetDlgItem(Dialog, IDOK));
    ok((GetWindowLongW(Dialog, GWL_STYLE) & (WS_POPUP | WS_CAPTION | WS_SYSMENU)) == (WS_POPUP | WS_CAPTION | WS_SYSMENU),
       "style %#lx\n", GetWindowLongW(Dialog, GWL_STYLE));
    ok(GetWindowRect(Dialog, &Rect) && Rect.right > Rect.left && Rect.bottom > Rect.top, "rect %ld,%ld-%ld,%ld\n",
       Rect.left, Rect.top, Rect.right, Rect.bottom);
    CheckControl(Dialog, IDOK, L"Button", L"OK");
    CheckControl(Dialog, IDCANCEL, L"Button", L"Cancel");
    CheckControl(Dialog, 0xffff, L"Static", L"Text");
    ok(GetDlgItem(Dialog, IDYES) == NULL, "unexpected Yes button\n");
}

static void CheckBeforeShow(HWND Dialog)
{
    WCHAR Buffer[64] = { 0 };

    GetClassNameW(Dialog, Buffer, RTL_NUMBER_OF(Buffer));
    ok(!wcscmp(Buffer, L"#32770"), "class '%ls'\n", Buffer);
    ok(!IsWindowVisible(Dialog), "the dialog is visible when the owner is deactivated\n");
    ok(!IsWindowEnabled(Owner), "the owner is enabled when it is deactivated\n");
    ok(GetActiveWindow() == Dialog, "active %p, expected %p\n", GetActiveWindow(), Dialog);
    ok(GetFocus() == GetDlgItem(Dialog, IDOK), "focus %p, expected the OK button %p\n", GetFocus(), GetDlgItem(Dialog, IDOK));
}

static LRESULT CALLBACK DialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_SHOWWINDOW && WParam && !Shown)
    {
        Shown = TRUE;
        PostMessageW(Owner, WM_APP + 1, 0, (LPARAM)Window);
    }
    return CallWindowProcW(OldDialogProc, Window, Message, WParam, LParam);
}

static LRESULT CALLBACK OwnerProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ACTIVATE && LOWORD(WParam) == WA_INACTIVE && LParam != 0)
    {
        ActivateCount++;
        if (ActivateCount == 1)
            PostMessageW(Window, WM_APP, 0, LParam);
        return 0;
    }
    if (Message == WM_APP)
    {
        HWND Dialog = (HWND)LParam;

        CheckBeforeShow(Dialog);
        if (IsWindowVisible(Dialog))
            PostMessageW(Window, WM_APP + 1, 0, LParam);
        else
            OldDialogProc = (WNDPROC)SetWindowLongPtrW(Dialog, GWLP_WNDPROC, (LONG_PTR)DialogProc);
        return 0;
    }
    if (Message == WM_APP + 1 && !Checked)
    {
        Checked = TRUE;
        CheckDialog((HWND)LParam);
        PostMessageW((HWND)LParam, WM_COMMAND, IDCANCEL, 0);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL ModalVisibleAtInit;
static BOOL ModalVisibleAtPost;
static BOOL ModalShowBeforePost;
static BOOL ModalPosted;

static INT_PTR CALLBACK ModalProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
    case WM_INITDIALOG:
        ModalVisibleAtInit = IsWindowVisible(Dialog);
        PostMessageW(Dialog, WM_APP, 0, 0);
        return TRUE;
    case WM_SHOWWINDOW:
        if (WParam && !ModalPosted)
            ModalShowBeforePost = TRUE;
        return FALSE;
    case WM_APP:
        ModalPosted = TRUE;
        ModalVisibleAtPost = IsWindowVisible(Dialog);
        EndDialog(Dialog, 42);
        return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK ModelessProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    return Message == WM_INITDIALOG;
}

static void Test_ModalShow(void)
{
    DLGTEMPLATE *Template;
    WORD Buffer[64] = { 0 };
    HWND Modeless;
    INT_PTR Result;

    Template = (DLGTEMPLATE *)Buffer;
    Template->style = WS_POPUP | WS_VISIBLE | WS_CAPTION | WS_SYSMENU;
    Template->cx = 100;
    Template->cy = 50;

    Result = DialogBoxIndirectParamW(GetModuleHandleW(NULL), Template, NULL, ModalProc, 0);
    ok(Result == 42, "DialogBoxIndirectParam returned %Id, error %lu\n", Result, GetLastError());
    ok(!ModalVisibleAtInit, "the modal dialog is visible in WM_INITDIALOG\n");
    ok(ModalPosted, "the message posted in WM_INITDIALOG was not dispatched\n");
    ok(ModalVisibleAtPost, "the modal dialog with WS_VISIBLE is hidden when the modal loop dispatches its first message\n");
    ok(ModalShowBeforePost, "the modal dialog with WS_VISIBLE got no WM_SHOWWINDOW before its first posted message\n");

    Modeless = CreateDialogIndirectParamW(GetModuleHandleW(NULL), Template, NULL, ModelessProc, 0);
    ok(Modeless != NULL, "CreateDialogIndirectParam failed, error %lu\n", GetLastError());
    ok(IsWindowVisible(Modeless), "the modeless dialog with WS_VISIBLE is hidden\n");
    DestroyWindow(Modeless);
}

START_TEST(MessageBoxDialog)
{
    WNDCLASSW Class = { 0 };
    HWND Before;
    int Result;

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MessageBoxDialogOwner";
    RegisterClassW(&Class);
    Owner = CreateWindowExW(0, Class.lpszClassName, L"Owner", WS_OVERLAPPEDWINDOW, 100, 100, 300, 200,
                            NULL, NULL, Class.hInstance, NULL);
    ok(Owner != NULL, "CreateWindowEx failed, error %lu\n", GetLastError());
    if (!Owner)
        return;
    ShowWindow(Owner, SW_SHOW);
    ok(GetForegroundWindow() == Owner, "the owner is not foreground: %p\n", GetForegroundWindow());
    Before = GetActiveWindow();

    SetLastError(0xdeadbeef);
    Result = MessageBoxW(Owner, L"Text", L"Caption", MB_OKCANCEL);
    ok(Result == IDCANCEL, "MessageBox returned %d, error %lu\n", Result, GetLastError());
    ok(Checked, "the message box was not shown\n");
    ok(Shown, "the dialog got no WM_SHOWWINDOW\n");
    ok(ActivateCount == 1, "deactivation count %u\n", ActivateCount);
    ok(IsWindowEnabled(Owner), "the owner stays disabled after the message box\n");
    ok(GetActiveWindow() == Before, "active after %p, expected %p\n", GetActiveWindow(), Before);
    ok(GetForegroundWindow() == Owner, "foreground after %p\n", GetForegroundWindow());
    DestroyWindow(Owner);

    Test_ModalShow();
}
