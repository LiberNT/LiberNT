/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dispatching of requests to the objects of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

NTSTATUS
KspCompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    ASSERT(Status != STATUS_PENDING);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
KspCheckCreateAccess(
    _In_ PKSP_DEVICE_HEADER DeviceHeader,
    _In_ const KSOBJECT_CREATE_ITEM *Item,
    _In_ PIRP Irp)
{
    PIO_SECURITY_CONTEXT Context = IoGetCurrentIrpStackLocation(Irp)->Parameters.Create.SecurityContext;
    PPRIVILEGE_SET Privileges = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    ACCESS_MASK Granted;
    BOOLEAN Allowed;

    KsAcquireDeviceSecurityLock(DeviceHeader, FALSE);
    if (Item->SecurityDescriptor != NULL && Context != NULL)
    {
        SeLockSubjectContext(&Context->AccessState->SubjectSecurityContext);
        Allowed = SeAccessCheck(Item->SecurityDescriptor, &Context->AccessState->SubjectSecurityContext, TRUE,
                                Context->DesiredAccess, Context->AccessState->PreviouslyGrantedAccess, &Privileges,
                                IoGetFileObjectGenericMapping(), Irp->RequestorMode, &Granted, &Status);
        if (Privileges != NULL)
        {
            SeAppendPrivileges(Context->AccessState, Privileges);
            SeFreePrivileges(Privileges);
        }
        SeUnlockSubjectContext(&Context->AccessState->SubjectSecurityContext);
        if (Allowed)
        {
            Context->AccessState->PreviouslyGrantedAccess |= Granted;
            Context->AccessState->RemainingDesiredAccess &= ~(Granted | MAXIMUM_ALLOWED);
            Status = STATUS_SUCCESS;
        }
        ASSERT(Allowed || !NT_SUCCESS(Status));
    }
    KsReleaseDeviceSecurityLock(DeviceHeader);
    return Status;
}

static
NTSTATUS
NTAPI
KspDispatchCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT Parent = IoStack->FileObject->RelatedFileObject;
    PKSP_DEVICE_HEADER DeviceHeader = KspDeviceHeader(DeviceObject);
    UNICODE_STRING Name = IoStack->FileObject->FileName;
    PKSP_CREATE_ITEMS Items = &DeviceHeader->CreateItems;
    PKSOBJECT_CREATE_ITEM Item;
    NTSTATUS Status;

    if (Parent != NULL && Parent->FsContext != NULL)
        Items = &KspObjectHeader(Parent)->CreateItems;

    if (Name.Length >= sizeof(WCHAR) && Name.Buffer[0] == OBJ_NAME_PATH_SEPARATOR)
    {
        Name.Buffer++;
        Name.Length -= sizeof(WCHAR);
        Name.MaximumLength -= sizeof(WCHAR);
    }

    Irp->IoStatus.Information = 0;
    Item = KspFindCreateItem(Items, &Name);
    if (Item == NULL)
        return KspCompleteIrp(Irp, STATUS_OBJECT_NAME_NOT_FOUND);
    if ((Item->Flags & (KSCREATE_ITEM_NOPARAMETERS | KSCREATE_ITEM_WILDCARD)) == KSCREATE_ITEM_NOPARAMETERS &&
        Name.Length != Item->ObjectClass.Length)
    {
        return KspCompleteIrp(Irp, STATUS_OBJECT_NAME_NOT_FOUND);
    }

    Status = KspCheckCreateAccess(DeviceHeader, Item, Irp);
    if (!NT_SUCCESS(Status))
        return KspCompleteIrp(Irp, Status);

    KSCREATE_ITEM_IRP_STORAGE(Irp) = Item;
    return Item->Create(DeviceObject, Irp);
}

