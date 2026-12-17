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
    struct { struct { struct { ULONGLONG QuadPart; } StartingUsableOffset; } Gpt; } *LayoutBufferEx;
    ULONGLONG Limit;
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
static unsigned int Regions;

static PPARTENTRY
CreateInsertBlankRegion(PDISKENTRY Disk, PLIST_ENTRY Head, ULONGLONG Start,
                        ULONGLONG Count, BOOLEAN Logical)
{
    (void)Head;
    ++Regions;
    Remainder.DiskEntry = Disk;
    Remainder.StartSector.QuadPart = Start;
    Remainder.SectorCount.QuadPart = Count;
    Remainder.LogicalPartition = Logical;
    return &Remainder;
}

typedef int NTSTATUS;
typedef void *HANDLE;
typedef struct { ULONG PropertyId, QueryType; } STORAGE_PROPERTY_QUERY;
typedef struct {
    ULONG Version, Size, BytesPerCacheLine, BytesOffsetForCacheAlignment;
    ULONG BytesPerLogicalSector, BytesPerPhysicalSector, BytesOffsetForSectorAlignment;
} STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR;
typedef struct { ULONG Information; } IO_STATUS_BLOCK;
enum { STATUS_SUCCESS, StorageAccessAlignmentProperty, IOCTL_STORAGE_QUERY_PROPERTY, PropertyStandardQuery };

static STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR Reply;
static ULONG Returned;
static NTSTATUS QueryStatus;

static NTSTATUS
QueryDevice(HANDLE Handle, IO_STATUS_BLOCK *Iosb, ULONG Code,
            STORAGE_PROPERTY_QUERY *Query, STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR *Info)
{
    ASSERT(Handle == NULL);
    ASSERT(Code == IOCTL_STORAGE_QUERY_PROPERTY);
    ASSERT(Query->PropertyId == StorageAccessAlignmentProperty);
    ASSERT(Query->QueryType == PropertyStandardQuery);
    *Info = Reply;
    Iosb->Information = Returned;
    return QueryStatus;
}

#define NtDeviceIoControlFile(h,e,a,c,i,code,q,qs,d,ds) QueryDevice(h,i,code,q,d)
#include <partalign.h>

static void
CheckDescriptor(void)
{
    Reply.Version = Reply.Size = Returned = sizeof(Reply);
    Reply.BytesPerLogicalSector = 512;
    Reply.BytesPerPhysicalSector = 4096;
    Reply.BytesOffsetForSectorAlignment = 1536;
    ASSERT(QueryPartitionAlignmentOffset(NULL, 512) == 5);
    ASSERT(QueryPartitionAlignmentOffset(NULL, 4096) == 0);
    QueryStatus = -1;
    ASSERT(QueryPartitionAlignmentOffset(NULL, 512) == 0);
    QueryStatus = 0;
    --Returned;
    ASSERT(QueryPartitionAlignmentOffset(NULL, 512) == 0);
    ++Returned;
    Reply.BytesOffsetForSectorAlignment = 1;
    ASSERT(QueryPartitionAlignmentOffset(NULL, 512) == 0);
    Reply.BytesOffsetForSectorAlignment = 4096;
    ASSERT(QueryPartitionAlignmentOffset(NULL, 512) == 0);
    Reply.BytesOffsetForSectorAlignment = 512;
    Reply.BytesPerPhysicalSector = 0;
    ASSERT(QueryPartitionAlignmentOffset(NULL, 512) == 0);
}

#define GetUsableSectorLimit(disk) ((disk)->Limit)
#define AlignDown(x, a) (((x) / (a)) * (a))
static BOOLEAN
#include "ScanPrimaryGaps.inc"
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

