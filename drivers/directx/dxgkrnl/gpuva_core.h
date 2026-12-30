/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPU virtual address algebra, page-table geometry and PTE format
 *
 * The arithmetic a GPU MMU depends on, with no dxgkrnl or miniport types so it
 * can be exercised on its own.  Every operation here is total: a request that
 * cannot be represented is refused rather than wrapping, because a silently
 * wrapped GPU address is a write into somebody else's memory.
 */

#ifndef _DXGK_GPUVA_CORE_H_
#define _DXGK_GPUVA_CORE_H_

#include <ntddk.h>

#define DXGK_GPUVA_CORE_MAX_LEVELS      6
#define DXGK_GPUVA_CORE_PAGE_SHIFT      12
#define DXGK_GPUVA_CORE_PAGE_SIZE       (1ULL << DXGK_GPUVA_CORE_PAGE_SHIFT)

/* One miniport-declared page-table level, innermost (level 0) first. */
typedef struct _DXGK_GPUVA_LEVEL_DESC
{
    ULONG IndexBitCount;        /* VA bits this level consumes */
    ULONG TableSizeInBytes;     /* bytes of one table at this level */
} DXGK_GPUVA_LEVEL_DESC, *PDXGK_GPUVA_LEVEL_DESC;

typedef struct _DXGK_GPUVA_GEOMETRY
{
    DXGK_GPUVA_LEVEL_DESC Levels[DXGK_GPUVA_CORE_MAX_LEVELS];
    ULONG LevelCount;
    ULONG VirtualAddressBitCount;
} DXGK_GPUVA_GEOMETRY, *PDXGK_GPUVA_GEOMETRY;

/* Mirrors D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE's meaningful bits without
 * pulling the D3D headers into the core. */
#define DXGK_GPUVA_PROT_WRITE           0x00000001UL
#define DXGK_GPUVA_PROT_EXECUTE         0x00000002UL
#define DXGK_GPUVA_PROT_ZERO            0x00000004UL
#define DXGK_GPUVA_PROT_NO_ACCESS       0x00000008UL
#define DXGK_GPUVA_PROT_SYSTEM_USE_ONLY 0x00000010UL
#define DXGK_GPUVA_PROT_VALID_MASK      0x0000001FUL

/* A page-table entry in the software format dxgkrnl publishes to the miniport. */
typedef struct _DXGK_GPUVA_PTE
{
    ULONGLONG PageAddress;      /* 4K-aligned physical/segment address */
    ULONG     Protection;       /* DXGK_GPUVA_PROT_* */
    BOOLEAN   Valid;
    BOOLEAN   LargePage;
} DXGK_GPUVA_PTE, *PDXGK_GPUVA_PTE;

/* --- address algebra ------------------------------------------------- */

BOOLEAN DxgkGpuVaCoreAlignUp(_In_ ULONGLONG Value, _In_ ULONGLONG Alignment, _Out_ PULONGLONG Result);
BOOLEAN DxgkGpuVaCoreRangeEnd(_In_ ULONGLONG Address, _In_ ULONGLONG Size, _Out_ PULONGLONG EndAddress);
BOOLEAN DxgkGpuVaCoreRangesOverlap(_In_ ULONGLONG StartA, _In_ ULONGLONG SizeA, _In_ ULONGLONG StartB, _In_ ULONGLONG SizeB);
BOOLEAN DxgkGpuVaCoreRangeContains(_In_ ULONGLONG OuterStart, _In_ ULONGLONG OuterSize, _In_ ULONGLONG InnerStart, _In_ ULONGLONG InnerSize);
BOOLEAN DxgkGpuVaCoreIsPageAligned(_In_ ULONGLONG Value);

/* A driver's address window that ends above this is large enough to share */
#define DXGK_GPUVA_CORE_DRIVER_WINDOW_LIMIT (4ULL * 1024ULL * 1024ULL * 1024ULL)

ULONGLONG DxgkGpuVaCoreDriverWindow(_In_ ULONGLONG DriverWindow, _In_ ULONGLONG MaxAddress, _In_ ULONGLONG SpaceEnd);

BOOLEAN DxgkGpuVaCoreUnboundedFloor(_In_ ULONGLONG MinAddress, _In_ ULONGLONG MaxAddress, _In_ ULONGLONG SpaceStart,
                                    _In_ ULONGLONG SpaceEnd, _In_ ULONGLONG DriverWindow, _Out_ PULONGLONG Floor);

