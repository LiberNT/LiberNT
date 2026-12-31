/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            lib/rtl/heap.c
 * PURPOSE:         RTL Heap backend allocator
 * PROGRAMMERS:     Copyright 2010 Aleksey Bragin
 *                  Copyright 2020 Katayama Hirofumi MZ
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <heap.h>

#define NDEBUG
#include <debug.h>

#define HEAP_DEFAULT_RESERVE 0x10000
#define HEAP_SIZE_GRANULARITY (2 * PAGE_SIZE)
#define HEAP_VIRTUAL_ALIGNMENT 0x10000
#define HEAP_VIRTUAL_OFFSETS (HEAP_VIRTUAL_ALIGNMENT / PAGE_SIZE)
#define HEAP_LARGE_UCR 0x100000
#define HEAP_MIN_BLOCK_UNITS (sizeof(HEAP_FREE_ENTRY) >> HEAP_ENTRY_SHIFT)
#define HEAP_COMMIT_THRESHOLD_SHIFT 4
#define HEAP_WALK_VIRTUAL_SEGMENT 0x40
#define HEAP_TAGGING_ENABLED 0x04000000
#define HEAP_DEFAULT_LARGEST_FIXED_SIZE 0x20000
#define HEAP_DEFAULT_LARGEST_PAGED_SIZE 0x7F000
#define HEAP_PAGED_UNUSED_BYTES 0xFE
#define HEAP_FORCE_FLAGS (HEAP_NO_SERIALIZE | HEAP_GENERATE_EXCEPTIONS | HEAP_ZERO_MEMORY | \
                          HEAP_REALLOC_IN_PLACE_ONLY | HEAP_TAIL_CHECKING_ENABLED | HEAP_FREE_CHECKING_ENABLED | \
                          HEAP_CREATE_ALIGN_16 | HEAP_VALIDATE_ALL_ENABLED | HEAP_VALIDATE_PARAMETERS_ENABLED)
#define HEAP_KEPT_FLAGS (HEAP_CREATE_VALID_MASK & ~HEAP_CREATE_SEGMENT_HEAP)

/* Free blocks above the exact lists are indexed by sixteenths of a power of two */
#define HEAP_LARGE_CLASSES 144
#define HEAP_LARGE_INDEX_TRIGGER 32

typedef struct _HEAP_FREE_INDEX
{
    HEAP_LIST_LOOKUP Lookup;
    ULONG InUse[HEAP_FREE_LISTS / 32];
    PLIST_ENTRY Hints[HEAP_FREE_LISTS];
} HEAP_FREE_INDEX, *PHEAP_FREE_INDEX;

typedef struct _HEAP_LARGE_INDEX
{
    HEAP_LIST_LOOKUP Lookup;
    ULONG InUse[ROUND_UP(HEAP_LARGE_CLASSES, 32) / 32];
    PLIST_ENTRY Hints[HEAP_LARGE_CLASSES];
} HEAP_LARGE_INDEX, *PHEAP_LARGE_INDEX;

C_ASSERT(HEAP_MIN_BLOCK_UNITS == 2);
C_ASSERT(HEAP_FREE_LISTS % 32 == 0);
C_ASSERT(HEAP_MAX_BLOCK_SIZE <= MAXUSHORT);

static ULONG RtlpHeapSeed;

/* A growable heap that places no memory, lock or segment size of the caller */
static
BOOLEAN
RtlpHeapIsDefault(PHEAP Heap)
{
    return (Heap->Flags & HEAP_GROWABLE) && !Heap->Segment.SegmentFlags;
}

static
PHEAP_FREE_ENTRY
RtlpFreeEntryOfLink(PLIST_ENTRY Link)
{
    return CONTAINING_RECORD(Link, HEAP_FREE_ENTRY, FreeList);
}

static
ULONG
RtlpFreeUnitsOfLink(PHEAP Heap, PLIST_ENTRY Link)
{
    return (USHORT)(RtlpFreeEntryOfLink(Link)->Entry.Size ^ Heap->Encoding.Size);
}

static
ULONG
RtlpHeapRandom(VOID)
{
    if (RtlpHeapSeed == 0)
        RtlpHeapSeed = RtlpGetRandomSeed();
    return RtlUniform(&RtlpHeapSeed);
}

static
ULONG
RtlpTailUnits(PHEAP Heap)
{
    ULONG Units = (sizeof(HEAP_ENTRY) + sizeof(HEAP_UCR_DESCRIPTOR)) >> HEAP_ENTRY_SHIFT;

    if ((Heap->Flags & HEAP_CREATE_ALIGN_16) && HEAP_ENTRY_SIZE < 16)
        ++Units;
    return Units;
}

/* With 8-byte entries a 16-byte aligned block starts 8 bytes past a boundary, so every run of blocks does too */
static
ULONG
RtlpPadUnits(PHEAP Heap)
{
    return ((Heap->Flags & HEAP_CREATE_ALIGN_16) && HEAP_ENTRY_SIZE < 16) ? 1 : 0;
}

static
UCHAR
RtlpSegmentOffset(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_ENTRY Entry)
{
    ULONG_PTR Offset;

    if (Segment == &Heap->Segment)
        return 0;
    Offset = (((ULONG_PTR)Entry - (ULONG_PTR)Segment) >> 16) + 1;
    ASSERT(Offset < HEAP_LFH_INDEX);
    return (UCHAR)Offset;
}

static
PHEAP_SEGMENT
RtlpSegmentOfEntry(PHEAP Heap, PHEAP_ENTRY Entry)
{
    if (!Entry->SegmentOffset)
        return &Heap->Segment;
    return (PHEAP_SEGMENT)(ROUND_DOWN((ULONG_PTR)Entry, 0x10000) - ((ULONG_PTR)(Entry->SegmentOffset - 1) << 16));
}

static
VOID
RtlpWriteHeapEntry(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_ENTRY Entry, ULONG Units, UCHAR Flags,
                   ULONG PreviousUnits, UCHAR UnusedBytes)
{
    HEAP_ENTRY Plain;

    ASSERT(Units != 0);
    ASSERT(Units <= MAXUSHORT);
    ASSERT(PreviousUnits <= MAXUSHORT);
    Plain.Size = (USHORT)Units;
    Plain.Flags = Flags;
    Entry->Size = Plain.Size ^ Heap->Encoding.Size;
    Entry->Flags = Flags ^ Heap->Encoding.Flags;
    Entry->SmallTagIndex = RtlpHeapEntryChecksum(&Plain) ^ Heap->Encoding.SmallTagIndex;
    Entry->PreviousSize = (USHORT)PreviousUnits ^ Heap->Encoding.PreviousSize;
    Entry->SegmentOffset = RtlpSegmentOffset(Heap, Segment, Entry);
    Entry->UnusedBytes = UnusedBytes;
}

static
VOID
RtlpSetPreviousUnits(PHEAP Heap, PHEAP_ENTRY Entry, ULONG PreviousUnits)
{
    ASSERT(PreviousUnits <= MAXUSHORT);
    Entry->PreviousSize = (USHORT)PreviousUnits ^ Heap->Encoding.PreviousSize;
}

static
BOOLEAN
RtlpEntryIntact(const HEAP_ENTRY *Decoded)
{
    return Decoded->Size != 0 && Decoded->SmallTagIndex == RtlpHeapEntryChecksum(Decoded);
}

static
HEAP_ENTRY
RtlpReadIntactEntry(PHEAP Heap, PHEAP_ENTRY Entry)
{
    HEAP_ENTRY Decoded = RtlpReadHeapEntry(Heap, Entry);

    if (!RtlpEntryIntact(&Decoded))
        RtlpReportHeapCorruption(Heap, Entry);
    return Decoded;
}

static
BOOLEAN
RtlpIsVirtualBlock(PHEAP_ENTRY Entry)
{
    return Entry->UnusedBytes == HEAP_VIRTUAL_UNUSED_BYTES;
}

static
PHEAP_VIRTUAL_ALLOC_ENTRY
RtlpVirtualBlockOfEntry(PHEAP_ENTRY Entry)
{
    return CONTAINING_RECORD(Entry, HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock);
}

static
BOOLEAN
RtlpHeapSerialized(ULONG Flags)
{
    return !(Flags & HEAP_NO_SERIALIZE);
}

static
VOID
RtlpEnterHeap(PHEAP Heap, ULONG Flags)
{
    if (RtlpHeapSerialized(Flags))
        RtlEnterHeapLock(Heap->LockVariable, TRUE);
}

static
VOID
RtlpLeaveHeap(PHEAP Heap, ULONG Flags)
{
    if (RtlpHeapSerialized(Flags))
        RtlLeaveHeapLock(Heap->LockVariable);
}

VOID
RtlpRaiseHeapNoMemory(SIZE_T Size)
{
    EXCEPTION_RECORD Record;

    RtlZeroMemory(&Record, sizeof(Record));
    Record.ExceptionCode = STATUS_NO_MEMORY;
    Record.NumberParameters = 1;
    Record.ExceptionInformation[0] = Size;
    RtlRaiseException(&Record);
}

static
PVOID
RtlpFailAllocation(ULONG Flags, SIZE_T Size)
{
    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_NO_MEMORY);
    if (Flags & HEAP_GENERATE_EXCEPTIONS)
        RtlpRaiseHeapNoMemory(Size);
    return NULL;
}

static
BOOLEAN
RtlpHeapExecutable(PHEAP Heap)
{
    return (Heap->Flags & HEAP_CREATE_ENABLE_EXECUTE) != 0;
}

NTSTATUS
RtlpGetHeapMemory(BOOLEAN Executable, PVOID *BaseAddress, PSIZE_T Size, ULONG Type)
{
    if (Executable)
        return RtlpAllocateExecutableMemory(BaseAddress, Size, Type);
    return ZwAllocateVirtualMemory(NtCurrentProcess(), BaseAddress, 0, Size, Type, PAGE_READWRITE);
}

static
VOID
RtlpReleaseHeapMemory(BOOLEAN Executable, PVOID BaseAddress)
{
    SIZE_T Size = 0;
    NTSTATUS Status;

    Status = RtlpFreeHeapMemory(Executable, &BaseAddress, &Size, MEM_RELEASE);
    ASSERT(NT_SUCCESS(Status));
    UNREFERENCED_PARAMETER(Status);
}

static
ULONG
RtlpFreeClass(PHEAP Heap, ULONG Units)
{
    ULONG Scaled = Units + 1, High;

    if (Units < HEAP_FREE_LISTS - 1)
        return Units;
    if (!Heap->BlocksIndex->ExtendedLookup)
        return HEAP_FREE_LISTS - 1;
    BitScanReverse(&High, Scaled);
    ASSERT(High >= 7 && High < 16);
    return HEAP_FREE_LISTS - 1 + (High - 7) * 16 + ((Scaled >> (High - 4)) & 15);
}

static
PHEAP_LIST_LOOKUP
RtlpFreeLookup(PHEAP Heap, PULONG Class)
{
    PHEAP_LIST_LOOKUP Lookup = Heap->BlocksIndex;

    if (*Class >= HEAP_FREE_LISTS - 1 && Lookup->ExtendedLookup)
    {
        *Class -= HEAP_FREE_LISTS - 1;
        Lookup = Lookup->ExtendedLookup;
    }
    ASSERT(*Class < Lookup->ArraySize);
    return Lookup;
}

static
PLIST_ENTRY
RtlpFreeHint(PHEAP Heap, ULONG Class)
{
    PHEAP_LIST_LOOKUP Lookup = RtlpFreeLookup(Heap, &Class);

    return Lookup->ListHints[Class];
}

static
VOID
RtlpSetFreeHint(PHEAP Heap, ULONG Class, PLIST_ENTRY Link)
{
    PHEAP_LIST_LOOKUP Lookup = RtlpFreeLookup(Heap, &Class);

    Lookup->ListHints[Class] = Link;
    if (Link)
        Lookup->ListsInUseUlong[Class / 32] |= 1UL << (Class % 32);
    else
        Lookup->ListsInUseUlong[Class / 32] &= ~(1UL << (Class % 32));
}

static
PLIST_ENTRY
RtlpFirstHintFrom(PHEAP_LIST_LOOKUP Lookup, ULONG Class)
{
    ULONG Word, Bits, Bit;

    if (Class >= Lookup->ArraySize)
        return NULL;
    Word = Class / 32;
    Bits = Lookup->ListsInUseUlong[Word] & (MAXULONG << (Class % 32));
    while (!Bits)
    {
        if (++Word >= ROUND_UP(Lookup->ArraySize, 32) / 32)
            return NULL;
        Bits = Lookup->ListsInUseUlong[Word];
    }
    BitScanForward(&Bit, Bits);
    ASSERT(Lookup->ListHints[Word * 32 + Bit] != NULL);
    return Lookup->ListHints[Word * 32 + Bit];
}

static
PLIST_ENTRY
RtlpNextFreeLink(PHEAP Heap, ULONG Class)
{
    PHEAP_LIST_LOOKUP Lookup = Heap->BlocksIndex;
    PLIST_ENTRY Link = NULL;

    if (Class < HEAP_FREE_LISTS)
        Link = RtlpFirstHintFrom(Lookup, Class);
    if (!Link && Lookup->ExtendedLookup)
    {
        Class = (Class > HEAP_FREE_LISTS - 1) ? Class - (HEAP_FREE_LISTS - 1) : 0;
        Link = RtlpFirstHintFrom(Lookup->ExtendedLookup, Class);
    }
    return Link ? Link : &Heap->FreeLists;
}

static
VOID
RtlpLinkFreeEntry(PHEAP Heap, PHEAP_FREE_ENTRY Free, ULONG Units)
{
    ULONG Class = RtlpFreeClass(Heap, Units);
    PLIST_ENTRY Hint = RtlpFreeHint(Heap, Class), Next;

    ASSERT(Units >= HEAP_MIN_BLOCK_UNITS);
    ASSERT(Units <= HEAP_MAX_BLOCK_SIZE);
    Next = Hint ? Hint : RtlpNextFreeLink(Heap, Class + 1);
    while (Next != &Heap->FreeLists && RtlpFreeUnitsOfLink(Heap, Next) < Units)
        Next = Next->Flink;

    InsertTailList(Next, &Free->FreeList);
    if (!Hint || Next == Hint)
        RtlpSetFreeHint(Heap, Class, &Free->FreeList);

    Heap->TotalFreeSize += Units;
    if (Units >= HEAP_FREE_LISTS)
        ++Heap->NonDedicatedListLength;
}

