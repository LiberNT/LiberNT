/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Volume-open transfers and synchronous requests to the storage device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

typedef struct _NTFS_VOLUME_IO_CONTEXT
{
    PFILE_OBJECT FileObject;
    LARGE_INTEGER ByteOffset;
    PIRP Irp;
    ULONG WriteLength;
    PIO_WORKITEM WorkItem;
    union
    {
        KEVENT Completed;
        volatile LONG References;
    };
} NTFS_VOLUME_IO_CONTEXT, *PNTFS_VOLUME_IO_CONTEXT;

static IO_WORKITEM_ROUTINE NtfsVolumeWriteWorker;

static
BOOLEAN
NtfsReleaseVolumeWrite(_Inout_ PNTFS_VOLUME_IO_CONTEXT IoContext)
{
    LONG Remaining = InterlockedDecrement(&IoContext->References);

    ASSERT(Remaining == 0 || Remaining == 1);
    return Remaining == 0;
}

static
NTSTATUS
NTAPI
NtfsVolumeIoCompletion(_In_ PDEVICE_OBJECT DeviceObject,
                       _Inout_ PIRP Irp,
                       _In_ PVOID Context)
{
    PNTFS_VOLUME_IO_CONTEXT IoContext = (PNTFS_VOLUME_IO_CONTEXT)Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(IoContext != NULL);
    ASSERT(IoContext->FileObject != NULL);

    if (NT_SUCCESS(Irp->IoStatus.Status) && (IoContext->FileObject->Flags & FO_SYNCHRONOUS_IO))
    {
        IoContext->FileObject->CurrentByteOffset.QuadPart =
            IoContext->ByteOffset.QuadPart + Irp->IoStatus.Information;
    }

    if (IoContext->WriteLength)
    {
        ASSERT(IoContext->Irp == Irp);
        if (!IoContext->WorkItem)
        {
            KeSetEvent(&IoContext->Completed, IO_NO_INCREMENT, FALSE);
        }
        else
        {
            if (Irp->PendingReturned)
                IoMarkIrpPending(Irp);
            if (NtfsReleaseVolumeWrite(IoContext))
                IoQueueWorkItem(IoContext->WorkItem, NtfsVolumeWriteWorker, DelayedWorkQueue, IoContext);
        }
        return STATUS_MORE_PROCESSING_REQUIRED;
    }
    ExFreePoolWithTag(IoContext, TAG_NTFS);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsCheckVolumeIoAccess(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _In_ PFILE_OBJECT FileObject,
                        _In_ BOOLEAN Write)
{
    NTSTATUS Status;

    if (!Write)
    {
        if (ReadBooleanAcquire(&VolCB->DeviceRemoved) || ReadBooleanAcquire(&FileCB->VolumeUnlocked))
            return STATUS_VOLUME_DISMOUNTED;
        return (FileCB->DesiredAccess & FILE_READ_DATA) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
    }

    if (!(FileCB->DesiredAccess & (FILE_WRITE_DATA | FILE_APPEND_DATA)))
        return STATUS_ACCESS_DENIED;

    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (VolCB->DeviceRemoved || FileCB->VolumeUnlocked)
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (VolCB->Dismounted)
        Status = FileCB->DismountedVolume ? STATUS_SUCCESS : STATUS_VOLUME_DISMOUNTED;
    else if (VolCB->Dismounting)
        Status = STATUS_DEVICE_BUSY;
    else if (VolCB->VolumeLockOwner != FileObject || VolCB->VolumeLockPending)
        Status = STATUS_ACCESS_DENIED;
    else
        Status = STATUS_SUCCESS;
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);
    return Status;
}

