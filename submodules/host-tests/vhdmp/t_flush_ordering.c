/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A flush of the non-PnP disk must complete after every queued write and flush the backing file
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Before the fix the non-PnP dispatch had no IRP_MJ_FLUSH_BUFFERS case at all,
 * so FlushFileBuffers failed with STATUS_INVALID_DEVICE_REQUEST (the Win32
 * ERROR_INVALID_FUNCTION observed in the virtdisk lane). The flush must also
 * not complete before writes that are still queued: the disk worker is serial,
 * so routing the flush through the same queue is what orders it behind them.
 * This test queues a write and a flush through the dispatch of the driver and
 * runs its worker; the second, empty-queue wait longjmps back to the test
 * instead of blocking, which keeps the run deterministic.
 */

#include "drivers/storage/vhdmp/vhdmp.c"
#include <hostrt.h>
#include <setjmp.h>

/* The first wait of the worker succeeds on the signalled queue event; the second proves that the queue drained and
 * leaves the worker without ever blocking */
static sigjmp_buf DrainDone;
static unsigned Waits;

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Object; (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    Waits++;
    if (Waits > 1)
        siglongjmp(DrainDone, 1);
    return STATUS_SUCCESS;
}

static VHDMP_DISK Disk;
static DEVICE_OBJECT Device;
static UCHAR Order[8];
static unsigned OrderLen;

static VOID Record(UCHAR What)
{
    HOST_CHECK(OrderLen < RTL_NUMBER_OF(Order));
    Order[OrderLen++] = What;
}

/* The transfer and the backing-file flush are the leaves; what is pinned here
 * is which one runs first and how the flush IRP completes */
VOID VhdmpNonPnpTransfer(PVHDMP_DISK TransferDisk, PIRP Irp)
{
    (void)TransferDisk;
    Record('w');
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = IoGetCurrentIrpStackLocation(Irp)->Parameters.Write.Length;
}

NTSTATUS VhdmpImageFlush(PVHDMP_IMAGE Image)
{
    (void)Image;
    Record('f');
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS Status)
{
    (void)Status;
    HostFail("worker must not terminate while not stopping");
    return Status;
}

static IRP WriteIrp, FlushIrp;
static IO_STACK_LOCATION WriteStack[2], FlushStack[2];

static void SetupIrp(PIRP Irp, PIO_STACK_LOCATION Stack, UCHAR Major)
{
    RtlZeroMemory(Irp, sizeof(*Irp));
    RtlZeroMemory(Stack, sizeof(IO_STACK_LOCATION) * 2);
    Irp->Tail.Overlay.CurrentStackLocation = Stack + 1;
    Stack[1].MajorFunction = Major;
    Stack[1].Parameters.Write.Length = 512;
}

int main(void)
{
    NTSTATUS Status;

    RtlZeroMemory(&Disk, sizeof(Disk));
    InitializeListHead(&Disk.Queue);
    KeInitializeEvent(&Disk.QueueEvent, NotificationEvent, FALSE);
    Disk.NonPnp = TRUE;
    Disk.Image = (PVHDMP_IMAGE)(ULONG_PTR)0x1000;

    SetupIrp(&WriteIrp, WriteStack, IRP_MJ_WRITE);
    SetupIrp(&FlushIrp, FlushStack, IRP_MJ_FLUSH_BUFFERS);

    /* Write first, flush second, both through the real dispatch: the flush
     * must be queued (STATUS_PENDING), not completed as an invalid request */
    Device.DeviceExtension = &Disk;
    Disk.Common.Type = VhdmpDiskExtension;
    Status = VhdmpDispatch(&Device, &WriteIrp);
    HOST_CHECK(Status == STATUS_PENDING);
    Status = VhdmpDispatch(&Device, &FlushIrp);
    HOST_CHECK(Status == STATUS_PENDING);
    HOST_CHECK(FlushIrp.IoStatus.Status != STATUS_INVALID_DEVICE_REQUEST);

    if (sigsetjmp(DrainDone, 1) == 0)
        VhdmpWorker(&Disk);

    /* The write transfer ran before the backing-file flush, exactly once each */
    HOST_CHECK(OrderLen == 2 && Order[0] == 'w' && Order[1] == 'f');
    HOST_CHECK(WriteIrp.IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(WriteIrp.IoStatus.Information == 512);
    HOST_CHECK(FlushIrp.IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(FlushIrp.IoStatus.Information == 0);
    return HOST_CHECK_DONE();
}
