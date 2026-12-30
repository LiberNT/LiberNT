/*
 * PROJECT:     LiberNT WDDM 2.x Graphics Memory Manager and Scheduler
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Video memory segment ownership core
 */

#include "vidmm_core.h"

#include <debug.h>

static BOOLEAN
Dxgmms2VidMmAlignUp(
    _In_ ULONGLONG Value,
    _In_ ULONGLONG Alignment,
    _Out_ PULONGLONG Result)
{
    ULONGLONG Aligned;

    *Result = 0;
    if (Alignment == 0)
        Alignment = 1;
    if ((Alignment & (Alignment - 1)) != 0)
        return FALSE;
    if (Value > MAXULONGLONG - (Alignment - 1))
        return FALSE;
    Aligned = (Value + Alignment - 1) & ~(Alignment - 1);
    *Result = Aligned;
    return TRUE;
}

/*
 * A placement record.  The pre-allocated pool is the fast path; when it is
 * empty the core allocates one, because a full record pool is a property of
 * this bookkeeping and must never be reported as a full segment — the caller
 * would then evict from a segment that has space, or fail with space free
 * elsewhere.
 */
static PDXGMMS2_VIDMM_RANGE
Dxgmms2VidMmAcquireRange(
    _Inout_ PDXGMMS2_VIDMM_CORE Core)
{
    PDXGMMS2_VIDMM_RANGE Range;

    if (!IsListEmpty(&Core->FreeRangeList))
    {
        Range = CONTAINING_RECORD(RemoveHeadList(&Core->FreeRangeList), DXGMMS2_VIDMM_RANGE, Entry);
        Range->Overflow = FALSE;
        return Range;
    }
    Range = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Range), DXGMMS2_VIDMM_RANGE_TAG);
    if (Range == NULL)
        return NULL;
    RtlZeroMemory(Range, sizeof(*Range));
    Range->Overflow = TRUE;
    Core->OverflowRangeCount++;
    return Range;
}

static VOID
Dxgmms2VidMmReleaseRange(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _Inout_ PDXGMMS2_VIDMM_RANGE Range)
{
    if (Range->Overflow)
    {
        ASSERT(Core->OverflowRangeCount != 0);
        Core->OverflowRangeCount--;
        ExFreePoolWithTag(Range, DXGMMS2_VIDMM_RANGE_TAG);
        return;
    }
    RtlZeroMemory(Range, sizeof(*Range));
    InsertTailList(&Core->FreeRangeList, &Range->Entry);
}

static PDXGMMS2_VIDMM_SEGMENT
Dxgmms2VidMmSegment(
    _In_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex)
{
    if (!Core->Started || SegmentIndex >= Core->SegmentCount)
        return NULL;
    if (!Core->Segments[SegmentIndex].Valid)
        return NULL;
    return &Core->Segments[SegmentIndex];
}

static ULONGLONG
Dxgmms2VidMmPlacementLimit(
    _In_ PDXGMMS2_VIDMM_SEGMENT Segment)
{
    if (Segment->CommitLimit != 0 && Segment->CommitLimit < Segment->Size)
        return Segment->CommitLimit;
    return Segment->Size;
}

static PLIST_ENTRY
Dxgmms2VidMmOwnerBucket(
    _In_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONGLONG OwnerCookie)
{
    return &Core->OwnerBuckets[(ULONG)((OwnerCookie >> 4) ^ (OwnerCookie >> 12)) & (DXGMMS2_VIDMM_OWNER_BUCKETS - 1)];
}

static PDXGMMS2_VIDMM_RANGE
Dxgmms2VidMmFindOwner(
    _In_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONGLONG OwnerCookie)
{
    PLIST_ENTRY Bucket = Dxgmms2VidMmOwnerBucket(Core, OwnerCookie);
    PDXGMMS2_VIDMM_RANGE Lowest = NULL;
    PLIST_ENTRY Entry;

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Entry, DXGMMS2_VIDMM_RANGE, OwnerEntry);

        if (Range->OwnerCookie == OwnerCookie && Range->SegmentIndex == SegmentIndex &&
            (Lowest == NULL || Range->Offset < Lowest->Offset))
        {
            Lowest = Range;
        }
    }
    return Lowest;
}

static VOID
Dxgmms2VidMmUnlinkGap(
    _Inout_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _Inout_ PDXGMMS2_VIDMM_GAP Gap)
{
    if (!Gap->Linked)
        return;
    ASSERT(Gap->Class < DXGMMS2_VIDMM_GAP_CLASSES);
    RtlRbRemoveNode(&Segment->GapTrees[Gap->Class], &Gap->TreeNode);
    Gap->Linked = FALSE;
}

