/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Low fragmentation front end of the RTL heap
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <rtl.h>
#include <heap.h>

#define NDEBUG
#include <debug.h>

#define RTLP_LFH_SIGNATURE 0x4846434C
#define RTLP_LFH_BLOCK_SIGNATURE 0x4B42434C
#define RTLP_LFH_RESERVE 0x1A000
#define RTLP_LFH_USER_BLOCK_BYTES 0x1000
#define RTLP_LFH_MIN_SLOTS 16
#define RTLP_LFH_USAGE_ALLOC 0x21
#define RTLP_LFH_USAGE_MASK 0x1F
#define RTLP_LFH_USAGE_LIMIT 0x10
#define RTLP_LFH_USAGE_MAX 0xFFDE
#define RTLP_LFH_AFFINITY_SLOTS 16
#define RTLP_LFH_AFFINITY_CONTENTION 64
#define RTLP_LFH_MAX_SLOTS 256
#define RTLP_LFH_FREE_MASK 0xFFFF
#define RTLP_LFH_CURSOR_SHIFT 16
#define RTLP_LFH_PROBES 4

typedef struct _RTLP_LFH_USER_BLOCK
{
    ULONG Signature;
    USHORT Bucket;
    USHORT SlotSize;
    ULONG SlotCount;
    PHEAP Heap;
    LIST_ENTRY Link;
    volatile LONG SlotState;
    volatile LONG BusyBitmap[RTLP_LFH_MAX_SLOTS / 32];
    PUCHAR FirstSlot;
    struct _RTLP_LFH_USER_BLOCK *NextPartial;
    volatile LONG Listed;
} RTLP_LFH_USER_BLOCK, *PRTLP_LFH_USER_BLOCK;

C_ASSERT(RTLP_LFH_USER_BLOCK_BYTES / ROUND_UP(1 + HEAP_LFH_OVERHEAD, HEAP_ENTRY_SIZE) <= RTLP_LFH_MAX_SLOTS);
C_ASSERT(RTLP_LFH_MIN_SLOTS <= RTLP_LFH_MAX_SLOTS);
C_ASSERT(RTLP_LFH_MAX_SLOTS <= RTLP_LFH_FREE_MASK);
C_ASSERT(RTLP_LFH_MAX_SLOTS % 32 == 0);

typedef union _RTLP_LFH_ENTRY_HEADER
{
    LONGLONG Word;
    UCHAR Bytes[8];
} RTLP_LFH_ENTRY_HEADER;

#define RTLP_LFH_HEADER_FLAGS (FIELD_OFFSET(HEAP_ENTRY, Flags) - FIELD_OFFSET(HEAP_ENTRY, Size))
#define RTLP_LFH_HEADER_UNUSED (FIELD_OFFSET(HEAP_ENTRY, UnusedBytes) - FIELD_OFFSET(HEAP_ENTRY, Size))
C_ASSERT(FIELD_OFFSET(HEAP_ENTRY, Size) % sizeof(LONGLONG) == 0);
C_ASSERT(RTLP_LFH_HEADER_UNUSED < sizeof(LONGLONG));

typedef struct _RTLP_LFH_BUCKET
{
    LIST_ENTRY UserBlocks;
    ULONG BlockCount;
    volatile LONG Contention;
    PRTLP_LFH_USER_BLOCK volatile Active;
    PRTLP_LFH_USER_BLOCK volatile PartialList;
    PRTLP_LFH_USER_BLOCK Spare;
    PRTLP_LFH_USER_BLOCK volatile *volatile Affinity;
} RTLP_LFH_BUCKET, *PRTLP_LFH_BUCKET;

C_ASSERT((RTLP_LFH_AFFINITY_SLOTS & (RTLP_LFH_AFFINITY_SLOTS - 1)) == 0);
C_ASSERT(RTLP_LFH_AFFINITY_SLOTS <= MAXUSHORT);

static volatile LONG RtlpLfhNextAffinitySlot;

typedef struct _RTLP_LFH_HEAP
{
    ULONG Signature;
    PHEAP Heap;
    SIZE_T ReservedSize;
    SIZE_T CommittedSize;
    RTLP_LFH_BUCKET Buckets[HEAP_LFH_BUCKETS];
} RTLP_LFH_HEAP, *PRTLP_LFH_HEAP;

C_ASSERT(sizeof(RTLP_LFH_HEAP) <= RTLP_LFH_RESERVE);
C_ASSERT(HEAP_LFH_MAX_BLOCK + HEAP_ENTRY_SIZE <= 0xFFFF);
C_ASSERT(HEAP_LFH_USAGE_SHIFT >= HEAP_ENTRY_SHIFT);
C_ASSERT((((HEAP_LFH_BUCKETS - 1) << HEAP_ENTRY_SHIFT) >> HEAP_LFH_USAGE_SHIFT) < HEAP_LFH_USAGE_SLOTS);
C_ASSERT(HEAP_LFH_USAGE_SLOTS <= MAXUSHORT);

static
SIZE_T
RtlpLfhSlotSize(SIZE_T Size)
{
    if (!Size)
        Size = 1;
    return ROUND_UP(Size + HEAP_LFH_OVERHEAD, HEAP_ENTRY_SIZE);
}

static
ULONG
RtlpLfhBucketOfSize(SIZE_T Size)
{
    if (Size > HEAP_LFH_MAX_BLOCK - HEAP_LFH_OVERHEAD)
        return 0;
    return (ULONG)(RtlpLfhSlotSize(Size) >> HEAP_ENTRY_SHIFT);
}

