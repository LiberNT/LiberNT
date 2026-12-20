/*
 * PROJECT:     LiberNT Setup Library - Unit-tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a partition table that cannot be written stops the commit with its status
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MISSING_DISK 0x7FFF0000

extern HANDLE ProcessHeap;

static
VOID
InitMissingDisk(
    _Out_ PPARTLIST List,
    _Out_ PDISKENTRY Disk)
{
    RtlZeroMemory(List, sizeof(*List));
    InitializeListHead(&List->DiskListHead);
    InitializeListHead(&List->BiosDiskListHead);
    InitializeListHead(&List->VolumesList);
    InitializeListHead(&List->PendingUnmountVolumesList);

    RtlZeroMemory(Disk, sizeof(*Disk));
    Disk->PartList = List;
    Disk->MediaType = FixedMedia;
    Disk->BytesPerSector = 512;
    Disk->DiskNumber = MISSING_DISK;
    Disk->DiskStyle = PARTITION_STYLE_MBR;
    Disk->Dirty = TRUE;
    InitializeListHead(&Disk->PrimaryPartListHead);
    InitializeListHead(&Disk->LogicalPartListHead);
    InsertTailList(&List->DiskListHead, &Disk->ListEntry);
}

START_TEST(PartitionCommitFailure)
{
    PARTLIST List;
    DISKENTRY Disk;
    NTSTATUS Expected, Status;

    ProcessHeap = GetProcessHeap();

    InitMissingDisk(&List, &Disk);
    Expected = WritePartitions(&Disk);
    ok(!NT_SUCCESS(Expected), "Writing to a disk that does not exist returned 0x%08lx\n", Expected);
    ok(Disk.Dirty, "The disk is no longer marked as changed\n");

    Status = (NTSTATUS)WritePartitionsToDisk(&List);
    ok(Status == Expected, "WritePartitionsToDisk returned 0x%08lx, expected 0x%08lx\n", Status, Expected);
    ok(Disk.Dirty, "The disk is no longer marked as changed after the commit\n");

    Disk.Dirty = FALSE;
    Status = (NTSTATUS)WritePartitionsToDisk(&List);
    ok(NT_SUCCESS(Status), "Committing a list without changes returned 0x%08lx\n", Status);
}
