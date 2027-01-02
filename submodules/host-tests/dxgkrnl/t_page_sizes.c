/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPU mappings use the page sizes that Windows 11 uses, and no page changes while they are rewritten
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

#define LEVELS 4
#define INDEX_BITS 9
#define ENTRIES 512
#define TABLES 64
#define SMALL 0x1000ULL
#define UNIT 0x10000ULL
#define LARGE 0x200000ULL
#define WINDOW_PAGES (8 * ENTRIES)
#define PLACED_BASE 0x4000000ULL
#define ALLOCATIONS 4
#define SEGMENT_64K 1
#define SEGMENT_PLAIN 2
#define SINGLE_STREAM 0x1104CF7DF5F64050ULL
#define PLAIN_STREAM 0x9AC9C9A234B48F50ULL

typedef enum _PAGE_KIND
{
    PageFault,
    PageZero,
    PageMapped
} PAGE_KIND;

typedef struct _PAGE
{
    PAGE_KIND Kind;
    ULONG Segment;
    ULONGLONG Address;
    ULONGLONG Size;
    ULONGLONG Protection;
} PAGE;

typedef struct _MAPPING
{
    PAGE_KIND Kind;
    ULONG Allocation;
    ULONGLONG Offset;
    ULONGLONG Protection;
} MAPPING;

typedef struct _GPU_TABLE
{
    BOOLEAN Filled;
    BOOLEAN Is64K;
    DXGK_PTE Entries[ENTRIES];
    DXGK_PTE Entries64KB[ENTRIES];
    ULONGLONG Protection[ENTRIES];
} GPU_TABLE;

static DECLSPEC_ALIGN(4096) UCHAR Tables[TABLES][PAGE_SIZE];
static ULONG TablesUsed, TablesPlaced, FailTables, FailBatches;
static GPU_TABLE Gpu[TABLES];
static DXGKRNL_SEGMENT Segments[2];
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process;
static DXGKRNL_DEVICE Device;
static DXGKVMM_ALLOCATION Allocations[ALLOCATIONS];
static MAPPING Now[WINDOW_PAGES], Before[WINDOW_PAGES];
static PAGE Old[WINDOW_PAGES];
static ULONGLONG Stream, DriverProtection;
static ULONG Updates64K, DualUpdates, LeafEntries;
static BOOLEAN Scratch;
static LONG Transactions, FlushOwners;
static PCSTR Name;

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
                                       MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(Bytes == PAGE_SIZE && TablesUsed < TABLES);
    if (FailTables != 0)
    {
        FailTables--;
        return NULL;
    }
    return Tables[TablesUsed++];
}

VOID NTAPI MmFreeContiguousMemorySpecifyCache(PVOID Address, SIZE_T Bytes, MEMORY_CACHING_TYPE CacheType) { }

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

NTSTATUS
DxgkVidMmPlaceLocalPageTable(PDXGKRNL_ADAPTER a, ULONG SegmentId, ULONG Size, ULONG Alignment, ULONGLONG OwnerCookie, BOOLEAN CpuAccess,
                             PULONGLONG OutSegmentOffset, PVOID *OutCpuVa, PDXGKVMM_HOST_APERTURE_RUN OutRun)
{
    ULONG Index = (ULONG)(((PUCHAR)((PDXGKRNL_GPUVA_PAGE_TABLE)(ULONG_PTR)OwnerCookie)->KernelVa - Tables[0]) / PAGE_SIZE);

    HOST_CHECK(SegmentId == SEGMENT_64K && Size == PAGE_SIZE && Index < TABLES);
    TablesPlaced++;
    *OutSegmentOffset = PLACED_BASE + Index * SMALL;
    *OutCpuVa = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmAcquireGpuVaBindingReferences(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, PDXGKVMM_ALLOCATION *Logical, PDXGKVMM_ALLOCATION *Backing)
{
    HOST_CHECK(a == &Adapter && p == &Process);
    *Logical = *Backing = &Allocations[(ULONG_PTR)Handle - 1];
    return STATUS_SUCCESS;
}

VOID DxgkVidMmUnmapPageTableHostAperture(PDXGKRNL_ADAPTER a, ULONG SegmentId, PDXGKVMM_HOST_APERTURE_RUN Run) { }
VOID DxgkVidMmUnmapPageTableSegment(PDXGKRNL_ADAPTER a, HANDLE MiniportDevice, ULONG SegmentId, ULONGLONG SegmentOffset, ULONG Size, ULONGLONG OwnerCookie, PMDL Mdl) { TablesPlaced--; }
VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION a) { }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return TRUE; }
BOOLEAN DxgkReferenceDevice(PDXGKRNL_DEVICE d) { return TRUE; }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }
BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a) { a->KmdTransactionDepth = ++Transactions; a->KmdTransactionOwnerThread = PsGetCurrentThread(); return TRUE; }
NTSTATUS DxgkPagingWaitForFence(PDXGKRNL_ADAPTER a, ULONG PagingFenceId, ULONG TimeoutMs) { return STATUS_SUCCESS; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { a->KmdTransactionDepth = --Transactions; }

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Process.PageTableFlushMutex && FlushOwners == 0);
    FlushOwners = 1;
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    FlushOwners = 0;
    return 0;
}

static ULONG
TableAt(ULONG Segment, ULONGLONG Address)
{
    ULONGLONG Offset = Segment == 0 ? Address - (ULONGLONG)(ULONG_PTR)Tables : Address - PLACED_BASE;

    HOST_CHECK_MSG(Offset % PAGE_SIZE == 0 && Offset / PAGE_SIZE < TABLES, "%s: an entry points at %#llx in segment %u", Name, Address, Segment);
    return (ULONG)(Offset / PAGE_SIZE) % TABLES;
}

static PAGE
PageOf(DXGK_PTE Entry, ULONGLONG Protection, ULONGLONG Va, ULONGLONG Size)
{
    PAGE Page = { Entry.Zero ? PageZero : PageMapped, 0, 0, Size };

    if (Page.Kind == PageMapped)
    {
        HOST_CHECK_MSG(((Entry.PageAddress << PAGE_SHIFT) & (Size - 1)) == 0, "%s: a page of %#llx bytes is at %#llx", Name, Size, Entry.PageAddress << PAGE_SHIFT);
        Page.Segment = (ULONG)Entry.Segment;
        Page.Address = (Entry.PageAddress << PAGE_SHIFT) + (Va & (Size - 1));
    }
    Page.Protection = Protection;
    return Page;
}

