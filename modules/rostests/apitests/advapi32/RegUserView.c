/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keys that the 32-bit and the 64-bit registry view share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/cmfuncs.h>

#define NODE L"Wow6432Node"
#define USER L"S-1-5-21-1000000001-1000000002-1000000003-1001"

static BOOL
HasPath(HKEY Key, PCWSTR End)
{
    BYTE Buffer[1024];
    PKEY_NAME_INFORMATION Info = (PKEY_NAME_INFORMATION)Buffer;
    ULONG Size, Length = lstrlenW(End);
    WCHAR Name[400];

    if (!NT_SUCCESS(NtQueryKey(Key, KeyNameInformation, Buffer, sizeof(Buffer), &Size)) ||
        Info->NameLength / sizeof(WCHAR) < Length || Info->NameLength >= sizeof(Name))
        return FALSE;
    CopyMemory(Name, Info->Name, Info->NameLength);
    Name[Info->NameLength / sizeof(WCHAR)] = UNICODE_NULL;
    if (!lstrcmpiW(Name + Info->NameLength / sizeof(WCHAR) - Length, End))
        return TRUE;
    trace("path %ls\n", Name);
    return FALSE;
}

static void
CheckOpen(HKEY Root, PCWSTR Path, REGSAM View, LONG Expected, PCWSTR End)
{
    HKEY Key = NULL;
    LONG Error = RegOpenKeyExW(Root, Path, 0, KEY_READ | View, &Key);

    ok(Error == Expected, "%ls view %lx: open %ld, expected %ld\n", Path, View, Error, Expected);
    if (Error != ERROR_SUCCESS)
        return;
    ok(End != NULL && HasPath(Key, End), "%ls view %lx: another key than %ls\n", Path, View, End ? End : L"none");
    RegCloseKey(Key);
}

static void
CheckCreate(HKEY Root, PCWSTR Path, REGSAM View, PCWSTR End)
{
    HKEY Key = NULL;
    DWORD Disposition = 0;
    LONG Error = RegCreateKeyExW(Root, Path, 0, NULL, 0, KEY_READ | KEY_WRITE | View, NULL, &Key, &Disposition);

    ok(Error == ERROR_SUCCESS && Disposition == REG_CREATED_NEW_KEY, "%ls view %lx: create %ld, disposition %lu\n", Path,
       View, Error, Disposition);
    if (Error != ERROR_SUCCESS)
        return;
    ok(HasPath(Key, End), "%ls view %lx: another key than %ls\n", Path, View, End);
    RegCloseKey(Key);
}