static VOID
Dxgmms2VidMmSetGap(
    _Inout_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _Inout_ PDXGMMS2_VIDMM_GAP Gap,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End)
{
    PRTL_BALANCED_NODE Node;
    PRTL_BALANCED_NODE Parent = NULL;
    BOOLEAN Right = FALSE;

    ASSERT(Start <= End);
    Dxgmms2VidMmUnlinkGap(Segment, Gap);
    Gap->Start = Start;
    Gap->End = End;
    if (Start == End)
        return;

    Gap->Class = (ULONG)RtlFindMostSignificantBit(End - Start);
    ASSERT(Gap->Class < DXGMMS2_VIDMM_GAP_CLASSES);
    Node = Segment->GapTrees[Gap->Class].Root;
    while (Node != NULL)
    {
        PDXGMMS2_VIDMM_GAP Existing = CONTAINING_RECORD(Node, DXGMMS2_VIDMM_GAP, TreeNode);

        ASSERT(Existing->End <= Start || End <= Existing->Start);
        Parent = Node;
        Right = Existing->Start < Start;
        Node = Right ? Node->Right : Node->Left;
    }
    RtlRbInsertNodeEx(&Segment->GapTrees[Gap->Class], Parent, Right, &Gap->TreeNode);
    Gap->Linked = TRUE;
}

static VOID
Dxgmms2VidMmJoinGap(
    _Inout_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _In_ PLIST_ENTRY Before,
    _In_ PLIST_ENTRY After)
{
    PDXGMMS2_VIDMM_GAP Gap = &Segment->LowestGap;
    ULONGLONG Start = 0;
    ULONGLONG End = Dxgmms2VidMmPlacementLimit(Segment);

    ASSERT(Before->Flink == After);
    ASSERT(After->Blink == Before);
    if (Before != &Segment->RangeList)
    {
        PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Before, DXGMMS2_VIDMM_RANGE, Entry);

        ASSERT(Range->Offset <= MAXULONGLONG - Range->AlignedSize);
        Start = Range->Offset + Range->AlignedSize;
        Gap = &Range->Gap;
    }
    if (After != &Segment->RangeList)
        End = CONTAINING_RECORD(After, DXGMMS2_VIDMM_RANGE, Entry)->Offset;
    Dxgmms2VidMmSetGap(Segment, Gap, Start, End);
}

static VOID
Dxgmms2VidMmLinkRange(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _Inout_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _In_ PLIST_ENTRY InsertBefore,
    _Inout_ PDXGMMS2_VIDMM_RANGE Range)
{
    ASSERT(Range->OwnerCookie != 0);
    ASSERT(Range->AlignedSize != 0);
    ASSERT(!Range->Gap.Linked);
    ASSERT(Segment == &Core->Segments[Range->SegmentIndex]);

    InsertTailList(InsertBefore, &Range->Entry);
    InsertTailList(Dxgmms2VidMmOwnerBucket(Core, Range->OwnerCookie), &Range->OwnerEntry);
    Dxgmms2VidMmJoinGap(Segment, Range->Entry.Blink, &Range->Entry);
    Dxgmms2VidMmJoinGap(Segment, &Range->Entry, Range->Entry.Flink);
}

static VOID
Dxgmms2VidMmUnlinkRange(
    _Inout_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _Inout_ PDXGMMS2_VIDMM_RANGE Range)
{
    PLIST_ENTRY Before = Range->Entry.Blink;
    PLIST_ENTRY After = Range->Entry.Flink;

    Dxgmms2VidMmUnlinkGap(Segment, &Range->Gap);
    RemoveEntryList(&Range->OwnerEntry);
    RemoveEntryList(&Range->Entry);
    Dxgmms2VidMmJoinGap(Segment, Before, After);
}

static PDXGMMS2_VIDMM_GAP
Dxgmms2VidMmFirstGap(
    _In_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _In_ ULONG Class)
{
    PRTL_BALANCED_NODE Node = Segment->GapTrees[Class].Root;

    if (Node == NULL)
        return NULL;
    while (Node->Left != NULL)
        Node = Node->Left;
    return CONTAINING_RECORD(Node, DXGMMS2_VIDMM_GAP, TreeNode);
}