static
SIZE_T
RtlpLfhExtraSize(ULONG Flags)
{
    return (Flags & HEAP_SETTABLE_USER_VALUE) ? sizeof(HEAP_ENTRY_EXTRA) : 0;
}

static
ULONG
RtlpLfhBucketOfRequest(SIZE_T Size, ULONG Flags)
{
    if (Size > HEAP_LFH_MAX_BLOCK)
        return 0;
    return RtlpLfhBucketOfSize(Size + RtlpLfhExtraSize(Flags));
}

ULONG RtlpDisableHeapLookaside = 0;

static
BOOLEAN
RtlpLfhFlagsEligible(PHEAP Heap, ULONG Flags)
{
    if (!Heap->FrontEndHeapUsageData || RtlpDisableHeapLookaside)
        return FALSE;
    if (Flags & (HEAP_NO_SERIALIZE | (HEAP_EXTRA_FLAGS_MASK & ~HEAP_SETTABLE_USER_VALUE)))
        return FALSE;
    if (Heap->PseudoTagEntries)
        return FALSE;
    return TRUE;
}

static
BOOLEAN
RtlpLfhBucketEnabled(PHEAP Heap, ULONG Bucket)
{
    ASSERT(Bucket < HEAP_LFH_BUCKETS);
    return (Heap->FrontEndHeapStatusBitmap[Bucket >> 3] & (1 << (Bucket & 7))) != 0;
}

static
PUSHORT
RtlpLfhUsageOfBucket(PHEAP Heap, ULONG Bucket)
{
    ULONG Index = (Bucket << HEAP_ENTRY_SHIFT) >> HEAP_LFH_USAGE_SHIFT;

    ASSERT(Heap->FrontEndHeapUsageData != NULL);
    ASSERT(Bucket != 0 && Bucket < HEAP_LFH_BUCKETS);
    ASSERT(Index < Heap->FrontEndHeapMaximumIndex);
    return &Heap->FrontEndHeapUsageData[Index];
}

static
SIZE_T
RtlpLfhUsableSize(PRTLP_LFH_USER_BLOCK Block)
{
    return Block->SlotSize - HEAP_LFH_OVERHEAD;
}

static
PHEAP_ENTRY
RtlpLfhSlotEntry(PRTLP_LFH_USER_BLOCK Block, ULONG Index)
{
    return (PHEAP_ENTRY)(Block->FirstSlot + (SIZE_T)Index * Block->SlotSize);
}

static
PHEAP_ENTRY_EXTRA
RtlpLfhSlotExtra(PRTLP_LFH_USER_BLOCK Block, PHEAP_ENTRY Entry)
{
    ASSERT(Block->SlotSize >= sizeof(HEAP_ENTRY) + sizeof(HEAP_ENTRY_EXTRA));
    ASSERT(((PUCHAR)Entry - Block->FirstSlot) % Block->SlotSize == 0);
    return (PHEAP_ENTRY_EXTRA)((PUCHAR)Entry + Block->SlotSize - sizeof(HEAP_ENTRY_EXTRA));
}

static
VOID
RtlpLfhSetSlotOffset(PRTLP_LFH_USER_BLOCK Block, PHEAP_ENTRY Entry)
{
    ULONG Offset = (ULONG)(((PUCHAR)Entry - (PUCHAR)Block) >> HEAP_ENTRY_SHIFT);

    Entry->Size = (USHORT)Offset;
    Entry->PreviousSize = (USHORT)(Offset >> 16);
    Entry->SegmentOffset = HEAP_LFH_INDEX;
}

static
BOOLEAN
RtlpLfhSlotOffsetIsValid(PRTLP_LFH_USER_BLOCK Block, PHEAP_ENTRY Entry)
{
    ULONG Offset = (ULONG)(((PUCHAR)Entry - (PUCHAR)Block) >> HEAP_ENTRY_SHIFT);

    return Entry->SegmentOffset == HEAP_LFH_INDEX &&
           Entry->Size == (USHORT)Offset &&
           Entry->PreviousSize == (USHORT)(Offset >> 16);
}

static
ULONG
RtlpLfhFreeCount(LONG State)
{
    return (ULONG)State & RTLP_LFH_FREE_MASK;
}

static
BOOLEAN
RtlpLfhHasFreeSlot(PRTLP_LFH_USER_BLOCK Block)
{
    return RtlpLfhFreeCount(ReadAcquire(&Block->SlotState)) != 0;
}

static
ULONG
RtlpLfhSpreadCursor(ULONG Cursor, ULONG SlotCount)
{
    ULONG Mixed = Cursor * 0x9E3779B1;

    Mixed ^= Mixed >> 15;
    Mixed *= 0x85EBCA6B;
    Mixed ^= Mixed >> 13;
    return (ULONG)(((ULONGLONG)Mixed * SlotCount) >> 32);
}

static
BOOLEAN
RtlpLfhReserveSlot(PRTLP_LFH_USER_BLOCK Block, PULONG Cursor, PULONG Free, PULONG Collisions)
{
    LONG Old, New, Observed;

    Old = ReadNoFence(&Block->SlotState);
    for (;;)
    {
        if (!RtlpLfhFreeCount(Old))
            return FALSE;
        *Cursor = (((ULONG)Old >> RTLP_LFH_CURSOR_SHIFT) + 1) & RTLP_LFH_FREE_MASK;
        New = (LONG)((*Cursor << RTLP_LFH_CURSOR_SHIFT) | (RtlpLfhFreeCount(Old) - 1));
        Observed = InterlockedCompareExchange(&Block->SlotState, New, Old);
        if (Observed == Old)
            break;
        Old = Observed;
        (*Collisions)++;
    }

    *Free = RtlpLfhFreeCount(Old);
    ASSERT(*Free <= Block->SlotCount);
    return TRUE;
}

