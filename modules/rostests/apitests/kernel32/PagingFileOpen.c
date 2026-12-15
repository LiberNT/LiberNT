/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the active paging file refuses other data opens
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <psapi.h>

#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static
VOID
CheckRefused(
    _In_ PCWSTR Path,
    _In_ DWORD Access)
{
    HANDLE File;
    DWORD Error;

    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, Access, SHARE_ALL, NULL, OPEN_EXISTING, 0, NULL);
    Error = GetLastError();
    ok(File == INVALID_HANDLE_VALUE, "Access 0x%lx was granted\n", Access);
    ok(Error == ERROR_SHARING_VIOLATION, "Access 0x%lx failed with %lu\n", Access, Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static
BOOL CALLBACK
CountActivePagingFile(
    _Inout_ PVOID Context,
    _In_ PENUM_PAGE_FILE_INFORMATION Info,
    _In_ LPCWSTR Name)
{
    DWORD *Count = Context;

    if (Info->TotalSize)
        ++*Count;
    return TRUE;
}

static
VOID
CheckPagingFileDisabled(VOID)
{
    typedef BOOL (WINAPI *ENUM_PAGE_FILES)(PENUM_PAGE_FILE_CALLBACKW, PVOID);
    static const WCHAR KeyPath[] = L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management";
    WCHAR Value[2] = {0xffff, 0xffff}, Path[MAX_PATH];
    DWORD Type = 0, Size = sizeof(Value), Count = 0, Length, Attributes, Error;
    HKEY Key;
    HMODULE Psapi;
    ENUM_PAGE_FILES Enumerate;
    LONG Status;
    BOOL Result;

    Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyPath, 0, KEY_QUERY_VALUE, &Key);
    ok(Status == ERROR_SUCCESS, "Opening memory management settings returned %ld\n", Status);
    if (Status == ERROR_SUCCESS)
    {
        Status = RegQueryValueExW(Key, L"PagingFiles", NULL, &Type, (BYTE *)Value, &Size);
        RegCloseKey(Key);
        ok(Status == ERROR_SUCCESS && Type == REG_MULTI_SZ && Size == sizeof(Value) &&
           !Value[0] && !Value[1],
           "Expected an empty paging file list, got status %ld, type %lu, size %lu, values %04x %04x\n",
           Status, Type, Size, Value[0], Value[1]);
    }

    Psapi = LoadLibraryW(L"psapi.dll");
    Enumerate = Psapi ? (ENUM_PAGE_FILES)(PVOID)GetProcAddress(Psapi, "EnumPageFilesW") : NULL;
    ok(Enumerate != NULL, "EnumPageFilesW is unavailable\n");
    if (Enumerate)
    {
        Result = Enumerate(CountActivePagingFile, &Count);
        ok(Result && Count == 0, "Enumeration returned %d with %lu active paging files\n", Result, Count);
    }
    if (Psapi)
        FreeLibrary(Psapi);

    Length = GetEnvironmentVariableW(L"SystemDrive", Path, ARRAYSIZE(Path));
    ok(Length && Length < ARRAYSIZE(Path) - ARRAYSIZE(L"\\pagefile.sys"),
       "SystemDrive length %lu\n", Length);
    if (!Length || Length >= ARRAYSIZE(Path) - ARRAYSIZE(L"\\pagefile.sys"))
        return;

    wcscat(Path, L"\\pagefile.sys");
    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES && Error == ERROR_FILE_NOT_FOUND,
       "Expected %ls to be gone, got attributes 0x%lx, error %lu\n", Path, Attributes, Error);
}

START_TEST(PagingFileOpen)
{
    WIN32_FIND_DATAW FindData;
    WCHAR Path[MAX_PATH], Disabled[2];
    HANDLE Find;
    DWORD Attributes;
    DWORD Length;

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_NO_PAGING_FILE", Disabled, ARRAYSIZE(Disabled)) == 1 &&
        Disabled[0] == L'1')
    {
        CheckPagingFileDisabled();
        return;
    }

    Length = GetEnvironmentVariableW(L"SystemDrive", Path, RTL_NUMBER_OF(Path));
    ok(Length != 0 && Length < RTL_NUMBER_OF(Path) - 16, "SystemDrive length %lu\n", Length);
    if (Length == 0 || Length >= RTL_NUMBER_OF(Path) - 16)
        return;

    wcscat(Path, L"\\pagefile.sys");
    Find = FindFirstFileW(Path, &FindData);
    if (Find == INVALID_HANDLE_VALUE)
    {
        skip("No paging file at %ls\n", Path);
        return;
    }
    FindClose(Find);
    ok(FindData.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN, "Attributes 0x%lx\n", FindData.dwFileAttributes);
    ok(FindData.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM, "Attributes 0x%lx\n", FindData.dwFileAttributes);

    CheckRefused(Path, GENERIC_READ);
    CheckRefused(Path, GENERIC_WRITE);
    CheckRefused(Path, GENERIC_READ | GENERIC_WRITE);
    CheckRefused(Path, FILE_WRITE_DATA);
    CheckRefused(Path, FILE_APPEND_DATA);
    CheckRefused(Path, FILE_READ_ATTRIBUTES);
    CheckRefused(Path, 0);

    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(Path);
    ok(Attributes == INVALID_FILE_ATTRIBUTES, "GetFileAttributes returned 0x%lx\n", Attributes);
    ok(GetLastError() == ERROR_SHARING_VIOLATION, "GetFileAttributes failed with %lu\n", GetLastError());
}
