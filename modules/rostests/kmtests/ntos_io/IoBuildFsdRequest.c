/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The data buffer of a request that a disk class driver builds for its port driver
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>

#define TRANSFER_LENGTH (2 * PAGE_SIZE)
#define TRANSFER_TAG    'tBoI'

static
VOID
CheckDirectRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MajorFunction,
    _In_ BOOLEAN Described,
    _In_ PUCHAR Buffer,
    _In_ PCSTR Name)
{
    LARGE_INTEGER Offset;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PUCHAR Mapped;
    PIRP Irp;

    Offset.QuadPart = 1;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(MajorFunction, DeviceObject, Buffer, TRANSFER_LENGTH, &Offset, &Event, &IoStatus);
    ok(Irp != NULL, "%s: no IRP\n", Name);
    if (Irp == NULL)
        return;
    ok((Irp->MdlAddress != NULL) == Described, "%s: the MDL is %p\n", Name, Irp->MdlAddress);
    if (Irp->MdlAddress != NULL)
    {
        ok_eq_pointer(MmGetMdlVirtualAddress(Irp->MdlAddress), Buffer);
        ok_eq_ulong(MmGetMdlByteCount(Irp->MdlAddress), (ULONG)TRANSFER_LENGTH);
        Mapped = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
        ok(Mapped != NULL, "%s: the MDL was not mapped\n", Name);
        if (Mapped != NULL)
        {
            Buffer[TRANSFER_LENGTH - 1] = 0x11;
            ok_eq_uint(Mapped[TRANSFER_LENGTH - 1], 0x11);
            Mapped[0] = 0x22;
            ok_eq_uint(Buffer[0], 0x22);
        }
    }
    IoSetNextIrpStackLocation(Irp);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    Status = KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(IoStatus.Status, STATUS_SUCCESS);
}

START_TEST(IoBuildFsdRequest)
{
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;
    PUCHAR Buffer;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    DeviceObject->Flags |= DO_DIRECT_IO;
    Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, TRANSFER_LENGTH, TRANSFER_TAG);
    ok(Buffer != NULL, "no buffer\n");
    if (Buffer != NULL)
    {
        CheckDirectRequest(DeviceObject, IRP_MJ_READ, TRUE, Buffer, "read");
        CheckDirectRequest(DeviceObject, IRP_MJ_WRITE, TRUE, Buffer, "write");
        CheckDirectRequest(DeviceObject, IRP_MJ_SCSI, TRUE, Buffer, "SCSI");
        CheckDirectRequest(DeviceObject, IRP_MJ_FLUSH_BUFFERS, FALSE, NULL, "flush");
        ExFreePoolWithTag(Buffer, TRANSFER_TAG);
    }
    IoDeleteDevice(DeviceObject);
}