static
ULONG
RtlpLfhClaimSlot(PRTLP_LFH_USER_BLOCK Block, ULONG Cursor, ULONG Free, PULONG Collisions)
{
    ULONG Words = Block->SlotCount / 32 + ((Block->SlotCount % 32) != 0);
    ULONG Probes = (Free * 2 >= Block->SlotCount) ? RTLP_LFH_PROBES : 1;
    ULONG Probe, Start = 0, Word, Mask, Clear, Bit = 0;

    ASSERT(Words <= RTLP_LFH_MAX_SLOTS / 32);
    ASSERT(Free != 0);
    for (Probe = 0; Probe < Probes; ++Probe)
    {
        Start = RtlpLfhSpreadCursor(Cursor * RTLP_LFH_PROBES + Probe, Block->SlotCount);
        ASSERT(Start < Block->SlotCount);
        if ((ULONG)ReadNoFence(&Block->BusyBitmap[Start / 32]) & (1UL << (Start % 32)))
            continue;
        if (!InterlockedBitTestAndSet(&Block->BusyBitmap[Start / 32], (LONG)(Start % 32)))
            return Start;
        (*Collisions)++;
    }

    Word = Start / 32;
    Mask = MAXULONG << (Start % 32);
    for (;;)
    {
        Clear = ~(ULONG)ReadNoFence(&Block->BusyBitmap[Word]) & Mask;
        if (Clear)
        {
            BitScanForward(&Bit, Clear);
            if (!InterlockedBitTestAndSet(&Block->BusyBitmap[Word], (LONG)Bit))
                break;
            (*Collisions)++;
            continue;
        }
        Mask = MAXULONG;
        Word = (Word + 1 < Words) ? Word + 1 : 0;
    }

    ASSERT(Word * 32 + Bit < Block->SlotCount);
    return Word * 32 + Bit;
}

static
BOOLEAN
RtlpLfhReleaseEntry(PHEAP_ENTRY Entry)
{
    LONGLONG volatile *Word = (LONGLONG volatile *)&Entry->Size;
    RTLP_LFH_ENTRY_HEADER Old, New;

    Old.Word = ReadNoFence64(Word);
    if (!(Old.Bytes[RTLP_LFH_HEADER_FLAGS] & HEAP_ENTRY_BUSY))
        return FALSE;
    New = Old;
    New.Bytes[RTLP_LFH_HEADER_FLAGS] = 0;
    New.Bytes[RTLP_LFH_HEADER_UNUSED] = 0;
    /* FIXME: two threads freeing the same block at once both pass this check; only a double free from one thread is rejected */
    WriteNoFence64(Word, New.Word);
    return TRUE;
}

static
PRTLP_LFH_USER_BLOCK
RtlpLfhBlockFromEntryIndex(PHEAP Heap, PHEAP_ENTRY Entry, PVOID Low, PVOID High, PULONG Index)
{
    PRTLP_LFH_USER_BLOCK Block;
    ULONG_PTR Offset;
    SIZE_T Distance;
    ULONG Slot;

    if (Entry->SegmentOffset != HEAP_LFH_INDEX)
        return NULL;

    Offset = ((ULONG_PTR)Entry->PreviousSize << 16) | Entry->Size;
    Offset <<= HEAP_ENTRY_SHIFT;
    if (Offset > (ULONG_PTR)Entry || Offset < sizeof(RTLP_LFH_USER_BLOCK))
        return NULL;

    Block = (PRTLP_LFH_USER_BLOCK)((PUCHAR)Entry - Offset);
    if (Low && ((PVOID)Block < Low || (PVOID)(Block + 1) > High))
        return NULL;
    if (Block->Signature != RTLP_LFH_BLOCK_SIGNATURE)
        return NULL;
    if (Heap ? (Block->Heap != Heap) :
        (!Block->Heap || Block->Heap->Signature != HEAP_SIGNATURE || !Block->Heap->FrontEndHeap))
        return NULL;
    if ((PUCHAR)Entry < Block->FirstSlot)
        return NULL;

    Distance = (PUCHAR)Entry - Block->FirstSlot;
    if (Distance > MAXULONG)
        return NULL;
    Slot = (ULONG)Distance / Block->SlotSize;
    if (Slot * Block->SlotSize != (ULONG)Distance || Slot >= Block->SlotCount)
        return NULL;

    if (Index)
        *Index = Slot;
    return Block;
}

static
PRTLP_LFH_USER_BLOCK
RtlpLfhBlockFromEntry(PHEAP Heap, PHEAP_ENTRY Entry, PVOID Low, PVOID High)
{
    return RtlpLfhBlockFromEntryIndex(Heap, Entry, Low, High, NULL);
}

static
PRTLP_LFH_HEAP
RtlpLfhCreate(PHEAP Heap)
{
    PRTLP_LFH_HEAP Lfh;
    PVOID Base = NULL;
    SIZE_T Reserve = RTLP_LFH_RESERVE;
    SIZE_T Commit;
    PVOID CommitBase;
    NTSTATUS Status;
    ULONG Index;

    if (Heap->RequestedFrontEndHeapType == HEAP_LFH_FRONT_END)
        return Heap->FrontEndHeap;
    Heap->RequestedFrontEndHeapType = HEAP_LFH_FRONT_END;

    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Reserve, MEM_RESERVE, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return NULL;

    CommitBase = Base;
    Commit = ROUND_UP(sizeof(RTLP_LFH_HEAP), PAGE_SIZE);
    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &CommitBase, 0, &Commit, MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
    {
        Reserve = 0;
        ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &Reserve, MEM_RELEASE);
        return NULL;
    }

    Lfh = Base;
    Lfh->Heap = Heap;
    Lfh->ReservedSize = Reserve;
    Lfh->CommittedSize = Commit;

    for (Index = 0; Index < HEAP_LFH_BUCKETS; ++Index)
        InitializeListHead(&Lfh->Buckets[Index].UserBlocks);

    Lfh->Signature = RTLP_LFH_SIGNATURE;
    InterlockedExchangePointer(&Heap->FrontEndHeap, Lfh);
    return Lfh;
}

