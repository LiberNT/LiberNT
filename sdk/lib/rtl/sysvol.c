/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * PURPOSE:         Boot Data implementation
 * FILE:            lib/rtl/bootdata.c
 * PROGRAMMERS:
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <rtl.h>
#define NDEBUG
#include <debug.h>

#define TAG_SYSVOL 'loVS'
#define RTLP_FOLDER_ACCESS (READ_CONTROL | WRITE_DAC | SYNCHRONIZE)
#define RTLP_FOLDER_ACE_FLAGS (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)

typedef struct _RTLP_FOLDER_SECURITY
{
    SECURITY_DESCRIPTOR Descriptor;
    union
    {
        ACL Dacl;
        UCHAR DaclBuffer[sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + SECURITY_MAX_SID_SIZE];
    };
    union
    {
        SID System;
        UCHAR SystemBuffer[SECURITY_MAX_SID_SIZE];
    };
    union
    {
        SID Administrators;
        UCHAR AdministratorsBuffer[SECURITY_MAX_SID_SIZE];
    };
} RTLP_FOLDER_SECURITY, *PRTLP_FOLDER_SECURITY;

static
NTSTATUS
RtlpBuildFolderSecurity(
    _Out_ PRTLP_FOLDER_SECURITY Security)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    NTSTATUS Status;

    RtlInitializeSid(&Security->System, &NtAuthority, 1);
    *RtlSubAuthoritySid(&Security->System, 0) = SECURITY_LOCAL_SYSTEM_RID;
    RtlInitializeSid(&Security->Administrators, &NtAuthority, 2);
    *RtlSubAuthoritySid(&Security->Administrators, 0) = SECURITY_BUILTIN_DOMAIN_RID;
    *RtlSubAuthoritySid(&Security->Administrators, 1) = DOMAIN_ALIAS_RID_ADMINS;

    Status = RtlCreateAcl(&Security->Dacl, sizeof(Security->DaclBuffer), ACL_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAceEx(&Security->Dacl, ACL_REVISION, RTLP_FOLDER_ACE_FLAGS, FILE_ALL_ACCESS, &Security->System);
    if (NT_SUCCESS(Status))
        Status = RtlCreateSecurityDescriptor(&Security->Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(&Security->Descriptor, TRUE, &Security->Dacl, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetOwnerSecurityDescriptor(&Security->Descriptor, &Security->Administrators, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetControlSecurityDescriptor(&Security->Descriptor, SE_DACL_PROTECTED, SE_DACL_PROTECTED);
    ASSERT(NT_SUCCESS(Status));
    return Status;
}

static
NTSTATUS
RtlpBuildFolderPath(
    _In_ PUNICODE_STRING VolumeRootPath,
    _Out_ PUNICODE_STRING Path)
{
    static const UNICODE_STRING Folder = RTL_CONSTANT_STRING(L"\\System Volume Information");
    UNICODE_STRING Root = *VolumeRootPath, Name = Folder;

    if (Root.Length >= sizeof(WCHAR) && Root.Buffer[Root.Length / sizeof(WCHAR) - 1] == L'\\')
        Root.Length -= sizeof(WCHAR);
    if (Root.Length == 0)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if ((ULONG)Root.Length + Name.Length > UNICODE_STRING_MAX_BYTES - sizeof(UNICODE_NULL))
        return STATUS_INVALID_PARAMETER;

    Path->Length = 0;
    Path->MaximumLength = Root.Length + Name.Length;
    Path->Buffer = RtlpAllocateMemory(Path->MaximumLength, TAG_SYSVOL);
    if (Path->Buffer == NULL)
        return STATUS_NO_MEMORY;
    RtlAppendUnicodeStringToString(Path, &Root);
    RtlAppendUnicodeStringToString(Path, &Name);
    return STATUS_SUCCESS;
}

static
BOOLEAN
RtlpFolderDaclIsFine(
    _In_ PSECURITY_DESCRIPTOR Descriptor,
    _In_ PSID System)
{
    SECURITY_DESCRIPTOR_CONTROL Control;
    BOOLEAN Present, Defaulted;
    PACCESS_ALLOWED_ACE Ace;
    ULONG Revision, Index;
    PACL Dacl;

    if (!NT_SUCCESS(RtlGetControlSecurityDescriptor(Descriptor, &Control, &Revision)) || !(Control & SE_DACL_PROTECTED) ||
        !NT_SUCCESS(RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Dacl, &Defaulted)) || !Present || Dacl == NULL)
    {
        return FALSE;
    }

    for (Index = 0; NT_SUCCESS(RtlGetAce(Dacl, Index, (PVOID *)&Ace)); Index++)
    {
        if (Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
            (Ace->Header.AceFlags & RTLP_FOLDER_ACE_FLAGS) == RTLP_FOLDER_ACE_FLAGS &&
            RtlEqualSid(&Ace->SidStart, System))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
NTSTATUS
RtlpReadFolderSecurity(
    _In_ HANDLE Folder,
    _Outptr_ PSECURITY_DESCRIPTOR *Descriptor)
{
    const SECURITY_INFORMATION Information = OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR Buffer = NULL;
    ULONG Size = 0;
    NTSTATUS Status;

    while ((Status = ZwQuerySecurityObject(Folder, Information, Buffer, Size, &Size)) == STATUS_BUFFER_TOO_SMALL)
    {
        if (Buffer != NULL)
            RtlpFreeMemory(Buffer, TAG_SYSVOL);
        Buffer = RtlpAllocateMemory(Size, TAG_SYSVOL);
        if (Buffer == NULL)
            return STATUS_NO_MEMORY;
    }
    if (!NT_SUCCESS(Status) && Buffer != NULL)
    {
        RtlpFreeMemory(Buffer, TAG_SYSVOL);
        Buffer = NULL;
    }
    *Descriptor = Buffer;
    return Status;
}

static
NTSTATUS
RtlpSetFolderOwner(
    _In_ HANDLE Folder,
    _In_ PSECURITY_DESCRIPTOR Descriptor)
{
    static const UNICODE_STRING Itself = { 0, 0, NULL };
    ULONG Privilege = SE_TAKE_OWNERSHIP_PRIVILEGE;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    PVOID State = NULL;
    HANDLE Handle;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, (PUNICODE_STRING)&Itself, OBJ_KERNEL_HANDLE, Folder, NULL);
    Status = ZwOpenFile(&Handle, WRITE_OWNER | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_REPARSE_POINT);
    if (Status == STATUS_ACCESS_DENIED && NT_SUCCESS(RtlAcquirePrivilege(&Privilege, 1, 0, &State)))
    {
        Status = ZwOpenFile(&Handle, WRITE_OWNER | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_REPARSE_POINT);
    }
    if (NT_SUCCESS(Status))
    {
        Status = ZwSetSecurityObject(Handle, OWNER_SECURITY_INFORMATION, Descriptor);
        ZwClose(Handle);
    }
    if (State != NULL)
        RtlReleasePrivilege(State);
    return Status;
}

static
NTSTATUS
RtlpRepairFolder(
    _In_ HANDLE Folder,
    _In_ PRTLP_FOLDER_SECURITY Security)
{
    PSECURITY_DESCRIPTOR Current;
    BOOLEAN Defaulted, WrongOwner, WrongDacl;
    PSID Owner;
    NTSTATUS Status;

    Status = RtlpReadFolderSecurity(Folder, &Current);
    if (!NT_SUCCESS(Status))
        return Status;

    WrongDacl = !RtlpFolderDaclIsFine(Current, &Security->System);
    WrongOwner = !NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Current, &Owner, &Defaulted)) || Owner == NULL ||
                 !RtlEqualSid(Owner, &Security->Administrators);
    RtlpFreeMemory(Current, TAG_SYSVOL);

    if (WrongDacl)
    {
        Status = ZwSetSecurityObject(Folder, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                     &Security->Descriptor);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return WrongOwner ? RtlpSetFolderOwner(Folder, &Security->Descriptor) : STATUS_SUCCESS;
}

/* The folder is opened itself: a link in its place must not lead to another directory */
NTSTATUS
NTAPI
RtlCreateSystemVolumeInformationFolder(
    _In_ PUNICODE_STRING VolumeRootPath)
{
    RTLP_FOLDER_SECURITY Security;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Path;
    HANDLE Folder;
    NTSTATUS Status;

    PAGED_CODE_RTL();
    Status = RtlpBuildFolderSecurity(&Security);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlpBuildFolderPath(VolumeRootPath, &Path);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, &Security.Descriptor);
    Status = ZwCreateFile(&Folder, RTLP_FOLDER_ACCESS, &ObjectAttributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN_IF,
                          FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_REPARSE_POINT, NULL, 0);
    RtlpFreeMemory(Path.Buffer, TAG_SYSVOL);
    if (!NT_SUCCESS(Status))
        return Status;

    if (IoStatus.Information != FILE_CREATED)
        Status = RtlpRepairFolder(Folder, &Security);
    ZwClose(Folder);
    return Status;
}