static
VOID
RtlpUnlinkFreeEntry(PHEAP Heap, PHEAP_FREE_ENTRY Free, ULONG Units)
{
    ULONG Class = RtlpFreeClass(Heap, Units);
    PLIST_ENTRY Link = &Free->FreeList, Next = Link->Flink, Previous = Link->Blink;

    if (Next->Blink != Link || Previous->Flink != Link)
        RtlpReportHeapCorruption(Heap, Free);

    if (RtlpFreeHint(Heap, Class) == Link)
    {
        if (Next == &Heap->FreeLists || RtlpFreeClass(Heap, RtlpFreeUnitsOfLink(Heap, Next)) != Class)
            RtlpSetFreeHint(Heap, Class, NULL);
        else
            RtlpSetFreeHint(Heap, Class, Next);
    }

    Previous->Flink = Next;
    Next->Blink = Previous;
    ASSERT(Heap->TotalFreeSize >= Units);
    Heap->TotalFreeSize -= Units;
    if (Units >= HEAP_FREE_LISTS)
    {
        ASSERT(Heap->NonDedicatedListLength != 0);
        --Heap->NonDedicatedListLength;
    }
}

static
PHEAP_ENTRY
RtlpFindFreeEntry(PHEAP Heap, ULONG Units)
{
    ULONG Class = RtlpFreeClass(Heap, Units);
    PLIST_ENTRY Link = RtlpNextFreeLink(Heap, Class);

    while (Link != &Heap->FreeLists && RtlpFreeUnitsOfLink(Heap, Link) < Units)
        Link = Link->Flink;
    return (Link == &Heap->FreeLists) ? NULL : &RtlpFreeEntryOfLink(Link)->Entry;
}

/* The entry behind the range exists and is not free, or the merged block would be too large */
static
VOID
RtlpInsertFreeRange(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_ENTRY Entry, ULONG_PTR Units, ULONG PreviousUnits)
{
    ULONG Chunk;
    UCHAR Flags = 0;

    ASSERT(Units >= HEAP_MIN_BLOCK_UNITS);
    if (Heap->ForceFlags & HEAP_FREE_CHECKING_ENABLED)
        Flags = HEAP_ENTRY_FILL_PATTERN;

    while (Units)
    {
        Chunk = (ULONG)min(Units, HEAP_MAX_BLOCK_SIZE);
        if (Units - Chunk != 0 && Units - Chunk < HEAP_MIN_BLOCK_UNITS)
            Chunk -= HEAP_MIN_BLOCK_UNITS;
        if (Flags)
            RtlFillMemoryUlong((PHEAP_FREE_ENTRY)Entry + 1,
                               ((SIZE_T)Chunk << HEAP_ENTRY_SHIFT) - sizeof(HEAP_FREE_ENTRY), HEAP_FREED_FILL);
        RtlpWriteHeapEntry(Heap, Segment, Entry, Chunk, Flags, PreviousUnits, 0);
        RtlpLinkFreeEntry(Heap, (PHEAP_FREE_ENTRY)Entry, Chunk);
        Entry += Chunk;
        PreviousUnits = Chunk;
        Units -= Chunk;
    }
    RtlpSetPreviousUnits(Heap, Entry, PreviousUnits);
}

static
VOID
RtlpLinkUcr(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_UCR_DESCRIPTOR Descriptor)
{
    PLIST_ENTRY Link;

    ASSERT(((ULONG_PTR)Descriptor->Address & (PAGE_SIZE - 1)) == 0);
    ASSERT((Descriptor->Size & (PAGE_SIZE - 1)) == 0);
    for (Link = Segment->UCRSegmentList.Flink; Link != &Segment->UCRSegmentList; Link = Link->Flink)
    {
        if (CONTAINING_RECORD(Link, HEAP_UCR_DESCRIPTOR, SegmentEntry)->Address > Descriptor->Address)
            break;
    }
    InsertTailList(Link, &Descriptor->SegmentEntry);

    if (Descriptor->Size)
    {
        for (Link = Heap->UCRList.Flink; Link != &Heap->UCRList; Link = Link->Flink)
        {
            if (CONTAINING_RECORD(Link, HEAP_UCR_DESCRIPTOR, ListEntry)->Size >= Descriptor->Size)
                break;
        }
        InsertTailList(Link, &Descriptor->ListEntry);
    }
    else
    {
        InitializeListHead(&Descriptor->ListEntry);
    }

    ++Segment->NumberOfUnCommittedRanges;
    Segment->NumberOfUnCommittedPages += (ULONG)(Descriptor->Size / PAGE_SIZE);
    ++Heap->Counters.TotalUCRs;
    if (Descriptor->Size >= HEAP_LARGE_UCR)
        Heap->Counters.TotalMemoryLargeUCR += Descriptor->Size;
}

static
VOID
RtlpUnlinkUcr(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_UCR_DESCRIPTOR Descriptor)
{
    ASSERT(Segment->NumberOfUnCommittedRanges != 0);
    ASSERT(Segment->NumberOfUnCommittedPages >= Descriptor->Size / PAGE_SIZE);
    RemoveEntryList(&Descriptor->SegmentEntry);
    RemoveEntryList(&Descriptor->ListEntry);
    --Segment->NumberOfUnCommittedRanges;
    Segment->NumberOfUnCommittedPages -= (ULONG)(Descriptor->Size / PAGE_SIZE);
    --Heap->Counters.TotalUCRs;
    if (Descriptor->Size >= HEAP_LARGE_UCR)
        Heap->Counters.TotalMemoryLargeUCR -= Descriptor->Size;
}

static
PHEAP_ENTRY
RtlpWriteRunTail(PHEAP Heap, PHEAP_SEGMENT Segment, ULONG_PTR CommitEnd, SIZE_T UncommittedSize)
{
    ULONG TailUnits = RtlpTailUnits(Heap);
    PHEAP_ENTRY Tail = (PHEAP_ENTRY)CommitEnd - TailUnits;
    PHEAP_UCR_DESCRIPTOR Descriptor = (PHEAP_UCR_DESCRIPTOR)(Tail + 1);

    RtlpWriteHeapEntry(Heap, Segment, Tail, TailUnits, HEAP_ENTRY_BUSY | HEAP_ENTRY_LAST_ENTRY, 0, 1);
    Descriptor->Address = (PVOID)CommitEnd;
    Descriptor->Size = UncommittedSize;
    RtlpLinkUcr(Heap, Segment, Descriptor);
    return Tail;
}

static
BOOLEAN
RtlpDecommitFreeRange(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_ENTRY Entry, ULONG Units, ULONG PreviousUnits)
{
    ULONG_PTR Begin = (ULONG_PTR)Entry, End = (ULONG_PTR)(Entry + Units), Start, Stop;
    PHEAP_UCR_DESCRIPTOR Before = NULL, After = NULL, Descriptor;
    PHEAP_ENTRY Next = Entry + Units, Tail;
    ULONG TailBytes = RtlpTailUnits(Heap) << HEAP_ENTRY_SHIFT;
    ULONG PadBytes = RtlpPadUnits(Heap) << HEAP_ENTRY_SHIFT;
    SIZE_T AfterSize = 0, Size, Trail = 0;
    PLIST_ENTRY Link;
    HEAP_ENTRY Decoded;
    PVOID Address;

    if (Heap->CommitRoutine)
        return FALSE;

    Decoded = RtlpReadIntactEntry(Heap, Next);
    if (Decoded.Flags & HEAP_ENTRY_LAST_ENTRY)
    {
        After = (PHEAP_UCR_DESCRIPTOR)(Next + 1);
        End = (ULONG_PTR)After->Address;
        AfterSize = After->Size;
    }

    if (PreviousUnits == 0)
    {
        for (Link = Segment->UCRSegmentList.Flink; Link != &Segment->UCRSegmentList; Link = Link->Flink)
        {
            Descriptor = CONTAINING_RECORD(Link, HEAP_UCR_DESCRIPTOR, SegmentEntry);
            if ((ULONG_PTR)Descriptor->Address + Descriptor->Size + PadBytes == Begin)
                Before = Descriptor;
        }
        ASSERT(Before != NULL);
        if (!Before)
            return FALSE;
        Start = Begin - PadBytes;
    }
    else
    {
        Start = ROUND_UP(Begin + TailBytes, PAGE_SIZE);
        if (Start - TailBytes != Begin && Start - TailBytes < Begin + sizeof(HEAP_FREE_ENTRY))
            Start += PAGE_SIZE;
    }

    if (After)
    {
        Stop = End;
    }
    else
    {
        Stop = ROUND_DOWN(End - PadBytes, PAGE_SIZE);
        Trail = End - Stop - PadBytes;
        if (Trail != 0 && Trail < sizeof(HEAP_FREE_ENTRY))
        {
            Stop -= PAGE_SIZE;
            Trail += PAGE_SIZE;
        }
    }
    if (Stop <= Start)
        return FALSE;

    if (After)
        RtlpUnlinkUcr(Heap, Segment, After);

    Address = (PVOID)Start;
    Size = Stop - Start;
    if (!NT_SUCCESS(RtlpFreeHeapMemory(RtlpHeapExecutable(Heap), &Address, &Size, MEM_DECOMMIT)))
    {
        if (After)
            RtlpLinkUcr(Heap, Segment, After);
        return FALSE;
    }
    ASSERT(Size == Stop - Start);
    ++Heap->Counters.DeCommitOps;
    Heap->Counters.TotalMemoryCommitted -= Size;

    if (Before)
    {
        RtlpUnlinkUcr(Heap, Segment, Before);
        Before->Size += Size + AfterSize;
        RtlpLinkUcr(Heap, Segment, Before);
    }
    else
    {
        Tail = RtlpWriteRunTail(Heap, Segment, Start, Size + AfterSize);
        if (Tail != Entry)
            RtlpInsertFreeRange(Heap, Segment, Entry, Tail - Entry, PreviousUnits);
        else
            RtlpSetPreviousUnits(Heap, Tail, PreviousUnits);
    }

    if (!After)
    {
        if (Trail)
            RtlpInsertFreeRange(Heap, Segment, (PHEAP_ENTRY)(Stop + PadBytes), Trail >> HEAP_ENTRY_SHIFT, 0);
        else
            RtlpSetPreviousUnits(Heap, Next, 0);
    }
    return TRUE;
}

static
VOID
RtlpMergeFreeNeighbors(PHEAP Heap, PHEAP_ENTRY *Entry, PULONG_PTR Units, PULONG PreviousUnits)
{
    PHEAP_ENTRY Other;
    HEAP_ENTRY Neighbor;

    if (*PreviousUnits)
    {
        Other = *Entry - *PreviousUnits;
        Neighbor = RtlpReadIntactEntry(Heap, Other);
        if (Neighbor.Size != *PreviousUnits)
            RtlpReportHeapCorruption(Heap, *Entry);
        if (!(Neighbor.Flags & HEAP_ENTRY_BUSY))
        {
            RtlpUnlinkFreeEntry(Heap, (PHEAP_FREE_ENTRY)Other, Neighbor.Size);
            *Entry = Other;
            *Units += Neighbor.Size;
            *PreviousUnits = Neighbor.PreviousSize;
        }
    }

    Other = *Entry + *Units;
    Neighbor = RtlpReadIntactEntry(Heap, Other);
    if (!(Neighbor.Flags & HEAP_ENTRY_BUSY))
    {
        RtlpUnlinkFreeEntry(Heap, (PHEAP_FREE_ENTRY)Other, Neighbor.Size);
        *Units += Neighbor.Size;
    }
}

static
VOID
RtlpFreeUnits(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_ENTRY Entry, ULONG_PTR Units, ULONG PreviousUnits,
              BOOLEAN MayDecommit)
{
    SIZE_T Trigger;

    if (!(Heap->Flags & HEAP_DISABLE_COALESCE_ON_FREE))
        RtlpMergeFreeNeighbors(Heap, &Entry, &Units, &PreviousUnits);

    if (MayDecommit && !Heap->CommitRoutine && Units >= Heap->DeCommitFreeBlockThreshold)
    {
        Trigger = Heap->Counters.TotalMemoryCommitted >> (HEAP_ENTRY_SHIFT + HEAP_COMMIT_THRESHOLD_SHIFT);
        if (Heap->TotalFreeSize + Units >= Trigger)
        {
            /* Ranges over the largest block size are kept as several adjacent free blocks */
            if (!(Heap->Flags & HEAP_DISABLE_COALESCE_ON_FREE))
                RtlpMergeFreeNeighbors(Heap, &Entry, &Units, &PreviousUnits);
            if (Units > HEAP_MAX_BLOCK_SIZE &&
                RtlpDecommitFreeRange(Heap, Segment, Entry, (ULONG)Units, PreviousUnits))
                return;
        }
    }
    RtlpInsertFreeRange(Heap, Segment, Entry, Units, PreviousUnits);
}

