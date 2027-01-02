/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test RtlCreateSystemVolumeInformationFolder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>
#include <tlhelp32.h>

#define GOOD_DACL L"D:P(A;OICI;FA;;;SY)"
#define SECURITY_PARTS (OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION)

NTSYSAPI
NTSTATUS
NTAPI
RtlCreateSystemVolumeInformationFolder(
    _In_ PUNICODE_STRING VolumeRootPath);

static WCHAR Folder[MAX_PATH];
static WCHAR NativeRoot[MAX_PATH];

static
NTSTATUS
Create(
    _In_ PCWSTR Root)
{
    UNICODE_STRING RootU;

    RtlInitUnicodeString(&RootU, Root);
    return RtlCreateSystemVolumeInformationFolder(&RootU);
}

static
VOID
CheckSecurity_(
    _In_ ULONG Line,
    _In_ PCWSTR Expected)
{
    ULONGLONG Buffer[128];
    PWSTR String = NULL;
    DWORD Length;

    ok_(__FILE__, Line)(GetFileSecurityW(Folder, SECURITY_PARTS, Buffer, sizeof(Buffer), &Length), "Error %lu\n", GetLastError());
    ConvertSecurityDescriptorToStringSecurityDescriptorW(Buffer, SDDL_REVISION_1, SECURITY_PARTS, &String, NULL);
    ok_(__FILE__, Line)(String && !wcscmp(String, Expected), "Security %S, expected %S\n", String, Expected);
    LocalFree(String);
}
#define CheckSecurity(Expected) CheckSecurity_(__LINE__, Expected)

static
VOID
SetSecurity_(
    _In_ ULONG Line,
    _In_ PCWSTR String,
    _In_ SECURITY_INFORMATION Parts)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;

    ConvertStringSecurityDescriptorToSecurityDescriptorW(String, SDDL_REVISION_1, &Descriptor, NULL);
    ok_(__FILE__, Line)(SetFileSecurityW(Folder, Parts, Descriptor), "%S: error %lu\n", String, GetLastError());
    LocalFree(Descriptor);
}
#define SetSecurity(String, Parts) SetSecurity_(__LINE__, String, Parts)

static
VOID
TestRepairs(VOID)
{
    static const struct
    {
        PCWSTR Dacl;
        NTSTATUS Status;
        BOOLEAN Kept;
    } Tests[] =
    {
        { L"D:P(A;;FA;;;WD)", STATUS_SUCCESS, FALSE },
        { L"D:P(A;;FA;;;SY)", STATUS_SUCCESS, FALSE },
        { L"D:P(A;OI;FA;;;SY)", STATUS_SUCCESS, FALSE },
        { L"D:P(A;CI;FA;;;SY)", STATUS_SUCCESS, FALSE },
        { L"D:P(A;OICI;FA;;;BA)(D;OICI;0x2;;;SY)", STATUS_SUCCESS, FALSE },
        { L"D:P(A;OICI;FA;;;SY)(A;;FA;;;BA)", STATUS_SUCCESS, TRUE },
        { L"D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;SY)", STATUS_SUCCESS, TRUE },
        { L"D:P(A;OICINP;FA;;;SY)", STATUS_SUCCESS, TRUE },
        { L"D:P(A;OICI;FR;;;SY)", STATUS_SUCCESS, TRUE },
        { L"D:P(A;OICIIO;FA;;;SY)", STATUS_ACCESS_DENIED, TRUE },
        { L"D:P(D;OICI;FA;;;WD)(A;OICI;FA;;;SY)", STATUS_ACCESS_DENIED, TRUE },
    };
    WCHAR Expected[100];
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        SetSecurity(Tests[Index].Dacl, DACL_SECURITY_INFORMATION);
        Status = Create(NativeRoot);
        ok(Status == Tests[Index].Status, "%S: %lx\n", Tests[Index].Dacl, Status);
        wcscpy(Expected, L"O:BA");
        wcscat(Expected, Tests[Index].Kept ? Tests[Index].Dacl : GOOD_DACL);
        if (wcsstr(Expected, L"0x"))
            continue;
        CheckSecurity(Expected);
    }

    SetSecurity(GOOD_DACL, DACL_SECURITY_INFORMATION);
    SetSecurity(L"O:SY", OWNER_SECURITY_INFORMATION);
    CheckSecurity(L"O:SY" GOOD_DACL);
    ok_ntstatus(Create(NativeRoot), STATUS_SUCCESS);
    CheckSecurity(L"O:BA" GOOD_DACL);
}

