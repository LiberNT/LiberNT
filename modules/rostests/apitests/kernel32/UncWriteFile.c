/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WriteFile and SetEndOfFile on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   lane A (M1b, write path) - every check in this file. The file is created
 *   in the share root, written, truncated, extended past the end, read back
 *   and deleted. The test skips when the share is read-only.
 */

#include "precomp.h"
#include <uncshare.h>

#define PATTERN_SIZE 4096

static
BYTE
Pattern(
    _In_ DWORD Index)
{
    return (BYTE)(Index * 7 + 3);
}

START_TEST(UncWriteFile)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    BYTE Buffer[PATTERN_SIZE];
    HANDLE File;
    BY_HANDLE_FILE_INFORMATION Information;
    LARGE_INTEGER Position;
    DWORD Written, Read, Error, i;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        return;
    }

    ok(UncScratchPath(Path, _countof(Path), L"write"), "build the scratch path\n");
    for (i = 0; i < PATTERN_SIZE; i++)
        Buffer[i] = Pattern(i);

    /* lane A: CREATE_ALWAYS makes an empty file */
    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(CREATE_ALWAYS) failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ZeroMemory(&Information, sizeof(Information));
    Result = GetFileInformationByHandle(File, &Information);
    ok(Result != FALSE, "GetFileInformationByHandle(new file) failed: %lu\n", GetLastError());
    if (Result)
        ok(Information.nFileSizeHigh == 0 && Information.nFileSizeLow == 0, "new file size %lu:%lu, expected 0\n", Information.nFileSizeHigh, Information.nFileSizeLow);

    /* lane A: a 4 KiB write */
    Written = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = WriteFile(File, Buffer, PATTERN_SIZE, &Written, NULL);
    Error = GetLastError();
    ok(Result != FALSE, "WriteFile failed: %lu\n", Error);
    ok(Written == PATTERN_SIZE, "WriteFile wrote %lu, expected %lu\n", Written, (DWORD)PATTERN_SIZE);

    /* lane A: the size follows the write */
    ZeroMemory(&Information, sizeof(Information));
    Result = GetFileInformationByHandle(File, &Information);
    ok(Result != FALSE, "GetFileInformationByHandle(after write) failed: %lu\n", GetLastError());
    if (Result)
        ok(Information.nFileSizeLow == PATTERN_SIZE, "size after the write %lu:%lu, expected %lu\n", Information.nFileSizeHigh, Information.nFileSizeLow, (DWORD)PATTERN_SIZE);

    /* lane A: read the written bytes back through the same handle */
    Position.QuadPart = 0;
    Result = SetFilePointerEx(File, Position, NULL, FILE_BEGIN);
    ok(Result != FALSE, "SetFilePointerEx(0) failed: %lu\n", GetLastError());
    memset(Buffer, 0xAA, PATTERN_SIZE);
    Read = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Result = ReadFile(File, Buffer, PATTERN_SIZE, &Read, NULL);
    Error = GetLastError();
    ok(Result != FALSE, "ReadFile after WriteFile failed: %lu\n", Error);
    ok(Read == PATTERN_SIZE, "ReadFile after WriteFile read %lu, expected %lu\n", Read, (DWORD)PATTERN_SIZE);
    for (i = 0; i < PATTERN_SIZE; i++)
    {
        if (Buffer[i] != Pattern(i))
            break;
    }
    ok(i == PATTERN_SIZE, "read-back differs from the written pattern at byte %lu\n", i);

    /* lane A: SetEndOfFile at the current position truncates to 100 bytes */
    Position.QuadPart = 100;
    Result = SetFilePointerEx(File, Position, NULL, FILE_BEGIN);
    ok(Result != FALSE, "SetFilePointerEx(100) failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = SetEndOfFile(File);
    Error = GetLastError();
    ok(Result != FALSE, "SetEndOfFile failed: %lu\n", Error);
    ZeroMemory(&Information, sizeof(Information));
    Result = GetFileInformationByHandle(File, &Information);
    ok(Result != FALSE, "GetFileInformationByHandle(after SetEndOfFile) failed: %lu\n", GetLastError());
    if (Result)
        ok(Information.nFileSizeHigh == 0 && Information.nFileSizeLow == 100, "size after SetEndOfFile %lu:%lu, expected 100\n", Information.nFileSizeHigh, Information.nFileSizeLow);

    /* lane A: the kept bytes are the first 100 of the pattern */
    Position.QuadPart = 0;
    ok(SetFilePointerEx(File, Position, NULL, FILE_BEGIN) != FALSE, "SetFilePointerEx(0) failed: %lu\n", GetLastError());
    memset(Buffer, 0xAA, PATTERN_SIZE);
    Read = 0;
    Result = ReadFile(File, Buffer, PATTERN_SIZE, &Read, NULL);
    ok(Result != FALSE && Read == 100, "ReadFile after SetEndOfFile: result %d, read %lu, expected 100\n", Result, Read);
    for (i = 0; i < 100; i++)
    {
        if (Buffer[i] != Pattern(i))
            break;
    }
    ok(i == 100, "the kept bytes differ from the pattern at byte %lu\n", i);

    /* lane A: a write past the end of file extends it with zeros in between */
    Position.QuadPart = 1000;
    Result = SetFilePointerEx(File, Position, NULL, FILE_BEGIN);
    ok(Result != FALSE, "SetFilePointerEx(1000) failed: %lu\n", GetLastError());
    Written = 0;
    Result = WriteFile(File, Buffer, 10, &Written, NULL);
    ok(Result != FALSE && Written == 10, "WriteFile past the end of file: result %d, written %lu, expected 10\n", Result, Written);
    ZeroMemory(&Information, sizeof(Information));
    GetFileInformationByHandle(File, &Information);
    ok(Information.nFileSizeHigh == 0 && Information.nFileSizeLow == 1010, "size after the write past the end %lu:%lu, expected 1010\n", Information.nFileSizeHigh, Information.nFileSizeLow);

    Position.QuadPart = 0;
    ok(SetFilePointerEx(File, Position, NULL, FILE_BEGIN) != FALSE, "SetFilePointerEx(0) failed: %lu\n", GetLastError());
    memset(Buffer, 0xAA, PATTERN_SIZE);
    Read = 0;
    Result = ReadFile(File, Buffer, PATTERN_SIZE, &Read, NULL);
    ok(Result != FALSE && Read == 1010, "ReadFile of the extended file: result %d, read %lu, expected 1010\n", Result, Read);
    for (i = 100; i < 1000; i++)
    {
        if (Buffer[i] != 0)
            break;
    }
    ok(i == 1000, "the gap past the old end of file is not zero-filled at byte %lu\n", i);
    for (i = 1000; i < 1010; i++)
    {
        if (Buffer[i] != Pattern(i - 1000))
            break;
    }
    ok(i == 1010, "the bytes written past the end differ at byte %lu\n", i);

    /* lane A: a write of zero bytes is a no-op */
    Written = 0xdeadbeef;
    Result = WriteFile(File, Buffer, 0, &Written, NULL);
    ok(Result != FALSE && Written == 0, "WriteFile of zero bytes: result %d, written %lu, expected 0\n", Result, Written);

    /* lane A: CREATE_ALWAYS on the existing name truncates it */
    CloseHandle(File);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(CREATE_ALWAYS, existing) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Information, sizeof(Information));
        GetFileInformationByHandle(File, &Information);
        ok(Information.nFileSizeHigh == 0 && Information.nFileSizeLow == 0, "size after CREATE_ALWAYS %lu:%lu, expected 0\n", Information.nFileSizeHigh, Information.nFileSizeLow);

        /* lane A: CREATE_NEW on the existing name is ERROR_FILE_EXISTS */
        SetLastError(0xdeadbeef);
        CloseHandle(File);
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        Error = (File == INVALID_HANDLE_VALUE) ? GetLastError() : 0;
        ok(File == INVALID_HANDLE_VALUE, "CreateFileW(CREATE_NEW, existing) succeeded\n");
        ok(Error == ERROR_FILE_EXISTS, "CreateFileW(CREATE_NEW, existing) returned error %lu, expected ERROR_FILE_EXISTS(80)\n", Error);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }

    /* lane A: the file is gone after DeleteFileW */
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Path);
    Error = GetLastError();
    ok(Result != FALSE, "DeleteFileW(scratch) failed: %lu\n", Error);
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "GetFileAttributesW after DeleteFileW succeeded\n");
}
