/*
 * PROJECT:     LiberNT Setup tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise partition placement in existing gaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define _In_
#define _Inout_
#define _In_opt_
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) abort(); } while (0)
#define DPRINT(...)
#define DPRINT1(...)
#define ConPuts(...)
#define PARTITION_STYLE_GPT 1
#define PARTITION_ENTRY_UNUSED 0
#define PARTITION_EXTENDED 5
#define PARTITION_XINT13_EXTENDED 15
#define IsContainerPartition(x) ((x) == PARTITION_EXTENDED)
#define FileSystemToMBRPartitionType(...) 7
#define AddLogicalDiskSpace(x) abort()
#define InitializeGptPartitionType(p, type) ((p)->PartitionType = 7)
#define GetPartEntrySizeInBytes(p) ((p)->SectorCount.QuadPart * (p)->DiskEntry->BytesPerSector)
#define CopyMemory memcpy
#define CreateGUID(x) (*(x) = 1)
#define RtlAllocateHeap(heap, flags, size) calloc(1, size)
#define InsertTailList(head, item) ((void)0)
#define CONTAINING_RECORD(item, type, field) ((type *)(item))
#define Unformatted 0

typedef int BOOLEAN, GUID;
typedef unsigned char UCHAR;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef uint64_t ULONGLONG;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct _DISKENTRY {
    LIST_ENTRY PrimaryPartListHead;
    ULONG DiskStyle, BytesPerSector, SectorAlignment, AlignmentOffset;
    ULONG TracksPerCylinder, SectorsPerTrack;
    void *ExtendedPartition;
} DISKENTRY, *PDISKENTRY;
typedef struct {
    LIST_ENTRY ListEntry;
    PDISKENTRY DiskEntry;
    struct { ULONGLONG QuadPart; } StartSector, SectorCount;
    int LogicalPartition, IsPartitioned, New, PartitionType, BootIndicator;
    int PartitionNumber, FormatState, FileSystemName[1];
    struct { GUID PartitionType, PartitionId; int Attributes; } Gpt;
    void *Volume;
} PARTENTRY, *PPARTENTRY;

static PDISKENTRY CurrentDisk;
static PARTENTRY Remainder;

static PPARTENTRY
CreateInsertBlankRegion(PDISKENTRY Disk, PLIST_ENTRY Head, ULONGLONG Start,
                        ULONGLONG Count, BOOLEAN Logical)
{
    (void)Head;
    Remainder.DiskEntry = Disk;
    Remainder.StartSector.QuadPart = Start;
    Remainder.SectorCount.QuadPart = Count;
    Remainder.LogicalPartition = Logical;
    return &Remainder;
}

#define AlignDown(x, a) (((x) / (a)) * (a))
static BOOLEAN
#include "InitializePartitionEntry.inc"
static PPARTENTRY
#include "InsertGptPartition.inc"

static int
CheckGap(ULONG Bytes, ULONG Offset, ULONGLONG Start, ULONGLONG Count, ULONGLONG Expected)
{
    DISKENTRY Disk = {0};
    PARTENTRY Gap = {0}, Setup;
    PPARTENTRY Result;
    GUID Type = 7;
    int Errors = 0;

    CurrentDisk = &Disk;
    Disk.BytesPerSector = Bytes;
    Disk.SectorAlignment = 1048576 / Bytes;
    Disk.AlignmentOffset = Offset;
    Disk.PrimaryPartListHead.Flink = &Gap.ListEntry;
    Gap.ListEntry.Flink = &Disk.PrimaryPartListHead;
    Gap.DiskEntry = &Disk;
    Gap.StartSector.QuadPart = Start;
    Gap.SectorCount.QuadPart = Count;
    Setup = Gap;
    if (InitializePartitionEntry(&Setup, 0, 7) != (Expected != 0) ||
        Setup.StartSector.QuadPart != (Expected ? Expected : Start) ||
        Setup.StartSector.QuadPart + Setup.SectorCount.QuadPart != Start + Count)
        ++Errors;
    Result = InsertGptPartition(&Disk, 0, &Type);
    if ((Result != NULL) != (Expected != 0) ||
        Gap.StartSector.QuadPart != (Expected ? Expected : Start) ||
        Gap.StartSector.QuadPart + Gap.SectorCount.QuadPart != Start + Count)
        ++Errors;
    if (Errors)
        fprintf(stderr, "%d placement failures at sector %llu, expected %llu\n",
                Errors, (unsigned long long)Start, (unsigned long long)Expected);
    return Errors;
}

int main(void)
{
    int Errors = CheckGap(512, 0, 2048, 4096, 2048);
    Errors += CheckGap(512, 0, 2049, 4096, 4096);
    Errors += CheckGap(4096, 0, 257, 512, 512);
    Errors += CheckGap(512, 5, 2048, 4096, 2053);
    Errors += CheckGap(512, 5, 2054, 4096, 4101);
    Errors += CheckGap(512, 0, 4095, 1, 0);
    return Errors != 0;
}
