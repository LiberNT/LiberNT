/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the update staging directory is restricted to SYSTEM and Administrators
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <sddl.h>
#include <aclapi.h>
#include <strsafe.h>
#include <ndk/umtypes.h>
#include <ndk/iotypes.h>
#include "../../../../base/setup/libernt/update.h"

#define PERMISSIVE_SECURITY L"D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;AU)(A;OICI;FA;;;BU)"

static WCHAR Base[MAX_PATH], Stage[MAX_PATH], Target[MAX_PATH], Payload[MAX_PATH], Staged[MAX_PATH];

static BOOL
IsAdministrator(VOID)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    BOOL Member = FALSE;

    return CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Sid, &Size) &&
           CheckTokenMembership(NULL, Sid, &Member) && Member;
}

static BOOL
CreateJunction(PCWSTR Directory, PCWSTR DosTarget)
{
    UCHAR Buffer[FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) + 2 * MAX_PATH * sizeof(WCHAR)];
    PREPARSE_DATA_BUFFER Reparse = (PREPARSE_DATA_BUFFER)Buffer;
    WCHAR NtTarget[MAX_PATH];
    USHORT TargetLength;
    DWORD Returned;
    HANDLE Handle;
    BOOL Set;

    if (FAILED(StringCchPrintfW(NtTarget, ARRAYSIZE(NtTarget), L"\\??\\%s", DosTarget)) ||
        !CreateDirectoryW(Directory, NULL))
    {
        return FALSE;
    }
    TargetLength = (USHORT)(wcslen(NtTarget) * sizeof(WCHAR));
    Handle = CreateFileW(Directory, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    ZeroMemory(Buffer, sizeof(Buffer));
    Reparse->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = TargetLength;
    Reparse->MountPointReparseBuffer.PrintNameOffset = TargetLength + sizeof(WCHAR);
    CopyMemory(Reparse->MountPointReparseBuffer.PathBuffer, NtTarget, TargetLength);
    Reparse->ReparseDataLength = (USHORT)(FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) -
                                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) +
                                          TargetLength + 2 * sizeof(WCHAR));
    Set = DeviceIoControl(Handle, FSCTL_SET_REPARSE_POINT, Reparse,
                          FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) + Reparse->ReparseDataLength,
                          NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Set;
}

static BOOL
CreateDirectoryWithSecurity(PCWSTR Path, PCWSTR Sddl)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    BOOL Created;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor, NULL))
    {
        return FALSE;
    }
    Created = CreateDirectoryW(Path, &Attributes);
    LocalFree(Attributes.lpSecurityDescriptor);
    return Created;
}

static BOOL
CreateEmptyFile(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static VOID
CheckRestricted(PCWSTR Path, BOOL Directory, PCSTR What)
{
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    ACL_SIZE_INFORMATION Size = { 0 };
    PACCESS_ALLOWED_ACE Ace;
    PSID Owner = NULL, Sid;
    PACL Dacl = NULL;
    DWORD Revision, Index, Error;
    BOOL System = FALSE, Administrators = FALSE;

    Error = GetNamedSecurityInfoW((PWSTR)Path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                  &Owner, NULL, &Dacl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "%s: security not read: %lu\n", What, Error);
    if (Error != ERROR_SUCCESS)
        return;

    ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision), "%s: no control: %lu\n", What, GetLastError());
    if (Directory)
    {
        ok((Control & SE_DACL_PROTECTED) != 0, "%s: DACL not protected, control 0x%x\n", What, Control);
        ok(Owner && IsWellKnownSid(Owner, WinBuiltinAdministratorsSid), "%s: owner is not Administrators\n", What);
    }
    ok(Dacl != NULL, "%s: NULL DACL\n", What);
    if (Dacl && GetAclInformation(Dacl, &Size, sizeof(Size), AclSizeInformation))
    {
        for (Index = 0; Index < Size.AceCount; Index++)
        {
            if (!GetAce(Dacl, Index, (PVOID*)&Ace))
            {
                ok(FALSE, "%s: ACE %lu not read\n", What, Index);
                continue;
            }
            Sid = &Ace->SidStart;
            ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE, "%s: ACE %lu has type %u\n", What, Index,
               Ace->Header.AceType);
            ok(!IsWellKnownSid(Sid, WinWorldSid), "%s: ACE %lu grants Everyone\n", What, Index);
            ok(!IsWellKnownSid(Sid, WinAuthenticatedUserSid), "%s: ACE %lu grants Authenticated Users\n", What, Index);
            ok(!IsWellKnownSid(Sid, WinBuiltinUsersSid), "%s: ACE %lu grants Users\n", What, Index);
            ok(IsWellKnownSid(Sid, WinLocalSystemSid) || IsWellKnownSid(Sid, WinBuiltinAdministratorsSid),
               "%s: ACE %lu grants a SID other than SYSTEM and Administrators\n", What, Index);
            if (Directory)
            {
                ok((Ace->Header.AceFlags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE | INHERITED_ACE)) ==
                       (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE),
                   "%s: ACE %lu has flags 0x%x\n", What, Index, Ace->Header.AceFlags);
            }
            if (Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && Ace->Mask == FILE_ALL_ACCESS)
            {
                System |= IsWellKnownSid(Sid, WinLocalSystemSid);
                Administrators |= IsWellKnownSid(Sid, WinBuiltinAdministratorsSid);
            }
        }
    }
    ok(System, "%s: SYSTEM lacks full access\n", What);
    ok(Administrators, "%s: Administrators lack full access\n", What);
    LocalFree(Descriptor);
}