static
BOOLEAN
RtlpCommitUcr(PHEAP Heap, PHEAP_UCR_DESCRIPTOR Descriptor, SIZE_T Bytes)
{
    PHEAP_ENTRY Tail = (PHEAP_ENTRY)Descriptor - 1, Limit;
    PHEAP_SEGMENT Segment = RtlpSegmentOfEntry(Heap, Tail);
    ULONG PreviousUnits = RtlpReadIntactEntry(Heap, Tail).PreviousSize;
    PVOID Address = Descriptor->Address;
    SIZE_T Total = Descriptor->Size, Size = Bytes;
    ULONG_PTR CommitEnd;
    HEAP_ENTRY Previous;
    NTSTATUS Status;

    ASSERT(Segment->Heap == Heap);
    ASSERT(Bytes != 0 && Bytes <= Total);
    if (Heap->CommitRoutine)
        Status = Heap->CommitRoutine(Heap, &Address, &Size);
    else
        Status = RtlpGetHeapMemory(RtlpHeapExecutable(Heap), &Address, &Size, MEM_COMMIT);
    if (!NT_SUCCESS(Status))
    {
        ++Heap->Counters.CommitFailures;
        return FALSE;
    }
    ASSERT(Address == Descriptor->Address);
    ASSERT(Size >= Bytes && Size <= Total);
    ASSERT((Size & (PAGE_SIZE - 1)) == 0);
    ++Heap->Counters.CommittOps;
    Heap->Counters.TotalMemoryCommitted += Size;

    RtlpUnlinkUcr(Heap, Segment, Descriptor);
    if (PreviousUnits)
    {
        Previous = RtlpReadIntactEntry(Heap, Tail - PreviousUnits);
        if (!(Previous.Flags & HEAP_ENTRY_BUSY))
        {
            ASSERT(Previous.Size == PreviousUnits);
            Tail -= PreviousUnits;
            RtlpUnlinkFreeEntry(Heap, (PHEAP_FREE_ENTRY)Tail, PreviousUnits);
            PreviousUnits = Previous.PreviousSize;
        }
    }
    CommitEnd = (ULONG_PTR)Address + Size;
    if (Size == Total && CommitEnd != (ULONG_PTR)Segment->LastValidEntry)
        Limit = (PHEAP_ENTRY)CommitEnd + RtlpPadUnits(Heap);
    else
        Limit = RtlpWriteRunTail(Heap, Segment, CommitEnd, Total - Size);
    RtlpFreeUnits(Heap, Segment, Tail, Limit - Tail, PreviousUnits, FALSE);
    return TRUE;
}

static
VOID
RtlpInitializeSegment(PHEAP Heap, PHEAP_SEGMENT Segment, ULONG HeaderBytes, SIZE_T CommitSize, SIZE_T ReserveSize,
                      ULONG SegmentFlags, ULONG HeadUnits)
{
    ULONG HeaderUnits = HeaderBytes >> HEAP_ENTRY_SHIFT;
    ULONG_PTR Base = (ULONG_PTR)Segment;
    PHEAP_ENTRY First = (PHEAP_ENTRY)(Base + HeaderBytes), Tail;

    ASSERT((HeaderBytes & (HEAP_ENTRY_SIZE - 1)) == 0);
    ASSERT((Base & (PAGE_SIZE - 1)) == 0);
    ASSERT(CommitSize <= ReserveSize);
    Segment->SegmentSignature = HEAP_SEGMENT_SIGNATURE;
    Segment->SegmentFlags = SegmentFlags;
    Segment->Heap = Heap;
    Segment->BaseAddress = (PVOID)Base;
    Segment->NumberOfPages = (ULONG)(ReserveSize / PAGE_SIZE);
    Segment->FirstEntry = First;
    Segment->LastValidEntry = (PHEAP_ENTRY)(Base + ReserveSize);
    InitializeListHead(&Segment->UCRSegmentList);
    InsertTailList(&Heap->SegmentList, &Segment->SegmentListEntry);
    ++Heap->Counters.TotalSegments;
    Heap->Counters.TotalMemoryReserved += ReserveSize;
    Heap->Counters.TotalMemoryCommitted += CommitSize;

    RtlpWriteHeapEntry(Heap, Segment, &Segment->Entry, HeaderUnits, HEAP_ENTRY_BUSY, 0, 1);
    Tail = RtlpWriteRunTail(Heap, Segment, Base + CommitSize, ReserveSize - CommitSize);
    if (HeadUnits)
    {
        RtlpWriteHeapEntry(Heap, Segment, First, HeadUnits, HEAP_ENTRY_BUSY, HeaderUnits, HEAP_BLOCK_OVERHEAD);
        First += HeadUnits;
        HeaderUnits = HeadUnits;
    }
    ASSERT(First + HEAP_MIN_BLOCK_UNITS <= Tail);
    RtlpInsertFreeRange(Heap, Segment, First, Tail - First, HeaderUnits);
}

static
BOOLEAN
RtlpAddSegment(PHEAP Heap, ULONG Units)
{
    SIZE_T Needed = ROUND_UP(((SIZE_T)Units << HEAP_ENTRY_SHIFT) + HEAP_VIRTUAL_ALIGNMENT, HEAP_VIRTUAL_ALIGNMENT);
    SIZE_T Reserve = min(Heap->SegmentReserve, HEAP_MAX_SEGMENT_RESERVE), Commit = PAGE_SIZE;
    BOOLEAN Executable = RtlpHeapExecutable(Heap);
    PVOID Base, CommitBase;
    NTSTATUS Status;

    Reserve = ROUND_UP(max(Reserve, Needed), HEAP_VIRTUAL_ALIGNMENT);
    for (;;)
    {
        Base = NULL;
        Status = RtlpGetHeapMemory(Executable, &Base, &Reserve, MEM_RESERVE);
        if (NT_SUCCESS(Status))
            break;
        if (Reserve <= Needed)
            return FALSE;
        Reserve = max(ROUND_DOWN(Reserve / 2, HEAP_VIRTUAL_ALIGNMENT), Needed);
    }

    CommitBase = Base;
    Status = RtlpGetHeapMemory(Executable, &CommitBase, &Commit, MEM_COMMIT);
    if (!NT_SUCCESS(Status))
    {
        ++Heap->Counters.CommitFailures;
        RtlpReleaseHeapMemory(Executable, Base);
        return FALSE;
    }

    RtlpInitializeSegment(Heap, Base, sizeof(HEAP_SEGMENT) + (RtlpPadUnits(Heap) << HEAP_ENTRY_SHIFT), PAGE_SIZE,
                          Reserve - PAGE_SIZE, 0, 0);
    if (Heap->SegmentReserve < HEAP_MAX_SEGMENT_RESERVE)
        Heap->SegmentReserve = min(Heap->SegmentReserve * 2, HEAP_MAX_SEGMENT_RESERVE);
    return TRUE;
}

static
BOOLEAN
RtlpExtendHeap(PHEAP Heap, ULONG Units)
{
    SIZE_T Bytes = ROUND_UP((SIZE_T)Units << HEAP_ENTRY_SHIFT, PAGE_SIZE);
    PHEAP_UCR_DESCRIPTOR Descriptor;
    PLIST_ENTRY Link;
    ULONG Pass;

    for (Pass = 0; Pass < 2; ++Pass)
    {
        for (Link = Heap->UCRList.Flink; Link != &Heap->UCRList; Link = Link->Flink)
        {
            Descriptor = CONTAINING_RECORD(Link, HEAP_UCR_DESCRIPTOR, ListEntry);
            if (Descriptor->Size >= Bytes)
                return RtlpCommitUcr(Heap, Descriptor, Bytes);
        }
        if (Pass != 0 || !(Heap->Flags & HEAP_GROWABLE) || !RtlpAddSegment(Heap, Units))
            return FALSE;
        if (RtlpFindFreeEntry(Heap, Units))
            return TRUE;
    }
    return FALSE;
}

static
PHEAP_ENTRY
RtlpAllocateUnits(PHEAP Heap, ULONG Units, UCHAR Flags, PULONG Granted)
{
    PHEAP_ENTRY Entry;
    PHEAP_SEGMENT Segment;
    HEAP_ENTRY Decoded;
    ULONG Rest;

    ASSERT(Units >= HEAP_MIN_BLOCK_UNITS);
    ASSERT(Units <= HEAP_MAX_BLOCK_SIZE);
    Entry = RtlpFindFreeEntry(Heap, Units);
    if (!Entry)
    {
        if (!RtlpExtendHeap(Heap, Units))
            return NULL;
        Entry = RtlpFindFreeEntry(Heap, Units);
        if (!Entry)
            return NULL;
    }

    Decoded = RtlpReadIntactEntry(Heap, Entry);
    if (Decoded.Flags & HEAP_ENTRY_BUSY)
        RtlpReportHeapCorruption(Heap, Entry);
    ASSERT(Decoded.Size >= Units);
    Segment = RtlpSegmentOfEntry(Heap, Entry);
    if (Segment->Heap != Heap)
        RtlpReportHeapCorruption(Heap, Entry);
    RtlpUnlinkFreeEntry(Heap, (PHEAP_FREE_ENTRY)Entry, Decoded.Size);

    Rest = Decoded.Size - Units;
    if (Rest < HEAP_MIN_BLOCK_UNITS)
    {
        Units = Decoded.Size;
        Rest = 0;
    }
    RtlpWriteHeapEntry(Heap, Segment, Entry, Units, Flags, Decoded.PreviousSize, HEAP_BLOCK_OVERHEAD);
    if (Rest)
        RtlpFreeUnits(Heap, Segment, Entry + Units, Rest, Units, FALSE);
    *Granted = Units;
    return Entry;
}

static
VOID
RtlpBuildLargeIndex(PHEAP Heap)
{
    PHEAP_LARGE_INDEX Index;
    PHEAP_ENTRY Entry;
    PLIST_ENTRY Link, Large;
    ULONG Units, Class;

    if (Heap->BlocksIndex->ExtendedLookup || Heap->NonDedicatedListLength < HEAP_LARGE_INDEX_TRIGGER)
        return;
    Units = (ULONG)(ROUND_UP(sizeof(*Index) + HEAP_ENTRY_SIZE, 2 * HEAP_ENTRY_SIZE) >> HEAP_ENTRY_SHIFT);
    if (!RtlpFindFreeEntry(Heap, Units))
        return;
    Entry = RtlpAllocateUnits(Heap, Units, HEAP_ENTRY_BUSY, &Units);
    ASSERT(Entry != NULL);

    Index = (PHEAP_LARGE_INDEX)(Entry + 1);
    RtlZeroMemory(Index, sizeof(*Index));
    Index->Lookup.ArraySize = HEAP_LARGE_CLASSES;
    Index->Lookup.BaseIndex = HEAP_FREE_LISTS - 1;
    Index->Lookup.ListHead = &Heap->FreeLists;
    Index->Lookup.ListsInUseUlong = Index->InUse;
    Index->Lookup.ListHints = Index->Hints;

    Large = RtlpNextFreeLink(Heap, HEAP_FREE_LISTS - 1);
    RtlpSetFreeHint(Heap, HEAP_FREE_LISTS - 1, NULL);
    Heap->BlocksIndex->ExtendedLookup = &Index->Lookup;
    for (Link = Large; Link != &Heap->FreeLists; Link = Link->Flink)
    {
        Class = RtlpFreeClass(Heap, RtlpFreeUnitsOfLink(Heap, Link));
        if (!RtlpFreeHint(Heap, Class))
            RtlpSetFreeHint(Heap, Class, Link);
    }
}

static
BOOLEAN
RtlpIsInternalBlock(PHEAP Heap, PHEAP_ENTRY Entry)
{
    PVOID Block = Entry + 1;

    return Block == (PVOID)Heap->FrontEndHeapUsageData || Block == (PVOID)Heap->BlocksIndex->ExtendedLookup;
}

static
SIZE_T
RtlpExtraBytes(PHEAP Heap)
{
    return ROUND_UP(sizeof(HEAP_ENTRY_EXTRA), ~Heap->AlignMask + 1);
}

static
SIZE_T
RtlpHeldSize(ULONG Flags, SIZE_T Size, SIZE_T Granularity)
{
    SIZE_T Extra = (Flags & HEAP_SETTABLE_USER_VALUE) ? sizeof(HEAP_ENTRY_EXTRA) : 0;

    return ROUND_UP(max(Size + Extra, 1), Granularity) - Extra;
}

/* The unit before the extra data of a paged block holds the count of its unused bytes */
static
PULONG
RtlpPagedUnusedBytes(PHEAP_ENTRY Entry, ULONG Units, ULONG EntryFlags)
{
    return (PULONG)(Entry + Units - ((EntryFlags & HEAP_ENTRY_EXTRA_PRESENT) ? 2 : 1));
}

static
SIZE_T
RtlpBlockUnits(PHEAP Heap, ULONG Flags, SIZE_T Size, BOOLEAN Paged, BOOLEAN Slow)
{
    SIZE_T Bytes;

    if (Paged)
        Size = RtlpHeldSize(Flags, Size, PAGE_SIZE) + HEAP_ENTRY_SIZE;
    if (Slow || (Flags & HEAP_EXTRA_FLAGS_MASK) || RtlpHeapIsDefault(Heap))
        Bytes = (Size + Heap->AlignRound) & Heap->AlignMask;
    else
        Bytes = (Size + ~Heap->AlignMask + HEAP_BLOCK_OVERHEAD) & Heap->AlignMask;
    Bytes = max(Bytes, sizeof(HEAP_FREE_ENTRY));
    if (Flags & HEAP_SETTABLE_USER_VALUE)
        Bytes += RtlpExtraBytes(Heap);
    return Bytes >> HEAP_ENTRY_SHIFT;
}

static
UCHAR
RtlpEntryFlagsOfRequest(PHEAP Heap, ULONG Flags)
{
    UCHAR EntryFlags = HEAP_ENTRY_BUSY | (UCHAR)((Flags & HEAP_SETTABLE_USER_FLAGS) >> HEAP_USER_FLAGS_SHIFT);

    if (Flags & HEAP_SETTABLE_USER_VALUE)
        EntryFlags |= HEAP_ENTRY_EXTRA_PRESENT;
    if (Heap->ForceFlags & HEAP_TAIL_CHECKING_ENABLED)
        EntryFlags |= HEAP_ENTRY_FILL_PATTERN;
    return EntryFlags;
}

PHEAP_ENTRY_EXTRA
RtlpGetHeapEntryExtra(PHEAP Heap, PHEAP_ENTRY Entry)
{
    HEAP_ENTRY Decoded;

    if (Entry->SegmentOffset == HEAP_LFH_INDEX)
        return (Entry->Flags & HEAP_ENTRY_EXTRA_PRESENT) ? RtlpLfhExtraOfEntry(Entry) : NULL;
    Decoded = RtlpReadHeapEntry(Heap, Entry);
    if (!(Decoded.Flags & HEAP_ENTRY_EXTRA_PRESENT))
        return NULL;
    if (RtlpIsVirtualBlock(Entry))
        return &RtlpVirtualBlockOfEntry(Entry)->ExtraStuff;
    return (PHEAP_ENTRY_EXTRA)(Entry + Decoded.Size - 1);
}

