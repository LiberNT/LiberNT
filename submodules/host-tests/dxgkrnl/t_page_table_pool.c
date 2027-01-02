/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The page tables of all processes can fill the segment the miniport declares for them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

VOID
DxgkSyncDetachProcessFenceStorage(PDXGKRNL_PROCESS Process)
{
    HOST_CHECK(IsListEmpty(&Process->FenceStoragePageList));
}

#define TABLE_BYTES   0x10000
#define ROOT_BITS     10
#define LEAF_COVERAGE (1ULL << (LeafBits + PAGE_SHIFT))
#define SEGMENT_SIZE  (256ULL << 20)
#define MAX_TABLES    (SEGMENT_SIZE / TABLE_BYTES)
#define MAX_RANGES    64

typedef struct _RANGE
{
    ULONGLONG Offset;
    ULONGLONG Size;
    ULONGLONG Cookie;
} RANGE;

static RANGE Ranges[MAX_RANGES];
static ULONGLONG SegmentLimit;
static DXGKRNL_SEGMENT Segment;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE PagingDevice;
static DXGKRNL_CONTEXT PagingContext;
static DXGKRNL_PROCESS PagingProcess, Client;
static DXGKRNL_DMA_BUFFER Buffers[GPUVA_PAGING_BUFFER_COUNT];
static ULONG BufferCount, Transactions, Batches, FailBatch, StopBatch, Fallbacks, Updates64K;
static NTSTATUS BatchStatus;
static ULONG Device;
static BOOLEAN Dual;
static ULONG LeafBits = 9, BadShifts;
static ULONG TablesAllocated, TablesFreed, NextFence, FinishedFence;
static BOOLEAN CardIsLate;
static DXGK_PAGETABLEUPDATEMODE UpdateMode = DXGK_PAGETABLEUPDATE_GPU_VIRTUAL;
static ULONG PagingHandle, PagingSegmentId, CpuUpdates, GpuUpdates, WrongUpdates, UnflushedUpdates, PlacedTables;
static DECLSPEC_ALIGN(PAGE_SIZE) UCHAR CardTable[TABLE_BYTES];

/* The compiler calls this for a shift by more than the width of the value */
VOID
__ubsan_handle_shift_out_of_bounds(PVOID Data, PVOID Left, PVOID Right)
{
    BadShifts++;
}

static ULONG
RangeCount(VOID)
{
    ULONG Index, Count = 0;

    for (Index = 0; Index < MAX_RANGES; Index++)
        Count += Ranges[Index].Size != 0;
    return Count;
}

NTSTATUS
DxgkVidMmReserveSegmentRange(PDXGKRNL_ADAPTER a, ULONG SegmentId, ULONGLONG Size, ULONGLONG Alignment, ULONGLONG OwnerCookie,
                             PULONGLONG OutSegmentOffset)
{
    ULONGLONG Offset = 0;
    ULONG Index, Free = MAX_RANGES;
    BOOLEAN Moved = TRUE;

    HOST_CHECK(a == &Adapter && SegmentId == 1 && Size != 0 && OwnerCookie != 0);
    while (Moved)
    {
        Moved = FALSE;
        for (Index = 0; Index < MAX_RANGES; Index++)
        {
            if (Ranges[Index].Size == 0)
            {
                Free = Index;
                continue;
            }
            HOST_CHECK_MSG(Ranges[Index].Cookie != OwnerCookie, "two ranges of the segment have one owner");
            if (Offset < Ranges[Index].Offset + Ranges[Index].Size && Ranges[Index].Offset < Offset + Size)
            {
                Offset = (Ranges[Index].Offset + Ranges[Index].Size + Alignment - 1) & ~(Alignment - 1);
                Moved = TRUE;
            }
        }
    }
    *OutSegmentOffset = 0;
    if (Offset + Size > SegmentLimit)
        return STATUS_NO_MEMORY;
    Ranges[Free].Offset = Offset;
    Ranges[Free].Size = Size;
    Ranges[Free].Cookie = OwnerCookie;
    *OutSegmentOffset = Offset;
    return STATUS_SUCCESS;
}

VOID
DxgkVidMmReleaseSegmentRange(PDXGKRNL_ADAPTER a, ULONG SegmentId, ULONGLONG OwnerCookie)
{
    ULONG Index;

    HOST_CHECK(SegmentId == 1);
    for (Index = 0; Index < MAX_RANGES; Index++)
    {
        if (Ranges[Index].Size != 0 && Ranges[Index].Cookie == OwnerCookie)
        {
            Ranges[Index].Size = 0;
            return;
        }
    }
    HOST_CHECK_MSG(FALSE, "a range that is not reserved is released");
}