static PDXGMMS2_VIDMM_GAP
Dxgmms2VidMmNextGap(
    _In_ PDXGMMS2_VIDMM_GAP Gap)
{
    PRTL_BALANCED_NODE Node = &Gap->TreeNode;
    PRTL_BALANCED_NODE Child;
    PDXGMMS2_VIDMM_GAP Next;

    ASSERT(Gap->Linked);
    if (Node->Right != NULL)
    {
        Node = Node->Right;
        while (Node->Left != NULL)
            Node = Node->Left;
    }
    else
    {
        do
        {
            Child = Node;
            Node = RTL_BALANCED_NODE_GET_PARENT_POINTER(Node);
        } while (Node != NULL && Node->Right == Child);
        if (Node == NULL)
            return NULL;
    }
    Next = CONTAINING_RECORD(Node, DXGMMS2_VIDMM_GAP, TreeNode);
    ASSERT(Next->Linked);
    ASSERT(Next->Start >= Gap->End);
    return Next;
}

static PDXGMMS2_VIDMM_GAP
Dxgmms2VidMmFindLowestFit(
    _In_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _In_ ULONGLONG AlignedSize,
    _In_ ULONGLONG Alignment,
    _Out_ PULONGLONG OutOffset)
{
    PDXGMMS2_VIDMM_GAP Lowest = NULL;
    ULONGLONG Aligned;
    ULONG Class;

    *OutOffset = 0;
    ASSERT(AlignedSize != 0);
    for (Class = (ULONG)RtlFindMostSignificantBit(AlignedSize); Class < DXGMMS2_VIDMM_GAP_CLASSES; ++Class)
    {
        PDXGMMS2_VIDMM_GAP Gap = Dxgmms2VidMmFirstGap(Segment, Class);

        while (Gap != NULL && (Lowest == NULL || Gap->Start < Lowest->Start))
        {
            if (Dxgmms2VidMmAlignUp(Gap->Start, Alignment, &Aligned) &&
                Aligned <= Gap->End && AlignedSize <= Gap->End - Aligned)
            {
                Lowest = Gap;
                *OutOffset = Aligned;
                break;
            }
            Gap = Dxgmms2VidMmNextGap(Gap);
        }
    }
    return Lowest;
}

VOID
Dxgmms2VidMmCoreInitialize(
    _Out_ PDXGMMS2_VIDMM_CORE Core,
    _In_reads_(PoolCount) PDXGMMS2_VIDMM_RANGE RangePool,
    _In_ ULONG PoolCount)
{
    ULONG Index;

    RtlZeroMemory(Core, sizeof(*Core));
    InitializeListHead(&Core->FreeRangeList);
    InitializeListHead(&Core->HeldRangeList);
    for (Index = 0; Index < DXGMMS2_VIDMM_OWNER_BUCKETS; ++Index)
        InitializeListHead(&Core->OwnerBuckets[Index]);
    Core->RangePool = RangePool;
    Core->RangePoolCount = PoolCount;
    if (RangePool == NULL)
        return;
    RtlZeroMemory(RangePool, PoolCount * sizeof(DXGMMS2_VIDMM_RANGE));
    for (Index = 0; Index < PoolCount; ++Index)
        InsertTailList(&Core->FreeRangeList, &RangePool[Index].Entry);
}

NTSTATUS
Dxgmms2VidMmCoreStart(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentCount)
{
    ULONG Index;

    if (SegmentCount == 0 || SegmentCount > DXGMMS2_VIDMM_MAX_SEGMENTS)
        return STATUS_INVALID_PARAMETER;
    if (Core->Started)
        return STATUS_INVALID_DEVICE_STATE;
    if (Core->RangePool == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Index = 0; Index < SegmentCount; ++Index)
    {
        RtlZeroMemory(&Core->Segments[Index], sizeof(Core->Segments[Index]));
        InitializeListHead(&Core->Segments[Index].RangeList);
    }
    Core->SegmentCount = SegmentCount;
    Core->Started = TRUE;
    return STATUS_SUCCESS;
}

