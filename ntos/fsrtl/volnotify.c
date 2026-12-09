/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What a file system tells the rest of the system about its volume
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <ntddstor.h>
#include <ioevent.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

#define FSRTL_VOLUME_TAG 'vRsF'

/* PRIVATE FUNCTIONS **********************************************************/

static
const GUID *
FsRtlpVolumeEventGuid(
    _In_ ULONG EventCode)
{
    switch (EventCode)
    {
        case FSRTL_VOLUME_DISMOUNT: return &GUID_IO_VOLUME_DISMOUNT;
        case FSRTL_VOLUME_DISMOUNT_FAILED:
            return &GUID_IO_VOLUME_DISMOUNT_FAILED;
        case FSRTL_VOLUME_LOCK: return &GUID_IO_VOLUME_LOCK;
        case FSRTL_VOLUME_LOCK_FAILED: return &GUID_IO_VOLUME_LOCK_FAILED;
        case FSRTL_VOLUME_UNLOCK: return &GUID_IO_VOLUME_UNLOCK;
        case FSRTL_VOLUME_MOUNT: return &GUID_IO_VOLUME_MOUNT;
        case FSRTL_VOLUME_PREPARING_EJECT:
            return &GUID_IO_VOLUME_PREPARING_EJECT;
        case FSRTL_VOLUME_CHANGE_SIZE: return &GUID_IO_VOLUME_CHANGE_SIZE;
        case FSRTL_VOLUME_NEEDS_CHKDSK: return &GUID_IO_VOLUME_NEED_CHKDSK;
        case FSRTL_VOLUME_WORM_NEAR_FULL: return &GUID_IO_VOLUME_WORM_NEAR_FULL;
        case FSRTL_VOLUME_WEARING_OUT: return &GUID_IO_VOLUME_WEARING_OUT;
        case FSRTL_VOLUME_FORCED_CLOSED: return &GUID_IO_VOLUME_FORCE_CLOSED;
        case FSRTL_VOLUME_INFO_MAKE_COMPAT: return &GUID_IO_VOLUME_INFO_MAKE_COMPAT;
        case FSRTL_VOLUME_BACKGROUND_FORMAT: return &GUID_IO_VOLUME_BACKGROUND_FORMAT;
        default: return NULL;
    }
}

static
VOID
NTAPI
FsRtlpVolumeEventComplete(
    _Inout_opt_ PVOID Context)
{
    if (Context != NULL) ExFreePoolWithTag(Context, FSRTL_VOLUME_TAG);
}

static
NTSTATUS
FsRtlpQueryStorageProperty(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ STORAGE_PROPERTY_ID PropertyId,
    _Out_writes_bytes_(Length) PVOID Descriptor,
    _In_ ULONG Length)
{
    STORAGE_PROPERTY_QUERY Query;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    RtlZeroMemory(&Query, sizeof(Query));
    Query.PropertyId = PropertyId;
    Query.QueryType = PropertyStandardQuery;

    RtlZeroMemory(Descriptor, Length);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    Irp = IoBuildDeviceIoControlRequest(IOCTL_STORAGE_QUERY_PROPERTY,
                                        DeviceObject,
                                        &Query,
                                        sizeof(Query),
                                        Descriptor,
                                        Length,
                                        FALSE,
                                        &Event,
                                        &IoStatus);

    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(DeviceObject, Irp);

    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    return Status;
}

static
NTSTATUS
FsRtlpQueryPartitionStart(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PULONGLONG Start)
{
    PARTITION_INFORMATION_EX Partition;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();

    *Start = 0;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_DISK_GET_PARTITION_INFO_EX,
                                        DeviceObject,
                                        NULL,
                                        0,
                                        &Partition,
                                        sizeof(Partition),
                                        FALSE,
                                        &Event,
                                        &IoStatus);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status) && IoStatus.Information < sizeof(Partition)) Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status)) *Start = (ULONGLONG)Partition.StartingOffset.QuadPart;
    return Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
