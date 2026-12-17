/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Security of the objects of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

NTSTATUS
NTAPI
KsCreateDefaultSecurity(
    _In_opt_ PSECURITY_DESCRIPTOR ParentSecurity,
    _Out_ PSECURITY_DESCRIPTOR *DefaultSecurity)
{
    SECURITY_SUBJECT_CONTEXT Subject;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *DefaultSecurity = NULL;
    SeCaptureSubjectContext(&Subject);
    Status = SeAssignSecurity(ParentSecurity, NULL, DefaultSecurity, FALSE, &Subject,
                              IoGetFileObjectGenericMapping(), PagedPool);
    SeReleaseSubjectContext(&Subject);
    return Status;
}

NTSTATUS
NTAPI
KsDispatchQuerySecurity(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSOBJECT_CREATE_ITEM Item = KspObjectHeader(IoStack->FileObject)->CreateItem;
    ULONG Length = IoStack->Parameters.QuerySecurity.Length;
    NTSTATUS Status = STATUS_NO_SECURITY_ON_OBJECT;

    Irp->IoStatus.Information = 0;
    KsAcquireDeviceSecurityLock(KspDeviceHeader(DeviceObject), FALSE);
    if (Item != NULL && Item->SecurityDescriptor != NULL)
    {
        Status = SeQuerySecurityDescriptorInfo(&IoStack->Parameters.QuerySecurity.SecurityInformation, Irp->UserBuffer,
                                               &Length, &Item->SecurityDescriptor);
        if (Status == STATUS_BUFFER_TOO_SMALL)
            Status = STATUS_BUFFER_OVERFLOW;
        if (!NT_ERROR(Status))
            Irp->IoStatus.Information = Length;
    }
    KsReleaseDeviceSecurityLock(KspDeviceHeader(DeviceObject));
    return KspCompleteIrp(Irp, Status);
}

NTSTATUS
NTAPI
KsDispatchSetSecurity(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PKSOBJECT_CREATE_ITEM Item = KspObjectHeader(IoStack->FileObject)->CreateItem;
    PSECURITY_DESCRIPTOR Descriptor, OldDescriptor = NULL;
    NTSTATUS Status = STATUS_NO_SECURITY_ON_OBJECT;

    Irp->IoStatus.Information = 0;
    KsAcquireDeviceSecurityLock(KspDeviceHeader(DeviceObject), TRUE);
    if (Item != NULL && Item->SecurityDescriptor != NULL)
    {
        Descriptor = Item->SecurityDescriptor;
        Status = SeSetSecurityDescriptorInfo(NULL, &IoStack->Parameters.SetSecurity.SecurityInformation,
                                             IoStack->Parameters.SetSecurity.SecurityDescriptor, &Descriptor, PagedPool,
                                             IoGetFileObjectGenericMapping());
        if (NT_SUCCESS(Status))
        {
            OldDescriptor = Item->SecurityDescriptor;
            Item->SecurityDescriptor = Descriptor;
            Item->Flags |= KSCREATE_ITEM_SECURITYCHANGED;
            ASSERT(OldDescriptor != Descriptor);
        }
    }
    KsReleaseDeviceSecurityLock(KspDeviceHeader(DeviceObject));

    if (OldDescriptor != NULL)
        ExFreePool(OldDescriptor);
    return KspCompleteIrp(Irp, Status);
}