/* The GPU alone reaches the segment, as on an adapter that updates its page tables by GPU virtual address */
NTSTATUS
DxgkVidMmPlaceLocalPageTable(PDXGKRNL_ADAPTER a, ULONG SegmentId, ULONG Size, ULONG Alignment, ULONGLONG OwnerCookie, BOOLEAN CpuAccess,
                             PULONGLONG OutSegmentOffset, PVOID *OutCpuVa, PDXGKVMM_HOST_APERTURE_RUN OutRun)
{
    if (PagingSegmentId == 0)
    {
        Fallbacks++;
        return STATUS_NOT_SUPPORTED;
    }
    HOST_CHECK(CpuAccess && SegmentId == PagingSegmentId && Size == TABLE_BYTES);
    RtlZeroMemory(OutRun, sizeof(*OutRun));
    *OutCpuVa = CardTable;
    PlacedTables++;
    return DxgkVidMmReserveSegmentRange(a, SegmentId, Size, Alignment, OwnerCookie, OutSegmentOffset);
}

VOID DxgkVidMmUnmapPageTableHostAperture(PDXGKRNL_ADAPTER a, ULONG SegmentId, PDXGKVMM_HOST_APERTURE_RUN Run) { HOST_CHECK(Run->PageCount == 0); }
VOID NTAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T Bytes) { HOST_CHECK(BaseAddress == CardTable && Bytes == TABLE_BYTES); }

VOID
DxgkVidMmUnmapPageTableSegment(PDXGKRNL_ADAPTER a, HANDLE MiniportDevice, ULONG SegmentId, ULONGLONG SegmentOffset, ULONG Size,
                               ULONGLONG OwnerCookie, PMDL Mdl)
{
    HOST_CHECK(Mdl == NULL && Size == TABLE_BYTES && PlacedTables != 0);
    PlacedTables--;
    DxgkVidMmReleaseSegmentRange(a, SegmentId, OwnerCookie);
}

NTSTATUS
DxgkVidMmMapPageTableSegment(PDXGKRNL_ADAPTER a, HANDLE MiniportDevice, ULONG SegmentId, PVOID KernelVa, ULONG Size, ULONG Alignment,
                             ULONGLONG OwnerCookie, PULONGLONG OutSegmentOffset, PMDL *OutMdl)
{
    return STATUS_NOT_SUPPORTED;
}

BOOLEAN DxgkVidMmPageTableSegmentCpuReachable(PDXGKRNL_ADAPTER a, ULONG SegmentId, BOOLEAN PagingProcessTable) { return SegmentId == 0 || PagingProcessTable; }
ULONG DxgkVidMmPagingBufferPrivateDataSize(PDXGKRNL_ADAPTER a) { return 0; }

NTSTATUS
DxgkAllocateDmaBufferWithPrivateData(PDXGKRNL_ADAPTER a, ULONG Size, ULONG PrivateDataSize, PDXGKRNL_DMA_BUFFER *DmaBuffer)
{
    PDXGKRNL_DMA_BUFFER Buffer = &Buffers[BufferCount];

    HOST_CHECK(BufferCount < GPUVA_PAGING_BUFFER_COUNT);
    RtlZeroMemory(Buffer, sizeof(*Buffer));
    Buffer->BackingKind = DxgkDmaBackingContiguousMemory;
    Buffer->Capacity = Size;
    Buffer->SegmentAddress.QuadPart = 0x40000000 + BufferCount++ * Size;
    *DmaBuffer = Buffer;
    return STATUS_SUCCESS;
}

VOID DxgkFreeDmaBuffer(PDXGKRNL_DMA_BUFFER DmaBuffer) { }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return TRUE; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a) { return TRUE; }
BOOLEAN DxgkAcquireKmdCallForDispatch(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) { }

/* The miniport updates the tables of the paging process with the CPU only to initialize them.  Every later change is a GPU write to the
 * address of the table in that process, in the mode of the adapter (DXGK_BUILDPAGINGBUFFER_UPDATEPAGETABLE.UpdateMode). */
static VOID
CheckPagingUpdate(CONST DXGKRNL_PAGING_OP *Operation)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table = NULL, Leaf;
    PLIST_ENTRY Entry;
    const DXGK_PTE *Pte;

    for (Entry = PagingProcess.GpuVaPageTableList.Flink; Entry != &PagingProcess.GpuVaPageTableList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Each = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry);

        if (Each->Level == Operation->PageTableLevel && Each->Is64KTable == Operation->Use64KBPages &&
            Operation->StartVirtualAddress >= Each->CoverageBase &&
            Operation->StartVirtualAddress - Each->CoverageBase < (ULONGLONG)Each->EntryCount << GpuVaTableShift(&Adapter, Each))
        {
            Table = Each;
        }
    }
    HOST_CHECK(Table != NULL);
    if (Table == NULL)
        return;
    if (Adapter.PagingProcessInitializing || Table->InitialUpdatePending)
    {
        CpuUpdates++;
        WrongUpdates += Operation->UpdateMode != DXGK_PAGETABLEUPDATE_CPU_VIRTUAL || Operation->PageTableAddress.CpuVirtual != Table->KernelVa;
        return;
    }
    GpuUpdates++;
    UnflushedUpdates++;
    if (Operation->UpdateMode != DXGK_PAGETABLEUPDATE_GPU_VIRTUAL || Operation->PageTableAddress.GpuVirtual == 0)
    {
        WrongUpdates++;
        return;
    }
    Leaf = GpuVaGetLeafTable(&PagingProcess, Operation->PageTableAddress.GpuVirtual, FALSE);
    Pte = Leaf != NULL ? &Leaf->Entries[GpuVaPteIndexFor(&Adapter, Operation->PageTableAddress.GpuVirtual, 0)] : NULL;
    WrongUpdates += Pte == NULL || !Pte->Valid || Pte->Segment != Table->SegmentId || Pte->PageAddress != GpuVaTableSegmentOffset(Table) >> PAGE_SHIFT;
}

