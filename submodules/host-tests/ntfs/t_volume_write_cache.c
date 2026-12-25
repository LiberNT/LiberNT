/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A block read back into the cache while a volume handle writes it is dropped once the write is done
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntblockio.c"
#include <hostrt.h>

#define BLOCK 4096

static BOOLEAN Cached, Synchronous;
static ULONG StorageWrites, Drops, Completed;
static NTSTATUS StorageStatus;
static enum { Immediate, InlinePending, Deferred, NoWorker } Mode;
static DEVICE_OBJECT Storage;

VOID NtfsDiskDropCleanRangeKm(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, ULONG Length)
{
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL);
    HOST_CHECK(DeviceObject == &Storage);
    HOST_CHECK(HostCompletedIrps == Completed);
    HOST_CHECK(Offset == BLOCK && Length == BLOCK);
    Drops++;
    Cached = FALSE;
}

BOOLEAN NTAPI IoIsOperationSynchronous(PIRP Irp)
{
    return Synchronous;
}

static VOID CompleteStorage(PIRP Irp)
{
    KIRQL Previous;

    KeRaiseIrql(DISPATCH_LEVEL, &Previous);
    Irp->IoStatus.Status = StorageStatus;
    Irp->IoStatus.Information = NT_SUCCESS(StorageStatus) ? BLOCK : 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    KeLowerIrql(Previous);
}

/* A reader brings the old block into the cache just before the storage takes the new one */
static NTSTATUS NTAPI StorageDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(!Cached || IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_READ);
    Cached = TRUE;
    StorageWrites++;
    if (Mode == InlinePending || Mode == Deferred)
    {
        IoMarkIrpPending(Irp);
        if (Mode == InlinePending)
            CompleteStorage(Irp);
        return STATUS_PENDING;
    }
    CompleteStorage(Irp);
    return StorageStatus;
}

static void Transfer(BOOLEAN Write, BOOLEAN Wait, NTSTATUS Result)
{
    static UCHAR Data[BLOCK];
    static DRIVER_OBJECT Driver;
    static DEVICE_OBJECT Device;
    static VolumeContextBlock Volume;
    static FileContextBlock File;
    static FILE_OBJECT FileObject;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;
    NTSTATUS Status;

    Driver.MajorFunction[IRP_MJ_READ] = Driver.MajorFunction[IRP_MJ_WRITE] = StorageDispatch;
    Storage.DriverObject = &Driver;
    Storage.StackSize = 1;
    RtlZeroMemory(&Volume, sizeof(Volume));
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    Volume.StorageDevice = &Storage;
    Device.DeviceExtension = &Volume;
    Volume.BytesPerSector = 512;
    Volume.VolumeLockOwner = &FileObject;
    File.IsVolumeOpen = TRUE;
    File.DesiredAccess = FILE_READ_DATA | FILE_WRITE_DATA;
    FileObject.Flags = Wait ? FO_SYNCHRONOUS_IO : 0;
    FileObject.CurrentByteOffset.QuadPart = 0;
    Synchronous = Wait;
    StorageStatus = Result;
    Completed = HostCompletedIrps;
    StorageWrites = Drops = 0;
    Cached = TRUE;

    Irp = IoAllocateIrp(2, FALSE);
    HOST_CHECK(Irp != NULL);
    if (!Irp)
        return;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Device;
    Stack->MajorFunction = Write ? IRP_MJ_WRITE : IRP_MJ_READ;
    Stack->FileObject = &FileObject;
    if (Write)
    {
        Stack->Parameters.Write.ByteOffset.QuadPart = BLOCK;
        Stack->Parameters.Write.Length = BLOCK;
    }
    else
    {
        Stack->Parameters.Read.ByteOffset.QuadPart = BLOCK;
        Stack->Parameters.Read.Length = BLOCK;
    }
    Irp->UserBuffer = Data;

    HostPoolFailAfter = Mode == NoWorker ? 2 : -1;
    Status = NtfsForwardVolumeIo(&Volume, &File, Irp, Write);
    HostPoolFailAfter = -1;
    if (Mode == Deferred)
    {
        HOST_CHECK(Status == STATUS_PENDING && HostCompletedIrps == Completed);
        HOST_CHECK(Cached && !HostQueuedWorkItems());
        CompleteStorage(Irp);
        if (Write)
        {
            HOST_CHECK(HostCompletedIrps == Completed);
            HOST_CHECK(HostQueuedWorkItems() == 1);
            HOST_CHECK(HostRunWorkItems() == 1);
        }
    }
    else if (Mode == InlinePending && !Wait)
        HOST_CHECK(Status == STATUS_PENDING);
    else
        HOST_CHECK(Status == Result);
    HOST_CHECK(!HostQueuedWorkItems());
    HOST_CHECK(Irp->IoStatus.Status == Result);
    HOST_CHECK(Irp->PendingReturned == (Status == STATUS_PENDING));
    HOST_CHECK(Irp->IoStatus.Information == (NT_SUCCESS(Result) ? BLOCK : 0));
    HOST_CHECK(StorageWrites == (Mode != NoWorker));
    HOST_CHECK_MSG(HostCompletedIrps == Completed + 1, "%u completions", HostCompletedIrps - Completed);
    HOST_CHECK(FileObject.CurrentByteOffset.QuadPart == (Wait && NT_SUCCESS(Result) ? 2 * BLOCK : 0));
    IoFreeMdl(Irp->MdlAddress);
    IoFreeIrp(Irp);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Outstanding, "the transfer left its context behind");
    if (Write && Mode != NoWorker)
    {
        HOST_CHECK(Drops == 2);
        HOST_CHECK_MSG(!Cached, "the cache kept the block as it was before the write");
    }
    else
        HOST_CHECK(Cached && !Drops);
}

int main(void)
{
    Transfer(TRUE, TRUE, STATUS_SUCCESS);
    Transfer(TRUE, TRUE, STATUS_IO_DEVICE_ERROR);
    Transfer(TRUE, FALSE, STATUS_SUCCESS);
    Transfer(FALSE, TRUE, STATUS_SUCCESS);
    Mode = InlinePending;
    Transfer(TRUE, FALSE, STATUS_SUCCESS);
    Transfer(TRUE, TRUE, STATUS_IO_DEVICE_ERROR);
    Mode = Deferred;
    Transfer(TRUE, FALSE, STATUS_SUCCESS);
    Transfer(TRUE, FALSE, STATUS_IO_DEVICE_ERROR);
    Transfer(TRUE, FALSE, STATUS_CANCELLED);
    Transfer(FALSE, FALSE, STATUS_SUCCESS);
    Mode = NoWorker;
    Transfer(TRUE, FALSE, STATUS_INSUFFICIENT_RESOURCES);
    return HOST_CHECK_DONE();
}