SIZE_T
RtlpLfhUsageDataSize(PHEAP Heap, ULONG Flags, PRTL_HEAP_PARAMETERS Parameters)
{
    UNREFERENCED_PARAMETER(Heap);

    if (RtlpGetMode() != UserMode)
        return 0;
    if (Flags & (HEAP_NO_SERIALIZE | HEAP_TAIL_CHECKING_ENABLED | HEAP_FREE_CHECKING_ENABLED))
        return 0;
    if (!(Flags & HEAP_GROWABLE))
        return 0;
    if ((Flags & HEAP_CREATE_ALIGN_16) && sizeof(HEAP_ENTRY) < 16)
        return 0;
    if (RtlpHeapIsSpecial(Flags))
        return 0;
    if (Parameters->CommitRoutine)
        return 0;
    return HEAP_LFH_USAGE_SLOTS * sizeof(USHORT);
}

VOID
RtlpLfhInitializeHeap(PHEAP Heap, ULONG Flags, PRTL_HEAP_PARAMETERS Parameters, PVOID UsageData)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Parameters);

    Heap->FrontEndHeap = NULL;
    Heap->FrontHeapLockCount = 0;
    Heap->FrontEndHeapType = 0;
    Heap->RequestedFrontEndHeapType = 0;
    ASSERT(!UsageData || (ULONG_PTR)UsageData + HEAP_LFH_USAGE_SLOTS * sizeof(USHORT) <= (ULONG_PTR)Heap + PAGE_SIZE);
    Heap->FrontEndHeapUsageData = UsageData;
    Heap->FrontEndHeapMaximumIndex = UsageData ? HEAP_LFH_USAGE_SLOTS : 0;
    RtlZeroMemory(Heap->FrontEndHeapStatusBitmap, sizeof(Heap->FrontEndHeapStatusBitmap));
    if (UsageData)
        RtlZeroMemory(UsageData, HEAP_LFH_USAGE_SLOTS * sizeof(USHORT));
}

VOID
RtlpLfhDestroyHeap(PHEAP Heap)
{
    PRTLP_LFH_HEAP Lfh = Heap->FrontEndHeap;
    PVOID Base;
    SIZE_T Size = 0;

    if (!Lfh)
        return;

    Heap->FrontEndHeap = NULL;
    Heap->FrontEndHeapType = 0;
    Base = Lfh;
    ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
}

NTSTATUS
RtlpLfhSetCompatibility(PHEAP Heap, ULONG Value)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Heap->FrontEndHeapType == HEAP_LFH_FRONT_END)
        return (Value == HEAP_LFH_FRONT_END) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;

    if (Value != HEAP_LFH_FRONT_END)
        return STATUS_UNSUCCESSFUL;

    if (!Heap->FrontEndHeapUsageData)
        return STATUS_INVALID_PARAMETER;

    Heap->FrontEndHeapType = HEAP_LFH_FRONT_END;
    return Status;
}

VOID
RtlpLfhNoteBackendAllocate(PHEAP Heap, ULONG Flags, SIZE_T Size)
{
    ULONG Bucket;
    PUSHORT UsageData;
    USHORT Usage;

    if (!RtlpLfhFlagsEligible(Heap, Flags))
        return;

    Bucket = RtlpLfhBucketOfRequest(Size, Flags);
    if (!Bucket || RtlpLfhBucketEnabled(Heap, Bucket))
        return;

    UsageData = RtlpLfhUsageOfBucket(Heap, Bucket);
    Usage = *UsageData;
    if (Usage <= RTLP_LFH_USAGE_MAX)
        *UsageData = Usage + RTLP_LFH_USAGE_ALLOC;
}

VOID
RtlpLfhNoteBackendFree(PHEAP Heap, PHEAP_ENTRY HeapEntry)
{
    SIZE_T Size;
    ULONG Bucket;
    PUSHORT UsageData;
    USHORT Usage;

    if (!Heap->FrontEndHeapUsageData)
        return;
    if (HeapEntry->Flags & HEAP_ENTRY_VIRTUAL_ALLOC)
        return;

    /* The block's own size class is charged: a tiny request lives in a larger minimum block */
    Size = (SIZE_T)HeapEntry->Size << HEAP_ENTRY_SHIFT;
    ASSERT(Size >= sizeof(HEAP_FREE_ENTRY));
    Bucket = RtlpLfhBucketOfSize(Size - HEAP_LFH_OVERHEAD);
    ASSERT(!Bucket || Bucket == HeapEntry->Size);
    if (!Bucket || RtlpLfhBucketEnabled(Heap, Bucket))
        return;

    UsageData = RtlpLfhUsageOfBucket(Heap, Bucket);
    Usage = *UsageData;
    if (Usage)
        *UsageData = Usage - 1;
}

