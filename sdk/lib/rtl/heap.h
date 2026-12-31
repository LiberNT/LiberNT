/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS System Libraries
 * FILE:            lib/rtl/heap.h
 * PURPOSE:         Run-Time Libary Heap Manager header
 * PROGRAMMER:      Aleksey Bragin
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#pragma once

#ifdef _WIN64
#define HEAP_ENTRY_SHIFT 4
#else
#define HEAP_ENTRY_SHIFT 3
#endif
#define HEAP_ENTRY_SIZE (1 << HEAP_ENTRY_SHIFT)

#define HEAP_SIGNATURE 0xEEFFEEFF
#define HEAP_SEGMENT_SIGNATURE 0xFFEEFFEE
#define HEAP_ENCODE_ENTRIES 0x00100000

#define HEAP_ENTRY_BUSY 0x01
#define HEAP_ENTRY_EXTRA_PRESENT 0x02
#define HEAP_ENTRY_FILL_PATTERN 0x04
#define HEAP_ENTRY_VIRTUAL_ALLOC 0x08
#define HEAP_ENTRY_LAST_ENTRY 0x10
#define HEAP_ENTRY_SETTABLE_FLAG1 0x20
#define HEAP_ENTRY_SETTABLE_FLAG2 0x40
#define HEAP_ENTRY_SETTABLE_FLAG3 0x80
#define HEAP_ENTRY_SETTABLE_FLAGS (HEAP_ENTRY_SETTABLE_FLAG1 | HEAP_ENTRY_SETTABLE_FLAG2 | HEAP_ENTRY_SETTABLE_FLAG3)
#define HEAP_USER_FLAGS_SHIFT 4
C_ASSERT((HEAP_SETTABLE_USER_FLAGS >> HEAP_USER_FLAGS_SHIFT) == HEAP_ENTRY_SETTABLE_FLAGS);

#define HEAP_SEGMENT_USER_ALLOCATED 0x01
#define HEAP_SEGMENT_CALLER_DEFINED 0x02

#define HEAP_VIRTUAL_UNUSED_BYTES 4

#define HEAP_MAX_BLOCK_SIZE (0x10000 - (PAGE_SIZE >> HEAP_ENTRY_SHIFT))

#define HEAP_FREE_LISTS 0x80

/* A segment reserves at most this much unless one block needs more: SegmentOffset counts 64 KB steps */
#define HEAP_MAX_SEGMENT_RESERVE 0xFD0000
#define HEAP_SEGMENTS 0xFF

#define HEAP_ALLOCATED_FILL 0xBAADF00D
#define HEAP_FREED_FILL 0xFEEEFEEE
#define HEAP_TAIL_FILL 0xAB

/* The user data of a block reaches into the first bytes of the next entry */
#define HEAP_BLOCK_OVERHEAD 8

#define HEAP_EXTRA_FLAGS_MASK (HEAP_CREATE_ALIGN_16 | HEAP_SETTABLE_USER_VALUE | HEAP_SETTABLE_USER_FLAGS | \
                               HEAP_TAIL_CHECKING_ENABLED | HEAP_FREE_CHECKING_ENABLED | \
                               HEAP_FLAG_PAGE_ALLOCS | HEAP_VALIDATE_ALL_ENABLED | HEAP_VALIDATE_PARAMETERS_ENABLED)

/* Passed as the parameters of a heap that page heap itself creates */
#define HEAP_NO_PAGE_HEAP ((PRTL_HEAP_PARAMETERS)(LONG_PTR)-1)

#define HEAP_LFH_INDEX 0xFF
#define HEAP_LFH_FRONT_END 2
#define HEAP_LFH_OVERHEAD HEAP_BLOCK_OVERHEAD
#define HEAP_LFH_MAX_BLOCK 0x4000
#define HEAP_LFH_BUCKETS ((HEAP_LFH_MAX_BLOCK >> HEAP_ENTRY_SHIFT) + 1)
/* Usage counters cover 16-byte size classes so that they fit the heap header page where entries are 8 bytes */
#define HEAP_LFH_USAGE_SHIFT 4
#define HEAP_LFH_USAGE_SLOTS ((HEAP_LFH_MAX_BLOCK >> HEAP_LFH_USAGE_SHIFT) + 1)