static
SIZE_T
RtlpEntryDataSize(PHEAP Heap, PHEAP_ENTRY Entry)
{
    HEAP_ENTRY Decoded = RtlpReadHeapEntry(Heap, Entry);
    SIZE_T Bytes;

    if (RtlpIsVirtualBlock(Entry))
        return RtlpVirtualBlockOfEntry(Entry)->CommitSize - Decoded.Size;
    Bytes = (SIZE_T)Decoded.Size << HEAP_ENTRY_SHIFT;
    if (Entry->UnusedBytes == HEAP_PAGED_UNUSED_BYTES)
        return Bytes - min(Bytes, *RtlpPagedUnusedBytes(Entry, Decoded.Size, Decoded.Flags));
    return Bytes - Decoded.UnusedBytes;
}

static
VOID
RtlpSetUnusedBytes(PHEAP_ENTRY Entry, ULONG Units, ULONG EntryFlags, SIZE_T Size, BOOLEAN Paged)
{
    SIZE_T Unused = ((SIZE_T)Units << HEAP_ENTRY_SHIFT) - Size;

    ASSERT(Unused >= HEAP_BLOCK_OVERHEAD);
    if (Paged)
    {
        ASSERT(Unused <= 2 * PAGE_SIZE);
        *RtlpPagedUnusedBytes(Entry, Units, EntryFlags) = (ULONG)Unused;
        Entry->UnusedBytes = HEAP_PAGED_UNUSED_BYTES;
        return;
    }
    ASSERT(Unused < HEAP_PAGED_UNUSED_BYTES);
    Entry->UnusedBytes = (UCHAR)Unused;
}

static
VOID
RtlpFillBlockTail(PHEAP Heap, PVOID Ptr, SIZE_T Size)
{
    if (Heap->ForceFlags & HEAP_TAIL_CHECKING_ENABLED)
        RtlFillMemory((PUCHAR)Ptr + Size, HEAP_ENTRY_SIZE, HEAP_TAIL_FILL);
}

static
SIZE_T
RtlpVirtualCommitSize(PHEAP Heap, SIZE_T Size)
{
    SIZE_T Bytes = Size + sizeof(HEAP_VIRTUAL_ALLOC_ENTRY);

    if (Heap->ForceFlags & HEAP_TAIL_CHECKING_ENABLED)
        Bytes += HEAP_ENTRY_SIZE;
    return ROUND_UP(Bytes, PAGE_SIZE);
}

static
VOID
RtlpWriteVirtualEntry(PHEAP Heap, PHEAP_VIRTUAL_ALLOC_ENTRY Block, ULONG Flags, SIZE_T Size, BOOLEAN FillTail)
{
    UCHAR EntryFlags = RtlpEntryFlagsOfRequest(Heap, RtlpHeapIsDefault(Heap) ? Flags : Flags | HEAP_SETTABLE_USER_VALUE);

    ASSERT(Block->CommitSize - Size <= MAXUSHORT);
    if (!FillTail)
        EntryFlags &= ~HEAP_ENTRY_FILL_PATTERN;
    RtlpWriteHeapEntry(Heap, &Heap->Segment, &Block->BusyBlock, (ULONG)(Block->CommitSize - Size), EntryFlags, 0,
                       HEAP_VIRTUAL_UNUSED_BYTES);
    if (FillTail)
        RtlpFillBlockTail(Heap, &Block->BusyBlock + 1, Size);
}

static
PVOID
RtlpAllocateVirtualBlock(PHEAP Heap, ULONG Flags, SIZE_T Size)
{
    SIZE_T Commit = RtlpVirtualCommitSize(Heap, Size);
    SIZE_T Offset = (SIZE_T)(RtlpHeapRandom() % HEAP_VIRTUAL_OFFSETS) * PAGE_SIZE;
    SIZE_T Held = RtlpHeapIsDefault(Heap) ? RtlpHeldSize(Flags, Size, HEAP_VIRTUAL_ALIGNMENT) : Size;
    SIZE_T Reserve = Offset + RtlpVirtualCommitSize(Heap, Held) + PAGE_SIZE;
    BOOLEAN Executable = RtlpHeapExecutable(Heap);
    PHEAP_VIRTUAL_ALLOC_ENTRY Block;
    PVOID Base = NULL, Address;

    if (!NT_SUCCESS(RtlpGetHeapMemory(Executable, &Base, &Reserve, MEM_RESERVE)))
        return NULL;
    ASSERT(((ULONG_PTR)Base & (HEAP_VIRTUAL_ALIGNMENT - 1)) == 0);
    Address = (PUCHAR)Base + Offset;
    if (!NT_SUCCESS(RtlpGetHeapMemory(Executable, &Address, &Commit, MEM_COMMIT)))
    {
        RtlpReleaseHeapMemory(Executable, Base);
        return NULL;
    }

    Block = Address;
    Block->CommitSize = Commit;
    Block->ReserveSize = Reserve;
    RtlpWriteVirtualEntry(Heap, Block, Flags, Size,
                          RtlpHeapIsDefault(Heap) &&
                          ((RtlGetNtGlobalFlags() & FLG_HEAP_ENABLE_TAIL_CHECK) ||
                           RtlpBlockUnits(Heap, Flags, Size, FALSE, TRUE) <= Heap->VirtualMemoryThreshold));
    InsertTailList(&Heap->VirtualAllocdBlocks, &Block->Entry);
    Heap->Counters.TotalSizeInVirtualBlocks += Commit;
    return &Block->BusyBlock + 1;
}

static
VOID
RtlpFreeVirtualBlock(PHEAP Heap, PHEAP_VIRTUAL_ALLOC_ENTRY Block)
{
    PLIST_ENTRY Link = &Block->Entry;

    if (Link->Flink->Blink != Link || Link->Blink->Flink != Link)
        RtlpReportHeapCorruption(Heap, &Block->BusyBlock + 1);
    RemoveEntryList(Link);
    ASSERT(Heap->Counters.TotalSizeInVirtualBlocks >= Block->CommitSize);
    Heap->Counters.TotalSizeInVirtualBlocks -= Block->CommitSize;
    RtlpReleaseHeapMemory(RtlpHeapExecutable(Heap), (PVOID)ROUND_DOWN((ULONG_PTR)Block, HEAP_VIRTUAL_ALIGNMENT));
}

static
PVOID
RtlpAllocateBlock(PHEAP Heap, ULONG Flags, SIZE_T Size)
{
    SIZE_T Held = Size + ((Flags & HEAP_SETTABLE_USER_VALUE) ? sizeof(HEAP_ENTRY_EXTRA) : 0);
    BOOLEAN Paged = RtlpHeapIsDefault(Heap) && Held > HEAP_DEFAULT_LARGEST_FIXED_SIZE;
    PHEAP_ENTRY Entry;
    UCHAR EntryFlags;
    ULONG Granted;
    SIZE_T Units;

    if (Paged && Held > HEAP_DEFAULT_LARGEST_PAGED_SIZE)
        return RtlpAllocateVirtualBlock(Heap, Flags, Size);
    Units = RtlpBlockUnits(Heap, Flags, Size, Paged, FALSE);
    if (Units > Heap->VirtualMemoryThreshold && (Heap->Flags & HEAP_GROWABLE))
        return RtlpAllocateVirtualBlock(Heap, Flags, Size);
    if (Units > Heap->VirtualMemoryThreshold)
        return NULL;

    RtlpLfhNoteBackendAllocate(Heap, Flags, Size);
    EntryFlags = RtlpEntryFlagsOfRequest(Heap, Flags);
    Entry = RtlpAllocateUnits(Heap, (ULONG)Units, EntryFlags, &Granted);
    if (!Entry)
        return NULL;
    RtlpSetUnusedBytes(Entry, Granted, EntryFlags, Size, Paged);
    if (Flags & HEAP_SETTABLE_USER_VALUE)
        RtlZeroMemory(Entry + Granted - 1, sizeof(HEAP_ENTRY_EXTRA));
    RtlpFillBlockTail(Heap, Entry + 1, Size);
    return Entry + 1;
}

/* Reads the header without the lock: a fault on a bad pointer must not leave the heap locked */
static
BOOLEAN
RtlpIsPlausibleBlock(PVOID Ptr)
{
    if ((ULONG_PTR)Ptr & (HEAP_ENTRY_SIZE - 1))
        return FALSE;
    return ((PHEAP_ENTRY)Ptr - 1)->UnusedBytes != 0;
}

static
PHEAP_SEGMENT
RtlpCheckedSegmentOfEntry(PHEAP Heap, PHEAP_ENTRY Entry)
{
    PHEAP_SEGMENT Segment = RtlpSegmentOfEntry(Heap, Entry);

    if (Segment->SegmentSignature != HEAP_SEGMENT_SIGNATURE || Segment->Heap != Heap)
        return NULL;
    if (Entry < Segment->FirstEntry || Entry >= Segment->LastValidEntry)
        return NULL;
    return Segment;
}

static
VOID
RtlpFreeBlock(PHEAP Heap, PHEAP_ENTRY Entry)
{
    HEAP_ENTRY Decoded = RtlpReadIntactEntry(Heap, Entry);
    PHEAP_SEGMENT Segment;

    if (!(Decoded.Flags & HEAP_ENTRY_BUSY))
        RtlpReportHeapCorruption(Heap, Entry + 1);
    if (RtlpIsVirtualBlock(Entry))
    {
        RtlpFreeVirtualBlock(Heap, RtlpVirtualBlockOfEntry(Entry));
        return;
    }

    Segment = RtlpCheckedSegmentOfEntry(Heap, Entry);
    if (!Segment || RtlpReadHeapEntry(Heap, Entry + Decoded.Size).PreviousSize != Decoded.Size)
        RtlpReportHeapCorruption(Heap, Entry + 1);
    RtlpLfhNoteBackendFree(Heap, RtlpEntryDataSize(Heap, Entry), (Decoded.Flags & HEAP_ENTRY_EXTRA_PRESENT) != 0);
    RtlpFreeUnits(Heap, Segment, Entry, Decoded.Size, Decoded.PreviousSize, TRUE);
    RtlpBuildLargeIndex(Heap);
}

static
BOOLEAN
RtlpTailIntact(PHEAP Heap, PHEAP_ENTRY Entry, const HEAP_ENTRY *Decoded)
{
    PUCHAR Tail;
    ULONG Index;

    if (!(Decoded->Flags & HEAP_ENTRY_FILL_PATTERN))
        return TRUE;
    Tail = (PUCHAR)(Entry + 1) + RtlpEntryDataSize(Heap, Entry);
    for (Index = 0; Index < HEAP_ENTRY_SIZE; ++Index)
    {
        if (Tail[Index] != HEAP_TAIL_FILL)
        {
            DPRINT1("Heap block at %p modified at %p past its requested size\n", Entry, Tail + Index);
            return FALSE;
        }
    }
    return TRUE;
}

static
BOOLEAN
RtlpValidateBlock(PHEAP Heap, PVOID Ptr)
{
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)Ptr - 1;
    PHEAP_VIRTUAL_ALLOC_ENTRY Block;
    HEAP_ENTRY Decoded;

    if (!RtlpIsPlausibleBlock(Ptr))
        return FALSE;
    Decoded = RtlpReadHeapEntry(Heap, Entry);
    if (!RtlpEntryIntact(&Decoded) || !(Decoded.Flags & HEAP_ENTRY_BUSY))
        return FALSE;
    if (RtlpIsVirtualBlock(Entry))
    {
        Block = RtlpVirtualBlockOfEntry(Entry);
        return Block->Entry.Flink->Blink == &Block->Entry && RtlpTailIntact(Heap, Entry, &Decoded);
    }
    return RtlpCheckedSegmentOfEntry(Heap, Entry) != NULL && RtlpTailIntact(Heap, Entry, &Decoded);
}

static
BOOLEAN
RtlpHeapIsDamaged(PHEAP Heap, PVOID Address)
{
    DPRINT1("Heap %p: entry %p is damaged\n", Heap, Address);
    if (!RtlpHeapIsDefault(Heap))
        RtlpReportHeapCorruption(Heap, Address);
    return FALSE;
}

static
BOOLEAN
RtlpValidateSegment(PHEAP Heap, PHEAP_SEGMENT Segment, PSIZE_T FreeUnits, PULONG FreeEntries)
{
    ULONG PreviousUnits = RtlpReadHeapEntry(Heap, &Segment->Entry).Size;
    PHEAP_ENTRY Entry = Segment->FirstEntry, Next;
    PHEAP_UCR_DESCRIPTOR Descriptor;
    ULONG_PTR RunEnd = 0;
    PLIST_ENTRY Link;
    HEAP_ENTRY Decoded;
    SIZE_T FillBytes;

    if (Segment->SegmentSignature != HEAP_SEGMENT_SIGNATURE || Segment->Heap != Heap)
        return FALSE;
    for (Link = Segment->UCRSegmentList.Flink; Link != &Segment->UCRSegmentList; Link = Link->Flink)
    {
        Descriptor = CONTAINING_RECORD(Link, HEAP_UCR_DESCRIPTOR, SegmentEntry);
        RunEnd = (ULONG_PTR)Descriptor->Address;
        for (;;)
        {
            if ((ULONG_PTR)Entry >= RunEnd)
                return FALSE;
            Decoded = RtlpReadHeapEntry(Heap, Entry);
            if (!RtlpEntryIntact(&Decoded) || Decoded.PreviousSize != PreviousUnits)
                return RtlpHeapIsDamaged(Heap, Entry);
            Next = Entry + Decoded.Size;
            if (Decoded.Flags & HEAP_ENTRY_LAST_ENTRY)
                break;
            if (!(Decoded.Flags & HEAP_ENTRY_BUSY))
            {
                FillBytes = ((SIZE_T)Decoded.Size << HEAP_ENTRY_SHIFT) - sizeof(HEAP_FREE_ENTRY);
                if ((Decoded.Flags & HEAP_ENTRY_FILL_PATTERN) &&
                    RtlCompareMemoryUlong((PHEAP_FREE_ENTRY)Entry + 1, FillBytes, HEAP_FREED_FILL) != FillBytes)
                {
                    DPRINT1("Heap %p: free block %p was modified\n", Heap, Entry);
                    return FALSE;
                }
                *FreeUnits += Decoded.Size;
                ++*FreeEntries;
            }
            else if (!RtlpTailIntact(Heap, Entry, &Decoded))
            {
                return FALSE;
            }
            PreviousUnits = Decoded.Size;
            Entry = Next;
        }
        if ((ULONG_PTR)Next != RunEnd || (PHEAP_UCR_DESCRIPTOR)(Entry + 1) != Descriptor)
            return FALSE;
        Entry = (PHEAP_ENTRY)(RunEnd + Descriptor->Size) + RtlpPadUnits(Heap);
        RunEnd += Descriptor->Size;
        PreviousUnits = 0;
    }
    return RunEnd == (ULONG_PTR)Segment->LastValidEntry;
}