static
PRTLP_LFH_USER_BLOCK
RtlpLfhCreateUserBlock(PHEAP Heap, ULONG Bucket, SIZE_T SlotSize)
{
    PRTLP_LFH_USER_BLOCK Block;
    SIZE_T Header, Bytes, Count;
    ULONG Index, Busy;
    PHEAP_ENTRY Entry;

    Header = ROUND_UP(sizeof(RTLP_LFH_USER_BLOCK), HEAP_ENTRY_SIZE);
    Count = (RTLP_LFH_USER_BLOCK_BYTES - Header) / SlotSize;
    if (Count < RTLP_LFH_MIN_SLOTS)
        Count = RTLP_LFH_MIN_SLOTS;
    ASSERT(Count <= RTLP_LFH_MAX_SLOTS);
    Bytes = Header + Count * SlotSize + HEAP_ENTRY_SIZE;

    /* The refill holds the heap lock; HEAP_NO_SERIALIZE keeps the block itself out of the front end. */
    Block = RtlAllocateHeap(Heap, HEAP_NO_SERIALIZE, Bytes);
    if (!Block)
        return NULL;

    Block->Bucket = (USHORT)Bucket;
    Block->SlotSize = (USHORT)SlotSize;
    Block->SlotCount = (ULONG)Count;
    Block->Heap = Heap;
    Block->FirstSlot = (PUCHAR)Block + Header;
    Block->SlotState = (LONG)(((((ULONG)((ULONG_PTR)Block >> HEAP_ENTRY_SHIFT)) & RTLP_LFH_FREE_MASK) << RTLP_LFH_CURSOR_SHIFT) |
                              (ULONG)Count);
    for (Index = 0; Index < RTLP_LFH_MAX_SLOTS / 32; ++Index)
    {
        if ((Index + 1) * 32 <= Count)
            Busy = 0;
        else if (Index * 32 >= Count)
            Busy = MAXULONG;
        else
            Busy = MAXULONG << (Count % 32);
        Block->BusyBitmap[Index] = (LONG)Busy;
    }
    Block->NextPartial = NULL;
    Block->Listed = 0;

    for (Index = 0; Index < Count; ++Index)
    {
        Entry = RtlpLfhSlotEntry(Block, Index);
        RtlZeroMemory(Entry, sizeof(HEAP_ENTRY));
        RtlpLfhSetSlotOffset(Block, Entry);
    }

    /* The reserved boundary entry makes final-slot overflows corrupt validatable metadata. */
    Entry = RtlpLfhSlotEntry(Block, Count);
    RtlZeroMemory(Entry, sizeof(HEAP_ENTRY));
    RtlpLfhSetSlotOffset(Block, Entry);

    Block->Signature = RTLP_LFH_BLOCK_SIGNATURE;
    return Block;
}

static
PVOID
RtlpLfhPopSlot(PRTLP_LFH_USER_BLOCK Block, SIZE_T Size, ULONG Flags, PULONG Collisions)
{
    PHEAP_ENTRY Entry;
    ULONG Cursor, Free;

    if (!RtlpLfhReserveSlot(Block, &Cursor, &Free, Collisions))
        return NULL;

    Entry = RtlpLfhSlotEntry(Block, RtlpLfhClaimSlot(Block, Cursor, Free, Collisions));
    if (!RtlpLfhSlotOffsetIsValid(Block, Entry))
    {
        RtlpReportHeapCorruption(Block->Heap, Entry);
        return NULL;
    }
    ASSERT(RtlpLfhUsableSize(Block) >= Size + RtlpLfhExtraSize(Flags));
    ASSERT(RtlpLfhUsableSize(Block) - Size <= MAXUCHAR);
    if (Flags & HEAP_SETTABLE_USER_VALUE)
        RtlZeroMemory(RtlpLfhSlotExtra(Block, Entry), sizeof(HEAP_ENTRY_EXTRA));
    Entry->Flags = HEAP_ENTRY_BUSY | (UCHAR)((Flags & HEAP_SETTABLE_USER_FLAGS) >> 4) |
                   ((Flags & HEAP_SETTABLE_USER_VALUE) ? HEAP_ENTRY_EXTRA_PRESENT : 0);
    Entry->SmallTagIndex = 0;
    Entry->UnusedBytes = (UCHAR)(RtlpLfhUsableSize(Block) - Size);
    return Entry + 1;
}

static
VOID
RtlpLfhListPartial(PRTLP_LFH_BUCKET BucketData, PRTLP_LFH_USER_BLOCK Block)
{
    PRTLP_LFH_USER_BLOCK Head;

    if (InterlockedCompareExchange(&Block->Listed, 1, 0))
        return;
    do
    {
        Head = ReadPointerAcquire((PVOID const volatile *)&BucketData->PartialList);
        Block->NextPartial = Head;
    } while (InterlockedCompareExchangePointer((PVOID volatile *)&BucketData->PartialList, Block, Head) != Head);
}

static
PRTLP_LFH_USER_BLOCK
RtlpLfhTakePartial(PRTLP_LFH_BUCKET BucketData)
{
    PRTLP_LFH_USER_BLOCK Block;

    for (;;)
    {
        Block = BucketData->Spare;
        if (!Block)
            Block = InterlockedExchangePointer((PVOID volatile *)&BucketData->PartialList, NULL);
        if (!Block)
            return NULL;
        BucketData->Spare = Block->NextPartial;
        InterlockedExchange(&Block->Listed, 0);
        if (RtlpLfhHasFreeSlot(Block))
            return Block;
    }
}

