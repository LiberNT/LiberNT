/*
 * PROJECT:     LiberNT partitioning
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Place new partitions on physical sector boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline ULONG
PartitionGrain(ULONG BytesPerSector)
{
    if (!BytesPerSector || BytesPerSector > 1048576 || 1048576 % BytesPerSector)
        return 1;
    return 1048576 / BytesPerSector;
}

static inline ULONG
QueryPartitionAlignmentOffset(HANDLE FileHandle, ULONG BytesPerSector)
{
    STORAGE_PROPERTY_QUERY Query = {0};
    STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR Info = {0};
    IO_STATUS_BLOCK Iosb = {0};
    NTSTATUS Status;
    ULONG Physical, Offset;

    Query.PropertyId = StorageAccessAlignmentProperty;
    Query.QueryType = PropertyStandardQuery;
    Status = NtDeviceIoControlFile(FileHandle, NULL, NULL, NULL, &Iosb,
                                   IOCTL_STORAGE_QUERY_PROPERTY,
                                   &Query, sizeof(Query), &Info, sizeof(Info));
    if (Status != STATUS_SUCCESS || Iosb.Information < sizeof(Info) ||
        Info.Size < sizeof(Info) || Info.Version < sizeof(Info) ||
        !BytesPerSector || Info.BytesPerLogicalSector != BytesPerSector)
        return 0;

    Physical = Info.BytesPerPhysicalSector;
    Offset = Info.BytesOffsetForSectorAlignment;
    if (Physical < BytesPerSector || 1048576 % Physical ||
        Physical % BytesPerSector || Offset >= Physical || Offset % BytesPerSector)
        return 0;

    /* LBA zero lies Offset bytes into the first physical sector. */
    return Offset ? (Physical - Offset) / BytesPerSector : 0;
}

static inline BOOLEAN
AlignPartitionRange(ULONG BytesPerSector, ULONG Offset, ULONGLONG Requested,
                    ULONGLONG *Start, ULONGLONG *Count)
{
    ULONG Grain = PartitionGrain(BytesPerSector);
    ULONGLONG Padding;

    if (!BytesPerSector || 1048576 % BytesPerSector || Offset >= Grain ||
        *Count > ~(ULONGLONG)0 - *Start)
        return FALSE;

    if (*Start < Grain)
        Padding = Grain + Offset - *Start;
    else
        Padding = (Grain + Offset - *Start % Grain) % Grain;
    if (Padding >= *Count || Requested > *Count - Padding)
        return FALSE;

    *Start += Padding;
    *Count -= Padding;
    return TRUE;
}