/* A key with this name below any other key is a key like every other */
static void
CheckShared(PCWSTR Parent)
{
    WCHAR Node[200], Path[200], Sub[220], Hidden[220], Explicit[220], Direct[220];
    DWORD Disposition = 0, Value = 0x4c4e54, Read = 0, Size = sizeof(Read);
    HKEY Key, ParentKey;
    LONG Error;

    StringCchPrintfW(Node, ARRAYSIZE(Node), L"%ls\\" NODE, Parent);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%ls\\LntRegView", Parent);
    StringCchPrintfW(Sub, ARRAYSIZE(Sub), L"%ls\\Created\\Below", Path);
    StringCchPrintfW(Hidden, ARRAYSIZE(Hidden), L"%ls\\LntRegView", Node);
    StringCchPrintfW(Explicit, ARRAYSIZE(Explicit), L"%ls\\LntRegViewNode", Node);
    StringCchPrintfW(Direct, ARRAYSIZE(Direct), L"%ls\\LntRegViewNode", Parent);

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Node, 0, NULL, 0, KEY_READ | KEY_WOW64_64KEY, NULL, &Key, &Disposition);
    ok(Error == ERROR_SUCCESS, "%ls: %ld\n", Node, Error);
    if (Error != ERROR_SUCCESS)
        return;
    RegCloseKey(Key);

    CheckCreate(HKEY_CURRENT_USER, Path, KEY_WOW64_64KEY, Path);
    CheckOpen(HKEY_CURRENT_USER, Path, KEY_WOW64_64KEY, ERROR_SUCCESS, Path);
    CheckOpen(HKEY_CURRENT_USER, Path, KEY_WOW64_32KEY, ERROR_SUCCESS, Path);
    CheckOpen(HKEY_CURRENT_USER, Path, 0, ERROR_SUCCESS, Path);
    CheckOpen(HKEY_CURRENT_USER, Parent, KEY_WOW64_32KEY, ERROR_SUCCESS, Parent);
    CheckOpen(HKEY_CURRENT_USER, Hidden, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, Parent, 0, KEY_READ | KEY_WOW64_32KEY, &ParentKey);
    ok(Error == ERROR_SUCCESS, "%ls: %ld\n", Parent, Error);
    if (Error == ERROR_SUCCESS)
    {
        CheckOpen(ParentKey, L"LntRegView", KEY_WOW64_32KEY, ERROR_SUCCESS, Path);
        CheckOpen(ParentKey, L"LntRegView", 0, ERROR_SUCCESS, Path);
        RegCloseKey(ParentKey);
    }

    CheckCreate(HKEY_CURRENT_USER, Sub, KEY_WOW64_32KEY, Sub);
    CheckOpen(HKEY_CURRENT_USER, Sub, KEY_WOW64_64KEY, ERROR_SUCCESS, Sub);
    CheckOpen(HKEY_CURRENT_USER, Hidden, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &Key);
    ok(Error == ERROR_SUCCESS, "%ls: %ld\n", Path, Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Key, L"Mark", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
        ok(Error == ERROR_SUCCESS, "Setting the value: %ld\n", Error);
        RegCloseKey(Key);
        Error = RegGetValueW(HKEY_CURRENT_USER, Path, L"Mark", RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6432KEY, NULL, &Read, &Size);
        ok(Error == ERROR_SUCCESS && Read == Value, "%ls: value %lx, error %ld\n", Path, Read, Error);
    }

    CheckCreate(HKEY_CURRENT_USER, Explicit, KEY_WOW64_64KEY, Explicit);
    CheckOpen(HKEY_CURRENT_USER, Explicit, KEY_WOW64_32KEY, ERROR_SUCCESS, Explicit);
    CheckOpen(HKEY_CURRENT_USER, Direct, KEY_WOW64_32KEY, ERROR_FILE_NOT_FOUND, NULL);
    CheckOpen(HKEY_CURRENT_USER, Direct, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
    ok(RegDeleteKeyExW(HKEY_CURRENT_USER, Explicit, KEY_WOW64_64KEY, 0) == ERROR_SUCCESS, "%ls stays\n", Explicit);

    Error = RegDeleteKeyExW(HKEY_CURRENT_USER, Sub, KEY_WOW64_32KEY, 0);
    ok(Error == ERROR_SUCCESS, "%ls: delete %ld\n", Sub, Error);
    CheckOpen(HKEY_CURRENT_USER, Sub, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);

    RegDeleteTreeW(HKEY_CURRENT_USER, Path);
    if (Disposition == REG_CREATED_NEW_KEY)
        RegDeleteKeyExW(HKEY_CURRENT_USER, Node, KEY_WOW64_64KEY, 0);
}