static
NTSTATUS
NtfsValidateVolumeIo(_In_opt_ PVolumeContextBlock VolCB,
                     _In_opt_ PFileContextBlock FileCB,
                     _In_opt_ PFILE_OBJECT FileObject,
                     _In_ LARGE_INTEGER ByteOffset,
                     _In_ ULONG Length,
                     _In_ BOOLEAN Write)
{
    NTSTATUS Status;

    if (!VolCB || !FileCB || !FileCB->IsVolumeOpen || !FileObject ||
        !VolCB->StorageDevice || !VolCB->BytesPerSector)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (FileCB->CleanupComplete)
        return STATUS_FILE_CLOSED;

    Status = NtfsCheckVolumeIoAccess(VolCB, FileCB, FileObject, Write);
    if (!NT_SUCCESS(Status))
        return Status;

    if (ByteOffset.QuadPart < 0 ||
        (ByteOffset.QuadPart % VolCB->BytesPerSector) != 0 ||
        (Length % VolCB->BytesPerSector) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsLockVolumeIoBuffer(_Inout_ PIRP Irp,
                       _In_ ULONG Length,
                       _In_ BOOLEAN Write)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Buffer;
    PMDL Mdl;

    ASSERT(Length != 0);
    if (Irp->MdlAddress)
    {
        if (Irp->MdlAddress->Next || MmGetMdlByteCount(Irp->MdlAddress) < Length)
            return STATUS_INVALID_USER_BUFFER;
        return STATUS_SUCCESS;
    }

    Buffer = Irp->AssociatedIrp.SystemBuffer ? Irp->AssociatedIrp.SystemBuffer : Irp->UserBuffer;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;

    Mdl = IoAllocateMdl(Buffer, Length, FALSE, FALSE, Irp);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;
    ASSERT(Irp->MdlAddress == Mdl);

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl,
                            Irp->AssociatedIrp.SystemBuffer ? KernelMode : Irp->RequestorMode,
                            Write ? IoReadAccess : IoWriteAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        Irp->MdlAddress = NULL;
        IoFreeMdl(Mdl);
    }
    return Status;
}

static
NTSTATUS
NtfsCompleteVolumeIo(_Inout_ PIRP Irp,
                     _In_ NTSTATUS Status)
{
    ASSERT(Status != STATUS_PENDING);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

/* The cache may hold the blocks the caller wrote past it, and a reader can bring them back while the write runs. */
static
VOID
NtfsFinishVolumeWrite(_In_ PVolumeContextBlock VolCB,
                      _In_ PNTFS_VOLUME_IO_CONTEXT IoContext)
{
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(IoContext != NULL);
    ASSERT(IoContext->WriteLength != 0);
    Irp = IoContext->Irp;
    ASSERT(Irp != NULL);
    NtfsDiskDropCleanRangeKm(VolCB->StorageDevice, (ULONGLONG)IoContext->ByteOffset.QuadPart,
                             IoContext->WriteLength);
    if (IoContext->WorkItem)
        IoFreeWorkItem(IoContext->WorkItem);
    ExFreePoolWithTag(IoContext, TAG_NTFS);
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
}

static
VOID
NTAPI
NtfsVolumeWriteWorker(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                      _In_opt_ PVOID Context)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    NtfsFinishVolumeWrite(VolumeDeviceObject->DeviceExtension, Context);
}

