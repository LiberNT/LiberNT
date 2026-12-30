/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the error of a file name whose last part holds a character no name may have
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

static const struct
{
    PCWSTR Name;
    DWORD Error;
} Leaves[] =
{
    { L"absent", ERROR_FILE_NOT_FOUND },
    { L"a\"b", ERROR_INVALID_NAME },
    { L"\"absent\"", ERROR_INVALID_NAME },
    { L"a<b", ERROR_INVALID_NAME },
    { L"a>b", ERROR_INVALID_NAME },
    { L"a*b", ERROR_INVALID_NAME },
    { L"a?b", ERROR_INVALID_NAME },
    { L"a|b", ERROR_INVALID_NAME },
    { L"a\x01" L"b", ERROR_INVALID_NAME },
    { L"a\"b\\c", ERROR_INVALID_NAME },
    { L"a<b\\c", ERROR_INVALID_NAME },
    { L"a*b\\c", ERROR_INVALID_NAME },
    { L"a|b\\c", ERROR_INVALID_NAME },
    { L"a\x01" L"b\\c", ERROR_INVALID_NAME },
    { L"absent:a\"b", ERROR_FILE_NOT_FOUND },
    { L"absent:a<b", ERROR_FILE_NOT_FOUND },
    { L"absent:a*b", ERROR_FILE_NOT_FOUND },
};

static VOID
CheckOpen(PCWSTR Path, DWORD Expected, DWORD Disposition, PCSTR Kind)
{
    HANDLE Handle;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Handle = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, Disposition, 0, NULL);
    Error = GetLastError();
    ok(Handle == INVALID_HANDLE_VALUE && Error == Expected, "%s %S: got %p, %lu, expected %lu\n",
       Kind, Path, Handle, Error, Expected);
    if (Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Handle);
}

START_TEST(InvalidLeafName)
{
    WCHAR Temp[MAX_PATH], Root[MAX_PATH], FileSystem[16], Folder[MAX_PATH], Path[MAX_PATH + 32];
    ULONG Index;
    DWORD Length;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length >= ARRAYSIZE(Temp))
    {
        ok(0, "GetTempPathW returned %lu, error %lu\n", Length, GetLastError());
        return;
    }
    if (!GetVolumePathNameW(Temp, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) ||
        _wcsicmp(FileSystem, L"NTFS") != 0)
    {
        skip("The temporary folder is not on NTFS\n");
        return;
    }
    if (!GetTempFileNameW(Temp, L"nam", 0, Folder) || !DeleteFileW(Folder) || !CreateDirectoryW(Folder, NULL))
    {
        ok(0, "No test folder, error %lu\n", GetLastError());
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Leaves); ++Index)
    {
        DWORD Attributes, Error;

        swprintf(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Leaves[Index].Name);
        SetLastError(0xdeadbeef);
        Attributes = GetFileAttributesW(Path);
        Error = GetLastError();
        ok(Attributes == INVALID_FILE_ATTRIBUTES && Error == Leaves[Index].Error,
           "Attributes of %S: got 0x%lx, %lu, expected %lu\n", Path, Attributes, Error, Leaves[Index].Error);
        CheckOpen(Path, Leaves[Index].Error, OPEN_EXISTING, "Open");
        CheckOpen(Path, Leaves[Index].Error, OPEN_EXISTING, "Second open");
        if (Leaves[Index].Error == ERROR_INVALID_NAME)
        {
            CheckOpen(Path, ERROR_INVALID_NAME, CREATE_NEW, "Create");
            CheckOpen(Path, ERROR_INVALID_NAME, OPEN_ALWAYS, "Open or create");
        }

        /* The missing folder is reported first. */
        swprintf(Path, ARRAYSIZE(Path), L"%s\\none\\%s", Folder, Leaves[Index].Name);
        CheckOpen(Path, ERROR_PATH_NOT_FOUND, OPEN_EXISTING, "Open below a missing folder");
    }

    ok(RemoveDirectoryW(Folder), "RemoveDirectoryW failed, error %lu\n", GetLastError());
}
