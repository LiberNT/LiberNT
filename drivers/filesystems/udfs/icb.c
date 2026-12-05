/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Partition mapping, file entries and their allocation descriptors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

static
NTSTATUS
UdfsMapBlock(
    _In_ PUDFS_VCB Vcb,
    _In_ USHORT Partition,
    _In_ ULONG Block,
    _Out_ PULONG Sector,
    _Out_ PULONG Contiguous)
{
    PUDFS_PARTITION Map;
    ULONGLONG Offset;
    ULONG Index;

    if (Partition >= Vcb->PartitionCount) return STATUS_FILE_CORRUPT_ERROR;
    Map = &Vcb->Partitions[Partition];

    if (!Map->Metadata)
    {
        if (Block >= Map->Length) return STATUS_FILE_CORRUPT_ERROR;
        *Sector = Map->Start + Block;
        *Contiguous = Map->Length - Block;
        return STATUS_SUCCESS;
    }

    Offset = (ULONGLONG)Block * Vcb->BlockSize;
    for (Index = 0; Index < Map->MetadataFile.ExtentCount; Index++)
    {
        PUDFS_EXTENT Extent = &Map->MetadataFile.Extents[Index];

        if (Offset < Extent->FileOffset || Offset >= Extent->FileOffset + Extent->Length) continue;
        if (Extent->Type != UDF_EXTENT_RECORDED) return STATUS_FILE_CORRUPT_ERROR;
        ASSERT(Extent->Partition != Partition);
        Block = Extent->Block + (ULONG)((Offset - Extent->FileOffset) / Vcb->BlockSize);
        Map = &Vcb->Partitions[Map->Physical];
        if (Block >= Map->Length) return STATUS_FILE_CORRUPT_ERROR;
        *Sector = Map->Start + Block;
        *Contiguous = min(Map->Length - Block,
                          (ULONG)((Extent->FileOffset + Extent->Length - Offset) / Vcb->BlockSize));
        return STATUS_SUCCESS;
    }
    return STATUS_FILE_CORRUPT_ERROR;
}