static
PRTLP_LFH_USER_BLOCK volatile *
RtlpLfhActiveSlot(PRTLP_LFH_BUCKET BucketData)
{
    PRTLP_LFH_USER_BLOCK volatile *Affinity;
    PTEB Teb;
    ULONG Slot;

    Affinity = ReadPointerAcquire((PVOID const volatile *)&BucketData->Affinity);
    if (!Affinity)
        return &BucketData->Active;

    Teb = NtCurrentTeb();
    Slot = Teb->HeapData;
    if (Slot == 0 || Slot > RTLP_LFH_AFFINITY_SLOTS)
    {
        Slot = ((ULONG)InterlockedIncrement(&RtlpLfhNextAffinitySlot) & (RTLP_LFH_AFFINITY_SLOTS - 1)) + 1;
        Teb->HeapData = Slot;
    }

    ASSERT(Slot >= 1 && Slot <= RTLP_LFH_AFFINITY_SLOTS);
    return &Affinity[Slot - 1];
}

static
VOID
RtlpLfhEnableAffinity(PHEAP Heap, PRTLP_LFH_BUCKET BucketData)
{
    PRTLP_LFH_USER_BLOCK volatile *Affinity;

    RtlEnterHeapLock(Heap->LockVariable, TRUE);
    if (!BucketData->Affinity)
    {
        Affinity = RtlAllocateHeap(Heap, HEAP_NO_SERIALIZE | HEAP_ZERO_MEMORY,
                                   RTLP_LFH_AFFINITY_SLOTS * sizeof(PRTLP_LFH_USER_BLOCK));
        if (Affinity)
        {
            Affinity[0] = BucketData->Active;
            InterlockedExchangePointer((PVOID volatile *)&BucketData->Affinity, (PVOID)Affinity);
        }
    }
    RtlLeaveHeapLock(Heap->LockVariable);
}

static
BOOLEAN
RtlpLfhRefill(PHEAP Heap, PRTLP_LFH_BUCKET BucketData, ULONG Bucket, SIZE_T SlotSize,
              PRTLP_LFH_USER_BLOCK Empty, PRTLP_LFH_USER_BLOCK volatile *Slot)
{
    PRTLP_LFH_USER_BLOCK Block;

    RtlEnterHeapLock(Heap->LockVariable, TRUE);
    if (Slot == &BucketData->Active && BucketData->Affinity)
    {
        RtlLeaveHeapLock(Heap->LockVariable);
        return TRUE;
    }
    Block = *Slot;
    if (Block == Empty)
    {
        Block = RtlpLfhTakePartial(BucketData);

        if (!Block)
        {
            Block = RtlpLfhCreateUserBlock(Heap, Bucket, SlotSize);
            if (Block)
            {
                InsertHeadList(&BucketData->UserBlocks, &Block->Link);
                ++BucketData->BlockCount;
            }
        }

        if (Block)
            InterlockedExchangePointer((PVOID volatile *)Slot, Block);
    }
    RtlLeaveHeapLock(Heap->LockVariable);
    return Block != NULL;
}

PVOID
RtlpLfhAllocate(PHEAP Heap, ULONG Flags, SIZE_T Size)
{
    PRTLP_LFH_HEAP Lfh;
    PRTLP_LFH_BUCKET BucketData;
    PRTLP_LFH_USER_BLOCK Block;
    PRTLP_LFH_USER_BLOCK volatile *Slot;
    ULONG Collisions = 0;
    ULONG Bucket;
    SIZE_T SlotSize;
    PVOID Ptr;

    if (!RtlpLfhFlagsEligible(Heap, Flags))
        return NULL;

    Bucket = RtlpLfhBucketOfRequest(Size, Flags);
    if (!Bucket)
        return NULL;

    if (!RtlpLfhBucketEnabled(Heap, Bucket))
    {
        if ((*RtlpLfhUsageOfBucket(Heap, Bucket) & RTLP_LFH_USAGE_MASK) <= RTLP_LFH_USAGE_LIMIT)
            return NULL;

        RtlEnterHeapLock(Heap->LockVariable, TRUE);
        if (Heap->FrontEndHeap || RtlpLfhCreate(Heap))
        {
            Heap->FrontEndHeapStatusBitmap[Bucket >> 3] |= (UCHAR)(1 << (Bucket & 7));
            Heap->FrontEndHeapType = HEAP_LFH_FRONT_END;
        }
        RtlLeaveHeapLock(Heap->LockVariable);
    }

    Lfh = Heap->FrontEndHeap;
    if (!Lfh)
        return NULL;

    SlotSize = RtlpLfhSlotSize(Size + RtlpLfhExtraSize(Flags));
    ASSERT(SlotSize == ((SIZE_T)Bucket << HEAP_ENTRY_SHIFT));
    BucketData = &Lfh->Buckets[Bucket];
    Slot = RtlpLfhActiveSlot(BucketData);

    for (;;)
    {
        Block = ReadPointerAcquire((PVOID const volatile *)Slot);
        if (Block && (Ptr = RtlpLfhPopSlot(Block, Size, Flags, &Collisions)))
            break;
        if (!RtlpLfhRefill(Heap, BucketData, Bucket, SlotSize, Block, Slot))
            return NULL;
        Slot = RtlpLfhActiveSlot(BucketData);
    }

    if (Collisions != 0 && !BucketData->Affinity &&
        InterlockedAdd(&BucketData->Contention, (LONG)Collisions) >= RTLP_LFH_AFFINITY_CONTENTION)
    {
        RtlpLfhEnableAffinity(Heap, BucketData);
    }

    if (Flags & HEAP_ZERO_MEMORY)
        RtlZeroMemory(Ptr, Size);

    return Ptr;
}

PHEAP
RtlpLfhLookup(PVOID Ptr, PRTLP_LFH_SLOT Slot)
{
    PRTLP_LFH_USER_BLOCK Block;
    ULONG Index;

    if (!Ptr || ((ULONG_PTR)Ptr & (HEAP_ENTRY_SIZE - 1)))
        return NULL;
    if (((PHEAP_ENTRY)Ptr - 1)->SegmentOffset != HEAP_LFH_INDEX)
        return NULL;
    Block = RtlpLfhBlockFromEntryIndex(NULL, (PHEAP_ENTRY)Ptr - 1, NULL, NULL, &Index);
    if (!Block)
        return NULL;
    if (Slot)
    {
        Slot->Block = Block;
        Slot->Index = Index;
    }
    return Block->Heap;
}