/* The GPU looks for a page in the 64 KB half first. */
static PAGE
Read(ULONGLONG Va)
{
    static const PAGE Fault;
    PDXGKRNL_GPUVA_PAGE_TABLE Root = (PDXGKRNL_GPUVA_PAGE_TABLE)Process.hRootPageTable;
    GPU_TABLE *Table;
    ULONG Level;

    if (Root == NULL)
        return Fault;
    Table = &Gpu[((PUCHAR)Root->KernelVa - Tables[0]) / PAGE_SIZE];
    for (Level = LEVELS - 1; Level > 0; Level--)
    {
        ULONG Index = (Va >> (PAGE_SHIFT + Level * INDEX_BITS)) % ENTRIES;
        DXGK_PTE Entry = Table->Entries[Index];

        if (!Table->Filled)
            return Fault;
        if (Level == 1)
        {
            DXGK_PTE Entry64KB = Table->Entries64KB[Index];

            HOST_CHECK(!Entry64KB.Valid || Entry64KB.LargePage || Entry64KB.PageTablePageSize == DXGK_PTE_PAGE_TABLE_PAGE_64KB);
            if (Entry64KB.Valid && Entry64KB.LargePage)
                return PageOf(Entry64KB, Table->Protection[Index], Va, LARGE);
            if (Entry64KB.Valid)
            {
                GPU_TABLE *Table64K = &Gpu[TableAt((ULONG)Entry64KB.Segment, Entry64KB.PageTableAddress << PAGE_SHIFT)];

                HOST_CHECK_MSG(Table64K->Filled && Table64K->Is64K, "%s: the 64 KB half points at another table", Name);
                if (Table64K->Entries[(Va >> 16) % 32].Valid)
                    return PageOf(Table64K->Entries[(Va >> 16) % 32], Table64K->Protection[(Va >> 16) % 32], Va, UNIT);
            }
            if (Entry.Valid && Entry.LargePage)
                return PageOf(Entry, Table->Protection[Index], Va, LARGE);
        }
        if (!Entry.Valid)
            return Fault;
        if (Entry.Zero)
            return PageOf(Entry, 0, Va, 1ULL << (PAGE_SHIFT + Level * INDEX_BITS));
        Table = &Gpu[TableAt((ULONG)Entry.Segment, Entry.PageTableAddress << PAGE_SHIFT)];
        HOST_CHECK_MSG(!Table->Is64K, "%s: a 4 KB entry points at a 64 KB table", Name);
    }
    if (!Table->Filled || !Table->Entries[(Va >> PAGE_SHIFT) % ENTRIES].Valid)
        return Fault;
    return PageOf(Table->Entries[(Va >> PAGE_SHIFT) % ENTRIES], Table->Protection[(Va >> PAGE_SHIFT) % ENTRIES], Va, SMALL);
}

static BOOLEAN
IsPage(PAGE Page, MAPPING Expected)
{
    const DXGKVMM_ALLOCATION *a = &Allocations[Expected.Allocation];

    if (Expected.Kind == PageMapped && !a->Resident)
        return Page.Kind == PageFault;
    if (Page.Kind != Expected.Kind)
        return FALSE;
    if (Page.Kind == PageZero)
        return Page.Protection == Expected.Protection;
    return Page.Kind != PageMapped || (Page.Segment == a->SegmentId && Page.Address == a->SegmentOffset + Expected.Offset && Page.Protection == Expected.Protection);
}

static VOID
Mix(ULONGLONG Value)
{
    Stream = (Stream ^ Value) * 0x100000001B3ULL;
}

static VOID
Update(const DXGKRNL_PAGING_OP *Op)
{
    GPU_TABLE *Table = &Gpu[((PUCHAR)Op->PageTableAddress.CpuVirtual - Tables[0]) / PAGE_SIZE];
    ULONG Shift = Op->Use64KBPages && Op->PageTableLevel == 0 ? 16 : PAGE_SHIFT + Op->PageTableLevel * INDEX_BITS;
    ULONG Limit = Op->Use64KBPages && Op->PageTableLevel == 0 ? 32 : ENTRIES;
    ULONG i;

    HOST_CHECK(Op->UpdateMode == DXGK_PAGETABLEUPDATE_CPU_VIRTUAL);
    HOST_CHECK_MSG(Op->NumPageTableEntries != 0 && Op->StartIndex + Op->NumPageTableEntries <= Limit, "%s: entries %u+%u", Name, Op->StartIndex, Op->NumPageTableEntries);
    HOST_CHECK(Op->PageTableEntries64KB == NULL || Op->PageTableLevel == 1 || Op->Repeat);
    HOST_CHECK_MSG((Op->StartVirtualAddress >> Shift) % Limit == Op->StartIndex, "%s: entry %u is at %#llx", Name, Op->StartIndex, Op->StartVirtualAddress);
    Mix(Op->PageTableLevel | Op->Repeat << 4 | Op->InitialUpdate << 5 | Op->Use64KBPages << 6 | (Op->PageTableEntries64KB != NULL) << 7 | Op->StartIndex << 8);
    Mix(Op->NumPageTableEntries);
    Mix(Op->StartVirtualAddress);
    Mix(Op->AllocationOffsetInBytes);
    Mix(Op->DriverProtection);
    Mix(Op->hMiniportAllocation != NULL ? (PDXGKVMM_ALLOCATION)Op->hMiniportAllocation - Allocations + 1 : 0);
    Updates64K += Op->Use64KBPages;
    DualUpdates += Op->PageTableEntries64KB != NULL;
    if (Op->PageTableLevel == 0 && !Op->Repeat)
        LeafEntries += Op->NumPageTableEntries;
    if (Op->InitialUpdate)
    {
        RtlZeroMemory(Table, sizeof(*Table));
        Table->Filled = TRUE;
        Table->Is64K = Op->Use64KBPages && Op->PageTableLevel == 0;
    }
    HOST_CHECK_MSG(Table->Filled, "%s: a table is written before it is filled", Name);
    HOST_CHECK(Op->PageTableLevel != 0 || Table->Is64K == Op->Use64KBPages);
    for (i = 0; i < Op->NumPageTableEntries; i++)
    {
        DXGK_PTE Entry = Op->PageTableEntries[Op->Repeat ? 0 : i];
        DXGK_PTE Entry64KB = { 0 };
        DXGK_PTE Page;

        if (Op->PageTableEntries64KB != NULL && Op->PageTableLevel == 1)
            Entry64KB = Op->PageTableEntries64KB[Op->Repeat ? 0 : i];
        HOST_CHECK_MSG(!Entry.LargePage || !Entry64KB.Valid, "%s: a large page beside another entry", Name);
        HOST_CHECK_MSG(!Entry64KB.LargePage || !Entry.Valid, "%s: a large page beside another entry", Name);
        Page = Entry64KB.LargePage ? Entry64KB : Entry;
        if (Page.Valid && !Page.Zero && (Op->PageTableLevel == 0 || Page.LargePage))
        {
            const DXGKVMM_ALLOCATION *a = Op->hMiniportAllocation;

            HOST_CHECK_MSG(Scratch || (a != NULL && (Page.PageAddress << PAGE_SHIFT) == a->SegmentOffset + Op->AllocationOffsetInBytes + ((ULONGLONG)i << Shift)),
                           "%s: level %u entry %u does not belong to the allocation at offset %#llx", Name, Op->PageTableLevel, Op->StartIndex + i, Op->AllocationOffsetInBytes);
        }
        Mix(Entry.Flags ^ (Page.Valid && Op->PageTableLevel == 0 ? Entry.PageAddress << 20 : 0));
        Table->Entries[Op->StartIndex + i] = Entry;
        Table->Entries64KB[Op->StartIndex + i] = Entry64KB;
        Table->Protection[Op->StartIndex + i] = Op->DriverProtection;
    }
}

