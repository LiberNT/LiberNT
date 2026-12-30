/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPU virtual address algebra, page-table geometry and PTE format
 */

#include "gpuva_core.h"

/* --- address algebra ------------------------------------------------- */

BOOLEAN
DxgkGpuVaCoreAlignUp(
    _In_ ULONGLONG Value,
    _In_ ULONGLONG Alignment,
    _Out_ PULONGLONG Result)
{
    *Result = 0;
    if (Alignment == 0 || (Alignment & (Alignment - 1)) != 0)
        return FALSE;
    /* Rounding up past the top of the address space must be refused, not
     * wrapped to a small address that then looks like a valid mapping. */
    if (Value > MAXULONGLONG - (Alignment - 1))
        return FALSE;
    *Result = (Value + Alignment - 1) & ~(Alignment - 1);
    return TRUE;
}

BOOLEAN
DxgkGpuVaCoreRangeEnd(
    _In_ ULONGLONG Address,
    _In_ ULONGLONG Size,
    _Out_ PULONGLONG EndAddress)
{
    *EndAddress = 0;
    if (Size == 0 || Address > MAXULONGLONG - Size)
        return FALSE;
    *EndAddress = Address + Size;
    return TRUE;
}

BOOLEAN
DxgkGpuVaCoreRangesOverlap(
    _In_ ULONGLONG StartA,
    _In_ ULONGLONG SizeA,
    _In_ ULONGLONG StartB,
    _In_ ULONGLONG SizeB)
{
    ULONGLONG EndA;
    ULONGLONG EndB;

    /* An unrepresentable range cannot be reasoned about; treat it as not
     * overlapping so the caller's validation refuses it on its own terms. */
    if (!DxgkGpuVaCoreRangeEnd(StartA, SizeA, &EndA))
        return FALSE;
    if (!DxgkGpuVaCoreRangeEnd(StartB, SizeB, &EndB))
        return FALSE;
    return (StartA < EndB) && (StartB < EndA);
}

BOOLEAN
DxgkGpuVaCoreRangeContains(
    _In_ ULONGLONG OuterStart,
    _In_ ULONGLONG OuterSize,
    _In_ ULONGLONG InnerStart,
    _In_ ULONGLONG InnerSize)
{
    ULONGLONG OuterEnd;
    ULONGLONG InnerEnd;

    if (!DxgkGpuVaCoreRangeEnd(OuterStart, OuterSize, &OuterEnd))
        return FALSE;
    if (!DxgkGpuVaCoreRangeEnd(InnerStart, InnerSize, &InnerEnd))
        return FALSE;
    return (InnerStart >= OuterStart) && (InnerEnd <= OuterEnd);
}

BOOLEAN
DxgkGpuVaCoreIsPageAligned(
    _In_ ULONGLONG Value)
{
    return (Value & (DXGK_GPUVA_CORE_PAGE_SIZE - 1)) == 0;
}

/* The end of the low addresses the driver needs for its context allocations, after one that must end by MaxAddress. */
ULONGLONG
DxgkGpuVaCoreDriverWindow(
    _In_ ULONGLONG DriverWindow,
    _In_ ULONGLONG MaxAddress,
    _In_ ULONGLONG SpaceEnd)
{
    if (MaxAddress >= SpaceEnd || MaxAddress > DXGK_GPUVA_CORE_DRIVER_WINDOW_LIMIT)
        return DriverWindow;
    return max(DriverWindow, MaxAddress);
}

/* A user placement whose window is the whole address space starts above the addresses the driver needs. */
BOOLEAN
DxgkGpuVaCoreUnboundedFloor(
    _In_ ULONGLONG MinAddress,
    _In_ ULONGLONG MaxAddress,
    _In_ ULONGLONG SpaceStart,
    _In_ ULONGLONG SpaceEnd,
    _In_ ULONGLONG DriverWindow,
    _Out_ PULONGLONG Floor)
{
    *Floor = MinAddress;
    if (MinAddress > SpaceStart || MaxAddress < SpaceEnd || DriverWindow <= SpaceStart || DriverWindow >= SpaceEnd)
        return FALSE;
    *Floor = DriverWindow;
    return TRUE;
}