FORCEINLINE
PVOID
DxgkGpuVaCoreOrphanOwner(
    _In_ PVOID Allocation,
    _In_ BOOLEAN ContextAllocation,
    _In_opt_ PVOID Device,
    _In_ PVOID Process)
{
    ASSERT(Allocation != NULL);
    ASSERT(Process != NULL);

    if (ContextAllocation)
        return Allocation;
    return Device != NULL ? Device : Process;
}

#define DXGK_GPUVA_ORPHAN_GRACE (10ULL * 1000 * 1000)

FORCEINLINE
BOOLEAN
DxgkGpuVaCoreOrphanReleasable(
    _In_ BOOLEAN MapAllocated,
    _In_ BOOLEAN Mapped,
    _In_ BOOLEAN SystemUseOnly,
    _In_opt_ PVOID OrphanOwner,
    _In_opt_ PVOID SweepOwner,
    _In_ ULONGLONG OrphanAge)
{
    if (!MapAllocated || Mapped || SystemUseOnly || OrphanOwner == NULL)
        return FALSE;
    return OrphanOwner == SweepOwner || OrphanAge >= DXGK_GPUVA_ORPHAN_GRACE;
}
BOOLEAN DxgkGpuVaCorePageCount(_In_ ULONGLONG Address, _In_ ULONGLONG Size, _Out_ PULONGLONG PageCount);

BOOLEAN DxgkGpuVaCoreAllocationMapChunk(
    _In_ ULONGLONG AllocationSize,
    _In_ ULONGLONG AllocationOffset,
    _In_ ULONGLONG MappingSize,
    _In_ ULONGLONG MappingOffset,
    _Out_ PULONGLONG SourceOffset,
    _Out_ PULONGLONG ChunkSize);

typedef struct _DXGK_GPUVA_CORE_SPAN
{
    ULONGLONG Start;
    ULONGLONG End;
} DXGK_GPUVA_CORE_SPAN;

BOOLEAN
DxgkGpuVaCoreRangeIsUpdateSpan(
    _In_ BOOLEAN Mapped,
    _In_ BOOLEAN Reserved);

BOOLEAN
DxgkGpuVaCoreNextMapPiece(
    _In_reads_bytes_(SpanCount * SpanStride) const VOID *Spans,
    _In_ ULONG SpanCount,
    _In_ ULONG SpanStride,
    _In_ ULONGLONG Cursor,
    _In_ ULONGLONG Limit,
    _Inout_ PULONG SpanIndex,
    _Out_ PULONGLONG PieceEnd,
    _Out_ PULONG CoveringSpan);

#define DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL   0
#define DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL   1
#define DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL  2

typedef enum _DXGK_GPUVA_64KB_ENTRIES
{
    DxgkGpuVa64KBEntriesNone = 0,
    DxgkGpuVa64KBEntriesZeroPte,
    DxgkGpuVa64KBEntriesTableHalf
} DXGK_GPUVA_64KB_ENTRIES;

DXGK_GPUVA_64KB_ENTRIES
DxgkGpuVaCore64KBEntries(
    _In_ BOOLEAN DualPteSupported,
    _In_ ULONG PageTableLevel,
    _In_ BOOLEAN Repeat);

BOOLEAN
DxgkGpuVaCoreNextWriteRun(
    _In_reads_(Count * 2) const ULONGLONG *Entries,
    _In_reads_opt_(Count * 2) const ULONGLONG *Entries64KB,
    _In_ ULONG Count,
    _In_ BOOLEAN ZeroFilled,
    _Inout_ PULONG Cursor,
    _Out_ PULONG RunLength);

ULONG
DxgkGpuVaCoreTableUpdateMode(
    _In_ ULONG AdapterUpdateMode,
    _In_ BOOLEAN HasPagingVa,
    _In_ BOOLEAN PagingProcessInit);

BOOLEAN
DxgkGpuVaCoreTableNeedsCpuMapping(
    _In_ ULONG AdapterUpdateMode,
    _In_ BOOLEAN PagingProcessTable);

BOOLEAN
DxgkGpuVaCoreUsesPagingProcessVa(
    _In_ ULONG AdapterUpdateMode);