NTSTATUS
DxgkPagingExecuteBatch(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, CONST DXGKRNL_PAGING_OP *Operations, ULONG OperationCount,
                       PDXGKVMM_ALLOCATION const *References, UINT ReferenceCount, D3DKMT_HANDLE SyncObject, ULONG64 FenceValue,
                       PDXGKRNL_DEVICE SignalDevice, PULONG OutFenceId, PBOOLEAN OutQueued)
{
    ULONG i, Page;

    if (FailBatches != 0)
    {
        FailBatches--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (Page = 0; Page < WINDOW_PAGES; Page++)
        Old[Page] = Read(Page * SMALL);
    for (i = 0; i < OperationCount; i++)
    {
        if (Operations[i].Type == DxgkPagingOpFlushTlb)
        {
            HOST_CHECK_MSG(i == OperationCount - 1, "%s: the TLB is flushed before the last write", Name);
            for (Page = 0; Page < WINDOW_PAGES; Page++)
            {
                PAGE New = Read(Page * SMALL);

                if (memcmp(&New, &Old[Page], sizeof(New)) != 0 && Old[Page].Kind != PageFault)
                    HOST_CHECK_MSG(Page * SMALL >= Operations[i].StartVirtualAddress && Page * SMALL < Operations[i].EndVirtualAddress,
                                   "%s: %#llx changed outside the flushed range", Name, Page * SMALL);
            }
            continue;
        }
        Update(&Operations[i]);
        for (Page = 0; Page < WINDOW_PAGES && Process.DualPageTables; Page++)
        {
            PAGE New;

            if (memcmp(&Before[Page], &Now[Page], sizeof(Now[Page])) != 0 || Now[Page].Kind == PageFault || !IsPage(Old[Page], Now[Page]))
                continue;
            New = Read(Page * SMALL);
            if (!IsPage(New, Now[Page]))
            {
                HOST_CHECK_MSG(FALSE, "%s: %#llx is unmapped while other pages change (operation %u of %u)", Name, Page * SMALL, i, OperationCount);
                break;
            }
        }
    }
    *OutFenceId = 1;
    if (OutQueued != NULL)
        *OutQueued = TRUE;
    return STATUS_SUCCESS;
}

static VOID
Flush(PCSTR Step)
{
    ULONG Page, i;

    Name = Step;
    if (Process.PageTableUpdatePending)
        HOST_CHECK_MSG(DxgkpGpuVaFlushPageTableUpdatesOnce(&Process, &Device, NULL) == STATUS_SUCCESS, "%s: the update failed", Name);
    HOST_CHECK(!Process.PageTableUpdatePending && Process.GpuVaChangedTableCount == 0 && Transactions == 0 && FlushOwners == 0);
    for (Page = 0; Page < WINDOW_PAGES; Page++)
    {
        PAGE Found = Read(Page * SMALL);

        if (!IsPage(Found, Now[Page]))
        {
            HOST_CHECK_MSG(FALSE, "%s: %#llx reads kind %d address %#llx", Name, Page * SMALL, Found.Kind, Found.Address);
            break;
        }
    }
    for (i = 0; i < TABLES; i++)
    {
        for (Page = 0; Gpu[i].Filled && Page < ENTRIES; Page++)
        {
            DXGK_PTE Entry = Gpu[i].Entries[Page], Entry64KB = Gpu[i].Entries64KB[Page];

            if (!Entry.Valid || !Entry64KB.Valid || Entry.LargePage || Entry64KB.LargePage || Entry.Zero)
                continue;
            for (ULONG j = 0; j < ENTRIES; j++)
            {
                HOST_CHECK_MSG(!Gpu[TableAt((ULONG)Entry.Segment, Entry.PageTableAddress << PAGE_SHIFT)].Entries[j].Valid ||
                               !Gpu[TableAt((ULONG)Entry64KB.Segment, Entry64KB.PageTableAddress << PAGE_SHIFT)].Entries[j / 16].Valid,
                               "%s: page %u is valid at both sizes", Name, j);
            }
        }
    }
    RtlCopyMemory(Before, Now, sizeof(Now));
}

/* Pages of the window by the size that the GPU reads them at */
static VOID
CheckSizes(ULONG Small, ULONG Pages64K, ULONG Large)
{
    ULONG Count[3] = { 0 };
    ULONG Page;

    for (Page = 0; Page < WINDOW_PAGES; Page++)
    {
        PAGE Found = Read(Page * SMALL);

        if (Found.Kind != PageFault)
            Count[Found.Size == SMALL ? 0 : Found.Size == UNIT ? 1 : 2]++;
    }
    HOST_CHECK_MSG(Count[0] == Small && Count[1] == Pages64K * 16 && Count[2] == Large * ENTRIES,
                   "%s: %u pages of 4 KB, %u of 64 KB and %u of 2 MB instead of %u, %u and %u",
                   Name, Count[0], Count[1] / 16, Count[2] / ENTRIES, Small, Pages64K, Large);
}

static VOID
Start(BOOLEAN Dual, BOOLEAN Segment64K, BOOLEAN Placed)
{
    ULONG i;

    while (Process.GpuVaRangeCount != 0)
    {
        PDXGKRNL_GPUVA_RANGE Range = CONTAINING_RECORD(Process.GpuVaRangeList.Flink, DXGKRNL_GPUVA_RANGE, RangeListEntry);

        HOST_CHECK(DxgkGpuVaFree(&Process, Range->GpuVirtualAddress, Range->SizeInBytes) == STATUS_SUCCESS);
    }
    if (Process.hRootPageTable != NULL)
        GpuVaFreePageTables(&Process);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: pool memory is left", Name);
    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Gpu, sizeof(Gpu));
    RtlZeroMemory(Now, sizeof(Now));
    RtlZeroMemory(Before, sizeof(Before));
    RtlZeroMemory(Allocations, sizeof(Allocations));
    DriverProtection = 0;
    TablesUsed = TablesPlaced = Updates64K = DualUpdates = LeafEntries = 0;
    Scratch = FALSE;
    Stream = 0xCBF29CE484222325ULL;
    Segments[0].SegmentId = SEGMENT_64K;
    Segments[0].Flags.Value = 0;
    Segments[0].Flags.Use64KBPages = Segment64K;
    Segments[1].SegmentId = SEGMENT_PLAIN;
    Adapter.Segments = Segments;
    Adapter.SegmentCount = 2;
    Adapter.PageTableLevelsValid = TRUE;
    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    Adapter.GpuMmuCaps.PageTableLevelCount = LEVELS;
    Adapter.GpuMmuCaps.VirtualAddressBitCount = 48;
    Adapter.GpuMmuCaps.ZeroInPteSupported = 1;
    Adapter.GpuMmuCaps.InvalidTlbEntriesNotCached = 1;
    Adapter.GpuMmuCaps.LargePageSupported = 1;
    Adapter.GpuMmuCaps.DualPteSupported = Dual;
    Adapter.GpuMmuCaps.LeafPageTableSizeFor64KPagesInBytes = 32 * 8;
    for (i = 0; i < LEVELS; i++)
    {
        Adapter.PageTableLevels[i].PageTableIndexBitCount = INDEX_BITS;
        Adapter.PageTableLevels[i].PageTableSizeInBytes = PAGE_SIZE;
        Adapter.PageTableLevels[i].PageTableSegmentId = Placed && i < 2 ? SEGMENT_64K : 0;
    }
    Process.Adapter = &Adapter;
    Process.GpuVaPageTableBudget = 1ULL << 30;
    InitializeListHead(&Process.GpuVaPinList);
    InitializeListHead(&Process.GpuVaPageTableList);
    InitializeListHead(&Process.GpuVaChangedTableList);
    ExInitializeFastMutex(&Process.GpuVaLock);
    GpuVaInitializeRanges(&Process);
    Device.Adapter = &Adapter;
    Device.ProcessRecord = &Process;
    Device.hMiniportDevice = &Device;
}