VOID
Dxgmms2VidMmCoreStop(
    _Inout_ PDXGMMS2_VIDMM_CORE Core)
{
    ULONG Index;

    if (!Core->Started)
        return;
    /*
     * By contract the owner is stopped only after dxgkrnl has released every
     * placement.  Reclaim whatever is left so no record leaks, but say so:
     * a survivor means the two sides disagreed about who still holds space,
     * and that must not be silent.
     */
    if (Core->LiveRangeCount != 0)
        DPRINT1("Dxgmms2VidMmCoreStop: %lu placement(s) still held at stop\n", Core->LiveRangeCount);
    for (Index = 0; Index < Core->SegmentCount; ++Index)
    {
        PDXGMMS2_VIDMM_SEGMENT Segment = &Core->Segments[Index];

        while (!IsListEmpty(&Segment->RangeList))
        {
            PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Segment->RangeList.Flink, DXGMMS2_VIDMM_RANGE, Entry);

            Dxgmms2VidMmUnlinkRange(Segment, Range);
            Dxgmms2VidMmReleaseRange(Core, Range);
        }
        Segment->UsedSize = 0;
        Segment->BumpOffset = 0;
        Segment->RangeCount = 0;
        Segment->Valid = FALSE;
    }
    Core->LiveRangeCount = 0;
    Core->SegmentCount = 0;
    Core->Started = FALSE;
}

NTSTATUS
Dxgmms2VidMmCoreSetSegment(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ const DXGMMS2_VIDMM_SEGMENT_DESC_V1 *Desc)
{
    PDXGMMS2_VIDMM_SEGMENT Segment;

    if (!Core->Started || SegmentIndex >= Core->SegmentCount)
        return STATUS_INVALID_PARAMETER;
    if (Desc->Size == 0 && Desc->Flags != 0)
        return STATUS_INVALID_PARAMETER;
    if (Desc->CommitLimit != 0 && Desc->CommitLimit > Desc->Size)
        return STATUS_INVALID_PARAMETER;
    Segment = &Core->Segments[SegmentIndex];
    /* Redescribing a segment that already holds placements would invalidate
     * every offset dxgkrnl handed out from it. */
    if (Segment->Valid && Segment->RangeCount != 0)
        return STATUS_INVALID_DEVICE_STATE;
    Segment->Size = Desc->Size;
    Segment->CommitLimit = Desc->CommitLimit;
    Segment->Flags = Desc->Flags;
    Segment->UsedSize = 0;
    Segment->BumpOffset = 0;
    Segment->Valid = TRUE;
    ASSERT(IsListEmpty(&Segment->RangeList));
    Dxgmms2VidMmJoinGap(Segment, &Segment->RangeList, &Segment->RangeList);
    return STATUS_SUCCESS;
}

/*
 * Dxgmms2VidMmCoreReserve
 *
 * Take the lowest gap that fits, then the space above the last range. The
 * range list must stay sorted for that first-fit search.
 */
