/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Observe NTFS settings on a disposable volume after boot
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <stdio.h>

static
WCHAR
FindSettingsVolume(_Out_writes_(Count) PWSTR FileSystem, _In_ DWORD Count)
{
    WCHAR Root[] = L"?:\\";
    WCHAR Label[MAX_PATH];
    WCHAR System[MAX_PATH];
    WCHAR Letter;
    UINT Length;

    Length = GetSystemDirectoryW(System, ARRAYSIZE(System));
    ok(Length && Length < ARRAYSIZE(System), "Could not identify the system drive\n");
    if (!Length || Length >= ARRAYSIZE(System))
        return 0;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        Root[0] = Letter;
        if (Letter != System[0] &&
            GetVolumeInformationW(Root, Label, ARRAYSIZE(Label), NULL, NULL, NULL, FileSystem, Count) &&
            !wcscmp(Label, L"NTFSTEST") &&
            (!wcscmp(FileSystem, L"NTFS") || !wcsncmp(FileSystem, L"NTFS ", 5)))
        {
            return Letter;
        }
    }

    skip("Requires a disposable NTFS volume labelled NTFSTEST\n");
    return 0;
}

static
BOOL
QuerySetting(_In_ PCWSTR Name, _Out_ PDWORD Type, _Out_ PDWORD Value)
{
    static const WCHAR KeyName[] = L"SYSTEM\\CurrentControlSet\\Control\\FileSystem";
    DWORD Size = sizeof(*Value);
    HKEY Key;
    LONG Error;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_QUERY_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "Opening the file system key failed with %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;

    Error = RegQueryValueExW(Key, Name, NULL, Type, (PBYTE)Value, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_MORE_DATA || (Error == ERROR_SUCCESS && Size != sizeof(*Value)))
    {
        *Type = REG_NONE;
        *Value = 0;
        return TRUE;
    }
    ok(Error == ERROR_SUCCESS, "Querying %ls failed with %ld\n", Name, Error);
    return Error == ERROR_SUCCESS;
}

START_TEST(ShortNameCreation)
{
    WCHAR FileSystem[MAX_PATH];
    WCHAR Path[] = L"?:\\Automatic short name.txt";
    WIN32_FIND_DATAW Data;
    HANDLE File, Search;
    DWORD Type, Value;
    BOOL Enabled;

    Path[0] = FindSettingsVolume(FileSystem, ARRAYSIZE(FileSystem));
    if (!Path[0] || !QuerySetting(L"NtfsDisable8dot3NameCreation", &Type, &Value))
        return;

    if ((Type == REG_DWORD || Type == REG_BINARY) && Value > 1)
    {
        skip("NtfsDisable8dot3NameCreation %lu requires a volume-specific check\n", Value);
        return;
    }
    Enabled = (Type != REG_DWORD && Type != REG_BINARY) || Value == 0;

    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Search = FindFirstFileW(Path, &Data);
    ok(Search != INVALID_HANDLE_VALUE, "Finding %ls failed with %lu\n", Path, GetLastError());
    if (Search != INVALID_HANDLE_VALUE)
    {
        ok(!wcscmp(Data.cFileName, Path + 3), "Unexpected long name %ls\n", Data.cFileName);
        ok((Data.cAlternateFileName[0] != UNICODE_NULL) == Enabled,
           "Setting type %lu, value %lu returned short name '%ls'\n", Type, Value, Data.cAlternateFileName);
        FindClose(Search);
    }
    ok(CloseHandle(File), "Closing %ls failed with %lu\n", Path, GetLastError());
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND,
       "Expected %ls to be removed on close, error %lu\n", Path, GetLastError());
}

START_TEST(VolumeDisplay)
{
    WCHAR FileSystem[MAX_PATH];
    WCHAR Pattern[] = L"?:\\*";
    WIN32_FIND_DATAW Data;
    BOOL Mft = FALSE, LogFile = FALSE;
    DWORD Version, Metadata, VersionType, MetadataType;
    ULONG Major, Minor, ClientMajor, ClientMinor;
    HANDLE Search;
    DWORD Error;

    Pattern[0] = FindSettingsVolume(FileSystem, ARRAYSIZE(FileSystem));
    if (!Pattern[0])
        return;
    if (!QuerySetting(L"NtfsShowVersionInfo", &VersionType, &Version) ||
        !QuerySetting(L"NtfsShowMetadataFiles", &MetadataType, &Metadata))
        return;

    if (MetadataType != REG_DWORD)
        Metadata = 0;
    if (VersionType == REG_DWORD && Version)
    {
        ok(swscanf(FileSystem, L"NTFS %lu.%lu, Client %lu.%lu", &Major, &Minor, &ClientMajor, &ClientMinor) == 4,
           "Missing volume and log client versions in '%ls'\n", FileSystem);
    }
    else
    {
        ok(!wcscmp(FileSystem, L"NTFS"), "Unexpected file system name '%ls'\n", FileSystem);
    }

    Search = FindFirstFileW(Pattern, &Data);
    Error = Search == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    ok(Search != INVALID_HANDLE_VALUE || (!Metadata && Error == ERROR_FILE_NOT_FOUND),
       "Enumerating %ls with NtfsShowMetadataFiles %lu failed with %lu\n", Pattern, Metadata, Error);
    if (Search == INVALID_HANDLE_VALUE)
        return;

    do
    {
        if (!wcscmp(Data.cFileName, L"$MFT"))
            Mft = TRUE;
        if (!wcscmp(Data.cFileName, L"$LogFile"))
            LogFile = TRUE;
    } while (FindNextFileW(Search, &Data));
    Error = GetLastError();
    FindClose(Search);
    ok(Error == ERROR_NO_MORE_FILES, "Directory enumeration ended with %lu\n", Error);
    ok(Mft == !!Metadata, "NtfsShowMetadataFiles %lu, $MFT visible %u\n", Metadata, Mft);
    ok(LogFile == !!Metadata, "NtfsShowMetadataFiles %lu, $LogFile visible %u\n", Metadata, LogFile);
}
