/*
 * PROJECT:     LiberNT Mailslot FileSystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Mailslot security descriptor query and set
 */

/* INCLUDES ******************************************************************/

#include "msfs.h"

#define NDEBUG
#include <debug.h>

/* FUNCTIONS *****************************************************************/

static
NTSTATUS
MsfsAnswerSecurityRequest(
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG Information)
{
    Irp->IoStatus.Information = Information;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* The server's end of a mailslot shows its descriptor. A length that is too short is an overflow with the length needed */
NTSTATUS DEFAULTAPI
MsfsQuerySecurity(PDEVICE_OBJECT DeviceObject,
                  PIRP Irp)
{
    PMSFS_DEVICE_EXTENSION Volume = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Request = IoGetCurrentIrpStackLocation(Irp);
    PMSFS_FCB Mailslot = Request->FileObject->FsContext;
    ULONG Length = Request->Parameters.QuerySecurity.Length;
    NTSTATUS Status = STATUS_END_OF_FILE;

    PAGED_CODE();

    if (Mailslot == NULL)
        return MsfsAnswerSecurityRequest(Irp, STATUS_INVALID_PARAMETER, 0);

    KeLockMutex(&Volume->FcbListLock);
    if (Request->FileObject->FsContext2 == Mailslot->ServerCcb)
    {
        Status = SeQuerySecurityDescriptorInfo(&Request->Parameters.QuerySecurity.SecurityInformation,
                                               Irp->UserBuffer, &Length, &Mailslot->SecurityDescriptor);
    }
    KeUnlockMutex(&Volume->FcbListLock);

    if (Status == STATUS_BUFFER_TOO_SMALL)
        return MsfsAnswerSecurityRequest(Irp, STATUS_BUFFER_OVERFLOW, Length);
    return MsfsAnswerSecurityRequest(Irp, Status, 0);
}

NTSTATUS DEFAULTAPI
MsfsSetSecurity(PDEVICE_OBJECT DeviceObject,
                PIRP Irp)
{
    PMSFS_DEVICE_EXTENSION Volume = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Request = IoGetCurrentIrpStackLocation(Irp);
    PMSFS_FCB Mailslot = Request->FileObject->FsContext;
    PSECURITY_DESCRIPTOR Merged, Shared, Replaced;
    NTSTATUS Status;

    PAGED_CODE();

    if (Mailslot == NULL)
        return MsfsAnswerSecurityRequest(Irp, STATUS_INVALID_PARAMETER, 0);

    KeLockMutex(&Volume->FcbListLock);

    /* The merge leaves the old descriptor alone and makes a new one, which the object manager then shares */
    Replaced = Merged = Mailslot->SecurityDescriptor;
    Status = SeSetSecurityDescriptorInfo(NULL, &Request->Parameters.SetSecurity.SecurityInformation,
                                         Request->Parameters.SetSecurity.SecurityDescriptor, &Merged, PagedPool,
                                         IoGetFileObjectGenericMapping());
    if (NT_SUCCESS(Status))
    {
        Status = ObLogSecurityDescriptor(Merged, &Shared, 1);
        ExFreePoolWithTag(Merged, 0);
    }

    if (NT_SUCCESS(Status))
        Mailslot->SecurityDescriptor = Shared;

    KeUnlockMutex(&Volume->FcbListLock);

    if (NT_SUCCESS(Status))
        ObDereferenceSecurityDescriptor(Replaced, 1);
    return MsfsAnswerSecurityRequest(Irp, Status, 0);
}
