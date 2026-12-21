/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the default user Path and how CreateEnvironmentBlock joins it to the system one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <strsafe.h>
#include <userenv.h>

static PCWSTR FindVariable(PCWSTR Environment, PCWSTR Name)
{
    SIZE_T Length = wcslen(Name);
    PCWSTR p;

    for (p = Environment; *p; p += wcslen(p) + 1)
    {
        if (!_wcsnicmp(p, Name, Length) && p[Length] == L'=')
            return p + Length + 1;
    }
    return NULL;
}

static void Test_DefaultPath(void)
{
    WCHAR Value[MAX_PATH] = L"";
    DWORD Type = REG_NONE, Size = sizeof(Value);
    LSTATUS Error;

    Error = RegGetValueW(HKEY_USERS, L".DEFAULT\\Environment", L"Path", RRF_RT_ANY | RRF_NOEXPAND, &Type, Value, &Size);
    ok(Error == ERROR_SUCCESS, "error %ld\n", Error);
    ok(Type == REG_EXPAND_SZ, "type %lu\n", Type);
    ok(!wcscmp(Value, L"%USERPROFILE%\\AppData\\Local\\Microsoft\\WindowsApps;"), "value %ls\n", Value);
}

static BOOL GetPath(HANDLE Token, PWSTR Buffer, SIZE_T Length)
{
    PVOID Environment = NULL;
    PCWSTR Path;
    HRESULT hr = E_FAIL;
    BOOL Ret;

    Ret = CreateEnvironmentBlock(&Environment, Token, FALSE);
    ok(Ret, "error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;
    Path = FindVariable(Environment, L"Path");
    ok(Path != NULL, "no Path\n");
    if (Path)
        hr = StringCchCopyW(Buffer, Length, Path);
    DestroyEnvironmentBlock(Environment);
    return SUCCEEDED(hr);
}

#define SYSTEM_FOLDER L"C:\\lntsys"

typedef struct _SAVED_PATH
{
    HKEY Key;
    PBYTE Data;
    DWORD Type;
    DWORD Size;
} SAVED_PATH;

static WCHAR System[4096];

static void CheckPath(HKEY Key, HANDLE Token, DWORD Type, PCWSTR Value, PCWSTR Expected)
{
    static WCHAR Path[8192];
    SIZE_T Length = wcslen(System);
    LSTATUS Error;

    Error = RegSetValueExW(Key, L"Path", 0, Type, (const BYTE *)Value, (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
    ok(Error == ERROR_SUCCESS, "error %ld\n", Error);
    if (!GetPath(Token, Path, _countof(Path)))
        return;
    ok(!wcsncmp(Path, System, Length), "%ls: Path %ls, expected start %ls\n", Value, Path, System);
    if (wcslen(Path) >= Length)
        ok(!wcscmp(Path + Length, Expected), "type %lu, %ls: %ls follows, expected %ls\n", Type, Value, Path + Length, Expected);
}

static BOOL SavePath(HKEY Key, SAVED_PATH *Saved)
{
    LSTATUS Error;

    ZeroMemory(Saved, sizeof(*Saved));
    Saved->Key = Key;
    Error = RegQueryValueExW(Key, L"Path", NULL, &Saved->Type, NULL, &Saved->Size);
    if (Error == ERROR_FILE_NOT_FOUND)
        return TRUE;
    ok(Error == ERROR_SUCCESS, "error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;

    Saved->Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Saved->Size + sizeof(WCHAR));
    Error = Saved->Data ? RegQueryValueExW(Key, L"Path", NULL, &Saved->Type, Saved->Data, &Saved->Size) : ERROR_NOT_ENOUGH_MEMORY;
    ok(Error == ERROR_SUCCESS, "error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
        return TRUE;
    HeapFree(GetProcessHeap(), 0, Saved->Data);
    return FALSE;
}

static void RestorePath(SAVED_PATH *Saved)
{
    LSTATUS Error;

    if (Saved->Data)
        Error = RegSetValueExW(Saved->Key, L"Path", 0, Saved->Type, Saved->Data, Saved->Size);
    else
        Error = RegDeleteValueW(Saved->Key, L"Path");
    ok(Error == ERROR_SUCCESS || (!Saved->Data && Error == ERROR_FILE_NOT_FOUND), "error %ld\n", Error);
    HeapFree(GetProcessHeap(), 0, Saved->Data);
}

static BOOL AddSystemFolder(const SAVED_PATH *Saved)
{
    static WCHAR Value[4096];
    PCWSTR Path = (PCWSTR)Saved->Data;
    SIZE_T Length;
    LSTATUS Error;
    HRESULT hr;

    ok(Path != NULL, "no system Path\n");
    if (!Path)
        return FALSE;
    Length = wcslen(Path);
    hr = StringCchPrintfW(Value, _countof(Value), L"%s%s" SYSTEM_FOLDER L"\\", Path, Length && Path[Length - 1] != L';' ? L";" : L"");
    ok(hr == S_OK, "hr 0x%lx\n", hr);
    if (hr != S_OK)
        return FALSE;
    Error = RegSetValueExW(Saved->Key, L"Path", 0, Saved->Type, (const BYTE *)Value, (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
    ok(Error == ERROR_SUCCESS, "error %ld\n", Error);
    return Error == ERROR_SUCCESS;
}

static void Test_JoinedPath(HKEY Key, HANDLE Token, BOOL HasSystemFolder)
{
    static WCHAR Value[4096], Expected[4096];
    static const struct { PCWSTR Value, Expected; } Plain[] =
    {
        { L"", L"" },
        { L";", L";" },
        { L";;", L";" },
        { L"C:\\lnta", L";C:\\lnta" },
        { L"C:\\lnta;", L";C:\\lnta" },
        { L"C:\\lnta;;", L";C:\\lnta;" },
        { L"C:\\lnta;;;", L";C:\\lnta;" },
        { L";C:\\lntb", L";C:\\lntb" },
        { L";;C:\\lntb;", L";C:\\lntb" },
        { L"C:\\lnta;;C:\\lntb", L";C:\\lnta;C:\\lntb" },
        { L"C:\\lnta;C:\\lnta", L";C:\\lnta;C:\\lnta" },
        { L"%USERPROFILE%\\lntpath;", L";%USERPROFILE%\\lntpath" },
    };
    WCHAR Profile[MAX_PATH], Fill[701];
    DWORD Length = _countof(Profile);
    LSTATUS Error;
    ULONG i;
    BOOL Ret;

    Error = RegDeleteValueW(Key, L"Path");
    ok(Error == ERROR_SUCCESS || Error == ERROR_FILE_NOT_FOUND, "error %ld\n", Error);
    Ret = GetPath(Token, System, _countof(System));
    ok(Ret && *System && *System != L';' && System[wcslen(System) - 1] != L';' && !wcsstr(System, L";;"), "system Path %ls\n", System);
    if (!Ret)
        return;
    for (i = 0; i < _countof(Plain); i++)
        CheckPath(Key, Token, REG_SZ, Plain[i].Value, Plain[i].Expected);

    Ret = GetUserProfileDirectoryW(Token, Profile, &Length);
    ok(Ret, "error %lu\n", GetLastError());
    if (Ret)
    {
        StringCchPrintfW(Expected, _countof(Expected), L";%s\\lntpath", Profile);
        CheckPath(Key, Token, REG_EXPAND_SZ, L"%USERPROFILE%\\lntpath;", Expected);
        CheckPath(Key, Token, REG_EXPAND_SZ, L"C:\\%lntnone%\\lntpath", L";C:\\%lntnone%\\lntpath");

        for (i = 0; i < _countof(Fill) - 1; i++)
            Fill[i] = L'a';
        Fill[i] = 0;
        StringCchPrintfW(Value, _countof(Value), L"%%USERPROFILE%%\\%s", Fill);
        StringCchPrintfW(Expected, _countof(Expected), L";%s\\%s", Profile, Fill);
        CheckPath(Key, Token, REG_EXPAND_SZ, Value, Expected);
    }

    StringCchPrintfW(Value, _countof(Value), L"C:\\lnta;%s;C:\\lntb", System);
    CheckPath(Key, Token, REG_SZ, Value, L";C:\\lnta;C:\\lntb");
    CheckPath(Key, Token, REG_SZ, System, L";");

    if (!HasSystemFolder)
        return;
    CheckPath(Key, Token, REG_SZ, SYSTEM_FOLDER L"\\;C:\\lntb", L";C:\\lntb");
    CheckPath(Key, Token, REG_SZ, SYSTEM_FOLDER L";C:\\lntb", L";C:\\lntb");
    CheckPath(Key, Token, REG_SZ, SYSTEM_FOLDER L"\\\\;C:\\lntb", L";" SYSTEM_FOLDER L"\\\\;C:\\lntb");
    CheckPath(Key, Token, REG_SZ, L"C:\\LNTSYS\\;C:\\lntb", L";C:\\LNTSYS\\;C:\\lntb");
}

START_TEST(UserPath)
{
    SAVED_PATH SavedUser, SavedSystem;
    HKEY Key, SystemKey;
    BOOL Ret, HasSystemFolder = FALSE;
    LSTATUS Error;
    HANDLE Token;

    Test_DefaultPath();

    Ret = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_IMPERSONATE, &Token);
    ok(Ret, "error %lu\n", GetLastError());
    if (!Ret)
        return;
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "error %ld\n", Error);
    if (Error != ERROR_SUCCESS || !SavePath(Key, &SavedUser))
    {
        if (Error == ERROR_SUCCESS)
            RegCloseKey(Key);
        CloseHandle(Token);
        return;
    }

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", 0,
                          KEY_QUERY_VALUE | KEY_SET_VALUE, &SystemKey);
    ok(Error == ERROR_SUCCESS || Error == ERROR_ACCESS_DENIED, "error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        skip("the system Path can only be changed by an administrator\n");
        Test_JoinedPath(Key, Token, FALSE);
    }
    else
    {
        if (SavePath(SystemKey, &SavedSystem))
        {
            HasSystemFolder = AddSystemFolder(&SavedSystem);
            Test_JoinedPath(Key, Token, HasSystemFolder);
            RestorePath(&SavedSystem);
        }
        RegCloseKey(SystemKey);
    }

    RestorePath(&SavedUser);
    RegCloseKey(Key);
    CloseHandle(Token);
}
