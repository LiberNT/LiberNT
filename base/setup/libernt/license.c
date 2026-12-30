/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot components: the license terms a package asks the user to accept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "libernt.h"

#include <richedit.h>

#include "oobe.h"
#include "resource.h"

#define NDEBUG
#include <debug.h>

/* A package keeps its terms in one folder per language, named after the decimal language identifier. */
BOOL
FindLicenseTerms(
    _In_ PCWSTR Folder,
    _In_ PCWSTR File,
    _In_ LANGID LangId,
    _Out_writes_(cchPath) PWSTR Path,
    _In_ SIZE_T cchPath)
{
    const LANGID Languages[] =
    {
        LangId,
        MAKELANGID(PRIMARYLANGID(LangId), SUBLANG_DEFAULT),
        MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
    };
    ULONG Index;
    DWORD Attributes;

    ASSERT(Folder[0] != UNICODE_NULL);
    ASSERT(File[0] != UNICODE_NULL);

    for (Index = 0; Index < ARRAYSIZE(Languages); Index++)
    {
        if (FAILED(StringCchPrintfW(Path, cchPath, L"%s\\%u\\%s", Folder, Languages[Index], File)))
            break;
        Attributes = GetFileAttributesW(Path);
        if (Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
            return TRUE;
    }
    Path[0] = UNICODE_NULL;
    return FALSE;
}

static DWORD CALLBACK
ReadTerms(
    _In_ DWORD_PTR Cookie,
    _Out_writes_bytes_(Size) LPBYTE Buffer,
    _In_ LONG Size,
    _Out_ LONG* Read)
{
    DWORD Bytes = 0;

    if (!ReadFile((HANDLE)Cookie, Buffer, (DWORD)Size, &Bytes, NULL))
        return GetLastError();
    *Read = (LONG)Bytes;
    return ERROR_SUCCESS;
}

static BOOL
LoadTerms(
    _In_ HWND hwndText,
    _In_ PCWSTR Path)
{
    EDITSTREAM Stream = { 0 };
    HANDLE hFile;

    hFile = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;
    Stream.dwCookie = (DWORD_PTR)hFile;
    Stream.pfnCallback = ReadTerms;
    SendMessageW(hwndText, EM_STREAMIN, SF_RTF, (LPARAM)&Stream);
    CloseHandle(hFile);
    return Stream.dwError == ERROR_SUCCESS && GetWindowTextLengthW(hwndText) > 0;
}

static INT_PTR
CALLBACK
LicenseDlgProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    switch (uMsg)
    {
        case WM_INITDIALOG:
        {
            POOBE_LICENSE License = (POOBE_LICENSE)lParam;
            WCHAR Path[MAX_PATH], Text[768];

            if (!FindLicenseTerms(License->Folder, License->File, GetThreadUILanguage(), Path, ARRAYSIZE(Path)) ||
                !LoadTerms(GetDlgItem(hwndDlg, IDC_LICENSE_TERMS), Path))
            {
                DPRINT1("The license terms of %S cannot be shown\n", License->Name);
                EndDialog(hwndDlg, IDCANCEL);
                return TRUE;
            }
            SetResText(hwndDlg, IDS_LICENSE_CAPTION);
            LoadPrintfW(Text, ARRAYSIZE(Text), License->IntroText, License->Name);
            SetDlgItemTextW(hwndDlg, IDC_LICENSE_INTRO, Text);
            SetResText(GetDlgItem(hwndDlg, IDC_LICENSE_CONFIRM), License->ConfirmText);
            SetResText(GetDlgItem(hwndDlg, IDOK), IDS_LICENSE_ACCEPT);
            SetResText(GetDlgItem(hwndDlg, IDCANCEL), IDS_LICENSE_DECLINE);
            EnableWindow(GetDlgItem(hwndDlg, IDOK), FALSE);
            SetupApplyDialogFont(hwndDlg);
            SetFocus(GetDlgItem(hwndDlg, IDC_LICENSE_TERMS));
            return FALSE;
        }

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case IDC_LICENSE_CONFIRM:
                    EnableWindow(GetDlgItem(hwndDlg, IDOK),
                                 IsDlgButtonChecked(hwndDlg, IDC_LICENSE_CONFIRM) == BST_CHECKED);
                    return TRUE;

                case IDOK:
                    if (IsDlgButtonChecked(hwndDlg, IDC_LICENSE_CONFIRM) == BST_CHECKED)
                        EndDialog(hwndDlg, IDOK);
                    return TRUE;

                case IDCANCEL:
                    EndDialog(hwndDlg, IDCANCEL);
                    return TRUE;
            }
            break;
    }

    return FALSE;
}

