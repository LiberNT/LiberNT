/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for SHSetFolderPathA/W
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <strsafe.h>

typedef HRESULT (WINAPI *SET_FOLDER_PATH_W)(int, HANDLE, DWORD, LPCWSTR);
typedef HRESULT (WINAPI *SET_FOLDER_PATH_A)(int, HANDLE, DWORD, LPCSTR);

static const WCHAR ShellFolders[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders";

static void CheckDocuments(PCSTR What, PCWSTR Stored, PCWSTR Resolved)
{
    WCHAR Value[MAX_PATH] = L"", Path[MAX_PATH] = L"";
    DWORD Size = sizeof(Value), Type = 0;
    LONG Error;
    HRESULT hr;

    Error = RegGetValueW(HKEY_CURRENT_USER, ShellFolders, L"Personal", RRF_RT_ANY | RRF_NOEXPAND, &Type, Value, &Size);
    ok(Error == ERROR_SUCCESS && Type == REG_EXPAND_SZ && !_wcsicmp(Value, Stored), "%s: stored %ld %lu [%ls]\n", What,
       Error, Type, Value);
    hr = SHGetFolderPathW(NULL, CSIDL_PERSONAL | CSIDL_FLAG_DONT_VERIFY, NULL, SHGFP_TYPE_CURRENT, Path);
    ok(hr == S_OK && !_wcsicmp(Path, Resolved), "%s: resolved %lx [%ls]\n", What, hr, Path);
}

START_TEST(SHSetFolderPath)
{
    HMODULE Storage = LoadLibraryW(L"windows.storage.dll"), Shell32 = GetModuleHandleW(L"shell32.dll");
    SET_FOLDER_PATH_W SetW = (SET_FOLDER_PATH_W)GetProcAddress(Storage, "SHSetFolderPathW");
    SET_FOLDER_PATH_A SetA = (SET_FOLDER_PATH_A)GetProcAddress(Storage, "SHSetFolderPathA");
    SET_FOLDER_PATH_W ShellW = (SET_FOLDER_PATH_W)GetProcAddress(Shell32, MAKEINTRESOURCEA(232));
    SET_FOLDER_PATH_A ShellA = (SET_FOLDER_PATH_A)GetProcAddress(Shell32, MAKEINTRESOURCEA(231));
    WCHAR Original[MAX_PATH], Drive[8], Profile[MAX_PATH], Expected[MAX_PATH], Stored[MAX_PATH];
    DWORD Size = sizeof(Original), Type;
    static const int Refused[] = { CSIDL_WINDOWS, CSIDL_SYSTEM, 0x7f, CSIDL_DRIVES };
    ULONG i;

    ok(SetW && SetA && ShellW && ShellA, "missing exports\n");
    if (!SetW || !SetA || !ShellW || !ShellA)
        return;
    if (RegGetValueW(HKEY_CURRENT_USER, ShellFolders, L"Personal", RRF_RT_ANY | RRF_NOEXPAND, &Type, Original, &Size))
    {
        skip("no Documents folder\n");
        return;
    }
    GetEnvironmentVariableW(L"SystemDrive", Drive, ARRAYSIZE(Drive));
    GetEnvironmentVariableW(L"USERPROFILE", Profile, ARRAYSIZE(Profile));

    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s\\LiberNTDocs", Drive);
    ok(SetW(CSIDL_PERSONAL, NULL, 0, Expected) == S_OK, "set\n");
    CheckDocuments("drive path", L"%SystemDrive%\\LiberNTDocs", Expected);
    ok(GetFileAttributesW(Expected) == INVALID_FILE_ATTRIBUTES, "the folder was created\n");
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s\\Docs2", Profile);
    ok(SetW(CSIDL_PERSONAL, NULL, 0, L"%USERPROFILE%\\Docs2") == S_OK, "set with variable\n");
    CheckDocuments("variable", L"%USERPROFILE%\\Docs2", Expected);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s\\Docs3", Profile);
    ok(SetW(CSIDL_PERSONAL | CSIDL_FLAG_DONT_UNEXPAND, NULL, 0, L"%USERPROFILE%\\Docs3") == S_OK, "set expanded\n");
    CheckDocuments("expanded", Expected, Expected);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s\\AnsiDocs", Drive);
    ok(SetA(CSIDL_PERSONAL, NULL, 0, "%SystemDrive%\\AnsiDocs") == S_OK, "set ANSI\n");
    CheckDocuments("ANSI", L"%SystemDrive%\\AnsiDocs", Expected);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s\\ShellW", Drive);
    ok(ShellW(CSIDL_PERSONAL, NULL, 0, Expected) == S_OK, "shell32 #232\n");
    CheckDocuments("shell32 #232", L"%SystemDrive%\\ShellW", Expected);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s\\ShellA", Drive);
    ok(ShellA(CSIDL_PERSONAL, NULL, 0, "%SystemDrive%\\ShellA") == S_OK, "shell32 #231\n");
    CheckDocuments("shell32 #231", L"%SystemDrive%\\ShellA", Expected);

    ok(SetW(CSIDL_PERSONAL, NULL, 1, L"C:\\x") == E_INVALIDARG, "flags\n");
    ok(SetW(CSIDL_PERSONAL, NULL, KF_FLAG_DONT_UNEXPAND, L"C:\\x") == E_INVALIDARG, "known folder flag\n");
    ok(SetW(CSIDL_PERSONAL, NULL, 0, NULL) == E_INVALIDARG, "no path\n");
    ok(SetW(CSIDL_PERSONAL, NULL, 0, L"") == E_INVALIDARG, "empty path\n");
    for (i = 0; i < ARRAYSIZE(Refused); i++)
        ok(SetW(Refused[i], NULL, 0, L"C:\\x") == E_INVALIDARG, "CSIDL %#x\n", Refused[i]);
    ok(SetW(CSIDL_PERSONAL, (HANDLE)(ULONG_PTR)0x1234, 0, L"C:\\x") == HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE),
       "bad token\n");
    CheckDocuments("unchanged", L"%SystemDrive%\\ShellA", Expected);

    Size = (DWORD)((wcslen(Original) + 1) * sizeof(WCHAR));
    ok(RegSetKeyValueW(HKEY_CURRENT_USER, ShellFolders, L"Personal", REG_EXPAND_SZ, Original, Size) == ERROR_SUCCESS,
       "restore\n");
    Size = sizeof(Stored);
    ok(!RegGetValueW(HKEY_CURRENT_USER, ShellFolders, L"Personal", RRF_RT_ANY | RRF_NOEXPAND, &Type, Stored, &Size) &&
       !wcscmp(Stored, Original), "restored [%ls]\n", Stored);
}
