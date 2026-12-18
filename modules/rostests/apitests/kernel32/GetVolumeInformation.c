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
    if (lstrcmpiA(Outbuf, "NTFS") == 0)
    {
        ok((Flags & FILE_SUPPORTS_POSIX_UNLINK_RENAME) != 0,
           "NTFS volume flags 0x%lx missing FILE_SUPPORTS_POSIX_UNLINK_RENAME\n", Flags);
    }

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
    if (lstrcmpiW(Outbuf, L"NTFS") == 0)
    {
        ok((Flags & FILE_SUPPORTS_POSIX_UNLINK_RENAME) != 0,
           "NTFS volume flags 0x%lx missing FILE_SUPPORTS_POSIX_UNLINK_RENAME\n", Flags);
    }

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
}

START_TEST(GetVolumeInformation)
{
    TestSecurityFlag();
    TestGetVolumeInformationW();
    TestGetVolumeInformationA();
}