NTSTATUS
DxgkPagingExecuteBatch(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, CONST DXGKRNL_PAGING_OP *Operations, ULONG OperationCount,
                       PDXGKVMM_ALLOCATION const *References, UINT ReferenceCount, D3DKMT_HANDLE SyncObject, ULONG64 FenceValue,
                       PDXGKRNL_DEVICE SignalDevice, PULONG OutFenceId, PBOOLEAN OutQueued)
{
    ULONG Index;

    HOST_CHECK(Transactions != 0);
    for (Index = 0; Index < OperationCount; Index++)
    {
        if (Operations[Index].Type == DxgkPagingOpFlushTlb && Operations[Index].hMiniportProcess == &PagingHandle)
            UnflushedUpdates = 0;
        if (Operations[Index].Type != DxgkPagingOpUpdatePageTable)
            continue;
        if (UpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL && Operations[Index].hMiniportProcess == &PagingHandle)
            CheckPagingUpdate(&Operations[Index]);
        HOST_CHECK_MSG(!a->PagingProcessInitializing || Operations[Index].UpdateMode == DXGK_PAGETABLEUPDATE_CPU_VIRTUAL,
                       "a table that the GPU cannot reach yet is updated in mode %u", Operations[Index].UpdateMode);
        Updates64K += Operations[Index].Use64KBPages && Operations[Index].PageTableLevel == 0;
    }
    if (++Batches == FailBatch)
        return BatchStatus;
    if (Batches == StopBatch)
        DxgkGpuVaReleasePageTablePool(a);
    *OutFenceId = CardIsLate ? ++NextFence : 0;
    if (OutQueued != NULL)
        *OutQueued = CardIsLate;
    return STATUS_SUCCESS;
}

BOOLEAN DxgkPagingFenceCompleted(PDXGKRNL_ADAPTER a, ULONG PagingFenceId) { return PagingFenceId <= FinishedFence; }

NTSTATUS
DxgkPagingWaitForFence(PDXGKRNL_ADAPTER a, ULONG PagingFenceId, ULONG TimeoutMs)
{
    if (DxgkPagingFenceCompleted(a, PagingFenceId))
        return STATUS_SUCCESS;
    return a->MiniportDeviceStopped ? STATUS_DEVICE_REMOVED : STATUS_IO_TIMEOUT;
}

BOOLEAN
DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a)
{
    a->KmdTransactionDepth = ++Transactions;
    a->KmdTransactionOwnerThread = PsGetCurrentThread();
    return TRUE;
}

VOID
DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(Transactions > 0);
    a->KmdTransactionDepth = --Transactions;
}

/* The miniport writes the tables, so no test reads their system memory */
PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
                                       MEMORY_CACHING_TYPE CacheType)
{
    static DECLSPEC_ALIGN(PAGE_SIZE) UCHAR Backing[TABLE_BYTES];

    HOST_CHECK(Bytes == sizeof(Backing));
    TablesAllocated++;
    return Backing;
}

VOID NTAPI MmFreeContiguousMemorySpecifyCache(PVOID BaseAddress, SIZE_T Bytes, MEMORY_CACHING_TYPE CacheType) { TablesFreed++; }

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

static VOID APIENTRY SetRoot(CONST HANDLE Context, CONST DXGKARG_SETROOTPAGETABLE *Arguments) { }
static SIZE_T APIENTRY RootSize(CONST HANDLE Context, DXGKARG_GETROOTPAGETABLESIZE *Arguments) { return TABLE_BYTES; }

static VOID
InitializeProcess(PDXGKRNL_PROCESS Process)
{
    HOST_CHECK(NT_SUCCESS(DxgkGpuVaCreateProcess(&Adapter, Process)));
    Process->hMiniportProcess = &Device;
    Process->GpuVaPageTableBudget = 1ULL << 40;
}

