/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests security propagation over trees containing reparse points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>
#include <ndk/iotypes.h>

static WCHAR TreeRoot[MAX_PATH];
static WCHAR Outside[MAX_PATH];

static
VOID
MakePath(
    _Out_writes_(MAX_PATH) PWSTR Path,
    _In_ PCWSTR Root,
    _In_ PCWSTR Name)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Root, Name);
}

static
BOOL
MakeJunction(
    _In_ PCWSTR Directory,
    _In_ PCWSTR Target)
{
    UCHAR Buffer[FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) + 2 * MAX_PATH * sizeof(WCHAR)];
    PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Buffer;
    WCHAR NtTarget[MAX_PATH + 4];
    USHORT TargetLength;
    DWORD Returned;
    HANDLE Handle;
    BOOL Ok;

    StringCchPrintfW(NtTarget, ARRAYSIZE(NtTarget), L"\\??\\%s", Target);
    TargetLength = (USHORT)(wcslen(NtTarget) * sizeof(WCHAR));

    if (!CreateDirectoryW(Directory, NULL))
        return FALSE;

    Handle = CreateFileW(Directory, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Reparse->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse->MountPointReparseBuffer.SubstituteNameOffset = 0;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = TargetLength;
    Reparse->MountPointReparseBuffer.PrintNameOffset = TargetLength + sizeof(WCHAR);
    Reparse->MountPointReparseBuffer.PrintNameLength = 0;
    RtlCopyMemory(Reparse->MountPointReparseBuffer.PathBuffer, NtTarget, TargetLength);
    Reparse->ReparseDataLength = (USHORT)(FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) -
                                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) +
                                          TargetLength + 2 * sizeof(WCHAR));
    Ok = DeviceIoControl(Handle, FSCTL_SET_REPARSE_POINT, Reparse,
                         FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) + Reparse->ReparseDataLength,
                         NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Ok;
}

static
BOOL
MakeFile(
    _In_ PCWSTR Root,
    _In_ PCWSTR Name)
{
    WCHAR Path[MAX_PATH];
    HANDLE Handle;

    MakePath(Path, Root, Name);
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(Handle);
    return TRUE;
}

static
BOOL
BuildTree(VOID)
{
    WCHAR Temp[MAX_PATH];
    WCHAR Path[MAX_PATH];
    DWORD Length;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (Length == 0 || Length >= ARRAYSIZE(Temp))
        return FALSE;
    if (Temp[Length - 1] == L'\\')
        Temp[Length - 1] = UNICODE_NULL;

    StringCchPrintfW(TreeRoot, ARRAYSIZE(TreeRoot), L"%s\\treprep-%lu", Temp, GetCurrentProcessId());
    StringCchPrintfW(Outside, ARRAYSIZE(Outside), L"%s\\treprep-%lu-outside", Temp, GetCurrentProcessId());
    if (!CreateDirectoryW(TreeRoot, NULL) || !CreateDirectoryW(Outside, NULL))
        return FALSE;
    MakePath(Path, TreeRoot, L"child");
    if (!CreateDirectoryW(Path, NULL))
        return FALSE;
    if (!MakeFile(TreeRoot, L"child\\file.txt") || !MakeFile(Outside, L"outside.txt"))
        return FALSE;

    MakePath(Path, TreeRoot, L"link");
    return MakeJunction(Path, Outside);
}

static
VOID
CleanupTree(VOID)
{
    WCHAR Path[MAX_PATH];

    MakePath(Path, TreeRoot, L"link");
    RemoveDirectoryW(Path);
    MakePath(Path, TreeRoot, L"child\\file.txt");
    DeleteFileW(Path);
    MakePath(Path, TreeRoot, L"child");
    RemoveDirectoryW(Path);
    RemoveDirectoryW(TreeRoot);
    MakePath(Path, Outside, L"outside.txt");
    DeleteFileW(Path);
    RemoveDirectoryW(Outside);
}