static void
CheckMachine(void)
{
    static const WCHAR Path[] = L"Software\\LntRegView", Node[] = L"Software\\" NODE L"\\LntRegView";

    CheckCreate(HKEY_LOCAL_MACHINE, Path, KEY_WOW64_32KEY, Node);
    CheckOpen(HKEY_LOCAL_MACHINE, Path, KEY_WOW64_32KEY, ERROR_SUCCESS, Node);
    CheckOpen(HKEY_LOCAL_MACHINE, Node, KEY_WOW64_64KEY, ERROR_SUCCESS, Node);
    CheckOpen(HKEY_LOCAL_MACHINE, Path, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
    ok(RegDeleteKeyExW(HKEY_LOCAL_MACHINE, Path, KEY_WOW64_32KEY, 0) == ERROR_SUCCESS, "%ls stays\n", Path);
    CheckOpen(HKEY_LOCAL_MACHINE, Node, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
}

/* Below the classes of a user only some keys have a 32-bit view */
static void
CheckClasses(HKEY Root, PCWSTR Classes)
{
    WCHAR Shared[200], Hidden[200], Direct[200], View32[200], Short[200], Node[200];
    static const PCWSTR Redirected[] = { L"CLSID", L"DirectShow", L"Interface", L"Media Type", L"MediaFoundation" };
    HKEY Key;
    ULONG i;
    LONG Error;

    StringCchPrintfW(Node, ARRAYSIZE(Node), L"%ls\\" NODE, Classes);
    StringCchPrintfW(Shared, ARRAYSIZE(Shared), L"%ls\\LntRegView", Classes);
    StringCchPrintfW(Hidden, ARRAYSIZE(Hidden), L"%ls\\LntRegView", Node);

    for (i = 0; i < ARRAYSIZE(Redirected); i++)
    {
        StringCchPrintfW(Short, ARRAYSIZE(Short), L"%ls\\LntRegView", Redirected[i]);
        StringCchPrintfW(Direct, ARRAYSIZE(Direct), L"%ls\\%ls", Classes, Short);
        StringCchPrintfW(View32, ARRAYSIZE(View32), L"%ls\\%ls", Node, Short);

        CheckCreate(Root, Direct, KEY_WOW64_32KEY, View32);
        CheckOpen(Root, Direct, KEY_WOW64_32KEY, ERROR_SUCCESS, View32);
        CheckOpen(Root, View32, KEY_WOW64_64KEY, ERROR_SUCCESS, View32);
        CheckOpen(Root, Direct, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);

        Error = RegOpenKeyExW(Root, Classes, 0, KEY_READ | KEY_WOW64_64KEY, &Key);
        ok(Error == ERROR_SUCCESS, "%ls: %ld\n", Classes, Error);
        if (Error == ERROR_SUCCESS)
        {
            CheckOpen(Key, Short, KEY_WOW64_32KEY, ERROR_SUCCESS, View32);
            CheckOpen(Key, Short, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
            RegCloseKey(Key);
        }

        CheckCreate(Root, Direct, KEY_WOW64_64KEY, Direct);
        CheckOpen(Root, Direct, KEY_WOW64_64KEY, ERROR_SUCCESS, Direct);
        Error = RegDeleteKeyExW(Root, Direct, KEY_WOW64_32KEY, 0);
        ok(Error == ERROR_SUCCESS, "%ls: delete %ld\n", View32, Error);
        CheckOpen(Root, View32, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
        CheckOpen(Root, Direct, KEY_WOW64_64KEY, ERROR_SUCCESS, Direct);
    }

    CheckCreate(Root, Shared, KEY_WOW64_64KEY, Shared);
    CheckOpen(Root, Shared, KEY_WOW64_32KEY, ERROR_SUCCESS, Shared);
    CheckOpen(Root, Hidden, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
    ok(RegDeleteKeyExW(Root, Shared, KEY_WOW64_64KEY, 0) == ERROR_SUCCESS, "%ls stays\n", Shared);

    CheckCreate(Root, Shared, KEY_WOW64_32KEY, Shared);
    CheckOpen(Root, Shared, KEY_WOW64_64KEY, ERROR_SUCCESS, Shared);
    CheckOpen(Root, Hidden, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
    ok(RegDeleteKeyExW(Root, Shared, KEY_WOW64_32KEY, 0) == ERROR_SUCCESS, "%ls stays\n", Shared);
    CheckOpen(Root, Shared, KEY_WOW64_64KEY, ERROR_FILE_NOT_FOUND, NULL);
}

static BOOL
EnablePrivilege(PCWSTR Name)
{
    TOKEN_PRIVILEGES Privileges = { 1, { { { 0, 0 }, SE_PRIVILEGE_ENABLED } } };
    HANDLE Token;
    BOOL Enabled;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Enabled = LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Enabled;
}

/* The classes of a user are a hive of their own named after the user, or a key in the hive of the user */
static void
CheckUserClasses(PCWSTR User, PCWSTR Classes)
{
    static const PCWSTR Extensions[] = { L"", L".LOG1", L".LOG2" };
    WCHAR Directory[MAX_PATH], File[MAX_PATH], Name[MAX_PATH];
    ULONG i;
    LONG Error;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchPrintfW(File, ARRAYSIZE(File), L"%lsLntRegView.dat", Directory);
    Error = RegLoadKeyW(HKEY_USERS, User, File);
    ok(Error == ERROR_SUCCESS, "Loading %ls: %ld\n", File, Error);
    if (Error != ERROR_SUCCESS)
        return;

    CheckClasses(HKEY_USERS, Classes);

    Error = RegUnLoadKeyW(HKEY_USERS, User);
    ok(Error == ERROR_SUCCESS, "Unloading: %ld\n", Error);
    for (i = 0; i < ARRAYSIZE(Extensions); i++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"%ls%ls", File, Extensions[i]);
        SetFileAttributesW(Name, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(Name);
    }
}

START_TEST(RegUserView)
{
    BOOL IsWow64 = FALSE;

    if (sizeof(PVOID) != 8 && (!IsWow64Process(GetCurrentProcess(), &IsWow64) || !IsWow64))
    {
        skip("the registry has a single view on a 32-bit system\n");
        return;
    }
    CheckShared(L"Software");
    CheckShared(L"LntRegViewParent");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"LntRegViewParent");
    CheckMachine();

    if (!EnablePrivilege(L"SeRestorePrivilege") || !EnablePrivilege(L"SeBackupPrivilege"))
    {
        skip("no privilege to load a hive\n");
        return;
    }
    CheckUserClasses(USER L"_Classes", USER L"_Classes");
    CheckUserClasses(USER, USER L"\\Software\\Classes");
}
