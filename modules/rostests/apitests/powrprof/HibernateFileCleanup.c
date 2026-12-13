/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LiberNT removes an unused hibernation file when the system starts without S4
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>

static const WCHAR SeedKey[] = L"SOFTWARE\\LiberNT_HibernateFileCleanup";
static const WCHAR SessionKey[] = L"SOFTWARE\\LiberNT_HibernateFileCleanup\\Session";
static const WCHAR IdentityValue[] = L"File";

typedef struct
{
    DWORD Volume;
    DWORD IndexHigh;
    DWORD IndexLow;
    FILETIME Creation;
} FILE_IDENTITY;

static BOOL QueryIdentity(HANDLE File, FILE_IDENTITY *Identity)
{
    BY_HANDLE_FILE_INFORMATION Information;

    if (!GetFileInformationByHandle(File, &Information))
        return FALSE;
    Identity->Volume = Information.dwVolumeSerialNumber;
    Identity->IndexHigh = Information.nFileIndexHigh;
    Identity->IndexLow = Information.nFileIndexLow;
    Identity->Creation = Information.ftCreationTime;
    return TRUE;
}

static BOOL KeyExists(PCWSTR Name)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Name, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static HKEY CreateMarker(PCWSTR Name, DWORD Options)
{
    DWORD Disposition = 0;
    LSTATUS Status;
    HKEY Key;

    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Name, 0, NULL, Options, KEY_ALL_ACCESS, NULL, &Key, &Disposition);
    ok(Status == ERROR_SUCCESS && Disposition == REG_CREATED_NEW_KEY, "%ls: status %ld, disposition %lu\n", Name, Status,
       Disposition);
    if (Status != ERROR_SUCCESS)
        return NULL;
    if (Disposition == REG_CREATED_NEW_KEY)
        return Key;
    RegCloseKey(Key);
    return NULL;
}

/* The volatile marker is gone after a restart, the other one keeps the identity of the file */
static BOOL CreateMarkedFile(PCWSTR Path, HKEY Seed)
{
    static const BYTE Data[4096];
    FILE_IDENTITY Identity;
    HANDLE File;
    DWORD Written;
    BOOL Success;
    HKEY Session;

    Session = CreateMarker(SessionKey, REG_OPTION_VOLATILE);
    if (!Session)
        return FALSE;
    RegCloseKey(Session);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Data, sizeof(Data), &Written, NULL) && Written == sizeof(Data) && FlushFileBuffers(File) &&
              QueryIdentity(File, &Identity);
    ok(Success, "Preparing %ls failed with %lu\n", Path, GetLastError());
    CloseHandle(File);
    if (Success)
    {
        Success = RegSetValueExW(Seed, IdentityValue, 0, REG_BINARY, (const BYTE *)&Identity, sizeof(Identity)) == ERROR_SUCCESS &&
                  RegFlushKey(Seed) == ERROR_SUCCESS;
        ok(Success, "The identity of the file could not be stored\n");
    }
    if (!Success)
        ok(DeleteFileW(Path), "Deleting %ls failed with %lu\n", Path, GetLastError());
    return Success;
}

static void SeedFile(PCWSTR Path)
{
    BOOL Success;
    HKEY Seed;

    Seed = CreateMarker(SeedKey, REG_OPTION_NON_VOLATILE);
    if (!Seed)
        return;
    Success = CreateMarkedFile(Path, Seed);
    RegCloseKey(Seed);
    if (!Success)
        ok_long(RegDeleteTreeW(HKEY_LOCAL_MACHINE, SeedKey), ERROR_SUCCESS);
}

static void DeleteSeededFile(PCWSTR Path, const FILE_IDENTITY *Expected)
{
    FILE_IDENTITY Identity;
    BOOL Same;
    HANDLE File;

    File = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0,
                       NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Same = QueryIdentity(File, &Identity) && !memcmp(&Identity, Expected, sizeof(Identity));
    CloseHandle(File);
    ok(Same, "%ls is not the file of this test and stays\n", Path);
    if (Same)
        ok(DeleteFileW(Path), "Deleting %ls failed with %lu\n", Path, GetLastError());
}

static void VerifyFile(PCWSTR Path, BOOLEAN HiberFilePresent)
{
    FILE_IDENTITY Identity;
    DWORD Size = sizeof(Identity);
    LSTATUS Status;
    BOOL Success;

    if (!KeyExists(SeedKey))
    {
        skip("Run with \"seed\" and restart the system first\n");
        return;
    }
    if (KeyExists(SessionKey))
    {
        skip("The system was not restarted since the file was created\n");
        return;
    }
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, SeedKey, IdentityValue, RRF_RT_REG_BINARY, NULL, &Identity, &Size);
    ok(Status == ERROR_SUCCESS && Size == sizeof(Identity), "No identity of a file, status %ld, size %lu\n", Status, Size);
    if (Status != ERROR_SUCCESS || Size != sizeof(Identity))
        return;

    ok(!HiberFilePresent, "A hibernation file is reported\n");
    SetLastError(0xdeadbeef);
    Success = GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
    ok(Success, "The unused file is still there, error %lu\n", GetLastError());
    if (!Success)
        DeleteSeededFile(Path, &Identity);
    ok_long(RegDeleteTreeW(HKEY_LOCAL_MACHINE, SeedKey), ERROR_SUCCESS);
}

START_TEST(HibernateFileCleanup)
{
    SYSTEM_POWER_CAPABILITIES Capabilities = {0};
    WCHAR Path[MAX_PATH];
    char **Arguments;
    PCSTR Mode;
    DWORD Length;
    BOOL Success;

    if (!is_reactos())
    {
        skip("Windows does not promise to remove an unused hibernation file\n");
        return;
    }
    Mode = winetest_get_mainargs(&Arguments) >= 3 ? Arguments[2] : "";
    if (strcmp(Mode, "seed") && strcmp(Mode, "verify"))
    {
        skip("Run with \"seed\", restart the system and run with \"verify\"\n");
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
    Length = GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path));
    Success = Length > 3 && Length < RTL_NUMBER_OF(Path);
    ok(Success, "GetWindowsDirectoryW returned %lu, error %lu\n", Length, GetLastError());
    if (!Success)
        return;
    lstrcpyW(Path + 3, L"hiberfil.sys");

    if (!strcmp(Mode, "seed"))
        SeedFile(Path);
    else
        VerifyFile(Path, Capabilities.HiberFilePresent);
}