BOOLEAN
DxgkGpuVaCorePageCount(
    _In_ ULONGLONG Address,
    _In_ ULONGLONG Size,
    _Out_ PULONGLONG PageCount)
{
    ULONGLONG End;
    ULONGLONG FirstPage;
    ULONGLONG LastPage;

    *PageCount = 0;
    if (!DxgkGpuVaCoreRangeEnd(Address, Size, &End))
        return FALSE;
    /* Count the pages the range touches, not the pages its length spans: an
     * unaligned range crosses one more page than its size implies. */
    FirstPage = Address >> DXGK_GPUVA_CORE_PAGE_SHIFT;
    LastPage = (End - 1) >> DXGK_GPUVA_CORE_PAGE_SHIFT;
    *PageCount = LastPage - FirstPage + 1;
    return TRUE;
}

BOOLEAN
DxgkGpuVaCoreAllocationMapChunk(
    _In_ ULONGLONG AllocationSize,
    _In_ ULONGLONG AllocationOffset,
    _In_ ULONGLONG MappingSize,
    _In_ ULONGLONG MappingOffset,
    _Out_ PULONGLONG SourceOffset,
    _Out_ PULONGLONG ChunkSize)
{
    ULONGLONG RepeatSize;
    ULONGLONG RepeatOffset;

    *SourceOffset = *ChunkSize = 0;
    if (AllocationOffset >= AllocationSize || MappingOffset >= MappingSize ||
        !DxgkGpuVaCoreIsPageAligned(AllocationSize | AllocationOffset |
                                   MappingSize | MappingOffset))
        return FALSE;

    /* WDDM 2 permits a virtual mapping larger than the allocation. Repeat
     * [AllocationOffset, AllocationSize), including a partial final repeat.
     * This describes aliases of existing backing, never additional pages. */
    RepeatSize = AllocationSize - AllocationOffset;
    RepeatOffset = MappingOffset % RepeatSize;
    *SourceOffset = AllocationOffset + RepeatOffset;
    *ChunkSize = min(RepeatSize - RepeatOffset, MappingSize - MappingOffset);
    return TRUE;
}

/* A range mapped without an allocation, such as a monitored-fence page, still gets its own page-table update. */
BOOLEAN
DxgkGpuVaCoreRangeIsUpdateSpan(
    _In_ BOOLEAN Mapped,
    _In_ BOOLEAN Reserved)
{
    return Mapped || Reserved;
}

BOOLEAN
DxgkGpuVaCoreNextMapPiece(
    _In_reads_bytes_(SpanCount * SpanStride) const VOID *Spans,
    _In_ ULONG SpanCount,
    _In_ ULONG SpanStride,
    _In_ ULONGLONG Cursor,
    _In_ ULONGLONG Limit,
    _Inout_ PULONG SpanIndex,
    _Out_ PULONGLONG PieceEnd,
    _Out_ PULONG CoveringSpan)
{
    const DXGK_GPUVA_CORE_SPAN *Span;

    *PieceEnd = Cursor;
    *CoveringSpan = MAXULONG;
    if (Cursor >= Limit || (SpanCount != 0 && Spans == NULL) ||
        SpanStride < sizeof(*Span) || *SpanIndex > SpanCount)
    {
        return FALSE;
    }

    while (*SpanIndex < SpanCount)
    {
        Span = (const DXGK_GPUVA_CORE_SPAN *)
                   ((const UCHAR *)Spans + (SIZE_T)*SpanIndex * SpanStride);
        if (Span->End > Cursor)
            break;
        (*SpanIndex)++;
    }

    if (*SpanIndex >= SpanCount)
    {
        *PieceEnd = Limit;
        return TRUE;
    }

    if (Span->Start <= Cursor)
    {
        *CoveringSpan = *SpanIndex;
        *PieceEnd = min(Span->End, Limit);
    }
    else
    {
        *PieceEnd = min(Span->Start, Limit);
    }

    return *PieceEnd > Cursor;
}

/* --- page-table geometry --------------------------------------------- */

/*
 * DxgkGpuVaCoreResizableRootIndexBits
 *
 * WDDM 2.0 allows a 2-level MMU to declare a resizable root page table
 * whose initial PageTableIndexBitCount (and initial size) is smaller than
 * full VA coverage, including 0.  Resolve the full root index width needed
 * to cover the declared VA width above the 4 KB page offset and leaf level.
 */