NTSTATUS
UdfsReadBlocks(
    _In_ PUDFS_VCB Vcb,
    _In_ USHORT Partition,
    _In_ ULONG Block,
    _In_ ULONG Count,
    _Out_writes_bytes_(Count * Vcb->BlockSize) PVOID Buffer)
{
    PUCHAR Out = Buffer;
    ULONG Sector, Contiguous, Run;
    NTSTATUS Status;

    while (Count != 0)
    {
        Status = UdfsMapBlock(Vcb, Partition, Block, &Sector, &Contiguous);
        if (!NT_SUCCESS(Status)) return Status;
        Run = min(Count, max(Contiguous, 1));
        Run = min(Run, UDFS_IO_CHUNK / Vcb->BlockSize);
        if ((ULONGLONG)Sector + Run > Vcb->Sectors) return STATUS_FILE_CORRUPT_ERROR;
        Status = UdfsReadSectors(Vcb->TargetDeviceObject, (ULONGLONG)Sector * Vcb->SectorSize, Out, Run * Vcb->BlockSize, FALSE);
        if (!NT_SUCCESS(Status)) return Status;
        Out += Run * Vcb->BlockSize;
        Block += Run;
        Count -= Run;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
UdfsAddExtent(
    _Inout_ PUDFS_ICB Icb,
    _Inout_ PULONG Capacity,
    _In_ ULONGLONG FileOffset,
    _In_ ULONG Length,
    _In_ ULONG Type,
    _In_ ULONG Block,
    _In_ USHORT Partition)
{
    PUDFS_EXTENT Extents;

    if (Icb->ExtentCount >= UDFS_MAX_EXTENTS) return STATUS_FILE_CORRUPT_ERROR;
    if (Icb->ExtentCount == *Capacity)
    {
        ULONG Grown = max(16, *Capacity * 2);

        Extents = ExAllocatePoolWithTag(PagedPool, Grown * sizeof(UDFS_EXTENT), TAG_UDFS);
        if (Extents == NULL) return STATUS_INSUFFICIENT_RESOURCES;
        if (Icb->Extents != NULL)
        {
            RtlCopyMemory(Extents, Icb->Extents, Icb->ExtentCount * sizeof(UDFS_EXTENT));
            ExFreePoolWithTag(Icb->Extents, TAG_UDFS);
        }
        Icb->Extents = Extents;
        *Capacity = Grown;
    }

    Extents = &Icb->Extents[Icb->ExtentCount++];
    Extents->FileOffset = FileOffset;
    Extents->Length = Length;
    Extents->Type = Type;
    Extents->Block = Block;
    Extents->Partition = Partition;
    return STATUS_SUCCESS;
}

static
NTSTATUS
UdfsParseAllocation(
    _In_ PUDFS_VCB Vcb,
    _Inout_ PUDFS_ICB Icb,
    _In_ USHORT AdType,
    _In_reads_bytes_(Length) const UCHAR *Ads,
    _In_ ULONG Length)
{
    ULONG Size = (AdType == UDF_ICB_FLAG_AD_SHORT) ? sizeof(UDF_SHORT_AD) :
                 (AdType == UDF_ICB_FLAG_AD_LONG) ? sizeof(UDF_LONG_AD) : sizeof(UDF_EXT_AD);
    ULONGLONG FileOffset = 0;
    ULONG Capacity = 0, Chain = 0, Position = 0;
    PUCHAR Block = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    for (;;)
    {
        ULONG Raw, ExtentLength, Type, ExtentBlock;
        USHORT ExtentPartition;

        if (Position + Size > Length) break;
        switch (AdType)
        {
            case UDF_ICB_FLAG_AD_SHORT:
            {
                const UDF_SHORT_AD *Ad = (const UDF_SHORT_AD *)(Ads + Position);

                Raw = Ad->Length;
                ExtentBlock = Ad->Position;
                ExtentPartition = Icb->Location.Partition;
                break;
            }
            case UDF_ICB_FLAG_AD_LONG:
            {
                const UDF_LONG_AD *Ad = (const UDF_LONG_AD *)(Ads + Position);

                Raw = Ad->Length;
                ExtentBlock = Ad->Location.Block;
                ExtentPartition = Ad->Location.Partition;
                break;
            }
            default:
            {
                const UDF_EXT_AD *Ad = (const UDF_EXT_AD *)(Ads + Position);

                Raw = Ad->Length;
                ExtentBlock = Ad->Location.Block;
                ExtentPartition = Ad->Location.Partition;
                break;
            }
        }
        Position += Size;

        ExtentLength = Raw & UDF_EXTENT_LENGTH_MASK;
        Type = Raw >> UDF_EXTENT_TYPE_SHIFT;
        if (ExtentLength == 0) break;

        if (Type == UDF_EXTENT_NEXT)
        {
            const UDF_ALLOCATION_EXTENT_DESCRIPTOR *Aed;

            if (++Chain > UDFS_MAX_AED_CHAIN)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                break;
            }
            if (Block == NULL)
            {
                Block = ExAllocatePoolWithTag(PagedPool, Vcb->BlockSize, TAG_UDFS_IO);
                if (Block == NULL)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    break;
                }
            }
            Status = UdfsReadBlocks(Vcb, ExtentPartition, ExtentBlock, 1, Block);
            if (!NT_SUCCESS(Status)) break;
            Aed = (const UDF_ALLOCATION_EXTENT_DESCRIPTOR *)Block;
            if (!UdfsCheckTag(Aed, Vcb->BlockSize, UDF_TAG_AED, ExtentBlock) ||
                Aed->AllocationDescriptorsLength > Vcb->BlockSize - sizeof(*Aed))
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                break;
            }
            Ads = Block + sizeof(*Aed);
            Length = Aed->AllocationDescriptorsLength;
            Position = 0;
            continue;
        }

        if (ExtentPartition >= Vcb->PartitionCount)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        Status = UdfsAddExtent(Icb, &Capacity, FileOffset, ExtentLength, Type, ExtentBlock, ExtentPartition);
        if (!NT_SUCCESS(Status)) break;
        FileOffset += ExtentLength;
    }

    if (Block != NULL) ExFreePoolWithTag(Block, TAG_UDFS_IO);
    return Status;
}

