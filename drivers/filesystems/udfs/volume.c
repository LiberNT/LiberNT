/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Recognizing, mounting, verifying and tearing down a volume
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

typedef struct _UDFS_DESCRIPTORS
{
    UDF_PRIMARY_VOLUME_DESCRIPTOR Pvd;
    BOOLEAN HasPvd;
    UDF_PARTITION_DESCRIPTOR Pd[UDFS_MAX_PARTITIONS];
    ULONG PdCount;
    PUCHAR Lvd;
    ULONG LvdLength;
    ULONG LvdSequence;
    ULONG Crc;
} UDFS_DESCRIPTORS, *PUDFS_DESCRIPTORS;

static
VOID
UdfsFreeDescriptors(
    _Inout_ PUDFS_DESCRIPTORS Descriptors)
{
    if (Descriptors->Lvd != NULL) ExFreePoolWithTag(Descriptors->Lvd, TAG_UDFS);
    RtlZeroMemory(Descriptors, sizeof(*Descriptors));
}

static
BOOLEAN
UdfsHasNsr(
    _In_ PDEVICE_OBJECT Device,
    _In_ ULONG SectorSize,
    _In_ PUCHAR Buffer)
{
    ULONGLONG Offset = UDF_VRS_FIRST_SECTOR * UDF_SECTOR_SIZE;
    ULONG Step = max(SectorSize, UDF_SECTOR_SIZE), Index;
    BOOLEAN Extended = FALSE;

    for (Index = 0; Index < UDF_VRS_MAX_SECTORS; Index++, Offset += Step)
    {
        const UDF_VOLUME_STRUCTURE_DESCRIPTOR *Vsd = (const UDF_VOLUME_STRUCTURE_DESCRIPTOR *)Buffer;

        if (!NT_SUCCESS(UdfsReadSectors(Device, Offset, Buffer, Step, TRUE))) return FALSE;
        if (Vsd->Type != 0 && Vsd->Type != 1 && Vsd->Type != 2 && Vsd->Type != 3 && Vsd->Type != 255) return FALSE;
        if (RtlCompareMemory(Vsd->Identifier, "BEA01", 5) == 5) Extended = TRUE;
        else if (RtlCompareMemory(Vsd->Identifier, "TEA01", 5) == 5) Extended = FALSE;
        else if (Extended &&
                 (RtlCompareMemory(Vsd->Identifier, "NSR02", 5) == 5 || RtlCompareMemory(Vsd->Identifier, "NSR03", 5) == 5))
            return TRUE;
        else if (RtlCompareMemory(Vsd->Identifier, "CD001", 5) != 5 && RtlCompareMemory(Vsd->Identifier, "CDW02", 5) != 5 &&
                 RtlCompareMemory(Vsd->Identifier, "BOOT2", 5) != 5 && !Extended)
            return FALSE;
    }
    return FALSE;
}

static
BOOLEAN
UdfsReadAnchor(
    _In_ PDEVICE_OBJECT Device,
    _In_ ULONG SectorSize,
    _In_ ULONG Sectors,
    _In_ PUCHAR Buffer,
    _Out_ PUDF_ANCHOR Anchor)
{
    ULONG Candidates[3], Index;

    Candidates[0] = UDF_ANCHOR_SECTOR;
    Candidates[1] = Sectors - 1;
    Candidates[2] = (Sectors > UDF_ANCHOR_SECTOR + 1) ? Sectors - 1 - UDF_ANCHOR_SECTOR : 0;

    for (Index = 0; Index < RTL_NUMBER_OF(Candidates); Index++)
    {
        if (Candidates[Index] < UDF_ANCHOR_SECTOR || Candidates[Index] >= Sectors) continue;
        if (!NT_SUCCESS(UdfsReadSectors(Device, (ULONGLONG)Candidates[Index] * SectorSize, Buffer, SectorSize, TRUE))) continue;
        if (!UdfsCheckTag(Buffer, SectorSize, UDF_TAG_AVDP, Candidates[Index])) continue;
        RtlCopyMemory(Anchor, Buffer, sizeof(*Anchor));
        return TRUE;
    }
    return FALSE;
}