PHEAP
RtlpLfhOwner(PVOID Ptr)
{
    return RtlpLfhLookup(Ptr, NULL);
}

PHEAP_ENTRY_EXTRA
RtlpLfhExtraOfEntry(PHEAP_ENTRY Entry)
{
    RTLP_LFH_SLOT Slot;

    ASSERT(Entry->Flags & HEAP_ENTRY_EXTRA_PRESENT);
    if (!RtlpLfhLookup(Entry + 1, &Slot))
        return NULL;
    return RtlpLfhSlotExtra(Slot.Block, Entry);
}

BOOLEAN
RtlpLfhFree(PVOID Ptr, PRTLP_LFH_SLOT Slot)
{
    PRTLP_LFH_USER_BLOCK Block = Slot->Block;
    PRTLP_LFH_HEAP Lfh = Block->Heap->FrontEndHeap;
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)Ptr - 1;
    ULONG Index = Slot->Index;
    ULONG Free;

    ASSERT(Index < Block->SlotCount);
    if (!RtlpLfhSlotOffsetIsValid(Block, Entry))
    {
        RtlpReportHeapCorruption(Block->Heap, Entry);
        return FALSE;
    }
    if (!RtlpLfhSlotOffsetIsValid(Block, RtlpLfhSlotEntry(Block, Index + 1)))
    {
        RtlpReportHeapCorruption(Block->Heap, RtlpLfhSlotEntry(Block, Index + 1));
        return FALSE;
    }
    if (!RtlpLfhReleaseEntry(Entry) ||
        !InterlockedBitTestAndReset(&Block->BusyBitmap[Index / 32], (LONG)(Index % 32)))
    {
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_INVALID_PARAMETER);
        return FALSE;
    }

    Free = RtlpLfhFreeCount(InterlockedIncrement(&Block->SlotState));
    ASSERT(Free != 0);
    ASSERT(Free <= Block->SlotCount);

    /* FIXME: emptied user blocks are kept until the heap is destroyed; releasing them needs safe reclamation */
    if (Free == 1)
        RtlpLfhListPartial(&Lfh->Buckets[Block->Bucket], Block);

    return TRUE;
}

SIZE_T
RtlpLfhSize(PHEAP Heap, PVOID Ptr)
{
    PRTLP_LFH_USER_BLOCK Block;
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)Ptr - 1;
    SIZE_T Size = (SIZE_T)-1;

    Block = RtlpLfhBlockFromEntry(Heap, Entry, NULL, NULL);
    if (Block && (Entry->Flags & HEAP_ENTRY_BUSY))
        Size = RtlpLfhUsableSize(Block) - Entry->UnusedBytes;

    if (Size == (SIZE_T)-1)
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_INVALID_PARAMETER);
    return Size;
}

BOOLEAN
RtlpLfhValidate(PHEAP Heap, PVOID Ptr)
{
    PRTLP_LFH_USER_BLOCK Block;
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)Ptr - 1;
    BOOLEAN Valid;

    Block = RtlpLfhBlockFromEntry(Heap, Entry, NULL, NULL);
    Valid = Block && (Entry->Flags & HEAP_ENTRY_BUSY) &&
            Entry->UnusedBytes <= RtlpLfhUsableSize(Block);
    return Valid;
}

PVOID
RtlpLfhReAllocate(PHEAP Heap, ULONG Flags, PVOID Ptr, SIZE_T Size)
{
    EXCEPTION_RECORD ExceptionRecord;
    PHEAP_ENTRY Entry = (PHEAP_ENTRY)Ptr - 1, NewEntry;
    RTLP_LFH_SLOT Slot;
    SIZE_T OldSize;
    PVOID NewPtr;

    OldSize = RtlpLfhSize(Heap, Ptr);
    if (OldSize == (SIZE_T)-1)
        return NULL;

    if (Flags & HEAP_REALLOC_IN_PLACE_ONLY)
    {
        if (Size == OldSize)
            return Ptr;

        if (Flags & HEAP_GENERATE_EXCEPTIONS)
        {
            ExceptionRecord.ExceptionCode = STATUS_NO_MEMORY;
            ExceptionRecord.ExceptionRecord = NULL;
            ExceptionRecord.NumberParameters = 1;
            ExceptionRecord.ExceptionFlags = 0;
            ExceptionRecord.ExceptionInformation[0] = Size;
            RtlRaiseException(&ExceptionRecord);
        }
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_NO_MEMORY);
        return NULL;
    }

    if (Entry->Flags & HEAP_ENTRY_EXTRA_PRESENT)
    {
        Flags &= ~HEAP_SETTABLE_USER_FLAGS;
        Flags |= HEAP_SETTABLE_USER_VALUE | ((Entry->Flags & HEAP_ENTRY_SETTABLE_FLAGS) << 4);
    }

    NewPtr = RtlAllocateHeap(Heap, Flags & ~(HEAP_ZERO_MEMORY | HEAP_REALLOC_IN_PLACE_ONLY), Size);
    if (!NewPtr)
        return NULL;

    NewEntry = (PHEAP_ENTRY)NewPtr - 1;
    if ((Entry->Flags & HEAP_ENTRY_EXTRA_PRESENT) && (NewEntry->Flags & HEAP_ENTRY_EXTRA_PRESENT))
        RtlpGetExtraStuffPointer(NewEntry)->Settable = RtlpGetExtraStuffPointer(Entry)->Settable;

    RtlCopyMemory(NewPtr, Ptr, min(OldSize, Size));
    if ((Flags & HEAP_ZERO_MEMORY) && Size > OldSize)
        RtlZeroMemory((PUCHAR)NewPtr + OldSize, Size - OldSize);

    if (RtlpLfhLookup(Ptr, &Slot) == Heap)
        RtlpLfhFree(Ptr, &Slot);
    return NewPtr;
}