/* Terms that cannot be shown are not accepted. */
VOID
AskLicense(
    _In_ HWND hwndOwner,
    _Inout_ POOBE_LICENSE License)
{
    HMODULE hRichEdit = LoadLibraryExW(L"msftedit.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);

    License->Accepted = FALSE;
    if (!hRichEdit)
    {
        DPRINT1("msftedit.dll cannot be loaded, error %lu\n", GetLastError());
        return;
    }
    License->Accepted = DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_LICENSE), hwndOwner,
                                        LicenseDlgProc, (LPARAM)License) == IDOK;
    FreeLibrary(hRichEdit);
}

static BOOL
GetTermsFolder(
    _Out_writes_(cchPath) PWSTR Path,
    _In_ DWORD cchPath)
{
    DWORD Length = GetModuleFileNameW(NULL, Path, cchPath);
    PWSTR Name;

    if (Length == 0 || Length >= cchPath || !(Name = wcsrchr(Path, L'\\')))
        return FALSE;
    *Name = UNICODE_NULL;
    return SUCCEEDED(StringCchCatW(Path, cchPath, L"\\terms"));
}

static BOOL
NeedsTerms(
    _In_ const OOBE_APP* App,
    _In_ PCWSTR Terms)
{
    return App->Selected && App->Terms[0] && !App->TermsAccepted && _wcsicmp(App->Terms, Terms) == 0;
}

BOOL
AskOobeAppTerms(
    _In_ HWND hwndOwner,
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count)
{
    WCHAR Folder[MAX_PATH], Names[512];
    OOBE_LICENSE License = { Names, Folder, NULL, IDS_TERMS_INTRO, IDS_TERMS_CONFIRM, FALSE };
    BOOL HaveFolder = GetTermsFolder(Folder, ARRAYSIZE(Folder));
    BOOL AllAccepted = TRUE;
    ULONG Index, Other;

    for (Index = 0; Index < Count; Index++)
    {
        if (!NeedsTerms(&Apps[Index], Apps[Index].Terms))
            continue;

        Names[0] = UNICODE_NULL;
        for (Other = Index; Other < Count; Other++)
        {
            if (!NeedsTerms(&Apps[Other], Apps[Index].Terms))
                continue;
            if (Names[0])
                StringCchCatW(Names, ARRAYSIZE(Names), L", ");
            StringCchCatW(Names, ARRAYSIZE(Names), Apps[Other].Name);
        }

        License.File = Apps[Index].Terms;
        License.Accepted = FALSE;
        if (HaveFolder)
            AskLicense(hwndOwner, &License);
        DPRINT1("The terms %S were %s\n", License.File, License.Accepted ? "accepted" : "not accepted");

        for (Other = Index; Other < Count; Other++)
        {
            if (!NeedsTerms(&Apps[Other], Apps[Index].Terms))
                continue;
            Apps[Other].TermsAccepted = License.Accepted;
            Apps[Other].Selected = License.Accepted;
        }
        AllAccepted = AllAccepted && License.Accepted;
        ASSERT(!NeedsTerms(&Apps[Index], Apps[Index].Terms));
    }
    return AllAccepted;
}