static
NTSTATUS
UdfsReadSequence(
    _In_ PDEVICE_OBJECT Device,
    _In_ ULONG SectorSize,
    _In_ ULONG Sectors,
    _In_ const UDF_EXTENT_AD *Extent,
    _In_ PUCHAR Buffer,
    _Out_ PUDFS_DESCRIPTORS Descriptors)
{
    ULONG Sector = Extent->Location, Count = Extent->Length / SectorSize, Visited = 0;

    RtlZeroMemory(Descriptors, sizeof(*Descriptors));

    while (Count != 0)
    {
        const UDF_TAG *Tag = (const UDF_TAG *)Buffer;

        if (++Visited > UDFS_MAX_VDS_SECTORS || Sector >= Sectors) return STATUS_FILE_CORRUPT_ERROR;
        if (!NT_SUCCESS(UdfsReadSectors(Device, (ULONGLONG)Sector * SectorSize, Buffer, SectorSize, TRUE)))
            return STATUS_FILE_CORRUPT_ERROR;
        if (Tag->Identifier == UDF_TAG_TD && UdfsCheckTag(Buffer, SectorSize, UDF_TAG_TD, Sector)) break;
        if (!UdfsCheckTag(Buffer, SectorSize, Tag->Identifier, Sector)) return STATUS_FILE_CORRUPT_ERROR;
        Descriptors->Crc = Descriptors->Crc * 31 + Tag->Crc;

        switch (Tag->Identifier)
        {
            case UDF_TAG_PVD:
            {
                const UDF_PRIMARY_VOLUME_DESCRIPTOR *Pvd = (const UDF_PRIMARY_VOLUME_DESCRIPTOR *)Buffer;

                if (!Descriptors->HasPvd || Pvd->SequenceNumber >= Descriptors->Pvd.SequenceNumber)
                {
                    RtlCopyMemory(&Descriptors->Pvd, Pvd, sizeof(*Pvd));
                    Descriptors->HasPvd = TRUE;
                }
                break;
            }
            case UDF_TAG_VDP:
            {
                const UDF_EXTENT_AD *Next = (const UDF_EXTENT_AD *)(Buffer + sizeof(UDF_TAG) + sizeof(ULONG));

                Sector = Next->Location;
                Count = Next->Length / SectorSize;
                continue;
            }
            case UDF_TAG_PD:
            {
                const UDF_PARTITION_DESCRIPTOR *Pd = (const UDF_PARTITION_DESCRIPTOR *)Buffer;
                ULONG Index;

                for (Index = 0; Index < Descriptors->PdCount; Index++)
                {
                    if (Descriptors->Pd[Index].Number == Pd->Number) break;
                }
                if (Index == Descriptors->PdCount)
                {
                    if (Descriptors->PdCount == UDFS_MAX_PARTITIONS) return STATUS_FILE_CORRUPT_ERROR;
                    Descriptors->PdCount++;
                }
                else if (Pd->SequenceNumber < Descriptors->Pd[Index].SequenceNumber)
                {
                    break;
                }
                RtlCopyMemory(&Descriptors->Pd[Index], Pd, sizeof(*Pd));
                break;
            }
            case UDF_TAG_LVD:
            {
                const UDF_LOGICAL_VOLUME_DESCRIPTOR *Lvd = (const UDF_LOGICAL_VOLUME_DESCRIPTOR *)Buffer;
                ULONG Length = sizeof(UDF_TAG) + Tag->CrcLength;

                if (Length < FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, PartitionMaps) ||
                    Lvd->MapTableLength > Length - FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, PartitionMaps))
                    return STATUS_FILE_CORRUPT_ERROR;
                if (Descriptors->Lvd != NULL && Lvd->SequenceNumber < Descriptors->LvdSequence) break;
                if (Descriptors->Lvd != NULL) ExFreePoolWithTag(Descriptors->Lvd, TAG_UDFS);
                Descriptors->Lvd = ExAllocatePoolWithTag(PagedPool, Length, TAG_UDFS);
                if (Descriptors->Lvd == NULL) return STATUS_INSUFFICIENT_RESOURCES;
                RtlCopyMemory(Descriptors->Lvd, Lvd, Length);
                Descriptors->LvdLength = Length;
                Descriptors->LvdSequence = Lvd->SequenceNumber;
                break;
            }
            default:
                break;
        }
        Sector++;
        Count--;
    }

    if (!Descriptors->HasPvd || Descriptors->Lvd == NULL || Descriptors->PdCount == 0) return STATUS_FILE_CORRUPT_ERROR;
    return STATUS_SUCCESS;
}