static
BOOLEAN
RtlpValidateWholeHeap(PHEAP Heap)
{
    SIZE_T FreeUnits = 0, ListedUnits = 0;
    ULONG FreeEntries = 0, ListedEntries = 0, Units, LastUnits = 0;
    PHEAP_SEGMENT Segment;
    PHEAP_FREE_ENTRY Free;
    PHEAP_VIRTUAL_ALLOC_ENTRY Block;
    HEAP_ENTRY Decoded;
    PLIST_ENTRY Link;

    if (Heap->Signature != HEAP_SIGNATURE)
        return FALSE;
    for (Link = Heap->SegmentList.Flink; Link != &Heap->SegmentList; Link = Link->Flink)
    {
        Segment = CONTAINING_RECORD(Link, HEAP_SEGMENT, SegmentListEntry);
        if (!RtlpValidateSegment(Heap, Segment, &FreeUnits, &FreeEntries))
            return FALSE;
    }

    for (Link = Heap->FreeLists.Flink; Link != &Heap->FreeLists; Link = Link->Flink)
    {
        Free = RtlpFreeEntryOfLink(Link);
        if (!RtlpHeapSegmentFromAddress(Heap, Free) || Link->Flink->Blink != Link)
            return RtlpHeapIsDamaged(Heap, Free);
        Decoded = RtlpReadHeapEntry(Heap, &Free->Entry);
        Units = Decoded.Size;
        if ((Decoded.Flags & HEAP_ENTRY_BUSY) || Units < LastUnits || ++ListedEntries > FreeEntries)
            return FALSE;
        LastUnits = Units;
        ListedUnits += Units;
    }
    if (ListedEntries != FreeEntries || ListedUnits != FreeUnits || FreeUnits != Heap->TotalFreeSize)
        return FALSE;

    for (Link = Heap->VirtualAllocdBlocks.Flink; Link != &Heap->VirtualAllocdBlocks; Link = Link->Flink)
    {
        Block = CONTAINING_RECORD(Link, HEAP_VIRTUAL_ALLOC_ENTRY, Entry);
        if (!RtlpValidateBlock(Heap, &Block->BusyBlock + 1))
            return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
RtlpDebugChecksPass(PHEAP Heap, PVOID Ptr)
{
    if ((Heap->ForceFlags & HEAP_VALIDATE_ALL_ENABLED) && !RtlpValidateWholeHeap(Heap))
        return FALSE;
    if (Ptr && (Heap->ForceFlags & (HEAP_VALIDATE_ALL_ENABLED | HEAP_VALIDATE_PARAMETERS_ENABLED)))
        return RtlpValidateBlock(Heap, Ptr);
    return TRUE;
}

static
SIZE_T
RtlpMaximumAllocation(VOID)
{
    static SIZE_T Maximum;
    SYSTEM_BASIC_INFORMATION Information;
    NTSTATUS Status;

    if (Maximum == 0)
    {
        Status = ZwQuerySystemInformation(SystemBasicInformation, &Information, sizeof(Information), NULL);
        if (!NT_SUCCESS(Status))
            return MAXLONG_PTR - PAGE_SIZE;
        Maximum = Information.MaximumUserModeAddress - HEAP_VIRTUAL_ALIGNMENT - PAGE_SIZE;
    }
    return Maximum;
}

static
ULONG
RtlpDebugHeapFlags(VOID)
{
    ULONG GlobalFlags = RtlGetNtGlobalFlags(), Flags = 0;

    if (GlobalFlags & FLG_HEAP_ENABLE_TAIL_CHECK)
        Flags |= HEAP_TAIL_CHECKING_ENABLED;
    if (GlobalFlags & FLG_HEAP_ENABLE_FREE_CHECK)
        Flags |= HEAP_FREE_CHECKING_ENABLED;
    if (GlobalFlags & FLG_HEAP_ENABLE_TAGGING)
        Flags |= HEAP_TAGGING_ENABLED;
    if (GlobalFlags & FLG_HEAP_DISABLE_COALESCING)
        Flags |= HEAP_DISABLE_COALESCE_ON_FREE;
    if (GlobalFlags & FLG_HEAP_VALIDATE_ALL)
        Flags |= HEAP_VALIDATE_ALL_ENABLED | HEAP_TAIL_CHECKING_ENABLED | HEAP_FREE_CHECKING_ENABLED;
    if (GlobalFlags & FLG_HEAP_VALIDATE_PARAMETERS)
        Flags |= HEAP_VALIDATE_PARAMETERS_ENABLED | HEAP_TAIL_CHECKING_ENABLED | HEAP_FREE_CHECKING_ENABLED;
    return Flags;
}

static
BOOLEAN
RtlpMeasureCallerMemory(PVOID Base, PSIZE_T ReserveSize, PSIZE_T CommitSize)
{
    MEMORY_BASIC_INFORMATION Information, Behind;
    NTSTATUS Status;

    if ((ULONG_PTR)Base & (PAGE_SIZE - 1))
        return FALSE;
    Status = ZwQueryVirtualMemory(NtCurrentProcess(), Base, MemoryBasicInformation, &Information,
                                  sizeof(Information), NULL);
    if (!NT_SUCCESS(Status) || Information.BaseAddress != Base || Information.State == MEM_FREE)
        return FALSE;

    *ReserveSize = Information.RegionSize;
    if (Information.State != MEM_COMMIT)
    {
        *CommitSize = min(*CommitSize, *ReserveSize);
        return TRUE;
    }

    *CommitSize = Information.RegionSize;
    Status = ZwQueryVirtualMemory(NtCurrentProcess(), (PUCHAR)Base + Information.RegionSize, MemoryBasicInformation,
                                  &Behind, sizeof(Behind), NULL);
    if (NT_SUCCESS(Status) && Behind.State == MEM_RESERVE && Behind.AllocationBase == Information.AllocationBase)
        *ReserveSize += Behind.RegionSize;
    return TRUE;
}

static
NTSTATUS
RtlpCaptureHeapParameters(PRTL_HEAP_PARAMETERS Settings, PRTL_HEAP_PARAMETERS Parameters)
{
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(Settings, sizeof(*Settings));
    if (!Parameters)
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        if (Parameters->Length == sizeof(*Settings))
            *Settings = *Parameters;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

PVOID
NTAPI
RtlCreateHeap(
    _In_ ULONG Flags,
    _In_opt_ PVOID HeapBase,
    _In_opt_ SIZE_T ReserveSize,
    _In_opt_ SIZE_T CommitSize,
    _In_opt_ PVOID Lock,
    _In_opt_ PRTL_HEAP_PARAMETERS Parameters)
{
    RTL_HEAP_PARAMETERS Settings;
    PHEAP Heap;
    PHEAP_FREE_INDEX Index;
    PVOID Base = HeapBase, Address, PageHeap;
    BOOLEAN Executable, PageHeapWanted = RtlpPageHeapEnabled;
    ULONG HeaderBytes, LockOffset = 0, SegmentFlags = 0;
    SIZE_T UsageBytes, UsedSize, Size;
    PUSHORT UsageData = NULL;

    if (Parameters == HEAP_NO_PAGE_HEAP)
    {
        Parameters = NULL;
        PageHeapWanted = FALSE;
    }
    if (!NT_SUCCESS(RtlpCaptureHeapParameters(&Settings, Parameters)))
        return NULL;
    if ((Flags & HEAP_CREATE_SEGMENT_HEAP) && !(Flags & HEAP_GROWABLE))
        return NULL;
    if (PageHeapWanted && !HeapBase && !Settings.CommitRoutine)
    {
        PageHeap = RtlpPageHeapCreate(Flags, HeapBase, ReserveSize, CommitSize, Lock, Parameters);
        if (PageHeap)
            return PageHeap;
    }

    if ((Flags & HEAP_GROWABLE) && (Lock || Settings.SegmentReserve))
        SegmentFlags = HEAP_SEGMENT_CALLER_DEFINED;
    RtlpSetHeapParameters(&Settings);
    if (!Settings.MaximumAllocationSize)
        Settings.MaximumAllocationSize = RtlpMaximumAllocation();
    Settings.VirtualMemoryThreshold = Settings.VirtualMemoryThreshold ?
        min((Settings.VirtualMemoryThreshold >> HEAP_ENTRY_SHIFT) +
            ((Settings.VirtualMemoryThreshold & (HEAP_ENTRY_SIZE - 1)) != 0), HEAP_MAX_BLOCK_SIZE) : HEAP_MAX_BLOCK_SIZE;
    Flags = (Flags & HEAP_KEPT_FLAGS) | RtlpDebugHeapFlags();
    Executable = (Flags & HEAP_CREATE_ENABLE_EXECUTE) != 0;

    if (Settings.CommitRoutine)
    {
        if (!Base || !Settings.InitialCommit || !Settings.InitialReserve ||
            Settings.InitialCommit > Settings.InitialReserve)
            return NULL;
        CommitSize = ROUND_UP(Settings.InitialCommit, PAGE_SIZE);
        ReserveSize = ROUND_UP(Settings.InitialReserve, PAGE_SIZE);
        UsedSize = ReserveSize;
        SegmentFlags |= HEAP_SEGMENT_USER_ALLOCATED;
    }
    else
    {
        if (ReserveSize > RtlpMaximumAllocation() || CommitSize > RtlpMaximumAllocation())
            return NULL;
        CommitSize = ROUND_UP(max(CommitSize, PAGE_SIZE), HEAP_SIZE_GRANULARITY);
        if (!ReserveSize)
            ReserveSize = ROUND_UP(CommitSize, HEAP_DEFAULT_RESERVE);
        ReserveSize = ROUND_UP(ReserveSize, HEAP_SIZE_GRANULARITY);
        CommitSize = min(CommitSize, ReserveSize);
        UsedSize = ReserveSize;
        if (!Base && (Flags & HEAP_GROWABLE))
            UsedSize -= PAGE_SIZE;
        if (UsedSize > MAXULONG)
            return NULL;
        CommitSize = min(CommitSize, UsedSize);
        if (Base)
        {
            if (!RtlpMeasureCallerMemory(Base, &ReserveSize, &CommitSize))
                return NULL;
            SegmentFlags |= HEAP_SEGMENT_USER_ALLOCATED;
            UsedSize = ReserveSize;
        }
        else if (!NT_SUCCESS(RtlpGetHeapMemory(Executable, &Base, &ReserveSize, MEM_RESERVE)))
        {
            return NULL;
        }

        Address = Base;
        Size = CommitSize;
        if (!NT_SUCCESS(RtlpGetHeapMemory(Executable, &Address, &Size, MEM_COMMIT)))
        {
            if (!HeapBase)
                RtlpReleaseHeapMemory(Executable, Base);
            return NULL;
        }
    }

    HeaderBytes = ROUND_UP(sizeof(HEAP) + sizeof(HEAP_FREE_INDEX), 16);
    if (!Lock && !(Flags & HEAP_NO_SERIALIZE))
    {
        LockOffset = HeaderBytes;
        HeaderBytes = ROUND_UP(HeaderBytes + sizeof(RTL_CRITICAL_SECTION), 16);
    }
    if (CommitSize < PAGE_SIZE || UsedSize / PAGE_SIZE > MAXULONG)
    {
        if (!HeapBase)
            RtlpReleaseHeapMemory(Executable, Base);
        return NULL;
    }

    Heap = Base;
    RtlZeroMemory(Heap, HeaderBytes);
    Heap->Flags = Flags | (Lock ? HEAP_LOCK_USER_ALLOCATED : 0);
    Heap->ForceFlags = Flags & HEAP_FORCE_FLAGS;
    Heap->EncodeFlagMask = HEAP_ENCODE_ENTRIES;
    Heap->Encoding.Size = (USHORT)RtlpHeapRandom();
    Heap->Encoding.Flags = (UCHAR)RtlpHeapRandom();
    Heap->Encoding.SmallTagIndex = (UCHAR)RtlpHeapRandom();
    Heap->Encoding.PreviousSize = (USHORT)RtlpHeapRandom();
    Heap->Interceptor = RtlpHeapRandom();
    Heap->VirtualMemoryThreshold = (ULONG)Settings.VirtualMemoryThreshold;
    Heap->Signature = HEAP_SIGNATURE;
    Heap->SegmentReserve = Settings.SegmentReserve;
    Heap->SegmentCommit = Settings.SegmentCommit;
    Heap->DeCommitFreeBlockThreshold = Settings.DeCommitFreeBlockThreshold >> HEAP_ENTRY_SHIFT;
    Heap->DeCommitTotalFreeThreshold = Settings.DeCommitTotalFreeThreshold >> HEAP_ENTRY_SHIFT;
    Heap->MaximumAllocationSize = Settings.MaximumAllocationSize;
    Heap->HeaderValidateLength = sizeof(HEAP);
    Heap->CommitRoutine = Settings.CommitRoutine;
    Heap->TuningParameters.CommittThresholdShift = HEAP_COMMIT_THRESHOLD_SHIFT;
    Heap->TuningParameters.MaxPreCommittThreshold = 0x1FE000;
    Heap->AlignMask = ~(ULONG_PTR)((Flags & HEAP_CREATE_ALIGN_16) ? 15 : HEAP_ENTRY_SIZE - 1);
    Heap->AlignRound = ~Heap->AlignMask + sizeof(HEAP_ENTRY);
    if (Flags & HEAP_TAIL_CHECKING_ENABLED)
        Heap->AlignRound += HEAP_ENTRY_SIZE;
    InitializeListHead(&Heap->UCRList);
    InitializeListHead(&Heap->VirtualAllocdBlocks);
    InitializeListHead(&Heap->SegmentList);
    InitializeListHead(&Heap->FreeLists);

    Index = (PHEAP_FREE_INDEX)(Heap + 1);
    Index->Lookup.ArraySize = HEAP_FREE_LISTS;
    Index->Lookup.ListHead = &Heap->FreeLists;
    Index->Lookup.ListsInUseUlong = Index->InUse;
    Index->Lookup.ListHints = Index->Hints;
    Heap->BlocksIndex = &Index->Lookup;

    Heap->LockVariable = Lock;
    if (LockOffset)
    {
        Heap->LockVariable = (PHEAP_LOCK)((PUCHAR)Heap + LockOffset);
        if (!NT_SUCCESS(RtlInitializeHeapLock(&Heap->LockVariable)))
        {
            if (!HeapBase)
                RtlpReleaseHeapMemory(Executable, Base);
            return NULL;
        }
    }

    HeaderBytes += RtlpPadUnits(Heap) << HEAP_ENTRY_SHIFT;
    UsageBytes = RtlpLfhUsageDataSize(Heap, Heap->Flags, &Settings);
    if (UsageBytes)
        UsageData = (PUSHORT)((PUCHAR)Heap + HeaderBytes + sizeof(HEAP_ENTRY));
    RtlpInitializeSegment(Heap, &Heap->Segment, HeaderBytes, CommitSize, UsedSize, SegmentFlags,
                          UsageBytes ? (ULONG)(ROUND_UP(UsageBytes + sizeof(HEAP_ENTRY), 16) >> HEAP_ENTRY_SHIFT) : 0);
    RtlpLfhInitializeHeap(Heap, Heap->Flags, &Settings, UsageData);

    if (RtlpGetMode() == UserMode)
        RtlpAddHeapToProcessList(Heap);
    return Heap;
}

PVOID
NTAPI
RtlDestroyHeap(
    _In_ _Post_invalid_ PVOID HeapHandle)
{
    PHEAP Heap = HeapHandle;
    PHEAP_VIRTUAL_ALLOC_ENTRY Block;
    PHEAP_SEGMENT Segment;
    BOOLEAN Executable, CallerMemory;

    if (!Heap)
        return NULL;
    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapDestroy(Heap);
    if (Heap->Signature != HEAP_SIGNATURE)
    {
        if (RtlpCheckForActiveDebugger())
        {
            DbgPrint("Attempt to destroy an invalid heap at %p\n", Heap);
            DbgBreakPoint();
        }
        return Heap;
    }
    if ((Heap->ForceFlags & HEAP_VALIDATE_ALL_ENABLED) && !RtlpValidateWholeHeap(Heap))
        return Heap;
    if (RtlpGetMode() == UserMode)
    {
        if (Heap == RtlGetCurrentPeb()->ProcessHeap)
            return Heap;
        RtlpRemoveHeapFromProcessList(Heap);
    }

    Executable = RtlpHeapExecutable(Heap);
    CallerMemory = (Heap->Segment.SegmentFlags & HEAP_SEGMENT_USER_ALLOCATED) != 0;
    while (!IsListEmpty(&Heap->VirtualAllocdBlocks))
    {
        Block = CONTAINING_RECORD(Heap->VirtualAllocdBlocks.Flink, HEAP_VIRTUAL_ALLOC_ENTRY, Entry);
        RtlpFreeVirtualBlock(Heap, Block);
    }
    RtlpLfhDestroyHeap(Heap);
    if (Heap->LockVariable && !(Heap->Flags & HEAP_LOCK_USER_ALLOCATED))
        RtlDeleteHeapLock(Heap->LockVariable);
    Heap->LockVariable = NULL;
    Heap->Signature = 0;

    while (Heap->SegmentList.Blink != &Heap->Segment.SegmentListEntry)
    {
        Segment = CONTAINING_RECORD(RemoveTailList(&Heap->SegmentList), HEAP_SEGMENT, SegmentListEntry);
        RtlpReleaseHeapMemory(Executable, Segment);
    }
    if (!CallerMemory)
        RtlpReleaseHeapMemory(Executable, Heap);
    return NULL;
}

PVOID
NTAPI
RtlAllocateHeap(
    _In_ PVOID HeapHandle,
    _In_opt_ ULONG Flags,
    _In_ SIZE_T Size)
{
    PHEAP Heap = HeapHandle;
    PVOID Ptr;

    Flags |= Heap->ForceFlags;
    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapAllocate(Heap, Flags, Size);
    if (Size > RtlpMaximumAllocation())
        return RtlpFailAllocation(Flags, Size);

    if ((Flags & (HEAP_VALIDATE_ALL_ENABLED | HEAP_VALIDATE_PARAMETERS_ENABLED)) ||
        ((Flags & HEAP_SETTABLE_USER_FLAGS) && RtlpHeapIsDefault(Heap)))
        Flags |= HEAP_SETTABLE_USER_VALUE;

    Ptr = RtlpLfhAllocate(Heap, Flags, Size);
    if (Ptr)
        return Ptr;

    RtlpEnterHeap(Heap, Flags);
    Ptr = RtlpAllocateBlock(Heap, Flags, Size);
    RtlpLeaveHeap(Heap, Flags);
    if (!Ptr)
        return RtlpFailAllocation(Flags, Size);

    if (RtlpIsVirtualBlock((PHEAP_ENTRY)Ptr - 1))
        return Ptr;
    if (Flags & HEAP_ZERO_MEMORY)
        RtlZeroMemory(Ptr, Size);
    else if (Heap->ForceFlags & HEAP_FREE_CHECKING_ENABLED)
        RtlFillMemoryUlong(Ptr, Size & ~(SIZE_T)3, HEAP_ALLOCATED_FILL);
    return Ptr;
}

LOGICAL
NTAPI
RtlFreeHeap(
    _In_ PVOID HeapHandle,
    _In_opt_ ULONG Flags,
    _In_ _Post_invalid_ PVOID Ptr)
{
    PHEAP Heap = HeapHandle;
    RTLP_LFH_SLOT Slot;
    BOOLEAN Valid;

    if (!Ptr)
        return TRUE;
    Flags |= Heap->ForceFlags;
    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapFree(Heap, Flags, Ptr);
    if (Heap->FrontEndHeap && RtlpLfhLookup(Ptr, &Slot) == Heap)
        return RtlpLfhFree(Ptr, &Slot);
    if (!RtlpIsPlausibleBlock(Ptr))
        RtlpReportHeapCorruption(Heap, Ptr);

    RtlpEnterHeap(Heap, Flags);
    Valid = RtlpDebugChecksPass(Heap, Ptr);
    if (Valid)
        RtlpFreeBlock(Heap, (PHEAP_ENTRY)Ptr - 1);
    RtlpLeaveHeap(Heap, Flags);
    return Valid;
}

static
VOID
RtlpResizeBlock(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_ENTRY Entry, const HEAP_ENTRY *Decoded, ULONG Flags,
                ULONG Units, ULONG Available, SIZE_T Size)
{
    HEAP_ENTRY_EXTRA Extra = { 0 };
    PHEAP_ENTRY_EXTRA Old = RtlpGetHeapEntryExtra(Heap, Entry);
    BOOLEAN Paged = Entry->UnusedBytes == HEAP_PAGED_UNUSED_BYTES;
    UCHAR EntryFlags = RtlpEntryFlagsOfRequest(Heap, Flags);
    ULONG Rest = Available - Units;

    if (Old)
        Extra = *Old;
    if (Rest < HEAP_MIN_BLOCK_UNITS)
    {
        Units = Available;
        Rest = 0;
    }
    RtlpWriteHeapEntry(Heap, Segment, Entry, Units, EntryFlags, Decoded->PreviousSize, 0);
    RtlpSetUnusedBytes(Entry, Units, EntryFlags, Size, Paged);
    if (Flags & HEAP_SETTABLE_USER_VALUE)
        *(PHEAP_ENTRY_EXTRA)(Entry + Units - 1) = Extra;
    if (Rest)
        RtlpFreeUnits(Heap, Segment, Entry + Units, Rest, Units, FALSE);
    else
        RtlpSetPreviousUnits(Heap, Entry + Units, Units);
    RtlpFillBlockTail(Heap, Entry + 1, Size);
}

static
ULONG
RtlpKeptUserFlags(PHEAP Heap, PHEAP_ENTRY Entry)
{
    HEAP_ENTRY Decoded = RtlpReadHeapEntry(Heap, Entry);
    ULONG Flags = 0;

    if (Decoded.Flags & HEAP_ENTRY_EXTRA_PRESENT)
        Flags |= HEAP_SETTABLE_USER_VALUE;
    if (RtlpIsVirtualBlock(Entry) || RtlpHeapIsDefault(Heap))
        Flags |= (ULONG)(Decoded.Flags & HEAP_ENTRY_SETTABLE_FLAGS) << HEAP_USER_FLAGS_SHIFT;
    return Flags;
}

static
BOOLEAN
RtlpResizeVirtualBlock(PHEAP Heap, PHEAP_VIRTUAL_ALLOC_ENTRY Block, ULONG Flags, SIZE_T Size)
{
    SIZE_T Commit = RtlpVirtualCommitSize(Heap, Size), Surplus, Offset;
    PVOID Address;

    if (Commit > Block->CommitSize)
    {
        Offset = (ULONG_PTR)Block & (HEAP_VIRTUAL_ALIGNMENT - 1);
        if (!RtlpHeapIsDefault(Heap) || Commit > Block->ReserveSize - Offset - PAGE_SIZE)
            return FALSE;
        Address = (PUCHAR)Block + Block->CommitSize;
        Surplus = Commit - Block->CommitSize;
        if (!NT_SUCCESS(RtlpGetHeapMemory(RtlpHeapExecutable(Heap), &Address, &Surplus, MEM_COMMIT)))
            return FALSE;
        Heap->Counters.TotalSizeInVirtualBlocks += Surplus;
        Block->CommitSize = Commit;
    }
    Surplus = Block->CommitSize - Commit;
    if (Surplus)
    {
        Address = (PUCHAR)Block + Commit;
        if (!NT_SUCCESS(RtlpFreeHeapMemory(RtlpHeapExecutable(Heap), &Address, &Surplus, MEM_DECOMMIT)))
            return FALSE;
        Heap->Counters.TotalSizeInVirtualBlocks -= Surplus;
        Block->CommitSize = Commit;
    }
    RtlpWriteVirtualEntry(Heap, Block, Flags, Size, TRUE);
    return TRUE;
}

/* A default heap keeps a block in the size class it was allocated in */
static
BOOLEAN
RtlpDefaultBlockHolds(PHEAP_ENTRY Entry, ULONG Flags, SIZE_T OldSize, SIZE_T Size)
{
    if (RtlpIsVirtualBlock(Entry))
        return Size <= RtlpHeldSize(Flags, OldSize, HEAP_VIRTUAL_ALIGNMENT);
    if (Entry->UnusedBytes == HEAP_PAGED_UNUSED_BYTES)
        return Size <= RtlpHeldSize(Flags, OldSize, PAGE_SIZE);
    return Size >= OldSize && Size <= ROUND_UP(max(OldSize, 1), HEAP_ENTRY_SIZE);
}

static
BOOLEAN
RtlpReAllocateInPlace(PHEAP Heap, ULONG Flags, PHEAP_ENTRY Entry, SIZE_T OldSize, SIZE_T Size)
{
    HEAP_ENTRY Decoded = RtlpReadIntactEntry(Heap, Entry), Next;
    PHEAP_SEGMENT Segment;
    SIZE_T Units, OldUnits = Decoded.Size, Available = Decoded.Size;

    if (!(Decoded.Flags & HEAP_ENTRY_BUSY))
        RtlpReportHeapCorruption(Heap, Entry + 1);
    if (RtlpHeapIsDefault(Heap) && !RtlpDefaultBlockHolds(Entry, Flags, OldSize, Size))
        return FALSE;
    if (RtlpIsVirtualBlock(Entry))
        return RtlpResizeVirtualBlock(Heap, RtlpVirtualBlockOfEntry(Entry), Flags, Size);

    Segment = RtlpCheckedSegmentOfEntry(Heap, Entry);
    if (!Segment)
        RtlpReportHeapCorruption(Heap, Entry + 1);
    Units = RtlpBlockUnits(Heap, Flags, Size, Entry->UnusedBytes == HEAP_PAGED_UNUSED_BYTES, TRUE);
    if (Units > HEAP_MAX_BLOCK_SIZE)
        return FALSE;
    if (Units > OldUnits)
    {
        Next = RtlpReadIntactEntry(Heap, Entry + OldUnits);
        if ((Next.Flags & HEAP_ENTRY_BUSY) || OldUnits + Next.Size < Units)
            return FALSE;
        Available += Next.Size;
        if (Available > HEAP_MAX_BLOCK_SIZE && Available - Units < HEAP_MIN_BLOCK_UNITS)
            return FALSE;
        RtlpUnlinkFreeEntry(Heap, (PHEAP_FREE_ENTRY)(Entry + OldUnits), Next.Size);
    }
    RtlpResizeBlock(Heap, Segment, Entry, &Decoded, Flags, (ULONG)Units, (ULONG)Available, Size);
    return TRUE;
}

PVOID
NTAPI
RtlReAllocateHeap(
    _In_ PVOID HeapHandle,
    _In_opt_ ULONG Flags,
    _In_ _Post_invalid_ PVOID Ptr,
    _In_ SIZE_T Size)
{
    PHEAP Heap = HeapHandle;
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)Ptr - 1;
    PHEAP_ENTRY_EXTRA Extra, NewExtra;
    ULONG MoveFlags, KeptFlags;
    SIZE_T OldSize = 0;
    BOOLEAN InPlace = FALSE, Valid;
    PVOID NewPtr = NULL;

    if (!Ptr)
    {
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_SUCCESS);
        return NULL;
    }
    Flags |= Heap->ForceFlags;
    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapReAllocate(Heap, Flags, Ptr, Size);
    if (Size > RtlpMaximumAllocation())
    {
        MoveFlags = Flags & HEAP_GENERATE_EXCEPTIONS;
        if (MoveFlags)
        {
            _SEH2_TRY
            {
                RtlpFailAllocation(MoveFlags, Size);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                MoveFlags = 0;
            }
            _SEH2_END;
        }
        return RtlpFailAllocation(Flags, Size);
    }
    if (Heap->FrontEndHeap && RtlpLfhLookup(Ptr, NULL) == Heap)
        return RtlpLfhReAllocate(Heap, Flags, Ptr, Size);
    if (!RtlpIsPlausibleBlock(Ptr))
        RtlpReportHeapCorruption(Heap, Ptr);

    RtlpEnterHeap(Heap, Flags);
    Valid = RtlpDebugChecksPass(Heap, Ptr);
    if (Valid)
    {
        OldSize = RtlpEntryDataSize(Heap, Entry);
        KeptFlags = RtlpKeptUserFlags(Heap, Entry);
        if (KeptFlags & HEAP_SETTABLE_USER_FLAGS)
            Flags &= ~HEAP_SETTABLE_USER_FLAGS;
        Flags |= KeptFlags;
        InPlace = RtlpReAllocateInPlace(Heap, Flags, Entry, OldSize, Size);
    }
    RtlpLeaveHeap(Heap, Flags);
    if (!Valid)
        return NULL;

    if (InPlace)
    {
        if (Size > OldSize)
        {
            if (Flags & HEAP_ZERO_MEMORY)
                RtlZeroMemory((PUCHAR)Ptr + OldSize, Size - OldSize);
            else if (Heap->ForceFlags & HEAP_FREE_CHECKING_ENABLED)
                RtlFillMemoryUlong((PUCHAR)Ptr + ROUND_UP(OldSize, 4),
                                   (Size - min(ROUND_UP(OldSize, 4), Size)) & ~(SIZE_T)3, HEAP_ALLOCATED_FILL);
        }
        return Ptr;
    }

    if (!(Flags & HEAP_REALLOC_IN_PLACE_ONLY))
    {
        MoveFlags = Flags & ~(HEAP_ZERO_MEMORY | HEAP_GENERATE_EXCEPTIONS);
        NewPtr = RtlAllocateHeap(Heap, MoveFlags, Size);
    }
    if (!NewPtr)
        return RtlpFailAllocation(Flags, Size);

    RtlpEnterHeap(Heap, Flags);
    Extra = RtlpGetHeapEntryExtra(Heap, Entry);
    NewExtra = RtlpGetHeapEntryExtra(Heap, (PHEAP_ENTRY)NewPtr - 1);
    if (Extra && NewExtra)
        NewExtra->Settable = Extra->Settable;
    RtlpLeaveHeap(Heap, Flags);
    RtlCopyMemory(NewPtr, Ptr, min(OldSize, Size));
    if ((Flags & HEAP_ZERO_MEMORY) && Size > OldSize)
        RtlZeroMemory((PUCHAR)NewPtr + OldSize, Size - OldSize);
    RtlFreeHeap(Heap, Flags & HEAP_NO_SERIALIZE, Ptr);
    return NewPtr;
}

SIZE_T
NTAPI
RtlSizeHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_ PVOID Ptr)
{
    PHEAP Heap = HeapHandle;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapSize(Heap, Flags, Ptr);
    if (Heap->FrontEndHeap && RtlpLfhLookup(Ptr, NULL) == Heap)
        return RtlpLfhSize(Heap, Ptr);
    if (!RtlpIsPlausibleBlock(Ptr))
        RtlpReportHeapCorruption(Heap, Ptr);
    return RtlpEntryDataSize(Heap, (PHEAP_ENTRY)Ptr - 1);
}