static VOID
Allocate(ULONG Index, ULONGLONG Size, ULONGLONG Alignment, ULONG SegmentId)
{
    PDXGKVMM_ALLOCATION a = &Allocations[Index];

    a->Adapter = &Adapter;
    a->MiniportHandle = a;
    a->Size = Size;
    a->Alignment = Alignment;
    a->SegmentId = SegmentId;
    a->SegmentOffset = (Index + 1) * 0x10000000ULL;
    a->Resident = TRUE;
}

static VOID
Set(PAGE_KIND Kind, ULONG Index, ULONGLONG Offset, ULONGLONG Va, ULONGLONG Size)
{
    ULONG Page;

    for (Page = 0; Page < Size / SMALL; Page++)
    {
        MAPPING *Entry = &Now[Va / SMALL + Page];

        RtlZeroMemory(Entry, sizeof(*Entry));
        Entry->Kind = Kind;
        Entry->Allocation = Index;
        Entry->Offset = Kind == PageMapped ? Offset + Page * SMALL : 0;
        Entry->Protection = Kind != PageFault ? DriverProtection : 0;
    }
}

static VOID
Map(ULONG Index, ULONGLONG Offset, ULONGLONG Va, ULONGLONG Size)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = { 0 };
    D3DGPU_VIRTUAL_ADDRESS Address = 0;
    NTSTATUS Status;

    Set(PageMapped, Index, Offset, Va, Size);
    Protection.Write = 1;
    Status = DxgkGpuVaMap(&Adapter, &Process, &Allocations[Index], Index + 1, Offset, Va, 0, 0, Size, Protection, DriverProtection, 0, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address == Va, "mapping %#llx bytes at %#llx returned %#x", Size, Va, Status);
}

static VOID
MapZero(ULONGLONG Va, ULONGLONG Size)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = { 0 };
    D3DGPU_VIRTUAL_ADDRESS Address = 0;

    Set(PageZero, 0, 0, Va, Size);
    Protection.Zero = 1;
    HOST_CHECK(DxgkGpuVaMap(&Adapter, &Process, NULL, 0, 0, Va, 0, 0, Size, Protection, DriverProtection, 0, &Address) == STATUS_SUCCESS);
}

static VOID
Reserve(ULONGLONG Va, ULONGLONG Size)
{
    D3DGPU_VIRTUAL_ADDRESS Address = 0;

    HOST_CHECK(DxgkGpuVaReserve(&Process, Va, 0, 0, Size, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Address) == STATUS_SUCCESS && Address == Va);
}