NTSTATUS
UdfsCheckExtents(
    _In_ PUDFS_VCB Vcb,
    _In_ const UDFS_ICB *Icb)
{
    ULONG Index;

    for (Index = 0; Index < Icb->ExtentCount; Index++)
    {
        const UDFS_EXTENT *Extent = &Icb->Extents[Index];
        const UDFS_PARTITION *Partition;
        ULONGLONG Blocks;

        if (Extent->Type == UDF_EXTENT_UNALLOCATED) continue;
        if (Extent->Partition >= Vcb->PartitionCount) return STATUS_FILE_CORRUPT_ERROR;
        Partition = &Vcb->Partitions[Extent->Partition];
        Blocks = ((ULONGLONG)Extent->Length + Vcb->BlockSize - 1) / Vcb->BlockSize;
        if ((ULONGLONG)Extent->Block + Blocks > Partition->Length) return STATUS_FILE_CORRUPT_ERROR;
    }
    return STATUS_SUCCESS;
}

VOID
UdfsFreeIcb(
    _Inout_ PUDFS_ICB Icb)
{
    if (Icb->Extents != NULL) ExFreePoolWithTag(Icb->Extents, TAG_UDFS);
    if (Icb->Embedded != NULL) ExFreePoolWithTag(Icb->Embedded, TAG_UDFS);
    Icb->Extents = NULL;
    Icb->Embedded = NULL;
    Icb->ExtentCount = 0;
    Icb->EmbeddedLength = 0;
}

NTSTATUS
UdfsLoadIcb(
    _In_ PUDFS_VCB Vcb,
    _In_ const UDF_LB_ADDR *Location,
    _Out_ PUDFS_ICB Icb)
{
    const UDF_ICB_TAG *IcbTag;
    PUCHAR Block, Ads;
    ULONG Fixed, EaLength, AdLength;
    USHORT AdType;
    NTSTATUS Status;

    RtlZeroMemory(Icb, sizeof(*Icb));
    Icb->Location = *Location;

    Block = ExAllocatePoolWithTag(PagedPool, Vcb->BlockSize, TAG_UDFS_IO);
    if (Block == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = UdfsReadBlocks(Vcb, Location->Partition, Location->Block, 1, Block);
    if (!NT_SUCCESS(Status)) goto Done;

    if (UdfsCheckTag(Block, Vcb->BlockSize, UDF_TAG_EFE, Location->Block))
    {
        const UDF_EXTENDED_FILE_ENTRY *Entry = (const UDF_EXTENDED_FILE_ENTRY *)Block;

        Icb->Extended = TRUE;
        IcbTag = &Entry->IcbTag;
        Icb->LinkCount = Entry->LinkCount;
        Icb->Permissions = Entry->Permissions;
        Icb->InformationLength = Entry->InformationLength;
        Icb->BlocksRecorded = Entry->LogicalBlocksRecorded;
        Icb->UniqueId = Entry->UniqueId;
        Icb->AccessTime = Entry->AccessTime;
        Icb->ModificationTime = Entry->ModificationTime;
        Icb->CreationTime = Entry->CreationTime;
        Icb->AttributeTime = Entry->AttributeTime;
        Icb->HasCreationTime = TRUE;
        EaLength = Entry->ExtendedAttributesLength;
        AdLength = Entry->AllocationDescriptorsLength;
        Fixed = FIELD_OFFSET(UDF_EXTENDED_FILE_ENTRY, Data);
    }
    else if (UdfsCheckTag(Block, Vcb->BlockSize, UDF_TAG_FE, Location->Block))
    {
        const UDF_FILE_ENTRY *Entry = (const UDF_FILE_ENTRY *)Block;

        IcbTag = &Entry->IcbTag;
        Icb->LinkCount = Entry->LinkCount;
        Icb->Permissions = Entry->Permissions;
        Icb->InformationLength = Entry->InformationLength;
        Icb->BlocksRecorded = Entry->LogicalBlocksRecorded;
        Icb->UniqueId = Entry->UniqueId;
        Icb->AccessTime = Entry->AccessTime;
        Icb->ModificationTime = Entry->ModificationTime;
        Icb->AttributeTime = Entry->AttributeTime;
        EaLength = Entry->ExtendedAttributesLength;
        AdLength = Entry->AllocationDescriptorsLength;
        Fixed = FIELD_OFFSET(UDF_FILE_ENTRY, Data);
    }
    else
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    /* TODO: strategy 4096 ICB hierarchies of write-once media are read as their first direct entry */
    Icb->FileType = IcbTag->FileType;
    AdType = IcbTag->Flags & UDF_ICB_FLAG_AD_MASK;
    if (EaLength > Vcb->BlockSize - Fixed || AdLength > Vcb->BlockSize - Fixed - EaLength ||
        Icb->InformationLength > MAXLONGLONG)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    Ads = Block + Fixed + EaLength;

    if (AdType == UDF_ICB_FLAG_AD_EMBEDDED)
    {
        if (Icb->InformationLength > AdLength)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Icb->EmbeddedLength = (ULONG)Icb->InformationLength;
        if (Icb->EmbeddedLength != 0)
        {
            Icb->Embedded = ExAllocatePoolWithTag(PagedPool, Icb->EmbeddedLength, TAG_UDFS);
            if (Icb->Embedded == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Done;
            }
            RtlCopyMemory(Icb->Embedded, Ads, Icb->EmbeddedLength);
        }
        Status = STATUS_SUCCESS;
    }
    else if (AdType <= UDF_ICB_FLAG_AD_EXTENDED)
    {
        Status = UdfsParseAllocation(Vcb, Icb, AdType, Ads, AdLength);
    }
    else
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }

Done:
    ExFreePoolWithTag(Block, TAG_UDFS_IO);
    if (!NT_SUCCESS(Status)) UdfsFreeIcb(Icb);
    return Status;
}