typedef struct _HEAP_ENTRY
{
#ifdef _WIN64
    PVOID PreviousBlockPrivateData;
#endif
    USHORT Size;
    UCHAR Flags;
    UCHAR SmallTagIndex;
    USHORT PreviousSize;
    UCHAR SegmentOffset;
    UCHAR UnusedBytes;
} HEAP_ENTRY, *PHEAP_ENTRY;

typedef struct _HEAP_FREE_ENTRY
{
    HEAP_ENTRY Entry;
    LIST_ENTRY FreeList;
} HEAP_FREE_ENTRY, *PHEAP_FREE_ENTRY;

typedef struct _HEAP_ENTRY_EXTRA
{
    USHORT AllocatorBackTraceIndex;
    USHORT TagIndex;
    ULONG_PTR Settable;
} HEAP_ENTRY_EXTRA, *PHEAP_ENTRY_EXTRA;

typedef struct _HEAP_VIRTUAL_ALLOC_ENTRY
{
    LIST_ENTRY Entry;
    HEAP_ENTRY_EXTRA ExtraStuff;
    SIZE_T CommitSize;
    SIZE_T ReserveSize;
    HEAP_ENTRY BusyBlock;
} HEAP_VIRTUAL_ALLOC_ENTRY, *PHEAP_VIRTUAL_ALLOC_ENTRY;

typedef struct _HEAP_UCR_DESCRIPTOR
{
    LIST_ENTRY ListEntry;
    LIST_ENTRY SegmentEntry;
    PVOID Address;
    SIZE_T Size;
} HEAP_UCR_DESCRIPTOR, *PHEAP_UCR_DESCRIPTOR;

typedef struct _HEAP_LIST_LOOKUP
{
    struct _HEAP_LIST_LOOKUP *ExtendedLookup;
    ULONG ArraySize;
    ULONG ExtraItem;
    ULONG ItemCount;
    ULONG OutOfRangeItems;
    ULONG BaseIndex;
    PLIST_ENTRY ListHead;
    PULONG ListsInUseUlong;
    PLIST_ENTRY *ListHints;
} HEAP_LIST_LOOKUP, *PHEAP_LIST_LOOKUP;

typedef struct _HEAP_PSEUDO_TAG_ENTRY
{
    ULONG Allocs;
    ULONG Frees;
    SIZE_T Size;
} HEAP_PSEUDO_TAG_ENTRY, *PHEAP_PSEUDO_TAG_ENTRY;

typedef struct _HEAP_COUNTERS
{
    SIZE_T TotalMemoryReserved;
    SIZE_T TotalMemoryCommitted;
    SIZE_T TotalMemoryLargeUCR;
    SIZE_T TotalSizeInVirtualBlocks;
    ULONG TotalSegments;
    ULONG TotalUCRs;
    ULONG CommittOps;
    ULONG DeCommitOps;
    ULONG LockAcquires;
    ULONG LockCollisions;
    ULONG CommitRate;
    ULONG DecommittRate;
    ULONG CommitFailures;
    ULONG InBlockCommitFailures;
    ULONG PollIntervalCounter;
    ULONG DecommitsSinceLastCheck;
    ULONG HeapPollInterval;
    ULONG AllocAndFreeOps;
    ULONG AllocationIndicesActive;
    ULONG InBlockDeccommits;
    SIZE_T InBlockDeccomitSize;
    SIZE_T HighWatermarkSize;
    SIZE_T LastPolledSize;
} HEAP_COUNTERS, *PHEAP_COUNTERS;

typedef struct _HEAP_TUNING_PARAMETERS
{
    ULONG CommittThresholdShift;
    SIZE_T MaxPreCommittThreshold;
} HEAP_TUNING_PARAMETERS, *PHEAP_TUNING_PARAMETERS;

struct _HEAP;

#define HEAP_SEGMENT_FIELDS \
    HEAP_ENTRY Entry; \
    ULONG SegmentSignature; \
    ULONG SegmentFlags; \
    LIST_ENTRY SegmentListEntry; \
    struct _HEAP *Heap; \
    PVOID BaseAddress; \
    ULONG NumberOfPages; \
    PHEAP_ENTRY FirstEntry; \
    PHEAP_ENTRY LastValidEntry; \
    ULONG NumberOfUnCommittedPages; \
    ULONG NumberOfUnCommittedRanges; \
    USHORT SegmentAllocatorBackTraceIndex; \
    USHORT Reserved; \
    LIST_ENTRY UCRSegmentList