static
NTSTATUS
UdfsLoadPartitions(
    _Inout_ PUDFS_VCB Vcb,
    _In_ const UDFS_DESCRIPTORS *Descriptors)
{
    const UDF_LOGICAL_VOLUME_DESCRIPTOR *Lvd = (const UDF_LOGICAL_VOLUME_DESCRIPTOR *)Descriptors->Lvd;
    const UCHAR *Maps = Lvd->PartitionMaps;
    ULONG Offset = 0, Index, Pd;
    NTSTATUS Status;

    if (Lvd->NumberOfPartitionMaps == 0 || Lvd->NumberOfPartitionMaps > UDFS_MAX_PARTITIONS) return STATUS_FILE_CORRUPT_ERROR;

    for (Index = 0; Index < Lvd->NumberOfPartitionMaps; Index++)
    {
        PUDFS_PARTITION Partition = &Vcb->Partitions[Index];
        UCHAR Type, Length;
        USHORT Number;

        if (Offset + 2 > Lvd->MapTableLength) return STATUS_FILE_CORRUPT_ERROR;
        Type = Maps[Offset];
        Length = Maps[Offset + 1];
        if (Length < 6 || Offset + Length > Lvd->MapTableLength) return STATUS_FILE_CORRUPT_ERROR;

        if (Type == UDF_PARTITION_MAP_TYPE1)
        {
            Number = ((const UDF_PARTITION_MAP_TYPE1_ENTRY *)(Maps + Offset))->PartitionNumber;
        }
        else if (Type == UDF_PARTITION_MAP_TYPE2 && Length >= sizeof(UDF_PARTITION_MAP_METADATA))
        {
            const UDF_PARTITION_MAP_METADATA *Meta = (const UDF_PARTITION_MAP_METADATA *)(Maps + Offset);

            /* TODO: virtual (VAT) and sparable partitions of rewritable media are not mapped */
            if (RtlCompareMemory(Meta->PartitionTypeIdentifier.Identifier, "*UDF Metadata Partition", 23) != 23)
                return STATUS_UNRECOGNIZED_VOLUME;
            Number = Meta->PartitionNumber;
            Partition->Metadata = TRUE;
            Partition->Start = Meta->MetadataFileLocation;
            Partition->Length = Meta->MetadataMirrorFileLocation;
        }
        else
        {
            return STATUS_UNRECOGNIZED_VOLUME;
        }

        Partition->Number = Number;
        for (Pd = 0; Pd < Descriptors->PdCount && Descriptors->Pd[Pd].Number != Number; Pd++);
        if (Pd == Descriptors->PdCount) return STATUS_FILE_CORRUPT_ERROR;
        if (!Partition->Metadata)
        {
            Partition->Start = Descriptors->Pd[Pd].StartingLocation;
            Partition->Length = Descriptors->Pd[Pd].Length;
            if (Partition->Start >= Vcb->Sectors || Partition->Length > Vcb->Sectors - Partition->Start)
                return STATUS_FILE_CORRUPT_ERROR;
        }
        Offset += Length;
    }
    Vcb->PartitionCount = Lvd->NumberOfPartitionMaps;

    for (Index = 0; Index < Vcb->PartitionCount; Index++)
    {
        PUDFS_PARTITION Partition = &Vcb->Partitions[Index];
        UDF_LB_ADDR Location;
        ULONG Physical;

        if (!Partition->Metadata) continue;
        for (Physical = 0; Physical < Vcb->PartitionCount; Physical++)
        {
            if (!Vcb->Partitions[Physical].Metadata && Vcb->Partitions[Physical].Number == Partition->Number) break;
        }
        if (Physical == Vcb->PartitionCount) return STATUS_FILE_CORRUPT_ERROR;
        Partition->Physical = (USHORT)Physical;

        Location.Partition = (USHORT)Physical;
        Location.Block = Partition->Start;
        Status = UdfsLoadIcb(Vcb, &Location, &Partition->MetadataFile);
        if (!NT_SUCCESS(Status) || Partition->MetadataFile.FileType != UDF_ICB_FILE_TYPE_METADATA)
        {
            UdfsFreeIcb(&Partition->MetadataFile);
            Location.Block = Partition->Length;
            Status = UdfsLoadIcb(Vcb, &Location, &Partition->MetadataFile);
            if (NT_SUCCESS(Status) && Partition->MetadataFile.FileType != UDF_ICB_FILE_TYPE_METADATA_MIRROR)
                Status = STATUS_FILE_CORRUPT_ERROR;
        }
        if (!NT_SUCCESS(Status)) return Status;
        Partition->Start = 0;
        Partition->Length = (ULONG)min(Partition->MetadataFile.InformationLength / Vcb->BlockSize, MAXULONG);
    }
    return STATUS_SUCCESS;
}