BOOLEAN
DxgkGpuVaCoreResizableRootIndexBits(
    _In_ ULONG LevelCount,
    _In_ ULONG VirtualAddressBitCount,
    _In_ ULONG LeafIndexBitCount,
    _In_ ULONG DeclaredRootIndexBitCount,
    _Out_ PULONG FullRootIndexBitCount)
{
    ULONG Remaining;

    ASSERT(FullRootIndexBitCount != NULL);
    *FullRootIndexBitCount = 0;

    if (LevelCount != 2 || LeafIndexBitCount == 0 || LeafIndexBitCount >= 32)
        return FALSE;
    if (VirtualAddressBitCount <= DXGK_GPUVA_CORE_PAGE_SHIFT + LeafIndexBitCount)
        return FALSE;

    Remaining = VirtualAddressBitCount - (DXGK_GPUVA_CORE_PAGE_SHIFT + LeafIndexBitCount);
    if (Remaining == 0 || Remaining >= 32 || DeclaredRootIndexBitCount > Remaining)
        return FALSE;

    *FullRootIndexBitCount = Remaining;
    return TRUE;
}

NTSTATUS
DxgkGpuVaCoreValidateGeometry(
    _In_ const DXGK_GPUVA_GEOMETRY *Geometry)
{
    ULONG TotalBits = DXGK_GPUVA_CORE_PAGE_SHIFT;
    ULONG Level;

    if (Geometry->LevelCount == 0 || Geometry->LevelCount > DXGK_GPUVA_CORE_MAX_LEVELS)
        return STATUS_INVALID_PARAMETER;
    for (Level = 0; Level < Geometry->LevelCount; ++Level)
    {
        const DXGK_GPUVA_LEVEL_DESC *Desc = &Geometry->Levels[Level];

        if (Desc->IndexBitCount == 0 || Desc->IndexBitCount >= 64)
            return STATUS_INVALID_PARAMETER;
        if (Desc->TableSizeInBytes == 0)
            return STATUS_INVALID_PARAMETER;
        /* One table must hold the entries its index width implies; a table
         * smaller than that indexes off the end of its own allocation. */
        if ((ULONGLONG)Desc->TableSizeInBytes < (1ULL << Desc->IndexBitCount))
            return STATUS_INVALID_PARAMETER;
        if (TotalBits > 64 - Desc->IndexBitCount)
            return STATUS_INVALID_PARAMETER;
        TotalBits += Desc->IndexBitCount;
    }
    if (Geometry->VirtualAddressBitCount != 0 && Geometry->VirtualAddressBitCount != TotalBits)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

BOOLEAN
DxgkGpuVaCoreLevelShift(
    _In_ const DXGK_GPUVA_GEOMETRY *Geometry,
    _In_ ULONG Level,
    _Out_ PULONG Shift)
{
    ULONG Result = DXGK_GPUVA_CORE_PAGE_SHIFT;
    ULONG Index;

    *Shift = 0;
    if (Level >= Geometry->LevelCount)
        return FALSE;
    for (Index = 0; Index < Level; ++Index)
        Result += Geometry->Levels[Index].IndexBitCount;
    if (Result >= 64)
        return FALSE;
    *Shift = Result;
    return TRUE;
}

BOOLEAN
DxgkGpuVaCoreEntriesPerTable(
    _In_ const DXGK_GPUVA_GEOMETRY *Geometry,
    _In_ ULONG Level,
    _Out_ PULONGLONG Entries)
{
    *Entries = 0;
    if (Level >= Geometry->LevelCount)
        return FALSE;
    *Entries = 1ULL << Geometry->Levels[Level].IndexBitCount;
    return TRUE;
}

BOOLEAN
DxgkGpuVaCorePteIndex(
    _In_ const DXGK_GPUVA_GEOMETRY *Geometry,
    _In_ ULONGLONG Va,
    _In_ ULONG Level,
    _Out_ PULONG Index)
{
    ULONGLONG Entries;
    ULONG Shift;

    *Index = 0;
    if (!DxgkGpuVaCoreLevelShift(Geometry, Level, &Shift))
        return FALSE;
    if (!DxgkGpuVaCoreEntriesPerTable(Geometry, Level, &Entries))
        return FALSE;
    *Index = (ULONG)((Va >> Shift) & (Entries - 1ULL));
    return TRUE;
}

BOOLEAN
DxgkGpuVaCoreCoveragePerEntry(
    _In_ const DXGK_GPUVA_GEOMETRY *Geometry,
    _In_ ULONG Level,
    _Out_ PULONGLONG Coverage)
{
    ULONG Shift;

    *Coverage = 0;
    if (!DxgkGpuVaCoreLevelShift(Geometry, Level, &Shift))
        return FALSE;
    *Coverage = 1ULL << Shift;
    return TRUE;
}

BOOLEAN
DxgkGpuVaCoreAddressIsRepresentable(
    _In_ const DXGK_GPUVA_GEOMETRY *Geometry,
    _In_ ULONGLONG Va)
{
    ULONG TotalBits = DXGK_GPUVA_CORE_PAGE_SHIFT;
    ULONG Level;

    for (Level = 0; Level < Geometry->LevelCount; ++Level)
        TotalBits += Geometry->Levels[Level].IndexBitCount;
    if (TotalBits >= 64)
        return TRUE;
    return Va < (1ULL << TotalBits);
}

BOOLEAN
DxgkGpuVaCoreTableCountForRange(
    _In_ const DXGK_GPUVA_GEOMETRY *Geometry,
    _In_ ULONG Level,
    _In_ ULONGLONG Address,
    _In_ ULONGLONG Size,
    _Out_ PULONGLONG TableCount)
{
    ULONGLONG Coverage;
    ULONGLONG End;
    ULONGLONG First;
    ULONGLONG Last;

    *TableCount = 0;
    if (!DxgkGpuVaCoreCoveragePerEntry(Geometry, Level, &Coverage))
        return FALSE;
    if (!DxgkGpuVaCoreRangeEnd(Address, Size, &End))
        return FALSE;
    First = Address / Coverage;
    Last = (End - 1) / Coverage;
    *TableCount = Last - First + 1;
    return TRUE;
}

/* --- page-table entries ---------------------------------------------- */

BOOLEAN
DxgkGpuVaCoreProtectionValid(
    _In_ ULONG Protection)
{
    if ((Protection & ~DXGK_GPUVA_PROT_VALID_MASK) != 0)
        return FALSE;
    /* No-access is exclusive: a range cannot simultaneously deny access and
     * grant a right, or the two readers of the flag disagree. */
    if ((Protection & DXGK_GPUVA_PROT_NO_ACCESS) != 0 &&
        (Protection & ~(DXGK_GPUVA_PROT_NO_ACCESS | DXGK_GPUVA_PROT_SYSTEM_USE_ONLY)) != 0)
        return FALSE;
    return TRUE;
}

NTSTATUS
DxgkGpuVaCoreEncodePte(
    _In_ ULONGLONG PageAddress,
    _In_ ULONG Protection,
    _In_ BOOLEAN LargePage,
    _Out_ PDXGK_GPUVA_PTE Pte)
{
    RtlZeroMemory(Pte, sizeof(*Pte));
    if (!DxgkGpuVaCoreProtectionValid(Protection))
        return STATUS_INVALID_PARAMETER;
    if (!DxgkGpuVaCoreIsPageAligned(PageAddress))
        return STATUS_INVALID_PARAMETER;
    Pte->PageAddress = PageAddress;
    Pte->Protection = Protection;
    Pte->LargePage = LargePage;
    /* A no-access entry is a hole that must fault, so it is never valid. */
    Pte->Valid = ((Protection & DXGK_GPUVA_PROT_NO_ACCESS) == 0);
    return STATUS_SUCCESS;
}

VOID
DxgkGpuVaCoreEncodeInvalidPte(
    _Out_ PDXGK_GPUVA_PTE Pte)
{
    RtlZeroMemory(Pte, sizeof(*Pte));
    Pte->Protection = DXGK_GPUVA_PROT_NO_ACCESS;
}

BOOLEAN
DxgkGpuVaCorePteGrantsWrite(
    _In_ const DXGK_GPUVA_PTE *Pte)
{
    return Pte->Valid && (Pte->Protection & DXGK_GPUVA_PROT_WRITE) != 0;
}

BOOLEAN
DxgkGpuVaCorePteGrantsRead(
    _In_ const DXGK_GPUVA_PTE *Pte)
{
    return Pte->Valid && (Pte->Protection & DXGK_GPUVA_PROT_NO_ACCESS) == 0;
}

BOOLEAN
DxgkGpuVaCorePteEqual(
    _In_ const DXGK_GPUVA_PTE *Left,
    _In_ const DXGK_GPUVA_PTE *Right)
{
    return Left->PageAddress == Right->PageAddress &&
           Left->Protection == Right->Protection &&
           Left->Valid == Right->Valid &&
           Left->LargePage == Right->LargePage;
}

DXGK_GPUVA_64KB_ENTRIES
DxgkGpuVaCore64KBEntries(
    _In_ BOOLEAN DualPteSupported,
    _In_ ULONG PageTableLevel,
    _In_ BOOLEAN Repeat)
{
    if (!DualPteSupported)
        return DxgkGpuVa64KBEntriesNone;
    /* Windows VidMm: entry-less updates repeat a zero PTE in both arrays, level-1 updates pass the 64 KB half. */
    if (Repeat)
        return DxgkGpuVa64KBEntriesZeroPte;
    return PageTableLevel == 1 ? DxgkGpuVa64KBEntriesTableHalf : DxgkGpuVa64KBEntriesNone;
}

static BOOLEAN
GpuVaCoreEntryIsZero(
    _In_ const ULONGLONG *Entries,
    _In_opt_ const ULONGLONG *Entries64KB,
    _In_ ULONG Index)
{
    if (Entries[Index * 2] != 0 || Entries[Index * 2 + 1] != 0)
        return FALSE;
    return Entries64KB == NULL || (Entries64KB[Index * 2] == 0 && Entries64KB[Index * 2 + 1] == 0);
}

/* A table that was just zero-filled is written once per entry: only its non-zero runs follow the fill. */
BOOLEAN
DxgkGpuVaCoreNextWriteRun(
    _In_reads_(Count * 2) const ULONGLONG *Entries,
    _In_reads_opt_(Count * 2) const ULONGLONG *Entries64KB,
    _In_ ULONG Count,
    _In_ BOOLEAN ZeroFilled,
    _Inout_ PULONG Cursor,
    _Out_ PULONG RunLength)
{
    ULONG Start = *Cursor;
    ULONG End;

    *RunLength = 0;
    if (Entries == NULL || Start >= Count)
        return FALSE;
    if (!ZeroFilled)
    {
        *RunLength = Count - Start;
        return TRUE;
    }
    while (Start < Count && GpuVaCoreEntryIsZero(Entries, Entries64KB, Start))
        Start++;
    if (Start >= Count)
    {
        *Cursor = Count;
        return FALSE;
    }
    End = Start + 1;
    while (End < Count && !GpuVaCoreEntryIsZero(Entries, Entries64KB, End))
        End++;
    *Cursor = Start;
    *RunLength = End - Start;
    return TRUE;
}

ULONG
DxgkGpuVaCoreTableUpdateMode(
    _In_ ULONG AdapterUpdateMode,
    _In_ BOOLEAN HasPagingVa,
    _In_ BOOLEAN PagingProcessInit)
{
    if (PagingProcessInit)
        return DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL;
    if (AdapterUpdateMode == DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL)
        return DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL;
    if (HasPagingVa)
        return DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL;
    return DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL;
}

BOOLEAN
DxgkGpuVaCoreTableNeedsCpuMapping(
    _In_ ULONG AdapterUpdateMode,
    _In_ BOOLEAN PagingProcessTable)
{
    return AdapterUpdateMode != DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL || PagingProcessTable;
}

BOOLEAN
DxgkGpuVaCoreUsesPagingProcessVa(
    _In_ ULONG AdapterUpdateMode)
{
    return AdapterUpdateMode == DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL ||
           AdapterUpdateMode == DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL;
}

/* A GPU_PHYSICAL adapter runs paging buffers by their address in the paging process; only that process's own initialization is completed with the CPU */
BOOLEAN
DxgkGpuVaCorePagingBufferReachable(
    _In_ ULONG AdapterUpdateMode,
    _In_ BOOLEAN PagingProcessInit,
    _In_ BOOLEAN BufferHasPagingVa)
{
    return AdapterUpdateMode != DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL || PagingProcessInit || BufferHasPagingVa;
}

/* An update described before placement lands where the table will not be. */
DXGK_GPUVA_TABLE_SNAPSHOT
DxgkGpuVaCoreTableSnapshot(
    _In_ BOOLEAN PlacementPending,
    _In_ BOOLEAN InitialUpdatePending,
    _In_ BOOLEAN ResendSpan,
    _In_ BOOLEAN Dirty)
{
    if (PlacementPending)
        return DxgkGpuVaTableSnapshotAwaitPlacement;
    if (InitialUpdatePending)
        return DxgkGpuVaTableSnapshotWhole;
    if (ResendSpan)
        return DxgkGpuVaTableSnapshotSpan;
    if (Dirty)
        return DxgkGpuVaTableSnapshotDirty;
    return DxgkGpuVaTableSnapshotNone;
}

VOID
DxgkGpuVaCoreProcessKind(
    _In_ BOOLEAN PagingProcess,
    _In_ BOOLEAN SystemEprocess,
    _Out_ PBOOLEAN SystemProcess,
    _Out_ PBOOLEAN GdiProcess)
{
    ASSERT(!PagingProcess || SystemEprocess);
    *SystemProcess = PagingProcess;
    *GdiProcess = !PagingProcess && SystemEprocess;
}

/* EOF */