static
VOID
RtlpLfhFillWalkEntry(PRTLP_LFH_USER_BLOCK Block, ULONG Index, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PHEAP_ENTRY Entry = RtlpLfhSlotEntry(Block, Index);

    WalkEntry->DataAddress = Entry + 1;
    if (Entry->Flags & HEAP_ENTRY_BUSY)
    {
        WalkEntry->DataSize = RtlpLfhUsableSize(Block) - Entry->UnusedBytes;
        WalkEntry->OverheadBytes = (UCHAR)(Block->SlotSize - WalkEntry->DataSize);
        WalkEntry->Flags = RTL_HEAP_ENTRY_LFH | RTL_HEAP_ENTRY_BUSY;
    }
    else
    {
        WalkEntry->DataSize = Block->SlotSize - 2 * sizeof(PVOID);
        WalkEntry->OverheadBytes = 2 * sizeof(PVOID);
        WalkEntry->Flags = RTL_HEAP_ENTRY_LFH;
    }
}

BOOLEAN
RtlpLfhWalkUserBlock(PHEAP Heap, PHEAP_ENTRY Entry, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PRTLP_LFH_HEAP Lfh = Heap->FrontEndHeap;
    PRTLP_LFH_USER_BLOCK Block = (PRTLP_LFH_USER_BLOCK)(Entry + 1);
    BOOLEAN Found = FALSE;

    if (!Lfh || !(Entry->Flags & HEAP_ENTRY_BUSY) || (Entry->Flags & HEAP_ENTRY_EXTRA_PRESENT))
        return FALSE;
    if (((SIZE_T)Entry->Size << HEAP_ENTRY_SHIFT) <= sizeof(HEAP_ENTRY) + sizeof(RTLP_LFH_USER_BLOCK))
        return FALSE;

    if (Block->Signature == RTLP_LFH_BLOCK_SIGNATURE && Block->Heap == Heap && Block->SlotCount)
    {
        RtlpLfhFillWalkEntry(Block, 0, WalkEntry);
        Found = TRUE;
    }
    return Found;
}

NTSTATUS
RtlpLfhWalkNext(PHEAP Heap, PRTL_HEAP_WALK_ENTRY WalkEntry, PHEAP_ENTRY *Next)
{
    PRTLP_LFH_HEAP Lfh = Heap->FrontEndHeap;
    PRTLP_LFH_USER_BLOCK Block;
    PHEAP_ENTRY Entry, BlockEntry;
    PHEAP_SEGMENT Segment;
    ULONG Index;
    NTSTATUS Status = STATUS_NOT_FOUND;

    if (!Lfh || !WalkEntry->DataAddress || WalkEntry->SegmentIndex >= HEAP_SEGMENTS)
        return STATUS_NOT_FOUND;

    Segment = RtlpHeapSegmentFromAddress(Heap, WalkEntry->DataAddress);
    if (!Segment)
        return STATUS_NOT_FOUND;

    Entry = (PHEAP_ENTRY)WalkEntry->DataAddress - 1;
    if (Entry < Segment->FirstEntry || Entry >= Segment->LastValidEntry ||
        ((ULONG_PTR)Entry & (sizeof(HEAP_ENTRY) - 1)))
        return STATUS_NOT_FOUND;

    Block = RtlpLfhBlockFromEntry(Heap, Entry, Segment->FirstEntry, Segment->LastValidEntry);
    if (Block)
    {
        Index = (ULONG)(((PUCHAR)Entry - Block->FirstSlot) / Block->SlotSize) + 1;
        if (Index < Block->SlotCount)
        {
            RtlpLfhFillWalkEntry(Block, Index, WalkEntry);
            Status = STATUS_SUCCESS;
        }
        else
        {
            BlockEntry = (PHEAP_ENTRY)Block - 1;
            *Next = BlockEntry + BlockEntry->Size;
            Status = STATUS_MORE_ENTRIES;
        }
    }
    return Status;
}

BOOLEAN
RtlpLfhIsRegion(PHEAP Heap, PVOID Address)
{
    return Address && Address == Heap->FrontEndHeap;
}

BOOLEAN
RtlpLfhWalkRegion(PHEAP Heap, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PRTLP_LFH_HEAP Lfh = Heap->FrontEndHeap;

    if (!Lfh)
        return FALSE;

    WalkEntry->DataAddress = Lfh;
    WalkEntry->DataSize = sizeof(RTLP_LFH_HEAP);
    WalkEntry->OverheadBytes = 0;
    WalkEntry->SegmentIndex = 0;
    WalkEntry->Flags = RTL_HEAP_ENTRY_LFH | RTL_HEAP_ENTRY_REGION;
    WalkEntry->Segment.CommittedSize = (ULONG)Lfh->CommittedSize;
    WalkEntry->Segment.UnCommittedSize = (ULONG)(Lfh->ReservedSize - Lfh->CommittedSize);
    WalkEntry->Segment.FirstEntry = Lfh;
    WalkEntry->Segment.LastEntry = (PUCHAR)Lfh + Lfh->ReservedSize;
    return TRUE;
}
