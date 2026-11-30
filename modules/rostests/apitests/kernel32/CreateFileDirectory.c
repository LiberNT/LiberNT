/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test CreateFileW directory creation flags
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

#define TEST_SHARES (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define TEST_FLAGS (FILE_ATTRIBUTE_DIRECTORY | FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_POSIX_SEMANTICS)

static void CleanupPath(PCWSTR Path)
{
    DWORD Attributes = GetFileAttributesW(Path);

    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return;
    if (Attributes & FILE_ATTRIBUTE_DIRECTORY)
        RemoveDirectoryW(Path);
    else
        DeleteFileW(Path);
}

static void CheckCreate(PCWSTR Root, INT Index, DWORD Disposition, DWORD Flags, BOOL ExpectDirectory)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Attributes;
    BOOL IsDirectory = FALSE;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\case%d", Root, Index);
    CleanupPath(Path);
    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, FILE_WRITE_ATTRIBUTES, TEST_SHARES, NULL, Disposition, Flags, NULL);
    ok(File != INVALID_HANDLE_VALUE, "case %d: CreateFileW failed with %lu\n", Index, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES, "case %d: GetFileAttributesW failed with %lu\n", Index, GetLastError());
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        IsDirectory = (Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    ok(IsDirectory == ExpectDirectory, "case %d: attributes %lx, expected directory %d\n", Index, Attributes, ExpectDirectory);
    CleanupPath(Path);
}

START_TEST(CreateFileDirectory)
{
    WCHAR Temp[MAX_PATH];
    WCHAR Root[MAX_PATH];

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(Root, ARRAYSIZE(Root), L"%scfdir-%lu", Temp, GetCurrentProcessId());
    RemoveDirectoryW(Root);
    ok(CreateDirectoryW(Root, NULL), "CreateDirectoryW(%S) failed with %lu\n", Root, GetLastError());

    CheckCreate(Root, 0, CREATE_NEW, TEST_FLAGS, TRUE);
    CheckCreate(Root, 1, CREATE_NEW, TEST_FLAGS & ~FILE_FLAG_POSIX_SEMANTICS, FALSE);
    CheckCreate(Root, 2, CREATE_NEW, TEST_FLAGS & ~FILE_FLAG_BACKUP_SEMANTICS, FALSE);
    CheckCreate(Root, 3, CREATE_NEW, TEST_FLAGS & ~FILE_ATTRIBUTE_DIRECTORY, FALSE);
    CheckCreate(Root, 4, CREATE_NEW, FILE_ATTRIBUTE_DIRECTORY, FALSE);
    CheckCreate(Root, 5, CREATE_ALWAYS, TEST_FLAGS, FALSE);
    CheckCreate(Root, 6, OPEN_ALWAYS, TEST_FLAGS, FALSE);

    RemoveDirectoryW(Root);
}
