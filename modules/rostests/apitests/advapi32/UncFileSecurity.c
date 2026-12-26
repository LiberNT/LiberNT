/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the permissions of files and folders on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <ndk/obfuncs.h>
#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>
#include <uncshare.h>

#define ALL (OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION)

static DWORD Query(PCWSTR Path, SECURITY_INFORMATION What, PVOID Buffer, DWORD Size, DWORD *Needed)
{
    *Needed = 0xDEAD;
    SetLastError(0xDEADBEEF);
    return GetFileSecurityW(Path, What, Buffer, Size, Needed) ? 0 : GetLastError();
}

static NTSTATUS QueryHandle(PCWSTR Path, ACCESS_MASK Access, SECURITY_INFORMATION What, PVOID Buffer, ULONG Size, ULONG *Needed)
{
    HANDLE File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, NULL);
    NTSTATUS Status;

    *Needed = 0xDEAD;
    if (File == INVALID_HANDLE_VALUE)
        return (NTSTATUS)GetLastError();
    Status = NtQuerySecurityObject(File, What, Buffer, Size, Needed);
    CloseHandle(File);
    return Status;
}

#define CheckDacl(Path, Expected) CheckDacl_(__LINE__, Path, Expected)
static VOID CheckDacl_(int Line, PCWSTR Path, PCWSTR Expected)
{
    DECLSPEC_ALIGN(4) BYTE Buffer[4096];
    DWORD Needed, Error = Query(Path, DACL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Needed);
    PWSTR Text;

    ok_(__FILE__, Line)(Error == 0, "Error %lu\n", Error);
    if (Error || !ConvertSecurityDescriptorToStringSecurityDescriptorW(Buffer, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Text, NULL))
        return;
    ok_(__FILE__, Line)(!lstrcmpW(Text, Expected), "The permissions are \"%ls\"\n", Text);
    LocalFree(Text);
}

static DWORD Set(PCWSTR Path, PCWSTR Text, SECURITY_INFORMATION What)
{
    PSECURITY_DESCRIPTOR Descriptor;
    DWORD Error;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL))
        return GetLastError();
    SetLastError(0xDEADBEEF);
    Error = SetFileSecurityW(Path, What, Descriptor) ? 0 : GetLastError();
    LocalFree(Descriptor);
    return Error;
}

static BOOL HasOneEntry(PCWSTR Path)
{
    BOOL Present, Defaulted;
    DECLSPEC_ALIGN(4) BYTE Buffer[4096];
    DWORD Needed;
    PACL Acl;

    return !Query(Path, DACL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Needed) &&
           GetSecurityDescriptorDacl(Buffer, &Present, &Acl, &Defaulted) && Acl && Acl->AceCount == 1;
}

static DWORD Open(PCWSTR Path, DWORD Access)
{
    HANDLE File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    CloseHandle(File);
    return 0;
}

