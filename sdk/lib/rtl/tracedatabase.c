/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Trace databases: counted sets of call stacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTLP_TRACE_DATABASE_MAGIC 0xABCDCCCC
#define RTLP_TRACE_SEGMENT_MAGIC 0xABCDBBBB
#define RTLP_TRACE_BLOCK_MAGIC 0xABCDAAAA
#define RTLP_TRACE_COUNTERS 16

typedef struct _RTLP_TRACE_TABLE
{
    ULONG NoOfBuckets;
    PRTL_TRACE_BLOCK *Buckets;
    RTL_TRACE_HASH_FUNCTION HashFunction;
    SIZE_T NoOfTraces;
    SIZE_T NoOfHits;
    ULONG HashCounter[RTLP_TRACE_COUNTERS];
} RTLP_TRACE_TABLE, *PRTLP_TRACE_TABLE;

/* The lock in front of these fields has another size in each mode */
static
PRTLP_TRACE_TABLE
RtlpTraceTable(
    _In_ PRTL_TRACE_DATABASE Database)
{
    return (PRTLP_TRACE_TABLE)((PUCHAR)Database + RtlpTraceTableOffset());
}

static
ULONG
NTAPI
RtlpHashTrace(
    _In_ ULONG Count,
    _In_reads_(Count) PVOID *Trace)
{
    const ULONG *Part = (const ULONG *)Trace;
    ULONG Index, Hash = 0;

    for (Index = 0; Index < Count * (sizeof(PVOID) / sizeof(ULONG)); Index++)
        Hash += LOWORD(Part[Index]) ^ HIWORD(Part[Index]);
    return Hash;
}

static
VOID
RtlpInitializeTraceSegment(
    _In_ PRTL_TRACE_DATABASE Database,
    _Out_ PRTL_TRACE_SEGMENT Segment,
    _In_ PVOID Start,
    _In_ SIZE_T Size)
{
    Segment->Magic = RTLP_TRACE_SEGMENT_MAGIC;
    Segment->Database = Database;
    Segment->NextSegment = Database->SegmentList;
    Segment->TotalSize = Size;
    Segment->SegmentStart = Start;
    Segment->SegmentEnd = (PCHAR)Start + Size;
    Segment->SegmentFree = (PCHAR)(Segment + 1);
    ASSERT(Segment->SegmentFree <= Segment->SegmentEnd);

    Database->SegmentList = Segment;
    Database->CurrentSize += Size;
}

static
PVOID
RtlpAllocateFromTraceSegment(
    _In_ PRTL_TRACE_DATABASE Database,
    _In_ SIZE_T Size)
{
    PRTL_TRACE_SEGMENT Segment = Database->SegmentList;
    SIZE_T SegmentSize;
    PVOID Memory;

    ASSERT(Segment->Database == Database);

    if (Size > (SIZE_T)(Segment->SegmentEnd - Segment->SegmentFree))
    {
        if (Database->MaximumSize != 0 && Database->CurrentSize > Database->MaximumSize)
            return NULL;

        SegmentSize = sizeof(*Segment) + Size;
        Segment = RtlpAllocateTraceMemory(Database->Flags, Database->Tag, &SegmentSize);
        if (Segment == NULL)
            return NULL;
        RtlpInitializeTraceSegment(Database, Segment, Segment, SegmentSize);
    }

    Memory = Segment->SegmentFree;
    Segment->SegmentFree += Size;
    ASSERT(Segment->SegmentFree <= Segment->SegmentEnd);
    return Memory;
}

static
PRTL_TRACE_BLOCK
RtlpFindTrace(
    _In_ PRTL_TRACE_DATABASE Database,
    _In_ ULONG Count,
    _In_reads_(Count) PVOID *Trace,
    _Out_ PULONG Bucket)
{
    PRTLP_TRACE_TABLE Table = RtlpTraceTable(Database);
    PRTL_TRACE_BLOCK Block;
    ULONG Hash;

    Hash = Table->HashFunction(Count, Trace);
    Table->HashCounter[Hash % RTLP_TRACE_COUNTERS]++;
    *Bucket = Hash % Table->NoOfBuckets;

    for (Block = Table->Buckets[*Bucket]; Block != NULL; Block = Block->Next)
    {
        ASSERT(Block->Magic == RTLP_TRACE_BLOCK_MAGIC);
        if (Block->Size == Count &&
            RtlCompareMemory(Block->Trace, Trace, Count * sizeof(PVOID)) == Count * sizeof(PVOID))
        {
            Table->NoOfHits++;
            return Block;
        }
    }
    return NULL;
}