static VOID
Start(ULONGLONG Limit)
{
    ULONG Level;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&PagingProcess, sizeof(PagingProcess));
    RtlZeroMemory(&Client, sizeof(Client));
    RtlZeroMemory(&PagingDevice, sizeof(PagingDevice));
    RtlZeroMemory(&PagingContext, sizeof(PagingContext));
    SegmentLimit = Limit;
    TablesAllocated = TablesFreed = NextFence = FinishedFence = 0;
    CardIsLate = FALSE;
    ExInitializeFastMutex(&Adapter.RetiredBackingLock);
    BufferCount = Batches = FailBatch = StopBatch = Fallbacks = Updates64K = 0;
    CpuUpdates = GpuUpdates = WrongUpdates = UnflushedUpdates = 0;
    Segment.SegmentId = 1;
    Segment.Size = SEGMENT_SIZE;
    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION;
    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = (PVOID)&Device;
    Miniport.InitData.s.DxgkDdiGetRootPageTableSize = (PVOID)RootSize;
    Miniport.InitData.s.DxgkDdiSetRootPageTable = (PVOID)SetRoot;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Device;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.PageTableLevelsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableUpdateMode = UpdateMode;
    Adapter.GpuMmuCaps.PageTableLevelCount = 2;
    Segment.Flags.Use64KBPages = Dual;
    Adapter.GpuMmuCaps.DualPteSupported = Dual;
    Adapter.GpuMmuCaps.LeafPageTableSizeFor64KPagesInBytes = Dual ? TABLE_BYTES : 0;
    Adapter.GpuMmuCaps.VirtualAddressBitCount = LeafBits + ROOT_BITS + PAGE_SHIFT;
    for (Level = 0; Level < 2; Level++)
    {
        Adapter.PageTableLevels[Level].PageTableIndexBitCount = Level == 0 ? LeafBits : ROOT_BITS;
        Adapter.PageTableLevels[Level].PageTableSizeInBytes = TABLE_BYTES;
        Adapter.PageTableLevels[Level].PageTableAlignmentInBytes = TABLE_BYTES;
        Adapter.PageTableLevels[Level].PageTableSegmentId = 1;
        Adapter.PageTableLevels[Level].PagingProcessPageTableSegmentId = PagingSegmentId;
    }
    ExInitializeFastMutex(&Adapter.PageTablePoolLock);
    KeInitializeSpinLock(&Adapter.PagingBufferPoolLock);
    InitializeListHead(&Adapter.PagingBufferPoolList);
    PagingDevice.Adapter = &Adapter;
    PagingDevice.ProcessRecord = &PagingProcess;
    PagingDevice.hMiniportDevice = &Device;
    PagingDevice.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    PagingContext.Device = &PagingDevice;
    PagingContext.GpuMmuNodeKnown = TRUE;
    PagingContext.GpuMmuNode = TRUE;
    Adapter.PagingSystemDevice = &PagingDevice;
    Adapter.PagingSystemContext = &PagingContext;
    InitializeProcess(&PagingProcess);
    InitializeProcess(&Client);
    PagingProcess.PagingProcess = TRUE;
    PagingProcess.hMiniportProcess = &PagingHandle;
    HOST_CHECK(DxgkGpuVaInitializePageTablePool(&Adapter) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Adapter.PagingVirtualReady == 1 && RangeCount() == (UpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL) + PlacedTables, "the paging process is ready");
}

static NTSTATUS
Place(ULONG Count)
{
    NTSTATUS Status;
    ULONG Index;

    ExAcquireFastMutex(&Client.GpuVaLock);
    for (Index = 0; Index < Count; Index++)
        HOST_CHECK(GpuVaAllocPageTable(&Client, 0, Client.GpuVaPageTableCount * LEAF_COVERAGE, NULL, 0) != NULL);
    ExReleaseFastMutex(&Client.GpuVaLock);
    HOST_CHECK(DxgkBeginKmdTransaction(&Adapter));
    Status = DxgkGpuVaPlacePendingPageTables(&Adapter, &Client, &Device);
    DxgkEndKmdTransaction(&Adapter);
    return Status;
}

/* Every placed table has its own pages, inside a reserved range, and the paging process reaches exactly those pages */
static ULONG
CheckTables(VOID)
{
    static UCHAR Used[MAX_TABLES];
    PLIST_ENTRY Entry;
    ULONG Placed = 0, Wrong = 0, Index;

    RtlZeroMemory(Used, sizeof(Used));
    for (Entry = Client.GpuVaPageTableList.Flink; Entry != &Client.GpuVaPageTableList; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_PAGE_TABLE Table = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry);
        PDXGKRNL_GPUVA_PAGE_TABLE Leaf;
        const DXGK_PTE *Pte;
        BOOLEAN Inside = FALSE;

        if (Table->PlacementPending)
            continue;
        Placed++;
        for (Index = 0; Index < MAX_RANGES; Index++)
            Inside |= Table->SegmentOffset >= Ranges[Index].Offset && Table->SegmentOffset + TABLE_BYTES <= Ranges[Index].Offset + Ranges[Index].Size;
        ExAcquireFastMutex(&PagingProcess.GpuVaLock);
        Leaf = GpuVaGetLeafTable(&PagingProcess, Table->PagingVa, FALSE);
        ExReleaseFastMutex(&PagingProcess.GpuVaLock);
        Pte = Leaf != NULL ? &Leaf->Entries[GpuVaPteIndexFor(&Adapter, Table->PagingVa, 0)] : NULL;
        if (!Inside || Table->SegmentOffset % TABLE_BYTES != 0 || Used[Table->SegmentOffset / TABLE_BYTES]++ != 0 || Pte == NULL ||
            !Pte->Valid || Pte->Segment != 1 || Pte->PageAddress != Table->SegmentOffset >> PAGE_SHIFT)
        {
            Wrong++;
        }
    }
    HOST_CHECK_MSG(Wrong == 0, "%u of %u tables have no pages of their own", Wrong, Placed);
    HOST_CHECK_MSG(!PagingProcess.PageTableUpdatePending, "the paging process still waits for an update");
    return Placed;
}