NTSTATUS
Dxgmms2VidMmCoreReserve(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ const DXGMMS2_VIDMM_RESERVE_INFO_V1 *Info,
    _Out_ PULONGLONG OutOffset)
{
    PDXGMMS2_VIDMM_SEGMENT Segment;
    PDXGMMS2_VIDMM_RANGE Range;
    PDXGMMS2_VIDMM_GAP Gap;
    PLIST_ENTRY InsertBefore;
    ULONGLONG Limit;
    ULONGLONG AlignedSize;
    ULONGLONG Candidate;

    *OutOffset = 0;
    Segment = Dxgmms2VidMmSegment(Core, SegmentIndex);
    if (Segment == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Info->Size == 0 || Info->OwnerCookie == 0)
        return STATUS_INVALID_PARAMETER;
    if (!Dxgmms2VidMmAlignUp(Info->Size, Info->Alignment, &AlignedSize))
        return STATUS_INVALID_PARAMETER;

    Limit = Dxgmms2VidMmPlacementLimit(Segment);
    if (AlignedSize > Limit)
        return STATUS_NO_MEMORY;
    if (Segment->UsedSize > Limit || AlignedSize > Limit - Segment->UsedSize)
        return STATUS_NO_MEMORY;
    Gap = Dxgmms2VidMmFindLowestFit(Segment, AlignedSize, Info->Alignment, &Candidate);
    if (Gap == NULL)
        return STATUS_NO_MEMORY;
    ASSERT(Candidate <= Limit && AlignedSize <= Limit - Candidate);
    InsertBefore = (Gap == &Segment->LowestGap) ? Segment->RangeList.Flink : CONTAINING_RECORD(Gap, DXGMMS2_VIDMM_RANGE, Gap)->Entry.Flink;
    if (Candidate + AlignedSize > Segment->BumpOffset)
        Segment->BumpOffset = Candidate + AlignedSize;

    Range = Dxgmms2VidMmAcquireRange(Core);
    if (Range == NULL)
    {
        /* Only a genuine system pool failure reaches here, and it is not a
         * segment-space condition: say so rather than reporting NO_MEMORY,
         * which would send the caller off to evict something. */
        DPRINT1("Dxgmms2VidMmCoreReserve: no pool for a placement record (%lu live, %lu overflow)\n", Core->LiveRangeCount, Core->OverflowRangeCount);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Range->Offset = Candidate;
    Range->AlignedSize = AlignedSize;
    Range->OwnerCookie = Info->OwnerCookie;
    Range->SegmentIndex = SegmentIndex;
    Range->Priority = Info->Priority;
    Range->Flags = Info->Flags;

    Dxgmms2VidMmLinkRange(Core, Segment, InsertBefore, Range);

    Segment->UsedSize += AlignedSize;
    Segment->RangeCount++;
    Core->LiveRangeCount++;
    *OutOffset = Candidate;
    return STATUS_SUCCESS;
}

/*
 * Dxgmms2VidMmCoreReserveFixed
 *
 * Records a placement at a caller-chosen offset.  The bump cursor only ever
 * looks forward, so it is moved past the range; the space below stays
 * reachable through the first-fit gap search.
 */
NTSTATUS
Dxgmms2VidMmCoreReserveFixed(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONGLONG Offset,
    _In_ const DXGMMS2_VIDMM_RESERVE_INFO_V1 *Info)
{
    PDXGMMS2_VIDMM_SEGMENT Segment;
    PDXGMMS2_VIDMM_RANGE Range;
    PLIST_ENTRY Entry;
    PLIST_ENTRY InsertBefore;
    ULONGLONG Limit;
    ULONGLONG End;

    Segment = Dxgmms2VidMmSegment(Core, SegmentIndex);
    if (Segment == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Info->Size == 0 || Info->OwnerCookie == 0)
        return STATUS_INVALID_PARAMETER;
    Limit = Dxgmms2VidMmPlacementLimit(Segment);
    if (Offset > Limit || Info->Size > Limit - Offset)
        return STATUS_INVALID_PARAMETER;
    End = Offset + Info->Size;

    /* Sorted list: find the first range at or past Offset, refusing any
     * overlap on the way. */
    InsertBefore = &Segment->RangeList;
    for (Entry = Segment->RangeList.Flink; Entry != &Segment->RangeList; Entry = Entry->Flink)
    {
        PDXGMMS2_VIDMM_RANGE Existing = CONTAINING_RECORD(Entry, DXGMMS2_VIDMM_RANGE, Entry);

        if (Existing->Offset < End &&
            Offset < Existing->Offset + Existing->AlignedSize)
        {
            return STATUS_CONFLICTING_ADDRESSES;
        }
        if (Existing->Offset >= End)
        {
            InsertBefore = Entry;
            break;
        }
    }

    Range = Dxgmms2VidMmAcquireRange(Core);
    if (Range == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Range->Offset = Offset;
    Range->AlignedSize = Info->Size;
    Range->OwnerCookie = Info->OwnerCookie;
    Range->SegmentIndex = SegmentIndex;
    Range->Priority = Info->Priority;
    Range->Flags = Info->Flags;
    Dxgmms2VidMmLinkRange(Core, Segment, InsertBefore, Range);

    if (Segment->BumpOffset < End)
        Segment->BumpOffset = End;
    Segment->UsedSize += Info->Size;
    Segment->RangeCount++;
    Core->LiveRangeCount++;
    return STATUS_SUCCESS;
}

static VOID
Dxgmms2VidMmFreeRange(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _Inout_ PDXGMMS2_VIDMM_SEGMENT Segment,
    _Inout_ PDXGMMS2_VIDMM_RANGE Range)
{
    Dxgmms2VidMmUnlinkRange(Segment, Range);
    ASSERT(Segment->UsedSize >= Range->AlignedSize);
    ASSERT(Segment->RangeCount != 0);
    ASSERT(Core->LiveRangeCount != 0);
    Segment->UsedSize -= Range->AlignedSize;
    Segment->RangeCount--;
    Core->LiveRangeCount--;
    Dxgmms2VidMmReleaseRange(Core, Range);
}

NTSTATUS
Dxgmms2VidMmCoreRelease(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONGLONG OwnerCookie)
{
    PDXGMMS2_VIDMM_SEGMENT Segment;
    PDXGMMS2_VIDMM_RANGE Range;

    Segment = Dxgmms2VidMmSegment(Core, SegmentIndex);
    if (Segment == NULL || OwnerCookie == 0)
        return STATUS_INVALID_PARAMETER;
    Range = Dxgmms2VidMmFindOwner(Core, SegmentIndex, OwnerCookie);
    if (Range == NULL)
        return STATUS_NOT_FOUND;
    Dxgmms2VidMmFreeRange(Core, Segment, Range);
    return STATUS_SUCCESS;
}

NTSTATUS
Dxgmms2VidMmCoreHold(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONGLONG OwnerCookie,
    _In_ ULONG FenceId)
{
    PDXGMMS2_VIDMM_RANGE Range;

    if (Dxgmms2VidMmSegment(Core, SegmentIndex) == NULL || OwnerCookie == 0 || FenceId == 0)
        return STATUS_INVALID_PARAMETER;
    Range = Dxgmms2VidMmFindOwner(Core, SegmentIndex, OwnerCookie);
    if (Range == NULL)
        return STATUS_NOT_FOUND;
    ASSERT(Range->HeldFenceId == 0);
    RemoveEntryList(&Range->OwnerEntry);
    InsertTailList(&Core->HeldRangeList, &Range->OwnerEntry);
    Range->OwnerCookie = 0;
    Range->HeldFenceId = FenceId;
    Range->Priority = 0;
    Range->Flags = DXGMMS2_VIDMM_RANGE_PINNED;
    return STATUS_SUCCESS;
}

ULONG
Dxgmms2VidMmCoreReleaseHeld(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG FinishedFenceId,
    _In_ BOOLEAN All)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    ULONG Count = 0;

    if (!Core->Started)
        return 0;
    for (Entry = Core->HeldRangeList.Flink; Entry != &Core->HeldRangeList; Entry = Next)
    {
        PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Entry, DXGMMS2_VIDMM_RANGE, OwnerEntry);

        Next = Entry->Flink;
        ASSERT(Range->HeldFenceId != 0);
        ASSERT(Range->OwnerCookie == 0);
        if (!All && (FinishedFenceId == 0 || (LONG)(FinishedFenceId - Range->HeldFenceId) < 0))
            continue;
        Dxgmms2VidMmFreeRange(Core, &Core->Segments[Range->SegmentIndex], Range);
        Count++;
    }
    return Count;
}

