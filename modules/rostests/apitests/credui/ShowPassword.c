/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The "Show password" box of the credentials dialog shows and hides the typed text
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windows.h>
#include <apitest.h>
#include <wincred.h>
#include <credui_resources.h>

static HHOOK Hook;
static BOOL Checked;

static VOID CheckHidden(HWND Password, WCHAR Hidden, PCWSTR Expected)
{
    WCHAR Text[64] = L"";

    ok_int((int)SendMessageW(Password, EM_GETPASSWORDCHAR, 0, 0), Hidden);
    ok((GetWindowLongPtrW(Password, GWL_STYLE) & ES_PASSWORD) == (Hidden ? ES_PASSWORD : 0),
       "The style is %08lx\n", (ULONG)GetWindowLongPtrW(Password, GWL_STYLE));
    GetWindowTextW(Password, Text, ARRAYSIZE(Text));
    ok_wstr(Text, Expected);
}

static VOID CheckDialog(HWND Dialog)
{
    HWND Password = GetDlgItem(Dialog, IDC_PASSWORD), Show = GetDlgItem(Dialog, IDC_SHOW);
    WCHAR Hidden;

    ok(Password != NULL && Show != NULL, "The dialog has no password or no box\n");
    if (Password == NULL || Show == NULL)
        return;
    Hidden = (WCHAR)SendMessageW(Password, EM_GETPASSWORDCHAR, 0, 0);
    ok(Hidden != 0, "The password is readable when the dialog opens\n");
    SetWindowTextW(Password, L"p\x05D0ss w\\rd");
    CheckHidden(Password, Hidden, L"p\x05D0ss w\\rd");
    SendMessageW(Show, BM_CLICK, 0, 0);
    ok_int(IsDlgButtonChecked(Dialog, IDC_SHOW), BST_CHECKED);
    CheckHidden(Password, 0, L"p\x05D0ss w\\rd");
    SendMessageW(Password, EM_SETSEL, 0, -1);
    SendMessageW(Password, EM_REPLACESEL, FALSE, (LPARAM)L"typed");
    CheckHidden(Password, 0, L"typed");
    SendMessageW(Show, BM_CLICK, 0, 0);
    ok_int(IsDlgButtonChecked(Dialog, IDC_SHOW), BST_UNCHECKED);
    CheckHidden(Password, Hidden, L"typed");
}

static LRESULT CALLBACK AfterMessage(int Code, WPARAM wParam, LPARAM lParam)
{
    const CWPRETSTRUCT *Message = (const CWPRETSTRUCT *)lParam;

    if (Code == HC_ACTION && Message->message == WM_INITDIALOG && !Checked)
    {
        Checked = TRUE;
        CheckDialog(Message->hwnd);
        PostMessageW(Message->hwnd, WM_COMMAND, IDCANCEL, 0);
    }
    return CallNextHookEx(Hook, Code, wParam, lParam);
}

START_TEST(ShowPassword)
{
    WCHAR User[CREDUI_MAX_USERNAME_LENGTH + 1] = L"", Password[CREDUI_MAX_PASSWORD_LENGTH + 1] = L"";
    BOOL Save = FALSE;
    DWORD Error;

    if (!is_reactos())
    {
        skip("The dialog of Windows runs in another process\n");
        return;
    }
    Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, AfterMessage, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW failed with %lu\n", GetLastError());
    if (Hook == NULL)
        return;
    Error = CredUIPromptForCredentialsW(NULL, L"libernt-show-password", NULL, 0, User, ARRAYSIZE(User), Password,
                                        ARRAYSIZE(Password), &Save,
                                        CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX | CREDUI_FLAGS_DO_NOT_PERSIST);
    ok_long(Error, ERROR_CANCELLED);
    ok(Checked, "No dialog came up\n");
    UnhookWindowsHookEx(Hook);
}