static void
CheckScan(void)
{
    DISKENTRY Disk = {0};
    PARTENTRY Existing = {0};
    Disk.PrimaryPartListHead.Flink = &Disk.PrimaryPartListHead;
    Disk.BytesPerSector = 4096;
    Disk.Limit = 1024;
    ASSERT(ScanPrimaryGaps(&Disk));
    ASSERT(Regions == 1);
    ASSERT(Remainder.StartSector.QuadPart == 256);
    ASSERT(Remainder.SectorCount.QuadPart == 768);

    Disk.DiskStyle = PARTITION_STYLE_GPT;
    Disk.LayoutBufferEx = calloc(1, sizeof(*Disk.LayoutBufferEx));
    ASSERT(Disk.LayoutBufferEx);
    Disk.LayoutBufferEx->Gpt.StartingUsableOffset.QuadPart = 257 * 4096;
    ASSERT(ScanPrimaryGaps(&Disk));
    ASSERT(Regions == 2);
    ASSERT(Remainder.StartSector.QuadPart == 512);
    ASSERT(Remainder.SectorCount.QuadPart == 512);
    free(Disk.LayoutBufferEx);
    Disk.LayoutBufferEx = NULL;

    Disk.DiskStyle = 0;
    Disk.BytesPerSector = 512;
    Disk.SectorAlignment = 63;
    Disk.Limit = 8192;
    Disk.PrimaryPartListHead.Flink = &Existing.ListEntry;
    Existing.ListEntry.Flink = &Disk.PrimaryPartListHead;
    Existing.StartSector.QuadPart = 63;
    Existing.SectorCount.QuadPart = 1986;
    ASSERT(ScanPrimaryGaps(&Disk));
    ASSERT(Regions == 3);
    ASSERT(Existing.StartSector.QuadPart == 63);
    ASSERT(Existing.SectorCount.QuadPart == 1986);
    ASSERT(Remainder.StartSector.QuadPart == 4096);
    ASSERT(Remainder.SectorCount.QuadPart == 4096);
    Disk.Limit = 4096;
    ASSERT(ScanPrimaryGaps(&Disk));
    ASSERT(Regions == 3);
}

static void
CheckSplit(void)
{
    DISKENTRY Disk = {0};
    PARTENTRY Gap = {0};
    GUID Type = 7;
    PPARTENTRY Part;
    ULONGLONG Start = UINT64_MAX - 1, Count = 3;

    ASSERT(!AlignPartitionRange(512, 0, 0, &Start, &Count));
    ASSERT(Start == UINT64_MAX - 1 && Count == 3);
    CurrentDisk = &Disk;
    Disk.BytesPerSector = 512;
    Disk.SectorAlignment = 63;
    Disk.AlignmentOffset = 5;
    Disk.PrimaryPartListHead.Flink = &Gap.ListEntry;
    Gap.ListEntry.Flink = &Disk.PrimaryPartListHead;
    Gap.DiskEntry = &Disk;
    Gap.StartSector.QuadPart = 2048;
    Gap.SectorCount.QuadPart = 4096;
    ASSERT(!InitializePartitionEntry(&Gap, 4096 * 512, 7));
    ASSERT(!InsertGptPartition(&Disk, 4096, &Type));
    ASSERT(Gap.StartSector.QuadPart == 2048 && Gap.SectorCount.QuadPart == 4096);
    Part = InsertGptPartition(&Disk, 2048, &Type);
    ASSERT(Part && Part != &Gap);
    ASSERT(Part->StartSector.QuadPart == 2053 && Part->SectorCount.QuadPart == 2048);
    ASSERT(Gap.StartSector.QuadPart == 4101 && Gap.SectorCount.QuadPart == 2043);
    free(Part);

    Gap.StartSector.QuadPart = 2048;
    Gap.SectorCount.QuadPart = 4096;
    ASSERT(InitializePartitionEntry(&Gap, 2048 * 512, 7));
    ASSERT(Gap.StartSector.QuadPart == 2053 && Gap.SectorCount.QuadPart == 2048);
    ASSERT(Remainder.StartSector.QuadPart == 4101 && Remainder.SectorCount.QuadPart == 2043);
    CurrentDisk = NULL;
}

int main(void)
{
    int Errors = CheckGap(512, 0, 2048, 4096, 2048);
    Errors += CheckGap(512, 5, 63, 4096, 2053);
    CheckScan();
    CheckDescriptor();
    CheckSplit();
    Errors += CheckGap(512, 0, 2049, 4096, 4096);
    Errors += CheckGap(4096, 0, 257, 512, 512);
    Errors += CheckGap(512, 5, 2048, 4096, 2053);
    Errors += CheckGap(512, 5, 2054, 4096, 4101);
    Errors += CheckGap(512, 0, 4095, 1, 0);
    return Errors != 0;
}