static
VOID
QueryDacl(
    _In_ PCWSTR Root,
    _In_opt_ PCWSTR Name,
    _Out_writes_(Chars) PWSTR Text,
    _In_ ULONG Chars)
{
    WCHAR Path[MAX_PATH];
    PSECURITY_DESCRIPTOR Sd = NULL;
    PWSTR Sddl = NULL;
    HANDLE Handle;
    DWORD Ret;

    if (Name)
        MakePath(Path, Root, Name);
    else
        StringCchCopyW(Path, ARRAYSIZE(Path), Root);

    Handle = CreateFileW(Path, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
    {
        StringCchPrintfW(Text, Chars, L"<open %lu>", GetLastError());
        return;
    }
    Ret = GetSecurityInfo(Handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL, &Sd);
    CloseHandle(Handle);
    if (Ret != ERROR_SUCCESS)
    {
        StringCchPrintfW(Text, Chars, L"<query %lu>", Ret);
        return;
    }
    if (!ConvertSecurityDescriptorToStringSecurityDescriptorW(Sd, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Sddl, NULL))
        StringCchPrintfW(Text, Chars, L"<convert %lu>", GetLastError());
    else
        StringCchCopyW(Text, Chars, Sddl);
    LocalFree(Sddl);
    LocalFree(Sd);
}

static
VOID
CheckDacl_(
    _In_ INT Line,
    _In_ PCSTR Step,
    _In_ PCWSTR Root,
    _In_opt_ PCWSTR Name,
    _In_ PCWSTR Expected)
{
    WCHAR Text[512];

    QueryDacl(Root, Name, Text, ARRAYSIZE(Text));
    ok_(__FILE__, Line)(!wcscmp(Text, Expected), "%s: %s\\%s has %s, expected %s\n", Step, wine_dbgstr_w(Root == Outside ? L"outside" : L"tree"),
                        wine_dbgstr_w(Name ? Name : L"."), wine_dbgstr_w(Text), wine_dbgstr_w(Expected));
}

static
VOID
CheckTree_(
    _In_ INT Line,
    _In_ PCSTR Step,
    _In_ PCWSTR Root,
    _In_ PCWSTR Child,
    _In_ PCWSTR File,
    _In_ PCWSTR Link)
{
    CheckDacl_(Line, Step, TreeRoot, NULL, Root);
    CheckDacl_(Line, Step, TreeRoot, L"child", Child);
    CheckDacl_(Line, Step, TreeRoot, L"child\\file.txt", File);
    CheckDacl_(Line, Step, TreeRoot, L"link", Link);
    CheckDacl_(Line, Step, Outside, NULL, L"D:PAI(A;OICI;FA;;;WD)");
    CheckDacl_(Line, Step, Outside, L"outside.txt", L"D:AI(A;ID;FA;;;WD)");
}
#define CheckTree(Step, Root, Child, File, Link) CheckTree_(__LINE__, Step, Root, Child, File, Link)

static
PACL
DaclFromString(
    _In_ PCWSTR Sddl,
    _Out_ PSECURITY_DESCRIPTOR *Sd)
{
    BOOL Present, Defaulted;
    PACL Dacl = NULL;

    *Sd = NULL;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, Sd, NULL))
        return NULL;
    if (!GetSecurityDescriptorDacl(*Sd, &Present, &Dacl, &Defaulted) || !Present)
        return NULL;
    return Dacl;
}