NTSTATUS
Dxgmms2VidMmCoreSetRangeState(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONGLONG OwnerCookie,
    _In_ LONG Priority,
    _In_ ULONG Flags)
{
    PDXGMMS2_VIDMM_SEGMENT Segment;
    PDXGMMS2_VIDMM_RANGE Range;

    Segment = Dxgmms2VidMmSegment(Core, SegmentIndex);
    if (Segment == NULL || OwnerCookie == 0)
        return STATUS_INVALID_PARAMETER;
    Range = Dxgmms2VidMmFindOwner(Core, SegmentIndex, OwnerCookie);
    if (Range == NULL)
        return STATUS_NOT_FOUND;
    Range->Priority = Priority;
    Range->Flags = Flags;
    return STATUS_SUCCESS;
}

NTSTATUS
Dxgmms2VidMmCoreQuerySegment(
    _In_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _Inout_ DXGMMS2_VIDMM_SEGMENT_STATUS_V1 *Status)
{
    PDXGMMS2_VIDMM_SEGMENT Segment = Dxgmms2VidMmSegment((PDXGMMS2_VIDMM_CORE)Core, SegmentIndex);

    if (Segment == NULL)
        return STATUS_INVALID_PARAMETER;
    Status->Size = Segment->Size;
    Status->CommitLimit = Dxgmms2VidMmPlacementLimit(Segment);
    Status->UsedSize = Segment->UsedSize;
    Status->BumpOffset = Segment->BumpOffset;
    Status->PlacementCount = Segment->RangeCount;
    Status->Flags = Segment->Flags;
    return STATUS_SUCCESS;
}

/*
 * Lowest-priority resident placement, skipping anything the caller has
 * marked as pinned.  Offered content is the preferred victim.
 */
