/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Tests for GetVolumeInformation
 * PROGRAMMER:      Pierre Schweitzer <pierre@reactos.org>
 */

#include "precomp.h"

static VOID
TestGetVolumeInformationA(VOID)
{
    BOOL Ret;
    CHAR Outbuf[MAX_PATH];
    DWORD i, MCL, Flags, Len;

    memset(Outbuf, 0xAA, MAX_PATH);
    Ret = GetVolumeInformationA("C:\\", NULL, 0, NULL, &MCL, &Flags, Outbuf, MAX_PATH);
    ok(Ret != FALSE, "GetVolumeInformationA failed: %ld\n", GetLastError());
    for (i = 0; i < MAX_PATH; ++i)
    {
        if (Outbuf[i] == 0)
        {
            break;
        }
    }
    ok(i != MAX_PATH, "String was not null terminated!\n");

    memset(Outbuf, 0xAA, MAX_PATH);
    Len = i;
    Ret = GetVolumeInformationA("C:\\", NULL, 0, NULL, &MCL, &Flags, Outbuf, Len + 1);
    ok(Ret != FALSE, "GetVolumeInformationA failed: %ld\n", GetLastError());
    for (i = 0; i < MAX_PATH; ++i)
    {
        if (Outbuf[i] == 0)
        {
            break;
        }
    }
    ok(i != MAX_PATH, "String was not null terminated!\n");
    ok(i == Len, "String was truncated\n");

    memset(Outbuf, 0xAA, MAX_PATH);
    Len = i;
    SetLastError(0xdeadbeef);
    Ret = GetVolumeInformationA("C:\\", NULL, 0, NULL, &MCL, &Flags, Outbuf, Len);
    ok(Ret != TRUE, "GetVolumeInformationA succeed\n");
    ok(GetLastError() == ERROR_BAD_LENGTH, "Expected ERROR_BAD_LENGTH error, got %ld\n", GetLastError());
    ok((UCHAR)Outbuf[0] == 0xAA, "Output buffer was written to\n");
    for (i = 0; i < MAX_PATH; ++i)
    {
        if (Outbuf[i] == 0)
        {
            break;
        }
    }
    ok(i == MAX_PATH, "String was null terminated!\n");
    for (i = 0; i < MAX_PATH; ++i)
    {
        if ((UCHAR)Outbuf[i] != 0xAA)
        {
            break;
        }
    }
    ok(i == MAX_PATH, "String was written to!\n");
}

static VOID
TestGetVolumeInformationW(VOID)
{
    BOOL Ret;
    WCHAR Outbuf[MAX_PATH];
    DWORD i, MCL, Flags, Len;

    memset(Outbuf, 0xAA, sizeof(Outbuf));
    Ret = GetVolumeInformationW(L"C:\\", NULL, 0, NULL, &MCL, &Flags, Outbuf, MAX_PATH);
    ok(Ret != FALSE, "GetVolumeInformationW failed: %ld\n", GetLastError());
    for (i = 0; i < MAX_PATH; ++i)
    {
        if (Outbuf[i] == 0)
        {
            break;
        }
    }
    ok(i != MAX_PATH, "String was not null terminated!\n");

    memset(Outbuf, 0xAA, sizeof(Outbuf));
    Len = i;
    Ret = GetVolumeInformationW(L"C:\\", NULL, 0, NULL, &MCL, &Flags, Outbuf, Len + 1);
    ok(Ret != FALSE, "GetVolumeInformationW failed: %ld\n", GetLastError());
    for (i = 0; i < MAX_PATH; ++i)
    {
        if (Outbuf[i] == 0)
        {
            break;
        }
    }
    ok(i != MAX_PATH, "String was not null terminated!\n");
    ok(i == Len, "String was truncated\n");

    memset(Outbuf, 0xAA, sizeof(Outbuf));
    Len = i;
    SetLastError(0xdeadbeef);
    Ret = GetVolumeInformationW(L"C:\\", NULL, 0, NULL, &MCL, &Flags, Outbuf, Len);
    ok(Ret != TRUE, "GetVolumeInformationW succeed\n");
    ok(GetLastError() == ERROR_BAD_LENGTH, "Expected ERROR_BAD_LENGTH error, got %ld\n", GetLastError());
    ok(Outbuf[0] != 0xAA, "Output buffer was not written to\n");
    for (i = 0; i < MAX_PATH; ++i)
    {
        if (Outbuf[i] == 0)
        {
            break;
        }
    }
    ok(i == MAX_PATH, "String was null terminated!\n");
    ok(i >= Len, "Buffer has not been overrun\n");
}

