/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests of the largest size on a network share, and that everybody's other files stay open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winioctl.h>
#include <uncshare.h>

#ifndef FSCTL_SET_ZERO_DATA
#define FSCTL_SET_ZERO_DATA CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 50, METHOD_BUFFERED, FILE_WRITE_DATA)
#endif

#define FILE_BYTES   65536
#define LOCKS        3000
#define LONG_CHARS   30000

static HANDLE Other;

static
VOID
CheckOther(
    _In_z_ PCSTR After,
    _In_ DWORD Size)
{
    OVERLAPPED Overlapped = { 0 };
    BYTE Byte = 0;
    DWORD Read = 0;
    BOOL Result;

    Overlapped.Offset = 77;
    SetLastError(0xdeadbeef);
    Result = ReadFile(Other, &Byte, 1, &Read, &Overlapped);
    ok(Result && Read == 1, "%s (%lu): a file that was open before cannot be read: error %lu\n", After, Size, GetLastError());
    ok(Byte == 77, "%s (%lu): read %u\n", After, Size, Byte);
}

static
VOID
TestControl(
    _In_ HANDLE File,
    _In_ PBYTE Buffer)
{
    static const DWORD Sizes[] = { 2 * sizeof(LONGLONG), 4096, 65000, 65500, 65535, 65536 };
    PLONGLONG Range = (PLONGLONG)Buffer;
    OVERLAPPED Overlapped = { 0 };
    DWORD i, Returned, Read;
    BYTE Byte;
    BOOL Result;

    for (i = 0; i < _countof(Sizes); i++)
    {
        ZeroMemory(Buffer, Sizes[i]);
        Range[0] = 1000 + i;
        Range[1] = 1001 + i;
        SetLastError(0xdeadbeef);
        Result = DeviceIoControl(File, FSCTL_SET_ZERO_DATA, Buffer, Sizes[i], NULL, 0, &Returned, NULL);
        ok(Result, "a control request with %lu bytes: error %lu\n", Sizes[i], GetLastError());
        Overlapped.Offset = 1000 + i;
        Byte = 1;
        ok(ReadFile(File, &Byte, 1, &Read, &Overlapped) && Read == 1 && Byte == 0, "%lu bytes: read %u, error %lu\n",
           Sizes[i], Byte, GetLastError());
        CheckOther("control request", Sizes[i]);
    }
}

static
VOID
TestLocks(
    _In_z_ PCWSTR Path)
{
    HANDLE File, Second;
    OVERLAPPED Overlapped;
    DWORD i, Failed = 0;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    Second = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    for (i = 0; i < LOCKS; i++)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = i * 2;
        if (!LockFileEx(File, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &Overlapped))
            Failed++;
    }
    ok(Failed == 0, "%lu of %u locks failed\n", Failed, LOCKS);
    ok(CloseHandle(File), "CloseHandle failed: %lu\n", GetLastError());
    CheckOther("closing a file with many locks", LOCKS);

    for (i = 0; i < LOCKS; i += LOCKS - 1)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = i * 2;
        ok(LockFileEx(Second, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &Overlapped),
           "range %lu is still locked: error %lu\n", i, GetLastError());
    }
    CloseHandle(Second);
}

static
VOID
TestSecurity(
    _In_z_ PCWSTR Path)
{
    static const DWORD Bytes[] = { 4096, 65000, 65532 };
    SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY };
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    SECURITY_DESCRIPTOR Descriptor;
    WCHAR *Name, Long[MAX_PATH];
    HANDLE File;
    PSID Everyone;
    PACL Acl;
    DWORD i;

    ok(AllocateAndInitializeSid(&World, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &Everyone), "no SID\n");
    ok(InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION), "no descriptor\n");
    for (i = 0; i < _countof(Bytes); i++)
    {
        Acl = HeapAlloc(GetProcessHeap(), 0, Bytes[i]);
        ok(InitializeAcl(Acl, Bytes[i], ACL_REVISION), "InitializeAcl failed: %lu\n", GetLastError());
        while (AddAccessAllowedAce(Acl, ACL_REVISION, FILE_ALL_ACCESS, Everyone))
            ;
        ok(SetSecurityDescriptorDacl(&Descriptor, TRUE, Acl, FALSE), "no DACL\n");

        File = CreateFileW(Path, WRITE_DAC | READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "CreateFileW(WRITE_DAC) failed: %lu\n", GetLastError());
        SetLastError(NO_ERROR);
        trace("permissions of %lu bytes: %d, error %lu\n", Bytes[i], SetKernelObjectSecurity(File, DACL_SECURITY_INFORMATION, &Descriptor), GetLastError());
        CloseHandle(File);
        CheckOther("setting permissions", Bytes[i]);

        Name = HeapAlloc(GetProcessHeap(), 0, (LONG_CHARS + MAX_PATH) * sizeof(WCHAR));
        ok(UncShareRoot(Long, _countof(Long)), "no share\n");
        StringCchPrintfW(Name, MAX_PATH, L"\\\\?\\UNC%s\\", Long + 1);
        for (DWORD Length = lstrlenW(Name), End = Length + LONG_CHARS; Length < End; Length++)
        {
            Name[Length] = Length % 200 == 0 ? L'\\' : L'a';
            Name[Length + 1] = UNICODE_NULL;
        }
        Attributes.lpSecurityDescriptor = &Descriptor;
        File = CreateFileW(Name, GENERIC_WRITE, 0, &Attributes, CREATE_NEW, 0, NULL);
        ok(File == INVALID_HANDLE_VALUE, "a name of %u characters was created\n", LONG_CHARS);
        trace("a long name with permissions of %lu bytes: error %lu\n", Bytes[i], GetLastError());
        CheckOther("a long name with permissions", Bytes[i]);
        HeapFree(GetProcessHeap(), 0, Name);
        HeapFree(GetProcessHeap(), 0, Acl);
    }
    FreeSid(Everyone);
}

START_TEST(UncLargeRequest)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH], OtherPath[MAX_PATH];
    HANDLE File;
    PBYTE Buffer;
    DWORD i, Written;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        return;
    }
    ok(UncScratchPath(Path, _countof(Path), L"large"), "build the scratch path\n");
    ok(UncScratchPath(OtherPath, _countof(OtherPath), L"other"), "build the other path\n");
    Buffer = HeapAlloc(GetProcessHeap(), 0, FILE_BYTES);
    for (i = 0; i < FILE_BYTES; i++)
        Buffer[i] = (BYTE)(i % 251);

    File = CreateFileW(OtherPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE && WriteFile(File, Buffer, 4096, &Written, NULL), "no other file: %lu\n", GetLastError());
    CloseHandle(File);
    Other = CreateFileW(OtherPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (Other == INVALID_HANDLE_VALUE)
        Other = CreateFileW(OtherPath, GENERIC_READ | DELETE, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(Other != INVALID_HANDLE_VALUE, "the other file cannot be opened: %lu\n", GetLastError());
    CheckOther("the start", 0);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE && WriteFile(File, Buffer, FILE_BYTES, &Written, NULL), "no file: %lu\n", GetLastError());
    TestControl(File, Buffer);
    CloseHandle(File);
    TestLocks(Path);
    TestSecurity(Path);

    CloseHandle(Other);
    ok(DeleteFileW(Path), "DeleteFileW failed: %lu\n", GetLastError());
    HeapFree(GetProcessHeap(), 0, Buffer);
}