BOOLEAN
Dxgmms2VidMmCoreFindEvictionCandidate(
    _In_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONG ExcludeFlags,
    _Out_ PULONGLONG OutOwnerCookie)
{
    PDXGMMS2_VIDMM_SEGMENT Segment = Dxgmms2VidMmSegment((PDXGMMS2_VIDMM_CORE)Core, SegmentIndex);
    PDXGMMS2_VIDMM_RANGE Victim = NULL;
    PLIST_ENTRY Entry;

    *OutOwnerCookie = 0;
    if (Segment == NULL)
        return FALSE;
    for (Entry = Segment->RangeList.Flink; Entry != &Segment->RangeList; Entry = Entry->Flink)
    {
        PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Entry, DXGMMS2_VIDMM_RANGE, Entry);
        BOOLEAN RangeOffered;
        BOOLEAN VictimOffered;

        if (Range->HeldFenceId != 0 || (Range->Flags & ExcludeFlags) != 0)
            continue;
        RangeOffered = ((Range->Flags & DXGMMS2_VIDMM_RANGE_OFFERED) != 0);
        if (Victim == NULL)
        {
            Victim = Range;
            continue;
        }
        VictimOffered = ((Victim->Flags & DXGMMS2_VIDMM_RANGE_OFFERED) != 0);
        if ((RangeOffered && !VictimOffered) ||
            (RangeOffered == VictimOffered && Range->Priority < Victim->Priority))
            Victim = Range;
    }
    if (Victim == NULL)
        return FALSE;
    *OutOwnerCookie = Victim->OwnerCookie;
    return TRUE;
}

static BOOLEAN
Dxgmms2VidMmRangeIsMovable(
    _In_ PDXGMMS2_VIDMM_RANGE Range)
{
    return (Range->Flags & (DXGMMS2_VIDMM_RANGE_MOVABLE | DXGMMS2_VIDMM_RANGE_PINNED)) == DXGMMS2_VIDMM_RANGE_MOVABLE;
}

NTSTATUS
Dxgmms2VidMmCoreFindMovableRegion(
    _In_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONGLONG Size,
    _In_ ULONGLONG Alignment,
    _Out_ PULONGLONG OutOffset)
{
    PDXGMMS2_VIDMM_SEGMENT Segment = Dxgmms2VidMmSegment(Core, SegmentIndex);
    PLIST_ENTRY First;
    PLIST_ENTRY Last;
    PLIST_ENTRY Next;
    ULONGLONG AlignedSize;
    ULONGLONG Limit;
    ULONGLONG Start = 0;
    ULONGLONG Aligned;
    ULONGLONG Bytes = 0;
    ULONGLONG BestBytes = MAXULONGLONG;
    ULONG Fixed = 0;

    *OutOffset = 0;
    if (Segment == NULL || Size == 0)
        return STATUS_INVALID_PARAMETER;
    if (!Dxgmms2VidMmAlignUp(Size, Alignment, &AlignedSize))
        return STATUS_INVALID_PARAMETER;
    Limit = Dxgmms2VidMmPlacementLimit(Segment);
    if (AlignedSize > Limit || Segment->UsedSize > Limit - AlignedSize)
        return STATUS_NO_MEMORY;

    First = Segment->RangeList.Flink;
    Last = First;
    Next = First;
    for (;;)
    {
        if (!Dxgmms2VidMmAlignUp(Start, Alignment, &Aligned) || Aligned > Limit - AlignedSize)
            break;
        while (Last != &Segment->RangeList &&
               CONTAINING_RECORD(Last, DXGMMS2_VIDMM_RANGE, Entry)->Offset < Aligned + AlignedSize)
        {
            PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Last, DXGMMS2_VIDMM_RANGE, Entry);

            if (!Dxgmms2VidMmRangeIsMovable(Range))
                Fixed++;
            Bytes += Range->AlignedSize;
            Last = Last->Flink;
        }
        while (First != Last)
        {
            PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(First, DXGMMS2_VIDMM_RANGE, Entry);

            if (Range->Offset + Range->AlignedSize > Aligned)
                break;
            if (!Dxgmms2VidMmRangeIsMovable(Range))
                Fixed--;
            Bytes -= Range->AlignedSize;
            First = First->Flink;
        }
        if (Fixed == 0 && Bytes < BestBytes)
        {
            BestBytes = Bytes;
            *OutOffset = Aligned;
        }
        if (Next == &Segment->RangeList)
            break;
        Start = CONTAINING_RECORD(Next, DXGMMS2_VIDMM_RANGE, Entry)->Offset +
                CONTAINING_RECORD(Next, DXGMMS2_VIDMM_RANGE, Entry)->AlignedSize;
        Next = Next->Flink;
    }
    return BestBytes == MAXULONGLONG ? STATUS_NO_MEMORY : STATUS_SUCCESS;
}