static VOID TestQuery(PCWSTR Path)
{
    DWORD Needed, Again, Error, Revision;
    SECURITY_DESCRIPTOR_CONTROL Control;
    DECLSPEC_ALIGN(4) BYTE Buffer[4096], Guard[4096];
    BOOL Present, Defaulted;
    NTSTATUS Status;
    PSID Sid;
    PACL Acl;

    Error = Query(Path, ALL, NULL, 0, &Needed);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "Error %lu\n", Error);
    ok(Needed > sizeof(SECURITY_DESCRIPTOR_RELATIVE) && Needed < sizeof(Buffer), "%lu bytes\n", Needed);
    if (Error != ERROR_INSUFFICIENT_BUFFER || Needed >= sizeof(Buffer))
        return;
    memset(Buffer, 0xCC, sizeof(Buffer));
    memset(Guard, 0xCC, sizeof(Guard));
    Error = Query(Path, ALL, Buffer, Needed - 1, &Again);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "Error %lu\n", Error);
    ok(Again == Needed, "%lu bytes, %lu before\n", Again, Needed);
    ok(!memcmp(Buffer, Guard, sizeof(Buffer)), "The short buffer was written\n");
    Error = Query(Path, ALL, Buffer, Needed, &Again);
    ok(Error == 0, "Error %lu\n", Error);
    ok(Again == 0, "%lu bytes\n", Again);
    ok(!memcmp(Buffer + Needed, Guard, sizeof(Buffer) - Needed), "More than the buffer was written\n");
    ok(IsValidSecurityDescriptor(Buffer), "Not valid\n");
    ok(GetSecurityDescriptorLength(Buffer) == Needed, "%lu bytes long\n", GetSecurityDescriptorLength(Buffer));
    ok(GetSecurityDescriptorControl(Buffer, &Control, &Revision) && (Control & SE_SELF_RELATIVE), "Control %x\n", Control);
    ok(GetSecurityDescriptorOwner(Buffer, &Sid, &Defaulted) && Sid && IsValidSid(Sid), "No owner\n");
    ok(GetSecurityDescriptorGroup(Buffer, &Sid, &Defaulted) && Sid && IsValidSid(Sid), "No group\n");
    ok(GetSecurityDescriptorDacl(Buffer, &Present, &Acl, &Defaulted) && Present && Acl && IsValidAcl(Acl), "No permissions\n");

    Error = Query(Path, OWNER_SECURITY_INFORMATION, NULL, 0, &Again);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "Error %lu\n", Error);
    ok(Again < Needed, "%lu bytes for the owner, %lu for all\n", Again, Needed);
    Error = Query(Path, OWNER_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Again);
    ok(Error == 0, "Error %lu\n", Error);
    ok(GetSecurityDescriptorOwner(Buffer, &Sid, &Defaulted) && Sid, "No owner\n");
    ok(GetSecurityDescriptorGroup(Buffer, &Sid, &Defaulted) && !Sid, "A group nobody asked for\n");
    ok(GetSecurityDescriptorDacl(Buffer, &Present, &Acl, &Defaulted) && !Present, "Permissions nobody asked for\n");
    Error = Query(Path, DACL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Again);
    ok(Error == 0, "Error %lu\n", Error);
    ok(GetSecurityDescriptorOwner(Buffer, &Sid, &Defaulted) && !Sid, "An owner nobody asked for\n");
    Error = Query(Path, SACL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Again);
    ok(Error == ERROR_PRIVILEGE_NOT_HELD, "Error %lu\n", Error);

    Status = QueryHandle(Path, READ_CONTROL, ALL, Buffer, sizeof(Buffer), &Again);
    ok(Status == STATUS_SUCCESS, "Status %lx\n", Status);
    ok(Again == 0, "%lu bytes\n", Again);
    Status = QueryHandle(Path, READ_CONTROL, ALL, Buffer, 8, &Again);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "Status %lx\n", Status);
    ok(Again == Needed, "%lu bytes, %lu before\n", Again, Needed);
    Status = QueryHandle(Path, READ_CONTROL, 0, Buffer, sizeof(Buffer), &Again);
    ok(Status == STATUS_SUCCESS, "Status %lx\n", Status);
    ok(Again == 0, "%lu bytes\n", Again);
    Status = QueryHandle(Path, FILE_READ_ATTRIBUTES | SYNCHRONIZE, ALL, Buffer, sizeof(Buffer), &Again);
    ok(Status == STATUS_ACCESS_DENIED, "Status %lx\n", Status);
}

