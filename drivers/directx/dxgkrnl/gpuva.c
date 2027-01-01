/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPU Virtual Address Space Management (WDDM 2.0)
 * COPYRIGHT:   Copyright 2024 LiberNT WDDM Team
 *
 * This file implements the software bookkeeping half of per-process WDDM 2.0
 * GPU virtual address management.  Reservations and update-operation planning
 * are deterministic, but MAP/UPDATE/virtual-submit success is deliberately
 * blocked until a real paging-buffer path has built and submitted the PTEs.
 *
 * Architecture:
 *
 *   - Each DXGKRNL_PROCESS tracks a sorted list of GPU VA ranges
 *     (DXGKRNL_GPUVA_RANGE), either reserved or mapped to allocations.
 *
 *   - DxgkDdiCreateProcess is called once per process when it first
 *     uses the GPU.  The miniport creates per-process GPU state.
 *
 *   - DxgkDdiSetRootPageTable is called only for a context whose node reports
 *     DXGK_NODEMETADATA.GpuMmuSupported — the OS owns the page tables only
 *     there — and only after RootPageTableProgrammed proves that a real
 *     page-table build/submit path completed and the root owns a placement.
 *
 *   - GPU VA UPDATE operations are applied only to a temporary cloned list
 *     for validation.  The authoritative list is unchanged while hardware
 *     page-table programming is unavailable.
 *
 *   - CPU host aperture mapping allows CPU access to GPU-local memory
 *     through a CPU-visible aperture segment.
 *
 * Pool tags:
 *   'GVxD' — GPU VA range objects  (TAG_DXGK_GPUVA)
 */

/* INCLUDES *******************************************************************/

#include "dxgkrnl_private.h"
#include "gpuva_core.h"

C_ASSERT(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL == DXGK_PAGETABLEUPDATE_CPU_VIRTUAL);
C_ASSERT(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL);
C_ASSERT(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL == DXGK_PAGETABLEUPDATE_GPU_PHYSICAL);
#include "vidmm.h"
#include "vidsch.h"
#include <ndk/psfuncs.h>

#define NDEBUG
#include <debug.h>

/* MACROS / CONSTANTS *********************************************************/

/*
 * Default GPU VA space size per process: 256 TB (48-bit VA space).
 * Most WDDM 2.0 GPUs support at least 48-bit virtual addressing.
 */
#define GPUVA_DEFAULT_SPACE_SIZE    (256ULL * 1024ULL * 1024ULL * 1024ULL * 1024ULL)

/*
 * Minimum alignment for GPU VA allocations: 4 KB (GPU page size).
 */
C_ASSERT(sizeof(DXGK_PTE) == 2 * sizeof(ULONGLONG));

#define GPUVA_PAGE_SIZE             (4096ULL)
#define GPUVA_PAGE_MASK             (GPUVA_PAGE_SIZE - 1ULL)
#define GPUVA_RESERVATION_ALIGNMENT (64ULL * 1024ULL)
#define GPUVA_RESERVATION_MASK      (GPUVA_RESERVATION_ALIGNMENT - 1ULL)

/* DXGK_PTE stores address bits 63:12; root SegmentOffset remains in bytes. */
static __inline ULONGLONG
GpuVaPteAddress(
    _In_ ULONGLONG Address)
{
    return Address >> PAGE_SHIFT;
}

/* A per-process node cap bounds user-controlled NonPagedPool growth to 1/64 of
 * installed RAM, between 16384 and 1048576 nodes.
 * Validation is serialized by GpuVaLock; clone/replacement amplification is
 * separately bounded to at most three capped lists plus two split nodes. */
#define GPUVA_MIN_PROCESS_RANGES    16384UL
#define GPUVA_MAX_PROCESS_RANGES    1048576UL

/* Residency references, paging packets, and allocation destruction now share
 * one completion-driven state machine (paging.c). */
#define GPUVA_RESIDENCY_END_TO_END  1

/*
 * GPU VA space starts at 64 KB (skip the first 16 pages as a guard region
 * to catch NULL pointer dereferences on the GPU).
 */
#define GPUVA_START_ADDRESS         (64ULL * 1024ULL)

#define GPUVA_PAGE_TABLE_POOL_BYTES     (64ULL * 1024ULL * 1024ULL)
#define GPUVA_PAGE_TABLE_POOL_ALIGNMENT (2ULL * 1024ULL * 1024ULL)
#define GPUVA_PAGE_TABLE_POOL_MIN_BYTES GPUVA_PAGE_TABLE_POOL_ALIGNMENT
#define GPUVA_PAGING_BUFFER_COUNT       4
#define GPUVA_PAGING_BUFFER_BYTES       (1024UL * 1024UL)

static BOOLEAN
GpuVaPageTablesGpuWritten(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process);

static NTSTATUS
DxgkpGpuVaFlushPageTableUpdatesOnce(
    _In_ PDXGKRNL_PROCESS Process,
    _In_opt_ PDXGKRNL_DEVICE OwnedDevice,
    _Inout_opt_ PDXGK_GPUVA_FLUSH_SIGNAL Signal);

static NTSTATUS
GpuVaPoolAllocate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Bytes,
    _In_ ULONG Alignment,
    _Out_ PULONGLONG OutSegmentOffset,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutPagingVa);

static VOID
GpuVaPoolFree(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONGLONG SegmentOffset,
    _In_ ULONG Bytes);

static NTSTATUS
GpuVaMapSegmentWindow(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG SegmentOffset,
    _In_ ULONGLONG MapBytes,
    _In_ ULONGLONG SizeInBytes,
    _In_ BOOLEAN Use64KPages,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress);

/* A range of the page-table segment, mapped in the paging process. A pool stays until the adapter stops. */
typedef struct _DXGKP_GPUVA_TABLE_POOL
{
    struct _DXGKP_GPUVA_TABLE_POOL *Next;
    ULONGLONG                   SegmentOffset;
    ULONGLONG                   Size;
    D3DGPU_VIRTUAL_ADDRESS      PagingVa;
    RTL_BITMAP                  Bitmap;
    ULONG                       Bits[ANYSIZE_ARRAY];
} DXGKP_GPUVA_TABLE_POOL, *PDXGKP_GPUVA_TABLE_POOL;

/* Snapshot of a mapped range taken under GpuVaLock for leaf page-table
 * updates that must name their allocation to the miniport. */
typedef struct _DXGKP_GPUVA_MAP_SPAN
{
    D3DGPU_VIRTUAL_ADDRESS      Start;
    D3DGPU_VIRTUAL_ADDRESS      End;
    HANDLE                      MiniportHandle;
    ULONGLONG                   AllocationOffset;
    UINT64                      DriverProtection;
    PDXGKRNL_GPUVA_BINDING      Binding;
} DXGKP_GPUVA_MAP_SPAN, *PDXGKP_GPUVA_MAP_SPAN;
C_ASSERT(FIELD_OFFSET(DXGKP_GPUVA_MAP_SPAN, Start) == FIELD_OFFSET(DXGK_GPUVA_CORE_SPAN, Start));
C_ASSERT(FIELD_OFFSET(DXGKP_GPUVA_MAP_SPAN, End) == FIELD_OFFSET(DXGK_GPUVA_CORE_SPAN, End));

/* Portable descriptors copied with the dirty range under GpuVaLock. */
typedef struct _DXGKP_GPUVA_TABLE_SNAPSHOT
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table;
    DXGK_PTE                  *Entries;
    DXGK_PTE                  *Entries64KB;
    ULONG                     StartIndex;
    ULONG                     EndIndex;
    BOOLEAN                   InitialUpdatePending;
} DXGKP_GPUVA_TABLE_SNAPSHOT, *PDXGKP_GPUVA_TABLE_SNAPSHOT;

/* HELPERS ********************************************************************/

/*
 * GpuVaAlignUp
 * Rounds Value up to the next multiple of Alignment (power-of-2).
 */
FORCEINLINE
ULONGLONG
GpuVaAlignUp(
    _In_ ULONGLONG Value,
    _In_ ULONGLONG Alignment)
{
    ASSERT(Alignment != 0);
    ASSERT((Alignment & (Alignment - 1)) == 0);
    return (Value + Alignment - 1) & ~(Alignment - 1);
}

/*
 * GpuVaRangesOverlap
 * Returns TRUE if [StartA, StartA+SizeA) overlaps [StartB, StartB+SizeB).
 */
FORCEINLINE
BOOLEAN
GpuVaRangesOverlap(
    _In_ ULONGLONG StartA, _In_ ULONGLONG SizeA,
    _In_ ULONGLONG StartB, _In_ ULONGLONG SizeB)
{
    return DxgkGpuVaCoreRangesOverlap(StartA, SizeA, StartB, SizeB);
}

/*
 * GpuVaAllocRange
 * Allocate and initialize a DXGKRNL_GPUVA_RANGE from NonPagedPool.
 */
static PDXGKRNL_GPUVA_RANGE
GpuVaAllocRange(VOID)
{
    PDXGKRNL_GPUVA_RANGE Range;

    Range = (PDXGKRNL_GPUVA_RANGE)ExAllocatePoolWithTag(
                NonPagedPool,
                sizeof(DXGKRNL_GPUVA_RANGE),
                TAG_DXGK_GPUVA);

    if (Range != NULL)
    {
        RtlZeroMemory(Range, sizeof(DXGKRNL_GPUVA_RANGE));
        InitializeListHead(&Range->RangeListEntry);
    }

    return Range;
}

static NTSTATUS
GpuVaCreateBinding(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DKMT_HANDLE Handle,
    _Out_ PDXGKRNL_GPUVA_BINDING *OutBinding)
{
    PDXGKRNL_GPUVA_BINDING Binding;
    PDXGKVMM_ALLOCATION LogicalAllocation;
    PDXGKVMM_ALLOCATION BackingAllocation;
    NTSTATUS Status;

    if (OutBinding == NULL)
        return STATUS_INVALID_PARAMETER;
    *OutBinding = NULL;
    Status = DxgkVidMmAcquireGpuVaBindingReferences((HANDLE)(ULONG_PTR)Handle, Adapter, Process, &LogicalAllocation, &BackingAllocation);
    if (!NT_SUCCESS(Status))
        return Status;
    Binding = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Binding), TAG_DXGK_GPUVA);
    if (Binding == NULL)
    {
        DxgkVidMmDereferenceAllocation(BackingAllocation);
        DxgkVidMmDereferenceLogicalAllocation(LogicalAllocation);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Binding->ReferenceCount = 1;
    Binding->Handle = Handle;
    Binding->LogicalAllocation = LogicalAllocation;
    Binding->BackingAllocation = BackingAllocation;
    *OutBinding = Binding;
    return STATUS_SUCCESS;
}

static BOOLEAN
GpuVaReferenceBinding(
    _In_ PDXGKRNL_GPUVA_BINDING Binding)
{
    LONG References;

    if (Binding == NULL)
        return FALSE;
    do
    {
        References = InterlockedCompareExchange(&Binding->ReferenceCount, 0, 0);
        if (References <= 0 || References == MAXLONG)
            return FALSE;
    } while (InterlockedCompareExchange(&Binding->ReferenceCount, References + 1, References) != References);
    return TRUE;
}

static VOID
GpuVaDereferenceBinding(
    _In_ PDXGKRNL_GPUVA_BINDING Binding)
{
    PDXGKVMM_ALLOCATION LogicalAllocation;
    PDXGKVMM_ALLOCATION BackingAllocation;
    LONG References;

    ASSERT(Binding != NULL);
    References = InterlockedDecrement(&Binding->ReferenceCount);
    ASSERT(References >= 0);
    if (References != 0)
        return;
    LogicalAllocation = Binding->LogicalAllocation;
    BackingAllocation = Binding->BackingAllocation;
    ExFreePoolWithTag(Binding, TAG_DXGK_GPUVA);
    DxgkVidMmDereferenceAllocation(BackingAllocation);
    DxgkVidMmDereferenceLogicalAllocation(LogicalAllocation);
}

/*
 * GpuVaFreeRange
 * Free a DXGKRNL_GPUVA_RANGE.
 */
static VOID
GpuVaFreeRange(
    _In_ PDXGKRNL_GPUVA_RANGE Range)
{
    if (Range->Binding != NULL)
        GpuVaDereferenceBinding(Range->Binding);
    ASSERT(!Range->Gap.Linked);
    ExFreePoolWithTag(Range, TAG_DXGK_GPUVA);
}

/*
 * The first range, in address order, that ends after Address, or the list
 * head when there is none.
 *
 * Caller MUST hold Process->GpuVaLock.
 */
static PLIST_ENTRY
GpuVaFirstRangeEntry(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address)
{
    PRTL_BALANCED_NODE Node = Process->GpuVaRangeTree.Root;
    PLIST_ENTRY First = &Process->GpuVaRangeList;

    while (Node != NULL)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Node, DXGKRNL_GPUVA_RANGE, RangeTreeNode);

        if (Range->GpuVirtualAddress + Range->SizeInBytes > Address)
        {
            First = &Range->RangeListEntry;
            Node = Node->Left;
        }
        else
        {
            Node = Node->Right;
        }
    }
    return First;
}

/*
 * GpuVaFindOverlapping
 *
 * Search Process->GpuVaRangeList for any range that overlaps
 * [Address, Address + Size).  Returns the first overlapping range
 * or NULL.
 *
 * Caller MUST hold Process->GpuVaLock.
 */
static PDXGKRNL_GPUVA_RANGE
GpuVaFindOverlapping(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG              Size)
{
    PLIST_ENTRY Entry = GpuVaFirstRangeEntry(Process, Address);
    PDXGKRNL_GPUVA_RANGE Range;

    if (Entry == &Process->GpuVaRangeList)
        return NULL;
    Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
    return GpuVaRangesOverlap(Range->GpuVirtualAddress, Range->SizeInBytes, Address, Size) ? Range : NULL;
}

static ULONGLONG
GpuVaAlignedGapSize(
    _In_ D3DGPU_VIRTUAL_ADDRESS Start,
    _In_ D3DGPU_VIRTUAL_ADDRESS End)
{
    if (Start > MAXULONGLONG - GPUVA_RESERVATION_MASK)
        return 0;
    Start = GpuVaAlignUp(Start, GPUVA_RESERVATION_ALIGNMENT);
    return End > Start ? End - Start : 0;
}

static ULONG
GpuVaGapClass(
    _In_ ULONGLONG Size)
{
    ASSERT(Size >= GPUVA_PAGE_SIZE);
    return (ULONG)RtlFindMostSignificantBit(Size / GPUVA_PAGE_SIZE);
}

static VOID
GpuVaUnlinkGap(
    _In_ PDXGKRNL_PROCESS   Process,
    _In_ PDXGKRNL_GPUVA_GAP Gap)
{
    if (!Gap->Linked)
        return;
    ASSERT(Gap->Class < DXGKRNL_GPUVA_GAP_CLASSES);
    RtlRbRemoveNode(&Process->GpuVaGapTrees[Gap->Class], &Gap->TreeNode);
    Gap->Linked = FALSE;
}

static VOID
GpuVaSetGap(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ PDXGKRNL_GPUVA_GAP     Gap,
    _In_ D3DGPU_VIRTUAL_ADDRESS Start,
    _In_ D3DGPU_VIRTUAL_ADDRESS End)
{
    ULONGLONG Size = GpuVaAlignedGapSize(Start, End);
    PRTL_BALANCED_NODE Node, Parent = NULL;
    BOOLEAN Right = FALSE;

    ASSERT(Start <= End);
    GpuVaUnlinkGap(Process, Gap);
    Gap->Start = Start;
    Gap->End = End;
    if (Size < GPUVA_PAGE_SIZE)
        return;

    Gap->Class = GpuVaGapClass(Size);
    ASSERT(Gap->Class < DXGKRNL_GPUVA_GAP_CLASSES);
    Node = Process->GpuVaGapTrees[Gap->Class].Root;
    while (Node != NULL)
    {
        PDXGKRNL_GPUVA_GAP Existing = CONTAINING_RECORD(Node, DXGKRNL_GPUVA_GAP, TreeNode);

        ASSERT(Existing->End <= Start || End <= Existing->Start);
        Parent = Node;
        Right = Existing->Start < Start;
        Node = Right ? Node->Right : Node->Left;
    }
    RtlRbInsertNodeEx(&Process->GpuVaGapTrees[Gap->Class], Parent, Right, &Gap->TreeNode);
    Gap->Linked = TRUE;
}

static PDXGKRNL_GPUVA_GAP
GpuVaFirstGap(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ ULONG                  Class,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address)
{
    PRTL_BALANCED_NODE Node = Process->GpuVaGapTrees[Class].Root;
    PDXGKRNL_GPUVA_GAP First = NULL;

    while (Node != NULL)
    {
        PDXGKRNL_GPUVA_GAP Gap = CONTAINING_RECORD(Node, DXGKRNL_GPUVA_GAP, TreeNode);

        if (Gap->End > Address)
        {
            First = Gap;
            Node = Node->Left;
        }
        else
        {
            Node = Node->Right;
        }
    }
    return First;
}

static VOID
GpuVaJoinGap(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PLIST_ENTRY      Before,
    _In_ PLIST_ENTRY      After)
{
    PDXGKRNL_GPUVA_GAP Gap = &Process->GpuVaLowestGap;
    D3DGPU_VIRTUAL_ADDRESS Start = 0, End = MAXULONGLONG;

    ASSERT(Before->Flink == After);
    ASSERT(After->Blink == Before);
    if (Before != &Process->GpuVaRangeList)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Before, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        ASSERT(Range->GpuVirtualAddress <= MAXULONGLONG - Range->SizeInBytes);
        Start = Range->GpuVirtualAddress + Range->SizeInBytes;
        Gap = &Range->Gap;
    }
    if (After != &Process->GpuVaRangeList)
        End = CONTAINING_RECORD(After, DXGKRNL_GPUVA_RANGE, RangeListEntry)->GpuVirtualAddress;
    GpuVaSetGap(Process, Gap, Start, End);
}

static VOID
GpuVaInitializeRanges(
    _Out_ PDXGKRNL_PROCESS Process)
{
    InitializeListHead(&Process->GpuVaRangeList);
    InitializeListHead(&Process->GpuVaPendingUpdateList);
    RtlZeroMemory(&Process->GpuVaRangeTree, sizeof(Process->GpuVaRangeTree));
    RtlZeroMemory(&Process->GpuVaLowestGap, sizeof(Process->GpuVaLowestGap));
    RtlZeroMemory(Process->GpuVaGapTrees, sizeof(Process->GpuVaGapTrees));
    Process->GpuVaRangeCount = 0;
    Process->GpuVaRangeLimit = (ULONG)min(GPUVA_MAX_PROCESS_RANGES,
        max(GPUVA_MIN_PROCESS_RANGES,
            ((ULONGLONG)SharedUserData->NumberOfPhysicalPages << PAGE_SHIFT) / 64 / sizeof(DXGKRNL_GPUVA_RANGE)));
    GpuVaJoinGap(Process, &Process->GpuVaRangeList, &Process->GpuVaRangeList);
}

/* The lowest fit in one gap, or 0. Past is set when no later gap can do better. */
static D3DGPU_VIRTUAL_ADDRESS
GpuVaFitInGap(
    _In_ D3DGPU_VIRTUAL_ADDRESS Start,
    _In_ D3DGPU_VIRTUAL_ADDRESS End,
    _In_ D3DGPU_VIRTUAL_ADDRESS MaxAddress,
    _In_ ULONGLONG              Size,
    _In_ ULONGLONG              Alignment,
    _Out_ PBOOLEAN              Past)
{
    D3DGPU_VIRTUAL_ADDRESS Candidate;

    *Past = TRUE;
    if (Start > MAXULONGLONG - (Alignment - 1))
        return 0;
    Candidate = GpuVaAlignUp(Start, Alignment);
    if (Candidate >= MaxAddress || Size > MaxAddress - Candidate)
        return 0;
    if (Candidate <= End && Size <= End - Candidate)
        return Candidate;
    *Past = FALSE;
    return 0;
}

static D3DGPU_VIRTUAL_ADDRESS
GpuVaFindFreeRegion(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS MinAddress,
    _In_ D3DGPU_VIRTUAL_ADDRESS MaxAddress,
    _In_ ULONGLONG              Size,
    _In_ ULONGLONG              Alignment)
{
    D3DGPU_VIRTUAL_ADDRESS Lowest = 0;
    BOOLEAN Past = FALSE;
    ULONG Class;

    ASSERT(Size != 0);
    if (MinAddress < GPUVA_START_ADDRESS)
        MinAddress = GPUVA_START_ADDRESS;

    if (Alignment < GPUVA_RESERVATION_ALIGNMENT)
    {
        D3DGPU_VIRTUAL_ADDRESS Start = MinAddress;
        PLIST_ENTRY Entry;

        for (Entry = GpuVaFirstRangeEntry(Process, Start); Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
        {
            PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

            Lowest = GpuVaFitInGap(Start, Range->GpuVirtualAddress, MaxAddress, Size, Alignment, &Past);
            if (Past)
                return Lowest;
            Start = Range->GpuVirtualAddress + Range->SizeInBytes;
        }
        return GpuVaFitInGap(Start, MAXULONGLONG, MaxAddress, Size, Alignment, &Past);
    }

    for (Class = GpuVaGapClass(max(Size, GPUVA_PAGE_SIZE)); Class < DXGKRNL_GPUVA_GAP_CLASSES; ++Class)
    {
        PDXGKRNL_GPUVA_GAP Gap = GpuVaFirstGap(Process, Class, MinAddress);

        while (Gap != NULL && (Lowest == 0 || Gap->Start < Lowest))
        {
            D3DGPU_VIRTUAL_ADDRESS Address = GpuVaFitInGap(max(Gap->Start, MinAddress), Gap->End, MaxAddress, Size, Alignment, &Past);

            if (Address != 0 && (Lowest == 0 || Address < Lowest))
                Lowest = Address;
            if (Past)
                break;
            Gap = GpuVaFirstGap(Process, Class, Gap->End);
        }
    }
    return Lowest;
}

/*
 * GpuVaInsertRange
 *
 * Insert a range into the sorted list and its index.
 *
 * Caller MUST hold Process->GpuVaLock.
 */
static VOID
GpuVaInsertRange(
    _In_ PDXGKRNL_PROCESS    Process,
    _In_ PDXGKRNL_GPUVA_RANGE Range)
{
    PRTL_BALANCED_NODE Node = Process->GpuVaRangeTree.Root;
    PRTL_BALANCED_NODE Parent = NULL;
    PLIST_ENTRY Next = &Process->GpuVaRangeList;
    BOOLEAN Right = FALSE;

    ASSERT(Range->SizeInBytes != 0);
    while (Node != NULL)
    {
        PDXGKRNL_GPUVA_RANGE Existing = CONTAINING_RECORD(Node, DXGKRNL_GPUVA_RANGE, RangeTreeNode);

        ASSERT(!GpuVaRangesOverlap(Existing->GpuVirtualAddress, Existing->SizeInBytes, Range->GpuVirtualAddress, Range->SizeInBytes));
        Parent = Node;
        Right = Existing->GpuVirtualAddress < Range->GpuVirtualAddress;
        if (Right)
        {
            Node = Node->Right;
        }
        else
        {
            Next = &Existing->RangeListEntry;
            Node = Node->Left;
        }
    }

    InsertTailList(Next, &Range->RangeListEntry);
    RtlRbInsertNodeEx(&Process->GpuVaRangeTree, Parent, Right, &Range->RangeTreeNode);
    Process->GpuVaRangeCount++;
    GpuVaJoinGap(Process, Range->RangeListEntry.Blink, &Range->RangeListEntry);
    GpuVaJoinGap(Process, &Range->RangeListEntry, Range->RangeListEntry.Flink);
}

/* Takes a range off the sorted list and its index; the caller owns it. */
static VOID
GpuVaRemoveRange(
    _In_ PDXGKRNL_PROCESS    Process,
    _In_ PDXGKRNL_GPUVA_RANGE Range)
{
    PLIST_ENTRY Before = Range->RangeListEntry.Blink;

    ASSERT(Process->GpuVaRangeCount != 0);
    ASSERT(!IsListEmpty(&Range->RangeListEntry));
    GpuVaUnlinkGap(Process, &Range->Gap);
    RemoveEntryList(&Range->RangeListEntry);
    GpuVaJoinGap(Process, Before, Before->Flink);
    InitializeListHead(&Range->RangeListEntry);
    RtlRbRemoveNode(&Process->GpuVaRangeTree, &Range->RangeTreeNode);
    Process->GpuVaRangeCount--;
    ASSERT((Process->GpuVaRangeCount == 0) == (Process->GpuVaRangeTree.Root == NULL));
}

static BOOLEAN
GpuVaGetRangeEnd(
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *EndAddress)
{
    return DxgkGpuVaCoreRangeEnd(Address, Size, EndAddress);
}

static VOID
GpuVaFreeList(
    _Inout_ PLIST_ENTRY ListHead)
{
    while (!IsListEmpty(ListHead))
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(RemoveHeadList(ListHead), DXGKRNL_GPUVA_RANGE, RangeListEntry);

        GpuVaFreeRange(Range);
    }
}

static PDXGKRNL_GPUVA_RANGE
GpuVaCloneRange(
    _In_ CONST DXGKRNL_GPUVA_RANGE *Source)
{
    PDXGKRNL_GPUVA_RANGE Clone = GpuVaAllocRange();

    if (Clone != NULL)
    {
        Clone->GpuVirtualAddress = Source->GpuVirtualAddress;
        Clone->SizeInBytes = Source->SizeInBytes;
        Clone->State = Source->State;
        Clone->hAllocation = Source->hAllocation;
        if (Source->Binding != NULL && !GpuVaReferenceBinding(Source->Binding))
        {
            GpuVaFreeRange(Clone);
            return NULL;
        }
        Clone->Binding = Source->Binding;
        Clone->AllocationOffset = Source->AllocationOffset;
        Clone->Protection = Source->Protection;
        Clone->DriverProtection = Source->DriverProtection;
        Clone->ReservationBase = Source->ReservationBase;
        Clone->ReservationSize = Source->ReservationSize;
        Clone->ReservationDriverProtection = Source->ReservationDriverProtection;
        Clone->MapAllocated = Source->MapAllocated;
        Clone->OrphanOwner = Source->OrphanOwner;
        Clone->OrphanTime = Source->OrphanTime;
    }

    return Clone;
}

/*
 * Copies the ranges that overlap [Address, EndAddress), the only ones a change
 * of that span affects. SpanStart and SpanEnd receive the limits of the copies.
 */
static NTSTATUS
GpuVaCloneSpan(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ D3DGPU_VIRTUAL_ADDRESS EndAddress,
    _Out_ PLIST_ENTRY CloneHead,
    _Out_ PULONG CloneCount,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *SpanStart,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *SpanEnd)
{
    PLIST_ENTRY Entry;

    ASSERT(Address <= EndAddress);
    InitializeListHead(CloneHead);
    *CloneCount = 0;
    *SpanStart = Address;
    *SpanEnd = EndAddress;
    for (Entry = GpuVaFirstRangeEntry(Process, Address); Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Source = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        PDXGKRNL_GPUVA_RANGE Clone;

        if (Source->GpuVirtualAddress >= EndAddress)
            break;
        Clone = GpuVaCloneRange(Source);
        if (Clone == NULL)
        {
            GpuVaFreeList(CloneHead);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        InsertTailList(CloneHead, &Clone->RangeListEntry);
        (*CloneCount)++;
        *SpanStart = min(*SpanStart, Source->GpuVirtualAddress);
        *SpanEnd = max(*SpanEnd, Source->GpuVirtualAddress + Source->SizeInBytes);
    }

    ASSERT(*CloneCount <= Process->GpuVaRangeCount);
    return STATUS_SUCCESS;
}

/* Puts NewHead in place of the ranges of [SpanStart, SpanEnd), which move to OldHead. */
static VOID
GpuVaExchangeSpan(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS SpanStart,
    _In_ D3DGPU_VIRTUAL_ADDRESS SpanEnd,
    _Inout_ PLIST_ENTRY NewHead,
    _Out_ PLIST_ENTRY OldHead)
{
    PLIST_ENTRY Entry = GpuVaFirstRangeEntry(Process, SpanStart);

    InitializeListHead(OldHead);
    while (Entry != &Process->GpuVaRangeList)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        if (Range->GpuVirtualAddress >= SpanEnd)
            break;
        ASSERT(Range->GpuVirtualAddress >= SpanStart);
        ASSERT(Range->GpuVirtualAddress + Range->SizeInBytes <= SpanEnd);
        Entry = Entry->Flink;
        GpuVaRemoveRange(Process, Range);
        InsertTailList(OldHead, &Range->RangeListEntry);
    }
    while (!IsListEmpty(NewHead))
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(RemoveHeadList(NewHead), DXGKRNL_GPUVA_RANGE, RangeListEntry);

        ASSERT(Range->GpuVirtualAddress >= SpanStart);
        ASSERT(Range->GpuVirtualAddress + Range->SizeInBytes <= SpanEnd);
        GpuVaInsertRange(Process, Range);
    }
}

static ULONGLONG
GpuVaListMappedBytes(
    _In_ PLIST_ENTRY ListHead)
{
    ULONGLONG Mapped = 0;
    PLIST_ENTRY Entry;

    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        if (Range->State == GpuVaStateMapped)
            Mapped += Range->SizeInBytes;
    }
    return Mapped;
}

/* TRUE if the process stays within its limit once ListHead replaces ReplacedCount of its ranges. */
static BOOLEAN
GpuVaSpanFits(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PLIST_ENTRY ListHead,
    _In_ ULONG ReplacedCount)
{
    PLIST_ENTRY Entry;
    ULONG Count;

    ASSERT(ReplacedCount <= Process->GpuVaRangeCount);
    Count = Process->GpuVaRangeCount - ReplacedCount;
    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        if (Count >= Process->GpuVaRangeLimit)
            return FALSE;
        Count++;
    }
    return TRUE;
}

static BOOLEAN
GpuVaListCoversRange(
    _In_ PLIST_ENTRY ListHead,
    _In_ PLIST_ENTRY FirstEntry,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size,
    _In_ DXGKRNL_GPUVA_STATE RequiredState)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    D3DGPU_VIRTUAL_ADDRESS Cursor;
    PLIST_ENTRY Entry;

    if (!GpuVaGetRangeEnd(Address, Size, &EndAddress))
        return FALSE;

    Cursor = Address;
    for (Entry = FirstEntry; Entry != ListHead && Cursor < EndAddress; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS RangeEnd;

        if (!GpuVaGetRangeEnd(Range->GpuVirtualAddress, Range->SizeInBytes, &RangeEnd))
            return FALSE;
        if (RangeEnd <= Cursor)
            continue;
        if (Range->GpuVirtualAddress > Cursor || Range->State != RequiredState)
            return FALSE;
        if (RequiredState == GpuVaStateMapped && !Range->Protection.SystemUseOnly && (Range->Binding == NULL || Range->hAllocation != (HANDLE)(ULONG_PTR)Range->Binding->Handle || InterlockedCompareExchange(&Range->Binding->LogicalAllocation->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Range->Binding->BackingAllocation->ReferenceCount, 0, 0) <= 0))
            return FALSE;
        Cursor = min(RangeEnd, EndAddress);
    }

    return Cursor == EndAddress;
}

/*
 * Command buffers must come from executable mappings when the miniport
 * advertises no-execute PTE support.  This is checked under the same lock as
 * the submission pin so a MAP_PROTECT cannot race the decision.
 */
static BOOLEAN
GpuVaListAllowsExecute(
    _In_ PLIST_ENTRY ListHead,
    _In_ PLIST_ENTRY FirstEntry,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    D3DGPU_VIRTUAL_ADDRESS Cursor;
    PLIST_ENTRY Entry;

    if (!GpuVaGetRangeEnd(Address, Size, &EndAddress))
        return FALSE;

    Cursor = Address;
    for (Entry = FirstEntry;
         Entry != ListHead && Cursor < EndAddress;
         Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range =
            CONTAINING_RECORD(Entry,
                              DXGKRNL_GPUVA_RANGE,
                              RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS RangeEnd;

        if (!GpuVaGetRangeEnd(Range->GpuVirtualAddress,
                              Range->SizeInBytes,
                              &RangeEnd))
        {
            return FALSE;
        }
        if (RangeEnd <= Cursor)
            continue;
        if (Range->GpuVirtualAddress > Cursor ||
            Range->State != GpuVaStateMapped ||
            !Range->Protection.Execute ||
            Range->Protection.Zero ||
            Range->Protection.NoAccess)
        {
            return FALSE;
        }
        Cursor = min(RangeEnd, EndAddress);
    }

    return Cursor == EndAddress;
}

/*
 * GPU VA SUBMISSION PINS *****************************************************
 *
 * A pin records that a submitted, unretired DMA packet executes out of a GPU
 * virtual span.  It is kept off DXGKRNL_GPUVA_RANGE on purpose: every mapping
 * transaction replaces the whole range list with clones, so a count stored on
 * a range object is reset by the next unrelated map -- which both drops the
 * protection and makes the matching unpin underflow.
 *
 * All three helpers require GpuVaLock.
 */

/* Add one reference to the pin on [Address, Address+Size). */
static BOOLEAN
GpuVaPinAcquire(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    PLIST_ENTRY Entry;
    PDXGKRNL_GPUVA_PIN Pin;

    for (Entry = Process->GpuVaPinList.Flink;
         Entry != &Process->GpuVaPinList;
         Entry = Entry->Flink)
    {
        Pin = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PIN, PinListEntry);

        if (Pin->GpuVirtualAddress == Address && Pin->SizeInBytes == Size)
        {
            if (Pin->Count == MAXULONG)
                return FALSE;
            Pin->Count++;
            return TRUE;
        }
    }

    Pin = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Pin), TAG_DXGK_GPUVA_PIN);
    if (Pin == NULL)
        return FALSE;
    RtlZeroMemory(Pin, sizeof(*Pin));
    Pin->GpuVirtualAddress = Address;
    Pin->SizeInBytes = Size;
    Pin->Count = 1;
    InsertTailList(&Process->GpuVaPinList, &Pin->PinListEntry);
    return TRUE;
}

/* Drop one reference from the pin on [Address, Address+Size). */
static VOID
GpuVaPinRelease(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    PLIST_ENTRY Entry;

    for (Entry = Process->GpuVaPinList.Flink;
         Entry != &Process->GpuVaPinList;
         Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_PIN Pin =
            CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PIN, PinListEntry);

        if (Pin->GpuVirtualAddress != Address || Pin->SizeInBytes != Size)
            continue;

        ASSERT(Pin->Count != 0);
        Pin->Count--;
        if (Pin->Count == 0)
        {
            RemoveEntryList(&Pin->PinListEntry);
            ExFreePoolWithTag(Pin, TAG_DXGK_GPUVA_PIN);
        }
        return;
    }

    /* Every unpin is issued by the packet that took the pin, so the entry is
     * normally still here.  Process teardown frees the pin list while the
     * scheduler may still be retiring that process's packets, so report the
     * miss instead of asserting the machine into the debugger. */
    DPRINT1("DxgkGpuVaUnpinRange: no pin for [0x%I64x+0x%I64x) on process %p\n",
            Address, Size, Process);
}

/* Free every pin of the process.  Teardown only. */
static VOID
GpuVaPinFreeAll(
    _In_ PDXGKRNL_PROCESS Process)
{
    while (!IsListEmpty(&Process->GpuVaPinList))
    {
        PDXGKRNL_GPUVA_PIN Pin =
            CONTAINING_RECORD(RemoveHeadList(&Process->GpuVaPinList),
                              DXGKRNL_GPUVA_PIN, PinListEntry);

        ExFreePoolWithTag(Pin, TAG_DXGK_GPUVA_PIN);
    }
}

/* TRUE if any live submission overlaps [Address, Address+Size). */
static BOOLEAN
GpuVaRangeIsPinned(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    PLIST_ENTRY Entry;

    if (!GpuVaGetRangeEnd(Address, Size, &EndAddress))
        return FALSE;
    for (Entry = Process->GpuVaPinList.Flink;
         Entry != &Process->GpuVaPinList;
         Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_PIN Pin =
            CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PIN, PinListEntry);
        D3DGPU_VIRTUAL_ADDRESS PinEnd;

        if (Pin->Count == 0)
            continue;
        if (!GpuVaGetRangeEnd(Pin->GpuVirtualAddress, Pin->SizeInBytes, &PinEnd))
            continue;
        if (Pin->GpuVirtualAddress < EndAddress && Address < PinEnd)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
GpuVaGetReservationForRange(
    _In_ PLIST_ENTRY ListHead,
    _In_ PLIST_ENTRY FirstEntry,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *ReservationBase,
    _Out_ ULONGLONG *ReservationSize,
    _Out_opt_ UINT64 *ReservationProtection)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    D3DGPU_VIRTUAL_ADDRESS Cursor;
    D3DGPU_VIRTUAL_ADDRESS ExpectedBase = 0;
    ULONGLONG ExpectedSize = 0;
    UINT64 ExpectedProtection = 0;
    PLIST_ENTRY Entry;

    if (ReservationBase == NULL || ReservationSize == NULL || !GpuVaGetRangeEnd(Address, Size, &EndAddress))
        return FALSE;

    Cursor = Address;
    for (Entry = FirstEntry; Entry != ListHead && Cursor < EndAddress; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS RangeEnd;

        if (!GpuVaGetRangeEnd(Range->GpuVirtualAddress, Range->SizeInBytes, &RangeEnd))
            return FALSE;
        if (RangeEnd <= Cursor)
            continue;
        if (Range->GpuVirtualAddress > Cursor || Range->ReservationSize == 0)
            return FALSE;
        if (ExpectedSize == 0)
        {
            ExpectedBase = Range->ReservationBase;
            ExpectedSize = Range->ReservationSize;
            ExpectedProtection = Range->ReservationDriverProtection;
        }
        else if (Range->ReservationBase != ExpectedBase || Range->ReservationSize != ExpectedSize)
            return FALSE;
        ASSERT(Range->ReservationDriverProtection == ExpectedProtection);
        Cursor = min(RangeEnd, EndAddress);
    }

    if (Cursor != EndAddress)
        return FALSE;
    *ReservationBase = ExpectedBase;
    *ReservationSize = ExpectedSize;
    if (ReservationProtection != NULL)
        *ReservationProtection = ExpectedProtection;
    return TRUE;
}

static NTSTATUS
GpuVaSplitRangeAt(
    _Inout_ PLIST_ENTRY ListHead,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address)
{
    PLIST_ENTRY Entry;

    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS RangeEnd;
        PDXGKRNL_GPUVA_RANGE Right;

        if (!GpuVaGetRangeEnd(Range->GpuVirtualAddress, Range->SizeInBytes, &RangeEnd))
            return STATUS_INTEGER_OVERFLOW;
        if (Address <= Range->GpuVirtualAddress)
            return STATUS_SUCCESS;
        if (Address >= RangeEnd)
            continue;

        Right = GpuVaCloneRange(Range);
        if (Right == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        Right->GpuVirtualAddress = Address;
        Right->SizeInBytes = RangeEnd - Address;
        if (Right->State == GpuVaStateMapped)
            Right->AllocationOffset += Address - Range->GpuVirtualAddress;
        Range->SizeInBytes = Address - Range->GpuVirtualAddress;
        InsertHeadList(&Range->RangeListEntry, &Right->RangeListEntry);
        return STATUS_SUCCESS;
    }

    return STATUS_SUCCESS;
}

static VOID
GpuVaRemoveRangeSpan(
    _Inout_ PLIST_ENTRY ListHead,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress = Address + Size;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Next)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        Next = Entry->Flink;
        if (Range->GpuVirtualAddress < Address)
            continue;
        if (Range->GpuVirtualAddress >= EndAddress)
            break;
        RemoveEntryList(&Range->RangeListEntry);
        GpuVaFreeRange(Range);
    }
}

static VOID
GpuVaInsertRangeInList(
    _Inout_ PLIST_ENTRY ListHead,
    _In_ PDXGKRNL_GPUVA_RANGE Range)
{
    PLIST_ENTRY Entry;

    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Existing = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        if (Existing->GpuVirtualAddress > Range->GpuVirtualAddress)
        {
            InsertTailList(Entry, &Range->RangeListEntry);
            return;
        }
    }

    InsertTailList(ListHead, &Range->RangeListEntry);
}

static NTSTATUS
GpuVaReplaceSpan(
    _Inout_ PLIST_ENTRY ListHead,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size,
    _Inout_ PLIST_ENTRY ReplacementHead)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    NTSTATUS Status;

    if (!GpuVaGetRangeEnd(Address, Size, &EndAddress))
        return STATUS_INVALID_PARAMETER;

    Status = GpuVaSplitRangeAt(ListHead, Address);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = GpuVaSplitRangeAt(ListHead, EndAddress);
    if (!NT_SUCCESS(Status))
        return Status;

    GpuVaRemoveRangeSpan(ListHead, Address, Size);
    while (!IsListEmpty(ReplacementHead))
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(RemoveHeadList(ReplacementHead), DXGKRNL_GPUVA_RANGE, RangeListEntry);

        InitializeListHead(&Range->RangeListEntry);
        GpuVaInsertRangeInList(ListHead, Range);
    }

    return STATUS_SUCCESS;
}

static BOOLEAN
GpuVaProtectionValid(
    _In_ D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection,
    _In_ BOOLEAN UnmapProtection)
{
    if (Protection.SystemUseOnly || Protection.Reserved != 0 ||
        !DxgkGpuVaCoreProtectionValid((ULONG)Protection.Value))
        return FALSE;
    return !UnmapProtection || Protection.Zero || Protection.NoAccess;
}

/* A kernel-mode driver may keep its mapping for system use; the user-mode entry refuses that bit itself */
static
BOOLEAN
GpuVaKernelMapProtectionValid(
    _In_ D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection)
{
    return Protection.Reserved == 0 && DxgkGpuVaCoreProtectionValid((ULONG)Protection.Value);
}

static NTSTATUS
GpuVaApplyMapOperation(
    _Inout_ PLIST_ENTRY ListHead,
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operation,
    _In_ BOOLEAN Protect)
{
    D3DGPU_VIRTUAL_ADDRESS Address;
    D3DGPU_VIRTUAL_ADDRESS ReservationBase;
    ULONGLONG Size;
    ULONGLONG ReservationSize;
    D3DKMT_HANDLE AllocationHandle;
    ULONGLONG AllocationOffset;
    ULONGLONG AllocationSize;
    ULONGLONG RangeOffset;
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection;
    PDXGKRNL_GPUVA_BINDING Binding = NULL;
    UINT64 DriverProtection;
    UINT64 ReservationProtection;
    LIST_ENTRY ReplacementHead;
    NTSTATUS Status;

    RtlZeroMemory(&Protection, sizeof(Protection));
    DriverProtection = 0;
    if (Protect)
    {
        Address = Operation->MapProtect.BaseAddress;
        Size = Operation->MapProtect.SizeInBytes;
        AllocationHandle = Operation->MapProtect.hAllocation;
        AllocationOffset = Operation->MapProtect.AllocationOffsetInBytes;
        AllocationSize = Operation->MapProtect.AllocationSizeInBytes;
        Protection = Operation->MapProtect.Protection;
        DriverProtection = Operation->MapProtect.DriverProtection;
    }
    else
    {
        Address = Operation->Map.BaseAddress;
        Size = Operation->Map.SizeInBytes;
        AllocationHandle = Operation->Map.hAllocation;
        AllocationOffset = Operation->Map.AllocationOffsetInBytes;
        AllocationSize = Operation->Map.AllocationSizeInBytes;
        /*
         * The legacy MAP operation has no protection payload. Its documented
         * compatibility protection is read/write/execute; MAP_PROTECT is the
         * operation that can deliberately remove write or execute access.
         */
        Protection.Write = 1;
        Protection.Execute = 1;
    }

    if (Size == 0 || (Address & GPUVA_PAGE_MASK) != 0 || (Size & GPUVA_PAGE_MASK) != 0 || (AllocationOffset & GPUVA_PAGE_MASK) != 0 || (AllocationSize & GPUVA_PAGE_MASK) != 0 || !GpuVaProtectionValid(Protection, FALSE))
        return STATUS_INVALID_PARAMETER;
    if (!GpuVaGetReservationForRange(ListHead, ListHead->Flink, Address, Size, &ReservationBase, &ReservationSize, &ReservationProtection))
        return STATUS_CONFLICTING_ADDRESSES;
    if (!Protect)
        DriverProtection = ReservationProtection;

    InitializeListHead(&ReplacementHead);
    if (Protection.Zero || Protection.NoAccess)
    {
        PDXGKRNL_GPUVA_RANGE Replacement;

        if (!Protect || AllocationHandle != 0 || AllocationOffset != 0 || AllocationSize != 0)
            return STATUS_INVALID_PARAMETER;
        Replacement = GpuVaAllocRange();
        if (Replacement == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Replacement->GpuVirtualAddress = Address;
        Replacement->SizeInBytes = Size;
        Replacement->State = GpuVaStateReserved;
        Replacement->Protection = Protection;
        Replacement->DriverProtection = DriverProtection;
        Replacement->ReservationBase = ReservationBase;
        Replacement->ReservationSize = ReservationSize;
        Replacement->ReservationDriverProtection = ReservationProtection;
        InsertTailList(&ReplacementHead, &Replacement->RangeListEntry);
    }
    else
    {
        if (AllocationSize == 0)
            AllocationSize = Size;
        if (AllocationSize > Size || Size % AllocationSize != 0)
            return STATUS_INVALID_PARAMETER;
        if (Size / AllocationSize > Process->GpuVaRangeLimit)
            return STATUS_QUOTA_EXCEEDED;
        if (AllocationHandle == 0 || AllocationOffset > MAXULONGLONG - AllocationSize)
            return STATUS_INVALID_PARAMETER;
        Status = GpuVaCreateBinding(Adapter, Process, AllocationHandle, &Binding);
        if (!NT_SUCCESS(Status))
            return Status;
        if (AllocationOffset > Binding->BackingAllocation->Size || AllocationSize > Binding->BackingAllocation->Size - AllocationOffset)
        {
            GpuVaDereferenceBinding(Binding);
            return STATUS_INVALID_PARAMETER;
        }

        for (RangeOffset = 0; RangeOffset < Size; RangeOffset += AllocationSize)
        {
            PDXGKRNL_GPUVA_RANGE Replacement = GpuVaAllocRange();

            if (Replacement == NULL)
            {
                GpuVaFreeList(&ReplacementHead);
                GpuVaDereferenceBinding(Binding);
                return STATUS_INSUFFICIENT_RESOURCES;
            }
            if (!GpuVaReferenceBinding(Binding))
            {
                GpuVaFreeRange(Replacement);
                GpuVaFreeList(&ReplacementHead);
                GpuVaDereferenceBinding(Binding);
                return STATUS_DELETE_PENDING;
            }
            Replacement->GpuVirtualAddress = Address + RangeOffset;
            Replacement->SizeInBytes = AllocationSize;
            Replacement->State = GpuVaStateMapped;
            Replacement->hAllocation = (HANDLE)(ULONG_PTR)AllocationHandle;
            Replacement->Binding = Binding;
            Replacement->AllocationOffset = AllocationOffset;
            Replacement->Protection = Protection;
            Replacement->DriverProtection = DriverProtection;
            Replacement->ReservationBase = ReservationBase;
            Replacement->ReservationSize = ReservationSize;
            Replacement->ReservationDriverProtection = ReservationProtection;
            InsertTailList(&ReplacementHead, &Replacement->RangeListEntry);
        }
    }

    Status = GpuVaReplaceSpan(ListHead, Address, Size, &ReplacementHead);
    GpuVaFreeList(&ReplacementHead);
    if (Binding != NULL)
        GpuVaDereferenceBinding(Binding);
    return Status;
}

static NTSTATUS
GpuVaApplyUnmapOperation(
    _Inout_ PLIST_ENTRY ListHead,
    _In_ CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operation)
{
    D3DGPU_VIRTUAL_ADDRESS ReservationBase;
    ULONGLONG ReservationSize;
    UINT64 ReservationProtection;
    PDXGKRNL_GPUVA_RANGE Replacement;
    LIST_ENTRY ReplacementHead;
    NTSTATUS Status;

    if (Operation->Unmap.SizeInBytes == 0 || (Operation->Unmap.BaseAddress & GPUVA_PAGE_MASK) != 0 || (Operation->Unmap.SizeInBytes & GPUVA_PAGE_MASK) != 0 || !GpuVaProtectionValid(Operation->Unmap.Protection, TRUE))
        return STATUS_INVALID_PARAMETER;
    if (!GpuVaGetReservationForRange(ListHead, ListHead->Flink, Operation->Unmap.BaseAddress, Operation->Unmap.SizeInBytes, &ReservationBase, &ReservationSize, &ReservationProtection))
        return STATUS_CONFLICTING_ADDRESSES;

    Replacement = GpuVaAllocRange();
    if (Replacement == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Replacement->GpuVirtualAddress = Operation->Unmap.BaseAddress;
    Replacement->SizeInBytes = Operation->Unmap.SizeInBytes;
    Replacement->State = GpuVaStateReserved;
    Replacement->Protection = Operation->Unmap.Protection;
    Replacement->DriverProtection = Operation->Unmap.Protection.Zero ? ReservationProtection : 0;
    Replacement->ReservationBase = ReservationBase;
    Replacement->ReservationSize = ReservationSize;
    Replacement->ReservationDriverProtection = ReservationProtection;
    InitializeListHead(&ReplacementHead);
    InsertTailList(&ReplacementHead, &Replacement->RangeListEntry);
    Status = GpuVaReplaceSpan(ListHead, Replacement->GpuVirtualAddress, Replacement->SizeInBytes, &ReplacementHead);
    GpuVaFreeList(&ReplacementHead);
    return Status;
}

static NTSTATUS
GpuVaApplyCopyOperation(
    _Inout_ PLIST_ENTRY ListHead,
    _In_ CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operation)
{
    D3DGPU_VIRTUAL_ADDRESS SourceEnd;
    D3DGPU_VIRTUAL_ADDRESS SourceReservationBase;
    D3DGPU_VIRTUAL_ADDRESS DestReservationBase;
    ULONGLONG SourceReservationSize;
    ULONGLONG DestReservationSize;
    UINT64 DestReservationProtection;
    LIST_ENTRY ReplacementHead;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    if (Operation->Copy.SizeInBytes == 0 || (Operation->Copy.SourceAddress & GPUVA_PAGE_MASK) != 0 || (Operation->Copy.DestAddress & GPUVA_PAGE_MASK) != 0 || (Operation->Copy.SizeInBytes & GPUVA_PAGE_MASK) != 0 || !GpuVaGetRangeEnd(Operation->Copy.SourceAddress, Operation->Copy.SizeInBytes, &SourceEnd))
        return STATUS_INVALID_PARAMETER;
    if (!GpuVaGetReservationForRange(ListHead, ListHead->Flink, Operation->Copy.SourceAddress, Operation->Copy.SizeInBytes, &SourceReservationBase, &SourceReservationSize, NULL) || !GpuVaGetReservationForRange(ListHead, ListHead->Flink, Operation->Copy.DestAddress, Operation->Copy.SizeInBytes, &DestReservationBase, &DestReservationSize, &DestReservationProtection))
        return STATUS_CONFLICTING_ADDRESSES;

    InitializeListHead(&ReplacementHead);
    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Source = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS SourceRangeEnd;
        D3DGPU_VIRTUAL_ADDRESS ChunkStart;
        D3DGPU_VIRTUAL_ADDRESS ChunkEnd;
        PDXGKRNL_GPUVA_RANGE Replacement;

        if (!GpuVaGetRangeEnd(Source->GpuVirtualAddress, Source->SizeInBytes, &SourceRangeEnd))
        {
            GpuVaFreeList(&ReplacementHead);
            return STATUS_INTEGER_OVERFLOW;
        }
        if (SourceRangeEnd <= Operation->Copy.SourceAddress)
            continue;
        if (Source->GpuVirtualAddress >= SourceEnd)
            break;
        ChunkStart = max(Source->GpuVirtualAddress, Operation->Copy.SourceAddress);
        ChunkEnd = min(SourceRangeEnd, SourceEnd);
        Replacement = GpuVaCloneRange(Source);
        if (Replacement == NULL)
        {
            GpuVaFreeList(&ReplacementHead);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Replacement->GpuVirtualAddress = Operation->Copy.DestAddress + (ChunkStart - Operation->Copy.SourceAddress);
        Replacement->SizeInBytes = ChunkEnd - ChunkStart;
        if (Replacement->State == GpuVaStateMapped)
            Replacement->AllocationOffset += ChunkStart - Source->GpuVirtualAddress;
        else
            Replacement->AllocationOffset = 0;
        Replacement->ReservationBase = DestReservationBase;
        Replacement->ReservationSize = DestReservationSize;
        Replacement->ReservationDriverProtection = DestReservationProtection;
        InsertTailList(&ReplacementHead, &Replacement->RangeListEntry);
    }

    Status = GpuVaReplaceSpan(ListHead, Operation->Copy.DestAddress, Operation->Copy.SizeInBytes, &ReplacementHead);
    GpuVaFreeList(&ReplacementHead);
    return Status;
}


/* SOFTWARE PAGE TABLES (CPU_VIRTUAL GpuMmu) **********************************/

/*
 * Radix page tables whose shape comes from the miniport:
 * DXGKQAITYPE_PAGETABLELEVELDESC supplies each level's index bit count, table
 * size, and alignment, and DXGKQAITYPE_GPUMMUCAPS supplies the level count and
 * VA width.  Level 0 is the leaf.  DXGK_PTE is only the generic update
 * descriptor the DDI defines; every structural change is described to the
 * miniport through DXGK_OPERATION_UPDATE_PAGE_TABLE so the KMD, not dxgkrnl,
 * decides the hardware entry format.
 */
C_ASSERT(sizeof(DXGK_PTE) == 16);

/* Bound resident bookkeeping by memory, not by an address-space limit.
 * 1024 tables cannot describe even one unaligned 2 GiB zero reservation with
 * 4 KiB pages once its directory tables and other mappings are included.
 * Each process gets 1/8 of installed RAM, at least 16 MiB, for tables
 * and their software entries. Paging snapshots require additional transient
 * memory; allocation failure continues to be propagated to the caller. */
#define GPUVA_MIN_PAGE_TABLE_BUDGET (16ULL * 1024 * 1024)
#define GPUVA_PAGING_SYNC_TIMEOUT_MS  2000UL

FORCEINLINE
CONST DXGK_PAGE_TABLE_LEVEL_DESC *
GpuVaLevelDesc(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Level)
{
    return &Adapter->PageTableLevels[Level];
}

FORCEINLINE
ULONG
GpuVaLevelSegmentId(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ ULONG Level)
{
    if (Adapter->PagingSystemDevice != NULL && Adapter->PagingSystemDevice->ProcessRecord == Process)
        return GpuVaLevelDesc(Adapter, Level)->PagingProcessPageTableSegmentId;
    return GpuVaLevelDesc(Adapter, Level)->PageTableSegmentId;
}

FORCEINLINE
ULONG
GpuVaLevelCount(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return Adapter->GpuMmuCaps.PageTableLevelCount;
}

FORCEINLINE
ULONGLONG
GpuVaEntriesPerTable(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Level)
{
    return 1ULL << Adapter->PageTableLevels[Level].PageTableIndexBitCount;
}

FORCEINLINE
ULONG
GpuVaTableBytes(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Level)
{
    return Adapter->PageTableLevels[Level].PageTableSizeInBytes;
}

/* Sum of the index bits below Level, i.e. the VA shift that level indexes at. */
FORCEINLINE
ULONG
GpuVaLevelShift(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Level)
{
    ULONG Shift = 12;
    ULONG Index;

    for (Index = 0; Index < Level; ++Index)
        Shift += Adapter->PageTableLevels[Index].PageTableIndexBitCount;
    return Shift;
}

FORCEINLINE
ULONG
GpuVaTableShift(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ CONST DXGKRNL_GPUVA_PAGE_TABLE *Table)
{
    ASSERT(!Table->Is64KTable || Table->Level == 0);
    return Table->Is64KTable ? 16 : GpuVaLevelShift(Adapter, Table->Level);
}

FORCEINLINE
ULONG
GpuVaPteIndexFor(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONGLONG Va,
    _In_ ULONG Level)
{
    return (ULONG)((Va >> GpuVaLevelShift(Adapter, Level)) & (GpuVaEntriesPerTable(Adapter, Level) - 1ULL));
}

static BOOLEAN
GpuVaTableHasChanges(
    _In_ CONST DXGKRNL_GPUVA_PAGE_TABLE *Table)
{
    return Table->PlacementPending || Table->InitialUpdatePending || Table->DirtyEndIndex != 0;
}

static VOID
GpuVaQueueTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    PLIST_ENTRY Before;

    ASSERT(GpuVaTableHasChanges(Table));
    if (Table->Changed)
        return;
    for (Before = Process->GpuVaChangedTableList.Blink; Before != &Process->GpuVaChangedTableList; Before = Before->Blink)
    {
        ULONG Index = CONTAINING_RECORD(Before, DXGKRNL_GPUVA_PAGE_TABLE, ChangedListEntry)->Index;

        ASSERT(Index != Table->Index);
        if (Index < Table->Index)
            break;
    }
    InsertHeadList(Before, &Table->ChangedListEntry);
    Table->Changed = TRUE;
    Process->GpuVaChangedTableCount++;
    ASSERT(Process->GpuVaChangedTableCount <= Process->GpuVaPageTableCount);
}

static VOID
GpuVaSettleTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    if (!Table->Changed || GpuVaTableHasChanges(Table))
        return;
    ASSERT(Process->GpuVaChangedTableCount != 0);
    RemoveEntryList(&Table->ChangedListEntry);
    Table->Changed = FALSE;
    Process->GpuVaChangedTableCount--;
    ASSERT((Process->GpuVaChangedTableCount == 0) == !!IsListEmpty(&Process->GpuVaChangedTableList));
}

static PDXGKRNL_GPUVA_PAGE_TABLE
GpuVaNextTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ BOOLEAN All,
    _In_opt_ PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    PLIST_ENTRY Entry;

    if (All)
    {
        Entry = Table != NULL ? Table->PageTableListEntry.Flink : Process->GpuVaPageTableList.Flink;
        return Entry != &Process->GpuVaPageTableList ? CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry) : NULL;
    }
    ASSERT(Table == NULL || Table->Changed);
    Entry = Table != NULL ? Table->ChangedListEntry.Flink : Process->GpuVaChangedTableList.Flink;
    return Entry != &Process->GpuVaChangedTableList ? CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, ChangedListEntry) : NULL;
}

static ULONG
GpuVaSnapshotCapacity(
    _In_ PDXGKRNL_PROCESS Process)
{
    if (Process->PageTableResendSpan || Process->GpuVaChangedTableCount > Process->GpuVaPageTableCount / 2)
        return Process->GpuVaPageTableCount;
    return max(2 * Process->GpuVaChangedTableCount, 1);
}

static PDXGKRNL_GPUVA_PAGE_TABLE
GpuVaAllocTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ ULONG Level,
    _In_ BOOLEAN Is64KTable,
    _In_ ULONGLONG CoverageBase,
    _In_opt_ PDXGKRNL_GPUVA_PAGE_TABLE Parent,
    _In_ ULONG ParentIndex)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table;
    PHYSICAL_ADDRESS LowestAddress;
    PHYSICAL_ADDRESS HighestAddress;
    PHYSICAL_ADDRESS BoundaryAddress;
    MEMORY_CACHING_TYPE CacheType;
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    ULONG TableBytes;
    ULONG EntryCount;
    ULONG Halves = Process->DualPageTables && Level == 1 ? 2 : 1;
    ULONG SegmentId;
    ULONGLONG Charge;

    ASSERT(!Is64KTable || (Level == 0 && Process->DualPageTables));
    if (Process->GpuVaPageTableCount == MAXULONG)
        return NULL;
    if (Adapter == NULL || !Adapter->PageTableLevelsValid || Level >= GpuVaLevelCount(Adapter))
        return NULL;

    SegmentId = GpuVaLevelSegmentId(Adapter, Process, Level);
    if (SegmentId != 0)
    {
        PDXGKRNL_SEGMENT Segment;

        if (Adapter->Segments == NULL || SegmentId > Adapter->SegmentCount)
            return NULL;
        Segment = &((PDXGKRNL_SEGMENT)Adapter->Segments)[SegmentId - 1];
        /* Native VidMm can place its implicit page-table allocation in the
         * miniport's aperture segment because that allocation has the full
         * VidMm open/close and residency lifecycle.  Our table is direct
         * system backing without such an allocation.  Publishing an aperture
         * offset for it leaves the hardware window on the scratch page, so
         * describe the backing through segment zero instead. */
        if (Segment->Flags.Aperture || Segment->Flags.Agp)
            SegmentId = 0;
    }

    TableBytes = Is64KTable ? (ULONG)ROUND_TO_PAGES(Adapter->GpuMmuCaps.LeafPageTableSizeFor64KPagesInBytes) : GpuVaTableBytes(Adapter, Level);
    EntryCount = Is64KTable ? DXGKP_GPU_64K_PER_LEAF : (ULONG)GpuVaEntriesPerTable(Adapter, Level);
    if ((SIZE_T)EntryCount > MAXULONG_PTR / (2 * sizeof(*Table->Entries)))
        return NULL;
    Charge = sizeof(*Table) + (ULONGLONG)TableBytes +
             (ULONGLONG)EntryCount * Halves * sizeof(*Table->Entries);
    if (Level > 0)
        Charge += (ULONGLONG)EntryCount * sizeof(*Table->Children);
    if (Charge > Process->GpuVaPageTableBudget ||
        Process->GpuVaPageTableBytes > Process->GpuVaPageTableBudget - Charge)
    {
        if (!Process->GpuVaPageTableRefused)
        {
            Process->GpuVaPageTableRefused = TRUE;
            DPRINT1("GPU page tables of process %p are at their limit: %lu tables, %I64u of %I64u bytes, %lu ranges\n",
                    Process, Process->GpuVaPageTableCount, Process->GpuVaPageTableBytes, Process->GpuVaPageTableBudget, Process->GpuVaRangeCount);
        }
        return NULL;
    }

    Table = (PDXGKRNL_GPUVA_PAGE_TABLE)ExAllocatePoolWithTag(
                NonPagedPool, sizeof(*Table), TAG_DXGK_GPUVA_PT);
    if (Table == NULL)
        return NULL;
    RtlZeroMemory(Table, sizeof(*Table));

    LowestAddress.QuadPart = 0;
    HighestAddress.QuadPart = Adapter->HighestAcceptableAddress.QuadPart != 0 ? Adapter->HighestAcceptableAddress.QuadPart : (LONGLONG)-1;
    /* The miniport's declared alignment is expressed as a boundary the table
     * must not cross, which is exactly the contiguous-allocator contract. */
    BoundaryAddress.QuadPart = GpuVaLevelDesc(Adapter, Level)->PageTableAlignmentInBytes > TableBytes
                                   ? (LONGLONG)GpuVaLevelDesc(Adapter, Level)->PageTableAlignmentInBytes
                                   : 0;
    /* Page-table cacheability is independent of ordinary allocation cache
     * coherency.  CachedPageTables is the KMD's explicit promise that its
     * walker observes cached CPU_VIRTUAL updates. */
    CacheType = Adapter->GpuMmuCaps.CachedPageTables ? MmCached : MmNonCached;
    Table->KernelVa = MmAllocateContiguousMemorySpecifyCache(TableBytes, LowestAddress, HighestAddress, BoundaryAddress, CacheType);
    if (Table->KernelVa == NULL)
    {
        ExFreePoolWithTag(Table, TAG_DXGK_GPUVA_PT);
        return NULL;
    }
    if (SegmentId == 0)
        RtlZeroMemory(Table->KernelVa, TableBytes);

    Table->Entries = (DXGK_PTE *)ExAllocatePoolWithTag(
                         NonPagedPool,
                         (SIZE_T)EntryCount * Halves * sizeof(*Table->Entries),
                         TAG_DXGK_GPUVA_PT);
    if (Table->Entries == NULL)
    {
        MmFreeContiguousMemorySpecifyCache(Table->KernelVa,
                                            TableBytes,
                                            CacheType);
        ExFreePoolWithTag(Table, TAG_DXGK_GPUVA_PT);
        return NULL;
    }
    RtlZeroMemory(Table->Entries,
                  (SIZE_T)EntryCount * Halves * sizeof(*Table->Entries));
    Table->Entries64KB = Halves == 2 ? Table->Entries + EntryCount : NULL;
    Table->Is64KTable = Is64KTable;

    if (Level > 0)
    {
        Table->Children = (PDXGKRNL_GPUVA_PAGE_TABLE *)ExAllocatePoolWithTag(
                    NonPagedPool,
                    (SIZE_T)EntryCount * sizeof(PDXGKRNL_GPUVA_PAGE_TABLE),
                    TAG_DXGK_GPUVA_PT);
        if (Table->Children == NULL)
        {
            ExFreePoolWithTag(Table->Entries, TAG_DXGK_GPUVA_PT);
            MmFreeContiguousMemorySpecifyCache(Table->KernelVa, TableBytes, CacheType);
            ExFreePoolWithTag(Table, TAG_DXGK_GPUVA_PT);
            return NULL;
        }
        RtlZeroMemory(Table->Children,
                      (SIZE_T)EntryCount * sizeof(PDXGKRNL_GPUVA_PAGE_TABLE));
    }

    Table->Bytes = TableBytes;
    Table->EntryCount = EntryCount;
    Table->Level = Level;
    Table->CoverageBase = CoverageBase;
    Table->CacheType = CacheType;
    Table->Physical = MmGetPhysicalAddress(Table->KernelVa);
    Table->InitialUpdatePending = TRUE;
    Table->Parent = Parent;
    Table->ParentIndex = ParentIndex;
    /* Place the implicit allocation in the miniport's declared segment once
     * GpuVaLock is released. The root DDI needs that physical placement. */
    Table->SegmentId = SegmentId;
    Table->SegmentOffset = 0;
    Table->SegmentMdl = NULL;
    Table->MiniportDeviceHandle = NULL;
    Table->PlacementPending = Table->SegmentId != 0;

    InsertTailList(&Process->GpuVaPageTableList, &Table->PageTableListEntry);
    Table->Index = Process->GpuVaPageTableCount;
    Process->GpuVaPageTableCount++;
    GpuVaQueueTable(Process, Table);
    Process->GpuVaPageTableBytes += Charge;
    return Table;
}

/*
 * GpuVaAllocPageTable
 * Allocate one software page table plus its tracking object and link it
 * on the process page-table list.  Caller MUST hold GpuVaLock.
 */
static PDXGKRNL_GPUVA_PAGE_TABLE
GpuVaAllocPageTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ ULONG Level,
    _In_ ULONGLONG CoverageBase,
    _In_opt_ PDXGKRNL_GPUVA_PAGE_TABLE Parent,
    _In_ ULONG ParentIndex)
{
    return GpuVaAllocTable(Process, Level, FALSE, CoverageBase, Parent, ParentIndex);
}

/*
 * GpuVaTableSegmentOffset
 * Address of the table relative to the segment it was placed in.
 *
 * Windows' SetPageTableInPde and GetPageDirectoryData pair the declared
 * segment ID with the VIDMM_PHYSICAL_ALLOC address. The SDK defines the
 * nonzero-segment DXGK_PTE and D3DGPU_PHYSICAL_ADDRESS value as an offset from
 * that segment; segment zero instead carries a system physical address.
 */
static ULONGLONG
GpuVaTableSegmentOffset(
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    if (Table->SegmentId == 0)
        return (ULONGLONG)Table->Physical.QuadPart;
    return Table->PlacementPending ? 0ULL : Table->SegmentOffset;
}

static VOID
GpuVaPointEntry(
    _Out_ DXGK_PTE *Entry,
    _In_opt_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ ULONGLONG PageSize)
{
    Entry->Flags = 0;
    Entry->PageTableAddress = 0;
    if (Table == NULL || Table->PlacementPending)
        return;
    Entry->Valid = 1;
    Entry->Segment = Table->SegmentId;
    Entry->PageTablePageSize = PageSize;
    Entry->PageTableAddress = GpuVaPteAddress(GpuVaTableSegmentOffset(Table));
}

static BOOLEAN
GpuVaSegmentHas64KPages(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SegmentId)
{
    if (SegmentId == 0 || Adapter->Segments == NULL || SegmentId > Adapter->SegmentCount)
        return FALSE;
    return (BOOLEAN)((PDXGKRNL_SEGMENT)Adapter->Segments)[SegmentId - 1].Flags.Use64KBPages;
}

/* Both halves of the level-1 entry of a leaf: only the tables that are used, or the large page itself. */
static BOOLEAN
GpuVaLinkDualLeaf(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Leaf)
{
    DXGK_PTE *Entry = &Leaf->Parent->Entries[Leaf->ParentIndex];
    DXGK_PTE *Entry64KB = &Leaf->Parent->Entries64KB[Leaf->ParentIndex];
    DXGK_PTE New, New64KB;
    BOOLEAN Changed;

    ASSERT(Leaf->Level == 0 && !Leaf->Is64KTable);
    ASSERT(Leaf->Slots64K == 0 || Leaf->Table64K != NULL);
    GpuVaPointEntry(&New, Leaf->Uses4K ? Leaf : NULL, DXGK_PTE_PAGE_TABLE_PAGE_4KB);
    GpuVaPointEntry(&New64KB, Leaf->Slots64K != 0 ? Leaf->Table64K : NULL, DXGK_PTE_PAGE_TABLE_PAGE_64KB);
    if (Leaf->LargePage)
    {
        BOOLEAN In64KHalf = GpuVaSegmentHas64KPages(Adapter, (ULONG)Leaf->Entries[0].Segment);
        DXGK_PTE *Large = In64KHalf ? &New64KB : &New;

        GpuVaPointEntry(In64KHalf ? &New : &New64KB, NULL, 0);
        *Large = Leaf->Entries[0];
        Large->LargePage = 1;
    }
    Changed = Entry->Flags != New.Flags || Entry->PageTableAddress != New.PageTableAddress ||
              Entry64KB->Flags != New64KB.Flags || Entry64KB->PageTableAddress != New64KB.PageTableAddress;
    *Entry = New;
    *Entry64KB = New64KB;
    return Changed;
}

/*
 * GpuVaLinkChildEntry
 * Write the parent entry that points at Child.  Caller MUST hold GpuVaLock.
 */
static VOID
GpuVaLinkChildEntry(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Parent,
    _In_ ULONG Index,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Child)
{
    ULONGLONG Address = GpuVaTableSegmentOffset(Child);

    if (Process->DualPageTables && Child->Level == 0)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Leaf = Child->Is64KTable ? Parent->Children[Index] : Child;

        ASSERT(Leaf != NULL && Leaf->Parent == Parent && Leaf->ParentIndex == Index);
        (VOID)GpuVaLinkDualLeaf(Process->Adapter, Leaf);
        return;
    }
    /* Windows preserves the miniport-declared page-table segment in the PDE
     * and writes the child allocation's offset within that segment. */
    Parent->Entries[Index].Flags = 0;
    Parent->Entries[Index].Valid =
        (Child->SegmentId != 0 && Child->PlacementPending) ? 0 : 1;
    Parent->Entries[Index].Segment = Child->SegmentId;
    Parent->Entries[Index].PageTablePageSize =
        (Child->Level == 0 && Child->Pages64K) ? DXGK_PTE_PAGE_TABLE_PAGE_64KB : DXGK_PTE_PAGE_TABLE_PAGE_4KB;
    Parent->Entries[Index].PageTableAddress =
        GpuVaPteAddress(Address);
}

static VOID
GpuVaMarkChunkPage(
    _Inout_ PDXGKRNL_GPUVA_PAGE_TABLE Leaf,
    _In_ ULONG Index,
    _In_ BOOLEAN Chunked)
{
    if (Index >= DXGKP_GPU_PAGES_PER_LEAF)
        return;
    Leaf->ChunkLarge[Index / 32] &= ~(1UL << (Index % 32));
    if (Chunked)
        Leaf->Chunk64K[Index / 32] |= 1UL << (Index % 32);
    else
        Leaf->Chunk64K[Index / 32] &= ~(1UL << (Index % 32));
}

/* Windows 11 picks the page size per allocation, from its segment, its alignment and its size. */
static VOID
GpuVaMarkAllocationPage(
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PAGE_TABLE Leaf,
    _In_ ULONG Index,
    _In_opt_ CONST DXGKVMM_ALLOCATION *Allocation,
    _In_ ULONG SegmentId)
{
    if (Allocation == NULL)
    {
        ASSERT(SegmentId == 0);
        GpuVaMarkChunkPage(Leaf, Index, FALSE);
        return;
    }
    if (!Process->DualPageTables || SegmentId == 0)
    {
        GpuVaMarkChunkPage(Leaf, Index, (BOOLEAN)(Allocation->SysMem64KBacking && Allocation->SystemMemory != NULL && SegmentId == 0));
        return;
    }
    ASSERT(Allocation->Alignment != 0);
    GpuVaMarkChunkPage(Leaf,
                       Index,
                       (BOOLEAN)(GpuVaSegmentHas64KPages(Process->Adapter, SegmentId) &&
                                 (Allocation->Alignment | Allocation->Size) % DXGKP_GPU_PAGE_64K == 0));
    if (Index < DXGKP_GPU_PAGES_PER_LEAF && Allocation->Alignment % DXGKP_GPU_LARGE_PAGE == 0)
        Leaf->ChunkLarge[Index / 32] |= 1UL << (Index % 32);
}

static BOOLEAN
GpuVaDualPte(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return (BOOLEAN)(Adapter->GpuMmuCapsValid && Adapter->GpuMmuCaps.DualPteSupported);
}

static BOOLEAN
GpuVaLeafHolds64KPages(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Leaf)
{
    BOOLEAN Any = FALSE;
    ULONG Slot;

    if (!Adapter->GpuMmuCapsValid ||
        !Adapter->GpuMmuCaps.SysMem64KBPageSupported ||
        Adapter->GpuMmuCaps.DualPteSupported ||
        Leaf->Level != 0 ||
        Leaf->EntryCount != DXGKP_GPU_PAGES_PER_LEAF ||
        Leaf->Bytes != Adapter->GpuMmuCaps.LeafPageTableSizeFor64KPagesInBytes ||
        GpuVaLevelShift(Adapter, 0) != PAGE_SHIFT)
    {
        return FALSE;
    }

    for (Slot = 0; Slot < DXGKP_GPU_PAGES_PER_LEAF; Slot += DXGKP_GPU_PAGES_PER_64K)
    {
        const DXGK_PTE *First = &Leaf->Entries[Slot];
        ULONG Page;

        if (!First->Valid)
        {
            for (Page = 1; Page < DXGKP_GPU_PAGES_PER_64K; Page++)
            {
                if (Leaf->Entries[Slot + Page].Flags != 0)
                    return FALSE;
            }
            if (First->Flags != 0)
                return FALSE;
            continue;
        }
        if (First->Zero || First->Segment != 0 ||
            (First->PageAddress & (DXGKP_GPU_PAGES_PER_64K - 1)) != 0 ||
            !(Leaf->Chunk64K[Slot / 32] & (1UL << (Slot % 32))))
        {
            return FALSE;
        }
        for (Page = 1; Page < DXGKP_GPU_PAGES_PER_64K; Page++)
        {
            const DXGK_PTE *Entry = &Leaf->Entries[Slot + Page];

            if (Entry->Flags == 0)
                continue;
            if (Entry->Flags != First->Flags ||
                Entry->PageAddress != First->PageAddress + Page ||
                !(Leaf->Chunk64K[(Slot + Page) / 32] & (1UL << ((Slot + Page) % 32))))
            {
                return FALSE;
            }
        }
        Any = TRUE;
    }
    return Any;
}

static NTSTATUS
GpuVaNotifyPageTableUpdate(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ ULONG StartIndex,
    _In_ ULONG Count,
    _In_ ULONGLONG FirstVirtualAddress);

static BOOLEAN
GpuVaDualPageTablesUsable(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG SegmentId;

    if (!GpuVaDualPte(Adapter) ||
        Adapter->GpuMmuCaps.LeafPageTableSizeFor64KPagesInBytes == 0 ||
        GpuVaLevelCount(Adapter) < 2 ||
        GpuVaEntriesPerTable(Adapter, 0) != DXGKP_GPU_PAGES_PER_LEAF ||
        GpuVaLevelShift(Adapter, 0) != PAGE_SHIFT)
    {
        return FALSE;
    }
    for (SegmentId = 1; SegmentId <= Adapter->SegmentCount; SegmentId++)
    {
        if (GpuVaSegmentHas64KPages(Adapter, SegmentId))
            return TRUE;
    }
    return FALSE;
}

/* Count pages that one entry can map: consecutive pages of a segment, or pages that all read zero. */
static BOOLEAN
GpuVaPagesAreOne(
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Leaf,
    _In_ ULONG Start,
    _In_ ULONG Count,
    _In_ CONST ULONG *Allowed)
{
    CONST DXGK_PTE *First = &Leaf->Entries[Start];
    ULONG Page;

    ASSERT(Start + Count <= Leaf->EntryCount);
    if (!First->Valid || (!First->Zero && First->PageAddress % Count != 0))
        return FALSE;
    for (Page = 0; Page < Count; Page++)
    {
        CONST DXGK_PTE *Entry = &Leaf->Entries[Start + Page];

        if (Entry->Flags != First->Flags || Entry->PageAddress != First->PageAddress + (First->Zero ? 0 : Page))
            return FALSE;
        if (!First->Zero && !(Allowed[(Start + Page) / 32] & (1UL << ((Start + Page) % 32))))
            return FALSE;
    }
    return TRUE;
}

/* An update names the driver protection once, so the pages of one entry must share it. */
static BOOLEAN
GpuVaHasOneProtection(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Start,
    _In_ ULONGLONG Size)
{
    PLIST_ENTRY Entry = GpuVaFirstRangeEntry(Process, Start);
    ULONGLONG DriverProtection = 0;
    BOOLEAN Found = FALSE;

    for (; Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        if (Range->GpuVirtualAddress >= Start + Size)
            break;
        if (!DxgkGpuVaCoreRangeIsUpdateSpan(Range->State == GpuVaStateMapped, Range->State == GpuVaStateReserved))
            continue;
        if (Found && Range->DriverProtection != DriverProtection)
            return FALSE;
        Found = TRUE;
        DriverProtection = Range->DriverProtection;
    }
    return TRUE;
}

/*
 * GpuVaChoosePageSizes
 * Decide which pages of a changed leaf the GPU reads as 64 KB pages or as
 * one large page, and queue what the decision changes.  Leaf->Entries stays
 * the 4 KB view of every page.  Caller MUST hold GpuVaLock.
 */
static VOID
GpuVaChoosePageSizes(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Leaf)
{
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    BOOLEAN OneProtection = GpuVaHasOneProtection(Process, Leaf->CoverageBase, DXGKP_GPU_LARGE_PAGE);
    ULONG Slot, Page;
    ULONG Last;

    ASSERT(Process->DualPageTables);
    ASSERT(Leaf->Level == 0 && !Leaf->Is64KTable && Leaf->Parent != NULL);
    ASSERT(Leaf->DirtyStartIndex < Leaf->DirtyEndIndex && Leaf->DirtyEndIndex <= DXGKP_GPU_PAGES_PER_LEAF);

    Last = (Leaf->DirtyEndIndex - 1) / DXGKP_GPU_PAGES_PER_64K;
    for (Slot = Leaf->DirtyStartIndex / DXGKP_GPU_PAGES_PER_64K; Slot <= Last; Slot++)
    {
        ULONG First = Slot * DXGKP_GPU_PAGES_PER_64K;
        ULONGLONG Address = Leaf->CoverageBase + (ULONGLONG)Slot * DXGKP_GPU_PAGE_64K;
        BOOLEAN Was64K = (Leaf->Slots64K & (1UL << Slot)) != 0;
        BOOLEAN Is64K = GpuVaPagesAreOne(Leaf, First, DXGKP_GPU_PAGES_PER_64K, Leaf->Chunk64K) &&
                        (OneProtection || GpuVaHasOneProtection(Process, Address, DXGKP_GPU_PAGE_64K));

        if (Is64K && Leaf->Table64K == NULL)
        {
            Leaf->Table64K = GpuVaAllocTable(Process, 0, TRUE, Leaf->CoverageBase, Leaf->Parent, Leaf->ParentIndex);
            Is64K = Leaf->Table64K != NULL;
        }
        if (!Is64K && !Was64K)
            continue;
        ASSERT(Leaf->Table64K != NULL);
        if (Is64K)
        {
            Leaf->Table64K->Entries[Slot] = Leaf->Entries[First];
            Leaf->Slots64K |= 1UL << Slot;
        }
        else
        {
            RtlZeroMemory(&Leaf->Table64K->Entries[Slot], sizeof(Leaf->Table64K->Entries[Slot]));
            Leaf->Slots64K &= ~(1UL << Slot);
        }
        (VOID)GpuVaNotifyPageTableUpdate(Process, Leaf->Table64K, Slot, 1, Address);
        if (Is64K != Was64K)
            (VOID)GpuVaNotifyPageTableUpdate(Process, Leaf, First, DXGKP_GPU_PAGES_PER_64K, Address);
    }

    Leaf->Uses4K = FALSE;
    for (Page = 0; Page < DXGKP_GPU_PAGES_PER_LEAF && !Leaf->Uses4K; Page++)
        Leaf->Uses4K = Leaf->Entries[Page].Flags != 0 && !(Leaf->Slots64K & (1UL << (Page / DXGKP_GPU_PAGES_PER_64K)));
    Leaf->LargePage = Adapter->GpuMmuCaps.LargePageSupported && OneProtection && !Leaf->Entries[0].Zero &&
                      GpuVaPagesAreOne(Leaf, 0, DXGKP_GPU_PAGES_PER_LEAF, Leaf->ChunkLarge);
    if (GpuVaLinkDualLeaf(Adapter, Leaf) || Leaf->LargePage)
        (VOID)GpuVaNotifyPageTableUpdate(Process, Leaf->Parent, Leaf->ParentIndex, 1, Leaf->CoverageBase);
}

/*
 * GpuVaPublishRootAddress
 * Republish the root address handed to DxgkDdiSetRootPageTable.
 * Caller MUST hold GpuVaLock.
 */
static VOID
GpuVaPublishRootAddress(
    _In_ PDXGKRNL_PROCESS Process)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Root =
        (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;

    if (Root == NULL)
        return;
    Process->RootPageTableAddress.SegmentId = Root->SegmentId;
    Process->RootPageTableAddress.SegmentOffset = GpuVaTableSegmentOffset(Root);
}

static VOID
GpuVaFreePageTable(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    BOOLEAN HostApertureMapped = Table->HostApertureRun.PageCount != 0;

    if (Table->FromPool)
    {
        ASSERT(Table->PagingVa != 0);
        GpuVaPoolFree(Adapter, Table->SegmentOffset, Table->Bytes);
    }
    else if (Table->SegmentId != 0 && !Table->PlacementPending)
    {
        DxgkVidMmUnmapPageTableHostAperture(Adapter, Table->SegmentId, &Table->HostApertureRun);
        DxgkVidMmUnmapPageTableSegment(Adapter,
                                       Table->MiniportDeviceHandle,
                                       Table->SegmentId,
                                       Table->SegmentOffset,
                                       Table->Bytes,
                                       (ULONGLONG)(ULONG_PTR)Table,
                                       Table->SegmentMdl);
    }
    if (Table->Children != NULL)
        ExFreePoolWithTag(Table->Children, TAG_DXGK_GPUVA_PT);
    ExFreePoolWithTag(Table->Entries, TAG_DXGK_GPUVA_PT);
    if (Table->ShadowVa != NULL)
    {
        if (!HostApertureMapped)
            MmUnmapIoSpace(Table->KernelVa, Table->Bytes);
        MmFreeContiguousMemorySpecifyCache(Table->ShadowVa, Table->Bytes, Table->CacheType);
    }
    else
    {
        MmFreeContiguousMemorySpecifyCache(Table->KernelVa, Table->Bytes, Table->CacheType);
    }
    ExFreePoolWithTag(Table, TAG_DXGK_GPUVA_PT);
}

/* The GPU may still write tables whose last update was given up */
static VOID
GpuVaRetirePageTables(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process)
{
    PAGED_CODE();
    ASSERT(Process->PageTableFenceId != 0);
    ExAcquireFastMutex(&Adapter->RetiredBackingLock);
    /* The driver stop empties the list once, after it has set this flag. */
    while (!Adapter->MiniportDeviceStopped && !IsListEmpty(&Process->GpuVaPageTableList))
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Table =
            CONTAINING_RECORD(RemoveHeadList(&Process->GpuVaPageTableList), DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry);

        Table->UnfinishedPagingFenceId = Process->PageTableFenceId;
        PushEntryList(&Adapter->RetiredPageTables, &Table->RetiredListEntry);
    }
    ExReleaseFastMutex(&Adapter->RetiredBackingLock);
}

VOID
DxgkGpuVaReapRetiredPageTables(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN Force)
{
    SINGLE_LIST_ENTRY Finished = {NULL};
    PSINGLE_LIST_ENTRY Previous;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ExAcquireFastMutex(&Adapter->RetiredBackingLock);
    Previous = &Adapter->RetiredPageTables;
    while (Previous->Next != NULL)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Table = CONTAINING_RECORD(Previous->Next, DXGKRNL_GPUVA_PAGE_TABLE, RetiredListEntry);

        if (Force || DxgkPagingFenceCompleted(Adapter, Table->UnfinishedPagingFenceId))
            PushEntryList(&Finished, PopEntryList(Previous));
        else
            Previous = Previous->Next;
    }
    ASSERT(!Force || Adapter->RetiredPageTables.Next == NULL);
    ExReleaseFastMutex(&Adapter->RetiredBackingLock);

    while (Finished.Next != NULL)
        GpuVaFreePageTable(Adapter, CONTAINING_RECORD(PopEntryList(&Finished), DXGKRNL_GPUVA_PAGE_TABLE, RetiredListEntry));
}

/*
 * GpuVaFreePageTables
 * Free every page table of the process and reset the root state.
 * Caller MUST hold GpuVaLock (or own the process exclusively at teardown).
 */
static VOID
GpuVaFreePageTables(
    _In_ PDXGKRNL_PROCESS Process)
{
    while (!IsListEmpty(&Process->GpuVaPageTableList))
    {
        GpuVaFreePageTable(Process->Adapter,
                           CONTAINING_RECORD(RemoveHeadList(&Process->GpuVaPageTableList), DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry));
    }
    Process->GpuVaPageTableCount = 0;
    Process->GpuVaPageTableBytes = 0;
    InitializeListHead(&Process->GpuVaChangedTableList);
    Process->GpuVaChangedTableCount = 0;
    Process->hRootPageTable = NULL;
    Process->RootPageTableEntries = 0;
    Process->RootPageTableProgrammed = FALSE;
    RtlZeroMemory(&Process->RootPageTableAddress,
                  sizeof(Process->RootPageTableAddress));
}

static BOOLEAN
GpuVaPagingProcessTablesCpuReachable(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Level;

    for (Level = 0; Level < GpuVaLevelCount(Adapter); ++Level)
    {
        if (!DxgkVidMmPageTableSegmentCpuReachable(Adapter, GpuVaLevelDesc(Adapter, Level)->PagingProcessPageTableSegmentId, TRUE))
            return FALSE;
    }
    return TRUE;
}

BOOLEAN
DxgkGpuVaCpuUpdatable(
    _In_opt_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Level;

    if (Adapter == NULL || !Adapter->GpuMmuCapsValid || !Adapter->PageTableLevelsValid)
        return FALSE;
    if (Adapter->GpuMmuCaps.PageTableUpdateMode == DXGK_PAGETABLEUPDATE_CPU_VIRTUAL)
        return TRUE;
    if (Adapter->GpuMmuCaps.PageTableUpdateMode == DXGK_PAGETABLEUPDATE_GPU_PHYSICAL)
        return Adapter->PagingProcessInitializing || InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) != 0;
    if (Adapter->GpuMmuCaps.PageTableUpdateMode != DXGK_PAGETABLEUPDATE_GPU_VIRTUAL)
        return FALSE;
    if (!GpuVaPagingProcessTablesCpuReachable(Adapter))
        return FALSE;
    if (Adapter->PageTablePools != NULL || Adapter->PagingProcessInitializing)
        return TRUE;
    for (Level = 0; Level < GpuVaLevelCount(Adapter); ++Level)
    {
        if (!DxgkVidMmPageTableSegmentCpuReachable(Adapter, GpuVaLevelDesc(Adapter, Level)->PageTableSegmentId, FALSE))
            return FALSE;
    }
    return TRUE;
}

/*
 * GpuVaEnsureRootPageTable
 * Allocate the root table on first use and publish it as the process root.
 * The CPU-visible tables ARE the authoritative page tables in CPU_VIRTUAL
 * mode, so the root counts as programmed from birth.
 * Caller MUST hold GpuVaLock.
 */
static NTSTATUS
GpuVaEnsureRootPageTable(
    _In_ PDXGKRNL_PROCESS Process)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Root;
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    ULONG RootLevel;
    ULONG RootEntries;
    SIZE_T ReportedSize;

    if (Process->hRootPageTable != NULL)
        return STATUS_SUCCESS;

    if (Adapter == NULL || !Adapter->GpuMmuCapsValid || !Adapter->PageTableLevelsValid)
        return STATUS_NOT_SUPPORTED;
    if (!DxgkGpuVaCpuUpdatable(Adapter))
        return STATUS_NOT_SUPPORTED;

    RootLevel = GpuVaLevelCount(Adapter) - 1;
    RootEntries = (ULONG)GpuVaEntriesPerTable(Adapter, RootLevel);
    ReportedSize = GpuVaTableBytes(Adapter, RootLevel);
    /* Only a two-level translation scheme has a resizable root. */
    if (GpuVaLevelCount(Adapter) == 2)
        ReportedSize = DxgkGpuVaGetRootPageTableSize(Adapter, RootEntries, 0);
    if (ReportedSize != GpuVaTableBytes(Adapter, RootLevel))
    {
        DPRINT1("DxgkGpuVa: root table size %Iu disagrees with level descriptor %u\n", ReportedSize, GpuVaTableBytes(Adapter, RootLevel));
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Process->DualPageTables = GpuVaDualPageTablesUsable(Adapter);
    Root = GpuVaAllocPageTable(Process, RootLevel, 0, NULL, 0);
    if (Root == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Process->hRootPageTable = (HANDLE)Root;
    GpuVaPublishRootAddress(Process);
    Process->RootPageTableEntries = RootEntries;
    Process->RootPageTableProgrammed = TRUE;
    return STATUS_SUCCESS;
}

/*
 * GpuVaNotifyPageTableUpdate
 *
 * Records that a span of the process's page tables changed.  The description
 * to the miniport is a paging submission and therefore PASSIVE_LEVEL work, so
 * it is deferred to DxgkGpuVaFlushPageTableUpdates once GpuVaLock is dropped;
 * until then dxgkrnl's CPU-written tables remain authoritative, which is what
 * DXGK_PAGETABLEUPDATE_CPU_VIRTUAL means.
 *
 * Caller MUST hold GpuVaLock.
 */
static NTSTATUS
GpuVaNotifyPageTableUpdate(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ ULONG StartIndex,
    _In_ ULONG Count,
    _In_ ULONGLONG FirstVirtualAddress)
{
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    ULONGLONG Coverage;

    if (Adapter == NULL || Count == 0 || Table == NULL)
        return STATUS_INVALID_PARAMETER;
    if (StartIndex >= Table->EntryCount || Count > Table->EntryCount - StartIndex)
        return STATUS_INVALID_PARAMETER;
    if (!DxgkPagingOperationSupported(Adapter, DxgkPagingOpUpdatePageTable))
        return STATUS_SUCCESS;

    Coverage = (ULONGLONG)Count << GpuVaTableShift(Adapter, Table);
    if (Coverage == 0 || FirstVirtualAddress > MAXULONGLONG - Coverage)
        return STATUS_INTEGER_OVERFLOW;
    if (Table->DirtyEndIndex == 0)
    {
        Table->DirtyStartIndex = StartIndex;
        Table->DirtyEndIndex = StartIndex + Count;
    }
    else
    {
        if (StartIndex < Table->DirtyStartIndex)
            Table->DirtyStartIndex = StartIndex;
        if (StartIndex + Count > Table->DirtyEndIndex)
            Table->DirtyEndIndex = StartIndex + Count;
    }
    GpuVaQueueTable(Process, Table);
    InterlockedIncrement(&Process->PageTableUpdateSequence);
    if (!Process->PageTableUpdatePending)
    {
        Process->PageTableUpdatePending = TRUE;
        Process->PageTableUpdateStart = FirstVirtualAddress;
        Process->PageTableUpdateEnd = FirstVirtualAddress + Coverage;
    }
    else
    {
        if (FirstVirtualAddress < Process->PageTableUpdateStart)
            Process->PageTableUpdateStart = FirstVirtualAddress;
        if (FirstVirtualAddress + Coverage > Process->PageTableUpdateEnd)
            Process->PageTableUpdateEnd = FirstVirtualAddress + Coverage;
    }
    return STATUS_SUCCESS;
}

static VOID
GpuVaRequeuePageTableUpdate(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Start,
    _In_ D3DGPU_VIRTUAL_ADDRESS End)
{
    ExAcquireFastMutex(&Process->GpuVaLock);
    InterlockedIncrement(&Process->PageTableUpdateSequence);
    if (!Process->PageTableUpdatePending)
    {
        Process->PageTableUpdatePending = TRUE;
        Process->PageTableUpdateStart = Start;
        Process->PageTableUpdateEnd = End;
    }
    else
    {
        if (Start < Process->PageTableUpdateStart)
            Process->PageTableUpdateStart = Start;
        if (End > Process->PageTableUpdateEnd)
            Process->PageTableUpdateEnd = End;
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
}

static NTSTATUS
GpuVaAppendPagingOperation(
    _Inout_ PDXGKRNL_PAGING_OP *Operations,
    _Inout_ PULONG OperationCount,
    _Inout_ PULONG OperationCapacity,
    _In_ CONST DXGKRNL_PAGING_OP *Operation)
{
    PDXGKRNL_PAGING_OP NewOperations;
    ULONG NewCapacity;

    if (Operations == NULL || OperationCount == NULL ||
        OperationCapacity == NULL || Operation == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (*OperationCount == *OperationCapacity)
    {
        if (*OperationCapacity == 0)
            NewCapacity = 16;
        else if (*OperationCapacity > MAXULONG / 2)
            return STATUS_INTEGER_OVERFLOW;
        else
            NewCapacity = *OperationCapacity * 2;
        if ((SIZE_T)NewCapacity > MAXULONG_PTR / sizeof(**Operations))
            return STATUS_INTEGER_OVERFLOW;
        NewOperations = ExAllocatePoolWithTag(
                            NonPagedPool,
                            (SIZE_T)NewCapacity * sizeof(*NewOperations),
                            TAG_DXGK_GPUVA_PT);
        if (NewOperations == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        if (*OperationCount != 0)
        {
            RtlCopyMemory(NewOperations,
                          *Operations,
                          (SIZE_T)*OperationCount * sizeof(*NewOperations));
        }
        if (*Operations != NULL)
            ExFreePoolWithTag(*Operations, TAG_DXGK_GPUVA_PT);
        *Operations = NewOperations;
        *OperationCapacity = NewCapacity;
    }
    (*Operations)[(*OperationCount)++] = *Operation;
    return STATUS_SUCCESS;
}

BOOLEAN
DxgkGpuVaWaitForKmdResetBoundary(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE SubmissionDevice)
{
    PVOID CurrentThread;
    NTSTATUS WaitStatus;
    BOOLEAN AdmissionReopened;

    PAGED_CODE();

    if (Adapter == NULL ||
        Adapter->State != DxgkAdapterStateStarted ||
        InterlockedCompareExchange(&Adapter->MiniportCallbacksValid, 0, 0) == 0 ||
        InterlockedCompareExchange(&Adapter->KmdCallsBlocked, 0, 0) == 0 ||
        (SubmissionDevice != NULL &&
         InterlockedCompareExchange(&SubmissionDevice->Destroying, 0, 0) != 0))
    {
        return FALSE;
    }

    CurrentThread = PsGetCurrentThread();
    if (Adapter->KmdExclusiveOwnerThread == CurrentThread ||
        Adapter->KmdTransactionOwnerThread == CurrentThread)
    {
        return FALSE;
    }

    /*
     * Native GPU-VA entry points wait at the adapter shared-access boundary
     * while reset owns it.  KmdCallsBlocked is our equivalent admission edge:
     * wait for its exclusive owner, then retry only if that owner reopened the
     * started adapter.  A stop or failed reset releases the mutex without
     * reopening admission and therefore remains a terminal failure.
     */
    DXGKRNL_WARN("DxgkGpuVa: waiting for KMD reset boundary before retrying "
                 "page-table work\n");
    WaitStatus = KeWaitForSingleObject(&Adapter->KmdExclusiveMutex,
                                       Executive,
                                       KernelMode,
                                       FALSE,
                                       NULL);
    if (!NT_SUCCESS(WaitStatus))
        return FALSE;

    AdmissionReopened =
        Adapter->State == DxgkAdapterStateStarted &&
        InterlockedCompareExchange(&Adapter->MiniportCallbacksValid, 0, 0) != 0 &&
        InterlockedCompareExchange(&Adapter->KmdCallsBlocked, 0, 0) == 0 &&
        (SubmissionDevice == NULL ||
         InterlockedCompareExchange(&SubmissionDevice->Destroying, 0, 0) == 0);
    KeReleaseMutex(&Adapter->KmdExclusiveMutex, FALSE);
    DXGKRNL_WARN("DxgkGpuVa: KMD reset boundary completed; admission %s\n",
                 AdmissionReopened ? "reopened" : "closed");
    return AdmissionReopened;
}

static BOOLEAN
DxgkpWaitOutKmdReset(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device)
{
    LARGE_INTEGER Slice;
    NTSTATUS WaitStatus;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Adapter->KmdExclusiveOwnerThread != PsGetCurrentThread());
    ASSERT(Adapter->KmdTransactionOwnerThread != PsGetCurrentThread());
    if (Adapter->State != DxgkAdapterStateStarted ||
        InterlockedCompareExchange(&Adapter->MiniportCallbacksValid, 0, 0) == 0 ||
        InterlockedCompareExchange(&Adapter->DeviceFailed, 0, 0) != 0 ||
        InterlockedCompareExchange(&Adapter->RundownStarted, 0, 0) != 0 ||
        InterlockedCompareExchange(&Adapter->RemoveRundownStarted, 0, 0) != 0 ||
        (Device != NULL && InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0) ||
        PsIsThreadTerminating(PsGetCurrentThread()))
    {
        return FALSE;
    }
    if (InterlockedCompareExchange(&Adapter->KmdCallsBlocked, 0, 0) == 0)
        return TRUE;
    Slice.QuadPart = -(LONGLONG)(10 * 1000 * 10);
    WaitStatus = KeWaitForSingleObject(&Adapter->KmdExclusiveMutex, Executive, KernelMode, FALSE, &Slice);
    if (WaitStatus == STATUS_SUCCESS || WaitStatus == STATUS_ABANDONED)
    {
        BOOLEAN StillBlocked = InterlockedCompareExchange(&Adapter->KmdCallsBlocked, 0, 0) != 0;

        KeReleaseMutex(&Adapter->KmdExclusiveMutex, FALSE);
        if (StillBlocked)
            KeDelayExecutionThread(KernelMode, FALSE, &Slice);
    }
    return TRUE;
}

BOOLEAN
DxgkWaitOutKmdReset(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device)
{
    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Device == NULL || Device->Adapter == Adapter);
    return DxgkpWaitOutKmdReset(Adapter, Device);
}

BOOLEAN
DxgkBeginKmdTransactionAcrossReset(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device)
{
    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Device == NULL || Device->Adapter == Adapter);
    while (!DxgkBeginKmdTransactionPastMonitorPower(Adapter))
    {
        if (!DxgkpWaitOutKmdReset(Adapter, Device))
            return FALSE;
    }
    ASSERT(Adapter->KmdTransactionOwnerThread == PsGetCurrentThread());
    return TRUE;
}

BOOLEAN
DxgkAcquireMiniportCallbackAcrossReset(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device)
{
    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Device == NULL || Device->Adapter == Adapter);
    while (!DxgkAcquireMiniportCallback(Adapter))
    {
        if (!DxgkpWaitOutKmdReset(Adapter, Device))
            return FALSE;
    }
    return TRUE;
}

static NTSTATUS
GpuVaExecutePageTableBatch(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_PROCESS HeldProcess,
    _In_reads_(OperationCount) CONST DXGKRNL_PAGING_OP *Operations,
    _In_ ULONG OperationCount,
    _Inout_opt_ PDXGK_GPUVA_FLUSH_SIGNAL Signal,
    _Inout_ PULONG QueuedFenceId,
    _Inout_ PBOOLEAN TransactionHeld)
{
    PDXGKRNL_SEGMENT Segments = (PDXGKRNL_SEGMENT)Adapter->Segments;
    CONST DXGKRNL_PAGING_OP *Flush = NULL;
    PDXGKRNL_PAGING_OP Chunk;
    ULONG UpdateCount = OperationCount;
    ULONG ChunkLimit = PAGE_SIZE;
    ULONG ChunkFenceId;
    ULONG FenceId = 0;
    ULONG Index;
    D3DKMT_HANDLE SyncObject = Signal != NULL ? Signal->SyncObject : 0;
    ULONGLONG FenceValue = 0;
    BOOLEAN SignalQueued;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(*TransactionHeld);
    ASSERT(Signal == NULL || (Signal->SyncObject != 0 && Signal->FenceValue == 0));
    ASSERT(Adapter->KmdTransactionOwnerThread == PsGetCurrentThread());

    if (Segments != NULL && Adapter->SegmentCount != 0 && Segments[0].PagingBufferSize > PAGE_SIZE)
        ChunkLimit = Segments[0].PagingBufferSize;
    ChunkLimit = ChunkLimit / PAGE_SIZE > 1 ? ChunkLimit / PAGE_SIZE - 1 : 1;
    if (OperationCount != 0 && Operations[OperationCount - 1].Type == DxgkPagingOpFlushTlb)
    {
        Flush = &Operations[OperationCount - 1];
        UpdateCount--;
    }

    /* Page-table maintenance belongs to VidMm, not the client work ledger.
     * A client fault must reject its rendering while still allowing the OS
     * to invalidate its mappings before releasing their backing pages. The
     * caller retains the process, tables and bindings until the paging fence
     * retires; the packet uses the adapter's paging system context. */
    if (Signal != NULL)
        FenceValue = (ULONGLONG)InterlockedCompareExchange64(Signal->Counter, 0, 0) + 1;
    if (UpdateCount <= ChunkLimit)
    {
        Status = DxgkPagingExecuteBatch(Adapter,
                                        NULL,
                                        Operations,
                                        OperationCount,
                                        NULL,
                                        0,
                                        SyncObject,
                                        FenceValue,
                                        Signal != NULL ? Signal->Device : NULL,
                                        &FenceId,
                                        NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        SignalQueued = FenceId != 0;
    }
    else
    {
        Chunk = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)(ChunkLimit + 1) * sizeof(*Chunk), TAG_DXGK_GPUVA_PT);
        if (Chunk == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        SignalQueued = FALSE;
        for (Index = 0; Index < UpdateCount; Index += ChunkLimit)
        {
            ULONG Count = min(ChunkLimit, UpdateCount - Index);
            BOOLEAN Last = Index + Count == UpdateCount;

            RtlCopyMemory(Chunk, &Operations[Index], (SIZE_T)Count * sizeof(*Chunk));
            if (Flush != NULL)
                Chunk[Count++] = *Flush;
            Status = DxgkPagingExecuteBatch(Adapter,
                                            NULL,
                                            Chunk,
                                            Count,
                                            NULL,
                                            0,
                                            Last ? SyncObject : 0,
                                            Last ? FenceValue : 0,
                                            Last && Signal != NULL ? Signal->Device : NULL,
                                            &ChunkFenceId,
                                            NULL);
            if (!NT_SUCCESS(Status))
                break;
            SignalQueued = ChunkFenceId != 0;
            if (SignalQueued)
                FenceId = ChunkFenceId;
        }

        ExFreePoolWithTag(Chunk, TAG_DXGK_GPUVA_PT);
        if (!NT_SUCCESS(Status))
        {
            if (FenceId != 0)
            {
                if (HeldProcess != NULL)
                    VidSchOpenAddressSpaceEngine(Adapter, HeldProcess, DxgkpPagingNode(Adapter, Operations[0].NodeOrdinal));
                DxgkEndKmdTransaction(Adapter);
                *TransactionHeld = FALSE;
                if (!NT_SUCCESS(DxgkPagingWaitForFence(Adapter, FenceId, GPUVA_PAGING_SYNC_TIMEOUT_MS)))
                    *QueuedFenceId = FenceId;
            }
            return Status;
        }
    }

    if (HeldProcess != NULL)
        VidSchOpenAddressSpaceEngine(Adapter, HeldProcess, DxgkpPagingNode(Adapter, Operations[0].NodeOrdinal));
    if (Signal != NULL && SignalQueued)
    {
        /* The caller hands out the fence value. The transaction stays held, so a
         * reset cannot mark the tables lost before the flush has finished with them. */
        (VOID)InterlockedIncrement64(Signal->Counter);
        Signal->FenceValue = FenceValue;
        *QueuedFenceId = FenceId;
        InterlockedExchange(&Adapter->QueuedPageTableFenceId, (LONG)FenceId);
        return STATUS_SUCCESS;
    }

    /* No more miniport calls until PageTableFlushMutex is released. A caller
     * waiting for this flush may already own the KMD transaction. Drop our
     * admission reference before the fence wait so reset can recover a stalled
     * packet when there is no enclosing miniport callback. */
    DxgkEndKmdTransaction(Adapter);
    *TransactionHeld = FALSE;
    Status = DxgkPagingWaitForFence(Adapter, FenceId, GPUVA_PAGING_SYNC_TIMEOUT_MS);
    if (!NT_SUCCESS(Status))
        *QueuedFenceId = FenceId;
    return Status;
}

/* After its initialization the paging process changes its own tables with the GPU too, so each of them needs an address there. */
static BOOLEAN
GpuVaTableNeedsPagingVa(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    return Process->PagingProcess &&
           Adapter->GpuMmuCaps.PageTableUpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL &&
           (Adapter->PagingProcessInitializing || InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) != 0) &&
           !Table->PlacementPending &&
           Table->PagingVa == 0;
}

static NTSTATUS
GpuVaMapPagingProcessTable(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Out_ PBOOLEAN Mapped)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table;
    D3DGPU_VIRTUAL_ADDRESS PagingVa;
    ULONGLONG SegmentOffset = 0;
    ULONGLONG Bytes = 0;
    ULONG SegmentId = 0;
    NTSTATUS Status;

    PAGED_CODE();
    *Mapped = FALSE;
    if (!Process->PagingProcess)
        return STATUS_SUCCESS;

    ExAcquireFastMutex(&Process->GpuVaLock);
    for (Table = GpuVaNextTable(Process, TRUE, NULL); Table != NULL && !GpuVaTableNeedsPagingVa(Adapter, Process, Table); Table = GpuVaNextTable(Process, TRUE, Table)) ;
    if (Table != NULL)
    {
        SegmentId = Table->SegmentId;
        SegmentOffset = GpuVaTableSegmentOffset(Table);
        Bytes = ROUND_TO_PAGES((ULONGLONG)Table->Bytes);
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
    if (Table == NULL)
        return STATUS_SUCCESS;

    Status = GpuVaMapSegmentWindow(Process, SegmentId, SegmentOffset, Bytes, GpuVaAlignUp(Bytes, GPUVA_RESERVATION_ALIGNMENT), FALSE, &PagingVa);
    if (!NT_SUCCESS(Status))
        return Status;
    ExAcquireFastMutex(&Process->GpuVaLock);
    ASSERT(Table->PagingVa == 0);
    ASSERT(!Table->FromPool);
    Table->PagingVa = PagingVa;
    ExReleaseFastMutex(&Process->GpuVaLock);
    *Mapped = TRUE;
    return STATUS_SUCCESS;
}

/*
 * DxgkGpuVaPlacePendingPageTables
 *
 * Give every page table allocated since the last call its placement in the
 * segment the miniport declared for that level.  A page table is an implicit
 * VidMm allocation: the GPU walker reaches it through the declared segment,
 * so until the placement exists the parent entry has no address to point at
 * and the root has none to publish.
 *
 * Placing a table is a paging submission, so it cannot happen where tables
 * are allocated (under GpuVaLock, at APC_LEVEL).  Page tables are only
 * destroyed at process teardown and the caller owns the process, so dropping
 * the lock around each placement cannot free the table underneath it.
 *
 * IRQL: PASSIVE_LEVEL, PageTableFlushMutex held, GpuVaLock NOT held.
 */
NTSTATUS
DxgkGpuVaPlacePendingPageTables(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ HANDLE MiniportDeviceHandle)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Adapter == NULL || Process == NULL || MiniportDeviceHandle == NULL)
        return STATUS_INVALID_PARAMETER;

    for (;;)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Table = NULL;
        ULONG SegmentId;
        ULONG Bytes;
        ULONG Alignment;
        PVOID KernelVa;
        PVOID LocalVa;
        D3DGPU_VIRTUAL_ADDRESS PagingVa;
        ULONGLONG SegmentOffset = 0;
        PMDL Mdl = NULL;
        DXGKVMM_HOST_APERTURE_RUN Run;
        BOOLEAN CpuAccess;

        ExAcquireFastMutex(&Process->GpuVaLock);
        do
        {
            Table = GpuVaNextTable(Process, FALSE, Table);
        } while (Table != NULL && !Table->PlacementPending);
        if (Table == NULL)
        {
            BOOLEAN Mapped;

            ExReleaseFastMutex(&Process->GpuVaLock);
            /* The address of one table can need another table. */
            Status = GpuVaMapPagingProcessTable(Adapter, Process, &Mapped);
            if (!NT_SUCCESS(Status) || !Mapped)
                break;
            continue;
        }
        SegmentId = Table->SegmentId;
        Bytes = Table->Bytes;
        KernelVa = Table->KernelVa;
        Alignment = GpuVaLevelDesc(Adapter, Table->Level)->PageTableAlignmentInBytes;
        ExReleaseFastMutex(&Process->GpuVaLock);

        LocalVa = NULL;
        PagingVa = 0;
        RtlZeroMemory(&Run, sizeof(Run));
        CpuAccess = DxgkGpuVaCoreTableNeedsCpuMapping(Adapter->GpuMmuCaps.PageTableUpdateMode,
                                                      Adapter->PagingSystemDevice != NULL &&
                                                      Adapter->PagingSystemDevice->ProcessRecord == Process);
        Status = STATUS_NOT_FOUND;
        if (GpuVaPageTablesGpuWritten(Adapter, Process) &&
            SegmentId == Adapter->PageTablePoolSegmentId)
        {
            Status = GpuVaPoolAllocate(Adapter, Bytes, Alignment, &SegmentOffset, &PagingVa);
            if (Status == STATUS_DEVICE_BUSY)
                return Status;
        }
        if (!NT_SUCCESS(Status))
        {
            Status = DxgkVidMmPlaceLocalPageTable(Adapter,
                                                  SegmentId,
                                                  Bytes,
                                                  Alignment,
                                                  (ULONGLONG)(ULONG_PTR)Table,
                                                  CpuAccess,
                                                  &SegmentOffset,
                                                  &LocalVa,
                                                  &Run);
        }
        if (Status == STATUS_NOT_SUPPORTED)
        {
            RtlZeroMemory(KernelVa, Bytes);
            Status = DxgkVidMmMapPageTableSegment(Adapter,
                                                  MiniportDeviceHandle,
                                                  SegmentId,
                                                  KernelVa,
                                                  Bytes,
                                                  Alignment,
                                                  (ULONGLONG)(ULONG_PTR)Table,
                                                  &SegmentOffset,
                                                  &Mdl);
        }
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("DxgkGpuVa: page table level %lu placement in segment %lu failed 0x%08lX\n",
                        Table->Level, SegmentId, Status);
            return Status;
        }
        if (LocalVa != NULL)
            RtlFillMemoryUlong(LocalVa, Bytes, 0);
        ExAcquireFastMutex(&Process->GpuVaLock);
        if (LocalVa != NULL)
        {
            Table->ShadowVa = Table->KernelVa;
            Table->KernelVa = LocalVa;
        }
        Table->SegmentOffset = SegmentOffset;
        Table->SegmentMdl = Mdl;
        Table->HostApertureRun = Run;
        Table->MiniportDeviceHandle = MiniportDeviceHandle;
        Table->PagingVa = PagingVa;
        Table->FromPool = PagingVa != 0;
        Table->PlacementPending = FALSE;
        GpuVaSettleTable(Process, Table);
        if (Table->Parent != NULL)
        {
            GpuVaLinkChildEntry(Process, Table->Parent, Table->ParentIndex, Table);
            (VOID)GpuVaNotifyPageTableUpdate(Process,
                                             Table->Parent,
                                             Table->ParentIndex,
                                             1,
                                             Table->CoverageBase);
        }
        else if ((HANDLE)Table == Process->hRootPageTable)
        {
            GpuVaPublishRootAddress(Process);
        }
        ExReleaseFastMutex(&Process->GpuVaLock);
    }

    return Status;
}

static NTSTATUS
GpuVaBeginFlush(
    _In_ PDXGKRNL_PROCESS Process)
{
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    LARGE_INTEGER NoWait;
    NTSTATUS Status;

    PAGED_CODE();
    NoWait.QuadPart = 0;
    for (;;)
    {
        if (!DxgkBeginKmdTransaction(Adapter))
            return STATUS_DELETE_PENDING;
        ASSERT(Adapter->KmdTransactionDepth > 0);
        Status = KeWaitForSingleObject(&Process->PageTableFlushMutex,
                                       Executive,
                                       KernelMode,
                                       FALSE,
                                       Adapter->KmdTransactionDepth == 1 ? &NoWait : NULL);
        if (Status != STATUS_TIMEOUT)
            break;

        DxgkEndKmdTransaction(Adapter);
        Status = KeWaitForSingleObject(&Process->PageTableFlushMutex,
                                       Executive,
                                       KernelMode,
                                       FALSE,
                                       NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        KeReleaseMutex(&Process->PageTableFlushMutex, FALSE);
    }
    if (!NT_SUCCESS(Status))
        DxgkEndKmdTransaction(Adapter);
    return Status;
}

static NTSTATUS
GpuVaHoldAddressSpace(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PROCESS Process,
    _In_ BOOLEAN PagingProcessInit,
    _Inout_ PBOOLEAN Held)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Process != NULL);
    ASSERT(Held != NULL);
    if (*Held ||
        PagingProcessInit ||
        !Adapter->GpuMmuCapsValid ||
        !Adapter->GpuMmuCaps.PageTableUpdateRequireAddressSpaceIdle ||
        (Adapter->PagingSystemDevice != NULL && Adapter->PagingSystemDevice->ProcessRecord == Process))
    {
        return STATUS_SUCCESS;
    }

    Status = VidSchIdleAddressSpace(Adapter, Process);
    *Held = NT_SUCCESS(Status);
    return Status;
}

static VOID
GpuVaDescribeTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ HANDLE PagingMiniportDevice,
    _In_ BOOLEAN PagingProcessInit,
    _In_ BOOLEAN InitialUpdate,
    _Out_ PDXGKRNL_PAGING_OP Op)
{
    /* A new table of the paging process is initialized with the CPU: its address there can depend on its own entries. */
    BOOLEAN HasPagingVa = (BOOLEAN)(Table->PagingVa != 0 && !(Process->PagingProcess && InitialUpdate));

    RtlZeroMemory(Op, sizeof(*Op));
    Op->Type = DxgkPagingOpUpdatePageTable;
    Op->hMiniportDevice = PagingMiniportDevice;
    Op->hMiniportProcess = Process->hMiniportProcess;
    Op->PageTableLevel = Table->Level;
    Op->Use64KBPages = Table->Is64KTable;
    Op->UpdateMode = (DXGK_PAGETABLEUPDATEMODE)DxgkGpuVaCoreTableUpdateMode(Process->Adapter->GpuMmuCaps.PageTableUpdateMode,
                                                                            HasPagingVa,
                                                                            PagingProcessInit);
    if (Op->UpdateMode == DXGK_PAGETABLEUPDATE_GPU_PHYSICAL)
    {
        Op->PageTableAddress.GpuPhysical.SegmentId = Table->SegmentId;
        Op->PageTableAddress.GpuPhysical.SegmentOffset =
            Table->SegmentId != 0 ? Table->SegmentOffset : (ULONGLONG)Table->Physical.QuadPart;
    }
    else if (Op->UpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL)
    {
        Op->PageTableAddress.GpuVirtual = Table->PagingVa;
    }
    else
    {
        Op->PageTableAddress.CpuVirtual = Table->KernelVa;
    }
}

static BOOLEAN
GpuVaSnapshotEntryIsLarge(
    _In_ CONST DXGKP_GPUVA_TABLE_SNAPSHOT *Snapshot,
    _In_ ULONG Index)
{
    return Snapshot->Entries[Index].LargePage || (Snapshot->Entries64KB != NULL && Snapshot->Entries64KB[Index].LargePage);
}

static BOOLEAN
GpuVaSnapshotHasLargePage(
    _In_ CONST DXGKP_GPUVA_TABLE_SNAPSHOT *Snapshot)
{
    ULONG Index;

    if (Snapshot->Table->Entries64KB == NULL)
        return FALSE;
    for (Index = 0; Index < Snapshot->EndIndex - Snapshot->StartIndex; Index++)
    {
        if (GpuVaSnapshotEntryIsLarge(Snapshot, Index))
            return TRUE;
    }
    return FALSE;
}

/* Entries that map pages, one operation per allocation. An entry belongs to the allocation at its first page. */
static NTSTATUS
GpuVaAppendMappedEntries(
    _In_ CONST DXGKP_GPUVA_TABLE_SNAPSHOT *Snapshot,
    _In_ ULONG First,
    _In_ ULONG Count,
    _In_ ULONGLONG EntryCoverage,
    _In_ PDXGKP_GPUVA_MAP_SPAN Spans,
    _In_ ULONG SpanCount,
    _In_ CONST DXGKRNL_PAGING_OP *Template,
    _Inout_ PDXGKRNL_PAGING_OP *Operations,
    _Inout_ PULONG OperationCount,
    _Inout_ PULONG OperationCapacity)
{
    ULONGLONG Base = Snapshot->Table->CoverageBase + (ULONGLONG)(Snapshot->StartIndex + First) * EntryCoverage;
    ULONGLONG Limit = Base + (ULONGLONG)Count * EntryCoverage;
    ULONGLONG Cursor = Base;
    ULONG SpanIndex = 0;

    while (Cursor < Limit)
    {
        DXGKRNL_PAGING_OP Op = *Template;
        PDXGKP_GPUVA_MAP_SPAN Span;
        ULONGLONG PieceEnd;
        ULONG Covering;
        ULONG PieceFirst;
        ULONG PieceLimit;
        NTSTATUS Status;

        if (!DxgkGpuVaCoreNextMapPiece(Spans, SpanCount, sizeof(*Spans), Cursor, Limit, &SpanIndex, &PieceEnd, &Covering))
            return STATUS_DATA_ERROR;
        PieceFirst = (ULONG)((Cursor - Base + EntryCoverage - 1) / EntryCoverage);
        PieceLimit = (ULONG)((PieceEnd - Base + EntryCoverage - 1) / EntryCoverage);
        Cursor = PieceEnd;
        if (PieceFirst >= PieceLimit)
            continue;
        Span = Covering != MAXULONG ? &Spans[Covering] : NULL;
        Op.PageTableEntries = Snapshot->Entries + First + PieceFirst;
        Op.PageTableEntries64KB = Snapshot->Entries64KB != NULL ? Snapshot->Entries64KB + First + PieceFirst : NULL;
        Op.StartIndex = Snapshot->StartIndex + First + PieceFirst;
        Op.NumPageTableEntries = PieceLimit - PieceFirst;
        Op.StartVirtualAddress = Base + (ULONGLONG)PieceFirst * EntryCoverage;
        if (Span != NULL)
        {
            Op.hMiniportAllocation = Span->MiniportHandle;
            Op.AllocationOffsetInBytes = Span->MiniportHandle != NULL ? Span->AllocationOffset + (Op.StartVirtualAddress - Span->Start) : 0;
            Op.DriverProtection = Span->DriverProtection;
        }
        Status = GpuVaAppendPagingOperation(Operations, OperationCount, OperationCapacity, &Op);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

typedef enum _DXGKP_GPUVA_UPDATE_PASS
{
    GpuVaPassLeafMapped,
    GpuVaPassLeafCleared,
    GpuVaPassDirectories,
} DXGKP_GPUVA_UPDATE_PASS;

static NTSTATUS
GpuVaAppendDualTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ HANDLE PagingMiniportDevice,
    _In_ BOOLEAN PagingProcessInit,
    _In_ CONST DXGKP_GPUVA_TABLE_SNAPSHOT *Snapshot,
    _In_ DXGKP_GPUVA_UPDATE_PASS Pass,
    _In_ PDXGKP_GPUVA_MAP_SPAN Spans,
    _In_ ULONG SpanCount,
    _In_ DXGK_PTE *ZeroPte,
    _Inout_ PDXGKRNL_PAGING_OP *Operations,
    _Inout_ PULONG OperationCount,
    _Inout_ PULONG OperationCapacity)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table = Snapshot->Table;
    ULONGLONG EntryCoverage = 1ULL << GpuVaTableShift(Process->Adapter, Table);
    ULONG Count = Snapshot->EndIndex - Snapshot->StartIndex;
    ULONG First = 0;
    ULONG Run;
    DXGKRNL_PAGING_OP Template;
    DXGKRNL_PAGING_OP Op;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT((Table->Level == 0) == (Pass != GpuVaPassDirectories));
    GpuVaDescribeTable(Process, Table, PagingMiniportDevice, PagingProcessInit, Snapshot->InitialUpdatePending, &Template);
    if (Snapshot->InitialUpdatePending)
    {
        if (Pass == GpuVaPassLeafCleared)
            return STATUS_SUCCESS;
        Op = Template;
        Op.PageTableEntries = ZeroPte;
        Op.PageTableEntries64KB = ZeroPte;
        Op.NumPageTableEntries = Table->EntryCount;
        Op.Repeat = TRUE;
        Op.InitialUpdate = TRUE;
        Op.StartVirtualAddress = Table->CoverageBase;
        Status = GpuVaAppendPagingOperation(Operations, OperationCount, OperationCapacity, &Op);
    }

    while (NT_SUCCESS(Status) && First < Count)
    {
        ULONG Start = First;
        ULONG Limit;

        if (!DxgkGpuVaCoreNextWriteRun((const ULONGLONG *)Snapshot->Entries,
                                       (const ULONGLONG *)Snapshot->Entries64KB,
                                       Count,
                                       (BOOLEAN)(Table->Level == 0 || Snapshot->InitialUpdatePending),
                                       &First,
                                       &Run))
        {
            First = Count;
            Run = 0;
        }
        Limit = First + Run;
        ASSERT(Start <= First && Limit <= Count);
        if (Pass == GpuVaPassLeafMapped)
        {
            if (Run != 0)
            {
                Status = GpuVaAppendMappedEntries(Snapshot, First, Run, EntryCoverage, Spans, SpanCount, &Template,
                                                  Operations, OperationCount, OperationCapacity);
            }
        }
        else if (Pass == GpuVaPassLeafCleared)
        {
            if (Start < First)
            {
                Op = Template;
                Op.PageTableEntries = ZeroPte;
                Op.PageTableEntries64KB = ZeroPte;
                Op.StartIndex = Snapshot->StartIndex + Start;
                Op.NumPageTableEntries = First - Start;
                Op.Repeat = TRUE;
                Op.StartVirtualAddress = Table->CoverageBase + (ULONGLONG)Op.StartIndex * EntryCoverage;
                Status = GpuVaAppendPagingOperation(Operations, OperationCount, OperationCapacity, &Op);
            }
        }
        else
        {
            while (NT_SUCCESS(Status) && First < Limit)
            {
                BOOLEAN Large = GpuVaSnapshotEntryIsLarge(Snapshot, First);

                for (Run = 1; First + Run < Limit && GpuVaSnapshotEntryIsLarge(Snapshot, First + Run) == Large; Run++) ;
                Status = GpuVaAppendMappedEntries(Snapshot, First, Run, EntryCoverage, Spans, Large ? SpanCount : 0, &Template,
                                                  Operations, OperationCount, OperationCapacity);
                First += Run;
            }
        }
        First = Limit;
    }
    return Status;
}

/*
 * GpuVaAppendDualUpdates
 * Describe the changed tables from the leaves up.  The GPU keeps reading the
 * unchanged pages while they are written, so an old entry is cleared only
 * after the directories point at the table that has the new one.
 */
static NTSTATUS
GpuVaAppendDualUpdates(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ HANDLE PagingMiniportDevice,
    _In_ BOOLEAN PagingProcessInit,
    _In_ CONST DXGKP_GPUVA_TABLE_SNAPSHOT *Tables,
    _In_ ULONG TableCount,
    _In_ PDXGKP_GPUVA_MAP_SPAN Spans,
    _In_ ULONG SpanCount,
    _In_ DXGK_PTE *ZeroPte,
    _Inout_ PDXGKRNL_PAGING_OP *Operations,
    _Inout_ PULONG OperationCount,
    _Inout_ PULONG OperationCapacity)
{
    ULONG LevelCount = GpuVaLevelCount(Process->Adapter);
    ULONG Step;
    ULONG TableIndex;
    NTSTATUS Status;

    ASSERT(Process->DualPageTables);
    for (Step = 0; Step <= LevelCount; Step++)
    {
        ULONG Level = Step % LevelCount;
        DXGKP_GPUVA_UPDATE_PASS Pass = Step == 0 ? GpuVaPassLeafMapped : Step < LevelCount ? GpuVaPassDirectories : GpuVaPassLeafCleared;

        for (TableIndex = 0; TableIndex < TableCount; TableIndex++)
        {
            if (Tables[TableIndex].Table->Level != Level)
                continue;
            Status = GpuVaAppendDualTable(Process, PagingMiniportDevice, PagingProcessInit, &Tables[TableIndex], Pass,
                                          Spans, SpanCount, ZeroPte, Operations, OperationCount, OperationCapacity);
            if (!NT_SUCCESS(Status))
                return Status;
        }
    }
    return STATUS_SUCCESS;
}

/*
 * DxgkGpuVaFlushPageTableUpdates
 *
 * Describes the page-table span accumulated under GpuVaLock to the miniport
 * and invalidates translations when the recorded transitions require it.
 * PageTableFlushMutex covers the entire snapshot/submit/retire transaction,
 * so a second caller cannot observe an empty pending span and release backing
 * while the first transaction is in flight. A rejected transaction is merged
 * back with any newer updates before the mutex is released.
 *
 * The caller holds a process reference for the duration.
 *
 * IRQL: PASSIVE_LEVEL, GpuVaLock and PageTableFlushMutex NOT held.
 */
static NTSTATUS
DxgkpGpuVaFlushPageTableUpdatesOnce(
    _In_ PDXGKRNL_PROCESS Process,
    _In_opt_ PDXGKRNL_DEVICE OwnedDevice,
    _Inout_opt_ PDXGK_GPUVA_FLUSH_SIGNAL Signal)
{
    PDXGKRNL_ADAPTER Adapter;
    PDXGKRNL_DEVICE PagingDevice = NULL;
    PDXGKP_GPUVA_TABLE_SNAPSHOT Tables = NULL;
    PDXGKP_GPUVA_MAP_SPAN Spans = NULL;
    PDXGKRNL_PAGING_OP Operations = NULL;
    ULONG SpanCount = 0;
    DXGKRNL_PAGING_OP Op;
    DXGK_PTE ZeroPte;
    HANDLE PagingMiniportDevice = NULL;
    D3DGPU_VIRTUAL_ADDRESS Start = 0;
    D3DGPU_VIRTUAL_ADDRESS End = 0;
    ULONG TableCapacity;
    ULONG TableCount = 0;
    ULONG TableIndex;
    ULONG ReleaseIndex;
    ULONG OperationCount = 0;
    ULONG OperationCapacity = 0;
    NTSTATUS Status;
    BOOLEAN TransactionHeld = FALSE;
    BOOLEAN ResendSpan = FALSE;
    BOOLEAN PagingProcessInit;
    BOOLEAN AddressSpaceHeld = FALSE;
    ULONG HeldFenceId = 0;

    PAGED_CODE();
    if (Process == NULL)
        return STATUS_INVALID_PARAMETER;

    Adapter = Process->Adapter;
    if (Adapter == NULL)
        return STATUS_DEVICE_NOT_READY;
    PagingProcessInit = Adapter->PagingProcessInitializing &&
                        Adapter->PagingSystemDevice != NULL &&
                        Adapter->PagingSystemDevice->ProcessRecord == Process;

    /* Miniport reverse callbacks may flush while already owning the adapter
     * transaction. Taking the process mutex first deadlocks fence cleanup
     * against context/allocation destruction: each waits for the other's lock.
     * Always admit the KMD transaction before taking the process flush mutex. */
    Status = GpuVaBeginFlush(Process);
    if (!NT_SUCCESS(Status))
        return Status;
    TransactionHeld = TRUE;

    if (!DxgkPagingOperationSupported(Adapter,
                                      DxgkPagingOpUpdatePageTable) ||
        !DxgkPagingOperationSupported(Adapter, DxgkPagingOpFlushTlb))
    {
        Status = STATUS_NOT_SUPPORTED;
        goto Complete;
    }

    if (OwnedDevice != NULL)
    {
        /* Device destruction has already closed admission and unlinked this
         * device from Process->DeviceListHead.  The teardown owner nevertheless
         * owns the object and hMiniportDevice until this synchronous operation
         * retires. */
        if (OwnedDevice->ProcessRecord != Process ||
            OwnedDevice->Adapter != Adapter ||
            OwnedDevice->hMiniportDevice == NULL)
        {
            Status = STATUS_INVALID_DEVICE_STATE;
            goto Complete;
        }
        PagingMiniportDevice = OwnedDevice->hMiniportDevice;
    }
    else
    {
        Status = DxgkReferenceProcessPagingDevice(Process,
                                                  &PagingDevice,
                                                  &PagingMiniportDevice);
        if (Status == STATUS_DEVICE_NOT_READY)
        {
            /* The process has no live device: its last one is mid-teardown
             * and already unlinked from DeviceListHead.  Its page tables
             * still have to be updated (allocation destruction clears PTEs,
             * the fence-page unmap in sync.c, and finally the tables
             * themselves), and native VidMm performs that work on its own
             * paging device, never on the client's.  Use the adapter's
             * paging system device the same way; refusing here quarantined
             * every allocation of a closing device until adapter stop. */
            PDXGKRNL_DEVICE SystemDevice = Adapter->PagingSystemDevice;

            if (SystemDevice != NULL &&
                SystemDevice->hMiniportDevice != NULL &&
                DxgkReferenceDevice(SystemDevice))
            {
                PagingDevice = SystemDevice;
                PagingMiniportDevice = SystemDevice->hMiniportDevice;
                Status = STATUS_SUCCESS;
            }
        }
        if (!NT_SUCCESS(Status))
            goto Complete;
    }

    /* Anything allocated since the last flush is still unreachable by the GPU
     * until it has a placement in the miniport's page-table segment.  Native
     * VidMm maps it with the process device and implicit allocation identity,
     * so acquire that identity before publishing any parent or root address. */
    for (;;)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Table, Next;
        PLIST_ENTRY Entry;
        BOOLEAN AwaitPlacement = FALSE;

        Status = DxgkGpuVaPlacePendingPageTables(Adapter,
                                                 Process,
                                                 PagingMiniportDevice);
        if (!NT_SUCCESS(Status))
            goto Complete;

        ExAcquireFastMutex(&Process->GpuVaLock);
        if (!Process->PageTableUpdatePending)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            Status = STATUS_SUCCESS;
            if (Process->PageTableFenceId != 0)
            {
                /* The changes of this caller may be in a packet that another thread queued. */
                DxgkEndKmdTransaction(Adapter);
                TransactionHeld = FALSE;
                Status = DxgkPagingWaitForFence(Adapter, Process->PageTableFenceId, GPUVA_PAGING_SYNC_TIMEOUT_MS);
                /* A stopped adapter runs no packet any more. */
                if (Status == STATUS_DEVICE_REMOVED)
                    Status = STATUS_SUCCESS;
                if (NT_SUCCESS(Status))
                    Process->PageTableFenceId = 0;
            }
            goto Complete;
        }
        TableCapacity = Process->GpuVaPageTableCount != 0 ? GpuVaSnapshotCapacity(Process) : 0;
        ExReleaseFastMutex(&Process->GpuVaLock);

        Status = GpuVaHoldAddressSpace(Adapter, Process, PagingProcessInit, &AddressSpaceHeld);
        if (NT_SUCCESS(Status) &&
            (TableCapacity == 0 ||
             (SIZE_T)TableCapacity > MAXULONG_PTR / sizeof(*Tables)))
        {
            Status = STATUS_DATA_ERROR;
        }
        if (!NT_SUCCESS(Status))
            goto Complete;
        Tables = ExAllocatePoolWithTag(
            NonPagedPool,
            (SIZE_T)TableCapacity * sizeof(*Tables),
            TAG_DXGK_GPUVA_PT);
        if (Tables == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Complete;
        }
        RtlZeroMemory(Tables, (SIZE_T)TableCapacity * sizeof(*Tables));

        ExAcquireFastMutex(&Process->GpuVaLock);
        ResendSpan = Process->PageTableResendSpan;
        for (Table = GpuVaNextTable(Process, FALSE, NULL); Process->DualPageTables && Table != NULL; Table = GpuVaNextTable(Process, FALSE, Table))
        {
            if (Table->Level == 0 && !Table->Is64KTable && Table->DirtyEndIndex != 0)
                GpuVaChoosePageSizes(Process, Table);
        }
        for (Table = GpuVaNextTable(Process, ResendSpan, NULL); Table != NULL && !AwaitPlacement; Table = GpuVaNextTable(Process, ResendSpan, Table))
        {
            AwaitPlacement = DxgkGpuVaCoreTableSnapshot(Table->PlacementPending,
                                                        Table->InitialUpdatePending,
                                                        ResendSpan,
                                                        Table->DirtyEndIndex > Table->DirtyStartIndex) ==
                             DxgkGpuVaTableSnapshotAwaitPlacement ||
                             GpuVaTableNeedsPagingVa(Adapter, Process, Table);
        }
        if (AwaitPlacement || GpuVaSnapshotCapacity(Process) > TableCapacity)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            ExFreePoolWithTag(Tables, TAG_DXGK_GPUVA_PT);
            Tables = NULL;
            continue;
        }

        Start = Process->PageTableUpdateStart;
        End = Process->PageTableUpdateEnd;
        if (End <= Start)
        {
            Process->PageTableUpdatePending = FALSE;
            Process->PageTableResendSpan = FALSE;
            Process->PageTableUpdateStart = 0;
            Process->PageTableUpdateEnd = 0;
            ExReleaseFastMutex(&Process->GpuVaLock);
            Status = STATUS_DATA_ERROR;
            goto Complete;
        }
        for (Table = GpuVaNextTable(Process, ResendSpan, NULL); Table != NULL; Table = GpuVaNextTable(Process, ResendSpan, Table))
        {
            PDXGKRNL_GPUVA_PAGE_TABLE Leaf = Table;
            BOOLEAN Holds64K;

            if (Leaf->Level != 0 || Leaf->Parent == NULL ||
                (Leaf->DirtyEndIndex <= Leaf->DirtyStartIndex && !Leaf->InitialUpdatePending && !ResendSpan))
            {
                continue;
            }
            Holds64K = GpuVaLeafHolds64KPages(Adapter, Leaf);
            if (Holds64K == Leaf->Pages64K)
                continue;
            Leaf->Pages64K = Holds64K;
            GpuVaLinkChildEntry(Process, Leaf->Parent, Leaf->ParentIndex, Leaf);
            (VOID)GpuVaNotifyPageTableUpdate(Process,
                                             Leaf->Parent,
                                             Leaf->ParentIndex,
                                             1,
                                             Leaf->CoverageBase);
        }
        TableCount = 0;
        for (Table = GpuVaNextTable(Process, ResendSpan, NULL); Table != NULL; Table = Next)
        {
            ULONGLONG EntryCoverage;
            ULONGLONG TableCoverage;
            ULONGLONG TableEnd;
            ULONGLONG OverlapStart;
            ULONGLONG OverlapEnd;
            ULONG StartIndex;
            ULONG EndIndex;
            ULONG EntryCount;
            BOOLEAN DualHalf;
            DXGK_GPUVA_TABLE_SNAPSHOT Describe;

            ASSERT(TableCount < TableCapacity);
            if (TableCount >= TableCapacity)
                break;
            Next = GpuVaNextTable(Process, ResendSpan, Table);
            EntryCoverage = 1ULL << GpuVaTableShift(Adapter, Table);
            if (Table->EntryCount > MAXULONGLONG / EntryCoverage ||
                Table->CoverageBase > MAXULONGLONG -
                                      Table->EntryCount * EntryCoverage)
            {
                ExReleaseFastMutex(&Process->GpuVaLock);
                Status = STATUS_INTEGER_OVERFLOW;
                goto Requeue;
            }
            TableCoverage = Table->EntryCount * EntryCoverage;
            TableEnd = Table->CoverageBase + TableCoverage;
            Describe = DxgkGpuVaCoreTableSnapshot(Table->PlacementPending,
                                                  Table->InitialUpdatePending,
                                                  ResendSpan,
                                                  Table->DirtyEndIndex > Table->DirtyStartIndex);
            if (Describe == DxgkGpuVaTableSnapshotWhole)
            {
                OverlapStart = Table->CoverageBase;
                OverlapEnd = TableEnd;
            }
            else if (Describe == DxgkGpuVaTableSnapshotSpan)
            {
                OverlapStart = max(Start, Table->CoverageBase);
                OverlapEnd = min(End, TableEnd);
            }
            else if (Describe == DxgkGpuVaTableSnapshotDirty)
            {
                OverlapStart = Table->CoverageBase +
                               (ULONGLONG)Table->DirtyStartIndex * EntryCoverage;
                OverlapEnd = Table->CoverageBase +
                             (ULONGLONG)min(Table->DirtyEndIndex, Table->EntryCount) * EntryCoverage;
            }
            else
            {
                continue;
            }
            if (OverlapStart >= OverlapEnd)
                continue;

            StartIndex = (ULONG)((OverlapStart - Table->CoverageBase) /
                                 EntryCoverage);
            EndIndex = (ULONG)(((OverlapEnd - Table->CoverageBase) +
                                EntryCoverage - 1) / EntryCoverage);
            if (EndIndex > Table->EntryCount)
                EndIndex = Table->EntryCount;
            if (StartIndex >= EndIndex)
                continue;

            EntryCount = EndIndex - StartIndex;
            DualHalf = (BOOLEAN)(DxgkGpuVaCore64KBEntries(GpuVaDualPte(Adapter), Table->Level, FALSE) ==
                                 DxgkGpuVa64KBEntriesTableHalf);
            if ((SIZE_T)EntryCount > MAXULONG_PTR / (2 * sizeof(DXGK_PTE)))
            {
                ExReleaseFastMutex(&Process->GpuVaLock);
                Status = STATUS_INTEGER_OVERFLOW;
                goto Requeue;
            }
            Tables[TableCount].Entries = ExAllocatePoolWithTag(
                NonPagedPool,
                (SIZE_T)EntryCount * (DualHalf ? 2 : 1) * sizeof(DXGK_PTE),
                TAG_DXGK_GPUVA_PT);
            if (Tables[TableCount].Entries == NULL)
            {
                ExReleaseFastMutex(&Process->GpuVaLock);
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Requeue;
            }
            RtlCopyMemory(Tables[TableCount].Entries,
                          Table->Entries + StartIndex,
                          (SIZE_T)EntryCount * sizeof(DXGK_PTE));
            Tables[TableCount].Entries64KB = NULL;
            if (DualHalf)
            {
                Tables[TableCount].Entries64KB = Tables[TableCount].Entries + EntryCount;
                if (Table->Entries64KB != NULL)
                    RtlCopyMemory(Tables[TableCount].Entries64KB, Table->Entries64KB + StartIndex, (SIZE_T)EntryCount * sizeof(DXGK_PTE));
                else
                    RtlZeroMemory(Tables[TableCount].Entries64KB, (SIZE_T)EntryCount * sizeof(DXGK_PTE));
            }
            if (Table->Slots64K != 0)
            {
                ULONG Page;

                for (Page = StartIndex; Page < EndIndex; Page++)
                {
                    if (Table->Slots64K & (1UL << (Page / DXGKP_GPU_PAGES_PER_64K)))
                        RtlZeroMemory(&Tables[TableCount].Entries[Page - StartIndex], sizeof(DXGK_PTE));
                }
            }
            Tables[TableCount].Table = Table;
            Tables[TableCount].StartIndex = StartIndex;
            Tables[TableCount].EndIndex = EndIndex;
            Tables[TableCount].InitialUpdatePending = Table->InitialUpdatePending;
            Table->DirtyStartIndex = 0;
            Table->DirtyEndIndex = 0;
            GpuVaSettleTable(Process, Table);
            TableCount++;
        }
        /* Preserve protection for reservations too: zero PTEs have no backing
         * allocation, but their UMD-supplied encoding is still significant. */
        SpanCount = 0;
        {
            ULONG MappedCount = 0;
            ULONGLONG LeafStart = MAXULONGLONG;
            ULONGLONG LeafEnd = 0;

            /* Only leaf entries name an allocation, and the range list is sorted. */
            for (TableIndex = 0; TableIndex < TableCount; ++TableIndex)
            {
                PDXGKRNL_GPUVA_PAGE_TABLE Table = Tables[TableIndex].Table;
                ULONG LeafShift;

                if (Table->Level != 0 && !GpuVaSnapshotHasLargePage(&Tables[TableIndex]))
                    continue;
                LeafShift = GpuVaTableShift(Adapter, Table);
                LeafStart = min(LeafStart, Table->CoverageBase + ((ULONGLONG)Tables[TableIndex].StartIndex << LeafShift));
                LeafEnd = max(LeafEnd, Table->CoverageBase + ((ULONGLONG)Tables[TableIndex].EndIndex << LeafShift));
            }
            for (Entry = GpuVaFirstRangeEntry(Process, LeafStart); Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
            {
                PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

                ASSERT(Entry->Flink == &Process->GpuVaRangeList ||
                       Range->GpuVirtualAddress + Range->SizeInBytes <= CONTAINING_RECORD(Entry->Flink, DXGKRNL_GPUVA_RANGE, RangeListEntry)->GpuVirtualAddress);
                if (Range->GpuVirtualAddress >= LeafEnd)
                    break;
                if (Range->GpuVirtualAddress + Range->SizeInBytes <= LeafStart)
                    continue;
                if (DxgkGpuVaCoreRangeIsUpdateSpan(Range->State == GpuVaStateMapped, Range->State == GpuVaStateReserved))
                    MappedCount++;
            }
            if (MappedCount != 0)
            {
                if ((SIZE_T)MappedCount > MAXULONG_PTR / sizeof(*Spans))
                {
                    ExReleaseFastMutex(&Process->GpuVaLock);
                    Status = STATUS_INTEGER_OVERFLOW;
                    goto Requeue;
                }
                Spans = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)MappedCount * sizeof(*Spans), TAG_DXGK_GPUVA_PT);
                if (Spans == NULL)
                {
                    ExReleaseFastMutex(&Process->GpuVaLock);
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    goto Requeue;
                }
                for (Entry = GpuVaFirstRangeEntry(Process, LeafStart); Entry != &Process->GpuVaRangeList && SpanCount < MappedCount; Entry = Entry->Flink)
                {
                    PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
                    PDXGKVMM_ALLOCATION MapAllocation = NULL;

                    if (Range->GpuVirtualAddress + Range->SizeInBytes <= LeafStart ||
                        !DxgkGpuVaCoreRangeIsUpdateSpan(Range->State == GpuVaStateMapped, Range->State == GpuVaStateReserved))
                    {
                        continue;
                    }
                    if (Range->Binding != NULL && !GpuVaReferenceBinding(Range->Binding))
                    {
                        ExReleaseFastMutex(&Process->GpuVaLock);
                        Status = STATUS_DELETE_PENDING;
                        goto Requeue;
                    }
                    Spans[SpanCount].Binding = Range->Binding;
                    if (Range->Binding != NULL)
                        MapAllocation = Range->Binding->BackingAllocation != NULL ? Range->Binding->BackingAllocation : Range->Binding->LogicalAllocation;
                    Spans[SpanCount].Start = Range->GpuVirtualAddress;
                    Spans[SpanCount].End = Range->GpuVirtualAddress + Range->SizeInBytes;
                    Spans[SpanCount].MiniportHandle = MapAllocation != NULL ? MapAllocation->MiniportHandle : NULL;
                    Spans[SpanCount].AllocationOffset = Range->AllocationOffset;
                    Spans[SpanCount].DriverProtection = Range->DriverProtection;
                    SpanCount++;
                }
            }
        }
        Process->PageTableUpdatePending = FALSE;
        Process->PageTableResendSpan = FALSE;
        Process->PageTableUpdateStart = 0;
        Process->PageTableUpdateEnd = 0;
        ExReleaseFastMutex(&Process->GpuVaLock);
        break;
    }

    /* Build one ordered paging transaction, matching native VidMm's shared
     * paging-buffer path. CPU_VIRTUAL describes how dxgkrnl reaches its
     * tables; the miniport still owns conversion to its native PTE encoding.
     * A table is never removed before process teardown, and the caller holds
     * the process throughout this transaction. */
    RtlZeroMemory(&ZeroPte, sizeof(ZeroPte));
    if (Process->DualPageTables)
    {
        Status = GpuVaAppendDualUpdates(Process,
                                        PagingMiniportDevice,
                                        PagingProcessInit,
                                        Tables,
                                        TableCount,
                                        Spans,
                                        SpanCount,
                                        &ZeroPte,
                                        &Operations,
                                        &OperationCount,
                                        &OperationCapacity);
        if (!NT_SUCCESS(Status))
            goto Requeue;
    }
    for (TableIndex = 0; TableIndex < TableCount && !Process->DualPageTables; ++TableIndex)
    {
        PDXGKP_GPUVA_TABLE_SNAPSHOT Snapshot = &Tables[TableIndex];
        PDXGKRNL_GPUVA_PAGE_TABLE Table = Snapshot->Table;
        ULONGLONG EntryCoverage;

        EntryCoverage = 1ULL << GpuVaLevelShift(Adapter, Table->Level);

        GpuVaDescribeTable(Process, Table, PagingMiniportDevice, PagingProcessInit, Snapshot->InitialUpdatePending, &Op);
        if (Snapshot->InitialUpdatePending)
        {
            /* InitialUpdate describes the whole implicit table and cannot
             * attribute valid entries from several allocations at once. */
            Op.PageTableEntries = &ZeroPte;
            Op.PageTableEntries64KB =
                DxgkGpuVaCore64KBEntries(GpuVaDualPte(Adapter), Table->Level, TRUE) == DxgkGpuVa64KBEntriesZeroPte ?
                &ZeroPte : NULL;
            Op.StartIndex = 0;
            Op.NumPageTableEntries = Table->EntryCount;
            Op.Repeat = TRUE;
            Op.InitialUpdate = TRUE;
            Op.StartVirtualAddress = Table->CoverageBase;
            Status = GpuVaAppendPagingOperation(&Operations,
                                                 &OperationCount,
                                                 &OperationCapacity,
                                                 &Op);
            if (!NT_SUCCESS(Status))
                goto Requeue;
        }

        Op.Repeat = FALSE;
        Op.InitialUpdate = FALSE;
        Op.PageTableEntries64KB = NULL;
        if (Table->Level != 0 || SpanCount == 0)
        {
            /* Directory entries and unowned leaf entries do not name an
             * allocation, but still come from the coherent snapshot. */
            ULONG Count = Snapshot->EndIndex - Snapshot->StartIndex;
            ULONG First = 0;
            ULONG WriteEnd = 0;

            while (First < Count)
            {
                ULONG PageSize;
                ULONG Run = 1;

                if (First >= WriteEnd)
                {
                    ULONG Writable;

                    if (!DxgkGpuVaCoreNextWriteRun((const ULONGLONG *)Snapshot->Entries,
                                                   (const ULONGLONG *)Snapshot->Entries64KB,
                                                   Count,
                                                   Snapshot->InitialUpdatePending,
                                                   &First,
                                                   &Writable))
                    {
                        break;
                    }
                    WriteEnd = First + Writable;
                }
                PageSize = Snapshot->Entries[First].PageTablePageSize;
                while (First + Run < WriteEnd &&
                       (Table->Level != 1 || Snapshot->Entries[First + Run].PageTablePageSize == PageSize))
                {
                    Run++;
                }
                Op.PageTableEntries = Snapshot->Entries + First;
                Op.PageTableEntries64KB = Snapshot->Entries64KB != NULL ? Snapshot->Entries64KB + First : NULL;
                Op.StartIndex = Snapshot->StartIndex + First;
                Op.NumPageTableEntries = Run;
                Op.Use64KBPages = (BOOLEAN)(Table->Level == 1 && PageSize == DXGK_PTE_PAGE_TABLE_PAGE_64KB);
                Op.StartVirtualAddress = Table->CoverageBase +
                                         (ULONGLONG)(Snapshot->StartIndex + First) * EntryCoverage;
                Status = GpuVaAppendPagingOperation(&Operations,
                                                     &OperationCount,
                                                     &OperationCapacity,
                                                     &Op);
                if (!NT_SUCCESS(Status))
                    goto Requeue;
                First += Run;
            }
            Op.Use64KBPages = FALSE;
            Op.PageTableEntries64KB = NULL;
        }
        if (Table->Level == 0 && SpanCount != 0)
        {
            /* Split leaf updates at allocation boundaries. */
            ULONGLONG Cursor = Table->CoverageBase + (ULONGLONG)Snapshot->StartIndex * EntryCoverage;
            ULONGLONG SpanLimit = Table->CoverageBase + (ULONGLONG)Snapshot->EndIndex * EntryCoverage;
            ULONG SpanIndex = 0;

            while (Cursor < SpanLimit)
            {
                ULONGLONG PieceEnd;
                PDXGKP_GPUVA_MAP_SPAN Span = NULL;
                ULONG Covering;
                ULONG PieceStartIndex;
                ULONG PieceEndIndex;

                if (!DxgkGpuVaCoreNextMapPiece(Spans, SpanCount, sizeof(*Spans), Cursor, SpanLimit, &SpanIndex, &PieceEnd, &Covering))
                {
                    Status = STATUS_DATA_ERROR;
                    goto Requeue;
                }
                if (Covering != MAXULONG)
                    Span = &Spans[Covering];
                PieceStartIndex = (ULONG)((Cursor - Table->CoverageBase) / EntryCoverage);
                PieceEndIndex = (ULONG)(((PieceEnd - Table->CoverageBase) + EntryCoverage - 1) / EntryCoverage);
                if (PieceEndIndex > Table->EntryCount)
                    PieceEndIndex = Table->EntryCount;
                if (PieceStartIndex < PieceEndIndex)
                {
                    DXGK_PTE *PieceEntries = Snapshot->Entries + (PieceStartIndex - Snapshot->StartIndex);
                    ULONG PieceCount = PieceEndIndex - PieceStartIndex;
                    ULONG RunStart = 0;
                    ULONG RunLength;

                    while (DxgkGpuVaCoreNextWriteRun((const ULONGLONG *)PieceEntries,
                                                     NULL,
                                                     PieceCount,
                                                     Snapshot->InitialUpdatePending,
                                                     &RunStart,
                                                     &RunLength))
                    {
                        ULONGLONG RunAddress = Cursor + (ULONGLONG)RunStart * EntryCoverage;

                        Op.PageTableEntries = PieceEntries + RunStart;
                        Op.StartIndex = PieceStartIndex + RunStart;
                        Op.NumPageTableEntries = RunLength;
                        Op.StartVirtualAddress = RunAddress;
                        Op.hMiniportAllocation = Span != NULL ? Span->MiniportHandle : NULL;
                        Op.AllocationOffsetInBytes = Span != NULL && Span->MiniportHandle != NULL ? Span->AllocationOffset + (RunAddress - Span->Start) : 0;
                        Op.DriverProtection = Span != NULL ? Span->DriverProtection : 0;
                        Status = GpuVaAppendPagingOperation(&Operations,
                                                             &OperationCount,
                                                             &OperationCapacity,
                                                             &Op);
                        if (!NT_SUCCESS(Status))
                            goto Requeue;
                        RunStart += RunLength;
                    }
                }
                Cursor = PieceEnd;
            }
        }
    }

    /* UpdateGpuVirtualAddressSystemCommand always calls FlushGpuVaTlb for the
     * changed process range. MustFlushTlbOnValidTransition belongs to the
     * separate scratch/paging helpers and must not suppress this operation. */
    if (!PagingProcessInit)
    {
        RtlZeroMemory(&Op, sizeof(Op));
        Op.Type = DxgkPagingOpFlushTlb;
        Op.hMiniportDevice = PagingMiniportDevice;
        Op.hMiniportProcess = Process->hMiniportProcess;
        Op.RootPageTableAddress = Process->RootPageTableAddress;
        Op.StartVirtualAddress = Start;
        Op.EndVirtualAddress = End;
        if (!Adapter->GpuMmuCaps.InvalidTlbEntriesNotCached)
        {
            Op.StartVirtualAddress = 0;
            Op.EndVirtualAddress = 0;
        }
        Status = GpuVaAppendPagingOperation(&Operations,
                                             &OperationCount,
                                             &OperationCapacity,
                                             &Op);
        if (!NT_SUCCESS(Status))
            goto Requeue;
    }
    if (OperationCount == 0)
    {
        Status = STATUS_DATA_ERROR;
        goto Requeue;
    }

    /* Build every operation before admitting the single combined packet. This
     * preserves update order, avoids one DMA allocation and fence wait per PTE
     * span, and ensures a BuildPagingBuffer failure submits none of the batch. */
    Status = GpuVaExecutePageTableBatch(Adapter,
                                        AddressSpaceHeld ? Process : NULL,
                                          Operations,
                                          OperationCount,
                                          Signal,
                                          &Process->PageTableFenceId,
                                          &TransactionHeld);
    if (!NT_SUCCESS(Status))
    {
        /* Busy admission is retried after dropping both locks below. */
        if (Status == STATUS_DEVICE_BUSY)
            goto Requeue;
        if (Status == STATUS_DELETE_PENDING ||
            Status == STATUS_DEVICE_REMOVED ||
            Status == STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE ||
            Status == STATUS_IO_TIMEOUT)
        {
            DXGKRNL_WARN("DxgkGpuVa: page-table transaction deferred "
                         "0x%08lX over [0x%I64x,0x%I64x)\n",
                         Status,
                         Start,
                         End);
        }
        else
        {
            DXGKRNL_ERR("DxgkGpuVa: page-table transaction rejected "
                               "0x%08lX over [0x%I64x,0x%I64x)\n",
                               Status,
                               Start,
                               End);
        }
        goto Requeue;
    }

    /* Packets of the paging node run in order, so a finished wait covers the queued ones. */
    if (Signal == NULL || Signal->FenceValue == 0)
        Process->PageTableFenceId = 0;
    ExAcquireFastMutex(&Process->GpuVaLock);
    for (TableIndex = 0; TableIndex < TableCount; ++TableIndex)
    {
        if (Tables[TableIndex].InitialUpdatePending)
            Tables[TableIndex].Table->InitialUpdatePending = FALSE;
        GpuVaSettleTable(Process, Tables[TableIndex].Table);
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
    goto Complete;

Requeue:
    if (TableCount != 0)
    {
        ExAcquireFastMutex(&Process->GpuVaLock);
        for (ReleaseIndex = 0; ReleaseIndex < TableCount; ++ReleaseIndex)
        {
            PDXGKRNL_GPUVA_PAGE_TABLE Table = Tables[ReleaseIndex].Table;

            if (Table->DirtyEndIndex == 0)
            {
                Table->DirtyStartIndex = Tables[ReleaseIndex].StartIndex;
                Table->DirtyEndIndex = Tables[ReleaseIndex].EndIndex;
            }
            else
            {
                Table->DirtyStartIndex = min(Table->DirtyStartIndex, Tables[ReleaseIndex].StartIndex);
                Table->DirtyEndIndex = max(Table->DirtyEndIndex, Tables[ReleaseIndex].EndIndex);
            }
            GpuVaQueueTable(Process, Table);
        }
        ExReleaseFastMutex(&Process->GpuVaLock);
    }
    GpuVaRequeuePageTableUpdate(Process, Start, End);

Complete:
    if (AddressSpaceHeld && NT_SUCCESS(Status) && Signal != NULL && Signal->FenceValue != 0)
        HeldFenceId = Process->PageTableFenceId;
    /* Binding/device dereferences can reenter the miniport. Release the flush
     * mutex first, including after a fence wait that dropped the transaction. */
    KeReleaseMutex(&Process->PageTableFlushMutex, FALSE);
    if (TransactionHeld)
        DxgkEndKmdTransaction(Adapter);
    if (AddressSpaceHeld)
    {
        if (HeldFenceId != 0)
            (VOID)DxgkPagingWaitForFence(Adapter, HeldFenceId, GPUVA_PAGING_SYNC_TIMEOUT_MS);
        VidSchReleaseAddressSpace(Adapter, Process);
    }
    if (Operations != NULL)
        ExFreePoolWithTag(Operations, TAG_DXGK_GPUVA_PT);
    if (Tables != NULL)
    {
        for (ReleaseIndex = 0; ReleaseIndex < TableCount; ++ReleaseIndex)
            ExFreePoolWithTag(Tables[ReleaseIndex].Entries, TAG_DXGK_GPUVA_PT);
        ExFreePoolWithTag(Tables, TAG_DXGK_GPUVA_PT);
    }
    if (Spans != NULL)
    {
        for (ReleaseIndex = 0; ReleaseIndex < SpanCount; ++ReleaseIndex)
            if (Spans[ReleaseIndex].Binding != NULL)
                GpuVaDereferenceBinding(Spans[ReleaseIndex].Binding);
        ExFreePoolWithTag(Spans, TAG_DXGK_GPUVA_PT);
    }
    if (PagingDevice != NULL)
        DxgkDereferenceDevice(PagingDevice);
    return Status;
}

static NTSTATUS
DxgkpGpuVaFlushPageTableUpdates(
    _In_ PDXGKRNL_PROCESS Process,
    _In_opt_ PDXGKRNL_DEVICE OwnedDevice,
    _In_ BOOLEAN WaitForReset,
    _Inout_opt_ PDXGK_GPUVA_FLUSH_SIGNAL Signal)
{
    ULONG Retry;
    NTSTATUS Status;

    for (Retry = 0;; ++Retry)
    {
        LARGE_INTEGER Interval;

        Status = DxgkpGpuVaFlushPageTableUpdatesOnce(Process, OwnedDevice, Signal);
        if (Retry >= 999 || Process == NULL || Process->Adapter == NULL)
            return Status;
        if (Status == STATUS_DELETE_PENDING &&
            WaitForReset &&
            DxgkGpuVaWaitForKmdResetBoundary(Process->Adapter, OwnedDevice))
            continue;
        if (Status != STATUS_DEVICE_BUSY)
            return Status;

        /* Retain dirty PTEs, but never wait for another admission while holding
         * PageTableFlushMutex. Destruction callbacks need the same mutex. */
        Interval.QuadPart = -10000;
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
}

NTSTATUS
DxgkGpuVaFlushPageTableUpdates(
    _In_ PDXGKRNL_PROCESS Process)
{
    return DxgkpGpuVaFlushPageTableUpdates(Process, NULL, TRUE, NULL);
}

NTSTATUS
DxgkGpuVaQueuePageTableUpdates(
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGK_GPUVA_FLUSH_SIGNAL Signal)
{
    if (Signal == NULL || Signal->Device == NULL || Signal->SyncObject == 0 || Signal->Counter == NULL)
        return STATUS_INVALID_PARAMETER;
    Signal->FenceValue = 0;
    return DxgkpGpuVaFlushPageTableUpdates(Process, NULL, TRUE, Signal);
}

NTSTATUS
DxgkGpuVaFlushPageTableUpdatesForDevice(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_DEVICE Device)
{
    if (Device == NULL)
        return STATUS_INVALID_PARAMETER;
    return DxgkpGpuVaFlushPageTableUpdates(Process, Device, TRUE, NULL);
}

NTSTATUS
DxgkGpuVaFlushPageTableUpdatesForDeviceNoResetWait(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_DEVICE Device)
{
    if (Device == NULL)
        return STATUS_INVALID_PARAMETER;
    return DxgkpGpuVaFlushPageTableUpdates(Process, Device, FALSE, NULL);
}

static BOOLEAN
GpuVaUpperZeroSupported(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return (BOOLEAN)(Adapter->GpuMmuCapsValid && Adapter->GpuMmuCaps.ZeroInPteSupported);
}

static BOOLEAN
GpuVaEntryIsZero(
    _In_ CONST DXGK_PTE *Entry)
{
    return (BOOLEAN)(Entry->Valid && Entry->Zero);
}

static VOID
GpuVaSetZeroEntry(
    _Out_ DXGK_PTE *Entry)
{
    Entry->Flags = 0;
    Entry->PageAddress = 0;
    Entry->Valid = 1;
    Entry->Zero = 1;
}

/*
 * GpuVaEnsureChildTable
 * Return the table below Table->Entries[Index], allocating it when missing.
 * A missing child under a Zero entry inherits the Zero state in every entry,
 * so the range it covers keeps reading zero once the entry points at it.
 * Caller MUST hold GpuVaLock.
 */
static PDXGKRNL_GPUVA_PAGE_TABLE
GpuVaEnsureChildTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ ULONG Index,
    _In_ ULONGLONG CoverageBase)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Child;
    BOOLEAN Zero;
    ULONG ChildIndex;

    ASSERT(Table->Level > 0);
    ASSERT(Index < Table->EntryCount);
    ASSERT((CoverageBase & ((1ULL << GpuVaLevelShift(Process->Adapter, Table->Level)) - 1ULL)) == 0);

    Child = Table->Children[Index];
    if (Child != NULL)
        return Child;

    Zero = GpuVaEntryIsZero(&Table->Entries[Index]);
    Child = GpuVaAllocPageTable(Process, Table->Level - 1, CoverageBase, Table, Index);
    if (Child == NULL)
        return NULL;
    ASSERT(Child->Level + 1 == Table->Level);
    if (Zero)
    {
        for (ChildIndex = 0; ChildIndex < Child->EntryCount; ChildIndex++)
            GpuVaSetZeroEntry(&Child->Entries[ChildIndex]);
        if (!NT_SUCCESS(GpuVaNotifyPageTableUpdate(Process, Child, 0, Child->EntryCount, CoverageBase)))
            return NULL;
    }
    Table->Children[Index] = Child;
    GpuVaLinkChildEntry(Process, Table, Index, Child);
    if (!NT_SUCCESS(GpuVaNotifyPageTableUpdate(Process, Table, Index, 1, CoverageBase)))
    {
        if (Zero)
            GpuVaSetZeroEntry(&Table->Entries[Index]);
        else
        {
            Table->Entries[Index].Flags = 0;
            Table->Entries[Index].PageTableAddress = 0;
        }
        Table->Children[Index] = NULL;
        return NULL;
    }
    return Child;
}

/*
 * GpuVaGetLeafTable
 * Walk the radix from the root to the leaf covering Va, lazily allocating
 * missing levels when Allocate is TRUE.  Parent PTEs are linked as valid
 * table pointers.  Caller MUST hold GpuVaLock.
 */
static PDXGKRNL_GPUVA_PAGE_TABLE
GpuVaGetLeafTable(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ ULONGLONG Va,
    _In_ BOOLEAN Allocate)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table =
        (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    ULONG Level;

    if (Table == NULL || Adapter == NULL || !Adapter->PageTableLevelsValid)
        return NULL;

    for (Level = GpuVaLevelCount(Adapter) - 1; Level > 0; Level--)
    {
        ULONG Index = GpuVaPteIndexFor(Adapter, Va, Level);
        PDXGKRNL_GPUVA_PAGE_TABLE Child;

        if (Index >= Table->EntryCount)
            return NULL;
        Child = Table->Children[Index];
        if (Child == NULL)
        {
            if (!Allocate)
                return NULL;
            Child = GpuVaEnsureChildTable(Process,
                                          Table,
                                          Index,
                                          Va & ~((1ULL << GpuVaLevelShift(Adapter, Level)) - 1ULL));
            if (Child == NULL)
                return NULL;
        }
        Table = Child;
    }
    return Table;
}

/*
 * GpuVaAllocationPageAddress
 *
 * Physical address of the page at Offset in an allocation's current
 * placement.  For a nonzero segment DXGK_PTE carries an offset from the start
 * of that segment; segment zero carries a system-memory physical address.
 * Returns FALSE when the allocation has no usable placement.
 */
static BOOLEAN
GpuVaAllocationPageAddress(
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ ULONGLONG Offset,
    _Out_ PULONG SegmentId,
    _Out_ PULONGLONG PageAddress)
{
    PHYSICAL_ADDRESS Physical;

    if (Allocation == NULL || SegmentId == NULL || PageAddress == NULL ||
        Offset >= Allocation->Size)
    {
        return FALSE;
    }

    *SegmentId = 0;
    *PageAddress = 0;
    if (Allocation->Resident && Allocation->SegmentId != 0)
    {
        PDXGKRNL_ADAPTER Adapter = Allocation->Adapter;
        PDXGKRNL_SEGMENT Segment;

        if (Allocation->SegmentId > 31 || Adapter == NULL ||
            Adapter->Segments == NULL ||
            Allocation->SegmentId > Adapter->SegmentCount ||
            Allocation->SegmentOffset > MAXULONGLONG - Offset)
        {
            return FALSE;
        }
        Segment = &((PDXGKRNL_SEGMENT)Adapter->Segments)
                       [Allocation->SegmentId - 1];
        /* GPU virtual mappings of aperture allocations name system pages,
         * including allocations also mapped for physical engine access. */
        if (Segment->Flags.Aperture || Segment->Flags.Agp)
        {
            if (Allocation->SystemMemory == NULL)
                return FALSE;
            Physical = MmGetPhysicalAddress(
                           (PUCHAR)Allocation->SystemMemory + Offset);
            if (Physical.QuadPart == 0)
                return FALSE;
            *PageAddress = GpuVaPteAddress(
                               (ULONGLONG)Physical.QuadPart);
            return TRUE;
        }
        *SegmentId = Allocation->SegmentId;
        *PageAddress = GpuVaPteAddress(
                           Allocation->SegmentOffset + Offset);
        return TRUE;
    }

    if (Allocation->SystemMemory != NULL)
        Physical = MmGetPhysicalAddress((PUCHAR)Allocation->SystemMemory + Offset);
    else if (Allocation->Resident &&
             Allocation->PhysicalAddress.QuadPart != 0)
        Physical.QuadPart = Allocation->PhysicalAddress.QuadPart + (LONGLONG)Offset;
    else
        Physical.QuadPart = 0;

    if (Physical.QuadPart == 0)
        return FALSE;
    *PageAddress = GpuVaPteAddress((ULONGLONG)Physical.QuadPart);
    return TRUE;
}

/*
 * GpuVaClearTableSpan
 * Clear the entries of Table over [Start, End), which lies inside the table's
 * coverage.  A Zero entry wholly inside the span is cleared at its own level;
 * one the span covers only in part is first split into a Zero child table.
 * Caller MUST hold GpuVaLock.
 */
static VOID
GpuVaClearTableSpan(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End)
{
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    ULONGLONG EntryCoverage = 1ULL << GpuVaLevelShift(Adapter, Table->Level);
    ULONGLONG Va;
    ULONGLONG Next;

    ASSERT(Start < End);
    ASSERT(Start >= Table->CoverageBase);

    for (Va = Start; Va < End; Va = Next)
    {
        ULONGLONG EntryBase = Va & ~(EntryCoverage - 1ULL);
        ULONG Index = GpuVaPteIndexFor(Adapter, Va, Table->Level);
        PDXGKRNL_GPUVA_PAGE_TABLE Child;

        Next = min(End, EntryBase + EntryCoverage);
        ASSERT(Next > Va);
        if (Index >= Table->EntryCount)
            return;
        if (Table->Level == 0)
        {
            Table->Entries[Index].Flags = 0;
            Table->Entries[Index].PageAddress = 0;
            GpuVaMarkChunkPage(Table, Index, FALSE);
            (VOID)GpuVaNotifyPageTableUpdate(Process, Table, Index, 1, EntryBase);
            continue;
        }
        Child = Table->Children[Index];
        if (Child == NULL)
        {
            if (!GpuVaEntryIsZero(&Table->Entries[Index]))
                continue;
            if (Va != EntryBase || Next != EntryBase + EntryCoverage)
                Child = GpuVaEnsureChildTable(Process, Table, Index, EntryBase);
            if (Child == NULL)
            {
                /* FIXME: a partial clear that cannot split the Zero entry clears the whole entry */
                Table->Entries[Index].Flags = 0;
                Table->Entries[Index].PageTableAddress = 0;
                (VOID)GpuVaNotifyPageTableUpdate(Process, Table, Index, 1, EntryBase);
                continue;
            }
        }
        GpuVaClearTableSpan(Process, Child, Va, Next);
    }
}

/*
 * GpuVaClearPteSpan
 * Clear the translation over [Address, Address + SizeInBytes).  Never
 * allocates a table for never-mapped space.
 * Caller MUST hold GpuVaLock.
 */
static VOID
GpuVaClearPteSpan(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG SizeInBytes)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Root = (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;

    if (SizeInBytes == 0 || Root == NULL || Process->Adapter == NULL ||
        !Process->Adapter->PageTableLevelsValid || Address > MAXULONGLONG - SizeInBytes)
    {
        return;
    }
    GpuVaClearTableSpan(Process, Root, Address, Address + SizeInBytes);
}

/*
 * GpuVaWriteZeroTableSpan
 * Make [Start, End) of Table read as zero.  Where the span covers a whole
 * upper-level entry that has no child and the GPU MMU takes Zero at every
 * level, the entry itself becomes Zero; elsewhere the walk descends to leaf
 * Zero PTEs.  *Done advances past every completed entry.
 * Caller MUST hold GpuVaLock.
 */
static NTSTATUS
GpuVaWriteZeroTableSpan(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ ULONGLONG Start,
    _In_ ULONGLONG End,
    _Inout_ PULONGLONG Done)
{
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;
    ULONGLONG EntryCoverage = 1ULL << GpuVaLevelShift(Adapter, Table->Level);
    ULONGLONG Va;
    ULONGLONG Next;
    NTSTATUS Status;

    ASSERT(Start < End);
    ASSERT(Start >= Table->CoverageBase);
    ASSERT(*Done == Start);

    for (Va = Start; Va < End; Va = Next)
    {
        ULONGLONG EntryBase = Va & ~(EntryCoverage - 1ULL);
        ULONG Index = GpuVaPteIndexFor(Adapter, Va, Table->Level);
        PDXGKRNL_GPUVA_PAGE_TABLE Child;

        Next = min(End, EntryBase + EntryCoverage);
        ASSERT(Next > Va);
        if (Index >= Table->EntryCount)
            return STATUS_INVALID_PARAMETER;
        if (Table->Level == 0)
        {
            GpuVaSetZeroEntry(&Table->Entries[Index]);
            GpuVaMarkChunkPage(Table, Index, FALSE);
            Status = GpuVaNotifyPageTableUpdate(Process, Table, Index, 1, EntryBase);
            if (!NT_SUCCESS(Status))
            {
                Table->Entries[Index].Flags = 0;
                Table->Entries[Index].PageAddress = 0;
                return Status;
            }
            *Done = Next;
            continue;
        }
        Child = Table->Children[Index];
        if (Child == NULL &&
            Va == EntryBase && Next == EntryBase + EntryCoverage &&
            GpuVaUpperZeroSupported(Adapter))
        {
            GpuVaSetZeroEntry(&Table->Entries[Index]);
            Status = GpuVaNotifyPageTableUpdate(Process, Table, Index, 1, EntryBase);
            if (!NT_SUCCESS(Status))
            {
                Table->Entries[Index].Flags = 0;
                Table->Entries[Index].PageTableAddress = 0;
                return Status;
            }
            *Done = Next;
            continue;
        }
        if (Child == NULL && GpuVaEntryIsZero(&Table->Entries[Index]))
        {
            *Done = Next;
            continue;
        }
        if (Child == NULL)
        {
            Child = GpuVaEnsureChildTable(Process, Table, Index, EntryBase);
            if (Child == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;
        }
        Status = GpuVaWriteZeroTableSpan(Process, Child, Va, Next, Done);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(*Done == Next);
    }
    return STATUS_SUCCESS;
}

/*
 * GpuVaWritePteSpan
 * Write leaf PTEs for [Address, Address + SizeInBytes).  With an allocation
 * the PTEs become valid pointers at the backing system pages honouring the
 * protection; with Protection.Zero they become Zero PTEs; with NoAccess the
 * span is cleared.  Rolls the span back on mid-walk allocation failure.
 * Caller MUST hold GpuVaLock.
 */
static NTSTATUS
GpuVaWritePteSpan(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG SizeInBytes,
    _In_opt_ PDXGKVMM_ALLOCATION Allocation,
    _In_ ULONGLONG AllocationOffset,
    _In_ D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection)
{
    ULONGLONG Offset;

    if (Allocation == NULL && Protection.NoAccess)
    {
        GpuVaClearPteSpan(Process, Address, SizeInBytes);
        return STATUS_SUCCESS;
    }
    if (Allocation == NULL)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Root = (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;
        ULONGLONG Done = Address;
        NTSTATUS Status;

        if (SizeInBytes == 0)
            return STATUS_SUCCESS;
        if (Root == NULL || Process->Adapter == NULL || !Process->Adapter->PageTableLevelsValid ||
            Address > MAXULONGLONG - SizeInBytes)
        {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Status = GpuVaWriteZeroTableSpan(Process, Root, Address, Address + SizeInBytes, &Done);
        if (!NT_SUCCESS(Status) && Done > Address)
            GpuVaClearPteSpan(Process, Address, Done - Address);
        return Status;
    }

    for (Offset = 0; Offset < SizeInBytes; Offset += GPUVA_PAGE_SIZE)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Leaf =
            GpuVaGetLeafTable(Process, Address + Offset, TRUE);
        DXGK_PTE Pte;

        if (Leaf == NULL)
        {
            GpuVaClearPteSpan(Process, Address, Offset);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        RtlZeroMemory(&Pte, sizeof(Pte));
        if (Allocation != NULL)
        {
            ULONG SegmentId;
            ULONGLONG PageAddress;

            if (!GpuVaAllocationPageAddress(Allocation,
                                            AllocationOffset + Offset,
                                            &SegmentId,
                                            &PageAddress))
            {
                GpuVaClearPteSpan(Process, Address, Offset);
                return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
            }
            Pte.Valid = 1;
            Pte.CacheCoherent =
                Process->Adapter->GpuMmuCaps.CacheCoherentMemorySupported &&
                Allocation->Cached ? 1 : 0;
            /* Protection bits are only valid when the miniport advertised
             * support for them in DXGK_GPUMMUCAPS.  Intel's N100 node reports
             * neither capability; emitting ReadOnly/NoExecute there creates
             * PTE encodings the hardware contract does not define. */
            Pte.ReadOnly =
                Process->Adapter->GpuMmuCaps.ReadOnlyMemorySupported &&
                !Protection.Write;
            Pte.NoExecute =
                Process->Adapter->GpuMmuCaps.NoExecuteMemorySupported &&
                !Protection.Execute;
            Pte.Segment = SegmentId;
            Pte.PageAddress = PageAddress;
        }
        else
        {
            Pte.Valid = 1;
            Pte.Zero = 1;
        }

        {
            ULONG Index = GpuVaPteIndexFor(Process->Adapter, Address + Offset, 0);

            Leaf->Entries[Index] = Pte;
            GpuVaMarkAllocationPage(Process, Leaf, Index, Allocation, (ULONG)Pte.Segment);
            if (!NT_SUCCESS(GpuVaNotifyPageTableUpdate(Process,
                                                       Leaf,
                                                       Index,
                                                       1,
                                                       Address + Offset)))
            {
                Leaf->Entries[Index].Flags = 0;
                Leaf->Entries[Index].PageAddress = 0;
                GpuVaMarkChunkPage(Leaf, Index, FALSE);
                GpuVaClearPteSpan(Process, Address, Offset);
                return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
            }
        }
    }
    return STATUS_SUCCESS;
}

/*
 * GpuVaRewriteSpanPtes
 * Re-derive the leaf PTEs for [Address, Address + SizeInBytes) from the
 * authoritative range list: mapped ranges point at their allocation's
 * backing pages, Zero-protected reservations become Zero PTEs, everything
 * else (NoAccess, plain reservations, gaps) is cleared.  A subrange whose
 * allocation vanished or whose tables cannot grow is cleared and the
 * failure reported, so the GPU faults instead of reading stale pages.
 * Caller MUST hold GpuVaLock.
 */
static NTSTATUS
GpuVaRewriteSpanPtes(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG SizeInBytes)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    D3DGPU_VIRTUAL_ADDRESS Cursor;
    NTSTATUS FinalStatus = STATUS_SUCCESS;
    PLIST_ENTRY Entry;

    if (!GpuVaGetRangeEnd(Address, SizeInBytes, &EndAddress))
        return STATUS_INVALID_PARAMETER;

    Cursor = Address;
    for (Entry = GpuVaFirstRangeEntry(Process, Address);
         Entry != &Process->GpuVaRangeList && Cursor < EndAddress;
         Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS RangeEnd;
        D3DGPU_VIRTUAL_ADDRESS OverlapEnd;
        ULONGLONG OverlapSize;
        NTSTATUS Status;

        if (!GpuVaGetRangeEnd(Range->GpuVirtualAddress, Range->SizeInBytes, &RangeEnd))
            continue;
        if (RangeEnd <= Cursor)
            continue;
        if (Range->GpuVirtualAddress >= EndAddress)
            break;
        if (Range->GpuVirtualAddress > Cursor)
        {
            GpuVaClearPteSpan(Process, Cursor, Range->GpuVirtualAddress - Cursor);
            Cursor = Range->GpuVirtualAddress;
        }
        OverlapEnd = min(RangeEnd, EndAddress);
        OverlapSize = OverlapEnd - Cursor;

        if (Range->State == GpuVaStateMapped)
        {
            if (Range->Binding != NULL && Range->Binding->BackingAllocation != NULL &&
                (Range->Binding->BackingAllocation->SystemMemory != NULL || Range->Binding->BackingAllocation->Resident))
                Status = GpuVaWritePteSpan(Process, Cursor, OverlapSize, Range->Binding->BackingAllocation, Range->AllocationOffset + (Cursor - Range->GpuVirtualAddress), Range->Protection);
            else
                Status = STATUS_NOT_SUPPORTED;
            if (!NT_SUCCESS(Status))
            {
                GpuVaClearPteSpan(Process, Cursor, OverlapSize);
                FinalStatus = Status;
            }
        }
        else if (Range->Protection.Zero)
        {
            Status = GpuVaWritePteSpan(Process, Cursor, OverlapSize, NULL, 0, Range->Protection);
            if (!NT_SUCCESS(Status))
            {
                GpuVaClearPteSpan(Process, Cursor, OverlapSize);
                FinalStatus = Status;
            }
        }
        else
        {
            GpuVaClearPteSpan(Process, Cursor, OverlapSize);
        }
        Cursor = OverlapEnd;
    }
    if (Cursor < EndAddress)
        GpuVaClearPteSpan(Process, Cursor, EndAddress - Cursor);
    return FinalStatus;
}

/*
 * GpuVaOperationSpan
 * Target VA span of an update operation (destination span for COPY).
 */
static BOOLEAN
GpuVaOperationSpan(
    _In_ CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operation,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *Address,
    _Out_ ULONGLONG *Size)
{
    switch (Operation->OperationType)
    {
        case D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP:
            *Address = Operation->Map.BaseAddress;
            *Size = Operation->Map.SizeInBytes;
            return TRUE;
        case D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP:
            *Address = Operation->Unmap.BaseAddress;
            *Size = Operation->Unmap.SizeInBytes;
            return TRUE;
        case D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY:
            *Address = Operation->Copy.DestAddress;
            *Size = Operation->Copy.SizeInBytes;
            return TRUE;
        case D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT:
            *Address = Operation->MapProtect.BaseAddress;
            *Size = Operation->MapProtect.SizeInBytes;
            return TRUE;
        default:
            *Address = 0;
            *Size = 0;
            return FALSE;
    }
}


/* PROCESS LIFECYCLE **********************************************************/

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
static BOOLEAN
DxgkpGpuVaProcessDdiTableAvailable(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return Adapter != NULL &&
           Adapter->MiniportContext != NULL &&
           !Adapter->MiniportContext->UseDodLayout &&
           DxgkCapsCoreInterfaceVersionAtLeast(
               Adapter->MiniportContext->InitData.s.Version,
               DXGK_CAPS_CORE_LEVEL_WDDM_2_0);
}
#endif

/*
 * DxgkGpuVaCreateProcess
 *
 * Called when a process first uses the GPU.  Initializes the per-process
 * GPU VA space and calls DxgkDdiCreateProcess on the miniport.
 */
NTSTATUS
DxgkGpuVaCreateProcess(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ PDXGKRNL_PROCESS  Process)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    DPRINT("DxgkGpuVaCreateProcess: Adapter=%p Process=%p\n",
           Adapter, Process);

    ASSERT(Adapter != NULL);
    ASSERT(Process != NULL);

    /* Adapter/process ownership exists at every selected driver-model level. */
    Process->Adapter = Adapter;

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    /* Initialize the WDDM 2.0 GPU VA space. */
    GpuVaInitializeRanges(Process);
    InitializeListHead(&Process->GpuVaPinList);
    InitializeListHead(&Process->FenceStoragePageList);
    ExInitializeFastMutex(&Process->GpuVaLock);
    KeInitializeMutex(&Process->PageTableFlushMutex, 0);
    KeInitializeSpinLock(&Process->PageTableIdleLock);
    InitializeListHead(&Process->PageTableIdleWaiters);
    Process->PageTableFenceId = 0;
    Process->PageTableUpdateSequence = 0;
    Process->PageTableUpdatePending = FALSE;
    Process->PageTableResendSpan = FALSE;
    Process->PageTableUpdateStart = 0;
    Process->PageTableUpdateEnd = 0;
    Process->GpuVaTotalReserved = 0;
    Process->GpuVaTotalMapped   = 0;
    Process->GpuVaRangeCount    = 0;
    Process->ResidencyBudget    = 0;  /* 0 = no limit */
    Process->ResidentBytes      = 0;

    KeInitializeEvent(&Process->ResidencyBudgetEvent,
                      NotificationEvent, FALSE);

    Process->hMiniportProcess   = NULL;
    Process->MiniportProcessCreated = FALSE;
    Process->hRootPageTable     = NULL;
    RtlZeroMemory(&Process->RootPageTableAddress,
                  sizeof(Process->RootPageTableAddress));
    Process->RootPageTableEntries = 0;
    Process->RootPageTableProgrammed = FALSE;
    InitializeListHead(&Process->GpuVaPageTableList);
    InitializeListHead(&Process->GpuVaChangedTableList);
    Process->GpuVaChangedTableCount = 0;
    Process->GpuVaPageTableCount = 0;
    Process->GpuVaPageTableBytes = 0;
    Process->GpuVaPageTableRefused = FALSE;
    Process->GpuVaPageTableBudget = max(GPUVA_MIN_PAGE_TABLE_BUDGET,
        ((ULONGLONG)SharedUserData->NumberOfPhysicalPages << PAGE_SHIFT) / 8);

    DxgkGpuVaReapRetiredPageTables(Adapter, FALSE);

    /* Call the miniport's DxgkDdiCreateProcess if this table exposes it. */
    if (DxgkpGpuVaProcessDdiTableAvailable(Adapter) &&
        DXGK_CB_FULL(Adapter, DxgkDdiCreateProcess) != NULL)
    {
        DXGKARG_CREATEPROCESS CreateArgs;
        BOOLEAN SystemProcess;
        BOOLEAN GdiProcess;

        if (DXGK_CB_FULL(Adapter, DxgkDdiDestroyProcess) == NULL)
            return STATUS_NOT_SUPPORTED;

        RtlZeroMemory(&CreateArgs, sizeof(CreateArgs));
        CreateArgs.hDxgkProcess = (HANDLE)Process;
        CreateArgs.Flags.Value  = 0;
        /* CDD renders from the System process here; Windows runs it in the GDI process */
        DxgkGpuVaCoreProcessKind(Process->PagingProcess,
                                 PsIsSystemProcess(Process->Process),
                                 &SystemProcess,
                                 &GdiProcess);
        CreateArgs.Flags.SystemProcess = SystemProcess ? 1 : 0;
        CreateArgs.Flags.GdiProcess = GdiProcess ? 1 : 0;
        CreateArgs.NumPasid     = 0;
        CreateArgs.pPasid       = NULL;

        if (!DxgkAcquireKmdCall(Adapter))
            return STATUS_DELETE_PENDING;
        Status = DXGK_CB_FULL(Adapter, DxgkDdiCreateProcess)(
                     Adapter->MiniportDeviceContext,
                     &CreateArgs);
        DxgkReleaseKmdCall(Adapter);

        if (NT_SUCCESS(Status))
        {
            Process->hMiniportProcess = CreateArgs.hKmdProcess;
            Process->MiniportProcessCreated = TRUE;
            DPRINT("DxgkGpuVaCreateProcess: miniport process=%p\n",
                   Process->hMiniportProcess);
        }
        else
        {
            DPRINT1("DxgkGpuVaCreateProcess: DxgkDdiCreateProcess failed "
                    "0x%08lx\n", Status);
            return Status;
        }
    }
#endif

    DPRINT("DxgkGpuVaCreateProcess: success\n");
    return Status;
}


static BOOLEAN
GpuVaOperationTouches(
    _In_ CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operation,
    _In_ D3DGPU_VIRTUAL_ADDRESS Start,
    _In_ D3DGPU_VIRTUAL_ADDRESS End)
{
    D3DGPU_VIRTUAL_ADDRESS Address;
    ULONGLONG Size;

    if (GpuVaOperationSpan(Operation, &Address, &Size) && Address < End && Start < Address + Size)
        return TRUE;
    return Operation->OperationType == D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY &&
           Operation->Copy.SourceAddress < End && Start < Operation->Copy.SourceAddress + Operation->Copy.SizeInBytes;
}

/* Operations that wait on a freed address are ignored; the rest of their update still runs. */
static VOID
GpuVaDropPendingOperationsLocked(
    _Inout_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    PLIST_ENTRY Entry;

    ASSERT(Size != 0);
    ASSERT(Address <= MAXULONGLONG - Size);
    for (Entry = Process->GpuVaPendingUpdateList.Flink; Entry != &Process->GpuVaPendingUpdateList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_PENDING_UPDATE Pending = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PENDING_UPDATE, Link);
        UINT Kept = 0;
        UINT Index;

        for (Index = 0; Index < Pending->NumOperations; ++Index)
        {
            if (!GpuVaOperationTouches(&Pending->Operations[Index], Address, Address + Size))
                Pending->Operations[Kept++] = Pending->Operations[Index];
        }
        ASSERT(Kept <= Pending->NumOperations);
        Pending->NumOperations = Kept;
    }
}

/*
 * DxgkGpuVaDestroyProcess
 *
 * Tears down the per-process GPU VA space.  Frees all VA ranges and
 * calls DxgkDdiDestroyProcess on the miniport.
 */
VOID
DxgkGpuVaDestroyProcess(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ PDXGKRNL_PROCESS  Process)
{
    PAGED_CODE();

    DPRINT("DxgkGpuVaDestroyProcess: Adapter=%p Process=%p\n",
           Adapter, Process);

    if (Process == NULL)
        return;

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    DxgkSyncDetachProcessFenceStorage(Process);

    /* Free all GPU VA ranges. */
    ExAcquireFastMutex(&Process->GpuVaLock);
    ASSERT(IsListEmpty(&Process->GpuVaPendingUpdateList));
    {
        while (!IsListEmpty(&Process->GpuVaRangeList))
        {
            PDXGKRNL_GPUVA_RANGE Range =
                CONTAINING_RECORD(Process->GpuVaRangeList.Flink, DXGKRNL_GPUVA_RANGE, RangeListEntry);

            GpuVaRemoveRange(Process, Range);
            GpuVaFreeRange(Range);
        }
        ASSERT(Process->GpuVaRangeCount == 0);
    }
    ExReleaseFastMutex(&Process->GpuVaLock);

    ExAcquireFastMutex(&Process->GpuVaLock);
    GpuVaPinFreeAll(Process);
    ExReleaseFastMutex(&Process->GpuVaLock);

    /* Free the software page tables (root included).  Releasing a table's
     * placement is a paging submission, so this runs outside GpuVaLock;
     * teardown owns the process exclusively at this point. */
    if (Process->PageTableFenceId != 0 &&
        !NT_SUCCESS(DxgkPagingWaitForFence(Adapter, Process->PageTableFenceId, GPUVA_PAGING_SYNC_TIMEOUT_MS)))
    {
        GpuVaRetirePageTables(Adapter, Process);
    }
    GpuVaFreePageTables(Process);
    DxgkGpuVaReapRetiredPageTables(Adapter, FALSE);

    /*
     * A successful CreateProcess owns one DestroyProcess callback even when
     * the miniport selected NULL as its opaque process context.
     */
    if (Process->MiniportProcessCreated)
    {
        if (DxgkpGpuVaProcessDdiTableAvailable(Adapter) &&
            DXGK_CB_FULL(Adapter, DxgkDdiDestroyProcess) != NULL &&
            DxgkAcquireMiniportCallback(Adapter))
        {
            NTSTATUS Status = STATUS_UNSUCCESSFUL;

            Status = DXGK_CB_FULL(Adapter, DxgkDdiDestroyProcess)(
                         Adapter->MiniportDeviceContext,
                         Process->hMiniportProcess);
            DxgkReleaseMiniportCallback(Adapter);

            if (!NT_SUCCESS(Status))
            {
                DPRINT1("DxgkGpuVaDestroyProcess: "
                        "DxgkDdiDestroyProcess failed 0x%08lx\n",
                        Status);
            }
        }

        Process->MiniportProcessCreated = FALSE;
        Process->hMiniportProcess = NULL;
    }

    Process->GpuVaRangeCount = 0;
#endif

    DPRINT("DxgkGpuVaDestroyProcess: done\n");
}


/* GPU VA RANGE MANAGEMENT ****************************************************/

/*
 * Plan a reservation without changing the process GPUVA state.  The win32k
 * bridge publishes the selected address first and then commits the same fixed
 * address through DxgkGpuVaReserve.  A failed user copy therefore cannot leave
 * an unreachable reservation behind.
 */
static D3DGPU_VIRTUAL_ADDRESS
GpuVaAddressSpaceEnd(
    _In_ PDXGKRNL_PROCESS Process)
{
    PDXGKRNL_ADAPTER Adapter = Process->Adapter;

    if (Adapter != NULL && Adapter->GpuMmuCapsValid &&
        Adapter->GpuMmuCaps.VirtualAddressBitCount != 0 &&
        Adapter->GpuMmuCaps.VirtualAddressBitCount < 64)
        return 1ULL << Adapter->GpuMmuCaps.VirtualAddressBitCount;
    return GPUVA_DEFAULT_SPACE_SIZE;
}

static VOID
GpuVaNoteDriverWindow(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS MaxAddress)
{
    volatile LONG64 *Window = &Process->Adapter->GpuVaDriverWindow;
    LONG64 Seen = InterlockedCompareExchange64(Window, 0, 0);
    LONG64 Wanted = (LONG64)DxgkGpuVaCoreDriverWindow((ULONGLONG)Seen, MaxAddress, GpuVaAddressSpaceEnd(Process));

    ASSERT(Wanted >= Seen);
    while (Wanted > Seen)
    {
        const LONG64 Previous = InterlockedCompareExchange64(Window, Wanted, Seen);

        if (Previous == Seen)
            return;
        Seen = Previous;
    }
}

static D3DGPU_VIRTUAL_ADDRESS
GpuVaFindUserRegion(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS MinAddress,
    _In_ D3DGPU_VIRTUAL_ADDRESS MaxAddress,
    _In_ ULONGLONG              Size,
    _In_ ULONGLONG              Alignment)
{
    D3DGPU_VIRTUAL_ADDRESS Address;
    ULONGLONG Floor;
    ULONGLONG DriverWindow = Process->Adapter != NULL ? (ULONGLONG)InterlockedCompareExchange64(&Process->Adapter->GpuVaDriverWindow, 0, 0) : 0;

    if (DxgkGpuVaCoreUnboundedFloor(MinAddress, MaxAddress, GPUVA_START_ADDRESS, GpuVaAddressSpaceEnd(Process), DriverWindow, &Floor))
    {
        ASSERT(Floor > MinAddress);
        ASSERT(Floor < MaxAddress);
        Address = GpuVaFindFreeRegion(Process, Floor, MaxAddress, Size, Alignment);
        if (Address != 0)
            return Address;
    }
    return GpuVaFindFreeRegion(Process, MinAddress, MaxAddress, Size, Alignment);
}

/*
 * DxgkGpuVaReserve
 *
 * Reserve a region of GPU VA space without mapping it to any allocation.
 * If BaseAddress is 0, a free region is found automatically.
 * On success, *OutAddress receives the actual VA.
 */
NTSTATUS
DxgkGpuVaReserve(
    _In_  PDXGKRNL_PROCESS         Process,
    _In_  D3DGPU_VIRTUAL_ADDRESS   BaseAddress,
    _In_  D3DGPU_VIRTUAL_ADDRESS   MinAddress,
    _In_  D3DGPU_VIRTUAL_ADDRESS   MaxAddress,
    _In_  ULONGLONG                SizeInBytes,
    _In_  D3DDDIGPUVIRTUALADDRESS_RESERVATION_TYPE ReservationType,
    _In_  UINT64                   DriverProtection,
    _Out_ D3DGPU_VIRTUAL_ADDRESS  *OutAddress)
{
    PDXGKRNL_GPUVA_RANGE Range;
    D3DGPU_VIRTUAL_ADDRESS ActualAddress;
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection;
    NTSTATUS Status;

    PAGED_CODE();

    DPRINT("DxgkGpuVaReserve: Process=%p Base=0x%I64x Size=0x%I64x\n",
           Process, BaseAddress, SizeInBytes);

    if (Process == NULL || OutAddress == NULL || SizeInBytes == 0 || (SizeInBytes & GPUVA_PAGE_MASK) != 0 ||
        ReservationType > D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_COMMIT)
        return STATUS_INVALID_PARAMETER;

    *OutAddress = 0;
    Protection.Value = 0;
    Protection.NoAccess = ReservationType == D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS;
    Protection.Zero = ReservationType == D3DDDIGPUVIRTUALADDRESS_RESERVE_ZERO;
    if (BaseAddress != 0)
    {
        if ((BaseAddress & GPUVA_RESERVATION_MASK) != 0 || BaseAddress < GPUVA_START_ADDRESS || BaseAddress >= GpuVaAddressSpaceEnd(Process) || SizeInBytes > GpuVaAddressSpaceEnd(Process) - BaseAddress)
            return STATUS_INVALID_PARAMETER;
    }
    else
    {
        /*
         * MaximumAddress is an *inclusive* upper bound -- the highest usable
         * byte -- so its low bits are all ones by construction (Intel's ICD
         * passes 0xb801ffffffff).  Requiring it to be allocation-aligned
         * therefore rejected every such request with STATUS_INVALID_PARAMETER,
         * which is what made DxgkCbMapContextAllocation and the GPU VA
         * reservations fail.  Only MinimumAddress names a placement candidate
         * and has to be aligned; convert the inclusive bound to the exclusive
         * limit the search below already assumes.
         */
        if (MinAddress == 0)
            MinAddress = GPUVA_START_ADDRESS;
        if (MaxAddress != 0 && MaxAddress != MAXULONGLONG)
            MaxAddress += 1;
        if (MaxAddress == 0 || MaxAddress > GpuVaAddressSpaceEnd(Process))
            MaxAddress = GpuVaAddressSpaceEnd(Process);
        MinAddress = max(MinAddress, GPUVA_START_ADDRESS);
        if (MinAddress >= MaxAddress || SizeInBytes > MaxAddress - MinAddress)
            return STATUS_INVALID_PARAMETER;
    }

    Range = GpuVaAllocRange();
    if (Range == NULL)
        return STATUS_NO_MEMORY;

    ExAcquireFastMutex(&Process->GpuVaLock);

    if (Process->GpuVaRangeCount >= Process->GpuVaRangeLimit)
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return STATUS_QUOTA_EXCEEDED;
    }

    if (BaseAddress != 0)
    {
        ActualAddress = BaseAddress;

        /* Check for conflicts. */
        if (GpuVaFindOverlapping(Process, ActualAddress, SizeInBytes) != NULL)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            GpuVaFreeRange(Range);
            DPRINT1("DxgkGpuVaReserve: conflict at 0x%I64x\n", ActualAddress);
            return STATUS_CONFLICTING_ADDRESSES;
        }
    }
    else
    {
        /* Find a free region. */
        BOOLEAN Large = Process->Adapter->GpuMmuCapsValid && Process->Adapter->GpuMmuCaps.LargePageSupported && SizeInBytes % DXGKP_GPU_LARGE_PAGE == 0;

        ActualAddress = GpuVaFindUserRegion(Process, MinAddress, MaxAddress, SizeInBytes, Large ? DXGKP_GPU_LARGE_PAGE : GPUVA_RESERVATION_ALIGNMENT);
        if (ActualAddress == 0 && Large)
            ActualAddress = GpuVaFindUserRegion(Process, MinAddress, MaxAddress, SizeInBytes, GPUVA_RESERVATION_ALIGNMENT);
        if (ActualAddress == 0)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            GpuVaFreeRange(Range);
            DPRINT1("DxgkGpuVaReserve: no free VA region for %I64u bytes\n",
                    SizeInBytes);
            return STATUS_NO_MEMORY;
        }
    }

    if (Protection.Zero)
    {
        Status = GpuVaEnsureRootPageTable(Process);
        if (NT_SUCCESS(Status))
            Status = GpuVaWritePteSpan(Process, ActualAddress, SizeInBytes, NULL, 0, Protection);
        if (!NT_SUCCESS(Status))
        {
            GpuVaClearPteSpan(Process, ActualAddress, SizeInBytes);
            ExReleaseFastMutex(&Process->GpuVaLock);
            GpuVaFreeRange(Range);
            return Status;
        }
    }

    /* Populate the range. */
    Range->GpuVirtualAddress = ActualAddress;
    Range->SizeInBytes       = SizeInBytes;
    Range->State             = GpuVaStateReserved;
    Range->hAllocation       = NULL;
    Range->AllocationOffset  = 0;
    Range->Protection        = Protection;
    Range->DriverProtection = DriverProtection;
    Range->ReservationBase   = ActualAddress;
    Range->ReservationSize   = SizeInBytes;
    Range->ReservationDriverProtection = DriverProtection;

    GpuVaInsertRange(Process, Range);
    Process->GpuVaTotalReserved += SizeInBytes;

    ExReleaseFastMutex(&Process->GpuVaLock);

    *OutAddress = ActualAddress;

    DxgkGpuVaRecordEvent('R', ActualAddress, SizeInBytes, 0);
    DPRINT("DxgkGpuVaReserve: reserved at 0x%I64x size=0x%I64x\n",
           ActualAddress, SizeInBytes);

    return STATUS_SUCCESS;
}


static BOOLEAN
GpuVaPageTablesGpuWritten(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process)
{
    return Adapter != NULL &&
           Adapter->PageTablePools != NULL &&
           Adapter->PagingSystemDevice != NULL &&
           Adapter->PagingSystemDevice->ProcessRecord != Process;
}

static NTSTATUS
GpuVaMapSegmentWindow(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG SegmentOffset,
    _In_ ULONGLONG MapBytes,
    _In_ ULONGLONG SizeInBytes,
    _In_ BOOLEAN Use64KPages,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress);

static VOID
GpuVaUnmapSegmentWindow(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address);

static VOID
GpuVaPoolDestroy(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SegmentId,
    _In_ PDXGKP_GPUVA_TABLE_POOL Pool)
{
    PAGED_CODE();
    ASSERT(Pool->Next == NULL);
    DxgkVidMmReleaseSegmentRange(Adapter, SegmentId, (ULONGLONG)(ULONG_PTR)Pool);
    ExFreePoolWithTag(Pool, TAG_DXGK_GPUVA_PT);
}

static NTSTATUS
GpuVaPoolCreate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG Size,
    _Out_ PDXGKP_GPUVA_TABLE_POOL *OutPool)
{
    PDXGKP_GPUVA_TABLE_POOL Pool;
    ULONG Pages = (ULONG)(Size >> PAGE_SHIFT);
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(SegmentId != 0);
    ASSERT(Size >= GPUVA_PAGE_TABLE_POOL_MIN_BYTES);
    ASSERT((Size & (GPUVA_PAGE_TABLE_POOL_ALIGNMENT - 1)) == 0);
    *OutPool = NULL;
    Pool = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(DXGKP_GPUVA_TABLE_POOL, Bits) + ((Pages + 31) / 32) * sizeof(ULONG), TAG_DXGK_GPUVA_PT);
    if (Pool == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Pool->Next = NULL;
    Pool->Size = Size;
    Pool->PagingVa = 0;
    RtlInitializeBitMap(&Pool->Bitmap, Pool->Bits, Pages);
    RtlClearAllBits(&Pool->Bitmap);
    Status = DxgkVidMmReserveSegmentRange(Adapter, SegmentId, Size, GPUVA_PAGE_TABLE_POOL_ALIGNMENT, (ULONGLONG)(ULONG_PTR)Pool, &Pool->SegmentOffset);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Pool, TAG_DXGK_GPUVA_PT);
        return Status;
    }
    *OutPool = Pool;
    return STATUS_SUCCESS;
}

/* Only the first pool may enter an empty list: later the list is empty because the adapter stops. */
static BOOLEAN
GpuVaPoolPublish(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_GPUVA_TABLE_POOL Pool,
    _In_ BOOLEAN First)
{
    BOOLEAN Published;

    ASSERT(Pool->Next == NULL);
    ASSERT(Pool->PagingVa != 0);
    ExAcquireFastMutex(&Adapter->PageTablePoolLock);
    ASSERT(!First || Adapter->PageTablePools == NULL);
    Published = First || Adapter->PageTablePools != NULL;
    if (Published)
    {
        Pool->Next = Adapter->PageTablePools;
        InterlockedExchangePointer((PVOID volatile *)&Adapter->PageTablePools, Pool);
    }
    ExReleaseFastMutex(&Adapter->PageTablePoolLock);
    return Published;
}

/* The caller may hold a client's PageTableFlushMutex. The paging process never waits for a client, so its own is taken inside. */
static NTSTATUS
GpuVaPoolGrow(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Bytes)
{
    PDXGKRNL_PROCESS PagingProcess = Adapter->PagingSystemDevice->ProcessRecord;
    PDXGKP_GPUVA_TABLE_POOL Pool = NULL;
    ULONG SegmentId = Adapter->PageTablePoolSegmentId;
    ULONGLONG Size;
    NTSTATUS Status = STATUS_NO_MEMORY;

    PAGED_CODE();
    ASSERT(PagingProcess != NULL);
    ASSERT(!Adapter->PagingProcessInitializing);
    for (Size = GPUVA_PAGE_TABLE_POOL_BYTES; Size >= max((ULONGLONG)Bytes, GPUVA_PAGE_TABLE_POOL_MIN_BYTES); Size /= 2)
    {
        Status = GpuVaPoolCreate(Adapter, SegmentId, Size, &Pool);
        if (NT_SUCCESS(Status))
            break;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Status = GpuVaMapSegmentWindow(PagingProcess, SegmentId, Pool->SegmentOffset, Size, Size, FALSE, &Pool->PagingVa);
    if (NT_SUCCESS(Status))
    {
        Status = DxgkpGpuVaFlushPageTableUpdatesOnce(PagingProcess, Adapter->PagingSystemDevice, NULL);
        if (NT_SUCCESS(Status) && !GpuVaPoolPublish(Adapter, Pool, FALSE))
            Status = STATUS_DELETE_PENDING;
        if (!NT_SUCCESS(Status))
            GpuVaUnmapSegmentWindow(PagingProcess, Pool->PagingVa);
    }
    if (!NT_SUCCESS(Status))
    {
        GpuVaPoolDestroy(Adapter, SegmentId, Pool);
        return Status;
    }
    DXGKRNL_TRACE("DxgkGpuVa: page-table pool grows by 0x%I64x bytes at segment=%lu offset=0x%I64x paging-va=0x%I64x\n",
                  Size, SegmentId, Pool->SegmentOffset, Pool->PagingVa);
    return STATUS_SUCCESS;
}

static BOOLEAN
GpuVaPoolTake(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Pages,
    _In_ ULONG Step,
    _Out_ PULONGLONG OutSegmentOffset,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutPagingVa)
{
    PDXGKP_GPUVA_TABLE_POOL Pool;
    BOOLEAN Found = FALSE;
    ULONG Index;

    ExAcquireFastMutex(&Adapter->PageTablePoolLock);
    for (Pool = Adapter->PageTablePools; Pool != NULL && !Found; Pool = Pool->Next)
    {
        for (Index = 0; Index + Pages <= Pool->Bitmap.SizeOfBitMap; Index += Step)
        {
            if (!RtlAreBitsClear(&Pool->Bitmap, Index, Pages))
                continue;
            RtlSetBits(&Pool->Bitmap, Index, Pages);
            *OutSegmentOffset = Pool->SegmentOffset + ((ULONGLONG)Index << PAGE_SHIFT);
            *OutPagingVa = Pool->PagingVa + ((ULONGLONG)Index << PAGE_SHIFT);
            Found = TRUE;
            break;
        }
    }
    ExReleaseFastMutex(&Adapter->PageTablePoolLock);
    return Found;
}

static NTSTATUS
GpuVaPoolAllocate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Bytes,
    _In_ ULONG Alignment,
    _Out_ PULONGLONG OutSegmentOffset,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutPagingVa)
{
    ULONG Pages = (ULONG)(ROUND_TO_PAGES(Bytes) >> PAGE_SHIFT);
    ULONG Step = max(Alignment, (ULONG)PAGE_SIZE) >> PAGE_SHIFT;
    NTSTATUS Status;

    PAGED_CODE();
    *OutSegmentOffset = 0;
    *OutPagingVa = 0;
    if (Pages == 0 || (Step & (Step - 1)) != 0)
        return STATUS_INVALID_PARAMETER;

    while (!GpuVaPoolTake(Adapter, Pages, Step, OutSegmentOffset, OutPagingVa))
    {
        Status = GpuVaPoolGrow(Adapter, Bytes);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkGpuVa: page-table pool exhausted for %lu bytes 0x%08lX\n", Bytes, Status);
            return Status;
        }
    }
    return STATUS_SUCCESS;
}

static VOID
GpuVaPoolFree(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONGLONG SegmentOffset,
    _In_ ULONG Bytes)
{
    ULONG Pages = (ULONG)(ROUND_TO_PAGES(Bytes) >> PAGE_SHIFT);
    PDXGKP_GPUVA_TABLE_POOL Pool;

    if (Adapter == NULL || Adapter->PageTablePools == NULL)
        return;
    ExAcquireFastMutex(&Adapter->PageTablePoolLock);
    for (Pool = Adapter->PageTablePools; Pool != NULL; Pool = Pool->Next)
    {
        if (SegmentOffset < Pool->SegmentOffset || SegmentOffset - Pool->SegmentOffset >= Pool->Size)
            continue;
        ASSERT(Pages <= Pool->Bitmap.SizeOfBitMap - (ULONG)((SegmentOffset - Pool->SegmentOffset) >> PAGE_SHIFT));
        RtlClearBits(&Pool->Bitmap, (ULONG)((SegmentOffset - Pool->SegmentOffset) >> PAGE_SHIFT), Pages);
        break;
    }
    ExReleaseFastMutex(&Adapter->PageTablePoolLock);
}

static NTSTATUS
GpuVaMapSegmentWindow(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG SegmentOffset,
    _In_ ULONGLONG MapBytes,
    _In_ ULONGLONG SizeInBytes,
    _In_ BOOLEAN Use64KPages,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress)
{
    PDXGKRNL_GPUVA_RANGE Range;
    D3DGPU_VIRTUAL_ADDRESS Address = 0;
    ULONGLONG Offset = 0;
    NTSTATUS Status;

    *OutAddress = 0;
    ASSERT(!Use64KPages || GpuVaSegmentHas64KPages(Process->Adapter, SegmentId));
    ASSERT(!Use64KPages || (SegmentOffset | MapBytes) % DXGKP_GPU_PAGE_64K == 0);
    Range = GpuVaAllocRange();
    if (Range == NULL)
        return STATUS_NO_MEMORY;

    ExAcquireFastMutex(&Process->GpuVaLock);
    Status = GpuVaEnsureRootPageTable(Process);
    if (NT_SUCCESS(Status))
    {
        Address = GpuVaFindFreeRegion(Process,
                                      GPUVA_START_ADDRESS,
                                      GpuVaAddressSpaceEnd(Process),
                                      SizeInBytes,
                                      GPUVA_RESERVATION_ALIGNMENT);
        if (Address == 0)
            Status = STATUS_NO_MEMORY;
    }
    for (; NT_SUCCESS(Status) && Offset < MapBytes; Offset += GPUVA_PAGE_SIZE)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Leaf = GpuVaGetLeafTable(Process, Address + Offset, TRUE);
        ULONG Index;

        if (Leaf == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        Index = GpuVaPteIndexFor(Process->Adapter, Address + Offset, 0);
        RtlZeroMemory(&Leaf->Entries[Index], sizeof(Leaf->Entries[Index]));
        GpuVaMarkChunkPage(Leaf, Index, Use64KPages);
        Leaf->Entries[Index].Valid = 1;
        Leaf->Entries[Index].CacheCoherent =
            SegmentId == 0 && Process->Adapter->GpuMmuCaps.CacheCoherentMemorySupported ? 1 : 0;
        Leaf->Entries[Index].Segment = SegmentId;
        Leaf->Entries[Index].PageAddress = GpuVaPteAddress(SegmentOffset + Offset);
        Status = GpuVaNotifyPageTableUpdate(Process, Leaf, Index, 1, Address + Offset);
    }
    if (!NT_SUCCESS(Status))
    {
        if (Address != 0 && Offset != 0)
            GpuVaClearPteSpan(Process, Address, Offset);
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return Status;
    }

    Range->GpuVirtualAddress = Address;
    Range->SizeInBytes = SizeInBytes;
    Range->State = GpuVaStateReserved;
    Range->hAllocation = NULL;
    Range->AllocationOffset = 0;
    Range->Protection.Value = 0;
    Range->Protection.SystemUseOnly = 1;
    Range->DriverProtection = 0;
    Range->ReservationBase = Address;
    Range->ReservationSize = SizeInBytes;
    GpuVaInsertRange(Process, Range);
    Process->GpuVaTotalReserved += SizeInBytes;
    ExReleaseFastMutex(&Process->GpuVaLock);

    DxgkGpuVaRecordEvent('R', Address, SizeInBytes, 0);
    *OutAddress = Address;
    return STATUS_SUCCESS;
}

static VOID
GpuVaUnmapSegmentWindow(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address)
{
    PDXGKRNL_GPUVA_RANGE Range;

    ExAcquireFastMutex(&Process->GpuVaLock);
    Range = GpuVaFindOverlapping(Process, Address, 1);
    if (Range != NULL && Range->GpuVirtualAddress == Address)
    {
        GpuVaRemoveRange(Process, Range);
        GpuVaClearPteSpan(Process, Address, Range->SizeInBytes);
        Process->GpuVaTotalReserved -= min(Range->SizeInBytes, Process->GpuVaTotalReserved);
        GpuVaFreeRange(Range);
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
}

/* PAGING SCRATCH MAPPINGS ***************************************************/

/*
 * Maps the pages of Mdl into Process at a fresh range, like
 * GpuVaMapSegmentWindow does for a segment window.  System pages are named
 * by physical address (segment 0).
 */
static NTSTATUS
GpuVaMapPageList(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PMDL Mdl,
    _In_ ULONGLONG MapBytes,
    _In_ ULONGLONG SizeInBytes,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress)
{
    PDXGKRNL_GPUVA_RANGE Range;
    PPFN_NUMBER Pfns = MmGetMdlPfnArray(Mdl);
    ULONG PageCount = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl));
    D3DGPU_VIRTUAL_ADDRESS Address = 0;
    ULONGLONG Offset = 0;
    NTSTATUS Status;

    *OutAddress = 0;
    if ((MapBytes >> PAGE_SHIFT) > PageCount)
        return STATUS_INVALID_PARAMETER;
    Range = GpuVaAllocRange();
    if (Range == NULL)
        return STATUS_NO_MEMORY;

    ExAcquireFastMutex(&Process->GpuVaLock);
    Status = GpuVaEnsureRootPageTable(Process);
    if (NT_SUCCESS(Status))
    {
        Address = GpuVaFindFreeRegion(Process,
                                      GPUVA_START_ADDRESS,
                                      GpuVaAddressSpaceEnd(Process),
                                      SizeInBytes,
                                      GPUVA_RESERVATION_ALIGNMENT);
        if (Address == 0)
            Status = STATUS_NO_MEMORY;
    }
    for (; NT_SUCCESS(Status) && Offset < MapBytes; Offset += GPUVA_PAGE_SIZE)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Leaf = GpuVaGetLeafTable(Process, Address + Offset, TRUE);
        ULONG Index;

        if (Leaf == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        Index = GpuVaPteIndexFor(Process->Adapter, Address + Offset, 0);
        RtlZeroMemory(&Leaf->Entries[Index], sizeof(Leaf->Entries[Index]));
        GpuVaMarkChunkPage(Leaf, Index, FALSE);
        Leaf->Entries[Index].Valid = 1;
        Leaf->Entries[Index].CacheCoherent =
            Process->Adapter->GpuMmuCaps.CacheCoherentMemorySupported ? 1 : 0;
        Leaf->Entries[Index].Segment = 0;
        Leaf->Entries[Index].PageAddress =
            GpuVaPteAddress((ULONGLONG)Pfns[Offset >> PAGE_SHIFT] << PAGE_SHIFT);
        Status = GpuVaNotifyPageTableUpdate(Process, Leaf, Index, 1, Address + Offset);
    }
    if (!NT_SUCCESS(Status))
    {
        if (Address != 0 && Offset != 0)
            GpuVaClearPteSpan(Process, Address, Offset);
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return Status;
    }

    Range->GpuVirtualAddress = Address;
    Range->SizeInBytes = SizeInBytes;
    Range->State = GpuVaStateReserved;
    Range->hAllocation = NULL;
    Range->AllocationOffset = 0;
    Range->Protection.Value = 0;
    Range->Protection.SystemUseOnly = 1;
    Range->DriverProtection = 0;
    Range->ReservationBase = Address;
    Range->ReservationSize = SizeInBytes;
    GpuVaInsertRange(Process, Range);
    Process->GpuVaTotalReserved += SizeInBytes;
    ExReleaseFastMutex(&Process->GpuVaLock);

    DxgkGpuVaRecordEvent('R', Address, SizeInBytes, 0);
    *OutAddress = Address;
    return STATUS_SUCCESS;
}

/* The paging process has page tables the GPU walks and a paging device to
 * update them through: virtual paging operations can run in it. */
BOOLEAN
DxgkGpuVaPagingScratchAvailable(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return Adapter != NULL &&
           Adapter->GpuMmuCapsValid &&
           InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) != 0 &&
           Adapter->PagingSystemDevice != NULL &&
           Adapter->PagingSystemDevice->ProcessRecord != NULL &&
           Adapter->PagingSystemContext != NULL &&
           Adapter->PagingSystemContext->RootPageTablePublished &&
           DxgkPagingOperationSupported(Adapter, DxgkPagingOpUpdatePageTable) &&
           DxgkPagingOperationSupported(Adapter, DxgkPagingOpFlushTlb);
}

/*
 * DxgkGpuVaUnmapPagingScratch
 *
 * Takes a scratch mapping out of the paging process and makes that visible
 * (PTEs invalidated, TLB flushed) before the range can be handed out again.
 *
 * IRQL: PASSIVE_LEVEL
 */
VOID
DxgkGpuVaUnmapPagingScratch(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address)
{
    PDXGKRNL_PROCESS PagingProcess;
    NTSTATUS Status;

    PAGED_CODE();
    if (Address == 0 || Adapter->PagingSystemDevice == NULL ||
        Adapter->PagingSystemDevice->ProcessRecord == NULL)
    {
        return;
    }
    PagingProcess = Adapter->PagingSystemDevice->ProcessRecord;
    GpuVaUnmapSegmentWindow(PagingProcess, Address);
    DxgkGpuVaRecordEvent('F', Address, 0, 0);
    Status = DxgkGpuVaFlushPageTableUpdatesForDevice(PagingProcess, Adapter->PagingSystemDevice);
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkGpuVa: paging scratch 0x%I64x unmap flush deferred 0x%08lX\n", Address, Status);
}

/*
 * DxgkGpuVaMapPagingScratch
 *
 * Maps one side of a content move into the paging process scratch area --
 * a memory-segment range (SegmentId != 0 at SegmentOffset) or the system
 * pages of Mdl (SegmentId 0) -- and makes it visible to the GPU
 * (UpdatePageTable, then FlushTlb, on the paging device), as Windows VidMm
 * does before DXGK_OPERATION_VIRTUAL_TRANSFER / VIRTUAL_FILL.  *OutVa names
 * the first mapped page; *OutPageTableVa the leaf table that maps it, as the
 * paging process sees it.  Undone by DxgkGpuVaUnmapPagingScratch.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkGpuVaMapPagingScratch(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG SegmentOffset,
    _In_opt_ PMDL Mdl,
    _In_ ULONGLONG Bytes,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutVa,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutPageTableVa,
    _Out_ PBOOLEAN Out64KBPages)
{
    PDXGKRNL_PROCESS PagingProcess;
    PDXGKRNL_GPUVA_PAGE_TABLE Leaf;
    ULONGLONG MapBytes;
    ULONGLONG Reserve;
    D3DGPU_VIRTUAL_ADDRESS Va = 0;
    BOOLEAN Use64KPages;
    NTSTATUS Status;

    PAGED_CODE();
    *OutVa = 0;
    *OutPageTableVa = 0;
    *Out64KBPages = FALSE;
    if (!DxgkGpuVaPagingScratchAvailable(Adapter))
        return STATUS_NOT_SUPPORTED;
    if (Bytes == 0 || (SegmentId == 0 && Mdl == NULL) ||
        (SegmentId != 0 && (SegmentOffset & (GPUVA_PAGE_SIZE - 1)) != 0))
    {
        return STATUS_INVALID_PARAMETER;
    }
    PagingProcess = Adapter->PagingSystemDevice->ProcessRecord;
    MapBytes = (Bytes + GPUVA_PAGE_SIZE - 1) & ~((ULONGLONG)GPUVA_PAGE_SIZE - 1);
    Reserve = (MapBytes + GPUVA_RESERVATION_ALIGNMENT - 1) & ~((ULONGLONG)GPUVA_RESERVATION_ALIGNMENT - 1);
    Use64KPages = (BOOLEAN)(GpuVaSegmentHas64KPages(Adapter, SegmentId) && (SegmentOffset | MapBytes) % DXGKP_GPU_PAGE_64K == 0);
    if (SegmentId != 0)
        Status = GpuVaMapSegmentWindow(PagingProcess, SegmentId, SegmentOffset, MapBytes, Reserve, Use64KPages, &Va);
    else
        Status = GpuVaMapPageList(PagingProcess, Mdl, MapBytes, Reserve, &Va);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = DxgkGpuVaFlushPageTableUpdatesForDevice(PagingProcess, Adapter->PagingSystemDevice);
    if (!NT_SUCCESS(Status))
    {
        DxgkGpuVaUnmapPagingScratch(Adapter, Va);
        return Status;
    }
    ExAcquireFastMutex(&PagingProcess->GpuVaLock);
    Leaf = GpuVaGetLeafTable(PagingProcess, Va, FALSE);
    if (Leaf != NULL && (Leaf->Slots64K & (1UL << (GpuVaPteIndexFor(Adapter, Va, 0) / DXGKP_GPU_PAGES_PER_64K))) != 0)
    {
        ASSERT(Use64KPages);
        ASSERT(Leaf->Table64K != NULL);
        *Out64KBPages = TRUE;
        Leaf = Leaf->Table64K;
    }
    *OutPageTableVa = Leaf != NULL ? Leaf->PagingVa : 0;
    ExReleaseFastMutex(&PagingProcess->GpuVaLock);
    *OutVa = Va;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkGpuVaInitializePageTablePool(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PROCESS PagingProcess;
    PDXGKRNL_CONTEXT PagingContext;
    PDXGKP_GPUVA_TABLE_POOL Pool = NULL;
    ULONG SegmentId = 0;
    ULONG Level;
    BOOLEAN PoolNeeded;
    PDXGKRNL_DMA_BUFFER PagingBuffers[GPUVA_PAGING_BUFFER_COUNT] = { NULL };
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Adapter == NULL || !Adapter->GpuMmuCapsValid || !Adapter->PageTableLevelsValid ||
        !DxgkGpuVaCoreUsesPagingProcessVa(Adapter->GpuMmuCaps.PageTableUpdateMode) ||
        Adapter->PagingSystemDevice == NULL || Adapter->PagingSystemContext == NULL ||
        InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) != 0 ||
        !GpuVaPagingProcessTablesCpuReachable(Adapter))
    {
        return STATUS_SUCCESS;
    }
    PagingProcess = Adapter->PagingSystemDevice->ProcessRecord;
    PagingContext = Adapter->PagingSystemContext;
    if (PagingProcess == NULL)
        return STATUS_SUCCESS;
    PoolNeeded = Adapter->GpuMmuCaps.PageTableUpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL;
    if (PoolNeeded)
    {
        SegmentId = GpuVaLevelDesc(Adapter, 0)->PageTableSegmentId;
        if (SegmentId == 0)
            return STATUS_SUCCESS;
        for (Level = 1; Level < GpuVaLevelCount(Adapter); ++Level)
        {
            if (GpuVaLevelDesc(Adapter, Level)->PageTableSegmentId != SegmentId)
                return STATUS_SUCCESS;
        }

        ASSERT(Adapter->PageTablePools == NULL);
        Status = GpuVaPoolCreate(Adapter, SegmentId, GPUVA_PAGE_TABLE_POOL_BYTES, &Pool);
        if (Status == STATUS_INSUFFICIENT_RESOURCES)
            return Status;
    }
    Adapter->PagingProcessInitializing = TRUE;
    if (PoolNeeded && NT_SUCCESS(Status))
        Status = GpuVaMapSegmentWindow(PagingProcess, SegmentId, Pool->SegmentOffset, Pool->Size, Pool->Size, FALSE, &Pool->PagingVa);
    for (Index = 0; NT_SUCCESS(Status) && Index < GPUVA_PAGING_BUFFER_COUNT; ++Index)
    {
        Status = DxgkAllocateDmaBufferWithPrivateData(Adapter,
                                                     GPUVA_PAGING_BUFFER_BYTES,
                                                     DxgkVidMmPagingBufferPrivateDataSize(Adapter),
                                                     &PagingBuffers[Index]);
        if (NT_SUCCESS(Status) &&
            (PagingBuffers[Index]->BackingKind != DxgkDmaBackingContiguousMemory ||
             PagingBuffers[Index]->Capacity < GPUVA_PAGING_BUFFER_BYTES))
        {
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
        }
        if (NT_SUCCESS(Status))
            Status = GpuVaMapSegmentWindow(PagingProcess,
                                           0,
                                           (ULONGLONG)PagingBuffers[Index]->SegmentAddress.QuadPart,
                                           ROUND_TO_PAGES((ULONGLONG)PagingBuffers[Index]->Capacity),
                                           (ROUND_TO_PAGES((ULONGLONG)PagingBuffers[Index]->Capacity) + GPUVA_RESERVATION_ALIGNMENT - 1) & ~(GPUVA_RESERVATION_ALIGNMENT - 1),
                                           FALSE,
                                           &PagingBuffers[Index]->GpuVirtualAddress);
    }
    if (NT_SUCCESS(Status))
        Status = DxgkGpuVaFlushPageTableUpdatesForDevice(PagingProcess, Adapter->PagingSystemDevice);
    Adapter->PagingProcessInitializing = FALSE;
    if (NT_SUCCESS(Status))
        Status = DxgkGpuVaSetRootPageTable(Adapter, PagingProcess, PagingContext);
    if (NT_SUCCESS(Status) && !PagingContext->RootPageTablePublished)
        Status = STATUS_NOT_SUPPORTED;
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkGpuVa: paging process address space unavailable 0x%08lX; page tables stay CPU-updated\n", Status);
        if (Pool != NULL)
            GpuVaPoolDestroy(Adapter, SegmentId, Pool);
        for (Index = 0; Index < GPUVA_PAGING_BUFFER_COUNT; ++Index)
        {
            if (PagingBuffers[Index] != NULL)
            {
                PagingBuffers[Index]->GpuVirtualAddress = 0;
                DxgkFreeDmaBuffer(PagingBuffers[Index]);
            }
        }
        return STATUS_SUCCESS;
    }

    for (Index = 0; Index < GPUVA_PAGING_BUFFER_COUNT; ++Index)
    {
        PagingBuffers[Index]->PagingPoolOwned = TRUE;
        DxgkFreeDmaBuffer(PagingBuffers[Index]);
    }

    if (PoolNeeded)
    {
        Adapter->PageTablePoolSegmentId = SegmentId;
        (VOID)GpuVaPoolPublish(Adapter, Pool, TRUE);
    }
    InterlockedExchange(&Adapter->PagingVirtualReady, 1);
    DXGKRNL_TRACE("DxgkGpuVa: paging process ready update-mode=%u page-table pool segment=%lu offset=0x%I64x paging-va=0x%I64x\n",
                  Adapter->GpuMmuCaps.PageTableUpdateMode, SegmentId, Pool != NULL ? Pool->SegmentOffset : 0, Pool != NULL ? Pool->PagingVa : 0);
    return STATUS_SUCCESS;
}

static VOID
GpuVaMarkTablesLostLocked(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process)
{
    PLIST_ENTRY Entry;
    ULONG RootShift;

    ASSERT(Process->Adapter == Adapter);
    if (Process->RootPageTableEntries == 0)
    {
        ASSERT(IsListEmpty(&Process->GpuVaPageTableList));
        return;
    }
    RootShift = GpuVaLevelShift(Adapter, GpuVaLevelCount(Adapter) - 1);
    ASSERT(RootShift < 64);
    for (Entry = Process->GpuVaPageTableList.Flink;
         Entry != &Process->GpuVaPageTableList;
         Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Table = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry);

        Table->InitialUpdatePending = TRUE;
        GpuVaQueueTable(Process, Table);
    }
    InterlockedIncrement(&Process->PageTableUpdateSequence);
    Process->PageTableUpdatePending = TRUE;
    Process->PageTableUpdateStart = 0;
    Process->PageTableUpdateEnd = (ULONGLONG)Process->RootPageTableEntries << RootShift;
}

/* Video memory is purged by an adapter reset: a mapping whose allocation lost its placement must fault, not reach the pages now owned by someone else. */
VOID
DxgkGpuVaMarkProcessTablesLost(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process)
{
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Process != NULL);
    ASSERT(!Process->PagingProcess);
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread());

    ExAcquireFastMutex(&Process->GpuVaLock);
    for (Entry = Process->GpuVaRangeList.Flink; Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        PDXGKVMM_ALLOCATION Backing;

        if (Range->State != GpuVaStateMapped || Range->Binding == NULL)
            continue;
        Backing = Range->Binding->BackingAllocation;
        if (Backing != NULL && Backing->Resident)
            continue;
        (VOID)GpuVaRewriteSpanPtes(Adapter, Process, Range->GpuVirtualAddress, Range->SizeInBytes);
    }
    GpuVaMarkTablesLostLocked(Adapter, Process);
    ExReleaseFastMutex(&Process->GpuVaLock);
}

/* An adapter reset loses the paging process's page tables and its root binding: rewrite them from the shadow with the CPU, as at initialization, and hand the root back. */
NTSTATUS
DxgkGpuVaRestorePagingProcess(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread());
    if (InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) == 0 ||
        Adapter->PagingSystemDevice == NULL || Adapter->PagingSystemContext == NULL)
    {
        return STATUS_SUCCESS;
    }
    Process = Adapter->PagingSystemDevice->ProcessRecord;
    if (Process == NULL)
        return STATUS_SUCCESS;

    ExAcquireFastMutex(&Process->GpuVaLock);
    ASSERT(Process->RootPageTableEntries != 0);
    GpuVaMarkTablesLostLocked(Adapter, Process);
    ExReleaseFastMutex(&Process->GpuVaLock);

    ASSERT(!Adapter->PagingProcessInitializing);
    Adapter->PagingProcessInitializing = TRUE;
    Status = DxgkGpuVaFlushPageTableUpdatesForDevice(Process, Adapter->PagingSystemDevice);
    Adapter->PagingProcessInitializing = FALSE;
    if (NT_SUCCESS(Status))
        Status = DxgkGpuVaSetRootPageTable(Adapter, Process, Adapter->PagingSystemContext);
    return Status;
}

VOID
DxgkGpuVaReleasePageTablePool(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_GPUVA_TABLE_POOL Pool;

    PAGED_CODE();

    if (Adapter == NULL ||
        (Adapter->PageTablePools == NULL &&
         InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) == 0))
    {
        return;
    }
    InterlockedExchange(&Adapter->PagingVirtualReady, 0);
    ExAcquireFastMutex(&Adapter->PageTablePoolLock);
    Pool = InterlockedExchangePointer((PVOID volatile *)&Adapter->PageTablePools, NULL);
    ExReleaseFastMutex(&Adapter->PageTablePoolLock);
    for (;;)
    {
        PDXGKRNL_DMA_BUFFER PagingBuffer;
        KIRQL OldIrql;

        KeAcquireSpinLock(&Adapter->PagingBufferPoolLock, &OldIrql);
        if (IsListEmpty(&Adapter->PagingBufferPoolList))
        {
            KeReleaseSpinLock(&Adapter->PagingBufferPoolLock, OldIrql);
            break;
        }
        PagingBuffer = CONTAINING_RECORD(RemoveHeadList(&Adapter->PagingBufferPoolList), DXGKRNL_DMA_BUFFER, CacheListEntry);
        KeReleaseSpinLock(&Adapter->PagingBufferPoolLock, OldIrql);
        PagingBuffer->PagingPoolOwned = FALSE;
        PagingBuffer->GpuVirtualAddress = 0;
        DxgkFreeDmaBuffer(PagingBuffer);
    }
    while (Pool != NULL)
    {
        PDXGKP_GPUVA_TABLE_POOL Next = Pool->Next;

        Pool->Next = NULL;
        GpuVaPoolDestroy(Adapter, Adapter->PageTablePoolSegmentId, Pool);
        Pool = Next;
    }
    Adapter->PageTablePoolSegmentId = 0;
}

/*
 * DxgkGpuVaFree
 *
 * Free a previously reserved or mapped GPU VA region.
 */
NTSTATUS
DxgkGpuVaFree(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS BaseAddress,
    _In_ ULONGLONG              SizeInBytes)
{
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    D3DGPU_VIRTUAL_ADDRESS ReservationBase;
    ULONGLONG ReservationSize;
    ULONGLONG MappedBytes = 0;
    D3DGPU_VIRTUAL_ADDRESS SpanStart;
    D3DGPU_VIRTUAL_ADDRESS SpanEnd;
    LIST_ENTRY WorkingHead;
    LIST_ENTRY PreviousHead;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    ULONG ClonedCount;

    PAGED_CODE();

    DPRINT("DxgkGpuVaFree: Process=%p Base=0x%I64x Size=0x%I64x\n", Process, BaseAddress, SizeInBytes);

    if (Process == NULL || BaseAddress == 0 || SizeInBytes == 0 || (BaseAddress & GPUVA_PAGE_MASK) != 0 || (SizeInBytes & GPUVA_PAGE_MASK) != 0 || !GpuVaGetRangeEnd(BaseAddress, SizeInBytes, &EndAddress))
        return STATUS_INVALID_PARAMETER;

    ExAcquireFastMutex(&Process->GpuVaLock);
    if (!GpuVaGetReservationForRange(&Process->GpuVaRangeList, GpuVaFirstRangeEntry(Process, BaseAddress), BaseAddress, SizeInBytes, &ReservationBase, &ReservationSize, NULL))
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        return STATUS_INVALID_PARAMETER;
    }
    /* A submitted command buffer executes out of this address; the miniport
     * still holds it, so it cannot be taken away yet. */
    if (GpuVaRangeIsPinned(Process, BaseAddress, SizeInBytes))
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        return STATUS_DEVICE_BUSY;
    }
    for (Entry = GpuVaFirstRangeEntry(Process, BaseAddress); Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS RangeEnd;

        if (!GpuVaGetRangeEnd(Range->GpuVirtualAddress, Range->SizeInBytes, &RangeEnd))
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            return STATUS_INTEGER_OVERFLOW;
        }
        if (RangeEnd <= BaseAddress)
            continue;
        if (Range->GpuVirtualAddress >= EndAddress)
            break;
        /* A system-use range (a monitored fence's value page) is owned by the
         * kernel object that established it; only that object's teardown may
         * remove it, otherwise a caller could free the mapping a fence packet
         * still resolves through. */
        if (Range->Protection.SystemUseOnly)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            return STATUS_INVALID_PARAMETER;
        }
        if (Range->State == GpuVaStateMapped)
        {
            D3DGPU_VIRTUAL_ADDRESS OverlapStart = max(Range->GpuVirtualAddress, BaseAddress);
            D3DGPU_VIRTUAL_ADDRESS OverlapEnd = min(RangeEnd, EndAddress);

            MappedBytes += OverlapEnd - OverlapStart;
        }
    }

    Status = GpuVaCloneSpan(Process, BaseAddress, EndAddress, &WorkingHead, &ClonedCount, &SpanStart, &SpanEnd);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        return Status;
    }
    Status = GpuVaSplitRangeAt(&WorkingHead, BaseAddress);
    if (NT_SUCCESS(Status))
        Status = GpuVaSplitRangeAt(&WorkingHead, EndAddress);
    if (!NT_SUCCESS(Status))
    {
        GpuVaFreeList(&WorkingHead);
        ExReleaseFastMutex(&Process->GpuVaLock);
        return Status;
    }

    GpuVaRemoveRangeSpan(&WorkingHead, BaseAddress, SizeInBytes);
    if (!GpuVaSpanFits(Process, &WorkingHead, ClonedCount))
    {
        GpuVaFreeList(&WorkingHead);
        ExReleaseFastMutex(&Process->GpuVaLock);
        return STATUS_QUOTA_EXCEEDED;
    }

    GpuVaExchangeSpan(Process, SpanStart, SpanEnd, &WorkingHead, &PreviousHead);
    GpuVaFreeList(&PreviousHead);
    GpuVaDropPendingOperationsLocked(Process, BaseAddress, SizeInBytes);
    Process->GpuVaTotalReserved -= SizeInBytes;
    GpuVaClearPteSpan(Process, BaseAddress, SizeInBytes);
    if (MappedBytes != 0)
        Process->GpuVaTotalMapped -= min(MappedBytes, Process->GpuVaTotalMapped);

    ExReleaseFastMutex(&Process->GpuVaLock);
    DxgkGpuVaRecordEvent('F', BaseAddress, SizeInBytes, 0);
    DPRINT("DxgkGpuVaFree: freed at 0x%I64x\n", BaseAddress);
    return STATUS_SUCCESS;
}


/* Keep each repeated allocation slice as an ordinary bounded range. Splits,
 * remaps, copies, residency snapshots and destruction then retain their usual
 * allocation-offset and binding lifetime rules. The whole virtual mapping
 * shares one reservation, so it can still be freed in a single call. */
static NTSTATUS
GpuVaCreateMapRanges(
    _Out_ PLIST_ENTRY Ranges,
    _In_opt_ PDXGKRNL_GPUVA_BINDING Binding,
    _In_ D3DKMT_HANDLE AllocationHandle,
    _In_ ULONGLONG AllocationOffset,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size,
    _In_ D3DGPU_VIRTUAL_ADDRESS ReservationBase,
    _In_ ULONGLONG ReservationSize,
    _In_ UINT64 ReservationProtection,
    _In_ D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection,
    _In_ UINT64 DriverProtection,
    _Out_ PULONG RangeCount)
{
    ULONGLONG Offset = 0;

    InitializeListHead(Ranges);
    *RangeCount = 0;
    while (Offset < Size)
    {
        ULONGLONG SourceOffset = 0;
        ULONGLONG ChunkSize = Size;
        PDXGKRNL_GPUVA_RANGE Range;

        if (Binding != NULL &&
            !DxgkGpuVaCoreAllocationMapChunk(Binding->BackingAllocation->Size,
                                             AllocationOffset, Size, Offset,
                                             &SourceOffset, &ChunkSize))
            return STATUS_INVALID_PARAMETER;
        Range = GpuVaAllocRange();
        if (Range == NULL)
            return STATUS_NO_MEMORY;
        if (Binding != NULL && !GpuVaReferenceBinding(Binding))
        {
            GpuVaFreeRange(Range);
            return STATUS_DELETE_PENDING;
        }
        Range->Binding = Binding;
        Range->GpuVirtualAddress = Address + Offset;
        Range->SizeInBytes = ChunkSize;
        Range->State = Binding != NULL ? GpuVaStateMapped : GpuVaStateReserved;
        Range->hAllocation = Binding != NULL ? (HANDLE)(ULONG_PTR)AllocationHandle : NULL;
        Range->AllocationOffset = SourceOffset;
        Range->Protection = Protection;
        Range->DriverProtection = DriverProtection;
        Range->ReservationBase = ReservationBase;
        Range->ReservationSize = ReservationSize;
        Range->ReservationDriverProtection = ReservationProtection;
        InsertTailList(Ranges, &Range->RangeListEntry);
        ++*RangeCount;
        Offset += ChunkSize;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
GpuVaWriteMapPtes(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size,
    _In_opt_ PDXGKVMM_ALLOCATION Allocation,
    _In_ ULONGLONG AllocationOffset,
    _In_ D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection)
{
    ULONGLONG Offset = 0;

    while (Offset < Size)
    {
        ULONGLONG SourceOffset = 0;
        ULONGLONG ChunkSize = Size;
        NTSTATUS Status;

        if (Allocation != NULL &&
            !DxgkGpuVaCoreAllocationMapChunk(Allocation->Size, AllocationOffset,
                                             Size, Offset, &SourceOffset, &ChunkSize))
            return STATUS_INVALID_PARAMETER;
        Status = GpuVaWritePteSpan(Process, Address + Offset, ChunkSize,
                                   Allocation, SourceOffset, Protection);
        if (!NT_SUCCESS(Status))
            return Status;
        Offset += ChunkSize;
    }
    return STATUS_SUCCESS;
}

/*
 * DxgkGpuVaMap
 *
 * Map GPU VA to an allocation's backing pages (or apply a Zero/NoAccess
 * state mapping) by writing leaf PTEs with the CPU, per the adapter's
 * DXGK_PAGETABLEUPDATE_CPU_VIRTUAL declaration.  The target VA is either
 * caller-fixed (fresh space or wholly inside one existing reservation,
 * remap over mapped pages allowed) or picked from free space.
 * Synchronous: no paging packet, no paging fence.
 */
NTSTATUS
DxgkGpuVaMap(
    _In_ PDXGKRNL_ADAPTER       Adapter,
    _In_ PDXGKRNL_PROCESS       Process,
    _In_opt_ PDXGKVMM_ALLOCATION Allocation,
    _In_ D3DKMT_HANDLE          hAllocation,
    _In_ ULONGLONG              AllocationOffset,
    _In_ D3DGPU_VIRTUAL_ADDRESS BaseAddress,
    _In_ D3DGPU_VIRTUAL_ADDRESS MinAddress,
    _In_ D3DGPU_VIRTUAL_ADDRESS MaxAddress,
    _In_ ULONGLONG              SizeInBytes,
    _In_ D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection,
    _In_ UINT64                 DriverProtection,
    _In_ D3DGPU_VIRTUAL_ADDRESS PlannedAddress,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress)
{
    D3DGPU_VIRTUAL_ADDRESS ActualAddress;
    D3DGPU_VIRTUAL_ADDRESS ReservationBase;
    ULONGLONG ReservationSize;
    UINT64 ReservationProtection;
    ULONGLONG PrevMappedBytes = 0;
    PDXGKRNL_GPUVA_BINDING Binding = NULL;
    BOOLEAN InReservation = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    DPRINT("DxgkGpuVaMap: Process=%p hAlloc=0x%x Base=0x%I64x Size=0x%I64x\n",
           Process, hAllocation, BaseAddress, SizeInBytes);

    if (Process == NULL || OutAddress == NULL || SizeInBytes == 0 ||
        (SizeInBytes & GPUVA_PAGE_MASK) != 0 ||
        (BaseAddress & GPUVA_PAGE_MASK) != 0 ||
        (AllocationOffset & GPUVA_PAGE_MASK) != 0 ||
        !GpuVaKernelMapProtectionValid(Protection))
        return STATUS_INVALID_PARAMETER;
    if ((Protection.Zero || Protection.NoAccess) != (Allocation == NULL))
        return STATUS_INVALID_PARAMETER;
    if (!DxgkGpuVaCpuUpdatable(Adapter))
        return STATUS_NOT_SUPPORTED;
    if (Allocation != NULL && Allocation->SystemMemory == NULL && !Allocation->Resident)
        return STATUS_NOT_SUPPORTED;
    if (Allocation != NULL &&
        (AllocationOffset >= Allocation->Size ||
         (Allocation->Size & GPUVA_PAGE_MASK) != 0))
        return STATUS_INVALID_PARAMETER;
    if (Allocation != NULL &&
        (SizeInBytes - 1) / (Allocation->Size - AllocationOffset) >= Process->GpuVaRangeLimit)
        return STATUS_QUOTA_EXCEEDED;

    *OutAddress = 0;
    /* A bridge-selected automatic address is provisional until this lock is
     * acquired. Preserve that distinction from an explicit caller remap. */
    if (PlannedAddress != 0 &&
        (BaseAddress != 0 || (PlannedAddress & GPUVA_RESERVATION_MASK) != 0))
        return STATUS_INVALID_PARAMETER;
    if (BaseAddress != 0)
    {
        if (BaseAddress < GPUVA_START_ADDRESS ||
            BaseAddress >= GpuVaAddressSpaceEnd(Process) ||
            SizeInBytes > GpuVaAddressSpaceEnd(Process) - BaseAddress)
            return STATUS_INVALID_PARAMETER;
    }
    else
    {
        /*
         * MaximumAddress is an *inclusive* upper bound -- the highest usable
         * byte -- so its low bits are all ones by construction (Intel's ICD
         * passes 0xb801ffffffff).  Requiring it to be allocation-aligned
         * therefore rejected every such request with STATUS_INVALID_PARAMETER,
         * which is what made DxgkCbMapContextAllocation and the GPU VA
         * reservations fail.  Only MinimumAddress names a placement candidate
         * and has to be aligned; convert the inclusive bound to the exclusive
         * limit the search below already assumes.
         */
        if ((MinAddress & GPUVA_PAGE_MASK) != 0)
            return STATUS_INVALID_PARAMETER;
        if (MinAddress == 0)
            MinAddress = GPUVA_START_ADDRESS;
        if (MaxAddress != 0 && MaxAddress != MAXULONGLONG)
            MaxAddress += 1;
        if (MaxAddress == 0 || MaxAddress > GpuVaAddressSpaceEnd(Process))
            MaxAddress = GpuVaAddressSpaceEnd(Process);
        MinAddress = max(MinAddress, GPUVA_START_ADDRESS);
        if (MinAddress >= MaxAddress || SizeInBytes > MaxAddress - MinAddress)
            return STATUS_INVALID_PARAMETER;
    }

    if (Allocation != NULL)
    {
        Status = GpuVaCreateBinding(Adapter, Process, hAllocation, &Binding);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Binding->BackingAllocation != Allocation)
        {
            GpuVaDereferenceBinding(Binding);
            return STATUS_INVALID_HANDLE;
        }
        Allocation = Binding->BackingAllocation;
    }

    ExAcquireFastMutex(&Process->GpuVaLock);

    if (Binding != NULL && InterlockedCompareExchange(&Binding->LogicalAllocation->Destroying, 0, 0) != 0)
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaDereferenceBinding(Binding);
        return STATUS_DELETE_PENDING;
    }

    Status = GpuVaEnsureRootPageTable(Process);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        if (Binding != NULL)
            GpuVaDereferenceBinding(Binding);
        return Status;
    }

    if (PlannedAddress != 0)
    {
        ActualAddress = PlannedAddress;
        if (ActualAddress < MinAddress || ActualAddress >= MaxAddress ||
            SizeInBytes > MaxAddress - ActualAddress)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            if (Binding != NULL)
                GpuVaDereferenceBinding(Binding);
            return STATUS_INVALID_PARAMETER;
        }
        if (GpuVaFindOverlapping(Process, ActualAddress, SizeInBytes) != NULL)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            if (Binding != NULL)
                GpuVaDereferenceBinding(Binding);
            return STATUS_CONFLICTING_ADDRESSES;
        }
    }
    else if (BaseAddress != 0)
    {
        PDXGKRNL_GPUVA_RANGE Existing;

        ActualAddress = BaseAddress;
        /* A system-use range belongs to the kernel object that established
         * it; remapping over one would retarget a live fence mapping. */
        Existing = GpuVaFindOverlapping(Process, ActualAddress, SizeInBytes);
        if (Existing != NULL && Existing->Protection.SystemUseOnly)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            if (Binding != NULL)
                GpuVaDereferenceBinding(Binding);
            return STATUS_INVALID_PARAMETER;
        }
        /* Remapping over a range a submitted buffer executes from would
         * retarget the address the miniport is already running. */
        if (GpuVaRangeIsPinned(Process, ActualAddress, SizeInBytes))
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            if (Binding != NULL)
                GpuVaDereferenceBinding(Binding);
            return STATUS_DEVICE_BUSY;
        }
        if (GpuVaGetReservationForRange(&Process->GpuVaRangeList, GpuVaFirstRangeEntry(Process, ActualAddress), ActualAddress, SizeInBytes, &ReservationBase, &ReservationSize, &ReservationProtection))
        {
            InReservation = TRUE;
        }
        else if (Existing != NULL)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            if (Binding != NULL)
                GpuVaDereferenceBinding(Binding);
            return STATUS_CONFLICTING_ADDRESSES;
        }
    }
    else
    {
        const ULONGLONG Alignment = Allocation != NULL ? max(GPUVA_RESERVATION_ALIGNMENT, (ULONGLONG)Allocation->Alignment) : GPUVA_RESERVATION_ALIGNMENT;

        if (Allocation != NULL && Allocation->ContextAllocation)
            GpuVaNoteDriverWindow(Process, MaxAddress);
        ActualAddress = GpuVaFindUserRegion(Process, MinAddress, MaxAddress, SizeInBytes, Alignment);
        ASSERT((ActualAddress & (Alignment - 1)) == 0);
        if (ActualAddress == 0)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            if (Binding != NULL)
                GpuVaDereferenceBinding(Binding);
            return STATUS_NO_MEMORY;
        }
    }

    if (!InReservation)
    {
        LIST_ENTRY Ranges;
        ULONG RangeCount;

        Status = GpuVaCreateMapRanges(&Ranges, Binding, hAllocation,
                                       AllocationOffset, ActualAddress, SizeInBytes,
                                       ActualAddress, SizeInBytes, DriverProtection, Protection,
                                       DriverProtection, &RangeCount);
        ASSERT(Process->GpuVaRangeCount <= Process->GpuVaRangeLimit);
        if (NT_SUCCESS(Status) &&
            RangeCount > Process->GpuVaRangeLimit - Process->GpuVaRangeCount)
            Status = STATUS_QUOTA_EXCEEDED;
        if (NT_SUCCESS(Status))
        {
            Status = GpuVaWriteMapPtes(Process, ActualAddress, SizeInBytes,
                                      Allocation, AllocationOffset, Protection);
            if (!NT_SUCCESS(Status))
                GpuVaClearPteSpan(Process, ActualAddress, SizeInBytes);
        }
        if (Binding != NULL)
            GpuVaDereferenceBinding(Binding);
        if (!NT_SUCCESS(Status))
        {
            GpuVaFreeList(&Ranges);
            ExReleaseFastMutex(&Process->GpuVaLock);
            return Status;
        }
        while (!IsListEmpty(&Ranges))
        {
            PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(
                RemoveHeadList(&Ranges), DXGKRNL_GPUVA_RANGE, RangeListEntry);

            InitializeListHead(&Range->RangeListEntry);
            Range->MapAllocated = Allocation != NULL;
            GpuVaInsertRange(Process, Range);
        }
        Process->GpuVaTotalReserved += SizeInBytes;
        if (Allocation != NULL)
            Process->GpuVaTotalMapped += SizeInBytes;
    }
    else
    {
        LIST_ENTRY WorkingHead;
        LIST_ENTRY PreviousHead;
        LIST_ENTRY ReplacementHead;
        ULONG ReplacementCount;
        PLIST_ENTRY Entry;
        ULONG ClonedCount = 0;
        D3DGPU_VIRTUAL_ADDRESS CloneStart;
        D3DGPU_VIRTUAL_ADDRESS CloneEnd;
        D3DGPU_VIRTUAL_ADDRESS SpanEnd = ActualAddress + SizeInBytes;

        for (Entry = GpuVaFirstRangeEntry(Process, ActualAddress); Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
        {
            PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
            D3DGPU_VIRTUAL_ADDRESS RangeEnd;

            if (!GpuVaGetRangeEnd(Range->GpuVirtualAddress, Range->SizeInBytes, &RangeEnd))
                continue;
            if (RangeEnd <= ActualAddress)
                continue;
            if (Range->GpuVirtualAddress >= SpanEnd)
                break;
            if (Range->State == GpuVaStateMapped)
                PrevMappedBytes += min(RangeEnd, SpanEnd) - max(Range->GpuVirtualAddress, ActualAddress);
        }

        Status = GpuVaCreateMapRanges(&ReplacementHead, Binding, hAllocation,
                                       AllocationOffset, ActualAddress, SizeInBytes,
                                       ReservationBase, ReservationSize, ReservationProtection, Protection,
                                       DriverProtection, &ReplacementCount);
        if (Binding != NULL)
            GpuVaDereferenceBinding(Binding);
        if (NT_SUCCESS(Status))
        {
            PDXGKRNL_GPUVA_RANGE Owner = GpuVaFindOverlapping(Process, ActualAddress, SizeInBytes);

            for (Entry = ReplacementHead.Flink; Entry != &ReplacementHead; Entry = Entry->Flink)
                CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry)->MapAllocated = Owner != NULL && Owner->MapAllocated;
        }
        if (NT_SUCCESS(Status))
            Status = GpuVaCloneSpan(Process, ActualAddress, SpanEnd, &WorkingHead, &ClonedCount, &CloneStart, &CloneEnd);
        if (!NT_SUCCESS(Status))
        {
            GpuVaFreeList(&ReplacementHead);
            ExReleaseFastMutex(&Process->GpuVaLock);
            return Status;
        }

        Status = GpuVaReplaceSpan(&WorkingHead, ActualAddress, SizeInBytes, &ReplacementHead);
        GpuVaFreeList(&ReplacementHead);
        if (NT_SUCCESS(Status) && !GpuVaSpanFits(Process, &WorkingHead, ClonedCount))
            Status = STATUS_QUOTA_EXCEEDED;
        if (NT_SUCCESS(Status))
        {
            Status = GpuVaWriteMapPtes(Process, ActualAddress, SizeInBytes, Allocation, AllocationOffset, Protection);
            if (!NT_SUCCESS(Status))
            {
                NTSTATUS RollbackStatus = GpuVaRewriteSpanPtes(Adapter, Process, ActualAddress, SizeInBytes);

                if (!NT_SUCCESS(RollbackStatus))
                {
                    DPRINT1("DxgkGpuVaMap: PTE rollback failed 0x%08lx after map failure 0x%08lx\n", RollbackStatus, Status);
                    Status = RollbackStatus;
                }
            }
        }
        if (!NT_SUCCESS(Status))
        {
            GpuVaFreeList(&WorkingHead);
            ExReleaseFastMutex(&Process->GpuVaLock);
            return Status;
        }

        GpuVaExchangeSpan(Process, CloneStart, CloneEnd, &WorkingHead, &PreviousHead);
        GpuVaFreeList(&PreviousHead);
        Process->GpuVaTotalMapped -= min(PrevMappedBytes, Process->GpuVaTotalMapped);
        if (Allocation != NULL)
            Process->GpuVaTotalMapped += SizeInBytes;
    }

    ExReleaseFastMutex(&Process->GpuVaLock);

    *OutAddress = ActualAddress;
    DxgkGpuVaRecordEvent('M', ActualAddress, SizeInBytes, (ULONG)hAllocation);
    DPRINT("DxgkGpuVaMap: mapped at 0x%I64x size=0x%I64x\n", ActualAddress, SizeInBytes);
    return STATUS_SUCCESS;
}


/*
 * DxgkGpuVaMapFencePage
 *
 * Map a kernel-owned nonpaged page (a monitored-fence value page) into the
 * process GPU VA space so the GPU can address the fence value.  The range
 * is system-use: mapped, writable, with no allocation handle behind it.
 */
NTSTATUS
DxgkGpuVaMapFencePage(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ PDXGKRNL_PROCESS  Process,
    _In_ PVOID             KernelVa,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress)
{
    PDXGKRNL_GPUVA_RANGE Range;
    PDXGKRNL_GPUVA_PAGE_TABLE Leaf;
    D3DGPU_VIRTUAL_ADDRESS ActualAddress;
    PHYSICAL_ADDRESS Physical;
    DXGK_PTE Pte;
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL || Process == NULL || KernelVa == NULL || OutAddress == NULL)
        return STATUS_INVALID_PARAMETER;
    *OutAddress = 0;
    if (!DxgkGpuVaCpuUpdatable(Adapter))
        return STATUS_NOT_SUPPORTED;

    Range = GpuVaAllocRange();
    if (Range == NULL)
        return STATUS_NO_MEMORY;

    ExAcquireFastMutex(&Process->GpuVaLock);

    if (Process->GpuVaRangeCount >= Process->GpuVaRangeLimit)
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return STATUS_QUOTA_EXCEEDED;
    }
    Status = GpuVaEnsureRootPageTable(Process);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return Status;
    }
    ActualAddress = GpuVaFindUserRegion(Process, GPUVA_START_ADDRESS,
                                        GpuVaAddressSpaceEnd(Process), GPUVA_PAGE_SIZE,
                                        GPUVA_RESERVATION_ALIGNMENT);
    if (ActualAddress == 0)
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return STATUS_NO_MEMORY;
    }
    Leaf = GpuVaGetLeafTable(Process, ActualAddress, TRUE);
    if (Leaf == NULL)
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Physical = MmGetPhysicalAddress(KernelVa);
    RtlZeroMemory(&Pte, sizeof(Pte));
    Pte.Valid = 1;
    Pte.CacheCoherent =
        Adapter->GpuMmuCaps.CacheCoherentMemorySupported ? 1 : 0;
    Pte.NoExecute =
        Adapter->GpuMmuCaps.NoExecuteMemorySupported ? 1 : 0;
    Pte.PageAddress = GpuVaPteAddress((ULONGLONG)Physical.QuadPart);
    {
        ULONG Index = GpuVaPteIndexFor(Process->Adapter, ActualAddress, 0);

        Leaf->Entries[Index] = Pte;
        GpuVaMarkChunkPage(Leaf, Index, FALSE);
        if (!NT_SUCCESS(GpuVaNotifyPageTableUpdate(Process,
                                                   Leaf,
                                                   Index,
                                                   1,
                                                   ActualAddress)))
        {
            Leaf->Entries[Index].Flags = 0;
            Leaf->Entries[Index].PageAddress = 0;
            ExReleaseFastMutex(&Process->GpuVaLock);
            GpuVaFreeRange(Range);
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        }
    }

    Range->GpuVirtualAddress = ActualAddress;
    Range->SizeInBytes       = GPUVA_PAGE_SIZE;
    Range->State             = GpuVaStateMapped;
    Range->hAllocation       = NULL;
    Range->AllocationOffset  = 0;
    Range->Protection.Write  = 1;
    Range->Protection.SystemUseOnly = 1;
    Range->ReservationBase   = ActualAddress;
    Range->ReservationSize   = GPUVA_PAGE_SIZE;

    GpuVaInsertRange(Process, Range);
    Process->GpuVaTotalReserved += GPUVA_PAGE_SIZE;
    Process->GpuVaTotalMapped   += GPUVA_PAGE_SIZE;

    ExReleaseFastMutex(&Process->GpuVaLock);

    *OutAddress = ActualAddress;
    DPRINT("DxgkGpuVaMapFencePage: fence page at 0x%I64x\n", ActualAddress);
    return STATUS_SUCCESS;
}


/*
 * DxgkGpuVaUnmapFencePage
 * Remove a fence-page mapping created by DxgkGpuVaMapFencePage.  The caller
 * releases the nonpaged backing immediately afterwards, so the PTE clear must
 * reach the miniport/TLB before this function returns.  Leaving the update in
 * Process->PageTableUpdatePending would let the GPU keep a translation to a
 * page that has already gone back to the pool.
 */
NTSTATUS
DxgkGpuVaUnmapFencePage(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address)
{
    PDXGKRNL_GPUVA_RANGE Range;
    BOOLEAN Unmapped = FALSE;

    if (Process == NULL || Address == 0)
        return STATUS_INVALID_PARAMETER;

    ExAcquireFastMutex(&Process->GpuVaLock);
    Range = GpuVaFindOverlapping(Process, Address, 1);
    if (Range != NULL &&
        Range->GpuVirtualAddress == Address &&
        Range->SizeInBytes == GPUVA_PAGE_SIZE &&
        Range->State == GpuVaStateMapped &&
        Range->hAllocation == NULL &&
        Range->Protection.SystemUseOnly)
    {
        GpuVaRemoveRange(Process, Range);
        GpuVaFreeRange(Range);
        Process->GpuVaTotalReserved -= min(GPUVA_PAGE_SIZE, Process->GpuVaTotalReserved);
        Process->GpuVaTotalMapped -= min(GPUVA_PAGE_SIZE, Process->GpuVaTotalMapped);
        GpuVaClearPteSpan(Process, Address, GPUVA_PAGE_SIZE);
        Unmapped = TRUE;
    }
    ExReleaseFastMutex(&Process->GpuVaLock);

    if (!Unmapped)
        return STATUS_NOT_FOUND;

    /*
     * GpuVaClearPteSpan only records the invalidation while GpuVaLock is held.
     * Flush after dropping the lock, before sync.c frees the fence page.
     */
    return DxgkGpuVaFlushPageTableUpdates(Process);
}

static VOID
GpuVaReleaseMapReservations(
    _Inout_ PDXGKRNL_PROCESS Process,
    _In_opt_ PVOID Owner)
{
    PLIST_ENTRY Entry = Process->GpuVaRangeList.Flink;
    ULONGLONG Now = KeQueryInterruptTime();

    while (Entry != &Process->GpuVaRangeList)
    {
        PDXGKRNL_GPUVA_RANGE First = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        D3DGPU_VIRTUAL_ADDRESS Base = First->ReservationBase;
        ULONGLONG Size = First->ReservationSize;
        D3DGPU_VIRTUAL_ADDRESS Cursor = Base;
        BOOLEAN Releasable = First->MapAllocated && Size != 0;
        PLIST_ENTRY End = Entry;

        while (End != &Process->GpuVaRangeList)
        {
            PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(End, DXGKRNL_GPUVA_RANGE, RangeListEntry);

            if (Range->ReservationBase != Base || Range->ReservationSize != Size || Range->MapAllocated != First->MapAllocated)
                break;
            if (Range->GpuVirtualAddress != Cursor ||
                !DxgkGpuVaCoreOrphanReleasable(Range->MapAllocated, Range->State == GpuVaStateMapped, (BOOLEAN)Range->Protection.SystemUseOnly,
                                               Range->OrphanOwner, Owner, Now - Range->OrphanTime))
                Releasable = FALSE;
            Cursor = Range->GpuVirtualAddress + Range->SizeInBytes;
            End = End->Flink;
        }
        if (Releasable && Cursor - Base == Size && !GpuVaRangeIsPinned(Process, Base, Size))
        {
            while (Entry != End)
            {
                PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

                Entry = Entry->Flink;
                GpuVaRemoveRange(Process, Range);
                Process->GpuVaTotalReserved -= min(Range->SizeInBytes, Process->GpuVaTotalReserved);
                GpuVaFreeRange(Range);
            }
            GpuVaDropPendingOperationsLocked(Process, Base, Size);
            GpuVaClearPteSpan(Process, Base, Size);
            DxgkGpuVaRecordEvent('F', Base, Size, 0);
        }
        Entry = End;
    }
}

VOID
DxgkGpuVaInvalidateAllocation(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKVMM_ALLOCATION LogicalAllocation)
{
    BOOLEAN ReleaseMapRanges = FALSE;
    PVOID OrphanOwner;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    if (Adapter == NULL || Process == NULL || Process->Adapter != Adapter || LogicalAllocation == NULL)
        return;

    OrphanOwner = DxgkGpuVaCoreOrphanOwner(LogicalAllocation, LogicalAllocation->ContextAllocation,
                                           LogicalAllocation->Device, Process);
    ExAcquireFastMutex(&Process->GpuVaLock);
    for (Entry = Process->GpuVaRangeList.Flink; Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        if (Range->State != GpuVaStateMapped || Range->Binding == NULL || Range->Binding->LogicalAllocation != LogicalAllocation)
            continue;
        GpuVaClearPteSpan(Process, Range->GpuVirtualAddress, Range->SizeInBytes);
        Process->GpuVaTotalMapped -= min(Range->SizeInBytes, Process->GpuVaTotalMapped);
        ReleaseMapRanges |= Range->MapAllocated;
        if (Range->MapAllocated)
        {
            Range->OrphanOwner = OrphanOwner;
            Range->OrphanTime = KeQueryInterruptTime();
        }
        Range->State = GpuVaStateReserved;
        Range->hAllocation = NULL;
        GpuVaDereferenceBinding(Range->Binding);
        Range->Binding = NULL;
        Range->AllocationOffset = 0;
        Range->Protection.Value = 0;
        Range->Protection.NoAccess = 1;
        Range->DriverProtection = 0;
    }
    if (ReleaseMapRanges)
        GpuVaReleaseMapReservations(Process, OrphanOwner == (PVOID)LogicalAllocation ? OrphanOwner : NULL);
    KeMemoryBarrier();
    ExReleaseFastMutex(&Process->GpuVaLock);
}

BOOLEAN
DxgkGpuVaRefreshAllocation(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKVMM_ALLOCATION Allocation)
{
    BOOLEAN Rewritten = FALSE;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Process != NULL);
    ASSERT(Allocation != NULL);

    if (Process->Adapter != Adapter)
        return FALSE;
    ExAcquireFastMutex(&Process->GpuVaLock);
    for (Entry = Process->GpuVaRangeList.Flink; Entry != &Process->GpuVaRangeList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        NTSTATUS Status;

        if (Range->State != GpuVaStateMapped || Range->Binding == NULL || Range->Binding->BackingAllocation != Allocation)
            continue;
        Status = GpuVaRewriteSpanPtes(Adapter, Process, Range->GpuVirtualAddress, Range->SizeInBytes);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("DxgkGpuVaRefreshAllocation: PTEs of 0x%I64x+0x%I64x for allocation %p not rewritten 0x%08lx\n",
                    Range->GpuVirtualAddress, Range->SizeInBytes, Allocation, Status);
        }
        Rewritten = TRUE;
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
    return Rewritten;
}

VOID
DxgkGpuVaReleaseOrphans(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PVOID Owner)
{
    PAGED_CODE();

    if (Process == NULL)
        return;
    ExAcquireFastMutex(&Process->GpuVaLock);
    GpuVaReleaseMapReservations(Process, Owner);
    KeMemoryBarrier();
    ExReleaseFastMutex(&Process->GpuVaLock);
}

BOOLEAN
DxgkGpuVaPageTableReady(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process)
{
    if (Adapter == NULL || Process == NULL || Process->Adapter != Adapter ||
        !Adapter->GpuMmuCapsValid || !Adapter->PageTableLevelsValid ||
        Process->hMiniportProcess == NULL || Process->hRootPageTable == NULL ||
        Process->RootPageTableEntries == 0 || !Process->RootPageTableProgrammed)
        return FALSE;
    if (Adapter->MiniportContext == NULL ||
        !DxgkCapsCoreInterfaceVersionAtLeast(
            Adapter->MiniportContext->InitData.s.Version,
            DXGK_CAPS_CORE_LEVEL_WDDM_2_0))
        return FALSE;
    if (DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer) == NULL ||
        DXGK_CB_FULL(Adapter, DxgkDdiSetRootPageTable) == NULL ||
        (GpuVaLevelCount(Adapter) == 2 &&
         DXGK_CB_FULL(Adapter, DxgkDdiGetRootPageTableSize) == NULL))
        return FALSE;
    return TRUE;
}

BOOLEAN
DxgkGpuVaValidateRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    BOOLEAN Valid;

    PAGED_CODE();

    if (!DxgkGpuVaPageTableReady(Adapter, Process))
        return FALSE;

    ExAcquireFastMutex(&Process->GpuVaLock);
    Valid = GpuVaListCoversRange(&Process->GpuVaRangeList, GpuVaFirstRangeEntry(Process, Address), Address, Size, GpuVaStateMapped);
    ExReleaseFastMutex(&Process->GpuVaLock);
    return Valid;
}

/*
 * DxgkGpuVaPinRange
 *
 * Validates and pins in one step under GpuVaLock.  Validating and then
 * submitting without a pin is a time-of-check/time-of-use hole: the range
 * could be unmapped or remapped before the miniport reads the address.
 */
static BOOLEAN
DxgkpGpuVaPinRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size,
    _In_ BOOLEAN RequireExecute,
    _In_ BOOLEAN AllowUnmapped,
    _Out_opt_ PBOOLEAN Pinned)
{
    BOOLEAN Valid;

    PAGED_CODE();

    if (Pinned != NULL)
        *Pinned = FALSE;
    if (Process == NULL || Address == 0 || Size == 0)
        return FALSE;
    if (!DxgkGpuVaPageTableReady(Adapter, Process))
        return FALSE;

    ExAcquireFastMutex(&Process->GpuVaLock);
    Valid = GpuVaListCoversRange(&Process->GpuVaRangeList, GpuVaFirstRangeEntry(Process, Address), Address, Size, GpuVaStateMapped);
    if (!Valid && AllowUnmapped)
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        return TRUE;
    }
    if (Valid && RequireExecute &&
        Adapter->GpuMmuCaps.NoExecuteMemorySupported &&
        !GpuVaListAllowsExecute(&Process->GpuVaRangeList,
                                GpuVaFirstRangeEntry(Process, Address),
                                Address,
                                Size))
    {
        Valid = FALSE;
    }
    if (Valid)
        Valid = GpuVaPinAcquire(Process, Address, Size);
    if (Pinned != NULL)
        *Pinned = Valid;
    ExReleaseFastMutex(&Process->GpuVaLock);
    return Valid;
}

BOOLEAN
DxgkGpuVaPinRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    return DxgkpGpuVaPinRange(Adapter, Process, Address, Size, TRUE, FALSE, NULL);
}

/* Some miniports interpret Commands using their private command payload.
 * Pin a VidMm mapping if one exists, while allowing that opaque address
 * contract. Lookup and pin remain atomic with respect to unmap/remap. */
BOOLEAN
DxgkGpuVaPinCommandStart(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _Out_ PBOOLEAN Pinned)
{
    return DxgkpGpuVaPinRange(Adapter, Process, Address, 1, FALSE, TRUE, Pinned);
}

BOOLEAN
DxgkGpuVaPinAllocationRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    return DxgkpGpuVaPinRange(Adapter, Process, Address, Size, FALSE, FALSE, NULL);
}

BOOLEAN
DxgkGpuVaFindAllocationMapping(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ HANDLE AllocationHandle,
    _In_ ULONGLONG Size,
    _In_ D3DGPU_VIRTUAL_ADDRESS CreationAddress,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress)
{
    PLIST_ENTRY Entry;
    BOOLEAN Found = FALSE;
    BOOLEAN CreationFound = FALSE;

    PAGED_CODE();
    if (Process == NULL || AllocationHandle == NULL || Size == 0 || OutAddress == NULL)
        return FALSE;
    *OutAddress = 0;
    ExAcquireFastMutex(&Process->GpuVaLock);
    for (Entry = Process->GpuVaRangeList.Flink;
         Entry != &Process->GpuVaRangeList;
         Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        if (Range->State != GpuVaStateMapped || Range->Binding == NULL ||
            Range->hAllocation != AllocationHandle || Range->AllocationOffset != 0 ||
            Range->SizeInBytes < Size || Range->Protection.SystemUseOnly ||
            Range->Protection.Zero || Range->Protection.NoAccess)
        {
            continue;
        }
        if (CreationAddress != 0 && Range->GpuVirtualAddress == CreationAddress)
        {
            CreationFound = TRUE;
            continue;
        }
        *OutAddress = Range->GpuVirtualAddress;
        Found = TRUE;
        break;
    }
    if (!Found && CreationFound)
    {
        *OutAddress = CreationAddress;
        Found = TRUE;
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
    ASSERT(Found || *OutAddress == 0);
    ASSERT(!Found || *OutAddress != 0);
    return Found;
}

VOID
DxgkGpuVaUnpinRange(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size)
{
    if (Process == NULL || Address == 0 || Size == 0)
        return;
    ExAcquireFastMutex(&Process->GpuVaLock);
    GpuVaPinRelease(Process, Address, Size);
    ExReleaseFastMutex(&Process->GpuVaLock);
}

/* The smallest span that holds every range the operations read or change. */
static VOID
GpuVaOperationsLimits(
    _In_reads_(NumOperations) CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operations,
    _In_ UINT NumOperations,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *Start,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *End)
{
    D3DGPU_VIRTUAL_ADDRESS Address;
    D3DGPU_VIRTUAL_ADDRESS EndAddress;
    ULONGLONG Size;
    UINT Index;

    *Start = MAXULONGLONG;
    *End = 0;
    for (Index = 0; Index < NumOperations; ++Index)
    {
        if (GpuVaOperationSpan(&Operations[Index], &Address, &Size) && GpuVaGetRangeEnd(Address, Size, &EndAddress))
        {
            *Start = min(*Start, Address);
            *End = max(*End, EndAddress);
        }
        if (Operations[Index].OperationType == D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY &&
            GpuVaGetRangeEnd(Operations[Index].Copy.SourceAddress, Operations[Index].Copy.SizeInBytes, &EndAddress))
        {
            *Start = min(*Start, Operations[Index].Copy.SourceAddress);
            *End = max(*End, EndAddress);
        }
    }
    if (*End == 0)
        *Start = 0;
}

static NTSTATUS
DxgkpGpuVaUpdateWorker(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PENDING_UPDATE Pending,
    _In_ BOOLEAN Commit)
{
    CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operations;
    UINT NumOperations;
    LIST_ENTRY WorkingHead;
    LIST_ENTRY PreviousHead;
    D3DGPU_VIRTUAL_ADDRESS ExpectedReservationBase = 0;
    D3DGPU_VIRTUAL_ADDRESS ExpectedSourceReservationBase = 0;
    ULONGLONG ExpectedReservationSize = 0;
    ULONGLONG ExpectedSourceReservationSize = 0;
    NTSTATUS Status;
    UINT Index;
    ULONG ClonedCount;
    D3DGPU_VIRTUAL_ADDRESS SpanStart;
    D3DGPU_VIRTUAL_ADDRESS SpanEnd;

    PAGED_CODE();

    ASSERT(Pending != NULL);
    ASSERT(Pending->Operations != NULL);
    if (Adapter == NULL || Process == NULL || Process->Adapter != Adapter)
        return STATUS_INVALID_PARAMETER;
    if (Commit && !DxgkGpuVaCpuUpdatable(Adapter))
        return STATUS_NOT_SUPPORTED;
    ExAcquireFastMutex(&Process->GpuVaLock);
    Operations = Pending->Operations;
    NumOperations = Pending->NumOperations;
    ASSERT(IsListEmpty(&Pending->Link) == !Commit);
    ASSERT(Commit || NumOperations != 0);
    if (Commit)
    {
        RemoveEntryList(&Pending->Link);
        InitializeListHead(&Pending->Link);
        if (NumOperations == 0)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            return STATUS_SUCCESS;
        }
        Status = GpuVaEnsureRootPageTable(Process);
        if (!NT_SUCCESS(Status))
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            return Status;
        }
    }
    GpuVaOperationsLimits(Operations, NumOperations, &SpanStart, &SpanEnd);
    Status = GpuVaCloneSpan(Process, SpanStart, SpanEnd, &WorkingHead, &ClonedCount, &SpanStart, &SpanEnd);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        return Status;
    }

    for (Index = 0; Index < NumOperations; ++Index)
    {
        D3DGPU_VIRTUAL_ADDRESS Address;
        D3DGPU_VIRTUAL_ADDRESS ReservationBase;
        ULONGLONG Size;
        ULONGLONG ReservationSize;

        switch (Operations[Index].OperationType)
        {
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP:
                Address = Operations[Index].Map.BaseAddress;
                Size = Operations[Index].Map.SizeInBytes;
                break;
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP:
                Address = Operations[Index].Unmap.BaseAddress;
                Size = Operations[Index].Unmap.SizeInBytes;
                break;
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY:
                Address = Operations[Index].Copy.DestAddress;
                Size = Operations[Index].Copy.SizeInBytes;
                break;
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT:
                Address = Operations[Index].MapProtect.BaseAddress;
                Size = Operations[Index].MapProtect.SizeInBytes;
                break;
            default:
                Status = STATUS_INVALID_PARAMETER;
                goto ValidationDone;
        }

        if (Size == 0 || (Address & GPUVA_PAGE_MASK) != 0 || (Size & GPUVA_PAGE_MASK) != 0)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto ValidationDone;
        }
        if (!GpuVaGetReservationForRange(&WorkingHead, WorkingHead.Flink, Address, Size, &ReservationBase, &ReservationSize, NULL))
        {
            Status = STATUS_CONFLICTING_ADDRESSES;
            goto ValidationDone;
        }
        if (ExpectedReservationSize == 0)
        {
            ExpectedReservationBase = ReservationBase;
            ExpectedReservationSize = ReservationSize;
        }
        else if (ReservationBase != ExpectedReservationBase || ReservationSize != ExpectedReservationSize)
        {
            Status = STATUS_CONFLICTING_ADDRESSES;
            goto ValidationDone;
        }

        if (Operations[Index].OperationType == D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY)
        {
            D3DGPU_VIRTUAL_ADDRESS SourceReservationBase;
            ULONGLONG SourceReservationSize;

            if (!GpuVaGetReservationForRange(&WorkingHead, WorkingHead.Flink, Operations[Index].Copy.SourceAddress, Operations[Index].Copy.SizeInBytes, &SourceReservationBase, &SourceReservationSize, NULL))
            {
                Status = STATUS_CONFLICTING_ADDRESSES;
                goto ValidationDone;
            }
            if (ExpectedSourceReservationSize == 0)
            {
                ExpectedSourceReservationBase = SourceReservationBase;
                ExpectedSourceReservationSize = SourceReservationSize;
            }
            else if (SourceReservationBase != ExpectedSourceReservationBase || SourceReservationSize != ExpectedSourceReservationSize)
            {
                Status = STATUS_CONFLICTING_ADDRESSES;
                goto ValidationDone;
            }
        }

        switch (Operations[Index].OperationType)
        {
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP:
                Status = GpuVaApplyMapOperation(&WorkingHead, Adapter, Process, &Operations[Index], FALSE);
                DxgkGpuVaRecordEvent('m', Operations[Index].Map.BaseAddress, Operations[Index].Map.SizeInBytes, (ULONG)Operations[Index].Map.hAllocation);
                break;
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP:
                Status = GpuVaApplyUnmapOperation(&WorkingHead, &Operations[Index]);
                DxgkGpuVaRecordEvent('u', Operations[Index].Unmap.BaseAddress, Operations[Index].Unmap.SizeInBytes, 0);
                break;
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_COPY:
                Status = GpuVaApplyCopyOperation(&WorkingHead, &Operations[Index]);
                DxgkGpuVaRecordEvent('c', Operations[Index].Copy.DestAddress, Operations[Index].Copy.SizeInBytes, 0);
                break;
            case D3DDDI_UPDATEGPUVIRTUALADDRESS_MAP_PROTECT:
                Status = GpuVaApplyMapOperation(&WorkingHead, Adapter, Process, &Operations[Index], TRUE);
                DxgkGpuVaRecordEvent('p', Operations[Index].MapProtect.BaseAddress, Operations[Index].MapProtect.SizeInBytes, (ULONG)Operations[Index].MapProtect.hAllocation);
                break;
            default:
                Status = STATUS_INVALID_PARAMETER;
                break;
        }

        if (!NT_SUCCESS(Status))
        {
            /* A refused update leaves the UMD believing it owns an address the
             * GPU cannot reach, which surfaces much later as an execution
             * fault or a hang, so name the operation that was refused. */
            DXGKRNL_ERR("DxgkGpuVaApplyUpdate: operation %lu of %lu type=%u refused 0x%08lX\n",
                               Index, NumOperations, (UINT)Operations[Index].OperationType, Status);
            break;
        }
        if (!GpuVaSpanFits(Process, &WorkingHead, ClonedCount))
        {
            Status = STATUS_QUOTA_EXCEEDED;
            break;
        }
    }

ValidationDone:
    if (Commit && NT_SUCCESS(Status))
    {
        ULONGLONG MappedBytes = GpuVaListMappedBytes(&WorkingHead);
        NTSTATUS RollbackStatus = STATUS_SUCCESS;

        GpuVaExchangeSpan(Process, SpanStart, SpanEnd, &WorkingHead, &PreviousHead);

        for (Index = 0; Index < NumOperations; ++Index)
        {
            D3DGPU_VIRTUAL_ADDRESS Address;
            ULONGLONG Size;
            NTSTATUS PteStatus;

            if (!GpuVaOperationSpan(&Operations[Index], &Address, &Size))
                continue;
            PteStatus = GpuVaRewriteSpanPtes(Adapter, Process, Address, Size);
            if (!NT_SUCCESS(PteStatus))
            {
                Status = PteStatus;
                break;
            }
        }

        if (!NT_SUCCESS(Status))
        {
            GpuVaExchangeSpan(Process, SpanStart, SpanEnd, &PreviousHead, &WorkingHead);
            for (Index = 0; Index < NumOperations; ++Index)
            {
                D3DGPU_VIRTUAL_ADDRESS Address;
                ULONGLONG Size;
                NTSTATUS PteStatus;

                if (!GpuVaOperationSpan(&Operations[Index], &Address, &Size))
                    continue;
                PteStatus = GpuVaRewriteSpanPtes(Adapter, Process, Address, Size);
                if (!NT_SUCCESS(PteStatus) && NT_SUCCESS(RollbackStatus))
                    RollbackStatus = PteStatus;
            }
            if (!NT_SUCCESS(RollbackStatus))
            {
                DPRINT1("DxgkGpuVaApplyUpdate: PTE rollback failed 0x%08lx after update failure 0x%08lx\n", RollbackStatus, Status);
                Status = RollbackStatus;
            }
        }
        else
        {
            Process->GpuVaTotalMapped -= min(GpuVaListMappedBytes(&PreviousHead), Process->GpuVaTotalMapped);
            Process->GpuVaTotalMapped += MappedBytes;
            GpuVaFreeList(&PreviousHead);
        }
    }
    GpuVaFreeList(&WorkingHead);
    if (!Commit && NT_SUCCESS(Status))
        InsertTailList(&Process->GpuVaPendingUpdateList, &Pending->Link);
    ExReleaseFastMutex(&Process->GpuVaLock);
    return Status;
}

NTSTATUS
DxgkGpuVaTrackUpdate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PENDING_UPDATE Pending)
{
    return DxgkpGpuVaUpdateWorker(Adapter, Process, Pending, FALSE);
}

VOID
DxgkGpuVaForgetUpdate(
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PENDING_UPDATE Pending)
{
    PAGED_CODE();
    ASSERT(Process != NULL);
    ASSERT(Pending != NULL);
    ExAcquireFastMutex(&Process->GpuVaLock);
    if (!IsListEmpty(&Pending->Link))
    {
        RemoveEntryList(&Pending->Link);
        InitializeListHead(&Pending->Link);
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
}

/*
 * DxgkGpuVaApplyUpdate
 *
 * Validate and COMMIT a batch of UpdateGpuVirtualAddress operations: the
 * fully-updated working list becomes authoritative and the leaf PTEs of
 * every touched span are rewritten from it (CPU_VIRTUAL mode).
 */
NTSTATUS
DxgkGpuVaApplyUpdate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PENDING_UPDATE Pending)
{
    return DxgkpGpuVaUpdateWorker(Adapter, Process, Pending, TRUE);
}


/* ROOT PAGE TABLE ************************************************************/

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
/*
 * GpuVaNodeOwnsGpuMmuPageTables
 *
 * WDDM 2.0 makes the addressing contract a property of the node, not of the
 * adapter: DXGK_NODEMETADATA reports GpuMmuSupported and IoMmuSupported per
 * node ordinal, and DXGKQAITYPE_GPUMMUCAPS only describes what GpuMmu would
 * look like on an adapter that has such a node at all.
 *
 * Only a GpuMmu node executes against a page-table hierarchy that the OS
 * builds and owns, so only a GpuMmu node has a root for dxgkrnl to publish.
 * An IoMmu node translates through the owning process's CPU page tables and a
 * node that reports neither addresses memory physically; on either one the
 * page-table tree the GPU walks belongs to the miniport, and handing it a root
 * of ours replaces an address space we do not own with one that describes only
 * the mappings we happen to know about.  A miniport without
 * DxgkDdiGetNodeMetadata has declared no GpuMmu node at all.
 *
 * IRQL: PASSIVE_LEVEL.
 */
NTSTATUS
DxgkGpuVaQueryNodeGpuMmuSupport(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ UINT NodeOrdinal,
    _Out_ PBOOLEAN Supported)
{
    DXGKARG_GETNODEMETADATA Metadata;
    NTSTATUS Status;

    PAGED_CODE();
    *Supported = FALSE;

    if (DXGK_CB_FULL(Adapter, DxgkDdiGetNodeMetadata) == NULL)
    {
        return STATUS_SUCCESS;
    }

    RtlZeroMemory(&Metadata, sizeof(Metadata));
    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;
    Status = DXGK_CB_FULL(Adapter, DxgkDdiGetNodeMetadata)(
                 Adapter->MiniportDeviceContext, NodeOrdinal, &Metadata);
    DxgkReleaseKmdCall(Adapter);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }


    *Supported = Metadata.GpuMmuSupported ? TRUE : FALSE;
    return STATUS_SUCCESS;
}
#endif /* LIBERNT_WDDM_TARGET_LEVEL >= 2000 */

/* The caller owns the context stream. Process root placement is read under
 * GpuVaLock; roots live until process teardown. */
BOOLEAN
DxgkGpuVaRootPageTableNeedsUpdate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_CONTEXT Context)
{
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    BOOLEAN Changed;

    PAGED_CODE();
    if (Context->GpuMmuNodeKnown && !Context->GpuMmuNode)
        return FALSE;
    ExAcquireFastMutex(&Process->GpuVaLock);
    Changed = !Context->RootPageTablePublished ||
        Context->PublishedRootPageTableEpoch !=
            (ULONG)InterlockedCompareExchange(&Adapter->SubmittedFenceIdentityEpoch, 0, 0) ||
        Context->PublishedRootPageTableAddress.SegmentId != Process->RootPageTableAddress.SegmentId ||
        Context->PublishedRootPageTableAddress.SegmentOffset != Process->RootPageTableAddress.SegmentOffset ||
        Context->PublishedRootPageTableEntries != Process->RootPageTableEntries;
    ExReleaseFastMutex(&Process->GpuVaLock);
    return Changed;
#else
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Context);
    return FALSE;
#endif
}

/*
 * DxgkGpuVaSetRootPageTable
 *
 * Programs the GPU MMU with the process's root page table for a context.
 * Calls DxgkDdiSetRootPageTable on the miniport.
 */
NTSTATUS
DxgkGpuVaSetRootPageTable(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ PDXGKRNL_PROCESS  Process,
    _In_ PDXGKRNL_CONTEXT  Context)
{
    PAGED_CODE();

    DPRINT("DxgkGpuVaSetRootPageTable: Adapter=%p Process=%p Context=%p\n",
           Adapter, Process, Context);

    if (Adapter == NULL || Process == NULL || Context == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Context->Device == NULL || Context->Device->Adapter != Adapter || Context->Device->ProcessRecord != Process)
        return STATUS_INVALID_HANDLE;
    if (InterlockedCompareExchange(&Context->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        return STATUS_DEVICE_REMOVED;

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    if (!DxgkGpuVaRootPageTableNeedsUpdate(Adapter, Process, Context))
        return STATUS_SUCCESS;

    /* The node the context runs on decides who owns its page tables.  Building
     * and publishing a root for a node that is not a GpuMmu node would hand the
     * walker an address space dxgkrnl does not own. */
    if (!Context->GpuMmuNodeKnown)
    {
        NTSTATUS Status = DxgkGpuVaQueryNodeGpuMmuSupport(Adapter,
                                                     Context->NodeOrdinal,
                                                     &Context->GpuMmuNode);
        if (!NT_SUCCESS(Status))
            return Status;
        Context->GpuMmuNodeKnown = TRUE;
    }
    if (!Context->GpuMmuNode)
    {
        DPRINT("DxgkGpuVaSetRootPageTable: node %u is not a GpuMmu node; no root page table to publish\n",
               Context->NodeOrdinal);
        return STATUS_SUCCESS;
    }

    /* Page-table allocation, placement and updates precede packet admission.
     * Never queue paging work recursively from the scheduler's dispatch. */
    if (!DxgkGpuVaPageTableReady(Adapter, Process))
        return STATUS_NOT_SUPPORTED;

    {
        PDXGKRNL_GPUVA_PAGE_TABLE Root;
        BOOLEAN Placed;

        /* The published address is where the walker starts, so the root has to
         * own its placement before it is named.  A root still waiting for one
         * has no address at all, and offset zero of a segment is a legal
         * address the miniport cannot tell apart from an unplaced root. */
        ExAcquireFastMutex(&Process->GpuVaLock);
        Root = (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;
        Placed = (BOOLEAN)(Root != NULL && !Root->PlacementPending);
        ExReleaseFastMutex(&Process->GpuVaLock);
        if (!Placed)
        {
            DXGKRNL_ERR("DxgkGpuVa: root page table has no placement; not publishing a root for context %p\n",
                        Context);
            return STATUS_DEVICE_NOT_READY;
        }
    }

    {
        DXGKARG_SETROOTPAGETABLE SetArgs;

        RtlZeroMemory(&SetArgs, sizeof(SetArgs));
        SetArgs.hContext = Context->hMiniportContext;
        ExAcquireFastMutex(&Process->GpuVaLock);
        SetArgs.Address = Process->RootPageTableAddress;
        SetArgs.NumEntries = Process->RootPageTableEntries;
        ExReleaseFastMutex(&Process->GpuVaLock);
        if (!DxgkAcquireKmdCallForDispatch(Adapter))
            return STATUS_DELETE_PENDING;
        if (InterlockedCompareExchange(&Context->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        {
            DxgkReleaseKmdCall(Adapter);
            return STATUS_DEVICE_REMOVED;
        }
        DXGK_CB_FULL(Adapter, DxgkDdiSetRootPageTable)(Adapter->MiniportDeviceContext, &SetArgs);
        DXGKRNL_VERBOSE("DxgkGpuVaSetRootPageTable: published root seg=%u off=0x%I64x entries=%u for ctx %p (kmd %p) seq=#%I64d\n",
                     SetArgs.Address.SegmentId, (ULONGLONG)SetArgs.Address.SegmentOffset, SetArgs.NumEntries, Context, SetArgs.hContext, DxgkDiagSequence());
        Context->PublishedRootPageTableAddress = SetArgs.Address;
        Context->PublishedRootPageTableEntries = SetArgs.NumEntries;
        Context->PublishedRootPageTableEpoch =
            (ULONG)InterlockedCompareExchange(&Adapter->SubmittedFenceIdentityEpoch, 0, 0);
        Context->RootPageTablePublished = TRUE;
        DxgkReleaseKmdCall(Adapter);
    }
#else
    UNREFERENCED_PARAMETER(Context);
    return STATUS_NOT_SUPPORTED;
#endif

    return STATUS_SUCCESS;
}


/*
 * DxgkGpuVaGetRootPageTableSize
 *
 * Query the miniport for the root page table allocation size
 * needed to cover NumberOfPte entries.
 */
SIZE_T
DxgkGpuVaGetRootPageTableSize(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ UINT              NumberOfPte,
    _In_ UINT              PhysicalAdapterIndex)
{
    PAGED_CODE();

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    if (Adapter != NULL &&
        DXGK_CB_FULL(Adapter, DxgkDdiGetRootPageTableSize) != NULL)
    {
        DXGKARG_GETROOTPAGETABLESIZE Args;
        SIZE_T Size;

        Args.NumberOfPte       = NumberOfPte;
        Args.PhysicalAdapterIndex = PhysicalAdapterIndex;

        if (!DxgkAcquireKmdCall(Adapter))
            return 0;
        Size = DXGK_CB_FULL(Adapter, DxgkDdiGetRootPageTableSize)(Adapter->MiniportDeviceContext, &Args);
        DxgkReleaseKmdCall(Adapter);

        DPRINT("DxgkGpuVaGetRootPageTableSize: NumberOfPte=%u size=%Iu\n",
               NumberOfPte, Size);
        return Size;
    }
#else
    UNREFERENCED_PARAMETER(NumberOfPte);
    UNREFERENCED_PARAMETER(PhysicalAdapterIndex);
#endif

    return 0;
}


/* RESIDENCY MANAGEMENT *******************************************************/

/*
 * DxgkGpuVaMakeResident
 *
 * Execute the WDDM 2.0 MakeResident residency-reference transaction after the
 * end-to-end residency gate is enabled.  Nonempty work remains unobservable
 * while paging execution, completion, budgets, and teardown are incomplete.
 */
NTSTATUS
DxgkGpuVaMakeResident(
    _In_    PDXGKRNL_ADAPTER   Adapter,
    _In_    PDXGKRNL_PROCESS   Process,
    _In_opt_ PDXGKRNL_DEVICE   Device,
    _In_    D3DKMT_HANDLE      hPagingSyncObject,
    _Inout_opt_ volatile LONG64 *PagingFenceCounter,
    _In_reads_(NumAllocations) CONST D3DKMT_HANDLE *AllocationList,
    _In_    ULONG              NumAllocations,
    _In_    BOOLEAN            CantTrimFurther,
    _In_    BOOLEAN            MustSucceed,
    _Out_   ULONG             *OutCompleted,
    _Out_   ULONGLONG         *OutNumBytesToTrim,
    _Out_   ULONGLONG         *OutPagingFenceValue)
{
    PDXGKVMM_ALLOCATION *Allocations;
    BOOLEAN PagingQueued = FALSE;
    ULONG i;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    DPRINT("DxgkGpuVaMakeResident: %lu allocations\n", NumAllocations);

    if (Adapter == NULL || Process == NULL || Process->Adapter != Adapter || AllocationList == NULL || NumAllocations == 0 || OutCompleted == NULL || OutNumBytesToTrim == NULL || OutPagingFenceValue == NULL)
        return STATUS_INVALID_PARAMETER;

    *OutCompleted = 0;
    *OutNumBytesToTrim = 0;
    *OutPagingFenceValue = 0;

    if (NumAllocations > MAXLONG ||
        (SIZE_T)NumAllocations > MAXULONG_PTR / sizeof(*Allocations))
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Allocations = ExAllocatePoolWithTag(PagedPool,
                                        (SIZE_T)NumAllocations *
                                            sizeof(*Allocations),
                                        TAG_DXGK_GPUVA);
    if (Allocations == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Allocations,
                  (SIZE_T)NumAllocations * sizeof(*Allocations));

    /*
     * Capture every physical backing before the first residency mutation.
     * Rollback therefore never re-resolves a logical handle that destroy may
     * already have unpublished.
     */
    for (i = 0; i < NumAllocations; ++i)
    {
        Status = DxgkVidMmReferenceProcessAllocation(
                     (HANDLE)(ULONG_PTR)AllocationList[i],
                     Adapter,
                     Process,
                     &Allocations[i]);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }

    Status = DxgkVidMmMakeResidentBatch(Adapter,
                                        Process,
                                        Device,
                                        Allocations,
                                        NumAllocations,
                                        hPagingSyncObject,
                                        PagingFenceCounter,
                                        CantTrimFurther,
                                        MustSucceed,
                                        OutNumBytesToTrim,
                                        OutPagingFenceValue,
                                        &PagingQueued);
    if (NT_SUCCESS(Status))
        *OutCompleted = NumAllocations;

Cleanup:
    for (i = 0; i < NumAllocations; ++i)
    {
        if (Allocations[i] != NULL)
            DxgkVidMmDereferenceAllocation(Allocations[i]);
    }
    ExFreePoolWithTag(Allocations, TAG_DXGK_GPUVA);
    if (!NT_SUCCESS(Status))
        return Status;
    /* Queued paging work completes through the paging queue's monitored
     * fence; the caller waits *OutPagingFenceValue per the native contract. */
    return PagingQueued ? STATUS_PENDING : STATUS_SUCCESS;
}


/*
 * DxgkGpuVaEvict
 *
 * Execute the WDDM 2.0 Evict residency-reference transaction after the
 * end-to-end residency gate is enabled.  Nonempty work remains unobservable
 * while paging execution, completion, budgets, and teardown are incomplete.
 */
NTSTATUS
DxgkGpuVaEvict(
    _In_    PDXGKRNL_ADAPTER   Adapter,
    _In_    PDXGKRNL_PROCESS   Process,
    _In_opt_ PDXGKRNL_DEVICE   Device,
    _In_reads_(NumAllocations) CONST D3DKMT_HANDLE *AllocationList,
    _In_    ULONG              NumAllocations,
    _In_    BOOLEAN            EvictOnlyIfNecessary,
    _Out_   ULONGLONG         *OutNumBytesToTrim)
{
    PDXGKVMM_ALLOCATION *Allocations;
    ULONG i;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    DPRINT("DxgkGpuVaEvict: %lu allocations\n", NumAllocations);

    if (Adapter == NULL || Process == NULL || Process->Adapter != Adapter || AllocationList == NULL || NumAllocations == 0 || OutNumBytesToTrim == NULL)
        return STATUS_INVALID_PARAMETER;

    *OutNumBytesToTrim = 0;
    if (NumAllocations > MAXLONG ||
        (SIZE_T)NumAllocations > MAXULONG_PTR / sizeof(*Allocations))
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Allocations = ExAllocatePoolWithTag(PagedPool,
                                        (SIZE_T)NumAllocations *
                                            sizeof(*Allocations),
                                        TAG_DXGK_GPUVA);
    if (Allocations == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Allocations,
                  (SIZE_T)NumAllocations * sizeof(*Allocations));

    for (i = 0; i < NumAllocations; ++i)
    {
        Status = DxgkVidMmReferenceProcessAllocation(
                     (HANDLE)(ULONG_PTR)AllocationList[i],
                     Adapter,
                     Process,
                     &Allocations[i]);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }
    Status = DxgkVidMmEvictBatch(Adapter,
                                 Device,
                                 Allocations,
                                 NumAllocations,
                                 EvictOnlyIfNecessary,
                                 OutNumBytesToTrim);

Cleanup:
    for (i = 0; i < NumAllocations; ++i)
    {
        if (Allocations[i] != NULL)
            DxgkVidMmDereferenceAllocation(Allocations[i]);
    }
    ExFreePoolWithTag(Allocations, TAG_DXGK_GPUVA);
    return Status;
}


/* CPU HOST APERTURE **********************************************************/

/*
 * DxgkGpuVaMapCpuHostAperture
 *
 * Map GPU memory into a CPU-visible aperture segment via the miniport.
 */
NTSTATUS
DxgkGpuVaMapCpuHostAperture(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ HANDLE            hAllocation,
    _In_ WORD              SegmentId,
    _In_ UINT64            NumberOfPages,
    _In_ UINT32           *pCpuHostAperturePages,
    _In_ UINT64           *pMemorySegmentPages)
{
    PAGED_CODE();

    DPRINT("DxgkGpuVaMapCpuHostAperture: Adapter=%p hAlloc=%p Seg=%u "
           "Pages=%I64u\n",
           Adapter, hAllocation, SegmentId, NumberOfPages);

    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    if (DXGK_CB_FULL(Adapter, DxgkDdiMapCpuHostAperture) != NULL)
    {
        DXGKARG_MAPCPUHOSTAPERTURE Args;
        NTSTATUS Status;

        RtlZeroMemory(&Args, sizeof(Args));
        Args.hAllocation           = hAllocation;
        Args.SegmentId             = SegmentId;
        Args.PhysicalAdapterIndex  = 0;
        Args.NumberOfPages         = NumberOfPages;
        Args.pCpuHostAperturePages = pCpuHostAperturePages;
        Args.pMemorySegmentPages   = pMemorySegmentPages;

        if (!DxgkAcquireKmdCall(Adapter))
            return STATUS_DELETE_PENDING;
        Status = DXGK_CB_FULL(Adapter, DxgkDdiMapCpuHostAperture)(Adapter->MiniportDeviceContext, &Args);
        DxgkReleaseKmdCall(Adapter);
        return Status;
    }
#else
    UNREFERENCED_PARAMETER(hAllocation);
    UNREFERENCED_PARAMETER(SegmentId);
    UNREFERENCED_PARAMETER(NumberOfPages);
    UNREFERENCED_PARAMETER(pCpuHostAperturePages);
    UNREFERENCED_PARAMETER(pMemorySegmentPages);
#endif

    return STATUS_NOT_SUPPORTED;
}


/*
 * DxgkGpuVaUnmapCpuHostAperture
 *
 * Unmap GPU memory from a CPU-visible aperture segment.
 */
NTSTATUS
DxgkGpuVaUnmapCpuHostAperture(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ UINT64            NumberOfPages,
    _In_ UINT32           *pCpuHostAperturePages,
    _In_ WORD              SegmentId)
{
    PAGED_CODE();

    DPRINT("DxgkGpuVaUnmapCpuHostAperture: Adapter=%p Seg=%u Pages=%I64u\n",
           Adapter, SegmentId, NumberOfPages);

    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    if (DXGK_CB_FULL(Adapter, DxgkDdiUnmapCpuHostAperture) != NULL)
    {
        DXGKARG_UNMAPCPUHOSTAPERTURE Args;
        NTSTATUS Status;

        RtlZeroMemory(&Args, sizeof(Args));
        Args.NumberOfPages         = NumberOfPages;
        Args.pCpuHostAperturePages = pCpuHostAperturePages;
        Args.SegmentId             = SegmentId;
        Args.PhysicalAdapterIndex  = 0;

        if (!DxgkAcquireKmdCall(Adapter))
            return STATUS_DELETE_PENDING;
        Status = DXGK_CB_FULL(Adapter, DxgkDdiUnmapCpuHostAperture)(Adapter->MiniportDeviceContext, &Args);
        DxgkReleaseKmdCall(Adapter);
        return Status;
    }
#else
    UNREFERENCED_PARAMETER(NumberOfPages);
    UNREFERENCED_PARAMETER(pCpuHostAperturePages);
    UNREFERENCED_PARAMETER(SegmentId);
#endif

    return STATUS_NOT_SUPPORTED;
}

/* TDR diagnostics: recent GPU virtual address operations, in order. */
#define DXGKP_GPUVA_EVENT_RING_SIZE 512

/*
 * TDR diagnostics: hex-dump a GPU-visible buffer through the owning process's
 * GPU VA bindings, and list the process's mapped ranges.  PASSIVE/APC only.
 */
VOID
DxgkGpuVaDumpBuffer(
    _In_opt_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS GpuVa,
    _In_ ULONG Size)
{
    PDXGKRNL_GPUVA_RANGE Range;
    PDXGKVMM_ALLOCATION Allocation = NULL;
    ULONGLONG Offset = 0;
    const ULONG *Words;
    ULONG Count, i;

    if (Process == NULL || GpuVa == 0 || Size == 0)
    {
        DXGKRNL_ERR("DxgkGpuVaDumpBuffer: nothing to dump (process=%p va=0x%I64x size=%lu)\n", Process, GpuVa, Size);
        return;
    }
    if (KeGetCurrentIrql() > APC_LEVEL)
    {
        DXGKRNL_ERR("DxgkGpuVaDumpBuffer: irql %u too high\n", KeGetCurrentIrql());
        return;
    }
    ExAcquireFastMutex(&Process->GpuVaLock);
    Range = GpuVaFindOverlapping(Process, GpuVa, 1);
    if (Range != NULL && Range->State == GpuVaStateMapped && Range->Binding != NULL)
    {
        Allocation = Range->Binding->BackingAllocation != NULL ? Range->Binding->BackingAllocation : Range->Binding->LogicalAllocation;
        Offset = (GpuVa - Range->GpuVirtualAddress) + Range->AllocationOffset;
    }
    if (Range == NULL)
    {
        DXGKRNL_ERR("DxgkGpuVaDumpBuffer: va=0x%I64x is not mapped in process %p\n", GpuVa, Process);
    }
    else
    {
        DXGKRNL_ERR("DxgkGpuVaDumpBuffer: va=0x%I64x size=%lu range=[0x%I64x+0x%I64x] state=%d hAlloc=%p alloc=%p offset=0x%I64x\n",
                    GpuVa, Size, Range->GpuVirtualAddress, Range->SizeInBytes, (int)Range->State, Range->hAllocation, Allocation, Offset);
    }
    if (Allocation != NULL)
    {
        DXGKRNL_ERR("DxgkGpuVaDumpBuffer: alloc handle=0x%x size=0x%I64x segment=%u resident=%d sysmem=%p cpu=%p phys=0x%I64x\n",
                    Allocation->Handle, (ULONGLONG)Allocation->Size, Allocation->SegmentId, (int)Allocation->Resident,
                    Allocation->SystemMemory, Allocation->CpuAddress, (ULONGLONG)Allocation->PhysicalAddress.QuadPart);
        if (Allocation->SystemMemory != NULL && Offset + Size <= Allocation->Size)
        {
            Words = (const ULONG *)((PUCHAR)Allocation->SystemMemory + Offset);
            Count = Size / sizeof(ULONG);
            for (i = 0; i < Count; i += 8)
            {
                DXGKRNL_ERR("DMA[%04lx] %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n",
                            i * 4,
                            Words[i], i + 1 < Count ? Words[i + 1] : 0, i + 2 < Count ? Words[i + 2] : 0, i + 3 < Count ? Words[i + 3] : 0,
                            i + 4 < Count ? Words[i + 4] : 0, i + 5 < Count ? Words[i + 5] : 0, i + 6 < Count ? Words[i + 6] : 0, i + 7 < Count ? Words[i + 7] : 0);
            }
        }
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
}

/* Copy Size bytes of GPU-visible process memory at Va into Buffer through
 * the process's mappings (system-memory backed allocations only). */
static BOOLEAN
DxgkpGpuVaReadProcessMemory(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Va,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    PDXGKRNL_GPUVA_RANGE Range;
    PDXGKVMM_ALLOCATION Allocation;
    ULONGLONG Offset;

    RtlZeroMemory(Buffer, Size);
    Range = GpuVaFindOverlapping(Process, Va, Size);
    if (Range == NULL || Range->State != GpuVaStateMapped || Range->Binding == NULL ||
        Va < Range->GpuVirtualAddress || Va + Size > Range->GpuVirtualAddress + Range->SizeInBytes)
    {
        return FALSE;
    }
    Allocation = Range->Binding->BackingAllocation != NULL ? Range->Binding->BackingAllocation : Range->Binding->LogicalAllocation;
    if (Allocation == NULL || Allocation->SystemMemory == NULL)
        return FALSE;
    Offset = (Va - Range->GpuVirtualAddress) + Range->AllocationOffset;
    if (Offset + Size > Allocation->Size)
        return FALSE;
    RtlCopyMemory(Buffer, (PUCHAR)Allocation->SystemMemory + Offset, Size);
    return TRUE;
}

/* Public form of the reader above for submit-time capture: PASSIVE_LEVEL,
 * GpuVaLock not held.  FALSE when [Va, Va+Size) is not one mapped,
 * system-memory-backed span. */
BOOLEAN
DxgkGpuVaCopyFromProcess(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Va,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    BOOLEAN Copied;

    PAGED_CODE();
    if (Process == NULL || Va == 0 || Buffer == NULL || Size == 0)
        return FALSE;
    ExAcquireFastMutex(&Process->GpuVaLock);
    Copied = DxgkpGpuVaReadProcessMemory(Process, Va, Buffer, Size);
    ExReleaseFastMutex(&Process->GpuVaLock);
    return Copied;
}

/*
 * TDR diagnostics for a Gen12 render batch: find the surface-state base and
 * the last pixel-shader binding table in the batch, then print the surface
 * states the sampler would read.  Canonical (sign-extended) 48-bit addresses
 * are folded back to the GPU VA.
 */
static ULONGLONG GpuVaRawEntry( _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table, _In_ ULONG Index);


VOID
DxgkGpuVaDumpProcessRanges(
    _In_opt_ PDXGKRNL_PROCESS Process)
{
    PLIST_ENTRY Entry;
    ULONG Index = 0;

    if (Process == NULL || KeGetCurrentIrql() > APC_LEVEL)
        return;
    ExAcquireFastMutex(&Process->GpuVaLock);
    for (Entry = Process->GpuVaRangeList.Flink;
         Entry != &Process->GpuVaRangeList && Index < 120;
         Entry = Entry->Flink, Index++)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        PDXGKVMM_ALLOCATION Allocation = NULL;

        if (Range->Binding != NULL)
            Allocation = Range->Binding->BackingAllocation != NULL ? Range->Binding->BackingAllocation : Range->Binding->LogicalAllocation;
        DXGKRNL_ERR("RANGE %3lu va=0x%I64x size=0x%I64x state=%d hAlloc=%p off=0x%I64x prot=0x%I64x seg=%u res=%d asize=0x%I64x\n",
                    Index, Range->GpuVirtualAddress, Range->SizeInBytes, (int)Range->State, Range->hAllocation, Range->AllocationOffset,
                    Range->Protection.Value,
                    Allocation != NULL ? Allocation->SegmentId : 0, Allocation != NULL ? (int)Allocation->Resident : -1,
                    Allocation != NULL ? (ULONGLONG)Allocation->Size : 0ULL);
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
}


static ULONGLONG
GpuVaRawEntry(
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _In_ ULONG Index)
{
    ULONG EntrySize = Table->EntryCount != 0 ? Table->Bytes / Table->EntryCount : 8;
    const UCHAR *Raw;

    if (Table->KernelVa == NULL || Table->PlacementPending || Table->PagingVa != 0 || EntrySize == 0 || EntrySize > 16)
        return 0;
    if (Table->SegmentId != 0 && Table->SegmentMdl == NULL && Table->ShadowVa == NULL)
        return 0;
    Raw = (const UCHAR *)Table->KernelVa + (ULONGLONG)Index * EntrySize;
    if (EntrySize >= 8)
        return *(const volatile ULONGLONG *)Raw;
    return *(const volatile ULONG *)Raw;
}

static ULONG GpuVaVerifyAbove4G;

static VOID
GpuVaVerifyTable(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_GPUVA_PAGE_TABLE Table,
    _Inout_ PULONG Tables,
    _Inout_ PULONG Valid,
    _Inout_ PULONG Missing,
    _Inout_ PULONG InvalidNonzero,
    _Inout_ PULONG Printed)
{
    ULONG i;
    ULONGLONG Coverage = 1ULL << GpuVaLevelShift(Adapter, Table->Level);

    (*Tables)++;
    for (i = 0; i < Table->EntryCount; i++)
    {
        BOOLEAN Ours = Table->Entries[i].Valid != 0 && !(Table->Slots64K & (1UL << (i / DXGKP_GPU_PAGES_PER_64K % 32)));
        ULONGLONG Raw = GpuVaRawEntry(Table, i);

        if (Ours)
        {
            (*Valid)++;
            if (Table->Level == 0 && Table->Entries[i].PageAddress >= 0x100000ULL)
                GpuVaVerifyAbove4G++;
        }
        if (Ours && Raw == 0)
            (*Missing)++;
        else if (!Ours && Raw != 0)
        {
            /* Invalid hardware entries can carry a scratch-page address.
             * Their encoding belongs to the miniport, not DXGK_PTE. */
            (*InvalidNonzero)++;
            continue;
        }
        else
            continue;
        if ((*Printed)++ < 10)
        {
            DXGKRNL_ERR("PT MISMATCH level=%lu table=%p idx=%lu va=0x%I64x ours(valid=%u seg=%u page=0x%I64x flags=0x%I64x) raw=0x%I64x\n",
                        Table->Level, Table->KernelVa, i, Table->CoverageBase + (ULONGLONG)i * Coverage,
                        (UINT)Table->Entries[i].Valid, (UINT)Table->Entries[i].Segment,
                        (ULONGLONG)Table->Entries[i].PageAddress, (ULONGLONG)Table->Entries[i].Flags, Raw);
        }
    }
    if (Table->Level > 0 && Table->Children != NULL)
    {
        for (i = 0; i < Table->EntryCount; i++)
        {
            if (Table->Children[i] != NULL)
                GpuVaVerifyTable(Adapter, Table->Children[i], Tables, Valid, Missing, InvalidNonzero, Printed);
        }
    }
}

/*
 * TDR diagnostics: compare the page-table entries this driver asked the
 * miniport to write (Table->Entries) with what the miniport actually wrote
 * into the GPU-visible tables (Table->KernelVa). Count nonzero invalid
 * encodings separately; ZeroInPteSupported does not specify their format.
 */
VOID
DxgkGpuVaVerifyProcessTables(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_PROCESS Process)
{
    ULONG Tables = 0, Valid = 0, Missing = 0, InvalidNonzero = 0, Printed = 0;
    ULONG Above4G = 0;
    PDXGKRNL_GPUVA_PAGE_TABLE Root;

    if (Adapter == NULL || Process == NULL || KeGetCurrentIrql() > APC_LEVEL || !Adapter->PageTableLevelsValid)
        return;
    ExAcquireFastMutex(&Process->GpuVaLock);
    GpuVaVerifyAbove4G = 0;
    Root = (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;
    if (Root != NULL)
        GpuVaVerifyTable(Adapter, Root, &Tables, &Valid, &Missing, &InvalidNonzero, &Printed);
    Above4G = GpuVaVerifyAbove4G;
    ExReleaseFastMutex(&Process->GpuVaLock);
    DXGKRNL_ERR("PT VERIFY process=%p root=%p tables=%lu valid-entries=%lu missing-in-hw=%lu invalid-nonzero=%lu leaf-pages-above-4G=%lu (highest-acceptable=0x%I64x)\n",
                Process, Root, Tables, Valid, Missing, InvalidNonzero, Above4G, (ULONGLONG)Adapter->HighestAcceptableAddress.QuadPart);
}

/*
 * Walks every mapped range of a process and reports only those whose page
 * table hierarchy cannot be walked to a leaf.  An "invalid PDE" fault names
 * no address on this hardware, so the mapping that lost its directory entry
 * has to be found by auditing what the process believes is mapped.
 */
VOID
DxgkGpuVaAuditMappings(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_PROCESS Process)
{
    PLIST_ENTRY Entry;
    ULONG Mapped = 0;
    ULONG Broken = 0;

    if (Adapter == NULL || Process == NULL ||
        KeGetCurrentIrql() > APC_LEVEL || !Adapter->PageTableLevelsValid)
    {
        return;
    }

    ExAcquireFastMutex(&Process->GpuVaLock);
    for (Entry = Process->GpuVaRangeList.Flink;
         Entry != &Process->GpuVaRangeList;
         Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_RANGE Range =
            CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_RANGE, RangeListEntry);
        PDXGKRNL_GPUVA_PAGE_TABLE Table;
        D3DGPU_VIRTUAL_ADDRESS Va;
        ULONG Level;
        ULONG BadLevel = MAXULONG;

        if (Range->State != GpuVaStateMapped)
            continue;
        Mapped++;

        Va = Range->GpuVirtualAddress;
        Table = (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;
        for (Level = GpuVaLevelCount(Adapter); Level-- > 0 && Table != NULL;)
        {
            ULONG Index = GpuVaPteIndexFor(Adapter, Va, Level);

            if (Index >= Table->EntryCount ||
                (!Table->Entries[Index].Valid && (Table->Entries64KB == NULL || !Table->Entries64KB[Index].Valid)))
            {
                BadLevel = Level;
                break;
            }
            Table = (Level > 0 && Table->Children != NULL) ? Table->Children[Index] : NULL;
            if (Level > 0 && Table == NULL)
            {
                BadLevel = Level;
                break;
            }
        }

        if (BadLevel != MAXULONG && Broken < 16)
        {
            Broken++;
            DXGKRNL_ERR("AUDIT va=0x%I64x size=0x%I64x prot=0x%I64x broken at level %lu\n",
                        Range->GpuVirtualAddress,
                        Range->SizeInBytes,
                        Range->DriverProtection,
                        BadLevel);
        }
    }
    ExReleaseFastMutex(&Process->GpuVaLock);

    DXGKRNL_ERR("AUDIT: %lu mapped range(s), %lu with an unwalkable hierarchy\n",
                Mapped, Broken);
}

VOID
DxgkGpuVaDumpTranslation(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Va)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table;
    ULONG Level;

    if (Adapter == NULL || Process == NULL || KeGetCurrentIrql() > APC_LEVEL || !Adapter->PageTableLevelsValid)
        return;
    ExAcquireFastMutex(&Process->GpuVaLock);
    Table = (PDXGKRNL_GPUVA_PAGE_TABLE)Process->hRootPageTable;
    for (Level = GpuVaLevelCount(Adapter); Level-- > 0 && Table != NULL;)
    {
        ULONG Index = GpuVaPteIndexFor(Adapter, Va, Level);

        if (Index >= Table->EntryCount)
        {
            DXGKRNL_ERR("XLATE va=0x%I64x level=%lu index %lu out of range (%lu)\n", Va, Level, Index, Table->EntryCount);
            break;
        }
        DXGKRNL_ERR("XLATE va=0x%I64x level=%lu table=%p(phys 0x%I64x) idx=%lu ours(valid=%u seg=%u page=0x%I64x flags=0x%I64x) raw=0x%I64x\n",
                    Va, Level, Table->KernelVa, (ULONGLONG)Table->Physical.QuadPart, Index,
                    (UINT)Table->Entries[Index].Valid, (UINT)Table->Entries[Index].Segment,
                    (ULONGLONG)Table->Entries[Index].PageAddress, (ULONGLONG)Table->Entries[Index].Flags,
                    GpuVaRawEntry(Table, Index));
        Table = (Level > 0 && Table->Children != NULL) ? Table->Children[Index] : NULL;
    }
    ExReleaseFastMutex(&Process->GpuVaLock);
}

typedef struct _DXGKP_GPUVA_EVENT
{
    volatile LONG64 Sequence;
    CHAR            Op;
    ULONG           Handle;
    ULONGLONG       Address;
    ULONGLONG       Size;
} DXGKP_GPUVA_EVENT;

static DXGKP_GPUVA_EVENT DxgkpGpuVaEvents[DXGKP_GPUVA_EVENT_RING_SIZE];
static volatile LONG64 DxgkpGpuVaEventNext;
volatile LONG64 DxgkDiagGlobalSequence;

VOID
DxgkGpuVaRecordEvent(
    _In_ CHAR Op,
    _In_ ULONGLONG Address,
    _In_ ULONGLONG Size,
    _In_ ULONG Handle)
{
    LONG64 Slot = InterlockedIncrement64(&DxgkpGpuVaEventNext);
    LONG64 Sequence = DxgkDiagSequence();
    DXGKP_GPUVA_EVENT *Event = &DxgkpGpuVaEvents[(ULONG)(Slot - 1) % DXGKP_GPUVA_EVENT_RING_SIZE];

    Event->Sequence = 0;
    KeMemoryBarrier();
    Event->Op = Op;
    Event->Address = Address;
    Event->Size = Size;
    Event->Handle = Handle;
    KeMemoryBarrier();
    Event->Sequence = Sequence;
}

VOID
DxgkGpuVaDumpRecentEvents(VOID)
{
    LONG64 Next = DxgkpGpuVaEventNext;
    ULONG Index;
    const ULONG DumpCount = min(DXGKP_GPUVA_EVENT_RING_SIZE, 32u);

    /* Serial debug output is synchronous. Dumping the full ring can consume
     * the TDR DDI deadline before ResetFromTimeout is even called. Retain the
     * full ring for the debugger, but print only its most recent entries. */
    DXGKRNL_ERR("TDR last %lu GPU VA operations (oldest first; R=reserve F=free M=map D=destroy W=destroy-wait; #=global seq):\n", DumpCount);
    for (Index = DXGKP_GPUVA_EVENT_RING_SIZE - DumpCount;
         Index < DXGKP_GPUVA_EVENT_RING_SIZE; Index++)
    {
        DXGKP_GPUVA_EVENT Event = DxgkpGpuVaEvents[(ULONG)(Next + Index) % DXGKP_GPUVA_EVENT_RING_SIZE];

        if (Event.Sequence == 0)
            continue;
        DXGKRNL_ERR("TDR   #%I64d %c va=0x%I64x size=0x%I64x alloc=0x%X\n",
                    Event.Sequence, Event.Op, Event.Address, Event.Size, Event.Handle);
    }
}


static BOOLEAN
GpuVaGetDriverReservationGeometry(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ ULONGLONG *LeafEntryCoverage,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *FirstDriverAddress,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *AddressSpaceEnd)
{
    ULONG LeafEntryShift;

    if (Adapter == NULL || LeafEntryCoverage == NULL ||
        FirstDriverAddress == NULL || AddressSpaceEnd == NULL ||
        !Adapter->GpuMmuCapsValid || !Adapter->PageTableLevelsValid ||
        GpuVaLevelCount(Adapter) == 0 ||
        Adapter->GpuMmuCaps.VirtualAddressBitCount == 0 ||
        Adapter->GpuMmuCaps.VirtualAddressBitCount >= 64)
    {
        return FALSE;
    }

    LeafEntryShift = GpuVaLevelShift(Adapter, 0);
    if (LeafEntryShift >= 64)
        return FALSE;

    *LeafEntryCoverage = 1ULL << LeafEntryShift;
    *FirstDriverAddress = GPUVA_START_ADDRESS;
    *AddressSpaceEnd = 1ULL << Adapter->GpuMmuCaps.VirtualAddressBitCount;
    return TRUE;
}

/*
 * Reserve GPU virtual address space on behalf of a miniport while its
 * DxgkDdiCreateProcess callback is active.  These ranges live until process
 * teardown and remain distinguishable from reservations owned by the UMD.
 */
NTSTATUS
DxgkGpuVaReserveDriverRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS BaseAddress,
    _In_ ULONGLONG SizeInBytes,
    _In_ ULONG Alignment,
    _In_ BOOLEAN AllowUserModeMapping,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress)
{
    PDXGKRNL_GPUVA_RANGE Range;
    D3DGPU_VIRTUAL_ADDRESS ActualAddress;
    D3DGPU_VIRTUAL_ADDRESS FirstDriverAddress;
    D3DGPU_VIRTUAL_ADDRESS AddressSpaceEnd;
    ULONGLONG LeafEntryCoverage;
    ULONGLONG EffectiveAlignment;

    PAGED_CODE();

    /*
     * DXGKARGCB_RESERVEGPUVIRTUALADDRESSRANGE.Alignment carries no documented
     * lower bound: zero means the miniport has no alignment requirement beyond
     * the one the page tables already impose.  Rejecting it made every such
     * request fail STATUS_INVALID_PARAMETER, which took DxgkDdiCreateProcess
     * down with it.  Treat zero as "leaf granularity" and note that computing
     * (Alignment - 1) on zero would underflow the mask below.
     */
    if (Process == NULL || OutAddress == NULL || SizeInBytes == 0 ||
        (Alignment != 0 && (Alignment & (Alignment - 1)) != 0))
    {
        DPRINT1("DxgkGpuVaReserveDriverRange: bad arguments process=%p out=%p "
                "base=0x%I64x size=0x%I64x align=0x%lx\n",
                Process, OutAddress, BaseAddress, SizeInBytes, Alignment);
        return STATUS_INVALID_PARAMETER;
    }
    if (Process->Adapter != Adapter)
    {
        DPRINT1("DxgkGpuVaReserveDriverRange: process %p belongs to adapter %p, "
                "reservation is for adapter %p\n",
                Process, Process->Adapter, Adapter);
        return STATUS_INVALID_PARAMETER;
    }
    if (!GpuVaGetDriverReservationGeometry(Adapter,
                                           &LeafEntryCoverage,
                                           &FirstDriverAddress,
                                           &AddressSpaceEnd))
    {
        DPRINT1("DxgkGpuVaReserveDriverRange: no reservation geometry for adapter %p "
                "(mmucaps=%u pagetablelevels=%u levels=%lu vabits=%u)\n",
                Adapter,
                Adapter != NULL ? Adapter->GpuMmuCapsValid : 0,
                Adapter != NULL ? Adapter->PageTableLevelsValid : 0,
                Adapter != NULL ? GpuVaLevelCount(Adapter) : 0,
                Adapter != NULL ? Adapter->GpuMmuCaps.VirtualAddressBitCount : 0);
        return STATUS_INVALID_PARAMETER;
    }

    *OutAddress = 0;
    EffectiveAlignment = max((ULONGLONG)Alignment, LeafEntryCoverage);

    if ((SizeInBytes & (LeafEntryCoverage - 1)) != 0 ||
        (BaseAddress != 0 &&
         ((BaseAddress & (EffectiveAlignment - 1)) != 0 ||
          BaseAddress < FirstDriverAddress ||
          BaseAddress >= AddressSpaceEnd ||
          SizeInBytes > AddressSpaceEnd - BaseAddress)) ||
        (BaseAddress == 0 && SizeInBytes > AddressSpaceEnd - FirstDriverAddress))
    {
        DPRINT1("DxgkGpuVaReserveDriverRange: rejected base=0x%I64x size=0x%I64x "
                "align=0x%lx effalign=0x%I64x leaf=0x%I64x first=0x%I64x end=0x%I64x\n",
                BaseAddress, SizeInBytes, Alignment, EffectiveAlignment,
                LeafEntryCoverage, FirstDriverAddress, AddressSpaceEnd);
        return STATUS_INVALID_PARAMETER;
    }

    Range = GpuVaAllocRange();
    if (Range == NULL)
        return STATUS_NO_MEMORY;

    ExAcquireFastMutex(&Process->GpuVaLock);
    if (Process->GpuVaRangeCount >= Process->GpuVaRangeLimit)
    {
        ExReleaseFastMutex(&Process->GpuVaLock);
        GpuVaFreeRange(Range);
        return STATUS_QUOTA_EXCEEDED;
    }

    if (BaseAddress != 0)
    {
        ActualAddress = BaseAddress;
        if (GpuVaFindOverlapping(Process, ActualAddress, SizeInBytes) != NULL)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            GpuVaFreeRange(Range);
            return STATUS_CONFLICTING_ADDRESSES;
        }
    }
    else
    {
        ActualAddress = GpuVaFindFreeRegion(Process,
                                            FirstDriverAddress,
                                            AddressSpaceEnd,
                                            SizeInBytes,
                                            EffectiveAlignment);
        if (ActualAddress == 0)
        {
            ExReleaseFastMutex(&Process->GpuVaLock);
            GpuVaFreeRange(Range);
            return STATUS_NO_MEMORY;
        }
    }

    Range->GpuVirtualAddress = ActualAddress;
    Range->SizeInBytes = SizeInBytes;
    Range->State = GpuVaStateReserved;
    Range->ReservationBase = ActualAddress;
    Range->ReservationSize = SizeInBytes;
    Range->DriverReserved = TRUE;
    Range->AllowUserModeMapping = AllowUserModeMapping;

    GpuVaInsertRange(Process, Range);
    Process->GpuVaTotalReserved += SizeInBytes;
    ExReleaseFastMutex(&Process->GpuVaLock);

    DxgkGpuVaRecordEvent('r', ActualAddress, SizeInBytes, 0);
    *OutAddress = ActualAddress;
    return STATUS_SUCCESS;
}

/*
 * Allocate the per-process root page table before a virtual context is
 * handed to the miniport.  The context itself is required before
 * DxgkDdiSetRootPageTable can associate that allocation with the KMD object,
 * so allocation and association are deliberately separate transactions.
 */
NTSTATUS
DxgkGpuVaPreparePageTable(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ HANDLE MiniportDeviceHandle)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL || Process == NULL || Process->Adapter != Adapter ||
        MiniportDeviceHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Process->hMiniportProcess == NULL ||
        Adapter->MiniportContext == NULL ||
        !DxgkCapsCoreInterfaceVersionAtLeast(
            Adapter->MiniportContext->InitData.s.Version,
            DXGK_CAPS_CORE_LEVEL_WDDM_2_0) ||
        DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer) == NULL ||
        DXGK_CB_FULL(Adapter, DxgkDdiGetRootPageTableSize) == NULL ||
        DXGK_CB_FULL(Adapter, DxgkDdiSetRootPageTable) == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    ExAcquireFastMutex(&Process->GpuVaLock);
    Status = GpuVaEnsureRootPageTable(Process);
    ExReleaseFastMutex(&Process->GpuVaLock);
    if (NT_SUCCESS(Status))
        Status = GpuVaBeginFlush(Process);
    if (NT_SUCCESS(Status))
    {
        Status = DxgkGpuVaPlacePendingPageTables(Adapter,
                                                 Process,
                                                 MiniportDeviceHandle);
        KeReleaseMutex(&Process->PageTableFlushMutex, FALSE);
        DxgkEndKmdTransaction(Adapter);
    }
    if (NT_SUCCESS(Status) && !DxgkGpuVaPageTableReady(Adapter, Process))
        Status = STATUS_INTERNAL_ERROR;
    return Status;
}


/* EOF */