static VOID
Free(ULONGLONG Va, ULONGLONG Size)
{
    Set(PageFault, 0, 0, Va, Size);
    HOST_CHECK(DxgkGpuVaFree(&Process, Va, Size) == STATUS_SUCCESS);
}

/* The adapter is reset: video memory and the tables in it are lost */
static VOID
Reset(VOID)
{
    ULONG i;

    RtlFillMemory(Gpu, sizeof(Gpu), 0xCC);
    for (i = 0; i < TABLES; i++)
        Gpu[i].Filled = Gpu[i].Is64K = FALSE;
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    if (Process.PagingProcess)
        HOST_CHECK(DxgkGpuVaRestorePagingProcess(&Adapter) == STATUS_SUCCESS);
    else
        DxgkGpuVaMarkProcessTablesLost(&Adapter, &Process);
    Adapter.KmdExclusiveOwnerThread = NULL;
    RtlZeroMemory(Before, sizeof(Before));
}

static VOID
Refuse(PCSTR Step)
{
    Name = Step;
    FailBatches = 1;
    HOST_CHECK_MSG(DxgkpGpuVaFlushPageTableUpdatesOnce(&Process, &Device, NULL) == STATUS_INSUFFICIENT_RESOURCES, "%s: the update was not refused", Name);
    HOST_CHECK_MSG(Process.PageTableUpdatePending && Process.GpuVaChangedTableCount != 0 && FailBatches == 0, "%s: the update is lost", Name);
}

static VOID
TestSingle(BOOLEAN Placed)
{
    /* Recorded on Windows 11 with a driver that has dual page tables and large pages */
    static const struct
    {
        PCSTR Name;
        ULONGLONG Size, Alignment, Va;
        ULONG Segment, Small, Pages64K, Large;
    } Cases[] =
    {
        { "64K align 64K", UNIT, UNIT, LARGE, SEGMENT_64K, 0, 1, 0 },
        { "68K align 64K", UNIT + SMALL, UNIT, LARGE, SEGMENT_64K, 17, 0, 0 },
        { "64K align 4K", UNIT, SMALL, LARGE, SEGMENT_64K, 16, 0, 0 },
        { "64K at an address off by 4K", UNIT, UNIT, LARGE + SMALL, SEGMENT_64K, 16, 0, 0 },
        { "2M align 64K", LARGE, UNIT, LARGE, SEGMENT_64K, 0, 32, 0 },
        { "2M align 2M", LARGE, LARGE, LARGE, SEGMENT_64K, 0, 0, 1 },
        { "4M align 2M at an address off by 64K", 2 * LARGE, LARGE, LARGE + UNIT, SEGMENT_64K, 0, 64, 0 },
        { "2M align 2M in a plain segment", LARGE, LARGE, LARGE, SEGMENT_PLAIN, 0, 0, 1 },
        { "64K in a plain segment", UNIT, UNIT, LARGE, SEGMENT_PLAIN, 16, 0, 0 },
        { "5M align 2M", 2 * LARGE + LARGE / 2, LARGE, LARGE, SEGMENT_64K, 0, 16, 2 },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        PDXGKVMM_ALLOCATION a = &Allocations[0];

        Start(TRUE, TRUE, Placed);
        Allocate(0, Cases[i].Size, Cases[i].Alignment, Cases[i].Segment);
        Map(0, 0, Cases[i].Va, Cases[i].Size);
        Flush(Cases[i].Name);
        CheckSizes(Cases[i].Small, Cases[i].Pages64K, Cases[i].Large);
        HOST_CHECK((TablesPlaced != 0) == Placed);

        a->Resident = FALSE;
        DxgkGpuVaRefreshAllocation(&Adapter, &Process, a);
        Flush("evicted");
        CheckSizes(0, 0, 0);
        a->Resident = TRUE;
        a->SegmentOffset += 4 * LARGE;
        DxgkGpuVaRefreshAllocation(&Adapter, &Process, a);
        Flush("resident again");
        CheckSizes(Cases[i].Small, Cases[i].Pages64K, Cases[i].Large);

        Reset();
        Flush("after a reset");
        CheckSizes(Cases[i].Small, Cases[i].Pages64K, Cases[i].Large);

        Free(Cases[i].Va, Cases[i].Size);
        Flush("freed");
        CheckSizes(0, 0, 0);
    }
}

static VOID
TestMixed(VOID)
{
    Start(TRUE, TRUE, FALSE);
    Allocate(0, LARGE, UNIT, SEGMENT_64K);
    Allocate(1, LARGE, UNIT, SEGMENT_64K);
    Reserve(LARGE, LARGE);
    Map(0, 0, LARGE, 2 * UNIT);
    Flush("two 64K pages");
    CheckSizes(0, 2, 0);
    Map(1, 0, LARGE + 3 * SMALL, SMALL);
    Flush("a 4K page of another allocation inside a 64K page");
    CheckSizes(16, 1, 0);
    MapZero(LARGE + 5 * SMALL, SMALL);
    Flush("a zero page inside a 64K page");
    CheckSizes(16, 1, 0);
    Map(0, 0, LARGE, UNIT);
    Flush("back to one 64K page");
    CheckSizes(0, 2, 0);
    Map(0, SMALL, LARGE + UNIT, UNIT);
    Flush("an offset that is not a multiple of 64K");
    CheckSizes(16, 1, 0);
    Map(0, UNIT, LARGE + UNIT, UNIT);
    Flush("the other offset again");
    CheckSizes(0, 2, 0);
    MapZero(LARGE + UNIT, UNIT);
    Flush("a zero range of 64K");
    CheckSizes(0, 2, 0);
    Free(LARGE, LARGE);
    Flush("all freed");
    CheckSizes(0, 0, 0);
}