BOOLEAN
NTAPI
RtlValidateHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_opt_ PVOID Ptr)
{
    PHEAP Heap = HeapHandle;
    BOOLEAN Valid;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapValidate(Heap, Flags, Ptr);
    if (Heap->Signature != HEAP_SIGNATURE)
        return FALSE;
    if (Ptr)
    {
        if (Heap->FrontEndHeap && RtlpLfhLookup(Ptr, NULL) == Heap)
            return RtlpLfhValidate(Heap, Ptr);
        if (!RtlpIsPlausibleBlock(Ptr))
            return FALSE;
    }

    Flags |= Heap->ForceFlags;
    RtlpEnterHeap(Heap, Flags);
    Valid = Ptr ? RtlpValidateBlock(Heap, Ptr) : RtlpValidateWholeHeap(Heap);
    RtlpLeaveHeap(Heap, Flags);
    return Valid;
}

BOOLEAN
NTAPI
RtlLockHeap(
    _In_ PVOID HeapHandle)
{
    PHEAP Heap = HeapHandle;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapLock(Heap);
    RtlpEnterHeap(Heap, Heap->ForceFlags);
    return TRUE;
}

BOOLEAN
NTAPI
RtlUnlockHeap(
    _In_ PVOID HeapHandle)
{
    PHEAP Heap = HeapHandle;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapUnlock(Heap);
    RtlpLeaveHeap(Heap, Heap->ForceFlags);
    return TRUE;
}