static VOID
TestSecurityFlag(VOID)
{
    WCHAR System[MAX_PATH], Root[MAX_PATH], FileSystem[MAX_PATH + 1];
    DWORD Flags = 0;
    UINT Length;
    BOOL Ret;

    Length = GetSystemDirectoryW(System, ARRAYSIZE(System));
    ok(Length != 0 && Length < ARRAYSIZE(System), "GetSystemDirectoryW returned %u: %ld\n", Length, GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(System))
        return;
    Ret = GetVolumePathNameW(System, Root, ARRAYSIZE(Root));
    ok(Ret != FALSE, "GetVolumePathNameW failed: %ld\n", GetLastError());
    if (!Ret)
        return;
    Ret = GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, FileSystem, ARRAYSIZE(FileSystem));
    ok(Ret != FALSE, "GetVolumeInformationW failed: %ld\n", GetLastError());
    if (!Ret)
        return;
    if (wcscmp(FileSystem, L"NTFS"))
    {
        skip("the system volume is %ls\n", FileSystem);
        return;
    }
    ok((Flags & FILE_PERSISTENT_ACLS) != 0, "got flags 0x%lx\n", Flags);
    ok((Flags & FILE_SUPPORTS_POSIX_UNLINK_RENAME) != 0, "got flags 0x%lx\n", Flags);
}

static VOID
TestPosixUnlink(VOID)
{
    static const char Data[] = "posix";
    WCHAR Temp[MAX_PATH], Path[MAX_PATH], Root[MAX_PATH], FileSystem[MAX_PATH + 1];
    FILE_DISPOSITION_INFO_EX Info;
    HANDLE First, Second, Again;
    DWORD Flags = 0, Done, Attributes, Error;
    char Buffer[sizeof(Data)];
    BOOL Ret;

    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) || !GetVolumePathNameW(Temp, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, FileSystem, ARRAYSIZE(FileSystem)))
    {
        skip("no volume for the temporary directory: %lu\n", GetLastError());
        return;
    }
    if (wcscmp(FileSystem, L"NTFS"))
    {
        skip("the temporary directory is on a %ls volume\n", FileSystem);
        return;
    }
    ok(GetTempFileNameW(Temp, L"pux", 0, Path) != 0, "GetTempFileNameW failed: %lu\n", GetLastError());
    First = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_READONLY, NULL);
    ok(First != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (First == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(First, Data, sizeof(Data), &Done, NULL) && Done == sizeof(Data), "WriteFile failed: %lu\n", GetLastError());
    Second = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         0, NULL);
    ok(Second != INVALID_HANDLE_VALUE, "second CreateFileW failed: %lu\n", GetLastError());

    Info.Flags = FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
                 FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE;
    Ret = SetFileInformationByHandle(First, FileDispositionInfoEx, &Info, sizeof(Info));
    ok(Ret != FALSE, "POSIX delete of a read-only file failed: %lu\n", GetLastError());
    CloseHandle(First);

    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES && Error == ERROR_FILE_NOT_FOUND,
       "the name is still there while another handle is open: 0x%lx, %lu\n", Attributes, Error);
    Again = CreateFileW(Path, GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(Again != INVALID_HANDLE_VALUE, "the name could not be reused: %lu\n", GetLastError());
    if (Again != INVALID_HANDLE_VALUE)
        CloseHandle(Again);
    if (Second != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(Buffer, sizeof(Buffer));
        ok(ReadFile(Second, Buffer, sizeof(Buffer), &Done, NULL) && Done == sizeof(Data) && !memcmp(Buffer, Data, sizeof(Data)),
           "the open handle no longer reads the data: %lu, %lu\n", GetLastError(), Done);
        CloseHandle(Second);
    }
    if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
    {
        SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(Path);
    }
}

START_TEST(GetVolumeInformation)
{
    TestSecurityFlag();
    TestPosixUnlink();
    TestGetVolumeInformationW();
    TestGetVolumeInformationA();
}