PRTL_TRACE_DATABASE
NTAPI
RtlTraceDatabaseCreate(
    _In_ ULONG Buckets,
    _In_opt_ SIZE_T MaximumSize,
    _In_ ULONG Flags,
    _In_ ULONG Tag,
    _In_opt_ RTL_TRACE_HASH_FUNCTION HashFunction)
{
    PRTL_TRACE_DATABASE Database;
    PRTL_TRACE_SEGMENT Segment;
    PRTLP_TRACE_TABLE Table;
    SIZE_T Size;

    Flags = RtlpTraceDatabaseFlags(Flags);
    Size = RtlpTraceTableOffset() + sizeof(*Table) + sizeof(*Segment);
    if (Buckets > (MAXSSIZE_T - Size) / sizeof(PRTL_TRACE_BLOCK))
        return NULL;
    Size += Buckets * sizeof(PRTL_TRACE_BLOCK);

    Database = RtlpAllocateTraceMemory(Flags, Tag, &Size);
    if (Database == NULL)
        return NULL;

    Table = RtlpTraceTable(Database);
    Segment = (PRTL_TRACE_SEGMENT)(Table + 1);
    RtlZeroMemory(Database, (PUCHAR)Segment - (PUCHAR)Database);

    Database->Magic = RTLP_TRACE_DATABASE_MAGIC;
    Database->Flags = Flags;
    Database->Tag = Tag;
    Database->MaximumSize = MaximumSize;
    if (!RtlpInitializeTraceLock(Database))
    {
        RtlpFreeTraceMemory(Database, Tag);
        return NULL;
    }

    RtlpInitializeTraceSegment(Database, Segment, Database, Size);
    Table->NoOfBuckets = Buckets;
    Table->HashFunction = HashFunction != NULL ? HashFunction : RtlpHashTrace;
    Table->Buckets = RtlpAllocateFromTraceSegment(Database, Buckets * sizeof(PRTL_TRACE_BLOCK));
    ASSERT(Table->Buckets == (PRTL_TRACE_BLOCK *)(Segment + 1));
    RtlZeroMemory(Table->Buckets, Buckets * sizeof(PRTL_TRACE_BLOCK));
    return Database;
}

BOOLEAN
NTAPI
RtlTraceDatabaseDestroy(
    _In_ PRTL_TRACE_DATABASE Database)
{
    PRTL_TRACE_SEGMENT Segment, Next;
    ULONG Tag = Database->Tag;

    ASSERT(Database->Magic == RTLP_TRACE_DATABASE_MAGIC);

    RtlpDeleteTraceLock(Database);
    for (Segment = Database->SegmentList; Segment != NULL; Segment = Next)
    {
        ASSERT(Segment->Magic == RTLP_TRACE_SEGMENT_MAGIC);
        Next = Segment->NextSegment;
        RtlpFreeTraceMemory(Segment->SegmentStart, Tag);
    }
    return TRUE;
}

VOID
NTAPI
RtlTraceDatabaseLock(
    _In_ PRTL_TRACE_DATABASE Database)
{
    RtlpAcquireTraceLock(Database);
}

VOID
NTAPI
RtlTraceDatabaseUnlock(
    _In_ PRTL_TRACE_DATABASE Database)
{
    RtlpReleaseTraceLock(Database);
}

