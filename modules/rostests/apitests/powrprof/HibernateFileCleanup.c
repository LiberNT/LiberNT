/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LiberNT removes an unused hibernation file when the system starts without S4
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>

static const WCHAR SeedKey[] = L"SOFTWARE\\LiberNT_HibernateFileCleanup";
static const WCHAR SessionKey[] = L"SOFTWARE\\LiberNT_HibernateFileCleanup\\Session";

static BOOL KeyExists(PCWSTR Name)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Name, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static BOOL CreateMarker(PCWSTR Name, DWORD Options)
{
    HKEY Key;
    LSTATUS Status;

    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Name, 0, NULL, Options, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok_long(Status, ERROR_SUCCESS);
    if (Status != ERROR_SUCCESS)
        return FALSE;
    Status = RegFlushKey(Key);
    ok_long(Status, ERROR_SUCCESS);
    RegCloseKey(Key);
    return Status == ERROR_SUCCESS;
}

/* The file is only left behind for the next start when both markers are there. The volatile one is gone after a restart. */
static void SeedFile(PCWSTR Path)
{
    static const BYTE Data[4096];
    HANDLE File;
    DWORD Written;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Success = WriteFile(File, Data, sizeof(Data), &Written, NULL) && Written == sizeof(Data) && FlushFileBuffers(File);
    ok(Success, "Writing %ls failed with %lu\n", Path, GetLastError());
    CloseHandle(File);

    if (!Success || !CreateMarker(SeedKey, REG_OPTION_NON_VOLATILE) || !CreateMarker(SessionKey, REG_OPTION_VOLATILE))
    {
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, SeedKey);
        ok(DeleteFileW(Path), "Deleting %ls failed with %lu\n", Path, GetLastError());
    }
}

START_TEST(HibernateFileCleanup)
{
    SYSTEM_POWER_CAPABILITIES Capabilities = {0};
    WCHAR Path[MAX_PATH];
    char **Arguments;
    BOOL Success;

    if (!is_reactos())
    {
        skip("Windows does not promise to remove an unused hibernation file\n");
        return;
    }
    Success = GetPwrCapabilities(&Capabilities);
    ok(Success, "GetPwrCapabilities failed with %lu\n", GetLastError());
    if (!Success)
        return;
    if (Capabilities.SystemS4)
    {
        skip("The system offers S4\n");
        return;
    }
    Success = GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path)) > 3;
    ok(Success, "GetWindowsDirectoryW failed with %lu\n", GetLastError());
    if (!Success)
        return;
    lstrcpyW(Path + 3, L"hiberfil.sys");

    if (!KeyExists(SeedKey))
    {
        if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "seed"))
            SeedFile(Path);
        else
            skip("Run with \"seed\", restart the system and run again\n");
        return;
    }
    if (KeyExists(SessionKey))
    {
        skip("The system was not restarted since the file was created\n");
        return;
    }

    ok(!Capabilities.HiberFilePresent, "A hibernation file is reported\n");
    SetLastError(0xdeadbeef);
    Success = GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
    ok(Success, "The unused file is still there, error %lu\n", GetLastError());
    if (!Success)
        ok(DeleteFileW(Path), "Deleting %ls failed with %lu\n", Path, GetLastError());
    ok_long(RegDeleteTreeW(HKEY_LOCAL_MACHINE, SeedKey), ERROR_SUCCESS);
}