NTSTATUS
NTAPI
KsDispatchIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSDISPATCH_TABLE *Table;

    if (IoStack->MajorFunction == IRP_MJ_CREATE)
        return KspDispatchCreate(DeviceObject, Irp);

    if (IoStack->FileObject == NULL)
        return KsDispatchInvalidDeviceRequest(DeviceObject, Irp);
    Table = KspObjectHeader(IoStack->FileObject)->DispatchTable;
    switch (IoStack->MajorFunction)
    {
        case IRP_MJ_CLOSE:
            return Table->Close(DeviceObject, Irp);
        case IRP_MJ_READ:
            return Table->Read(DeviceObject, Irp);
        case IRP_MJ_WRITE:
            return Table->Write(DeviceObject, Irp);
        case IRP_MJ_FLUSH_BUFFERS:
            return Table->Flush(DeviceObject, Irp);
        case IRP_MJ_DEVICE_CONTROL:
            return Table->DeviceIoControl(DeviceObject, Irp);
        case IRP_MJ_QUERY_SECURITY:
            return Table->QuerySecurity(DeviceObject, Irp);
        case IRP_MJ_SET_SECURITY:
            return Table->SetSecurity(DeviceObject, Irp);
        default:
            return KsDispatchInvalidDeviceRequest(DeviceObject, Irp);
    }
}

static
BOOLEAN
NTAPI
KspFastDeviceIoControl(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Wait,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ ULONG IoControlCode,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    if (FileObject->FsContext == NULL)
        return FALSE;
    return KspObjectHeader(FileObject)->DispatchTable->FastDeviceIoControl(FileObject, Wait, InputBuffer, InputBufferLength,
                                                                           OutputBuffer, OutputBufferLength, IoControlCode,
                                                                           IoStatus, DeviceObject);
}

static
BOOLEAN
NTAPI
KspFastRead(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Wait,
    _In_ ULONG LockKey,
    _Out_ PVOID Buffer,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    if (FileObject->FsContext == NULL)
        return FALSE;
    return KspObjectHeader(FileObject)->DispatchTable->FastRead(FileObject, FileOffset, Length, Wait, LockKey, Buffer,
                                                                IoStatus, DeviceObject);
}

static
BOOLEAN
NTAPI
KspFastWrite(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Wait,
    _In_ ULONG LockKey,
    _In_ PVOID Buffer,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    if (FileObject->FsContext == NULL)
        return FALSE;
    return KspObjectHeader(FileObject)->DispatchTable->FastWrite(FileObject, FileOffset, Length, Wait, LockKey, Buffer,
                                                                 IoStatus, DeviceObject);
}

NTSTATUS
NTAPI
KsSetMajorFunctionHandler(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ ULONG MajorFunction)
{
    switch (MajorFunction)
    {
        case IRP_MJ_CREATE:
        case IRP_MJ_CLOSE:
        case IRP_MJ_READ:
        case IRP_MJ_WRITE:
        case IRP_MJ_FLUSH_BUFFERS:
        case IRP_MJ_DEVICE_CONTROL:
        case IRP_MJ_QUERY_SECURITY:
        case IRP_MJ_SET_SECURITY:
            DriverObject->MajorFunction[MajorFunction] = KsDispatchIrp;
            return STATUS_SUCCESS;

        case KSDISPATCH_FASTIO | IRP_MJ_READ:
            DriverObject->FastIoDispatch->FastIoRead = KspFastRead;
            return STATUS_SUCCESS;

        case KSDISPATCH_FASTIO | IRP_MJ_WRITE:
            DriverObject->FastIoDispatch->FastIoWrite = KspFastWrite;
            return STATUS_SUCCESS;

        case KSDISPATCH_FASTIO | IRP_MJ_DEVICE_CONTROL:
            DriverObject->FastIoDispatch->FastIoDeviceControl = KspFastDeviceIoControl;
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
NTAPI
KsDispatchInvalidDeviceRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    return KspCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

BOOLEAN
NTAPI
KsDispatchFastIoDeviceControlFailure(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Wait,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ ULONG IoControlCode,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(Wait);
    UNREFERENCED_PARAMETER(InputBuffer);
    UNREFERENCED_PARAMETER(InputBufferLength);
    UNREFERENCED_PARAMETER(OutputBuffer);
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(IoControlCode);
    UNREFERENCED_PARAMETER(IoStatus);
    UNREFERENCED_PARAMETER(DeviceObject);

    return FALSE;
}

BOOLEAN
NTAPI
KsDispatchFastReadFailure(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ BOOLEAN Wait,
    _In_ ULONG LockKey,
    _Out_ PVOID Buffer,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    UNREFERENCED_PARAMETER(FileObject);
    UNREFERENCED_PARAMETER(FileOffset);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Wait);
    UNREFERENCED_PARAMETER(LockKey);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(IoStatus);
    UNREFERENCED_PARAMETER(DeviceObject);

    return FALSE;
}

/* An object without sets answers as if it had been asked for a set it does not have */
NTSTATUS
NTAPI
KsDefaultDeviceIoCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_KS_PROPERTY:
            Status = KsPropertyHandler(Irp, 0, NULL);
            break;
        case IOCTL_KS_METHOD:
            Status = KsMethodHandler(Irp, 0, NULL);
            break;
        case IOCTL_KS_ENABLE_EVENT:
            Status = KsEnableEvent(Irp, 0, NULL, NULL, KSEVENTS_NONE, NULL);
            break;
        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    return KspCompleteIrp(Irp, Status);
}