static VOID
Stop(VOID)
{
    ExAcquireFastMutex(&Client.GpuVaLock);
    GpuVaFreePageTables(&Client);
    ExReleaseFastMutex(&Client.GpuVaLock);
    DxgkGpuVaReleasePageTablePool(&Adapter);
    HOST_CHECK_MSG(RangeCount() == 0, "%u ranges of the segment stay reserved", RangeCount());
    DxgkGpuVaDestroyProcess(&Adapter, &PagingProcess);
    DxgkGpuVaDestroyProcess(&Adapter, &Client);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%lld pool blocks are left", (long long)(HostPoolAllocations - HostPoolFrees));
    HOST_CHECK(Transactions == 0);
}

static VOID
TestPool(VOID)
{
    NTSTATUS Status;
    ULONG Placed, Ranges1;

    Start(SEGMENT_SIZE);
    Status = Place(1100);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "placing more tables than the first range holds returned %#x", Status);
    HOST_CHECK_MSG(CheckTables() == 1100, "all tables are placed");
    HOST_CHECK_MSG(Fallbacks == 0, "%u tables were offered to the CPU", Fallbacks);
    Status = Place(MAX_TABLES - 1100);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && CheckTables() == MAX_TABLES, "tables fill the segment: %#x", Status);
    HOST_CHECK_MSG(!NT_SUCCESS(Place(1)), "a full segment takes one more table");
    HOST_CHECK(CheckTables() == MAX_TABLES);
    Ranges1 = RangeCount();
    ExAcquireFastMutex(&Client.GpuVaLock);
    GpuVaFreePageTables(&Client);
    ExReleaseFastMutex(&Client.GpuVaLock);
    HOST_CHECK_MSG(Place(MAX_TABLES) == STATUS_SUCCESS && CheckTables() == MAX_TABLES, "freed tables make room for new ones");
    HOST_CHECK_MSG(RangeCount() == Ranges1, "the ranges are reused");
    Stop();

    /* Less is left in the segment than another range of the first size */
    Start(GPUVA_PAGE_TABLE_POOL_BYTES + (4ULL << 20));
    Status = Place(1024 + 64);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && CheckTables() == 1024 + 64, "the rest of the segment is used: %#x", Status);
    Stop();

    /* The update that maps the new range fails once: nothing of it stays, and the next attempt works */
    Start(SEGMENT_SIZE);
    HOST_CHECK(Place(1024) == STATUS_SUCCESS);
    FailBatch = Batches + 1;
    BatchStatus = STATUS_DEVICE_BUSY;
    Status = Place(1);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_BUSY, "a busy adapter is reported to the retry loop: %#x", Status);
    HOST_CHECK_MSG(RangeCount() == 1, "%u ranges are left after the failure", RangeCount());
    Placed = 0;
    HOST_CHECK_MSG(Place(0) == STATUS_SUCCESS && (Placed = CheckTables()) == 1025, "%u tables after the retry", Placed);
    Stop();

    /* The adapter stops while the pool grows */
    Start(SEGMENT_SIZE);
    HOST_CHECK(Place(1024) == STATUS_SUCCESS);
    StopBatch = Batches + 1;
    Status = Place(1);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && Batches >= StopBatch, "a stopped adapter places a table: %#x", Status);
    HOST_CHECK_MSG(RangeCount() == 0, "%u ranges stay reserved on a stopped adapter", RangeCount());
    Stop();
}