NTSTATUS
NtfsForwardVolumeIo(_In_ PVolumeContextBlock VolCB,
                    _In_ PFileContextBlock FileCB,
                    _Inout_ PIRP Irp,
                    _In_ BOOLEAN Write)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpSp->FileObject;
    LARGE_INTEGER ByteOffset = Write ? IrpSp->Parameters.Write.ByteOffset : IrpSp->Parameters.Read.ByteOffset;
    ULONG Length = Write ? IrpSp->Parameters.Write.Length : IrpSp->Parameters.Read.Length;
    PNTFS_VOLUME_IO_CONTEXT IoContext;
    PIO_STACK_LOCATION NextIrpSp;
    BOOLEAN Wait = FALSE;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    Status = NtfsValidateVolumeIo(VolCB, FileCB, FileObject, ByteOffset, Length, Write);
    if (!NT_SUCCESS(Status) || Length == 0)
        return NtfsCompleteVolumeIo(Irp, Status);

    Status = NtfsLockVolumeIoBuffer(Irp, Length, Write);
    if (!NT_SUCCESS(Status))
        return NtfsCompleteVolumeIo(Irp, Status);

    IoContext = (PNTFS_VOLUME_IO_CONTEXT)ExAllocatePoolZero(NonPagedPoolNx, sizeof(*IoContext), TAG_NTFS);
    if (!IoContext)
        return NtfsCompleteVolumeIo(Irp, STATUS_INSUFFICIENT_RESOURCES);
    IoContext->FileObject = FileObject;
    IoContext->ByteOffset = ByteOffset;
    if (Write)
    {
        ASSERT(IrpSp->DeviceObject != NULL);
        ASSERT(IrpSp->DeviceObject->DeviceExtension == VolCB);
        IoContext->Irp = Irp;
        IoContext->WriteLength = Length;
        Wait = IoIsOperationSynchronous(Irp);
        if (Wait)
            KeInitializeEvent(&IoContext->Completed, NotificationEvent, FALSE);
        else
        {
            IoContext->WorkItem = IoAllocateWorkItem(IrpSp->DeviceObject);
            if (!IoContext->WorkItem)
            {
                ExFreePoolWithTag(IoContext, TAG_NTFS);
                return NtfsCompleteVolumeIo(Irp, STATUS_INSUFFICIENT_RESOURCES);
            }
            IoContext->References = 2;
        }
        NtfsDiskDropCleanRangeKm(VolCB->StorageDevice, (ULONGLONG)ByteOffset.QuadPart, Length);
    }

    IoCopyCurrentIrpStackLocationToNext(Irp);
    NextIrpSp = IoGetNextIrpStackLocation(Irp);
    NextIrpSp->Flags |= SL_OVERRIDE_VERIFY_VOLUME;
    NextIrpSp->FileObject = NULL;
    IoSetCompletionRoutine(Irp, NtfsVolumeIoCompletion, IoContext, TRUE, TRUE, TRUE);
    Status = IoCallDriver(VolCB->StorageDevice, Irp);
    if (!Write)
        return Status;
    if (Wait)
    {
        ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
        KeWaitForSingleObject(&IoContext->Completed, Executive, KernelMode, FALSE, NULL);
        Status = Irp->IoStatus.Status;
    }
    else if (!NtfsReleaseVolumeWrite(IoContext))
    {
        ASSERT(Status == STATUS_PENDING);
        return Status;
    }
    NtfsFinishVolumeWrite(VolCB, IoContext);
    return Status;
}

NTSTATUS
DeviceIoControl(_In_ PDEVICE_OBJECT DeviceObject,
                _In_ ULONG ControlCode,
                _In_reads_bytes_opt_(InputBufferSize) PVOID InputBuffer,
                _In_ ULONG InputBufferSize,
                _Out_writes_bytes_opt_(*OutputBufferSize) PVOID OutputBuffer,
                _Inout_opt_ PULONG OutputBufferSize,
                _In_ BOOLEAN Override)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DeviceObject != NULL);
    ASSERT(OutputBufferSize == NULL || *OutputBufferSize == 0 || OutputBuffer != NULL);

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(ControlCode,
                                        DeviceObject,
                                        InputBuffer,
                                        InputBufferSize,
                                        OutputBuffer,
                                        OutputBufferSize ? *OutputBufferSize : 0,
                                        FALSE,
                                        &Event,
                                        &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (Override)
        IoGetNextIrpStackLocation(Irp)->Flags |= SL_OVERRIDE_VERIFY_VOLUME;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    if (OutputBufferSize)
        *OutputBufferSize = (ULONG)IoStatus.Information;
    return Status;
}