static
BOOL
BecomeSystem(
    _In_ PSID System)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot, Process, Token, Copy;
    BOOL Found = FALSE, More;
    BOOLEAN Old;

    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &Old);
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    for (More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
    {
        Process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, Entry.th32ProcessID);
        if (!Process)
            continue;
        if (OpenProcessToken(Process, TOKEN_QUERY | TOKEN_DUPLICATE, &Token))
        {
            if (DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Copy))
            {
                Found = CheckTokenMembership(Copy, System, &Found) && Found && SetThreadToken(NULL, Copy);
                CloseHandle(Copy);
            }
            CloseHandle(Token);
        }
        CloseHandle(Process);
    }
    CloseHandle(Snapshot);
    return Found;
}

START_TEST(RtlSystemVolumeFolder)
{
    BYTE System[SECURITY_MAX_SID_SIZE];
    DWORD Length = sizeof(System), Flags = 0;
    WCHAR Root[MAX_PATH], Long[MAX_PATH];
    UNICODE_STRING LongU;
    BOOL IsSystem = FALSE;
    HANDLE File;

    CreateWellKnownSid(WinLocalSystemSid, NULL, System, &Length);
    CheckTokenMembership(NULL, System, &IsSystem);
    if (!IsSystem)
        IsSystem = BecomeSystem(System);
    GetWindowsDirectoryW(Root, RTL_NUMBER_OF(Root));
    Root[3] = UNICODE_NULL;
    GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, NULL, 0);
    wcscat(Root, L"lntsysvol");
    ok(CreateDirectoryW(Root, NULL), "No test directory, error %lu\n", GetLastError());
    wcscpy(Folder, Root);
    wcscat(Folder, L"\\System Volume Information");
    wcscpy(NativeRoot, L"\\??\\");
    wcscat(NativeRoot, Root);

    ok_ntstatus(Create(NativeRoot), STATUS_SUCCESS);
    Length = GetFileAttributesW(Folder);
    ok(Length != INVALID_FILE_ATTRIBUTES && (Length & 0x16) == 0x16, "Attributes %lx\n", Length);
    if (!IsSystem || !(Flags & FILE_PERSISTENT_ACLS))
    {
        skip("The security needs the system account and a volume that stores it\n");
    }
    else
    {
        CheckSecurity(L"O:BA" GOOD_DACL);
        TestRepairs();
    }
    if (IsSystem)
    {
        ok(SetFileAttributesW(Folder, FILE_ATTRIBUTE_NORMAL), "Error %lu\n", GetLastError());
        wcscat(NativeRoot, L"\\");
        ok_ntstatus(Create(NativeRoot), STATUS_SUCCESS);
        ok_hex(GetFileAttributesW(Folder) & 0x16, FILE_ATTRIBUTE_DIRECTORY);
        ok(RemoveDirectoryW(Folder), "Error %lu\n", GetLastError());

        File = CreateFileW(Folder, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
        CloseHandle(File);
        ok_ntstatus(Create(NativeRoot), STATUS_NOT_A_DIRECTORY);
        ok(DeleteFileW(Folder), "Error %lu\n", GetLastError());
        ok(RemoveDirectoryW(Root), "Error %lu\n", GetLastError());
    }

    wcscpy(Long, L"\\??\\");
    wcscat(Long, Root);
    wcscat(Long, L"\\missing");
    ok_ntstatus(Create(Long), STATUS_OBJECT_PATH_NOT_FOUND);
    ok_ntstatus(Create(L""), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_ntstatus(Create(L"relative"), STATUS_OBJECT_PATH_SYNTAX_BAD);
    LongU.Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 65520);
    LongU.Length = LongU.MaximumLength = 65520;
    ok_ntstatus(RtlCreateSystemVolumeInformationFolder(&LongU), STATUS_INVALID_PARAMETER);
    HeapFree(GetProcessHeap(), 0, LongU.Buffer);
    SetThreadToken(NULL, NULL);
}