static
ULONG
UdfsSerial(
    _In_reads_bytes_(Length) const UCHAR *Descriptor,
    _In_ ULONG Length)
{
    UCHAR Sums[4] = { 0 };
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Sums[Index & 3] += Descriptor[Index];
    return Sums[0] | ((ULONG)Sums[1] << 8) | ((ULONG)Sums[2] << 16) | ((ULONG)Sums[3] << 24);
}

static
NTSTATUS
UdfsLoadFileSet(
    _Inout_ PUDFS_VCB Vcb,
    _In_ const UDF_LOGICAL_VOLUME_DESCRIPTOR *Lvd,
    _Inout_ PVPB Vpb)
{
    const UDF_LONG_AD *Location = &Lvd->FileSetDescriptorLocation;
    PUDF_FILE_SET_DESCRIPTOR Fsd;
    UDFS_ICB Root;
    NTSTATUS Status;

    Fsd = ExAllocatePoolWithTag(PagedPool, Vcb->BlockSize, TAG_UDFS_IO);
    if (Fsd == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = UdfsReadBlocks(Vcb, Location->Location.Partition, Location->Location.Block, 1, Fsd);
    if (NT_SUCCESS(Status) && !UdfsCheckTag(Fsd, Vcb->BlockSize, UDF_TAG_FSD, Location->Location.Block))
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (NT_SUCCESS(Status))
    {
        WCHAR Label[128];
        USHORT Length = 0;

        if (!NT_SUCCESS(UdfsDecodeDString(Fsd->LogicalVolumeIdentifier, sizeof(Fsd->LogicalVolumeIdentifier), Label,
                                          RTL_NUMBER_OF(Label), &Length)))
        {
            Length = 0;
        }
        Length = min(Length, MAXIMUM_VOLUME_LABEL_LENGTH);
        RtlCopyMemory(Vcb->Label, Label, Length);
        Vcb->LabelLength = Length;
        RtlCopyMemory(Vpb->VolumeLabel, Label, Length);
        Vpb->VolumeLabelLength = Length;
        Vcb->Serial = UdfsSerial((const UCHAR *)Fsd, sizeof(UDF_FILE_SET_DESCRIPTOR));
        Vpb->SerialNumber = Vcb->Serial;
        Vcb->Root = Fsd->RootDirectory.Location;
        Status = UdfsLoadIcb(Vcb, &Vcb->Root, &Root);
        if (NT_SUCCESS(Status))
        {
            if (Root.FileType != UDF_ICB_FILE_TYPE_DIRECTORY) Status = STATUS_FILE_CORRUPT_ERROR;
            UdfsFreeIcb(&Root);
        }
    }

    ExFreePoolWithTag(Fsd, TAG_UDFS_IO);
    return Status;
}

static
VOID
UdfsDeleteVcb(
    _In_ PUDFS_VCB Vcb)
{
    PDEVICE_OBJECT VolumeDevice = Vcb->VolumeDeviceObject;
    KIRQL OldIrql;
    ULONG Index;

    ASSERT(Vcb->References == 0);
    ASSERT(IsListEmpty(&Vcb->FcbList));

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&UdfsGlobal.Resource, TRUE);
    if (Vcb->VcbLinks.Flink != NULL) RemoveEntryList(&Vcb->VcbLinks);
    ExReleaseResourceLite(&UdfsGlobal.Resource);
    KeLeaveCriticalRegion();

    IoAcquireVpbSpinLock(&OldIrql);
    if (Vcb->Vpb != NULL && Vcb->Vpb->DeviceObject == VolumeDevice)
    {
        Vcb->Vpb->DeviceObject = NULL;
        Vcb->Vpb->Flags &= ~VPB_MOUNTED;
    }
    IoReleaseVpbSpinLock(OldIrql);

    for (Index = 0; Index < UDFS_MAX_PARTITIONS; Index++)
        UdfsFreeIcb(&Vcb->Partitions[Index].MetadataFile);
    if (Vcb->NotifySync != NULL) FsRtlNotifyUninitializeSync(&Vcb->NotifySync);
    ExDeleteResourceLite(&Vcb->Resource);
    Vcb->Signature = 0;
    IoDeleteDevice(VolumeDevice);
}