START_TEST(TreeSecurityReparse)
{
    PSECURITY_DESCRIPTOR Sd;
    WCHAR Path[MAX_PATH];
    PWSTR Sddl;
    HANDLE Handle;
    PACL Dacl;
    DWORD Ret;

    if (!BuildTree())
    {
        skip("could not build the junction fixture (gle %lu)\n", GetLastError());
        CleanupTree();
        return;
    }
    MakePath(Path, TreeRoot, L"link");

    Dacl = DaclFromString(L"D:P(A;OICI;FA;;;WD)", &Sd);
    ok(Dacl != NULL, "DaclFromString failed with %lu\n", GetLastError());
    Ret = SetNamedSecurityInfoW(Outside, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                NULL, NULL, Dacl, NULL);
    ok(Ret == ERROR_SUCCESS, "SetNamedSecurityInfoW(outside) returned %lu\n", Ret);
    LocalFree(Sd);

    Dacl = DaclFromString(L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)", &Sd);
    ok(Dacl != NULL, "DaclFromString failed with %lu\n", GetLastError());
    Ret = SetNamedSecurityInfoW(TreeRoot, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                NULL, NULL, Dacl, NULL);
    ok(Ret == ERROR_SUCCESS, "SetNamedSecurityInfoW returned %lu\n", Ret);
    LocalFree(Sd);
    CheckTree("SetNamedSecurityInfoW",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)",
              L"D:AI(A;ID;FA;;;SY)(A;ID;FA;;;BA)(A;ID;FA;;;AU)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)");

    Dacl = DaclFromString(L"D:(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)(A;OICI;FR;;;WD)", &Sd);
    ok(Dacl != NULL, "DaclFromString failed with %lu\n", GetLastError());
    Ret = TreeSetNamedSecurityInfoW(TreeRoot, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                    NULL, NULL, Dacl, NULL, TREE_SEC_INFO_SET, NULL, ProgressInvokeNever, NULL);
    ok(Ret == ERROR_SUCCESS, "TreeSetNamedSecurityInfoW returned %lu\n", Ret);
    LocalFree(Sd);
    CheckTree("TreeSetNamedSecurityInfoW",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)(A;OICI;FR;;;WD)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)(A;OICIID;FR;;;WD)",
              L"D:AI(A;ID;FA;;;SY)(A;ID;FA;;;BA)(A;ID;FA;;;AU)(A;ID;FR;;;WD)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)(A;OICIID;FR;;;WD)");

    Dacl = DaclFromString(L"D:(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)(A;OICI;FRFX;;;BU)", &Sd);
    ok(Dacl != NULL, "DaclFromString failed with %lu\n", GetLastError());
    Ret = TreeResetNamedSecurityInfoW(TreeRoot, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                      NULL, NULL, Dacl, NULL, FALSE, NULL, ProgressInvokeNever, NULL);
    ok(Ret == ERROR_SUCCESS, "TreeResetNamedSecurityInfoW returned %lu\n", Ret);
    LocalFree(Sd);
    CheckTree("TreeResetNamedSecurityInfoW",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)(A;OICI;0x1200a9;;;BU)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)(A;OICIID;0x1200a9;;;BU)",
              L"D:AI(A;ID;FA;;;SY)(A;ID;FA;;;BA)(A;ID;FA;;;AU)(A;ID;0x1200a9;;;BU)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)(A;OICIID;0x1200a9;;;BU)");

    Handle = CreateFileW(Path, READ_CONTROL | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    Dacl = DaclFromString(L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;AU)(A;OICI;FR;;;BA)", &Sd);
    ok(Dacl != NULL, "DaclFromString failed with %lu\n", GetLastError());
    Ret = SetSecurityInfo(Handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                          NULL, NULL, Dacl, NULL);
    ok(Ret == ERROR_SUCCESS, "SetSecurityInfo returned %lu\n", Ret);
    LocalFree(Sd);
    CloseHandle(Handle);
    CheckTree("SetSecurityInfo on the junction",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)(A;OICI;0x1200a9;;;BU)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)(A;OICIID;0x1200a9;;;BU)",
              L"D:AI(A;ID;FA;;;SY)(A;ID;FA;;;BA)(A;ID;FA;;;AU)(A;ID;0x1200a9;;;BU)",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;AU)(A;OICI;FR;;;BA)");

    Dacl = DaclFromString(L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;AU)", &Sd);
    ok(Dacl != NULL, "DaclFromString failed with %lu\n", GetLastError());
    Ret = SetNamedSecurityInfoW(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                NULL, NULL, Dacl, NULL);
    ok(Ret == ERROR_SUCCESS, "SetNamedSecurityInfoW(junction) returned %lu\n", Ret);
    LocalFree(Sd);
    CheckTree("SetNamedSecurityInfoW on the junction",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)(A;OICI;0x1200a9;;;BU)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)(A;OICIID;0x1200a9;;;BU)",
              L"D:AI(A;ID;FA;;;SY)(A;ID;FA;;;BA)(A;ID;FA;;;AU)(A;ID;0x1200a9;;;BU)",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;AU)");

    Sd = NULL;
    Sddl = NULL;
    Ret = GetNamedSecurityInfoW(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL, &Sd);
    ok(Ret == ERROR_SUCCESS, "GetNamedSecurityInfoW(junction) returned %lu\n", Ret);
    if (Ret == ERROR_SUCCESS)
    {
        ok(ConvertSecurityDescriptorToStringSecurityDescriptorW(Sd, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Sddl, NULL),
           "ConvertSecurityDescriptorToStringSecurityDescriptorW failed with %lu\n", GetLastError());
        ok(Sddl && !wcscmp(Sddl, L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;AU)"), "GetNamedSecurityInfoW(junction) returned %s\n",
           wine_dbgstr_w(Sddl));
    }
    LocalFree(Sddl);
    LocalFree(Sd);

    Dacl = DaclFromString(L"D:(A;OICI;FA;;;SY)(A;OICI;FA;;;AU)(A;OICI;FRFX;;;BA)", &Sd);
    ok(Dacl != NULL, "DaclFromString failed with %lu\n", GetLastError());
    Ret = TreeSetNamedSecurityInfoW(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                    NULL, NULL, Dacl, NULL, TREE_SEC_INFO_SET, NULL, ProgressInvokeNever, NULL);
    ok(Ret == ERROR_SUCCESS, "TreeSetNamedSecurityInfoW(junction) returned %lu\n", Ret);
    LocalFree(Sd);
    CheckTree("TreeSetNamedSecurityInfoW on the junction",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;AU)(A;OICI;0x1200a9;;;BU)",
              L"D:AI(A;OICIID;FA;;;SY)(A;OICIID;FA;;;BA)(A;OICIID;FA;;;AU)(A;OICIID;0x1200a9;;;BU)",
              L"D:AI(A;ID;FA;;;SY)(A;ID;FA;;;BA)(A;ID;FA;;;AU)(A;ID;0x1200a9;;;BU)",
              L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;AU)(A;OICI;0x1200a9;;;BA)");

    CleanupTree();
}
