/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The symbolic links a driver puts in the object namespace
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

static
NTSTATUS
IopCreateSymbolicLink(
    _In_ PUNICODE_STRING SymbolicLinkName,
    _In_ PUNICODE_STRING DeviceName,
    _In_ BOOLEAN Protected,
    _In_ BOOLEAN KeepDevice)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    POBJECT_SYMBOLIC_LINK SymbolicLink;
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    if (Protected)
    {
        Status = IopCreateSecurityDescriptorPerType(SystemDefault, &Descriptor);
        if (!NT_SUCCESS(Status)) return Status;
    }
    else
    {
        Status = IopCreateSecurityDescriptorPerType(UnrestrictedPublic,
                                                    &Descriptor);
        if (!NT_SUCCESS(Status)) return Status;
    }

    InitializeObjectAttributes(&ObjectAttributes,
                               SymbolicLinkName,
                               OBJ_CASE_INSENSITIVE | OBJ_PERMANENT |
                                   OBJ_KERNEL_HANDLE,
                               NULL,
                               Descriptor);

    Status = ZwCreateSymbolicLinkObject(&Handle,
                                        SYMBOLIC_LINK_ALL_ACCESS,
                                        &ObjectAttributes,
                                        DeviceName);
    if (!NT_SUCCESS(Status)) return Status;

    if (KeepDevice &&
        NT_SUCCESS(ObReferenceObjectByHandle(Handle,
                                             0,
                                             ObpSymbolicLinkObjectType,
                                             KernelMode,
                                             (PVOID *)&SymbolicLink,
                                             NULL)))
    {
        ObpKeepDriveObject(SymbolicLink);
        ObDereferenceObject(SymbolicLink);
    }

    ZwClose(Handle);

    return STATUS_SUCCESS;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/* Local to local and local to remote are followed, remote ones are not: the documented defaults of the SymlinkEvaluation policy */
#define IOP_SYMLINK_LOCAL_TO_LOCAL   0x1
#define IOP_SYMLINK_LOCAL_TO_REMOTE  0x2
#define IOP_SYMLINK_REMOTE_TO_LOCAL  0x4
#define IOP_SYMLINK_REMOTE_TO_REMOTE 0x8

static ULONG IopSymlinkSupport = IOP_SYMLINK_LOCAL_TO_LOCAL | IOP_SYMLINK_LOCAL_TO_REMOTE;

NTSTATUS
NTAPI
IoCreateSymbolicLink2(
    _In_ PUNICODE_STRING SymbolicLinkName,
    _In_ PIO_SYMBOLIC_LINK_PARAMETERS Parameters)
{
    PAGED_CODE();

    if (Parameters->Flags & ~IO_SYMBOLIC_LINK_KEEP_DEVICE)
        return STATUS_INVALID_PARAMETER;

    return IopCreateSymbolicLink(SymbolicLinkName,
                                 &Parameters->DeviceName,
                                 TRUE,
                                 (Parameters->Flags & IO_SYMBOLIC_LINK_KEEP_DEVICE) != 0);
}

NTSTATUS
NTAPI
IoGetSymlinkSupportInformation(
    _Out_writes_bytes_(SupportInfoSize) PFILE_SYMLINK_SUPPORT_INFORMATION SupportInfo,
    _In_ ULONG SupportInfoSize)
{
    ULONG Support = IopSymlinkSupport;

    if (SupportInfoSize < sizeof(*SupportInfo))
        return STATUS_INVALID_PARAMETER;

    /* TODO: the SymlinkEvaluation policy is not read from the registry, so the defaults always answer */
    SupportInfo->LocalToLocal = (Support & IOP_SYMLINK_LOCAL_TO_LOCAL) != 0;
    SupportInfo->LocalToRemote = (Support & IOP_SYMLINK_LOCAL_TO_REMOTE) != 0;
    SupportInfo->RemoteToLocal = (Support & IOP_SYMLINK_REMOTE_TO_LOCAL) != 0;
    SupportInfo->RemoteToRemote = (Support & IOP_SYMLINK_REMOTE_TO_REMOTE) != 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoCreateSymbolicLink(
    _In_ PUNICODE_STRING SymbolicLinkName,
    _In_ PUNICODE_STRING DeviceName)
{
    return IopCreateSymbolicLink(SymbolicLinkName, DeviceName, TRUE, FALSE);
}

NTSTATUS
NTAPI
IoCreateUnprotectedSymbolicLink(
    _In_ PUNICODE_STRING SymbolicLinkName,
    _In_ PUNICODE_STRING DeviceName)
{
    return IopCreateSymbolicLink(SymbolicLinkName, DeviceName, FALSE, FALSE);
}

NTSTATUS
NTAPI
IoDeleteSymbolicLink(
    _In_ PUNICODE_STRING SymbolicLinkName)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes,
                               SymbolicLinkName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenSymbolicLinkObject(&Handle, DELETE, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ZwMakeTemporaryObject(Handle);

    ZwClose(Handle);

    return Status;
}
