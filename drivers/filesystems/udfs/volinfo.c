/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Volume information queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

#define UDFS_FS_NAME L"UDF"
#define UDFS_FS_FLAGS (FILE_CASE_SENSITIVE_SEARCH | FILE_CASE_PRESERVED_NAMES | FILE_UNICODE_ON_DISK | \
                       FILE_RETURNS_CLEANUP_RESULT_INFO | FILE_READ_ONLY_VOLUME | FILE_SUPPORTS_HARD_LINKS | \
                       FILE_SUPPORTS_OPEN_BY_FILE_ID)
#define UDFS_MAX_COMPONENT 254

static
ULONGLONG
UdfsTotalBlocks(
    _In_ PUDFS_VCB Vcb)
{
    ULONG Index;

    for (Index = 0; Index < Vcb->PartitionCount; Index++)
    {
        if (!Vcb->Partitions[Index].Metadata)
            return (ULONGLONG)Vcb->Partitions[Index].Start + Vcb->Partitions[Index].Length;
    }
    return Vcb->Sectors;
}

static
NTSTATUS
UdfsQueryVolume(
    _In_ PUDFS_VCB Vcb,
    _In_ FS_INFORMATION_CLASS Class,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Information)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Used, Copied;

    *Information = 0;

    switch (Class)
    {
        case FileFsVolumeInformation:
        {
            PFILE_FS_VOLUME_INFORMATION Info = Buffer;

            if (Length < FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel)) return STATUS_INFO_LENGTH_MISMATCH;
            Info->VolumeCreationTime = UdfsTime(&Vcb->RecordingTime);
            Info->VolumeSerialNumber = Vcb->Serial;
            Info->VolumeLabelLength = Vcb->LabelLength;
            Info->SupportsObjects = FALSE;
            Copied = min(Length - FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel), (ULONG)Vcb->LabelLength);
            RtlCopyMemory(Info->VolumeLabel, Vcb->Label, Copied);
            Used = FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel) + Copied;
            if (Copied < Vcb->LabelLength) Status = STATUS_BUFFER_OVERFLOW;
            break;
        }

        case FileFsSizeInformation:
        {
            PFILE_FS_SIZE_INFORMATION Info = Buffer;

            if (Length < sizeof(*Info)) return STATUS_INFO_LENGTH_MISMATCH;
            Info->TotalAllocationUnits.QuadPart = (LONGLONG)UdfsTotalBlocks(Vcb);
            Info->AvailableAllocationUnits.QuadPart = 0;
            Info->SectorsPerAllocationUnit = Vcb->BlockSize / Vcb->SectorSize;
            Info->BytesPerSector = Vcb->SectorSize;
            Used = sizeof(*Info);
            break;
        }

        case FileFsFullSizeInformation:
        {
            PFILE_FS_FULL_SIZE_INFORMATION Info = Buffer;

            if (Length < sizeof(*Info)) return STATUS_INFO_LENGTH_MISMATCH;
            Info->TotalAllocationUnits.QuadPart = (LONGLONG)UdfsTotalBlocks(Vcb);
            Info->CallerAvailableAllocationUnits.QuadPart = 0;
            Info->ActualAvailableAllocationUnits.QuadPart = 0;
            Info->SectorsPerAllocationUnit = Vcb->BlockSize / Vcb->SectorSize;
            Info->BytesPerSector = Vcb->SectorSize;
            Used = sizeof(*Info);
            break;
        }

        case FileFsDeviceInformation:
        {
            PFILE_FS_DEVICE_INFORMATION Info = Buffer;

            if (Length < sizeof(*Info)) return STATUS_INFO_LENGTH_MISMATCH;
            Info->DeviceType = Vcb->TargetDeviceObject->DeviceType;
            Info->Characteristics = Vcb->TargetDeviceObject->Characteristics;
            Used = sizeof(*Info);
            break;
        }

        case FileFsAttributeInformation:
        {
            PFILE_FS_ATTRIBUTE_INFORMATION Info = Buffer;
            ULONG NameLength = sizeof(UDFS_FS_NAME) - sizeof(WCHAR);

            if (Length < FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName)) return STATUS_INFO_LENGTH_MISMATCH;
            Info->FileSystemAttributes = UDFS_FS_FLAGS | (Vcb->Revision >= 0x0200 ? FILE_NAMED_STREAMS : 0);
            Info->MaximumComponentNameLength = UDFS_MAX_COMPONENT;
            Info->FileSystemNameLength = NameLength;
            Copied = min(Length - FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName), NameLength);
            RtlCopyMemory(Info->FileSystemName, UDFS_FS_NAME, Copied);
            Used = FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName) + Copied;
            if (Copied < NameLength) Status = STATUS_BUFFER_OVERFLOW;
            break;
        }

        case FileFsSectorSizeInformation:
        {
            PFILE_FS_SECTOR_SIZE_INFORMATION Info = Buffer;

            if (Length < sizeof(*Info)) return STATUS_INFO_LENGTH_MISMATCH;
            RtlZeroMemory(Info, sizeof(*Info));
            Info->LogicalBytesPerSector = Vcb->SectorSize;
            Info->PhysicalBytesPerSectorForAtomicity = Vcb->SectorSize;
            Info->PhysicalBytesPerSectorForPerformance = Vcb->SectorSize;
            Info->FileSystemEffectivePhysicalBytesPerSectorForAtomicity = Vcb->SectorSize;
            Info->Flags = SSINFO_FLAGS_ALIGNED_DEVICE | SSINFO_FLAGS_PARTITION_ALIGNED_ON_DEVICE;
            Used = sizeof(*Info);
            break;
        }

        default:
            return STATUS_INVALID_PARAMETER;
    }

    *Information = Used;
    return Status;
}

NTSTATUS
NTAPI
UdfsDispatchQueryVolumeInformation(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PUDFS_VCB Vcb = UdfsDeviceVcb(DeviceObject);
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (Vcb == NULL) return UdfsCompleteRequest(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    if (Vcb->Dismounted) return UdfsCompleteRequest(Irp, STATUS_VOLUME_DISMOUNTED, 0);

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&Vcb->Resource, TRUE);
    Status = UdfsQueryVolume(Vcb, Stack->Parameters.QueryVolume.FsInformationClass, Irp->AssociatedIrp.SystemBuffer,
                             Stack->Parameters.QueryVolume.Length, &Information);
    ExReleaseResourceLite(&Vcb->Resource);
    KeLeaveCriticalRegion();

    return UdfsCompleteRequest(Irp, Status, Information);
}
