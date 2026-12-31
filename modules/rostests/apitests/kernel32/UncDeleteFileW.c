/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DeleteFileW on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT.
 *   The checks are: a missing file, a directory, and files that are closed or
 *   open. A scratch file is created in the share root and deleted.
 *   The test skips when the share is read-only.
 */

#include "precomp.h"
#include <uncshare.h>

static
HANDLE
CreateScratch(
    _Out_writes_(Count) LPWSTR Path,
    _In_ DWORD Count,
    _In_z_ LPCWSTR Tag)
{
    HANDLE File;

    ok(UncScratchPath(Path, Count, Tag), "build the scratch path\n");
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", Tag, GetLastError());
    return File;
}

static
void
Test_StreamThatWasRead(void)
{
    WCHAR Path[MAX_PATH], Stream[MAX_PATH + 8];
    CHAR Byte = 'x';
    DWORD Count;
    HANDLE File;

    ok(UncScratchPath(Path, _countof(Path), L"delete-stream"), "build the scratch path\n");
    swprintf(Stream, _countof(Stream), L"%ls:s", Path);
    File = CreateFileW(Stream, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("The share has no named streams, error %lu\n", GetLastError());
        return;
    }
    ok(WriteFile(File, &Byte, 1, &Count, NULL) && Count == 1, "error %lu\n", GetLastError());
    CloseHandle(File);
    File = CreateFileW(Stream, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(ReadFile(File, &Byte, 1, &Count, NULL) && Count == 1, "error %lu\n", GetLastError());
    CloseHandle(File);

    ok(DeleteFileW(Path), "error %lu\n", GetLastError());
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "the name is not free again: error %lu\n", GetLastError());
    CloseHandle(File);
    DeleteFileW(Path);
}

START_TEST(UncDeleteFileW)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    HANDLE File;
    DWORD Error;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* a missing file is ERROR_FILE_NOT_FOUND (2) */
    ok(UncJoin(Path, _countof(Path), L"apitest-no-such-file.txt"), "build the path of a missing file\n");
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Path);
    Error = GetLastError();
    ok(Result == FALSE, "DeleteFileW(missing file) succeeded\n");
    ok(Error == ERROR_FILE_NOT_FOUND, "DeleteFileW(missing file) returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", Error);

    /* a directory is ERROR_ACCESS_DENIED (5) */
    ok(UncJoin(Path, _countof(Path), L"sub\\empty-dir"), "build the path of sub\\empty-dir\n");
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Path);
    Error = GetLastError();
    ok(Result == FALSE, "DeleteFileW(directory) succeeded\n");
    ok(Error == ERROR_ACCESS_DENIED, "DeleteFileW(directory) returned error %lu, expected ERROR_ACCESS_DENIED(5)\n", Error);

    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        return;
    }

    /* a closed file is deleted and its name is gone */
    File = CreateScratch(Path, _countof(Path), L"delete");
    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Path);
    Error = GetLastError();
    ok(Result != FALSE, "DeleteFileW(scratch) failed: %lu\n", Error);
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "GetFileAttributesW after DeleteFileW succeeded\n");
    ok(GetLastError() == ERROR_FILE_NOT_FOUND, "GetFileAttributesW after DeleteFileW returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", GetLastError());

    /* a file open without FILE_SHARE_DELETE is ERROR_SHARING_VIOLATION (32) */
    File = CreateScratch(Path, _countof(Path), L"delete-open");
    if (File == INVALID_HANDLE_VALUE)
        return;
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Path);
    Error = GetLastError();
    ok(Result == FALSE, "DeleteFileW on a file open without FILE_SHARE_DELETE succeeded\n");
    ok(Error == ERROR_SHARING_VIOLATION, "DeleteFileW on a file open without FILE_SHARE_DELETE returned error %lu, expected ERROR_SHARING_VIOLATION(32)\n", Error);
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "the file disappeared although DeleteFileW failed\n");
    CloseHandle(File);
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Path);
    ok(Result != FALSE, "DeleteFileW after closing the handle failed: %lu\n", GetLastError());

    Test_StreamThatWasRead();

    /* a file open with FILE_SHARE_DELETE can be deleted */
    ok(UncScratchPath(Path, _countof(Path), L"delete-shared"), "build the scratch path\n");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(scratch, FILE_SHARE_DELETE) failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Path);
    ok(Result != FALSE, "DeleteFileW on a file open with FILE_SHARE_DELETE failed: %lu\n", GetLastError());
    CloseHandle(File);
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "GetFileAttributesW after the shared delete succeeded\n");
    DeleteFileW(Path);
}