VOID
UdfsReferenceVcb(
    _In_ PUDFS_VCB Vcb)
{
    ASSERT(Vcb->Signature == UDFS_VCB_SIGNATURE);
    ASSERT(Vcb->References > 0);
    InterlockedIncrement((PLONG)&Vcb->References);
}

VOID
UdfsDereferenceVcb(
    _In_ PUDFS_VCB Vcb)
{
    ASSERT(Vcb->Signature == UDFS_VCB_SIGNATURE);
    ASSERT(Vcb->References > 0);
    if (InterlockedDecrement((PLONG)&Vcb->References) == 0) UdfsDeleteVcb(Vcb);
}

static
NTSTATUS
UdfsQueryGeometry(
    _In_ PDEVICE_OBJECT Device,
    _Out_ PULONG SectorSize,
    _Out_ PULONG Sectors)
{
    GET_LENGTH_INFORMATION LengthInfo;
    DISK_GEOMETRY Geometry;
    NTSTATUS Status;

    Status = UdfsDeviceControl(Device, Device->DeviceType == FILE_DEVICE_CD_ROM ? IOCTL_CDROM_GET_DRIVE_GEOMETRY :
                                                                                  IOCTL_DISK_GET_DRIVE_GEOMETRY,
                               &Geometry, sizeof(Geometry), TRUE, NULL);
    if (!NT_SUCCESS(Status)) return Status;
    if (Geometry.BytesPerSector < 512 || Geometry.BytesPerSector > 4096 ||
        (Geometry.BytesPerSector & (Geometry.BytesPerSector - 1)) != 0)
        return STATUS_UNRECOGNIZED_VOLUME;
    *SectorSize = Geometry.BytesPerSector;

    Status = UdfsDeviceControl(Device, IOCTL_DISK_GET_LENGTH_INFO, &LengthInfo, sizeof(LengthInfo), TRUE, NULL);
    if (!NT_SUCCESS(Status)) return Status;
    if (LengthInfo.Length.QuadPart / *SectorSize > MAXULONG) return STATUS_UNRECOGNIZED_VOLUME;
    *Sectors = (ULONG)(LengthInfo.Length.QuadPart / *SectorSize);
    return STATUS_SUCCESS;
}