BOOLEAN
NTAPI
RtlTraceDatabaseValidate(
    _In_ PRTL_TRACE_DATABASE Database)
{
    PRTLP_TRACE_TABLE Table = RtlpTraceTable(Database);
    PRTL_TRACE_BLOCK Block;
    ULONG Index;

    RtlpAcquireTraceLock(Database);
    for (Index = 0; Index < Table->NoOfBuckets; Index++)
    {
        for (Block = Table->Buckets[Index]; Block != NULL; Block = Block->Next)
        {
            if (Block->Magic != RTLP_TRACE_BLOCK_MAGIC)
                DPRINT1("Trace database %p has a damaged block %p\n", Database, Block);
        }
    }
    RtlpReleaseTraceLock(Database);
    return TRUE;
}

BOOLEAN
NTAPI
RtlTraceDatabaseFind(
    _In_ PRTL_TRACE_DATABASE Database,
    _In_ ULONG Count,
    _In_reads_(Count) PVOID *Trace,
    _Out_ PRTL_TRACE_BLOCK *TraceBlock)
{
    PRTL_TRACE_BLOCK Block;
    ULONG Bucket;

    RtlpAcquireTraceLock(Database);
    Block = RtlpFindTrace(Database, Count, Trace, &Bucket);
    RtlpReleaseTraceLock(Database);

    *TraceBlock = Block;
    return Block != NULL;
}

BOOLEAN
NTAPI
RtlTraceDatabaseAdd(
    _In_ PRTL_TRACE_DATABASE Database,
    _In_ ULONG Count,
    _In_reads_(Count) PVOID *Trace,
    _Out_opt_ PRTL_TRACE_BLOCK *TraceBlock)
{
    PRTLP_TRACE_TABLE Table = RtlpTraceTable(Database);
    PRTL_TRACE_BLOCK Block;
    ULONG Bucket, Counter;

    RtlpAcquireTraceLock(Database);

    Block = RtlpFindTrace(Database, Count, Trace, &Bucket);
    if (Block != NULL)
    {
        Block->Count++;
        ASSERT(Block->Count != 0);
    }
    else
    {
        if (Count <= (MAXLONG - sizeof(*Block)) / sizeof(PVOID))
            Block = RtlpAllocateFromTraceSegment(Database, sizeof(*Block) + Count * sizeof(PVOID));
        if (Block != NULL)
        {
            RtlZeroMemory(Block, sizeof(*Block));
            Block->Magic = RTLP_TRACE_BLOCK_MAGIC;
            Block->Count = 1;
            Block->Size = Count;
            Block->Trace = (PVOID *)(Block + 1);
            RtlCopyMemory(Block->Trace, Trace, Count * sizeof(PVOID));
            Block->Next = Table->Buckets[Bucket];
            Table->Buckets[Bucket] = Block;

            Counter = Bucket / max(Table->NoOfBuckets / RTLP_TRACE_COUNTERS, 1);
            Table->HashCounter[min(Counter, RTLP_TRACE_COUNTERS - 1)]++;
            Table->NoOfTraces++;
        }
    }

    RtlpReleaseTraceLock(Database);

    if (TraceBlock != NULL)
        *TraceBlock = Block;
    return Block != NULL;
}

BOOLEAN
NTAPI
RtlTraceDatabaseEnumerate(
    _In_ PRTL_TRACE_DATABASE Database,
    _Inout_ PRTL_TRACE_ENUMERATE Enumerate,
    _Out_ PRTL_TRACE_BLOCK *TraceBlock)
{
    PRTLP_TRACE_TABLE Table = RtlpTraceTable(Database);
    PRTL_TRACE_BLOCK Block;

    RtlpAcquireTraceLock(Database);

    if (Enumerate->Database == NULL)
    {
        Enumerate->Database = Database;
        Enumerate->Index = 0;
        Enumerate->Block = Table->NoOfBuckets != 0 ? Table->Buckets[0] : NULL;
    }

    if (Enumerate->Database != Database || Enumerate->Index >= Table->NoOfBuckets)
    {
        RtlpReleaseTraceLock(Database);
        return FALSE;
    }

    while (Enumerate->Block == NULL && ++Enumerate->Index < Table->NoOfBuckets)
        Enumerate->Block = Table->Buckets[Enumerate->Index];

    Block = Enumerate->Block;
    if (Block != NULL)
        Enumerate->Block = Block->Next;
    RtlpReleaseTraceLock(Database);

    *TraceBlock = Block;
    return Block != NULL;
}