static VOID
TestLarge(VOID)
{
    Start(TRUE, TRUE, FALSE);
    Allocate(0, 2 * LARGE, LARGE, SEGMENT_64K);
    Allocate(1, LARGE, UNIT, SEGMENT_64K);
    Reserve(LARGE, 2 * LARGE);
    Map(0, 0, LARGE, 2 * LARGE);
    Flush("two large pages");
    CheckSizes(0, 0, 2);
    Map(1, 0, LARGE + LARGE / 2, SMALL);
    Flush("a 4K page inside a large page");
    CheckSizes(16, 31, 1);
    Map(0, 0, LARGE, LARGE);
    Flush("the large page again");
    CheckSizes(0, 0, 2);
    Map(1, 0, LARGE + 8 * UNIT, UNIT);
    Flush("64K inside a large page");
    CheckSizes(0, 32, 1);
    Map(1, 0, LARGE, LARGE);
    Flush("64K pages instead of a large page");
    CheckSizes(0, 32, 1);
    Map(0, LARGE, LARGE, LARGE);
    Flush("another large page");
    CheckSizes(0, 0, 2);
}

/* Two mappings that meet inside one 64 KB page of the same allocation */
static VOID
TestJoined(VOID)
{
    Start(TRUE, TRUE, FALSE);
    Allocate(0, 2 * LARGE, LARGE, SEGMENT_64K);
    Reserve(LARGE, 2 * LARGE);
    Map(0, 0, LARGE, 5 * SMALL);
    Flush("the first part");
    CheckSizes(5, 0, 0);
    Map(0, 5 * SMALL, LARGE + 5 * SMALL, LARGE - 5 * SMALL);
    Flush("the rest");
    CheckSizes(0, 0, 1);
    MapZero(LARGE, SMALL);
    Flush("one page less");
    CheckSizes(16, 31, 0);
}

/* One entry has one set of driver bits */
static VOID
TestProtection(VOID)
{
    Start(TRUE, TRUE, FALSE);
    Allocate(0, 2 * LARGE, LARGE, SEGMENT_64K);
    Reserve(LARGE, 2 * LARGE);
    Map(0, 0, LARGE, 2 * LARGE);
    Flush("the same driver bits");
    CheckSizes(0, 0, 2);
    DriverProtection = 0x55;
    Map(0, UNIT, LARGE + UNIT, UNIT);
    Flush("other driver bits for 64K of a large page");
    CheckSizes(0, 32, 1);
    Map(0, 2 * UNIT + SMALL, LARGE + 2 * UNIT + SMALL, SMALL);
    Flush("other driver bits for 4K of a 64K page");
    CheckSizes(16, 31, 1);
    DriverProtection = 0;
    Map(0, UNIT, LARGE + UNIT, 2 * UNIT);
    Flush("the first driver bits again");
    CheckSizes(0, 0, 2);
    MapZero(LARGE, 2 * UNIT);
    Flush("zero pages");
    CheckSizes(0, 32, 1);
    DriverProtection = 0x55;
    MapZero(LARGE + 3 * SMALL, SMALL);
    Flush("other driver bits for a zero page");
    CheckSizes(16, 31, 1);
}

static VOID
TestFailures(VOID)
{
    Start(TRUE, TRUE, FALSE);
    Allocate(0, LARGE, UNIT, SEGMENT_64K);
    Reserve(LARGE, LARGE);
    Map(0, 0, LARGE, 2 * UNIT);
    FailTables = 2;
    Flush("no memory for the 64K table");
    CheckSizes(32, 0, 0);
    FailTables = 0;
    Map(0, 0, LARGE, 4 * UNIT);
    Refuse("a refused update");
    Free(LARGE + 2 * UNIT, UNIT);
    Flush("the update after a refused one");
    CheckSizes(0, 3, 0);
}

static VOID
TestReset(BOOLEAN Placed)
{
    Start(TRUE, TRUE, Placed);
    Allocate(0, 2 * LARGE, LARGE, SEGMENT_64K);
    Allocate(1, LARGE, UNIT, SEGMENT_64K);
    Reserve(LARGE, 2 * LARGE);
    Map(0, 0, LARGE, 2 * LARGE);
    Map(1, 0, LARGE + LARGE / 2, SMALL);
    Flush("all three page sizes");
    CheckSizes(16, 31, 1);
    Reset();
    Flush("all three page sizes after a reset");
    CheckSizes(16, 31, 1);

    Map(0, 0, LARGE, LARGE);
    Reset();
    Flush("a reset before the large page is written");
    CheckSizes(0, 0, 2);
    Map(1, 0, LARGE + 8 * UNIT, UNIT);
    Refuse("64K inside a large page, refused");
    Reset();
    Flush("a reset after a refused update");
    CheckSizes(0, 32, 1);
    Map(0, 0, LARGE, 2 * LARGE);
    Reset();
    Refuse("the first update after a reset, refused");
    Reset();
    Flush("a second reset");
    CheckSizes(0, 0, 2);

    Map(1, 0, LARGE + 8 * UNIT, UNIT);
    Flush("two allocations in one leaf");
    Allocations[0].Resident = FALSE;
    Reset();
    Flush("one allocation is lost in a reset");
    CheckSizes(0, 1, 0);
    Allocations[0].Resident = TRUE;
    Allocations[0].SegmentOffset += 4 * LARGE;
    DxgkGpuVaRefreshAllocation(&Adapter, &Process, &Allocations[0]);
    Flush("the lost allocation is back at another place");
    CheckSizes(0, 32, 1);
}

static VOID
TestSystemMemory(BOOLEAN Backing64K)
{
    PDXGKVMM_ALLOCATION a = &Allocations[0];
    ULONGLONG Offset;

    Start(TRUE, TRUE, FALSE);
    Allocate(0, LARGE, LARGE, SEGMENT_64K);
    Allocate(1, LARGE, UNIT, SEGMENT_64K);
    Reserve(LARGE, 2 * LARGE);
    Map(0, 0, LARGE, LARGE / 2);
    Map(1, 0, LARGE + LARGE / 2, LARGE / 2);
    Map(0, 0, 2 * LARGE, LARGE);
    Flush("in video memory");
    CheckSizes(0, 32, 1);

    Offset = a->SegmentOffset;
    a->SysMem64KBacking = Backing64K;
    a->SystemMemory = (PVOID)(ULONG_PTR)(16 * LARGE);
    a->SegmentId = 0;
    a->SegmentOffset = 16 * LARGE;
    DxgkGpuVaRefreshAllocation(&Adapter, &Process, a);
    Refuse("moved to system memory, refused");
    Flush("moved to system memory");
    CheckSizes(Backing64K ? 0 : 256 + 512, Backing64K ? 64 : 16, 0);
    Reset();
    Flush("system memory after a reset");
    CheckSizes(Backing64K ? 0 : 256 + 512, Backing64K ? 64 : 16, 0);

    a->SystemMemory = NULL;
    a->SegmentId = SEGMENT_64K;
    a->SegmentOffset = Offset;
    DxgkGpuVaRefreshAllocation(&Adapter, &Process, a);
    Flush("back in video memory");
    CheckSizes(0, 32, 1);
}