/* The paging process clears memory through 64 KB pages, also after the adapter lost its tables */
static VOID
TestWindow(VOID)
{
    D3DGPU_VIRTUAL_ADDRESS Va, Table;
    BOOLEAN Pages64;
    PDXGKRNL_GPUVA_PAGE_TABLE Leaf;
    ULONG Pass, Expected = Dual ? 1 : 0;
    ULONG Tables = UpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL ? 8 : 0;

    Start(SEGMENT_SIZE);
    if (UpdateMode == DXGK_PAGETABLEUPDATE_GPU_VIRTUAL)
        HOST_CHECK(Place(Tables) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Updates64K == 0, "the tables themselves are mapped with 64 KB pages");
    HOST_CHECK(DxgkGpuVaMapPagingScratch(&Adapter, 1, 0x4000000, NULL, 0x100000, &Va, &Table, &Pages64) == STATUS_SUCCESS);
    for (Pass = 0; Pass < 2; Pass++)
    {
        ExAcquireFastMutex(&PagingProcess.GpuVaLock);
        Leaf = GpuVaGetLeafTable(&PagingProcess, Va, FALSE);
        ExReleaseFastMutex(&PagingProcess.GpuVaLock);
        HOST_CHECK(Leaf != NULL && (Leaf->Table64K != NULL) == Dual && (Updates64K != 0) == Dual);
        HOST_CHECK(Pages64 == Dual && Table == (Dual ? Leaf->Table64K : Leaf)->PagingVa);
        HOST_CHECK(!Dual || (Leaf->Slots64K >> (Va % LEAF_COVERAGE / 0x10000) & 0xFFFF) == 0xFFFF);
        HOST_CHECK_MSG(CheckTables() == Tables && Updates64K >= Expected, "the page tables are reachable beside the window");
        Updates64K = 0;
        Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
        HOST_CHECK(DxgkGpuVaRestorePagingProcess(&Adapter) == STATUS_SUCCESS);
        Adapter.KmdExclusiveOwnerThread = NULL;
    }
    DxgkGpuVaUnmapPagingScratch(&Adapter, Va);
    Stop();
}

/* A leaf table with more than 512 entries has no 64 KB half, and a window can start at any of its entries */
static VOID
TestLargeLeaf(VOID)
{
    D3DGPU_VIRTUAL_ADDRESS Va[3], Table;
    PDXGKRNL_GPUVA_PAGE_TABLE Leaf;
    BOOLEAN Pages64;
    ULONG Index, Beyond = 0, Before = BadShifts;

    LeafBits = 13;
    Start(SEGMENT_SIZE);
    for (Index = 0; Index < RTL_NUMBER_OF(Va); Index++)
    {
        HOST_CHECK(DxgkGpuVaMapPagingScratch(&Adapter, 1, 0x4000000, NULL, DXGKP_GPU_LARGE_PAGE, &Va[Index], &Table, &Pages64) == STATUS_SUCCESS);
        ExAcquireFastMutex(&PagingProcess.GpuVaLock);
        Leaf = GpuVaGetLeafTable(&PagingProcess, Va[Index], FALSE);
        ExReleaseFastMutex(&PagingProcess.GpuVaLock);
        HOST_CHECK(Leaf != NULL && Leaf->EntryCount == 1UL << LeafBits && Leaf->Slots64K == 0 && Leaf->Table64K == NULL);
        HOST_CHECK_MSG(!Pages64 && Table == Leaf->PagingVa, "window %u is mapped by another table", Index);
        Beyond += GpuVaPteIndexFor(&Adapter, Va[Index], 0) >= DXGKP_GPU_PAGES_PER_LEAF;
    }
    HOST_CHECK_MSG(Beyond != 0, "every window starts in the first 512 entries");
    HOST_CHECK_MSG(BadShifts == Before, "%u shifts are wider than the value for %u windows beyond the first 512 entries", BadShifts - Before, Beyond);
    for (Index = 0; Index < RTL_NUMBER_OF(Va); Index++)
        DxgkGpuVaUnmapPagingScratch(&Adapter, Va[Index]);
    Stop();
    LeafBits = 9;
}

