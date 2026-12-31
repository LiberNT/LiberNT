/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for GetFileSize
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void TestFailure(HANDLE handle)
{
    DWORD high, size;

    SetLastError(0xdeadbeef);
    size = GetFileSize(handle, NULL);
    ok_eq_ulong(size, INVALID_FILE_SIZE);
    ok_eq_ulong(GetLastError(), ERROR_INVALID_HANDLE);

    high = 0x5a5a5a5a;
    SetLastError(0xdeadbeef);
    size = GetFileSize(handle, &high);
    ok_eq_ulong(size, INVALID_FILE_SIZE);
    ok_eq_ulong(GetLastError(), ERROR_INVALID_HANDLE);
    ok_eq_ulong(high, 0x5a5a5a5aUL);
}

static void TestFile(void)
{
    static const BYTE data[] = { 1, 2, 3 };
    WCHAR directory[MAX_PATH], path[MAX_PATH];
    DWORD high, size, written = 0;
    HANDLE file;

    ok(GetTempPathW(ARRAYSIZE(directory), directory) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    ok(GetTempFileNameW(directory, L"gfs", 0, path) != 0, "GetTempFileNameW failed: %lu\n", GetLastError());
    file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(path);
        return;
    }
    ok(WriteFile(file, data, sizeof(data), &written, NULL), "WriteFile failed: %lu\n", GetLastError());
    ok_eq_ulong(written, (DWORD)sizeof(data));

    high = 0x5a5a5a5a;
    SetLastError(0xdeadbeef);
    size = GetFileSize(file, &high);
    ok_eq_ulong(size, (DWORD)sizeof(data));
    ok_eq_ulong(high, 0UL);
    ok_eq_ulong(GetLastError(), 0xdeadbeefUL);

    SetLastError(0xdeadbeef);
    size = GetFileSize(file, NULL);
    ok_eq_ulong(size, (DWORD)sizeof(data));
    ok_eq_ulong(GetLastError(), 0xdeadbeefUL);
    CloseHandle(file);
}

START_TEST(GetFileSize)
{
    HANDLE event;

    TestFailure(NULL);
    event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(event != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (event)
    {
        TestFailure(event);
        CloseHandle(event);
    }
    TestFile();
}