typedef struct _HEAP_SEGMENT
{
    HEAP_SEGMENT_FIELDS;
} HEAP_SEGMENT, *PHEAP_SEGMENT;

typedef struct _HEAP
{
    union
    {
        HEAP_SEGMENT Segment;
        struct
        {
            HEAP_SEGMENT_FIELDS;
        };
    };
    ULONG Flags;
    ULONG ForceFlags;
    ULONG CompatibilityFlags;
    ULONG EncodeFlagMask;
    HEAP_ENTRY Encoding;
    ULONG Interceptor;
    ULONG VirtualMemoryThreshold;
    ULONG Signature;
    SIZE_T SegmentReserve;
    SIZE_T SegmentCommit;
    SIZE_T DeCommitFreeBlockThreshold;
    SIZE_T DeCommitTotalFreeThreshold;
    SIZE_T TotalFreeSize;
    SIZE_T MaximumAllocationSize;
    USHORT ProcessHeapsListIndex;
    USHORT HeaderValidateLength;
    PVOID HeaderValidateCopy;
    USHORT NextAvailableTagIndex;
    USHORT MaximumTagIndex;
    PVOID TagEntries;
    LIST_ENTRY UCRList;
    ULONG_PTR AlignRound;
    ULONG_PTR AlignMask;
    LIST_ENTRY VirtualAllocdBlocks;
    LIST_ENTRY SegmentList;
    USHORT AllocatorBackTraceIndex;
    ULONG NonDedicatedListLength;
    PHEAP_LIST_LOOKUP BlocksIndex;
    PVOID UCRIndex;
    PHEAP_PSEUDO_TAG_ENTRY PseudoTagEntries;
    LIST_ENTRY FreeLists;
    PHEAP_LOCK LockVariable;
    PRTL_HEAP_COMMIT_ROUTINE CommitRoutine;
    RTL_RUN_ONCE StackTraceInitVar;
    SIZE_T CommitLimitData[2];
    PVOID UserContext;
    ULONG_PTR Spare;
    PVOID FrontEndHeap;
    USHORT FrontHeapLockCount;
    UCHAR FrontEndHeapType;
    UCHAR RequestedFrontEndHeapType;
    PUSHORT FrontEndHeapUsageData;
    USHORT FrontEndHeapMaximumIndex;
    volatile UCHAR FrontEndHeapStatusBitmap[(HEAP_LFH_BUCKETS + 7) / 8];
    UCHAR InternalFlags;
    HEAP_COUNTERS Counters;
    HEAP_TUNING_PARAMETERS TuningParameters;
} HEAP, *PHEAP;

#define HEAP_INTERNAL_READ_ONLY 0x01