/* The card keeps translations of the paging process: a window that moves to other memory is written and flushed by the GPU */
static VOID
TestPagingTables(ULONG SegmentId)
{
    D3DGPU_VIRTUAL_ADDRESS Va[3], First, Table;
    BOOLEAN Pages64;
    ULONG Tables, Cpu, Gpu, Index, Pass;

    PagingSegmentId = SegmentId;
    Start(SEGMENT_SIZE);
    HOST_CHECK_MSG(CpuUpdates != 0 && GpuUpdates == 0 && WrongUpdates == 0, "%u tables in segment %u: %u of %u updates are wrong at the start",
                   PagingProcess.GpuVaPageTableCount, SegmentId, WrongUpdates, CpuUpdates + GpuUpdates);
    for (Pass = 0; Pass < 2; Pass++)
    {
        Cpu = CpuUpdates;
        Gpu = GpuUpdates;
        HOST_CHECK(DxgkGpuVaMapPagingScratch(&Adapter, 1, 0x4000000, NULL, 0x1000, &First, &Table, &Pages64) == STATUS_SUCCESS);
        HOST_CHECK_MSG(GpuUpdates > Gpu && CpuUpdates == Cpu, "mapping a window: %u GPU and %u CPU updates", GpuUpdates - Gpu, CpuUpdates - Cpu);
        HOST_CHECK_MSG(Table != 0, "the window names no page table");
        Gpu = GpuUpdates;
        DxgkGpuVaUnmapPagingScratch(&Adapter, First);
        HOST_CHECK_MSG(GpuUpdates > Gpu && CpuUpdates == Cpu, "unmapping it: %u GPU and %u CPU updates", GpuUpdates - Gpu, CpuUpdates - Cpu);

        /* The same address, other memory */
        Gpu = GpuUpdates;
        HOST_CHECK(DxgkGpuVaMapPagingScratch(&Adapter, 1, 0x5000000, NULL, 0x8000, &Va[0], &Table, &Pages64) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Va[0] == First && GpuUpdates > Gpu, "the address is used again with %u GPU updates", GpuUpdates - Gpu);

        /* These windows need tables that did not exist at the start */
        Tables = PagingProcess.GpuVaPageTableCount;
        for (Index = 1; Index < RTL_NUMBER_OF(Va); Index++)
            HOST_CHECK(DxgkGpuVaMapPagingScratch(&Adapter, 1, 0x6000000, NULL, 2 * LEAF_COVERAGE, &Va[Index], &Table, &Pages64) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Pass != 0 || PagingProcess.GpuVaPageTableCount > Tables, "no new table is needed");
        for (Index = 0; Index < RTL_NUMBER_OF(Va); Index++)
        {
            Cpu = CpuUpdates;
            DxgkGpuVaUnmapPagingScratch(&Adapter, Va[Index]);
            HOST_CHECK_MSG(CpuUpdates == Cpu, "window %u is unmapped with %u CPU updates", Index, CpuUpdates - Cpu);
        }
        HOST_CHECK_MSG(WrongUpdates == 0 && UnflushedUpdates == 0, "pass %u, segment %u: %u wrong and %u unflushed updates", Pass, SegmentId, WrongUpdates, UnflushedUpdates);
        HOST_CHECK(Place(8) == STATUS_SUCCESS && CheckTables() == 8 * (Pass + 1));

        /* A reset loses the tables, which are then initialized again */
        WrongUpdates = 0;
        Gpu = GpuUpdates;
        Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
        HOST_CHECK(DxgkGpuVaRestorePagingProcess(&Adapter) == STATUS_SUCCESS);
        Adapter.KmdExclusiveOwnerThread = NULL;
        HOST_CHECK_MSG(GpuUpdates == Gpu && WrongUpdates == 0, "after a reset: %u GPU updates, %u wrong", GpuUpdates - Gpu, WrongUpdates);
    }
    ExAcquireFastMutex(&PagingProcess.GpuVaLock);
    GpuVaFreePageTables(&PagingProcess);
    ExReleaseFastMutex(&PagingProcess.GpuVaLock);
    HOST_CHECK_MSG(PlacedTables == 0, "%u tables of the paging process keep their place", PlacedTables);
    Stop();
    PagingSegmentId = 0;
}

typedef enum _TABLES_END
{
    CardFinishes,
    CardFinishesFirst,
    NextLeaves,
    DriverStops,
    DriverStoppedFirst
} TABLES_END;

#define OLD_TABLES 4