static VOID
Random(ULONG Steps)
{
    static const ULONGLONG Grain[] = { SMALL, UNIT, UNIT, LARGE };
    ULONG Seed = 12345;
    ULONG i;

    Allocate(0, 4 * LARGE, LARGE, SEGMENT_64K);
    Allocate(1, 4 * LARGE, UNIT, SEGMENT_64K);
    Allocate(2, 4 * LARGE, LARGE, SEGMENT_PLAIN);
    Allocate(3, 4 * LARGE, SMALL, SEGMENT_64K);
    Reserve(LARGE, 6 * LARGE);
    for (i = 0; i < Steps; i++)
    {
        ULONG Changes = 1 + i % 3;

        while (Changes-- != 0)
        {
            ULONG Value = Seed = Seed * 1103515245 + 12345;
            ULONGLONG Unit = Grain[(Value >> 16) % 4];
            ULONG Index = (Value >> 18) % ALLOCATIONS;
            ULONGLONG Size = Unit * (1 + (Value >> 20) % (Unit == LARGE ? 2 : 24));
            ULONGLONG Va, Offset;

            Value = Seed = Seed * 1103515245 + 12345;
            Va = LARGE + (Value >> 12) * SMALL % (6 * LARGE - Size) / Unit * Unit;
            Value = Seed = Seed * 1103515245 + 12345;
            DriverProtection = (Value & 0x30000) ? 0 : 0x55;
            Offset = (Value & 0x40000) ? (Va - LARGE) % (4 * LARGE - Size) / Unit * Unit : (Value >> 12) * SMALL % (4 * LARGE - Size) / Unit * Unit;
            switch ((Value >> 28) % 8)
            {
                case 0:
                    DriverProtection = 0;
                    MapZero(Va, Size);
                    break;
                case 1:
                    Allocations[Index].Resident = !Allocations[Index].Resident;
                    if (Allocations[Index].Resident)
                        Allocations[Index].SegmentOffset ^= 8 * LARGE;
                    DxgkGpuVaRefreshAllocation(&Adapter, &Process, &Allocations[Index]);
                    RtlZeroMemory(Before, sizeof(Before));
                    break;
                default:
                    if (Allocations[Index].Resident)
                        Map(Index, Offset, Va, Size);
                    break;
            }
        }
        Flush("random step");
    }
}

/* Recorded on Windows 11: a size in whole 2 MB pages starts on one, any other size on the next 64 KB */
static VOID
TestReservedPlacement(BOOLEAN LargePages)
{
    static const struct { ULONGLONG Size, Large, Plain; } Rows[] =
    {
        { UNIT, LARGE, LARGE },
        { LARGE + UNIT, LARGE + UNIT, LARGE + UNIT },
        { LARGE, 3 * LARGE, 2 * LARGE + 2 * UNIT },
        { LARGE / 2, 2 * LARGE + 2 * UNIT, 3 * LARGE + 2 * UNIT },
        { 2 * LARGE, 4 * LARGE, 3 * LARGE + LARGE / 2 + 2 * UNIT },
    };
    D3DGPU_VIRTUAL_ADDRESS Address[ARRAYSIZE(Rows)] = { 0 };
    ULONG Row;

    Start(TRUE, TRUE, FALSE);
    if (!LargePages)
        Adapter.GpuMmuCaps.LargePageSupported = 0;
    for (Row = 0; Row < ARRAYSIZE(Rows); Row++)
    {
        ULONGLONG Expected = LargePages ? Rows[Row].Large : Rows[Row].Plain;

        HOST_CHECK(DxgkGpuVaReserve(&Process, 0, LARGE, WINDOW_PAGES * SMALL - 1, Rows[Row].Size, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Address[Row]) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Address[Row] == Expected, "row %lu, large pages %u: %#llx instead of %#llx", (unsigned long)Row, LargePages, (unsigned long long)Address[Row], (unsigned long long)Expected);
    }
    for (Row = 0; Row < ARRAYSIZE(Rows); Row++)
        Free(Address[Row], Rows[Row].Size);
    Address[0] = 0;
    HOST_CHECK(DxgkGpuVaReserve(&Process, 0, LARGE + UNIT, 2 * LARGE + UNIT - 1, LARGE, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Address[0]) == STATUS_SUCCESS);
    HOST_CHECK(Address[0] == LARGE + UNIT);
    Free(Address[0], LARGE);
}

/* Memory mapped piece by piece into a reserved range, the way tiled resources are */
static VOID
TestReservedTiles(VOID)
{
    D3DGPU_VIRTUAL_ADDRESS First = 0, Address = 0;
    ULONGLONG Offset;

    Start(TRUE, TRUE, FALSE);
    Allocate(0, 2 * LARGE, LARGE, SEGMENT_64K);
    HOST_CHECK(DxgkGpuVaReserve(&Process, 0, LARGE, WINDOW_PAGES * SMALL - 1, UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &First) == STATUS_SUCCESS);
    HOST_CHECK(DxgkGpuVaReserve(&Process, 0, LARGE, WINDOW_PAGES * SMALL - 1, 2 * LARGE, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, &Address) == STATUS_SUCCESS);
    for (Offset = 0; Offset < 2 * LARGE; Offset += UNIT)
        Map(0, Offset, Address + Offset, UNIT);
    Flush("tiles in a reserved range");
    CheckSizes(0, 0, 2);
    Free(Address, 2 * LARGE);
    Flush("the reserved range is freed");
    CheckSizes(0, 0, 0);
    Free(First, UNIT);
}

BOOLEAN DxgkAcquireKmdCallForDispatch(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) { }
static VOID APIENTRY SetRoot(CONST HANDLE Context, CONST DXGKARG_SETROOTPAGETABLE *Arguments) { }