#ifdef _WIN64
C_ASSERT(sizeof(HEAP_ENTRY) == 0x10);
C_ASSERT(FIELD_OFFSET(HEAP_ENTRY, Size) == 0x8);
C_ASSERT(FIELD_OFFSET(HEAP_ENTRY, Flags) == 0xA);
C_ASSERT(FIELD_OFFSET(HEAP_ENTRY, PreviousSize) == 0xC);
C_ASSERT(FIELD_OFFSET(HEAP_ENTRY, SegmentOffset) == 0xE);
C_ASSERT(FIELD_OFFSET(HEAP_ENTRY, UnusedBytes) == 0xF);
C_ASSERT(sizeof(HEAP_FREE_ENTRY) == 0x20);
C_ASSERT(sizeof(HEAP_ENTRY_EXTRA) == 0x10);
C_ASSERT(sizeof(HEAP_VIRTUAL_ALLOC_ENTRY) == 0x40);
C_ASSERT(FIELD_OFFSET(HEAP_VIRTUAL_ALLOC_ENTRY, CommitSize) == 0x20);
C_ASSERT(FIELD_OFFSET(HEAP_VIRTUAL_ALLOC_ENTRY, BusyBlock) == 0x30);
C_ASSERT(sizeof(HEAP_UCR_DESCRIPTOR) == 0x30);
C_ASSERT(FIELD_OFFSET(HEAP_UCR_DESCRIPTOR, Address) == 0x20);
C_ASSERT(sizeof(HEAP_LIST_LOOKUP) == 0x38);
C_ASSERT(FIELD_OFFSET(HEAP_LIST_LOOKUP, ListHints) == 0x30);
C_ASSERT(sizeof(HEAP_COUNTERS) == 0x78);
C_ASSERT(sizeof(HEAP_SEGMENT) == 0x70);
C_ASSERT(FIELD_OFFSET(HEAP_SEGMENT, SegmentListEntry) == 0x18);
C_ASSERT(FIELD_OFFSET(HEAP_SEGMENT, FirstEntry) == 0x40);
C_ASSERT(FIELD_OFFSET(HEAP_SEGMENT, NumberOfUnCommittedPages) == 0x50);
C_ASSERT(FIELD_OFFSET(HEAP_SEGMENT, UCRSegmentList) == 0x60);
C_ASSERT(sizeof(HEAP) == 0x2C0);
C_ASSERT(FIELD_OFFSET(HEAP, Flags) == 0x70);
C_ASSERT(FIELD_OFFSET(HEAP, ForceFlags) == 0x74);
C_ASSERT(FIELD_OFFSET(HEAP, Encoding) == 0x80);
C_ASSERT(FIELD_OFFSET(HEAP, VirtualMemoryThreshold) == 0x94);
C_ASSERT(FIELD_OFFSET(HEAP, Signature) == 0x98);
C_ASSERT(FIELD_OFFSET(HEAP, SegmentReserve) == 0xA0);
C_ASSERT(FIELD_OFFSET(HEAP, TotalFreeSize) == 0xC0);
C_ASSERT(FIELD_OFFSET(HEAP, MaximumAllocationSize) == 0xC8);
C_ASSERT(FIELD_OFFSET(HEAP, HeaderValidateLength) == 0xD2);
C_ASSERT(FIELD_OFFSET(HEAP, TagEntries) == 0xE8);
C_ASSERT(FIELD_OFFSET(HEAP, UCRList) == 0xF0);
C_ASSERT(FIELD_OFFSET(HEAP, AlignRound) == 0x100);
C_ASSERT(FIELD_OFFSET(HEAP, VirtualAllocdBlocks) == 0x110);
C_ASSERT(FIELD_OFFSET(HEAP, SegmentList) == 0x120);
C_ASSERT(FIELD_OFFSET(HEAP, BlocksIndex) == 0x138);
C_ASSERT(FIELD_OFFSET(HEAP, PseudoTagEntries) == 0x148);
C_ASSERT(FIELD_OFFSET(HEAP, FreeLists) == 0x150);
C_ASSERT(FIELD_OFFSET(HEAP, LockVariable) == 0x160);
C_ASSERT(FIELD_OFFSET(HEAP, CommitRoutine) == 0x168);
C_ASSERT(FIELD_OFFSET(HEAP, UserContext) == 0x188);
C_ASSERT(FIELD_OFFSET(HEAP, FrontEndHeap) == 0x198);
C_ASSERT(FIELD_OFFSET(HEAP, FrontEndHeapType) == 0x1A2);
C_ASSERT(FIELD_OFFSET(HEAP, FrontEndHeapUsageData) == 0x1A8);
C_ASSERT(FIELD_OFFSET(HEAP, FrontEndHeapStatusBitmap) == 0x1B2);
C_ASSERT(FIELD_OFFSET(HEAP, InternalFlags) == 0x233);
C_ASSERT(FIELD_OFFSET(HEAP, Counters) == 0x238);
C_ASSERT(FIELD_OFFSET(HEAP, TuningParameters) == 0x2B0);
#else
C_ASSERT(sizeof(HEAP_ENTRY) == 8);
C_ASSERT(sizeof(HEAP_FREE_ENTRY) == 0x10);
C_ASSERT(sizeof(HEAP_ENTRY_EXTRA) == 8);
#endif