NTSTATUS
UdfsMountVolume(
    _In_ PDEVICE_OBJECT FsDevice,
    _In_ PDEVICE_OBJECT TargetDevice,
    _In_ PVPB Vpb)
{
    UDFS_DESCRIPTORS Descriptors;
    PDEVICE_OBJECT VolumeDevice = NULL;
    ULONG SectorSize, Sectors;
    UDF_ANCHOR Anchor;
    PUCHAR Buffer;
    PUDFS_VCB Vcb;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&Descriptors, sizeof(Descriptors));
    Status = UdfsQueryGeometry(TargetDevice, &SectorSize, &Sectors);
    if (!NT_SUCCESS(Status)) return (Status == STATUS_INSUFFICIENT_RESOURCES) ? Status : STATUS_UNRECOGNIZED_VOLUME;
    if (Sectors <= UDF_ANCHOR_SECTOR) return STATUS_UNRECOGNIZED_VOLUME;

    Buffer = ExAllocatePoolWithTag(PagedPool, max(SectorSize, UDF_SECTOR_SIZE), TAG_UDFS_IO);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (!UdfsHasNsr(TargetDevice, SectorSize, Buffer) || !UdfsReadAnchor(TargetDevice, SectorSize, Sectors, Buffer, &Anchor))
    {
        ExFreePoolWithTag(Buffer, TAG_UDFS_IO);
        return STATUS_UNRECOGNIZED_VOLUME;
    }

    Status = UdfsReadSequence(TargetDevice, SectorSize, Sectors, &Anchor.MainSequence, Buffer, &Descriptors);
    if (!NT_SUCCESS(Status))
    {
        UdfsFreeDescriptors(&Descriptors);
        Status = UdfsReadSequence(TargetDevice, SectorSize, Sectors, &Anchor.ReserveSequence, Buffer, &Descriptors);
    }
    ExFreePoolWithTag(Buffer, TAG_UDFS_IO);
    if (!NT_SUCCESS(Status))
    {
        UdfsFreeDescriptors(&Descriptors);
        return (Status == STATUS_INSUFFICIENT_RESOURCES) ? Status : STATUS_UNRECOGNIZED_VOLUME;
    }
    if (((PUDF_LOGICAL_VOLUME_DESCRIPTOR)Descriptors.Lvd)->LogicalBlockSize != SectorSize)
    {
        UdfsFreeDescriptors(&Descriptors);
        return STATUS_UNRECOGNIZED_VOLUME;
    }

    Status = IoCreateDevice(UdfsGlobal.DriverObject, sizeof(UDFS_VCB), NULL,
                            FsDevice == UdfsGlobal.CdRomDeviceObject ? FILE_DEVICE_CD_ROM_FILE_SYSTEM :
                                                                       FILE_DEVICE_DISK_FILE_SYSTEM,
                            0, FALSE, &VolumeDevice);
    if (!NT_SUCCESS(Status))
    {
        UdfsFreeDescriptors(&Descriptors);
        return Status;
    }

    Vcb = VolumeDevice->DeviceExtension;
    RtlZeroMemory(Vcb, sizeof(*Vcb));
    Vcb->Signature = UDFS_VCB_SIGNATURE;
    Vcb->VolumeDeviceObject = VolumeDevice;
    Vcb->TargetDeviceObject = TargetDevice;
    Vcb->Vpb = Vpb;
    Vcb->References = 1;
    Vcb->SectorSize = SectorSize;
    Vcb->BlockSize = SectorSize;
    Vcb->Sectors = Sectors;
    ExInitializeResourceLite(&Vcb->Resource);
    InitializeListHead(&Vcb->FcbList);
    InitializeListHead(&Vcb->DirNotifyList);
    FsRtlNotifyInitializeSync(&Vcb->NotifySync);

    Vcb->Revision = ((PUDF_LOGICAL_VOLUME_DESCRIPTOR)Descriptors.Lvd)->DomainIdentifier.Suffix[0] |
                    (USHORT)(((PUDF_LOGICAL_VOLUME_DESCRIPTOR)Descriptors.Lvd)->DomainIdentifier.Suffix[1] << 8);
    Vcb->RecordingTime = Descriptors.Pvd.RecordingTime;
    Status = UdfsLoadPartitions(Vcb, &Descriptors);
    if (NT_SUCCESS(Status)) Status = UdfsLoadFileSet(Vcb, (PUDF_LOGICAL_VOLUME_DESCRIPTOR)Descriptors.Lvd, Vpb);
    if (!NT_SUCCESS(Status))
    {
        UdfsFreeDescriptors(&Descriptors);
        Vcb->References = 0;
        Vcb->Vpb = NULL;
        UdfsDeleteVcb(Vcb);
        return (Status == STATUS_INSUFFICIENT_RESOURCES) ? Status : STATUS_UNRECOGNIZED_VOLUME;
    }

    Vcb->DescriptorCrc = Descriptors.Crc;
    UdfsFreeDescriptors(&Descriptors);

    VolumeDevice->StackSize = (CCHAR)(TargetDevice->StackSize + 1);
    VolumeDevice->SectorSize = (USHORT)SectorSize;
    VolumeDevice->AlignmentRequirement = TargetDevice->AlignmentRequirement;
    VolumeDevice->Flags |= DO_DIRECT_IO;
    Vpb->DeviceObject = VolumeDevice;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&UdfsGlobal.Resource, TRUE);
    InsertTailList(&UdfsGlobal.VcbList, &Vcb->VcbLinks);
    ExReleaseResourceLite(&UdfsGlobal.Resource);
    KeLeaveCriticalRegion();

    VolumeDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