FsRtlNotifyVolumeEvent(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG EventCode)
{
    PTARGET_DEVICE_CUSTOM_NOTIFICATION Notification;
    PDEVICE_OBJECT Target;
    const GUID *Event;
    NTSTATUS Status;

    PAGED_CODE();

    Event = FsRtlpVolumeEventGuid(EventCode);
    if (Event == NULL) return STATUS_INVALID_PARAMETER;

    Status = IoGetRelatedTargetDevice(FileObject, &Target);
    if (!NT_SUCCESS(Status)) return Status;

    Notification = ExAllocatePoolWithTag(NonPagedPool,
                                         sizeof(*Notification),
                                         FSRTL_VOLUME_TAG);

    if (Notification == NULL)
    {
        ObDereferenceObject(Target);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Notification, sizeof(*Notification));
    Notification->Version = 1;
    Notification->Size = sizeof(*Notification);
    Notification->Event = *Event;
    Notification->FileObject = FileObject;
    Notification->NameBufferOffset = -1;

    Status = IoReportTargetDeviceChangeAsynchronous(Target,
                                                    Notification,
                                                    FsRtlpVolumeEventComplete,
                                                    Notification);
    ObDereferenceObject(Target);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Notification, FSRTL_VOLUME_TAG);
        return Status;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FsRtlNotifyVolumeEventEx(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG EventCode,
    _In_ PTARGET_DEVICE_CUSTOM_NOTIFICATION Event)
{
    PDEVICE_OBJECT Target;
    const GUID *Guid;
    NTSTATUS Status;

    PAGED_CODE();

    if (Event == NULL)
        return FsRtlNotifyVolumeEvent(FileObject, EventCode);

    Status = IoGetRelatedTargetDevice(FileObject, &Target);
    if (!NT_SUCCESS(Status))
        return Status;
    Guid = FsRtlpVolumeEventGuid(EventCode);
    if (Guid == NULL)
    {
        ObDereferenceObject(Target);
        return STATUS_INVALID_PARAMETER;
    }
    Event->Event = *Guid;
    if (EventCode >= FSRTL_VOLUME_DISMOUNT && EventCode <= FSRTL_VOLUME_UNLOCK)
        IoReportTargetDeviceChange(Target, Event);
    else
        IoReportTargetDeviceChangeAsynchronous(Target, Event, NULL, NULL);
    ObDereferenceObject(Target);
    return STATUS_SUCCESS;
}

VOID
NTAPI
FsRtlDismountComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ NTSTATUS DismountStatus)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(DismountStatus);

    /* TODO: what this routine is to do after a dismount is not published anywhere; doing nothing leaves every documented caller unaffected */
}

NTSTATUS
NTAPI
FsRtlGetSectorSizeInformation(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PFILE_FS_SECTOR_SIZE_INFORMATION SectorSizeInfo)
{
    STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR Alignment;
    DEVICE_SEEK_PENALTY_DESCRIPTOR SeekPenalty;
    DEVICE_TRIM_DESCRIPTOR Trim;
    ULONGLONG PartitionStart;
    NTSTATUS Status;

    PAGED_CODE();

    if ((DeviceObject == NULL) || (SectorSizeInfo == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = FsRtlpQueryStorageProperty(DeviceObject,
                                        StorageAccessAlignmentProperty,
                                        &Alignment,
                                        sizeof(Alignment));

    if (!NT_SUCCESS(Status)) return Status;

    if ((Alignment.BytesPerLogicalSector == 0) ||
        (Alignment.BytesPerPhysicalSector == 0))
    {
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    RtlZeroMemory(SectorSizeInfo, sizeof(*SectorSizeInfo));

    SectorSizeInfo->LogicalBytesPerSector = Alignment.BytesPerLogicalSector;
    SectorSizeInfo->PhysicalBytesPerSectorForAtomicity =
        Alignment.BytesPerPhysicalSector;
    SectorSizeInfo->PhysicalBytesPerSectorForPerformance =
        Alignment.BytesPerPhysicalSector;
    SectorSizeInfo->FileSystemEffectivePhysicalBytesPerSectorForAtomicity =
        Alignment.BytesPerPhysicalSector;
    SectorSizeInfo->ByteOffsetForSectorAlignment =
        Alignment.BytesOffsetForSectorAlignment;
    SectorSizeInfo->ByteOffsetForPartitionAlignment = SSINFO_OFFSET_UNKNOWN;

    if (Alignment.BytesOffsetForSectorAlignment == 0)
    {
        SectorSizeInfo->Flags |= SSINFO_FLAGS_ALIGNED_DEVICE;
    }

    if (Alignment.BytesOffsetForSectorAlignment != SSINFO_OFFSET_UNKNOWN &&
        NT_SUCCESS(FsRtlpQueryPartitionStart(DeviceObject, &PartitionStart)))
    {
        ULONG Physical = Alignment.BytesPerPhysicalSector;
        ULONG Offset = (ULONG)((Physical - ((PartitionStart + Physical - Alignment.BytesOffsetForSectorAlignment % Physical) %
                                            Physical)) % Physical);

        ASSERT(Offset < Physical);
        SectorSizeInfo->ByteOffsetForPartitionAlignment = Offset;
        if (Offset == 0)
        {
            SectorSizeInfo->Flags |= SSINFO_FLAGS_PARTITION_ALIGNED_ON_DEVICE;
        }
    }

    if (NT_SUCCESS(FsRtlpQueryStorageProperty(DeviceObject,
                                              StorageDeviceSeekPenaltyProperty,
                                              &SeekPenalty,
                                              sizeof(SeekPenalty))) &&
        !SeekPenalty.IncursSeekPenalty)
    {
        SectorSizeInfo->Flags |= SSINFO_FLAGS_NO_SEEK_PENALTY;
    }

    if (NT_SUCCESS(FsRtlpQueryStorageProperty(DeviceObject,
                                              StorageDeviceTrimProperty,
                                              &Trim,
                                              sizeof(Trim))) &&
        Trim.TrimEnabled)
    {
        SectorSizeInfo->Flags |= SSINFO_FLAGS_TRIM_ENABLED;
    }

    return STATUS_SUCCESS;
}

/* EOF */
