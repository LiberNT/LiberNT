/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CredUIPromptForWindowsCredentialsW hands out what the user typed in the buffer of the asked kind
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windows.h>
#include <apitest.h>
#include <wincred.h>
#include <credui_resources.h>

typedef VOID (*IDLE)(HWND Dialog);

static IDLE OnIdle;
static ULONG Step;
static HWND Owner;
static PCWSTR TypedUser;

static LRESULT CALLBACK OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ENTERIDLE && wParam == MSGF_DIALOGBOX && OnIdle != NULL)
        OnIdle((HWND)lParam);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL StillOpen(HWND Dialog)
{
    if (Step++ == 0)
        return FALSE;
    ok(FALSE, "The window is still open\n");
    SendMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    return TRUE;
}

static VOID CheckText(HWND Dialog, int Id, PCWSTR Expected)
{
    WCHAR Text[512] = L"";

    GetDlgItemTextW(Dialog, Id, Text, ARRAYSIZE(Text));
    ok(!wcscmp(Text, Expected), "Control %d reads \"%ls\", expected \"%ls\"\n", Id, Text, Expected);
}

static VOID Type(HWND Dialog)
{
    if (StillOpen(Dialog))
        return;
    CheckText(Dialog, IDC_HEADING, L"The caption");
    CheckText(Dialog, IDC_MESSAGE, L"The message");
    CheckText(Dialog, IDC_USERNAME, L"");
    SetDlgItemTextW(Dialog, IDC_USERNAME, TypedUser);
    SetDlgItemTextW(Dialog, IDC_PASSWORD, L"Secret1");
    SendDlgItemMessageW(Dialog, IDOK, BM_CLICK, 0, 0);
}

static VOID TypePassword(HWND Dialog)
{
    if (StillOpen(Dialog))
        return;
    CheckText(Dialog, IDC_USERNAME, L"bob");
    ok(GetFocus() == GetDlgItem(Dialog, IDC_PASSWORD), "The focus is not on the password\n");
    SetDlgItemTextW(Dialog, IDC_PASSWORD, L"Secret1");
    SendDlgItemMessageW(Dialog, IDOK, BM_CLICK, 0, 0);
}

static VOID Cancel(HWND Dialog)
{
    if (!StillOpen(Dialog))
        SendMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
}

static VOID Prompt(CREDUI_INFOW *Info, PVOID In, ULONG InSize, BOOL Save, DWORD Flags, DWORD Error, PCWSTR User)
{
    WCHAR GotUser[600] = L"-", GotDomain[300] = L"-", GotPassword[300] = L"-";
    DWORD UserChars = 600, DomainChars = 300, PasswordChars = 300, Result;
    ULONG Package = 0, OutSize = 0x22;
    PVOID Out = (PVOID)0x11;
    BOOL SaveBefore = Save;

    Step = 0;
    Result = CredUIPromptForWindowsCredentialsW(Info, 0, &Package, In, InSize, &Out, &OutSize, &Save, Flags);
    ok_long(Result, Error);
    ok_int(Save, SaveBefore);
    if (Error != NO_ERROR || Result != NO_ERROR)
    {
        ok(Out == NULL, "The buffer is %p\n", Out);
        ok_long(OutSize, 0);
        ok_long(Package, 0);
        return;
    }
    ok(Out != NULL && Out != (PVOID)0x11, "The buffer is %p\n", Out);
    ok_long(Package, Flags & CREDUIWIN_GENERIC ? 255 : 0);
    ok(CredUnPackAuthenticationBufferW(0, Out, OutSize, GotUser, &UserChars, GotDomain, &DomainChars, GotPassword,
                                       &PasswordChars), "Unpacking failed with %lu\n", GetLastError());
    ok_wstr(GotUser, User);
    ok(!wcscmp(GotPassword, L"Secret1") == !!(Flags & CREDUIWIN_GENERIC), "The password reads \"%ls\"\n", GotPassword);
    UserChars = 600;
    DomainChars = PasswordChars = 300;
    ok(CredUnPackAuthenticationBufferW(CRED_PACK_PROTECTED_CREDENTIALS, Out, OutSize, GotUser, &UserChars, GotDomain,
                                       &DomainChars, GotPassword, &PasswordChars), "Unpacking failed with %lu\n",
       GetLastError());
    ok_wstr(GotUser, User);
    ok_wstr(GotPassword, L"Secret1");
    CoTaskMemFree(Out);
}

START_TEST(PromptWindows)
{
    CREDUI_INFOW Info = { sizeof(Info), NULL, L"The message", L"The caption", NULL };
    WCHAR Expected[MAX_COMPUTERNAME_LENGTH + 32];
    DWORD Size = MAX_COMPUTERNAME_LENGTH + 1;
    WNDCLASSW Class = { 0 };
    BYTE Buffer[600];

    Info.cbSize = 5;
    Prompt(&Info, NULL, 0, FALSE, CREDUIWIN_GENERIC, ERROR_GEN_FAILURE, NULL);
    Info.cbSize = sizeof(Info);
    Prompt(&Info, NULL, 0, FALSE, CREDUIWIN_GENERIC | CREDUIWIN_ENUMERATE_ADMINS, ERROR_INVALID_PARAMETER, NULL);
    Prompt(&Info, NULL, 0, TRUE, CREDUIWIN_GENERIC | 0x800, ERROR_INVALID_PARAMETER, NULL);
    if (!is_reactos())
    {
        skip("The dialog of Windows runs in another process\n");
        return;
    }

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PromptWindowsOwner";
    RegisterClassW(&Class);
    Owner = CreateWindowW(Class.lpszClassName, L"owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 500, 400, NULL, NULL,
                          Class.hInstance, NULL);
    ok(Owner != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (Owner == NULL)
        return;
    Info.hwndParent = Owner;

    OnIdle = Type;
    TypedUser = L"alice";
    Prompt(&Info, NULL, 0, FALSE, CREDUIWIN_GENERIC, NO_ERROR, L"alice");
    ok(GetComputerNameW(Expected, &Size), "GetComputerNameW failed with %lu\n", GetLastError());
    wcscat(Expected, L"\\alice");
    Prompt(&Info, NULL, 0, FALSE, 0, NO_ERROR, Expected);
    TypedUser = L"SRV\\alice";
    Prompt(&Info, NULL, 0, TRUE, CREDUIWIN_CHECKBOX, NO_ERROR, L"SRV\\alice");

    OnIdle = TypePassword;
    Size = sizeof(Buffer);
    ok(CredPackAuthenticationBufferW(0, L"bob", L"", Buffer, &Size), "Packing failed with %lu\n", GetLastError());
    Prompt(&Info, Buffer, Size, FALSE, CREDUIWIN_GENERIC, NO_ERROR, L"bob");

    OnIdle = Cancel;
    Prompt(&Info, NULL, 0, TRUE, CREDUIWIN_GENERIC | CREDUIWIN_CHECKBOX, ERROR_CANCELLED, NULL);
    OnIdle = NULL;
    DestroyWindow(Owner);
}
