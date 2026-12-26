/*
 * PROJECT:     LiberNT Setup unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first-boot license dialog shows the terms and accepts them only after they are confirmed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include "libernt.h"
#include "oobe.h"
#include "resource.h"

static const char Terms[] = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 Tahoma;}}\\f0\\fs18 Terms of the package\\par}";
static BOOL Confirm, Answered;

VOID
SetResText(HWND hWnd, UINT uID)
{
    WCHAR Text[512];

    ok(LoadStringW(GetModuleHandleW(NULL), uID, Text, ARRAYSIZE(Text)) > 0, "String %u is missing\n", uID);
    SetWindowTextW(hWnd, Text);
}

VOID
SetupApplyDialogFont(HWND hwndDlg)
{
}

VOID
LoadPrintfW(PWSTR Text, SIZE_T cchText, UINT uID, ...)
{
    WCHAR Format[512];
    va_list Arguments;

    ok(LoadStringW(GetModuleHandleW(NULL), uID, Format, ARRAYSIZE(Format)) > 0, "String %u is missing\n", uID);
    va_start(Arguments, uID);
    StringCchVPrintfW(Text, cchText, Format, Arguments);
    va_end(Arguments);
}

static VOID
AnswerDialog(HWND hwndDlg)
{
    HWND hwndAccept = GetDlgItem(hwndDlg, IDOK);
    WCHAR Text[512];

    GetDlgItemTextW(hwndDlg, IDC_LICENSE_TERMS, Text, ARRAYSIZE(Text));
    ok(wcsstr(Text, L"Terms of the package") != NULL, "The dialog shows '%S'\n", Text);
    GetDlgItemTextW(hwndDlg, IDC_LICENSE_INTRO, Text, ARRAYSIZE(Text));
    ok(wcsstr(Text, L"Test package") != NULL, "The dialog names '%S'\n", Text);
    ok(GetWindowTextLengthW(GetDlgItem(hwndDlg, IDC_LICENSE_CONFIRM)) > 0, "The confirmation has no text\n");
    ok(!IsWindowEnabled(hwndAccept), "The terms can be accepted before they are confirmed\n");

    SendMessageW(hwndDlg, WM_COMMAND, IDOK, 0);
    ok(IsDlgButtonChecked(hwndDlg, IDC_LICENSE_CONFIRM) == BST_UNCHECKED, "The terms are confirmed beforehand\n");
    SendDlgItemMessageW(hwndDlg, IDC_LICENSE_CONFIRM, BM_CLICK, 0, 0);
    ok(IsWindowEnabled(hwndAccept), "The confirmed terms cannot be accepted\n");
    if (!Confirm)
    {
        SendDlgItemMessageW(hwndDlg, IDC_LICENSE_CONFIRM, BM_CLICK, 0, 0);
        ok(!IsWindowEnabled(hwndAccept), "The terms can be accepted after the confirmation is withdrawn\n");
    }
    SendMessageW(hwndDlg, WM_COMMAND, Confirm ? IDOK : IDCANCEL, 0);
}

static LRESULT CALLBACK
OwnerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_ENTERIDLE && wParam == MSGF_DIALOGBOX && !Answered)
    {
        Answered = TRUE;
        AnswerDialog((HWND)lParam);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static BOOL
Ask(HWND hwndOwner, PCWSTR Folder, PCWSTR File, BOOL Accept)
{
    OOBE_LICENSE License = { L"Test package", Folder, File, IDS_LICENSE_INTRO, IDS_LICENSE_CONFIRM, TRUE };

    Confirm = Accept;
    Answered = FALSE;
    AskLicense(hwndOwner, &License);
    return License.Accepted;
}

START_TEST(License)
{
    WNDCLASSW Class = { 0 };
    WCHAR Root[MAX_PATH], Folder[MAX_PATH], Path[MAX_PATH];
    HWND hwndOwner;
    HANDLE hFile;
    DWORD Written = 0;

    GetTempPathW(ARRAYSIZE(Root), Root);
    GetTempFileNameW(Root, L"lic", 0, Path);
    DeleteFileW(Path);
    StringCchCopyW(Root, ARRAYSIZE(Root), Path);
    CreateDirectoryW(Root, NULL);
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"%s\\1033", Root);
    CreateDirectoryW(Folder, NULL);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\eula.rtf", Folder);
    hFile = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    ok(WriteFile(hFile, Terms, sizeof(Terms) - 1, &Written, NULL) && Written == sizeof(Terms) - 1, "WriteFile failed\n");
    CloseHandle(hFile);

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LicenseOwner";
    RegisterClassW(&Class);
    hwndOwner = CreateWindowW(L"LicenseOwner", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 640, 480,
                              NULL, NULL, Class.hInstance, NULL);
    ok(hwndOwner != NULL, "CreateWindowW failed, error %lu\n", GetLastError());

    ok(Ask(hwndOwner, Root, L"eula.rtf", TRUE), "Confirmed terms were not accepted\n");
    ok(Answered, "The dialog was not shown\n");
    ok(!Ask(hwndOwner, Root, L"eula.rtf", FALSE), "Declined terms were accepted\n");
    ok(Answered, "The dialog was not shown\n");
    ok(!Ask(hwndOwner, Root, L"missing.rtf", TRUE), "Terms that do not exist were accepted\n");
    ok(!Answered, "A dialog without terms waited for an answer\n");

    DestroyWindow(hwndOwner);
    DeleteFileW(Path);
    RemoveDirectoryW(Folder);
    RemoveDirectoryW(Root);
}