ULONG
NTAPI
RtlCompactHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags)
{
    PHEAP Heap = HeapHandle;
    SIZE_T Largest = 0;

    if (RtlpHeapIsPaged(Heap))
        return 0;
    Flags |= Heap->ForceFlags;
    RtlpEnterHeap(Heap, Flags);
    if (!IsListEmpty(&Heap->FreeLists))
        Largest = (SIZE_T)RtlpFreeUnitsOfLink(Heap, Heap->FreeLists.Blink) << HEAP_ENTRY_SHIFT;
    if (!IsListEmpty(&Heap->UCRList))
        Largest = max(Largest, CONTAINING_RECORD(Heap->UCRList.Blink, HEAP_UCR_DESCRIPTOR, ListEntry)->Size);
    RtlpLeaveHeap(Heap, Flags);
    return (ULONG)min(Largest, MAXULONG & ~(PAGE_SIZE - 1));
}

NTSTATUS
NTAPI
RtlZeroHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags)
{
    PHEAP Heap = HeapHandle;
    PHEAP_FREE_ENTRY Free;
    HEAP_ENTRY Decoded;
    PLIST_ENTRY Link;

    if (RtlpHeapIsPaged(Heap))
        return STATUS_SUCCESS;
    Flags |= Heap->ForceFlags;
    RtlpEnterHeap(Heap, Flags);
    for (Link = Heap->FreeLists.Flink; Link != &Heap->FreeLists; Link = Link->Flink)
    {
        Free = RtlpFreeEntryOfLink(Link);
        Decoded = RtlpReadIntactEntry(Heap, &Free->Entry);
        if (!(Decoded.Flags & HEAP_ENTRY_FILL_PATTERN))
            RtlZeroMemory(Free + 1, ((SIZE_T)Decoded.Size << HEAP_ENTRY_SHIFT) - sizeof(*Free));
    }
    RtlpLeaveHeap(Heap, Flags);
    return STATUS_SUCCESS;
}

PVOID
NTAPI
RtlProtectHeap(
    _In_ PVOID HeapHandle,
    _In_ BOOLEAN ReadOnly)
{
    PHEAP Heap = HeapHandle;
    PHEAP_SEGMENT Segment;
    PHEAP_UCR_DESCRIPTOR Descriptor;
    PLIST_ENTRY SegmentLink, Link;
    ULONG_PTR Start;
    ULONG Protection, OldProtection;
    PVOID Address;
    SIZE_T Size;

    if (RtlpHeapIsPaged(Heap))
        return NULL;
    if (RtlpHeapExecutable(Heap))
        Protection = ReadOnly ? PAGE_EXECUTE_READ : PAGE_EXECUTE_READWRITE;
    else
        Protection = ReadOnly ? PAGE_READONLY : PAGE_READWRITE;

    for (SegmentLink = Heap->SegmentList.Blink; SegmentLink != &Heap->SegmentList; SegmentLink = SegmentLink->Blink)
    {
        Segment = CONTAINING_RECORD(SegmentLink, HEAP_SEGMENT, SegmentListEntry);
        Start = (ULONG_PTR)Segment->BaseAddress;
        for (Link = Segment->UCRSegmentList.Flink; Link != &Segment->UCRSegmentList; Link = Link->Flink)
        {
            Descriptor = CONTAINING_RECORD(Link, HEAP_UCR_DESCRIPTOR, SegmentEntry);
            Address = (PVOID)Start;
            Size = (ULONG_PTR)Descriptor->Address - Start;
            Start = (ULONG_PTR)Descriptor->Address + Descriptor->Size;
            if (RtlpHeapExecutable(Heap))
                RtlpProtectExecutableMemory(&Address, &Size, Protection, &OldProtection);
            else
                ZwProtectVirtualMemory(NtCurrentProcess(), &Address, &Size, Protection, &OldProtection);
        }
    }
    return NULL;
}

static
BOOLEAN
RtlpCheckUserInfoBlock(PHEAP Heap, PVOID Ptr)
{
    if (Heap->FrontEndHeap && RtlpLfhLookup(Ptr, NULL) == Heap)
        return RtlpLfhValidate(Heap, Ptr);
    return RtlpIsPlausibleBlock(Ptr) && (RtlpReadHeapEntry(Heap, (PHEAP_ENTRY)Ptr - 1).Flags & HEAP_ENTRY_BUSY);
}

static
UCHAR
RtlpBlockFlags(PHEAP Heap, PHEAP_ENTRY Entry)
{
    if (Entry->SegmentOffset == HEAP_LFH_INDEX)
        return Entry->Flags;
    return RtlpReadHeapEntry(Heap, Entry).Flags;
}

BOOLEAN
NTAPI
RtlGetUserInfoHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_ PVOID BaseAddress,
    _Inout_opt_ PVOID *UserValue,
    _Out_opt_ PULONG UserFlags)
{
    PHEAP Heap = HeapHandle;
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)BaseAddress - 1;
    PHEAP_ENTRY_EXTRA Extra;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapGetUserInfo(Heap, Flags, BaseAddress, UserValue, UserFlags);
    if (!RtlpCheckUserInfoBlock(Heap, BaseAddress))
    {
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_INVALID_PARAMETER);
        return FALSE;
    }

    Flags |= Heap->ForceFlags;
    RtlpEnterHeap(Heap, Flags);
    Extra = RtlpGetHeapEntryExtra(Heap, Entry);
    if (Extra && UserValue)
        *UserValue = (PVOID)Extra->Settable;
    if (UserFlags)
        *UserFlags = (ULONG)(RtlpBlockFlags(Heap, Entry) & HEAP_ENTRY_SETTABLE_FLAGS) << HEAP_USER_FLAGS_SHIFT;
    RtlpLeaveHeap(Heap, Flags);
    return TRUE;
}

BOOLEAN
NTAPI
RtlSetUserValueHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_ PVOID BaseAddress,
    _In_ PVOID UserValue)
{
    PHEAP Heap = HeapHandle;
    PHEAP_ENTRY_EXTRA Extra;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapSetUserValue(Heap, Flags, BaseAddress, UserValue);
    if (!RtlpCheckUserInfoBlock(Heap, BaseAddress))
    {
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_INVALID_PARAMETER);
        return FALSE;
    }

    Flags |= Heap->ForceFlags;
    RtlpEnterHeap(Heap, Flags);
    Extra = RtlpGetHeapEntryExtra(Heap, (PHEAP_ENTRY)BaseAddress - 1);
    if (Extra)
        Extra->Settable = (ULONG_PTR)UserValue;
    RtlpLeaveHeap(Heap, Flags);
    return Extra != NULL;
}

BOOLEAN
NTAPI
RtlSetUserFlagsHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_ PVOID BaseAddress,
    _In_ ULONG UserFlagsReset,
    _In_ ULONG UserFlagsSet)
{
    PHEAP Heap = HeapHandle;
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)BaseAddress - 1;
    HEAP_ENTRY Decoded;
    UCHAR Reset, Set;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapSetUserFlags(Heap, Flags, BaseAddress, UserFlagsReset, UserFlagsSet);
    if (!RtlpCheckUserInfoBlock(Heap, BaseAddress))
    {
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_INVALID_PARAMETER);
        return FALSE;
    }

    if (((UserFlagsReset | UserFlagsSet) & ~HEAP_SETTABLE_USER_FLAGS) ||
        (RtlpHeapIsDefault(Heap) && !(RtlpBlockFlags(Heap, Entry) & HEAP_ENTRY_EXTRA_PRESENT)))
    {
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_INVALID_PARAMETER);
        return FALSE;
    }

    Reset = (UCHAR)(UserFlagsReset >> HEAP_USER_FLAGS_SHIFT);
    Set = (UCHAR)(UserFlagsSet >> HEAP_USER_FLAGS_SHIFT);
    Flags |= Heap->ForceFlags;
    RtlpEnterHeap(Heap, Flags);
    if (Entry->SegmentOffset == HEAP_LFH_INDEX)
    {
        Entry->Flags = (Entry->Flags & ~Reset) | Set;
    }
    else
    {
        Decoded = RtlpReadIntactEntry(Heap, Entry);
        Decoded.Flags = (Decoded.Flags & ~Reset) | Set;
        Entry->Flags = Decoded.Flags ^ Heap->Encoding.Flags;
        Entry->SmallTagIndex = RtlpHeapEntryChecksum(&Decoded) ^ Heap->Encoding.SmallTagIndex;
    }
    RtlpLeaveHeap(Heap, Flags);
    return TRUE;
}

/* The heap keeps the last reserved page of every growable segment unused */
static
BOOLEAN
RtlpSegmentHasGuard(PHEAP_SEGMENT Segment)
{
    PHEAP Heap = Segment->Heap;

    if (Segment != &Heap->Segment)
        return TRUE;
    return (Heap->Flags & HEAP_GROWABLE) && !(Segment->SegmentFlags & HEAP_SEGMENT_USER_ALLOCATED);
}

VOID
RtlpFinishWalkEntry(PRTL_HEAP_WALK_ENTRY WalkEntry, SIZE_T Overhead)
{
    WalkEntry->OverheadBytes = (UCHAR)Overhead;
    if (WalkEntry->Flags)
        WalkEntry->Block.TagIndex = 0;
    WalkEntry->Block.Reserved[0] = (ULONG)Overhead;
    WalkEntry->Block.Reserved[1] = 0;
}