static VOID
CheckCreatedStage(PCSTR What)
{
    DWORD Attributes = GetFileAttributesW(Stage);

    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(Attributes & FILE_ATTRIBUTE_REPARSE_POINT),
       "%s: staging path has attributes 0x%lx\n", What, Attributes);
    ok(IsStageDirectoryTrusted(Stage), "%s: created directory is not trusted\n", What);
    CheckRestricted(Stage, TRUE, What);
    ok(CreateEmptyFile(Staged), "%s: staged file not created: %lu\n", What, GetLastError());
    CheckRestricted(Staged, FALSE, What);
    ok(DeleteFileW(Staged), "%s: staged file not deleted: %lu\n", What, GetLastError());
}

static VOID
CleanUp(VOID)
{
    DeleteFileW(Staged);
    RemoveDirectoryW(Stage);
    DeleteFileW(Payload);
    RemoveDirectoryW(Target);
    RemoveDirectoryW(Base);
}

START_TEST(stagedir)
{
    WCHAR Temp[MAX_PATH];
    DWORD Error;

    if (!IsAdministrator())
    {
        skip("The staging directory is owned by Administrators; run the test as an administrator\n");
        return;
    }
    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) ||
        FAILED(StringCchPrintfW(Base, ARRAYSIZE(Base), L"%slntstage", Temp)) ||
        FAILED(StringCchPrintfW(Stage, ARRAYSIZE(Stage), L"%s\\%s", Base, UPDATE_STAGE_DIRECTORY)) ||
        FAILED(StringCchPrintfW(Staged, ARRAYSIZE(Staged), L"%s\\%s", Stage, UPDATE_STAGE_LOADER)) ||
        FAILED(StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\target", Base)) ||
        FAILED(StringCchPrintfW(Payload, ARRAYSIZE(Payload), L"%s\\%s", Target, UPDATE_STAGE_LOADER)))
    {
        skip("Temporary path too long\n");
        return;
    }
    CleanUp();
    if (!CreateDirectoryW(Base, NULL))
    {
        skip("%S not created: %lu\n", Base, GetLastError());
        return;
    }

    ok(!IsStageDirectoryTrusted(Stage), "missing: reported as trusted\n");
    Error = DiscardUntrustedStage(Stage);
    ok(Error == ERROR_SUCCESS, "missing: discard returned %lu\n", Error);
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_SUCCESS, "new: create returned %lu\n", Error);
    CheckCreatedStage("new");
    Error = DiscardUntrustedStage(Stage);
    ok(Error == ERROR_SUCCESS, "own: discard returned %lu\n", Error);
    ok(GetFileAttributesW(Stage) != INVALID_FILE_ATTRIBUTES, "own: trusted directory was removed\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_SUCCESS, "own: create returned %lu\n", Error);
    CheckCreatedStage("own");
    ok(RemoveDirectoryW(Stage), "own: not removed: %lu\n", GetLastError());

    ok(CreateDirectoryW(Stage, NULL), "inherited: not created: %lu\n", GetLastError());
    ok(!IsStageDirectoryTrusted(Stage), "inherited: reported as trusted\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_ALREADY_EXISTS, "inherited: create returned %lu\n", Error);
    Error = DiscardUntrustedStage(Stage);
    ok(Error == ERROR_SUCCESS, "inherited: discard returned %lu\n", Error);
    ok(GetFileAttributesW(Stage) == INVALID_FILE_ATTRIBUTES, "inherited: directory kept\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_SUCCESS, "inherited: create returned %lu\n", Error);
    CheckCreatedStage("inherited");
    ok(RemoveDirectoryW(Stage), "inherited: not removed: %lu\n", GetLastError());

    ok(CreateDirectoryWithSecurity(Stage, PERMISSIVE_SECURITY), "permissive: not created: %lu\n", GetLastError());
    ok(!IsStageDirectoryTrusted(Stage), "permissive: reported as trusted\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_ALREADY_EXISTS, "permissive: create returned %lu\n", Error);
    Error = DiscardUntrustedStage(Stage);
    ok(Error == ERROR_SUCCESS, "permissive: discard returned %lu\n", Error);
    ok(GetFileAttributesW(Stage) == INVALID_FILE_ATTRIBUTES, "permissive: directory kept\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_SUCCESS, "permissive: create returned %lu\n", Error);
    CheckCreatedStage("permissive");
    ok(RemoveDirectoryW(Stage), "permissive: not removed: %lu\n", GetLastError());

    ok(CreateDirectoryWithSecurity(Stage, PERMISSIVE_SECURITY), "planted: not created: %lu\n", GetLastError());
    ok(CreateEmptyFile(Staged), "planted: file not created: %lu\n", GetLastError());
    Error = DiscardUntrustedStage(Stage);
    ok(Error == ERROR_DIR_NOT_EMPTY, "planted: discard returned %lu\n", Error);
    ok(GetFileAttributesW(Staged) != INVALID_FILE_ATTRIBUTES, "planted: file removed\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_ALREADY_EXISTS, "planted: create returned %lu\n", Error);
    ok(DeleteFileW(Staged), "planted: file not deleted: %lu\n", GetLastError());
    ok(RemoveDirectoryW(Stage), "planted: not removed: %lu\n", GetLastError());

    Error = CreateStageDirectory(Target);
    ok(Error == ERROR_SUCCESS, "junction: target create returned %lu\n", Error);
    ok(CreateEmptyFile(Payload), "junction: payload not created: %lu\n", GetLastError());
    ok(CreateJunction(Stage, Target), "junction: not created: %lu\n", GetLastError());
    ok((GetFileAttributesW(Stage) & FILE_ATTRIBUTE_REPARSE_POINT) != 0, "junction: no reparse point\n");
    ok(!IsStageDirectoryTrusted(Stage), "junction: reported as trusted\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_ALREADY_EXISTS, "junction: create returned %lu\n", Error);
    Error = DiscardUntrustedStage(Stage);
    ok(Error == ERROR_SUCCESS, "junction: discard returned %lu\n", Error);
    ok(GetFileAttributesW(Stage) == INVALID_FILE_ATTRIBUTES, "junction: link kept\n");
    ok(GetFileAttributesW(Payload) != INVALID_FILE_ATTRIBUTES, "junction: target content removed\n");
    Error = CreateStageDirectory(Stage);
    ok(Error == ERROR_SUCCESS, "junction: create returned %lu\n", Error);
    CheckCreatedStage("junction");
    ok(GetFileAttributesW(Payload) != INVALID_FILE_ATTRIBUTES, "junction: target content removed\n");

    CleanUp();
    ok(GetFileAttributesW(Base) == INVALID_FILE_ATTRIBUTES, "%S not cleaned up\n", Base);
}