static BOOLEAN
Dxgmms2VidMmFitGapOutside(
    _In_ ULONGLONG GapStart,
    _In_ ULONGLONG GapEnd,
    _In_ ULONGLONG Size,
    _In_ ULONGLONG Alignment,
    _In_ ULONGLONG AvoidOffset,
    _In_ ULONGLONG AvoidEnd,
    _Out_ PULONGLONG OutOffset)
{
    ULONGLONG Candidate;

    if (!Dxgmms2VidMmAlignUp(GapStart, Alignment, &Candidate))
        return FALSE;
    if (Candidate < AvoidEnd && Candidate <= MAXULONGLONG - Size && AvoidOffset < Candidate + Size &&
        !Dxgmms2VidMmAlignUp(AvoidEnd, Alignment, &Candidate))
    {
        return FALSE;
    }
    if (Candidate > GapEnd || Size > GapEnd - Candidate)
        return FALSE;
    *OutOffset = Candidate;
    return TRUE;
}

NTSTATUS
Dxgmms2VidMmCoreRelocate(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _In_ ULONG SegmentIndex,
    _In_ ULONGLONG OwnerCookie,
    _In_ ULONGLONG Alignment,
    _In_ ULONGLONG AvoidOffset,
    _In_ ULONGLONG AvoidSize,
    _Out_ PULONGLONG OutOffset)
{
    PDXGMMS2_VIDMM_SEGMENT Segment = Dxgmms2VidMmSegment(Core, SegmentIndex);
    PDXGMMS2_VIDMM_RANGE Range;
    PLIST_ENTRY Entry;
    PLIST_ENTRY InsertBefore;
    ULONGLONG Limit;
    ULONGLONG Cursor = 0;
    ULONGLONG Candidate = 0;
    BOOLEAN Found = FALSE;

    *OutOffset = 0;
    if (Segment == NULL || OwnerCookie == 0 || AvoidOffset > MAXULONGLONG - AvoidSize)
        return STATUS_INVALID_PARAMETER;
    Range = Dxgmms2VidMmFindOwner(Core, SegmentIndex, OwnerCookie);
    if (Range == NULL)
        return STATUS_NOT_FOUND;

    Limit = Dxgmms2VidMmPlacementLimit(Segment);
    for (Entry = Segment->RangeList.Flink; ; Entry = Entry->Flink)
    {
        PDXGMMS2_VIDMM_RANGE Existing = (Entry == &Segment->RangeList) ? NULL : CONTAINING_RECORD(Entry, DXGMMS2_VIDMM_RANGE, Entry);
        ULONGLONG GapEnd = (Existing == NULL) ? Limit : Existing->Offset;

        if (GapEnd > Cursor &&
            Dxgmms2VidMmFitGapOutside(Cursor, GapEnd, Range->AlignedSize, Alignment,
                                      AvoidOffset, AvoidOffset + AvoidSize, &Candidate))
        {
            Found = TRUE;
            break;
        }
        if (Existing == NULL)
            break;
        if (Existing->Offset + Existing->AlignedSize > Cursor)
            Cursor = Existing->Offset + Existing->AlignedSize;
    }
    if (!Found)
        return STATUS_NO_MEMORY;

    Dxgmms2VidMmUnlinkRange(Segment, Range);
    Range->Offset = Candidate;
    InsertBefore = Segment->RangeList.Flink;
    for (Entry = Segment->RangeList.Blink; Entry != &Segment->RangeList; Entry = Entry->Blink)
    {
        if (CONTAINING_RECORD(Entry, DXGMMS2_VIDMM_RANGE, Entry)->Offset <= Candidate)
        {
            InsertBefore = Entry->Flink;
            break;
        }
    }
    Dxgmms2VidMmLinkRange(Core, Segment, InsertBefore, Range);
    if (Candidate + Range->AlignedSize > Segment->BumpOffset)
        Segment->BumpOffset = Candidate + Range->AlignedSize;
    *OutOffset = Candidate;
    return STATUS_SUCCESS;
}

ULONG
Dxgmms2VidMmCoreReleaseAll(
    _Inout_ PDXGMMS2_VIDMM_CORE Core,
    _Out_writes_to_(Capacity, return) PULONGLONG OwnerCookies,
    _In_ ULONG Capacity)
{
    ULONG Count = 0;
    ULONG Index;

    if (!Core->Started)
        return 0;
    for (Index = 0; Index < Core->SegmentCount && Count < Capacity; ++Index)
    {
        PDXGMMS2_VIDMM_SEGMENT Segment = &Core->Segments[Index];

        while (Count < Capacity && !IsListEmpty(&Segment->RangeList))
        {
            PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Segment->RangeList.Flink, DXGMMS2_VIDMM_RANGE, Entry);

            if (Range->HeldFenceId == 0)
                OwnerCookies[Count++] = Range->OwnerCookie;
            Dxgmms2VidMmFreeRange(Core, Segment, Range);
        }
    }
    return Count;
}

/* EOF */
