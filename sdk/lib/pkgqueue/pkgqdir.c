/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creates download folders that only SYSTEM and Administrators can write
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <windows.h>
#include <sddl.h>
#include <aclapi.h>
#include <assert.h>
#include <libernt/pkgqueue.h>

#define PKGQ_TRUSTED_SECURITY L"O:BAD:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)"
#define PKGQ_TRUSTED_SHARE (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define PKGQ_TRUSTED_OPEN (FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT)

static BOOLEAN
PkgqTrustedSid(
    _In_ PSID Sid)
{
    return IsWellKnownSid(Sid, WinLocalSystemSid) || IsWellKnownSid(Sid, WinBuiltinAdministratorsSid);
}

static BOOLEAN
PkgqHandleTrusted(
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
    BOOLEAN Trusted;

    if (!GetFileInformationByHandle(Handle, &Information) ||
        (Information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) !=
            FILE_ATTRIBUTE_DIRECTORY)
    {
        return FALSE;
    }
    if (GetSecurityInfo(Handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &Owner, NULL,
                        &Dacl, NULL, &Descriptor) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    Trusted = GetSecurityDescriptorControl(Descriptor, &Control, &Revision) && (Control & SE_DACL_PROTECTED) &&
              Owner && PkgqTrustedSid(Owner) && Dacl && GetAclInformation(Dacl, &Size, sizeof(Size), AclSizeInformation);
    for (Index = 0; Trusted && Index < Size.AceCount; Index++)
    {
        Trusted = GetAce(Dacl, Index, (PVOID *)&Ace) && Ace->AceType == ACCESS_ALLOWED_ACE_TYPE &&
                  PkgqTrustedSid(&((PACCESS_ALLOWED_ACE)Ace)->SidStart);
    }
    LocalFree(Descriptor);
    return Trusted;
}

BOOLEAN
PkgqDirectoryTrusted(
    _In_ PCWSTR Path)
{
    HANDLE Handle;
    BOOLEAN Trusted;

    assert(Path != NULL);
    Handle = CreateFileW(Path, READ_CONTROL | FILE_READ_ATTRIBUTES, PKGQ_TRUSTED_SHARE, NULL, OPEN_EXISTING,
                         PKGQ_TRUSTED_OPEN, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Trusted = PkgqHandleTrusted(Handle);
    CloseHandle(Handle);
    return Trusted;
}

static DWORD
PkgqDiscardUntrustedDirectory(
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
    if (PkgqDirectoryTrusted(Path))
        return ERROR_SUCCESS;
    Handle = CreateFileW(Path, DELETE, PKGQ_TRUSTED_SHARE, NULL, OPEN_EXISTING, PKGQ_TRUSTED_OPEN, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return GetLastError();
    Error = SetFileInformationByHandle(Handle, FileDispositionInfo, &Disposition, sizeof(Disposition)) ? ERROR_SUCCESS
                                                                                                         : GetLastError();
    CloseHandle(Handle);
    return Error;
}

DWORD
PkgqCreateTrustedDirectory(
    _In_ PCWSTR Path)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, FALSE };
    DWORD Error;

    assert(Path != NULL);
    Error = PkgqDiscardUntrustedDirectory(Path);
    if (Error)
        return Error;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(PKGQ_TRUSTED_SECURITY, SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor, NULL))
    {
        return GetLastError();
    }
    Error = CreateDirectoryW(Path, &Attributes) ? ERROR_SUCCESS : GetLastError();
    LocalFree(Attributes.lpSecurityDescriptor);
    if (Error == ERROR_ALREADY_EXISTS && PkgqDirectoryTrusted(Path))
        Error = ERROR_SUCCESS;
    assert(Error != ERROR_SUCCESS || PkgqDirectoryTrusted(Path));
    return Error;
}

DWORD
PkgqAdoptTrustedDirectory(
    _In_ PCWSTR Path)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL, Owned;
    BY_HANDLE_FILE_INFORMATION Information;
    PSID Owner = NULL;
    HANDLE Handle;
    DWORD Error;

    assert(Path != NULL);
    Handle = CreateFileW(Path, READ_CONTROL | WRITE_DAC | FILE_READ_ATTRIBUTES, PKGQ_TRUSTED_SHARE, NULL,
                         OPEN_EXISTING, PKGQ_TRUSTED_OPEN, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return PkgqCreateTrustedDirectory(Path);
    Error = ERROR_ACCESS_DENIED;
    if (GetFileInformationByHandle(Handle, &Information) &&
        (Information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ==
            FILE_ATTRIBUTE_DIRECTORY &&
        GetSecurityInfo(Handle, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &Owner, NULL, NULL, NULL, &Owned) ==
            ERROR_SUCCESS)
    {
        if (Owner && PkgqTrustedSid(Owner) &&
            ConvertStringSecurityDescriptorToSecurityDescriptorW(PKGQ_TRUSTED_SECURITY, SDDL_REVISION_1, &Descriptor,
                                                                 NULL))
        {
            Error = SetKernelObjectSecurity(Handle, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                            Descriptor) ? ERROR_SUCCESS : GetLastError();
            LocalFree(Descriptor);
        }
        LocalFree(Owned);
    }
    if (Error == ERROR_SUCCESS && !PkgqHandleTrusted(Handle))
        Error = ERROR_ACCESS_DENIED;
    CloseHandle(Handle);
    return Error == ERROR_SUCCESS ? ERROR_SUCCESS : PkgqCreateTrustedDirectory(Path);
}