static VOID TestSet(PCWSTR Path, PCWSTR Folder)
{
    static const WCHAR Everyone[] = L"D:P(A;;FA;;;WD)";
    static const WCHAR Two[] = L"D:P(A;;FA;;;BA)(A;;FA;;;WD)";
    static const WCHAR NoWrite[] = L"D:P(D;;DCLCRPCR;;;WD)(A;;FA;;;WD)";
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    PSECURITY_DESCRIPTOR Descriptor;
    PSID Owner, OwnerNow;
    WCHAR Child[MAX_PATH];
    HANDLE File;
    DWORD Error;
    PACL Acl;

    Error = Set(Path, Everyone, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION);
    ok(Error == 0, "Error %lu\n", Error);
    if (!Error && !HasOneEntry(Path))
    {
        skip("The server keeps permissions of its own kind\n");
        return;
    }
    CheckDacl(Path, Everyone);
    Error = Set(Path, Two, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION);
    ok(Error == 0, "Error %lu\n", Error);
    CheckDacl(Path, Two);
    ok(Open(Path, GENERIC_WRITE) == 0, "Not open for writing\n");
    Error = Set(Path, NoWrite, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION);
    ok(Error == 0, "Error %lu\n", Error);
    CheckDacl(Path, NoWrite);
    Error = Open(Path, GENERIC_WRITE);
    ok(Error == ERROR_ACCESS_DENIED, "Error %lu\n", Error);
    ok(Open(Path, FILE_READ_DATA) == 0, "Not open for reading\n");

    File = CreateFileW(Path, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(Everyone, SDDL_REVISION_1, &Descriptor, NULL))
    {
        NTSTATUS Status = NtSetSecurityObject(File, DACL_SECURITY_INFORMATION, Descriptor);

        ok(Status == STATUS_ACCESS_DENIED, "Status %lx\n", Status);
        CloseHandle(File);
        File = CreateFileW(Path, WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
        Status = NtSetSecurityObject(File, DACL_SECURITY_INFORMATION, Descriptor);
        ok(Status == STATUS_SUCCESS, "Status %lx\n", Status);
        Status = NtSetSecurityObject(File, OWNER_SECURITY_INFORMATION, Descriptor);
        ok(Status == STATUS_ACCESS_DENIED, "Status %lx\n", Status);
        LocalFree(Descriptor);
    }
    CloseHandle(File);
    CheckDacl(Path, Everyone);
    ok(Open(Path, GENERIC_WRITE) == 0, "Not open for writing\n");

    /* the calls of the Security page */
    Error = GetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &Owner, NULL,
                                  &Acl, NULL, &Descriptor);
    ok(Error == 0, "Error %lu\n", Error);
    if (!Error)
    {
        PSECURITY_DESCRIPTOR Now;

        ok(Acl != NULL && Acl->AceCount == 1, "Not one entry\n");
        Error = SetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, Owner, NULL, NULL, NULL);
        ok(Error == 0, "Error %lu\n", Error);
        Error = SetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, NULL,
                                      NULL, Acl, NULL);
        ok(Error == 0, "Error %lu\n", Error);
        CheckDacl(Path, L"D:PAI(A;;FA;;;WD)");
        Error = GetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &OwnerNow, NULL, NULL, NULL, &Now);
        ok(Error == 0, "Error %lu\n", Error);
        if (!Error)
        {
            ok(EqualSid(Owner, OwnerNow), "Another owner\n");
            LocalFree(Now);
        }
        LocalFree(Descriptor);
    }

    /* a folder hands its entries down */
    Error = Set(Folder, L"D:P(A;OICI;FA;;;WD)", DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION);
    ok(Error == 0, "Error %lu\n", Error);
    CheckDacl(Folder, L"D:P(A;OICI;FA;;;WD)");
    StringCchPrintfW(Child, _countof(Child), L"%s\\child.txt", Folder);
    File = CreateFileW(Child, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    CloseHandle(File);
    CheckDacl(Child, L"D:(A;;FA;;;WD)");
    ok(DeleteFileW(Child), "Error %lu\n", GetLastError());

    /* a file is born with the permissions the caller gives */
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Two, SDDL_REVISION_1, &Attributes.lpSecurityDescriptor, NULL), "No descriptor\n");
    File = CreateFileW(Child, GENERIC_WRITE, 0, &Attributes, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    CloseHandle(File);
    CheckDacl(Child, Two);
    ok(DeleteFileW(Child), "Error %lu\n", GetLastError());
    ok(CreateDirectoryW(Child, &Attributes), "Error %lu\n", GetLastError());
    CheckDacl(Child, Two);
    ok(RemoveDirectoryW(Child), "Error %lu\n", GetLastError());
    LocalFree(Attributes.lpSecurityDescriptor);
}

START_TEST(UncFileSecurity)
{
    WCHAR Root[MAX_PATH], File[MAX_PATH], Folder[MAX_PATH];
    HANDLE Handle;
    DWORD Needed, Error;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    UncScratchPath(File, _countof(File), L"sec");
    UncScratchPath(Folder, _countof(Folder), L"secdir");
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
    {
        skip("The share is read-only\n");
        return;
    }
    CloseHandle(Handle);
    ok(CreateDirectoryW(Folder, NULL), "Error %lu\n", GetLastError());

    winetest_push_context("file");
    TestQuery(File);
    winetest_pop_context();
    winetest_push_context("folder");
    TestQuery(Folder);
    winetest_pop_context();
    winetest_push_context("root");
    TestQuery(Root);
    winetest_pop_context();
    TestSet(File, Folder);

    ok(DeleteFileW(File), "Error %lu\n", GetLastError());
    ok(RemoveDirectoryW(Folder), "Error %lu\n", GetLastError());
    Error = Query(File, DACL_SECURITY_INFORMATION, NULL, 0, &Needed);
    ok(Error == ERROR_FILE_NOT_FOUND, "Error %lu\n", Error);
}
