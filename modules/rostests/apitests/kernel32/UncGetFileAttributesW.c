/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetFileAttributesW and GetFileAttributesExW on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1a (read path)  - every check in this file: names are only looked up.
 *   The checks are: a file, the share root, a subdirectory, an empty
 *   subdirectory, a file below a subdirectory, a missing file (2), a missing
 *   directory (3), and the size and times GetFileAttributesExW reports.
 */

#include "precomp.h"
#include <uncshare.h>

START_TEST(UncGetFileAttributesW)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Data;
    DWORD Attributes, Error;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* M1a: a file is a plain file */
    ok(UncJoin(Path, _countof(Path), L"hello.txt"), "build the path of hello.txt\n");
    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES, "GetFileAttributesW(hello.txt) failed: %lu\n", GetLastError());
    ok(Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)),
       "hello.txt attributes %lx, expected a file\n", Attributes);

    /* M1a: GetFileAttributesExW reports the size and non-zero times */
    ZeroMemory(&Data, sizeof(Data));
    SetLastError(0xdeadbeef);
    Result = GetFileAttributesExW(Path, GetFileExInfoStandard, &Data);
    Error = GetLastError();
    ok(Result != FALSE, "GetFileAttributesExW(hello.txt) failed: %lu\n", Error);
    if (Result)
    {
        ok(Data.nFileSizeHigh == 0 && Data.nFileSizeLow == UNC_HELLO_SIZE, "hello.txt size %lu:%lu, expected %lu\n", Data.nFileSizeHigh, Data.nFileSizeLow, (DWORD)UNC_HELLO_SIZE);
        ok((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0, "GetFileAttributesExW(hello.txt) attributes %lx, expected a file\n", Data.dwFileAttributes);
        ok(Data.ftLastWriteTime.dwLowDateTime != 0 || Data.ftLastWriteTime.dwHighDateTime != 0, "hello.txt last write time is zero\n");
        ok(Data.ftLastAccessTime.dwLowDateTime != 0 || Data.ftLastAccessTime.dwHighDateTime != 0, "hello.txt last access time is zero\n");
    }

    ok(UncJoin(Path, _countof(Path), L"random-1m.bin"), "build the path of random-1m.bin\n");
    Result = GetFileAttributesExW(Path, GetFileExInfoStandard, &Data);
    ok(Result != FALSE, "GetFileAttributesExW(random-1m.bin) failed: %lu\n", GetLastError());
    if (Result)
        ok(Data.nFileSizeHigh == 0 && Data.nFileSizeLow == UNC_RANDOM_1M_SIZE, "random-1m.bin size %lu:%lu, expected %lu\n", Data.nFileSizeHigh, Data.nFileSizeLow, (DWORD)UNC_RANDOM_1M_SIZE);

    /* M1a: the share root, a subdirectory and an empty subdirectory are directories */
    Attributes = GetFileAttributesW(Root);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY), "share root attributes %lx, expected FILE_ATTRIBUTE_DIRECTORY (error %lu)\n", Attributes, GetLastError());

    ok(UncJoin(Path, _countof(Path), L"sub"), "build the path of sub\n");
    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY), "sub attributes %lx, expected FILE_ATTRIBUTE_DIRECTORY (error %lu)\n", Attributes, GetLastError());

    ok(UncJoin(Path, _countof(Path), L"sub\\empty-dir"), "build the path of sub\\empty-dir\n");
    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY), "sub\\empty-dir attributes %lx, expected FILE_ATTRIBUTE_DIRECTORY (error %lu)\n", Attributes, GetLastError());

    /* M1a: a file below a subdirectory */
    ok(UncJoin(Path, _countof(Path), L"sub\\note.txt"), "build the path of sub\\note.txt\n");
    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && !(Attributes & FILE_ATTRIBUTE_DIRECTORY), "sub\\note.txt attributes %lx, expected a file (error %lu)\n", Attributes, GetLastError());

    /* M1a: a missing file is ERROR_FILE_NOT_FOUND (2) */
    ok(UncJoin(Path, _countof(Path), L"apitest-no-such-file.txt"), "build the path of a missing file\n");
    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES, "GetFileAttributesW(missing file) returned %lx\n", Attributes);
    ok(Error == ERROR_FILE_NOT_FOUND, "GetFileAttributesW(missing file) returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", Error);

    /* M1a: a missing directory is ERROR_PATH_NOT_FOUND (3) */
    ok(UncJoin(Path, _countof(Path), L"apitest-no-such-dir\\hello.txt"), "build the path below a missing directory\n");
    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES, "GetFileAttributesW(below a missing directory) returned %lx\n", Attributes);
    ok(Error == ERROR_PATH_NOT_FOUND, "GetFileAttributesW(below a missing directory) returned error %lu, expected ERROR_PATH_NOT_FOUND(3)\n", Error);

    SetLastError(0xdeadbeef);
    ZeroMemory(&Data, sizeof(Data));
    Result = GetFileAttributesExW(Path, GetFileExInfoStandard, &Data);
    Error = GetLastError();
    ok(Result == FALSE, "GetFileAttributesExW(below a missing directory) succeeded\n");
    ok(Error == ERROR_PATH_NOT_FOUND, "GetFileAttributesExW(below a missing directory) returned error %lu, expected ERROR_PATH_NOT_FOUND(3)\n", Error);
}
