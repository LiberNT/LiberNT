/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that an application hive is shared, usable and let go once its keys are closed
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/setypes.h>

static
BOOL
SaveTestHive(
    _In_ PCWSTR Path)
{
    BOOLEAN WasEnabled, Ignored;
    HKEY Source;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LiberNTAppKeySource", 0, NULL, 0,
                            KEY_ALL_ACCESS, NULL, &Source, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Error);
    if (Error != ERROR_SUCCESS) return FALSE;

    if (!NT_SUCCESS(RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &WasEnabled)))
    {
        skip("Cannot enable SeBackupPrivilege\n");
        RegCloseKey(Source);
        RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\LiberNTAppKeySource");
        return FALSE;
    }

    Error = RegSaveKeyW(Source, Path, NULL);
    ok(Error == ERROR_SUCCESS, "RegSaveKeyW returned %ld\n", Error);

    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, WasEnabled, FALSE, &Ignored);
    RegCloseKey(Source);
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\LiberNTAppKeySource");
    return (Error == ERROR_SUCCESS);
}

/* The close of the last key ends the use of the file, so the file is free when RegCloseKey returns */
static
VOID
TestLastClose(
    _In_ PCWSTR Directory)
{
    WCHAR Path[MAX_PATH], Log[MAX_PATH + 8];
    HKEY Keys[32], SubKey;
    HANDLE File;
    DWORD Data, Size;
    LONG Error;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Keys); i++)
    {
        Keys[i] = NULL;
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\close%lu.hiv", Directory, i);
        DeleteFileW(Path);
        Error = RegLoadAppKeyW(Path, &Keys[i], KEY_ALL_ACCESS, (i % 2) ? REG_PROCESS_APPKEY : 0, 0);
        ok(Error == ERROR_SUCCESS, "%lu: RegLoadAppKeyW returned %ld\n", i, Error);
        if (Error != ERROR_SUCCESS) continue;
        Error = RegSetValueExW(Keys[i], L"Value", 0, REG_DWORD, (const BYTE *)&i, sizeof(i));
        ok(Error == ERROR_SUCCESS, "%lu: RegSetValueExW returned %ld\n", i, Error);
    }

    for (i = 0; i < ARRAYSIZE(Keys); i++)
    {
        if (Keys[i] != NULL) RegCloseKey(Keys[i]);
    }

    for (i = ARRAYSIZE(Keys); i-- != 0;)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\close%lu.hiv", Directory, i);
        File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "%lu: the hive file is still in use, error %lu\n", i, GetLastError());
        if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
    }

    for (i = 0; i < ARRAYSIZE(Keys); i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\close%lu.hiv", Directory, i);
        Error = RegLoadAppKeyW(Path, &Keys[i], KEY_ALL_ACCESS, REG_PROCESS_APPKEY, 0);
        ok(Error == ERROR_SUCCESS, "%lu: second RegLoadAppKeyW returned %ld\n", i, Error);
        if (Error == ERROR_SUCCESS)
        {
            Data = ~i;
            Size = sizeof(Data);
            Error = RegQueryValueExW(Keys[i], L"Value", NULL, NULL, (BYTE *)&Data, &Size);
            ok(Error == ERROR_SUCCESS && Data == i, "%lu: RegQueryValueExW returned %ld, data %lu\n", i, Error, Data);

            SubKey = NULL;
            if (i == 0)
            {
                Error = RegCreateKeyExW(Keys[i], L"Sub", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &SubKey, NULL);
                ok(Error == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Error);
            }
            RegCloseKey(Keys[i]);
            if (SubKey != NULL)
            {
                File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
                ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION,
                   "the hive of an open key is not in use, handle %p, error %lu\n", File, GetLastError());
                if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
                Error = RegSetValueExW(SubKey, L"Value", 0, REG_DWORD, (const BYTE *)&i, sizeof(i));
                ok(Error == ERROR_SUCCESS, "RegSetValueExW on the subkey returned %ld\n", Error);
                RegCloseKey(SubKey);
            }
        }
        ok(DeleteFileW(Path), "%lu: DeleteFileW failed with %lu\n", i, GetLastError());
        StringCchPrintfW(Log, ARRAYSIZE(Log), L"%s.LOG1", Path);
        DeleteFileW(Log);
        StringCchPrintfW(Log, ARRAYSIZE(Log), L"%s.LOG2", Path);
        DeleteFileW(Log);
    }
}

START_TEST(RegLoadAppKey)
{
    WCHAR Directory[MAX_PATH];
    WCHAR Path[MAX_PATH];
    WCHAR Log[MAX_PATH];
    HKEY First = NULL;
    HKEY Second = NULL;
    DWORD Value = 42;
    DWORD Data = 0;
    DWORD Size;
    LONG Error;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchCatW(Directory, ARRAYSIZE(Directory), L"LiberNTAppKey");
    CreateDirectoryW(Directory, NULL);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\app.hiv", Directory);
    DeleteFileW(Path);

    if (!SaveTestHive(Path))
    {
        RemoveDirectoryW(Directory);
        return;
    }

    Error = RegLoadAppKeyW(Path, &First, KEY_ALL_ACCESS, 0, 0);
    ok(Error == ERROR_SUCCESS, "RegLoadAppKeyW returned %ld\n", Error);
    ok(First != NULL, "RegLoadAppKeyW gave no key\n");

    Error = RegLoadAppKeyW(Path, &Second, KEY_READ, 0, 0);
    ok(Error == ERROR_SUCCESS, "second RegLoadAppKeyW returned %ld\n", Error);
    ok(Second != NULL, "second RegLoadAppKeyW gave no key\n");

    if (First != NULL)
    {
        Error = RegSetValueExW(First, L"Value", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
        ok(Error == ERROR_SUCCESS, "RegSetValueExW returned %ld\n", Error);
    }

    if (Second != NULL)
    {
        Size = sizeof(Data);
        Error = RegQueryValueExW(Second, L"Value", NULL, NULL, (BYTE *)&Data, &Size);
        ok(Error == ERROR_SUCCESS, "RegQueryValueExW returned %ld\n", Error);
        ok(Data == Value, "Data = %lu\n", Data);
        RegCloseKey(Second);
    }

    if (First != NULL) RegCloseKey(First);

    ok(DeleteFileW(Path), "the hive file is still in use, error %lu\n", GetLastError());

    StringCchPrintfW(Log, ARRAYSIZE(Log), L"%s.LOG1", Path);
    DeleteFileW(Log);
    StringCchPrintfW(Log, ARRAYSIZE(Log), L"%s.LOG2", Path);
    DeleteFileW(Log);

    TestLastClose(Directory);
    ok(RemoveDirectoryW(Directory), "RemoveDirectoryW failed with %lu\n", GetLastError());
}
