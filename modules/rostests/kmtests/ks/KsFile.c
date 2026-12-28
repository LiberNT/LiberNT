/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests that ks.sys sends to files for a driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

static KSOBJECT_HEADER Header;
static ACCESS_MASK Granted;
static struct
{
    UCHAR Major;
    ULONG Length;
    ULONG Key;
    PFILE_OBJECT File;
    KPROCESSOR_MODE Mode;
    ULONG Calls;
} Seen;

static
NTSTATUS
NTAPI
FileRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);

    UNREFERENCED_PARAMETER(DeviceObject);
    Seen.Major = IoStack->MajorFunction;
    Seen.File = IoStack->FileObject;
    Seen.Mode = Irp->RequestorMode;
    Seen.Calls++;
    if (Seen.Major == IRP_MJ_READ || Seen.Major == IRP_MJ_WRITE)
    {
        Seen.Length = IoStack->Parameters.Read.Length;
        Seen.Key = IoStack->Parameters.Read.Key;
    }
    Irp->IoStatus.Information = 3;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
FileClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    KsFreeObjectHeader(Header);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static const KSDISPATCH_TABLE FileTable =
{
    FileRequest, FileRequest, FileRequest, KsDispatchInvalidDeviceRequest, FileClose,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastReadFailure
};

static
NTSTATUS
FileCreate(
    _In_ PIRP Irp)
{
    PIO_SECURITY_CONTEXT Security;
    NTSTATUS Status;

    Security = IoGetCurrentIrpStackLocation(Irp)->Parameters.Create.SecurityContext;
    Granted = Security->AccessState->PreviouslyGrantedAccess;
    Status = KsAllocateObjectHeader(&Header, 0, NULL, Irp, &FileTable);
    if (NT_SUCCESS(Status))
        IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext = &Header;
    return Status;
}

static PFILE_OBJECT CatchTarget;

static
NTSTATUS
CatchRequest(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Status = KsForwardAndCatchIrp(IoGetRelatedDeviceObject(CatchTarget), Irp, CatchTarget, KsStackCopyToNewLocation);

    /* The request is back, and it is at the same place as before */
    ok_eq_pointer(IoGetCurrentIrpStackLocation(Irp), IoStack);
    ok_eq_ulongptr(Irp->IoStatus.Information, 3);
    return Status;
}

START_TEST(KsFile)
{
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[8];
    KEVENT Event;
    ULONG Returned;
    KST_FILE File;

    if (!KstStartDevice())
        return;
    ok_eq_hex(KstOpen(FileCreate, L"Test", Buffer, 0, &File), STATUS_SUCCESS);
    if (skip(File.Object != NULL, "There is no file\n"))
    {
        KstStopDevice();
        return;
    }
    ok_eq_hex(KsQueryObjectAccessMask(Header), Granted);

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    RtlZeroMemory(&Seen, sizeof(Seen));
    RtlZeroMemory(&IoStatus, sizeof(IoStatus));
    ok_eq_hex(KsReadFile(File.Object, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer), 5, KernelMode), STATUS_SUCCESS);
    ok_eq_uint(Seen.Major, IRP_MJ_READ);
    ok_eq_ulong(Seen.Length, (ULONG)sizeof(Buffer));
    ok_eq_ulong(Seen.Key, 5UL);
    ok_eq_int(Seen.Mode, KernelMode);
    ok_eq_pointer(Seen.File, File.Object);
    ok_eq_ulongptr(IoStatus.Information, 3);
    RtlZeroMemory(&Seen, sizeof(Seen));
    ok_eq_hex(KsWriteFile(File.Object, &Event, NULL, &IoStatus, Buffer, 6, 0, KernelMode), STATUS_SUCCESS);
    ok_eq_uint(Seen.Major, IRP_MJ_WRITE);
    ok_eq_ulong(Seen.Length, 6UL);
    ok_eq_long(KeReadStateEvent(&Event), 1L);
    ok_eq_ulong(Seen.Calls, 1UL);

    /* A request on its way through the device comes back from the other file */
    CatchTarget = File.Object;
    IoGetRelatedDeviceObject(File.Object)->StackSize = 2;
    RtlZeroMemory(&Seen, sizeof(Seen));
    ok_eq_hex(KstDeviceCall(CatchRequest, IOCTL_KS_PROPERTY, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Seen.Calls, 1UL);
    ok_eq_uint(Seen.Major, IRP_MJ_DEVICE_CONTROL);
    ok_eq_pointer(Seen.File, File.Object);
    KstClose(&File);
    KstStopDevice();
}