NTSTATUS
UdfsReadIcbData(
    _In_ PUDFS_VCB Vcb,
    _In_ const UDFS_ICB *Icb,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    ULONGLONG End;
    PUCHAR Bounce = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    RtlZeroMemory(Buffer, Length);
    if (Length == 0 || Offset >= Icb->InformationLength) return STATUS_SUCCESS;
    End = min(Offset + Length, Icb->InformationLength);

    if (Icb->Embedded != NULL || Icb->EmbeddedLength != 0 || Icb->ExtentCount == 0)
    {
        if (Icb->Embedded != NULL && Offset < Icb->EmbeddedLength)
            RtlCopyMemory(Buffer, Icb->Embedded + Offset, (SIZE_T)(min(End, Icb->EmbeddedLength) - Offset));
        return STATUS_SUCCESS;
    }

    for (Index = 0; Index < Icb->ExtentCount && NT_SUCCESS(Status); Index++)
    {
        const UDFS_EXTENT *Extent = &Icb->Extents[Index];
        ULONGLONG Start = max(Offset, Extent->FileOffset);
        ULONGLONG Stop = min(End, Extent->FileOffset + Extent->Length);

        if (Start >= Stop) continue;
        if (Extent->Type != UDF_EXTENT_RECORDED) continue;

        while (Start < Stop)
        {
            ULONGLONG Within = Start - Extent->FileOffset;
            ULONG FirstBlock = Extent->Block + (ULONG)(Within / Vcb->BlockSize);
            ULONG Skip = (ULONG)(Within % Vcb->BlockSize);
            ULONG Part = (ULONG)min(Stop - Start, (ULONGLONG)UDFS_IO_CHUNK - Skip);
            ULONG Blocks = (Skip + Part + Vcb->BlockSize - 1) / Vcb->BlockSize;

            if (Bounce == NULL)
            {
                Bounce = ExAllocatePoolWithTag(PagedPool, UDFS_IO_CHUNK, TAG_UDFS_IO);
                if (Bounce == NULL) return STATUS_INSUFFICIENT_RESOURCES;
            }
            ASSERT(Blocks * Vcb->BlockSize <= UDFS_IO_CHUNK);
            Status = UdfsReadBlocks(Vcb, Extent->Partition, FirstBlock, Blocks, Bounce);
            if (!NT_SUCCESS(Status)) break;
            RtlCopyMemory(Buffer + (Start - Offset), Bounce + Skip, Part);
            Start += Part;
        }
    }

    if (Bounce != NULL) ExFreePoolWithTag(Bounce, TAG_UDFS_IO);
    return Status;
}
