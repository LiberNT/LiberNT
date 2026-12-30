/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creates the update staging directory for SYSTEM and Administrators only
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <windows.h>
#include <sddl.h>
#include <aclapi.h>

#include "update.h"

#define STAGE_SECURITY  L"O:BAD:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)"
#define STAGE_SHARE     (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define STAGE_OPEN      (FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT)

static BOOL
IsStageSid(
    _In_ PSID Sid)
{
    return IsWellKnownSid(Sid, WinLocalSystemSid) || IsWellKnownSid(Sid, WinBuiltinAdministratorsSid);
}

static BOOL
IsStageHandleTrusted(
    _In_ HANDLE Handle)
{
    BY_HANDLE_FILE_INFORMATION Information;
    ACL_SIZE_INFORMATION Size = { 0 };
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR_CONTROL Control;
    PACE_HEADER Ace;
    DWORD Revision, Index;
    PSID Owner = NULL;
    PACL Dacl = NULL;
    BOOL Trusted;

    if (!GetFileInformationByHandle(Handle, &Information) ||
        (Information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) !=
            FILE_ATTRIBUTE_DIRECTORY)
    {
        return FALSE;
    }
    if (GetSecurityInfo(Handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &Owner,
                        NULL, &Dacl, NULL, &Descriptor) != ERROR_SUCCESS)
    {
        return FALSE;
    }

    Trusted = GetSecurityDescriptorControl(Descriptor, &Control, &Revision) && (Control & SE_DACL_PROTECTED) &&
              Owner && IsStageSid(Owner) && Dacl &&
              GetAclInformation(Dacl, &Size, sizeof(Size), AclSizeInformation);
    for (Index = 0; Trusted && Index < Size.AceCount; Index++)
    {
        Trusted = GetAce(Dacl, Index, (PVOID*)&Ace) && Ace->AceType == ACCESS_ALLOWED_ACE_TYPE &&
                  IsStageSid(&((PACCESS_ALLOWED_ACE)Ace)->SidStart);
    }
    LocalFree(Descriptor);
    return Trusted;
}

BOOL
IsStageDirectoryTrusted(
    _In_ PCWSTR Path)
{
    HANDLE Handle;
    BOOL Trusted;

    Handle = CreateFileW(Path, READ_CONTROL | FILE_READ_ATTRIBUTES, STAGE_SHARE, NULL, OPEN_EXISTING, STAGE_OPEN, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Trusted = IsStageHandleTrusted(Handle);
    CloseHandle(Handle);
    return Trusted;
}

DWORD
DiscardUntrustedStage(
    _In_ PCWSTR Path)
{
    FILE_DISPOSITION_INFO Disposition = { TRUE };
    HANDLE Handle;
    DWORD Error;

    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        Error = GetLastError();
        return Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : Error;
    }
    if (IsStageDirectoryTrusted(Path))
        return ERROR_SUCCESS;

    Handle = CreateFileW(Path, DELETE, STAGE_SHARE, NULL, OPEN_EXISTING, STAGE_OPEN, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return GetLastError();
    Error = SetFileInformationByHandle(Handle, FileDispositionInfo, &Disposition, sizeof(Disposition)) ?
            ERROR_SUCCESS : GetLastError();
    CloseHandle(Handle);
    return Error;
}

DWORD
CreateStageDirectory(
    _In_ PCWSTR Path)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    DWORD Error;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(STAGE_SECURITY, SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor, NULL))
    {
        return GetLastError();
    }
    Error = CreateDirectoryW(Path, &Attributes) ? ERROR_SUCCESS : GetLastError();
    LocalFree(Attributes.lpSecurityDescriptor);
    if (Error == ERROR_ALREADY_EXISTS && IsStageDirectoryTrusted(Path))
        Error = ERROR_SUCCESS;
    return Error;
}
