/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test reading the files of a drive the Remote Desktop client redirects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <winpr/stream.h>
#include "drive_file.h"

static const BYTE Data[] = { 'a', 'b', 'c' };
static const LONGLONG FourGiB = 0x100000000LL;
static const UINT64 LastWrite = 133564032000000000ULL;
static const UINT64 Change = 133564896000000000ULL;

static BOOL CreateDataFile(const WCHAR *path, LONGLONG offset)
{
    LARGE_INTEGER position;
    DWORD returned, error, written = 0;
    BOOL result;
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    result = !offset || DeviceIoControl(file, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &returned, NULL);
    if (result)
    {
        position.QuadPart = offset;
        result = SetFilePointerEx(file, position, NULL, FILE_BEGIN) &&
                 WriteFile(file, Data, sizeof(Data), &written, NULL) && written == sizeof(Data);
        error = result ? ERROR_SUCCESS : GetLastError();
        ok(result || (offset && error == ERROR_DISK_FULL), "Writing %ls at %I64d failed: %lu\n", path, offset, error);
    }
    CloseHandle(file);
    return result;
}

static DRIVE_FILE *OpenDriveFile(const WCHAR *base, const WCHAR *name, UINT32 access)
{
    DRIVE_FILE *file = drive_file_new(base, name, (UINT32)wcslen(name), 1, access, FILE_OPEN,
                                      FILE_NON_DIRECTORY_FILE, 0, FILE_SHARE_READ);
    ok(file != NULL, "drive_file_new failed for %ls: %lu\n", name, GetLastError());
    return file;
}

static void ExpectRead(DRIVE_FILE *file, UINT64 offset, UINT32 length, const BYTE *expected, UINT32 count)
{
    wStream *s = Stream_New(NULL, 16);
    UINT32 read = length;
    BOOL result;
    ok(s != NULL, "Stream_New failed\n");
    if (!s)
        return;
    SetLastError(0xdeadbeef);
    result = drive_file_read(file, s, offset, &read);
    ok(result, "Reading %u bytes at %I64u failed: %lu\n", length, offset, GetLastError());
    ok(read == count, "Reading %u bytes at %I64u returned %u bytes, expected %u\n", length, offset, read, count);
    if (result && read == count)
        ok(!memcmp(Stream_Pointer(s), expected, count), "Reading at %I64u returned other data\n", offset);
    Stream_Free(s, TRUE);
}

static void TestSmallFile(const WCHAR *base, const WCHAR *path)
{
    DRIVE_FILE *file;
    if (!CreateDataFile(path, 0))
        return;
    file = OpenDriveFile(base, L"small.bin", GENERIC_READ);
    if (file)
    {
        ExpectRead(file, 0, 16, Data, sizeof(Data));
        ExpectRead(file, 1, 16, Data + 1, sizeof(Data) - 1);
        ExpectRead(file, 1, 1, Data + 1, 1);
        ExpectRead(file, sizeof(Data), 16, NULL, 0);
        ExpectRead(file, 10, 4, NULL, 0);
        drive_file_free(file);
    }
    DeleteFileW(path);
}

static void TestLargeFile(const WCHAR *base, const WCHAR *path)
{
    DRIVE_FILE *file;
    if (!CreateDataFile(path, FourGiB))
    {
        skip("The file system of %ls does not hold a sparse file of 4 GiB\n", base);
        DeleteFileW(path);
        return;
    }
    file = OpenDriveFile(base, L"large.bin", GENERIC_READ);
    if (file)
    {
        ExpectRead(file, (UINT64)FourGiB, 16, Data, sizeof(Data));
        ExpectRead(file, (UINT64)FourGiB + 2, 16, Data + 2, 1);
        drive_file_free(file);
    }
    DeleteFileW(path);
}

static void TestBasicInformation(const WCHAR *base, const WCHAR *path)
{
    DRIVE_FILE *file;
    wStream *s;
    HANDLE handle;
    FILETIME written = { 0 };
    UINT64 time;
    BOOL result;
    if (!CreateDataFile(path, 0))
        return;
    file = OpenDriveFile(base, L"basic.bin", GENERIC_READ | GENERIC_WRITE);
    s = Stream_New(NULL, 36);
    ok(s != NULL, "Stream_New failed\n");
    if (file && s)
    {
        Stream_Write_UINT64(s, 0);
        Stream_Write_UINT64(s, 0);
        Stream_Write_UINT64(s, LastWrite);
        Stream_Write_UINT64(s, Change);
        Stream_Write_UINT32(s, FILE_ATTRIBUTE_ARCHIVE);
        Stream_SetPosition(s, 0);
        result = drive_file_set_information(file, FileBasicInformation, 36, s);
        ok(result, "Setting the basic information failed: %lu\n", GetLastError());
    }
    if (s)
        Stream_Free(s, TRUE);
    if (file)
        drive_file_free(file);
    handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(handle != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (handle != INVALID_HANDLE_VALUE)
    {
        ok(GetFileTime(handle, NULL, NULL, &written), "GetFileTime failed: %lu\n", GetLastError());
        time = ((UINT64)written.dwHighDateTime << 32) | written.dwLowDateTime;
        ok(time == LastWrite, "LastWriteTime is %I64u, expected %I64u\n", time, LastWrite);
        CloseHandle(handle);
    }
    DeleteFileW(path);
}

START_TEST(ClientDriveFile)
{
    WCHAR base[MAX_PATH], path[MAX_PATH];
    DWORD length = GetTempPathW(ARRAYSIZE(base), base);
    ok(length > 0 && length < ARRAYSIZE(base), "GetTempPathW failed: %lu\n", GetLastError());
    if (!length || length >= ARRAYSIZE(base))
        return;
    _snwprintf(base + length, ARRAYSIZE(base) - length, L"rdpclient-drive-%lu", GetCurrentProcessId());
    base[ARRAYSIZE(base) - 1] = L'\0';
    ok(CreateDirectoryW(base, NULL), "CreateDirectoryW failed for %ls: %lu\n", base, GetLastError());

    _snwprintf(path, ARRAYSIZE(path), L"%ls\\small.bin", base);
    path[ARRAYSIZE(path) - 1] = L'\0';
    TestSmallFile(base, path);
    _snwprintf(path, ARRAYSIZE(path), L"%ls\\large.bin", base);
    path[ARRAYSIZE(path) - 1] = L'\0';
    TestLargeFile(base, path);
    _snwprintf(path, ARRAYSIZE(path), L"%ls\\basic.bin", base);
    path[ARRAYSIZE(path) - 1] = L'\0';
    TestBasicInformation(base, path);
    ok(RemoveDirectoryW(base), "RemoveDirectoryW failed for %ls: %lu\n", base, GetLastError());
}