/* The GPU may still write the page tables of a process that is gone */
static VOID
ProcessLeaves(PCSTR Name, ULONG Operations, ULONG FailedPacket, TABLES_END End)
{
    static DXGKRNL_PAGING_OP Ops[2 * PAGE_SIZE / 1024];
    static DXGKRNL_PROCESS Late;
    ULONGLONG Old[OLD_TABLES];
    PLIST_ENTRY Entry;
    ULONG Freed, Index, Shared = 0;
    BOOLEAN Held = TRUE;
    NTSTATUS Status;

    HOST_CHECK(Operations <= RTL_NUMBER_OF(Ops));
    Start(SEGMENT_SIZE);
    HOST_CHECK(Place(OLD_TABLES) == STATUS_SUCCESS && CheckTables() == OLD_TABLES);
    for (Entry = Client.GpuVaPageTableList.Flink, Index = 0; Index < OLD_TABLES; Entry = Entry->Flink, Index++)
        Old[Index] = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry)->SegmentOffset;
    RtlZeroMemory(Ops, sizeof(Ops));
    for (Index = 0; Index < Operations; Index++)
        Ops[Index].Type = DxgkPagingOpUpdatePageTable;
    CardIsLate = TRUE;
    FailBatch = FailedPacket != 0 ? Batches + FailedPacket : 0;
    BatchStatus = STATUS_NO_MEMORY;
    HOST_CHECK(DxgkBeginKmdTransaction(&Adapter));
    Status = GpuVaExecutePageTableBatch(&Adapter, NULL, Ops, Operations, NULL, &Client.PageTableFenceId, &Held);
    HOST_CHECK_MSG(Status == (FailedPacket != 0 ? STATUS_NO_MEMORY : STATUS_IO_TIMEOUT) && !Held, "%s: the update returns %#x", Name, Status);
    HOST_CHECK_MSG(NextFence != 0 && Client.PageTableFenceId == NextFence, "%s: fence %u of %u is noted", Name, Client.PageTableFenceId, NextFence);
    CardIsLate = FALSE;
    FailBatch = 0;
    Freed = TablesFreed;
    if (End == CardFinishesFirst)
        FinishedFence = NextFence;
    Adapter.MiniportDeviceStopped = End == DriverStoppedFirst;
    DxgkGpuVaDestroyProcess(&Adapter, &Client);
    HOST_CHECK(IsListEmpty(&Client.GpuVaPageTableList) && Client.GpuVaPageTableCount == 0 && Client.hRootPageTable == NULL);
    if (End == CardFinishesFirst || End == DriverStoppedFirst)
        HOST_CHECK_MSG(TablesFreed == Freed + OLD_TABLES, "%s: %u tables are freed", Name, TablesFreed - Freed);
    else
    {
        HOST_CHECK_MSG(TablesFreed == Freed, "%s: %u tables are freed while the GPU can write them", Name, TablesFreed - Freed);
        RtlZeroMemory(&Client, sizeof(Client));
        InitializeProcess(&Client);
        HOST_CHECK(Place(OLD_TABLES) == STATUS_SUCCESS && CheckTables() == OLD_TABLES);
        for (Entry = Client.GpuVaPageTableList.Flink; Entry != &Client.GpuVaPageTableList; Entry = Entry->Flink)
        {
            for (Index = 0; Index < OLD_TABLES; Index++)
                Shared += CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry)->SegmentOffset == Old[Index];
        }
        HOST_CHECK_MSG(Shared == 0, "%s: %u tables of the next process are where the GPU can still write", Name, Shared);
        HOST_CHECK_MSG(TablesFreed == Freed, "%s: %u tables are freed too early", Name, TablesFreed - Freed);
    }
    if (End == CardFinishes)
    {
        FinishedFence = NextFence;
        RtlZeroMemory(&Late, sizeof(Late));
        InitializeProcess(&Late);
        HOST_CHECK_MSG(TablesFreed == Freed + OLD_TABLES, "%s: %u tables are freed after the GPU is done", Name, TablesFreed - Freed);
        DxgkGpuVaDestroyProcess(&Adapter, &Late);
        HOST_CHECK(Place(OLD_TABLES) == STATUS_SUCCESS && CheckTables() == 2 * OLD_TABLES);
        for (Entry = Client.GpuVaPageTableList.Flink, Shared = 0; Entry != &Client.GpuVaPageTableList; Entry = Entry->Flink)
        {
            for (Index = 0; Index < OLD_TABLES; Index++)
                Shared += CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_PAGE_TABLE, PageTableListEntry)->SegmentOffset == Old[Index];
        }
        HOST_CHECK_MSG(Shared == OLD_TABLES, "%s: %u of the old places are used again", Name, Shared);
    }
    if (End == NextLeaves)
    {
        FinishedFence = NextFence;
        DxgkGpuVaDestroyProcess(&Adapter, &Client);
        HOST_CHECK_MSG(TablesFreed == Freed + 2 * OLD_TABLES, "%s: %u tables are freed when the next process leaves", Name, TablesFreed - Freed);
        HOST_CHECK(Adapter.RetiredPageTables.Next == NULL);
    }
    Adapter.MiniportDeviceStopped = TRUE;
    if (End == DriverStops)
    {
        DxgkGpuVaReleasePageTablePool(&Adapter);
        DxgkGpuVaReapRetiredPageTables(&Adapter, TRUE);
        HOST_CHECK_MSG(TablesFreed == Freed + OLD_TABLES, "%s: %u tables are freed after the stop", Name, TablesFreed - Freed);
    }
    if (End == DriverStoppedFirst || End == CardFinishesFirst || End == NextLeaves)
    {
        RtlZeroMemory(&Client, sizeof(Client));
        InitializeProcess(&Client);
    }
    Stop();
    HOST_CHECK_MSG(TablesFreed == TablesAllocated, "%s: %u of %u tables are freed", Name, TablesFreed, TablesAllocated);
}

int
main(void)
{
    ProcessLeaves("an update that is not done in time", 1, 0, CardFinishes);
    ProcessLeaves("an update that is done before its process leaves", 1, 0, CardFinishesFirst);
    ProcessLeaves("an update that is done before the next process leaves", 1, 0, NextLeaves);
    ProcessLeaves("an update that the driver stop ends", 1, 0, DriverStops);
    ProcessLeaves("a process that leaves after the driver stop", 1, 0, DriverStoppedFirst);
    ProcessLeaves("an update whose second packet is refused", 2, 2, CardFinishes);
    TestPool();
    TestWindow();
    TestLargeLeaf();
    TestPagingTables(0);
    TestPagingTables(1);
    Dual = TRUE;
    TestPool();
    TestWindow();
    TestLargeLeaf();
    TestPagingTables(0);
    TestPagingTables(1);
    UpdateMode = DXGK_PAGETABLEUPDATE_GPU_PHYSICAL;
    TestWindow();
    HOST_CHECK_MSG(BadShifts == 0, "%u shifts are wider than the value", BadShifts);
    return HOST_CHECK_DONE();
}