NTSTATUS
UdfsVerifyVolume(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVPB Vpb = Stack->Parameters.VerifyVolume.Vpb;
    PUDFS_VCB Vcb = UdfsDeviceVcb(Stack->Parameters.VerifyVolume.DeviceObject);
    UDFS_DESCRIPTORS Descriptors;
    UDF_ANCHOR Anchor;
    PUCHAR Buffer;
    NTSTATUS Status = STATUS_WRONG_VOLUME;

    PAGED_CODE();

    if (Vcb == NULL) return STATUS_WRONG_VOLUME;

    Buffer = ExAllocatePoolWithTag(PagedPool, max(Vcb->SectorSize, UDF_SECTOR_SIZE), TAG_UDFS_IO);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (UdfsReadAnchor(Vpb->RealDevice, Vcb->SectorSize, Vcb->Sectors, Buffer, &Anchor))
    {
        RtlZeroMemory(&Descriptors, sizeof(Descriptors));
        if (NT_SUCCESS(UdfsReadSequence(Vpb->RealDevice, Vcb->SectorSize, Vcb->Sectors, &Anchor.MainSequence, Buffer,
                                        &Descriptors)) &&
            Descriptors.Crc == Vcb->DescriptorCrc)
        {
            Status = STATUS_SUCCESS;
        }
        UdfsFreeDescriptors(&Descriptors);
    }
    ExFreePoolWithTag(Buffer, TAG_UDFS_IO);

    if (NT_SUCCESS(Status))
    {
        InterlockedAnd((PLONG)&Vpb->RealDevice->Flags, ~DO_VERIFY_VOLUME);
        return STATUS_SUCCESS;
    }

    Vcb->Dismounted = TRUE;
    return STATUS_WRONG_VOLUME;
}

NTSTATUS
UdfsDismountVolume(
    _In_ PUDFS_VCB Vcb)
{
    BOOLEAN Release = FALSE;
    KIRQL OldIrql;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb->Resource, TRUE);
    if (!Vcb->Dismounted)
    {
        Vcb->Dismounted = TRUE;
        Release = TRUE;
        IoAcquireVpbSpinLock(&OldIrql);
        Vcb->Vpb->Flags &= ~VPB_MOUNTED;
        IoReleaseVpbSpinLock(OldIrql);
    }
    ExReleaseResourceLite(&Vcb->Resource);
    KeLeaveCriticalRegion();

    if (Release) UdfsDereferenceVcb(Vcb);
    return STATUS_SUCCESS;
}