VOID
NTAPI
KsNullDriverUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
KsAcquireResetValue(
    _In_ PIRP Irp,
    _Out_ KSRESET *ResetValue)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    const KSRESET *Source = IoStack->Parameters.DeviceIoControl.Type3InputBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    if (IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*ResetValue))
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead((PVOID)Source, sizeof(*Source), __alignof(KSRESET));
        *ResetValue = *Source;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        return Status;
    return *ResetValue == KSRESET_BEGIN || *ResetValue == KSRESET_END ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
KsDefaultForwardIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PDEVICE_OBJECT Target = KspDeviceHeader(DeviceObject)->PnpDeviceObject;

    if (Target == NULL)
        return KspCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST);
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Target, Irp);
}

NTSTATUS
NTAPI
KsDefaultDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    BOOLEAN Remove = IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE;
    PKSP_DEVICE_HEADER Header = KspDeviceHeader(DeviceObject);
    PDEVICE_OBJECT Target = Header->PnpDeviceObject;
    NTSTATUS Status;

    if (Header->AvDevice != NULL)
        return KspDispatchDevicePnp(Header->AvDevice, Irp);

    ASSERT(Target != NULL);
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Target, Irp);
    if (!Remove)
        return Status;

    IoDetachDevice(Target);
    KsFreeDeviceHeader(Header);
    IoDeleteDevice(DeviceObject);
    return Status;
}

NTSTATUS
NTAPI
KsDefaultDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSP_DEVICE_HEADER Header = KspDeviceHeader(DeviceObject);
    PKSP_OBJECT_HEADER Object;
    PLIST_ENTRY Current, Next;

    if (Header->AvDevice != NULL)
        return KspDispatchDevicePower(Header->AvDevice, Irp);

    /* A routine can take its own entry off the list, so the next one is read first */
    KeWaitForSingleObject(&Header->PowerMutex, Executive, KernelMode, FALSE, NULL);
    for (Current = Header->PowerDispatches.Flink; Current != &Header->PowerDispatches; Current = Next)
    {
        Next = Current->Flink;
        Object = CONTAINING_RECORD(Current, KSP_OBJECT_HEADER, PowerEntry);
        ASSERT(Object->PowerDispatch != NULL);
        Object->PowerDispatch(Object->PowerContext, Irp);
    }
    KeReleaseMutex(&Header->PowerMutex, FALSE);

    PoStartNextPowerIrp(Irp);
    if (Header->PnpDeviceObject == NULL)
        return KspCompleteIrp(Irp, Irp->IoStatus.Status);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Header->PnpDeviceObject, Irp);
}