C_ASSERT(sizeof(HEAP_ENTRY) == HEAP_ENTRY_SIZE);
C_ASSERT(sizeof(HEAP_ENTRY_EXTRA) == HEAP_ENTRY_SIZE);
C_ASSERT(sizeof(HEAP_FREE_ENTRY) == 2 * HEAP_ENTRY_SIZE);
C_ASSERT(sizeof(HEAP_SEGMENT) % HEAP_ENTRY_SIZE == 0);
C_ASSERT(sizeof(HEAP_UCR_DESCRIPTOR) % HEAP_ENTRY_SIZE == 0);
C_ASSERT(FIELD_OFFSET(HEAP, Flags) == sizeof(HEAP_SEGMENT));

FORCEINLINE
UCHAR
RtlpHeapEntryChecksum(const HEAP_ENTRY *Decoded)
{
    return (UCHAR)(Decoded->Size ^ (Decoded->Size >> 8) ^ Decoded->Flags);
}

FORCEINLINE
HEAP_ENTRY
RtlpReadHeapEntry(PHEAP Heap, const HEAP_ENTRY *Entry)
{
    HEAP_ENTRY Decoded;

#ifdef _WIN64
    Decoded.PreviousBlockPrivateData = NULL;
#endif
    Decoded.Size = Entry->Size ^ Heap->Encoding.Size;
    Decoded.Flags = Entry->Flags ^ Heap->Encoding.Flags;
    Decoded.SmallTagIndex = Entry->SmallTagIndex ^ Heap->Encoding.SmallTagIndex;
    Decoded.PreviousSize = Entry->PreviousSize ^ Heap->Encoding.PreviousSize;
    Decoded.SegmentOffset = Entry->SegmentOffset;
    Decoded.UnusedBytes = Entry->UnusedBytes;
    return Decoded;
}

FORCEINLINE
PHEAP_SEGMENT
RtlpHeapSegmentFromAddress(PHEAP Heap, PVOID Address)
{
    PLIST_ENTRY Link;
    PHEAP_SEGMENT Segment;

    for (Link = Heap->SegmentList.Flink; Link != &Heap->SegmentList; Link = Link->Flink)
    {
        Segment = CONTAINING_RECORD(Link, HEAP_SEGMENT, SegmentListEntry);
        if ((ULONG_PTR)Address >= (ULONG_PTR)Segment->BaseAddress &&
            (ULONG_PTR)Address < (ULONG_PTR)Segment->LastValidEntry)
            return Segment;
    }
    return NULL;
}

FORCEINLINE
BOOLEAN
RtlpHeapIsSpecial(ULONG Flags)
{
    return (Flags & (HEAP_FLAG_PAGE_ALLOCS | HEAP_VALIDATE_ALL_ENABLED | HEAP_VALIDATE_PARAMETERS_ENABLED |
                     HEAP_CREATE_ENABLE_TRACING)) != 0;
}

FORCEINLINE
BOOLEAN
RtlpHeapIsPaged(PHEAP Heap)
{
    return (Heap->ForceFlags & HEAP_FLAG_PAGE_ALLOCS) != 0;
}

extern BOOLEAN RtlpPageHeapEnabled;
extern ULONG RtlpDisableHeapLookaside;

PHEAP_ENTRY_EXTRA
RtlpGetHeapEntryExtra(PHEAP Heap, PHEAP_ENTRY Entry);

VOID
RtlpRaiseHeapNoMemory(SIZE_T Size);

VOID
RtlpFinishWalkEntry(PRTL_HEAP_WALK_ENTRY WalkEntry, SIZE_T Overhead);

NTSTATUS
RtlpGetHeapMemory(BOOLEAN Executable, PVOID *BaseAddress, PSIZE_T Size, ULONG Type);

typedef struct _RTLP_PROCESS_HEAP_TABLE
{
    ULONG Count;
    ULONG Capacity;
    PVOID *Heaps;
} RTLP_PROCESS_HEAP_TABLE, *PRTLP_PROCESS_HEAP_TABLE;

extern RTLP_PROCESS_HEAP_TABLE RtlpProcessHeapTable;

NTSTATUS
NTAPI
RtlpFreeHeapMemory(
    _In_ BOOLEAN Executable,
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG FreeType);

DECLSPEC_NORETURN
VOID
NTAPI
RtlpReportHeapCorruption(
    _In_ PVOID Heap,
    _In_opt_ PVOID Block);

VOID
NTAPI
RtlpAddHeapToProcessList(
    _In_ struct _HEAP *Heap);