BOOLEAN
DxgkGpuVaCorePagingBufferReachable(
    _In_ ULONG AdapterUpdateMode,
    _In_ BOOLEAN PagingProcessInit,
    _In_ BOOLEAN BufferHasPagingVa);

VOID
DxgkGpuVaCoreProcessKind(
    _In_ BOOLEAN PagingProcess,
    _In_ BOOLEAN SystemEprocess,
    _Out_ PBOOLEAN SystemProcess,
    _Out_ PBOOLEAN GdiProcess);

typedef enum _DXGK_GPUVA_TABLE_SNAPSHOT
{
    DxgkGpuVaTableSnapshotNone = 0,
    DxgkGpuVaTableSnapshotWhole,
    DxgkGpuVaTableSnapshotSpan,
    DxgkGpuVaTableSnapshotDirty,
    DxgkGpuVaTableSnapshotAwaitPlacement
} DXGK_GPUVA_TABLE_SNAPSHOT;

DXGK_GPUVA_TABLE_SNAPSHOT
DxgkGpuVaCoreTableSnapshot(
    _In_ BOOLEAN PlacementPending,
    _In_ BOOLEAN InitialUpdatePending,
    _In_ BOOLEAN ResendSpan,
    _In_ BOOLEAN Dirty);

/* --- page-table geometry --------------------------------------------- */

BOOLEAN DxgkGpuVaCoreResizableRootIndexBits(_In_ ULONG LevelCount, _In_ ULONG VirtualAddressBitCount, _In_ ULONG LeafIndexBitCount, _In_ ULONG DeclaredRootIndexBitCount, _Out_ PULONG FullRootIndexBitCount);
NTSTATUS DxgkGpuVaCoreValidateGeometry(_In_ const DXGK_GPUVA_GEOMETRY *Geometry);
BOOLEAN DxgkGpuVaCoreLevelShift(_In_ const DXGK_GPUVA_GEOMETRY *Geometry, _In_ ULONG Level, _Out_ PULONG Shift);
BOOLEAN DxgkGpuVaCoreEntriesPerTable(_In_ const DXGK_GPUVA_GEOMETRY *Geometry, _In_ ULONG Level, _Out_ PULONGLONG Entries);
BOOLEAN DxgkGpuVaCorePteIndex(_In_ const DXGK_GPUVA_GEOMETRY *Geometry, _In_ ULONGLONG Va, _In_ ULONG Level, _Out_ PULONG Index);
BOOLEAN DxgkGpuVaCoreCoveragePerEntry(_In_ const DXGK_GPUVA_GEOMETRY *Geometry, _In_ ULONG Level, _Out_ PULONGLONG Coverage);
BOOLEAN DxgkGpuVaCoreAddressIsRepresentable(_In_ const DXGK_GPUVA_GEOMETRY *Geometry, _In_ ULONGLONG Va);
BOOLEAN DxgkGpuVaCoreTableCountForRange(_In_ const DXGK_GPUVA_GEOMETRY *Geometry, _In_ ULONG Level, _In_ ULONGLONG Address, _In_ ULONGLONG Size, _Out_ PULONGLONG TableCount);

/* --- page-table entries ---------------------------------------------- */

/* PTE-level protection encoding.  Distinct from the map/unmap request
 * validation in gpuva.c, which polices the D3D bitfield a caller supplies. */
BOOLEAN DxgkGpuVaCoreProtectionValid(_In_ ULONG Protection);
NTSTATUS DxgkGpuVaCoreEncodePte(_In_ ULONGLONG PageAddress, _In_ ULONG Protection, _In_ BOOLEAN LargePage, _Out_ PDXGK_GPUVA_PTE Pte);
VOID DxgkGpuVaCoreEncodeInvalidPte(_Out_ PDXGK_GPUVA_PTE Pte);
BOOLEAN DxgkGpuVaCorePteGrantsWrite(_In_ const DXGK_GPUVA_PTE *Pte);
BOOLEAN DxgkGpuVaCorePteGrantsRead(_In_ const DXGK_GPUVA_PTE *Pte);
BOOLEAN DxgkGpuVaCorePteEqual(_In_ const DXGK_GPUVA_PTE *Left, _In_ const DXGK_GPUVA_PTE *Right);

#endif /* _DXGK_GPUVA_CORE_H_ */
