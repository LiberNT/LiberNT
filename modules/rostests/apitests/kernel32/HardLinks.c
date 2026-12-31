/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hard link creation, file identity, sharing and name collisions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
CheckLinkError(PCWSTR Link, PCWSTR Source, DWORD Expected)
{
    BOOL Result;
    DWORD Error;

    SetLastError(42);
    Result = CreateHardLinkW(Link, Source, NULL);
    Error = GetLastError();
    ok(!Result, "Unexpected link from %S to %S\n", Link, Source);
    ok_eq_ulong(Error, Expected);
}

START_TEST(HardLinks)
{
    WCHAR Directory[MAX_PATH], Source[MAX_PATH], Alias[MAX_PATH], Temp[MAX_PATH], Root[MAX_PATH];
    WCHAR FsName[32];
    CHAR SourceA[MAX_PATH], AliasA[MAX_PATH];
    BY_HANDLE_FILE_INFORMATION First = {0}, Second = {0};
    HANDLE File;
    DWORD Size, Flags, Error;
    CHAR Bytes[4];
    BOOL Result;

    Size = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Size || Size >= ARRAYSIZE(Temp) ||
        !GetVolumePathNameW(Temp, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, FsName, ARRAYSIZE(FsName)))
    {
        ok(FALSE, "Cannot identify TEMP volume, error %lu\n", GetLastError());
        return;
    }
    if (lstrcmpiW(FsName, L"NTFS"))
    {
        skip("TEMP must be on NTFS for the hard link checks\n");
        return;
    }
    ok(Flags & FILE_SUPPORTS_HARD_LINKS, "NTFS did not advertise hard links, flags %#lx\n", Flags);
    if (FAILED(StringCchPrintfW(Directory, ARRAYSIZE(Directory), L"%slnk%lx", Temp, GetCurrentProcessId())) ||
        FAILED(StringCchPrintfW(Source, ARRAYSIZE(Source), L"%s\\original", Directory)) ||
        FAILED(StringCchPrintfW(Alias, ARRAYSIZE(Alias), L"%s\\alias", Directory)) ||
        !WideCharToMultiByte(CP_ACP, 0, Source, -1, SourceA, ARRAYSIZE(SourceA), NULL, NULL) ||
        !WideCharToMultiByte(CP_ACP, 0, Alias, -1, AliasA, ARRAYSIZE(AliasA), NULL, NULL))
    {
        skip("TEMP path cannot be represented in both encodings\n");
        return;
    }
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "Create directory failed, error %lu\n", GetLastError());
        return;
    }
    CheckLinkError(Alias, Source, ERROR_FILE_NOT_FOUND);
    CheckLinkError(Alias, Directory, ERROR_ACCESS_DENIED);
    File = CreateFileW(Source, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Create file failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    ok(WriteFile(File, "data", 4, &Size, NULL) && Size == 4, "Write failed\n");
    SetLastError(42);
    Result = CreateHardLinkA(AliasA, SourceA, NULL);
    Error = GetLastError();
    ok(Result, "Link to open file failed, error %lu\n", Error);
    ok_eq_ulong(Error, 42);
    ok(GetFileInformationByHandle(File, &First), "Query original failed\n");
    ok_eq_ulong(First.nNumberOfLinks, 2);
    CloseHandle(File);

    CheckLinkError(Source, Source, ERROR_ALREADY_EXISTS);
    CheckLinkError(Alias, Source, ERROR_ALREADY_EXISTS);
    CheckLinkError(Directory, Source, ERROR_ALREADY_EXISTS);
    CheckLinkError(L"", Source, ERROR_PATH_NOT_FOUND);
    CheckLinkError(Alias, L"", ERROR_PATH_NOT_FOUND);
    ok(DeleteFileW(Source), "Cannot remove original\n");
    File = CreateFileW(Alias, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot reopen alias, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(GetFileInformationByHandle(File, &Second), "Query alias failed\n");
        ok_eq_ulong(Second.nNumberOfLinks, 1);
        ok_eq_ulong(Second.dwVolumeSerialNumber, First.dwVolumeSerialNumber);
        ok_eq_ulong(Second.nFileIndexLow, First.nFileIndexLow);
        ok_eq_ulong(Second.nFileIndexHigh, First.nFileIndexHigh);
        ok(ReadFile(File, Bytes, sizeof(Bytes), &Size, NULL) && Size == 4 && !memcmp(Bytes, "data", 4),
           "Alias lost original contents\n");
        CloseHandle(File);
    }
    ok(DeleteFileW(Alias), "Cannot remove alias\n");
Cleanup:
    ok(RemoveDirectoryW(Directory), "Cannot remove directory\n");
}
