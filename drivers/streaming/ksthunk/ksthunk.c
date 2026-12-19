/*
 * PROJECT:     LiberNT Kernel Streaming Thunks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter above streaming drivers that converts the requests of 32-bit programs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksthunk.h"

DRIVER_INITIALIZE DriverEntry;
static DRIVER_ADD_DEVICE ThunkAddDevice;
static DRIVER_DISPATCH ThunkDispatch;
static DRIVER_DISPATCH ThunkDispatchCreate;
static DRIVER_DISPATCH ThunkDispatchCleanup;
static DRIVER_DISPATCH ThunkDispatchControl;
static DRIVER_DISPATCH ThunkDispatchPower;
static DRIVER_DISPATCH ThunkDispatchPnp;
static DRIVER_UNLOAD ThunkUnload;

NTSTATUS
ThunkComplete(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    ASSERT(Status != STATUS_PENDING);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* Memory of the program, because the drivers below check every address they get */
NTSTATUS
ThunkAllocate(
    _In_ SIZE_T Size,
    _Outptr_ PVOID *Memory)
{
    NTSTATUS Status;

    PAGED_CODE();
    *Memory = NULL;
    Status = ZwAllocateVirtualMemory(ZwCurrentProcess(), Memory, 0, &Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ASSERT(!NT_SUCCESS(Status) || *Memory != NULL);
    return Status;
}

VOID
ThunkFree(
    _In_ PVOID Memory)
{
    SIZE_T Size = 0;

    PAGED_CODE();
    ZwFreeVirtualMemory(ZwCurrentProcess(), &Memory, &Size, MEM_RELEASE);
}

static
NTSTATUS
NTAPI
ThunkCatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Sends the request on with other buffers; the caller completes it */
NTSTATUS
ThunkCallAndWait(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PIRP Irp,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _In_opt_ PVOID Output,
    _In_ ULONG OutputLength)
{
    PVOID ClientBuffer = Irp->UserBuffer;
    PIO_STACK_LOCATION Next;
    KEVENT Event;

    PAGED_CODE();
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    Next = IoGetNextIrpStackLocation(Irp);
    Next->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    Next->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Next->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Irp->UserBuffer = Output;
    IoSetCompletionRoutine(Irp, ThunkCatch, &Event, TRUE, TRUE, TRUE);
    if (IoCallDriver(Extension->Lower, Irp) == STATUS_PENDING)
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
    Irp->UserBuffer = ClientBuffer;
    return Irp->IoStatus.Status;
}

static
NTSTATUS
ThunkForward(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Extension->Lower, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
ThunkDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PTHUNK_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    return NT_SUCCESS(Status) ? ThunkForward(Extension, Irp) : ThunkComplete(Irp, Status);
}

static
NTSTATUS
NTAPI
ThunkDispatchCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PTHUNK_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return ThunkComplete(Irp, Status);
    if (IoIs32bitProcess(Irp))
        Status = ThunkCreate(Irp);
    if (NT_SUCCESS(Status))
        return ThunkForward(Extension, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return ThunkComplete(Irp, Status);
}

/* The memory of the events goes while the program that owns it is still there */
static
NTSTATUS
NTAPI
ThunkDispatchCleanup(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PTHUNK_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    PAGED_CODE();
    ThunkForgetEvents(Extension, IoGetCurrentIrpStackLocation(Irp)->FileObject);
    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    return NT_SUCCESS(Status) ? ThunkForward(Extension, Irp) : ThunkComplete(Irp, Status);
}

static
NTSTATUS
NTAPI
ThunkDispatchControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PTHUNK_EXTENSION Extension = DeviceObject->DeviceExtension;
    BOOLEAN Handled = FALSE;
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return ThunkComplete(Irp, Status);
    if (Irp->RequestorMode == KernelMode || !IoIs32bitProcess(Irp))
        return ThunkForward(Extension, Irp);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_KS_PROPERTY:
            Status = ThunkProperty(Extension, Irp, &Handled);
            break;
        case IOCTL_KS_ENABLE_EVENT:
            Status = ThunkEnableEvent(Extension, Irp, &Handled);
            break;
        case IOCTL_KS_DISABLE_EVENT:
            Status = ThunkDisableEvent(Extension, Irp, &Handled);
            break;
        case IOCTL_KS_READ_STREAM:
        case IOCTL_KS_WRITE_STREAM:
            /* The lock is released when the request is complete */
            return ThunkStream(Extension, Irp);
    }
    if (!Handled)
        return ThunkForward(Extension, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return ThunkComplete(Irp, Status);
}

static
NTSTATUS
NTAPI
ThunkDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PTHUNK_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    PoStartNextPowerIrp(Irp);
    if (!NT_SUCCESS(Status))
        return ThunkComplete(Irp, Status);
    IoSkipCurrentIrpStackLocation(Irp);
    Status = PoCallDriver(Extension->Lower, Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
ThunkDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PTHUNK_EXTENSION Extension = DeviceObject->DeviceExtension;
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return ThunkComplete(Irp, Status);
    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction != IRP_MN_REMOVE_DEVICE)
        return ThunkForward(Extension, Irp);

    IoReleaseRemoveLockAndWait(&Extension->RemoveLock, Irp);
    ASSERT(IsListEmpty(&Extension->Events));
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Extension->Lower, Irp);
    IoDetachDevice(Extension->Lower);
    IoDeleteDevice(DeviceObject);
    return Status;
}

static
NTSTATUS
NTAPI
ThunkAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PDEVICE_OBJECT DeviceObject, Below = IoGetAttachedDeviceReference(PhysicalDeviceObject);
    PTHUNK_EXTENSION Extension;
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoCreateDevice(DriverObject, sizeof(THUNK_EXTENSION), NULL, Below->DeviceType, Below->Characteristics & FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    ObDereferenceObject(Below);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = DeviceObject->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    IoInitializeRemoveLock(&Extension->RemoveLock, THUNK_TAG, 0, 0);
    ExInitializeFastMutex(&Extension->EventsMutex);
    InitializeListHead(&Extension->Events);
    Extension->Lower = IoAttachDeviceToDeviceStack(DeviceObject, PhysicalDeviceObject);
    if (Extension->Lower == NULL)
    {
        IoDeleteDevice(DeviceObject);
        return STATUS_NO_SUCH_DEVICE;
    }
    DeviceObject->Flags |= Extension->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE | DO_POWER_INRUSH);
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
ThunkUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    ASSERT(DriverObject->DeviceObject == NULL);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    ULONG i;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        DriverObject->MajorFunction[i] = ThunkDispatch;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = ThunkDispatchCreate;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = ThunkDispatchCleanup;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = ThunkDispatchControl;
    DriverObject->MajorFunction[IRP_MJ_POWER] = ThunkDispatchPower;
    DriverObject->MajorFunction[IRP_MJ_PNP] = ThunkDispatchPnp;
    DriverObject->DriverExtension->AddDevice = ThunkAddDevice;
    DriverObject->DriverUnload = ThunkUnload;
    return STATUS_SUCCESS;
}