static
VOID
RtlpWalkToSegment(PHEAP_SEGMENT Segment, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PHEAP Heap = Segment->Heap;
    PHEAP_ENTRY First = Segment->FirstEntry;
    ULONG Overhead = sizeof(HEAP_ENTRY);

    if (!(RtlpReadHeapEntry(Heap, First).Flags & HEAP_ENTRY_BUSY))
        Overhead = sizeof(HEAP_FREE_ENTRY);
    WalkEntry->DataAddress = Segment->BaseAddress;
    WalkEntry->DataSize = (ULONG_PTR)First - (ULONG_PTR)Segment->BaseAddress;
    WalkEntry->OverheadBytes = 0;
    WalkEntry->SegmentIndex = 0;
    WalkEntry->Flags = RTL_HEAP_ENTRY_REGION;
    WalkEntry->Segment.CommittedSize = (Segment->NumberOfPages - Segment->NumberOfUnCommittedPages) * PAGE_SIZE;
    WalkEntry->Segment.UnCommittedSize = Segment->NumberOfUnCommittedPages * PAGE_SIZE;
    if (RtlpSegmentHasGuard(Segment))
        WalkEntry->Segment.UnCommittedSize += PAGE_SIZE;
    WalkEntry->Segment.FirstEntry = (PUCHAR)First + Overhead;
    WalkEntry->Segment.LastEntry = Segment->LastValidEntry;
}

static
USHORT
RtlpWalkFlags(UCHAR EntryFlags)
{
    USHORT Flags = RTL_HEAP_ENTRY_BUSY | (EntryFlags & HEAP_ENTRY_SETTABLE_FLAGS);

    if (EntryFlags & HEAP_ENTRY_EXTRA_PRESENT)
        Flags |= RTL_HEAP_ENTRY_BLOCK;
    return Flags;
}

static
VOID
RtlpWalkToBusyBlock(PHEAP Heap, PHEAP_ENTRY Entry, SIZE_T Overhead, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PHEAP_ENTRY_EXTRA Extra = RtlpGetHeapEntryExtra(Heap, Entry);

    WalkEntry->DataAddress = Entry + 1;
    WalkEntry->DataSize = RtlpEntryDataSize(Heap, Entry);
    WalkEntry->SegmentIndex = Entry->SegmentOffset;
    WalkEntry->Flags = RtlpWalkFlags(RtlpReadHeapEntry(Heap, Entry).Flags);
    if (Extra)
        WalkEntry->Block.Settable = Extra->Settable;
    RtlpFinishWalkEntry(WalkEntry, Overhead);
}

static
NTSTATUS
RtlpWalkToVirtualBlock(PHEAP Heap, PLIST_ENTRY Link, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PHEAP_VIRTUAL_ALLOC_ENTRY Block;

    if (Link == &Heap->VirtualAllocdBlocks)
        return RtlpLfhWalkRegion(Heap, WalkEntry) ? STATUS_SUCCESS : STATUS_NO_MORE_ENTRIES;
    Block = CONTAINING_RECORD(Link, HEAP_VIRTUAL_ALLOC_ENTRY, Entry);
    RtlpWalkToBusyBlock(Heap, &Block->BusyBlock,
                        Block->CommitSize - RtlpEntryDataSize(Heap, &Block->BusyBlock), WalkEntry);
    WalkEntry->SegmentIndex = HEAP_WALK_VIRTUAL_SEGMENT;
    if (!RtlpHeapIsDefault(Heap))
        WalkEntry->Flags |= RTL_HEAP_ENTRY_COMMITTED;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpWalkPastSegment(PHEAP Heap, PHEAP_SEGMENT Segment, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PLIST_ENTRY Link = Segment->SegmentListEntry.Flink;

    if (Link == &Heap->SegmentList)
        return RtlpWalkToVirtualBlock(Heap, Heap->VirtualAllocdBlocks.Flink, WalkEntry);
    RtlpWalkToSegment(CONTAINING_RECORD(Link, HEAP_SEGMENT, SegmentListEntry), WalkEntry);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpWalkToEntry(PHEAP Heap, PHEAP_SEGMENT Segment, PHEAP_ENTRY Entry, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PHEAP_UCR_DESCRIPTOR Descriptor;
    HEAP_ENTRY Decoded;

    for (;;)
    {
        if (Entry < Segment->FirstEntry || Entry >= Segment->LastValidEntry)
            return STATUS_INVALID_PARAMETER;
        Decoded = RtlpReadHeapEntry(Heap, Entry);
        if (!RtlpEntryIntact(&Decoded))
            return STATUS_INVALID_PARAMETER;
        if (!(Decoded.Flags & HEAP_ENTRY_BUSY) || !RtlpIsInternalBlock(Heap, Entry))
            break;
        Entry += Decoded.Size;
    }

    if (Decoded.Flags & HEAP_ENTRY_LAST_ENTRY)
    {
        Descriptor = (PHEAP_UCR_DESCRIPTOR)(Entry + 1);
        if (!Descriptor->Size)
            return RtlpWalkPastSegment(Heap, Segment, WalkEntry);
        WalkEntry->DataAddress = Descriptor->Address;
        WalkEntry->DataSize = Descriptor->Size;
        WalkEntry->SegmentIndex = 0;
        WalkEntry->Flags = RTL_HEAP_ENTRY_UNCOMMITTED;
        RtlpFinishWalkEntry(WalkEntry, 0);
        return STATUS_SUCCESS;
    }

    WalkEntry->SegmentIndex = Entry->SegmentOffset;
    if (Decoded.Flags & HEAP_ENTRY_BUSY)
    {
        if (!RtlpLfhWalkUserBlock(Heap, Entry, WalkEntry))
            RtlpWalkToBusyBlock(Heap, Entry, ((SIZE_T)Decoded.Size << HEAP_ENTRY_SHIFT) - RtlpEntryDataSize(Heap, Entry),
                                WalkEntry);
        return STATUS_SUCCESS;
    }
    WalkEntry->DataAddress = (PHEAP_FREE_ENTRY)Entry + 1;
    WalkEntry->DataSize = ((SIZE_T)Decoded.Size << HEAP_ENTRY_SHIFT) - sizeof(HEAP_FREE_ENTRY);
    WalkEntry->Flags = 0;
    RtlpFinishWalkEntry(WalkEntry, sizeof(HEAP_FREE_ENTRY));
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlWalkHeap(
    _In_ PVOID HeapHandle,
    _Inout_ PVOID HeapEntry)
{
    PHEAP Heap = HeapHandle;
    PRTL_HEAP_WALK_ENTRY WalkEntry = HeapEntry;
    PHEAP_VIRTUAL_ALLOC_ENTRY Block;
    PHEAP_SEGMENT Segment;
    PHEAP_ENTRY Entry;
    HEAP_ENTRY Decoded;
    PLIST_ENTRY Link;
    NTSTATUS Status;

    if (RtlpHeapIsPaged(Heap))
        return RtlpPageHeapWalk(Heap, WalkEntry);
    if (Heap->Signature != HEAP_SIGNATURE)
        return STATUS_INVALID_PARAMETER;
    if (!WalkEntry->DataAddress)
    {
        RtlpWalkToSegment(&Heap->Segment, WalkEntry);
        return STATUS_SUCCESS;
    }
    if (RtlpLfhIsRegion(Heap, WalkEntry->DataAddress))
        return STATUS_NO_MORE_ENTRIES;

    Segment = RtlpHeapSegmentFromAddress(Heap, WalkEntry->DataAddress);
    if (!Segment)
    {
        for (Link = Heap->VirtualAllocdBlocks.Flink; Link != &Heap->VirtualAllocdBlocks; Link = Link->Flink)
        {
            Block = CONTAINING_RECORD(Link, HEAP_VIRTUAL_ALLOC_ENTRY, Entry);
            if (&Block->BusyBlock + 1 == WalkEntry->DataAddress)
                return RtlpWalkToVirtualBlock(Heap, Link->Flink, WalkEntry);
        }
        return STATUS_INVALID_PARAMETER;
    }
    if (WalkEntry->Flags & RTL_HEAP_ENTRY_REGION)
        return RtlpWalkToEntry(Heap, Segment, Segment->FirstEntry, WalkEntry);
    if (WalkEntry->Flags & RTL_HEAP_ENTRY_UNCOMMITTED)
    {
        Entry = (PHEAP_ENTRY)((PUCHAR)WalkEntry->DataAddress + WalkEntry->DataSize);
        if (Entry >= Segment->LastValidEntry)
            return RtlpWalkPastSegment(Heap, Segment, WalkEntry);
        return RtlpWalkToEntry(Heap, Segment, Entry + RtlpPadUnits(Heap), WalkEntry);
    }

    Status = RtlpLfhWalkNext(Heap, WalkEntry, &Entry);
    if (Status == STATUS_SUCCESS)
        return Status;
    if (Status != STATUS_MORE_ENTRIES)
    {
        if (WalkEntry->Flags & RTL_HEAP_ENTRY_BUSY)
            Entry = (PHEAP_ENTRY)WalkEntry->DataAddress - 1;
        else
            Entry = &((PHEAP_FREE_ENTRY)WalkEntry->DataAddress - 1)->Entry;
        if (Entry < Segment->FirstEntry)
            return STATUS_INVALID_PARAMETER;
        Decoded = RtlpReadHeapEntry(Heap, Entry);
        if (!RtlpEntryIntact(&Decoded))
            return STATUS_INVALID_PARAMETER;
        Entry += Decoded.Size;
    }
    return RtlpWalkToEntry(Heap, Segment, Entry, WalkEntry);
}

/* TODO: heap tags are not recorded, so no tag is ever handed out */
ULONG
NTAPI
RtlCreateTagHeap(
    _In_ HANDLE HeapHandle,
    _In_ ULONG Flags,
    _In_opt_ PWSTR TagName,
    _In_ PWSTR TagSubName)
{
    UNREFERENCED_PARAMETER(HeapHandle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(TagName);
    UNREFERENCED_PARAMETER(TagSubName);
    return 0;
}

PWSTR
NTAPI
RtlQueryTagHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_ USHORT TagIndex,
    _In_ BOOLEAN ResetCounters,
    _Out_opt_ PRTL_HEAP_TAG_INFO HeapTagInfo)
{
    UNREFERENCED_PARAMETER(HeapHandle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(TagIndex);
    UNREFERENCED_PARAMETER(ResetCounters);
    UNREFERENCED_PARAMETER(HeapTagInfo);
    return NULL;
}

ULONG
NTAPI
RtlMultipleAllocateHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_ SIZE_T Size,
    _In_ ULONG Count,
    _Out_cap_(Count) _Deref_post_bytecap_(Size) PVOID *Array)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        Array[Index] = RtlAllocateHeap(HeapHandle, Flags, Size);
        if (!Array[Index])
            break;
    }
    return Index;
}

ULONG
NTAPI
RtlMultipleFreeHeap(
    _In_ PVOID HeapHandle,
    _In_ ULONG Flags,
    _In_ ULONG Count,
    _In_count_(Count) PVOID *Array)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        if (!Array[Index])
            continue;
        if (!RtlFreeHeap(HeapHandle, Flags, Array[Index]))
            break;
    }
    return Index;
}

NTSTATUS
NTAPI
RtlSetHeapInformation(
    _In_opt_ PVOID HeapHandle,
    _In_ HEAP_INFORMATION_CLASS HeapInformationClass,
    _In_reads_bytes_opt_(HeapInformationLength) PVOID HeapInformation,
    _In_opt_ SIZE_T HeapInformationLength)
{
    PHEAP Heap = HeapHandle;
    PHEAP_OPTIMIZE_RESOURCES_INFORMATION Optimize = HeapInformation;

    switch ((ULONG)HeapInformationClass)
    {
        case HeapCompatibilityInformation:
            if (HeapInformationLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            if (RtlpHeapIsPaged(Heap))
                return STATUS_UNSUCCESSFUL;
            return RtlpLfhSetCompatibility(Heap, *(PULONG)HeapInformation);

        case 3:
            if (HeapInformationLength != sizeof(*Optimize) ||
                Optimize->Version != HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION)
                return STATUS_INVALID_PARAMETER;
            return STATUS_SUCCESS;

        case 4:
            return STATUS_NOT_SUPPORTED;

        case 5:
        case 6:
        case 7:
            return STATUS_INVALID_PARAMETER;

        default:
            return STATUS_SUCCESS;
    }
}

NTSTATUS
NTAPI
RtlQueryHeapInformation(
    _In_ PVOID HeapHandle,
    _In_ HEAP_INFORMATION_CLASS HeapInformationClass,
    _Out_writes_bytes_to_opt_(HeapInformationLength, *ReturnLength) PVOID HeapInformation,
    _In_opt_ SIZE_T HeapInformationLength,
    _Out_opt_ PSIZE_T ReturnLength)
{
    PHEAP Heap = HeapHandle;
    BOOLEAN Default = FALSE;
    ULONG Value = 0;

    if (HeapInformationClass != HeapEnableTerminationOnCorruption)
    {
        _SEH2_TRY
        {
            if (!RtlpHeapIsPaged(Heap))
            {
                Default = RtlpHeapIsDefault(Heap);
                Value = Default ? HEAP_LFH_FRONT_END : Heap->FrontEndHeapType;
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    switch ((ULONG)HeapInformationClass)
    {
        case HeapCompatibilityInformation:
            break;

        case HeapEnableTerminationOnCorruption:
            Value = TRUE;
            break;

        case 7:
            if (!Default)
                return STATUS_INVALID_PARAMETER;
            if (ReturnLength)
                *ReturnLength = sizeof(ULONG64);
            if (HeapInformationLength != sizeof(ULONG64))
                return STATUS_INVALID_PARAMETER;
            *(PULONG64)HeapInformation = 0;
            return STATUS_SUCCESS;

        default:
            /* TODO: HeapExtendedInformation */
            return STATUS_INVALID_PARAMETER;
    }

    if (ReturnLength)
        *ReturnLength = sizeof(ULONG);
    if (HeapInformationLength < sizeof(ULONG))
        return STATUS_BUFFER_TOO_SMALL;
    *(PULONG)HeapInformation = Value;
    return STATUS_SUCCESS;
}