VOID
NTAPI
RtlpRemoveHeapFromProcessList(
    _In_ struct _HEAP *Heap);

HANDLE
NTAPI
RtlpPageHeapCreate(
    ULONG Flags,
    PVOID Base,
    SIZE_T ReserveSize,
    SIZE_T CommitSize,
    PVOID Lock,
    PRTL_HEAP_PARAMETERS Parameters);

PVOID
NTAPI
RtlpPageHeapDestroy(HANDLE Handle);

PVOID
RtlpPageHeapAllocate(PHEAP Heap, ULONG Flags, SIZE_T Size);

BOOLEAN
RtlpPageHeapFree(PHEAP Heap, ULONG Flags, PVOID Ptr);

PVOID
RtlpPageHeapReAllocate(PHEAP Heap, ULONG Flags, PVOID Ptr, SIZE_T Size);

SIZE_T
RtlpPageHeapSize(PHEAP Heap, ULONG Flags, PVOID Ptr);

BOOLEAN
RtlpPageHeapValidate(PHEAP Heap, ULONG Flags, PVOID Ptr);

BOOLEAN
RtlpPageHeapLock(PHEAP Heap);

BOOLEAN
RtlpPageHeapUnlock(PHEAP Heap);

BOOLEAN
RtlpPageHeapGetUserInfo(PHEAP Heap, ULONG Flags, PVOID Ptr, PVOID *UserValue, PULONG UserFlags);

BOOLEAN
RtlpPageHeapSetUserValue(PHEAP Heap, ULONG Flags, PVOID Ptr, PVOID UserValue);

BOOLEAN
RtlpPageHeapSetUserFlags(PHEAP Heap, ULONG Flags, PVOID Ptr, ULONG Reset, ULONG Set);

NTSTATUS
RtlpPageHeapWalk(PHEAP Heap, PRTL_HEAP_WALK_ENTRY WalkEntry);

typedef struct _RTLP_LFH_SLOT
{
    PVOID Block;
    ULONG Index;
} RTLP_LFH_SLOT, *PRTLP_LFH_SLOT;

VOID
RtlpLfhInitializeHeap(PHEAP Heap, ULONG Flags, PRTL_HEAP_PARAMETERS Parameters, PVOID UsageData);

SIZE_T
RtlpLfhUsageDataSize(PHEAP Heap, ULONG Flags, PRTL_HEAP_PARAMETERS Parameters);

VOID
RtlpLfhDestroyHeap(PHEAP Heap);

NTSTATUS
RtlpLfhSetCompatibility(PHEAP Heap, ULONG Value);

PVOID
RtlpLfhAllocate(PHEAP Heap, ULONG Flags, SIZE_T Size);

VOID
RtlpLfhNoteBackendAllocate(PHEAP Heap, ULONG Flags, SIZE_T Size);

VOID
RtlpLfhNoteBackendFree(PHEAP Heap, SIZE_T Size, BOOLEAN HasExtra);

PHEAP
RtlpLfhOwner(PVOID Ptr);

PHEAP
RtlpLfhLookup(PVOID Ptr, PRTLP_LFH_SLOT Slot);

PHEAP_ENTRY_EXTRA
RtlpLfhExtraOfEntry(PHEAP_ENTRY Entry);

BOOLEAN
RtlpLfhFree(PVOID Ptr, PRTLP_LFH_SLOT Slot);

SIZE_T
RtlpLfhSize(PHEAP Heap, PVOID Ptr);

PVOID
RtlpLfhReAllocate(PHEAP Heap, ULONG Flags, PVOID Ptr, SIZE_T Size);

BOOLEAN
RtlpLfhValidate(PHEAP Heap, PVOID Ptr);

BOOLEAN
RtlpLfhWalkUserBlock(PHEAP Heap, PHEAP_ENTRY Entry, PRTL_HEAP_WALK_ENTRY WalkEntry);

NTSTATUS
RtlpLfhWalkNext(PHEAP Heap, PRTL_HEAP_WALK_ENTRY WalkEntry, PHEAP_ENTRY *Next);

BOOLEAN
RtlpLfhWalkRegion(PHEAP Heap, PRTL_HEAP_WALK_ENTRY WalkEntry);

BOOLEAN
RtlpLfhIsRegion(PHEAP Heap, PVOID Address);