/* Recorded on Windows 11: the paging process maps memory that it clears or copies with 64 KB pages when all of it can be mapped so */
static VOID
TestPagingWindow(BOOLEAN Dual)
{
    static const struct
    {
        PCSTR Name;
        ULONGLONG Offset, Size;
        ULONG Segment, Small, Pages64K;
    } Cases[] =
    {
        { "clear 64K", 0, UNIT, SEGMENT_64K, 0, 1 },
        { "clear 1M", 3 * UNIT, 16 * UNIT, SEGMENT_64K, 0, 16 },
        { "clear 4M", 0, 2 * LARGE, SEGMENT_64K, 0, 64 },
        { "clear 4M + 4K", 0, 2 * LARGE + SMALL, SEGMENT_64K, 1025, 0 },
        { "clear 64K at 4K", SMALL, UNIT, SEGMENT_64K, 16, 0 },
        { "clear 4M without 64K pages", 0, 2 * LARGE, SEGMENT_PLAIN, 1024, 0 },
    };
    static DXGKRNL_CONTEXT Context;
    static DXGKRNL_MINIPORT_CONTEXT Miniport;
    D3DGPU_VIRTUAL_ADDRESS Va, Other, Table;
    BOOLEAN Pages64;
    ULONG Row, Entries;

    Start(Dual, TRUE, FALSE);
    Scratch = TRUE;
    Process.PagingProcess = TRUE;
    Process.hMiniportProcess = &Device;
    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION;
    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = (PVOID)&Device;
    Miniport.InitData.s.DxgkDdiSetRootPageTable = (PVOID)SetRoot;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Device;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Context.Device = &Device;
    Context.GpuMmuNodeKnown = Context.GpuMmuNode = TRUE;
    Context.RootPageTablePublished = TRUE;
    Adapter.PagingSystemDevice = &Device;
    Adapter.PagingSystemContext = &Context;
    Adapter.PagingVirtualReady = 1;
    for (Row = 0; Row < ARRAYSIZE(Cases); Row++)
    {
        ULONG Small = Dual ? Cases[Row].Small : (ULONG)(Cases[Row].Size / SMALL);
        ULONG Pages64K = Dual ? Cases[Row].Pages64K : 0;

        Name = Cases[Row].Name;
        Allocate(0, Cases[Row].Size, UNIT, Cases[Row].Segment);
        Allocations[0].SegmentOffset += Cases[Row].Offset;
        LeafEntries = 0;
        HOST_CHECK(DxgkGpuVaMapPagingScratch(&Adapter, Cases[Row].Segment, Allocations[0].SegmentOffset, NULL, Cases[Row].Size, &Va, &Table, &Pages64) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Va != 0 && Va % UNIT == 0 && Va + Cases[Row].Size <= WINDOW_PAGES * SMALL, "%s: the window is at %#llx", Name, Va);
        HOST_CHECK_MSG(Pages64 == (Pages64K != 0), "%s: reported as 64 KB pages: %u", Name, Pages64);
        Set(PageMapped, 0, 0, Va, Cases[Row].Size);
        Flush(Cases[Row].Name);
        CheckSizes(Small, Pages64K, 0);
        Entries = LeafEntries;
        HOST_CHECK_MSG(Entries == Small + Pages64K, "%s: %u entries are written instead of %u", Name, Entries, Small + Pages64K);

        Reset();
        Flush("the window after a reset");
        CheckSizes(Small, Pages64K, 0);

        Allocate(1, UNIT, UNIT, SEGMENT_64K);
        HOST_CHECK(DxgkGpuVaMapPagingScratch(&Adapter, SEGMENT_64K, Allocations[1].SegmentOffset, NULL, UNIT, &Other, &Table, &Pages64) == STATUS_SUCCESS);
        Set(PageMapped, 1, 0, Other, UNIT);
        Flush("a second window");
        CheckSizes(Small + (Dual ? 0 : 16), Pages64K + (Dual ? 1 : 0), 0);
        Set(PageFault, 0, 0, Va, Cases[Row].Size);
        RtlZeroMemory(Before, sizeof(Before));
        DxgkGpuVaUnmapPagingScratch(&Adapter, Va);
        Flush("the first window is unmapped");
        CheckSizes(Dual ? 0 : 16, Dual ? 1 : 0, 0);
        Set(PageFault, 0, 0, Other, UNIT);
        RtlZeroMemory(Before, sizeof(Before));
        DxgkGpuVaUnmapPagingScratch(&Adapter, Other);
        Flush("the second window is unmapped");
        CheckSizes(0, 0, 0);
    }
    HOST_CHECK((Updates64K != 0) == Dual);
    Adapter.PagingVirtualReady = 0;
    Process.PagingProcess = FALSE;
}

int
main(void)
{
    ULONGLONG Single;

    TestSingle(FALSE);
    TestSingle(TRUE);
    TestMixed();
    TestLarge();
    TestReservedTiles();
    TestReservedPlacement(TRUE);
    TestReservedPlacement(FALSE);
    TestJoined();
    TestProtection();
    TestFailures();
    TestReset(FALSE);
    TestReset(TRUE);
    TestSystemMemory(FALSE);
    TestSystemMemory(TRUE);
    TestPagingWindow(TRUE);
    TestPagingWindow(FALSE);
    Start(TRUE, TRUE, FALSE);
    Random(400);
    HOST_CHECK(Updates64K != 0 && DualUpdates != 0);
    Start(TRUE, TRUE, TRUE);
    Random(400);

    /* A driver that lacks a part of it gets what it got before: these are the updates of the 4 KB path */
    Start(FALSE, TRUE, FALSE);
    Random(200);
    Single = Stream;
    HOST_CHECK(Updates64K == 0 && DualUpdates == 0);
    HOST_CHECK_MSG(Single == SINGLE_STREAM, "the updates without dual page tables are %#llx", Single);
    Start(TRUE, FALSE, FALSE);
    Random(200);
    HOST_CHECK(Updates64K == 0 && DualUpdates != 0);
    HOST_CHECK_MSG(Stream == PLAIN_STREAM, "the updates without a 64 KB segment are %#llx", Stream);
    Start(FALSE, FALSE, FALSE);
    return HOST_CHECK_DONE();
}
