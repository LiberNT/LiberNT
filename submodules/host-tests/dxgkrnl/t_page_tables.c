/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Page tables are cleared only where they are used, placed once, and updated without blocking the adapter
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

#define TABLE_BYTES 0x10000
#define INDEX_BITS 13
#define DIRTY 0xCC
#define POOL_VA 0x7000000ULL
#define PAGING_FENCE 7

typedef enum _PLACE
{
    PlacePool,
    PlaceLocal,
    PlaceUnseen,
    PlaceMapped,
    PlaceCount
} PLACE;

static DECLSPEC_ALIGN(16) UCHAR Backing[TABLE_BYTES], Local[TABLE_BYTES];
static DXGKRNL_SEGMENT Segment;
static DXGKRNL_ADAPTER Adapter;
static DXGKP_GPUVA_TABLE_POOL Pool;
static DXGKRNL_DEVICE PagingDevice;
static DXGKRNL_PROCESS Process;
static PDXGKRNL_GPUVA_PAGE_TABLE Shared;
static PLACE Place;
static ULONG Maps, Device;
static LONG Transactions, OuterTransactions, OtherFlushes, BlockedWaits, FlushOwners;
static BOOLEAN BackingClear, OtherWaits, PagingSupported;
static LONG Holds;
static ULONG IdleCalls, Releases, Batches, Waits, Updates, Flushes;
static BOOLEAN Retired, Unsignaled;
static NTSTATUS IdleStatus, BatchStatus;
static VOID (*HeldPoint)(VOID);
static VOID (*RacingPoint)(VOID);

static BOOLEAN
IsFilled(const UCHAR *Memory, UCHAR Value)
{
    ULONG i;

    for (i = 0; i < TABLE_BYTES; i++)
    {
        if (Memory[i] != Value)
            return FALSE;
    }
    return TRUE;
}

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
                                       MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(Bytes == TABLE_BYTES);
    RtlFillMemory(Backing, sizeof(Backing), DIRTY);
    return Backing;
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

BOOLEAN NTAPI RtlAreBitsClear(PRTL_BITMAP Bitmap, ULONG Index, ULONG Count) { return TRUE; }
VOID NTAPI RtlSetBits(PRTL_BITMAP Bitmap, ULONG Index, ULONG Count) { }

/* Placing a table asks this first, after it has picked the table and left the address lock */
BOOLEAN
DxgkGpuVaCoreTableNeedsCpuMapping(ULONG Mode, BOOLEAN PagingProcess)
{
    VOID (*Other)(VOID) = RacingPoint;

    RacingPoint = NULL;
    if (Other != NULL)
        Other();
    return PagingProcess;
}

NTSTATUS
DxgkVidMmPlaceLocalPageTable(PDXGKRNL_ADAPTER a, ULONG SegmentId, ULONG Size, ULONG Alignment, ULONGLONG OwnerCookie, BOOLEAN CpuAccess,
                             PULONGLONG OutSegmentOffset, PVOID *OutCpuVa, PDXGKVMM_HOST_APERTURE_RUN OutRun)
{
    if (Place != PlaceLocal && Place != PlaceUnseen)
        return STATUS_NOT_SUPPORTED;
    HOST_CHECK_MSG(IsFilled(Backing, DIRTY), "place %d: system memory that the GPU never reads is cleared", Place);
    RtlFillMemory(Local, sizeof(Local), DIRTY);
    *OutSegmentOffset = 0x200000;
    *OutCpuVa = Place == PlaceLocal ? Local : NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmMapPageTableSegment(PDXGKRNL_ADAPTER a, HANDLE MiniportDevice, ULONG SegmentId, PVOID KernelVa, ULONG Size, ULONG Alignment,
                             ULONGLONG OwnerCookie, PULONGLONG OutSegmentOffset, PMDL *OutMdl)
{
    static MDL Mdl;

    Maps++;
    BackingClear = IsFilled(KernelVa, 0);
    *OutSegmentOffset = 0x300000;
    *OutMdl = &Mdl;
    return STATUS_SUCCESS;
}

BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return TRUE; }

/* Stops a flush right after it has the mutex */
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return PagingSupported; }

DXGK_GPUVA_TABLE_SNAPSHOT
DxgkGpuVaCoreTableSnapshot(BOOLEAN PlacementPending, BOOLEAN InitialUpdatePending, BOOLEAN ResendSpan, BOOLEAN Dirty)
{
    if (PlacementPending)
        return DxgkGpuVaTableSnapshotAwaitPlacement;
    return InitialUpdatePending ? DxgkGpuVaTableSnapshotWhole : DxgkGpuVaTableSnapshotNone;
}

NTSTATUS
VidSchIdleAddressSpace(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p)
{
    VOID (*Other)(VOID) = HeldPoint;

    HOST_CHECK(a == &Adapter && p == &Process);
    IdleCalls++;
    if (!NT_SUCCESS(IdleStatus))
        return IdleStatus;
    Holds++;
    HeldPoint = NULL;
    if (Other != NULL)
        Other();
    return STATUS_SUCCESS;
}

VOID
VidSchReleaseAddressSpace(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p)
{
    HOST_CHECK(a == &Adapter && p == &Process && FlushOwners == 0);
    Releases++;
    Holds--;
}

ULONG DxgkpPagingNode(PDXGKRNL_ADAPTER a, ULONG RequestedNode) { return RequestedNode; }
VOID VidSchOpenAddressSpaceEngine(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, ULONG NodeOrdinal) { HOST_CHECK(Holds == 1); }
ULONG DxgkGpuVaCoreTableUpdateMode(ULONG Mode, BOOLEAN HasPagingVa, BOOLEAN PagingProcessInit) { return DXGK_PAGETABLEUPDATE_CPU_VIRTUAL; }
DXGK_GPUVA_64KB_ENTRIES DxgkGpuVaCore64KBEntries(BOOLEAN DualPte, ULONG Level, BOOLEAN Repeat) { return DxgkGpuVa64KBEntriesNone; }

BOOLEAN
DxgkGpuVaCoreNextWriteRun(const ULONGLONG *Entries, const ULONGLONG *Entries64KB, ULONG Count, BOOLEAN ZeroFilled, PULONG Cursor,
                          PULONG RunLength)
{
    HOST_CHECK(ZeroFilled);
    return FALSE;
}

NTSTATUS
DxgkPagingExecuteBatch(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, CONST DXGKRNL_PAGING_OP *Operations, ULONG OperationCount,
                       PDXGKVMM_ALLOCATION const *References, UINT ReferenceCount, D3DKMT_HANDLE SyncObject, ULONG64 FenceValue,
                       PDXGKRNL_DEVICE SignalDevice, PULONG OutFenceId, PBOOLEAN OutQueued)
{
    ULONG i;

    HOST_CHECK_MSG(Holds == 1 && Releases == 0, "the update runs with %d holds of the address space", Holds);
    Batches++;
    for (i = 0; i < OperationCount; i++)
    {
        Updates += Operations[i].Type == DxgkPagingOpUpdatePageTable;
        Flushes += Operations[i].Type == DxgkPagingOpFlushTlb;
    }
    *OutFenceId = PAGING_FENCE;
    if (OutQueued != NULL)
        *OutQueued = NT_SUCCESS(BatchStatus) && !Unsignaled;
    return BatchStatus;
}

NTSTATUS
DxgkPagingWaitForFence(PDXGKRNL_ADAPTER a, ULONG PagingFenceId, ULONG TimeoutMs)
{
    HOST_CHECK(PagingFenceId == PAGING_FENCE);
    HOST_CHECK_MSG(Holds == 1 && Releases == 0, "the address space resumed before the update retired");
    Waits++;
    Retired = TRUE;
    return STATUS_SUCCESS;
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
    if (Transactions == 0)
        a->KmdTransactionOwnerThread = NULL;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Process.PageTableFlushMutex && FlushOwners == 0);
    if (OtherFlushes > 0)
    {
        if (Timeout != NULL)
            return STATUS_TIMEOUT;
        BlockedWaits++;
        HOST_CHECK_MSG(Transactions == 2 * OuterTransactions, "a flush waits for another one and keeps every driver call of the adapter out");
        OtherFlushes--;
    }
    FlushOwners = 1;
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &Process.PageTableFlushMutex && FlushOwners == 1);
    FlushOwners = 0;
    return 0;
}

static PDXGKRNL_GPUVA_PAGE_TABLE
Create(ULONG SegmentId, PLACE Where)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table;
    ULONG i;

    RtlZeroMemory(&Process, sizeof(Process));
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Adapter.PageTableLevelsValid = TRUE;
    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableLevelCount = 1;
    Adapter.PageTableLevels[0].PageTableIndexBitCount = INDEX_BITS;
    Adapter.PageTableLevels[0].PageTableSizeInBytes = TABLE_BYTES;
    Adapter.PageTableLevels[0].PageTableSegmentId = SegmentId;
    Adapter.PagingSystemDevice = &PagingDevice;
    Pool.Size = 1024 * PAGE_SIZE;
    Pool.PagingVa = POOL_VA;
    Pool.Bitmap.SizeOfBitMap = 1024;
    Adapter.PageTablePools = Where == PlacePool ? &Pool : NULL;
    Adapter.PageTablePoolSegmentId = 1;
    Process.Adapter = &Adapter;
    Process.GpuVaPageTableBudget = 1ULL << 30;
    InitializeListHead(&Process.GpuVaPageTableList);
    InitializeListHead(&Process.GpuVaChangedTableList);
    ExInitializeFastMutex(&Process.GpuVaLock);
    ExInitializeFastMutex(&Adapter.PageTablePoolLock);
    Place = Where;
    Maps = 0;
    ExAcquireFastMutex(&Process.GpuVaLock);
    Table = GpuVaAllocPageTable(&Process, 0, 0, NULL, 0);
    ExReleaseFastMutex(&Process.GpuVaLock);
    HOST_CHECK(Table != NULL && Table->EntryCount == 1 << INDEX_BITS);
    for (i = 0; i < Table->EntryCount; i++)
        HOST_CHECK_MSG(GpuVaRawEntry(Table, i) == 0, "entry %u of a new table in segment %u", i, SegmentId);
    return Table;
}

static VOID
Delete(PDXGKRNL_GPUVA_PAGE_TABLE Table)
{
    ExFreePoolWithTag(Table->Entries, TAG_DXGK_GPUVA_PT);
    ExFreePoolWithTag(Table, TAG_DXGK_GPUVA_PT);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    HOST_CHECK(Transactions == 0 && FlushOwners == 0);
}

static VOID
TestClear(VOID)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table;
    PLACE Where;
    ULONG i;

    Table = Create(0, PlacePool);
    HOST_CHECK(!Table->PlacementPending && IsFilled(Table->KernelVa, 0));
    Delete(Table);

    for (Where = PlacePool; Where < PlaceCount; Where++)
    {
        Table = Create(1, Where);
        HOST_CHECK(Table->PlacementPending);
        HOST_CHECK_MSG(IsFilled(Backing, DIRTY), "place %d: system memory is cleared under the address lock", Where);
        HOST_CHECK(DxgkGpuVaPlacePendingPageTables(&Adapter, &Process, &Device) == STATUS_SUCCESS && !Table->PlacementPending);
        for (i = 0; i < Table->EntryCount; i++)
            HOST_CHECK_MSG(GpuVaRawEntry(Table, i) == 0, "place %d: entry %u reads %#llx", Where, i, GpuVaRawEntry(Table, i));
        if (Where == PlacePool)
        {
            HOST_CHECK(Table->PagingVa == POOL_VA && Maps == 0);
            HOST_CHECK_MSG(IsFilled(Backing, DIRTY), "system memory that the GPU never reads is cleared");
        }
        else if (Where == PlaceLocal)
        {
            HOST_CHECK(Table->KernelVa == Local && Table->ShadowVa == Backing && IsFilled(Local, 0));
            HOST_CHECK_MSG(IsFilled(Backing, DIRTY), "system memory of a local table is cleared");
        }
        else if (Where == PlaceUnseen)
        {
            HOST_CHECK(Table->KernelVa == Backing && Maps == 0);
            HOST_CHECK_MSG(IsFilled(Backing, DIRTY), "system memory of a table that only the GPU writes is cleared");
        }
        else
        {
            HOST_CHECK_MSG(Maps == 1 && BackingClear, "the table is clear when it is mapped");
        }
        Delete(Table);
    }
}

/* A flush of another thread: it needs the flush mutex, places the table and writes an entry */
static VOID
OtherFlush(VOID)
{
    OtherWaits = FlushOwners != 0;
    if (OtherWaits)
        return;
    FlushOwners = 1;
    HOST_CHECK(DxgkGpuVaPlacePendingPageTables(&Adapter, &Process, &Device) == STATUS_SUCCESS);
    ((PULONGLONG)Shared->KernelVa)[3] = 0x1234;
    FlushOwners = 0;
}

static VOID
TestContextCreation(VOID)
{
    static DXGKRNL_MINIPORT_CONTEXT Miniport;

    Shared = Create(1, PlaceMapped);
    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION;
    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = (PVOID)&Device;
    Miniport.InitData.s.DxgkDdiGetRootPageTableSize = (PVOID)&Device;
    Miniport.InitData.s.DxgkDdiSetRootPageTable = (PVOID)&Device;
    Adapter.MiniportContext = &Miniport;
    Process.hMiniportProcess = &Device;
    Process.hRootPageTable = Shared;
    Process.RootPageTableEntries = Shared->EntryCount;
    Process.RootPageTableProgrammed = TRUE;
    RacingPoint = OtherFlush;
    HOST_CHECK(DxgkGpuVaPreparePageTable(&Adapter, &Process, &Device) == STATUS_SUCCESS);
    if (OtherWaits)
        OtherFlush();
    HOST_CHECK_MSG(Maps == 1, "a table is placed %u times while another thread updates it", Maps);
    HOST_CHECK_MSG(((PULONGLONG)Shared->KernelVa)[3] == 0x1234, "the entry written by the other flush is gone");
    Delete(Shared);
}

static VOID
TestContention(VOID)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table = Create(1, PlaceMapped);
    LONG Others;

    for (OuterTransactions = 0; OuterTransactions <= 1; OuterTransactions++)
    {
        for (Others = 0; Others <= 3; Others++)
        {
            if (OuterTransactions)
                DxgkBeginKmdTransaction(&Adapter);
            OtherFlushes = Others;
            BlockedWaits = 0;
            HOST_CHECK(DxgkpGpuVaFlushPageTableUpdatesOnce(&Process, NULL, NULL) == STATUS_NOT_SUPPORTED);
            HOST_CHECK_MSG(Transactions == OuterTransactions, "%d transactions are left, expected %d", Transactions, OuterTransactions);
            HOST_CHECK_MSG(BlockedWaits == (OuterTransactions ? Others != 0 : Others), "%d waits for %d other flushes", BlockedWaits, Others);
            HOST_CHECK(FlushOwners == 0);
            OtherFlushes = 0;
            if (OuterTransactions)
                DxgkEndKmdTransaction(&Adapter);
        }
    }
    OuterTransactions = 0;
    Delete(Table);
}

static VOID
OtherAllocation(VOID)
{
    ExAcquireFastMutex(&Process.GpuVaLock);
    Shared = GpuVaAllocPageTable(&Process, 0, 1ULL << 40, NULL, 0);
    ExReleaseFastMutex(&Process.GpuVaLock);
    HOST_CHECK(Shared != NULL && Shared->PlacementPending);
}

static VOID
TestAddressSpaceHold(BOOLEAN NeedsIdle, BOOLEAN Restart, NTSTATUS Idle)
{
    static DXGKRNL_DEVICE Owned;
    PDXGKRNL_GPUVA_PAGE_TABLE Table = Create(1, PlaceMapped);
    NTSTATUS Expected = NeedsIdle ? Idle : STATUS_SUCCESS;
    NTSTATUS Status;

    Owned.ProcessRecord = &Process;
    Owned.Adapter = &Adapter;
    Owned.hMiniportDevice = &Device;
    Adapter.GpuMmuCaps.PageTableUpdateRequireAddressSpaceIdle = NeedsIdle;
    Process.PageTableUpdatePending = TRUE;
    PagingSupported = TRUE;
    IdleStatus = Idle;
    IdleCalls = 0;
    Holds = 0;
    Shared = NULL;
    HeldPoint = Restart ? OtherAllocation : NULL;
    Status = DxgkpGpuVaFlushPageTableUpdatesOnce(&Process, &Owned, NULL);
    HOST_CHECK(HeldPoint == NULL);
    HOST_CHECK_MSG(Status == (NT_SUCCESS(Expected) ? STATUS_DATA_ERROR : Expected), "the flush returned %#x", Status);
    HOST_CHECK_MSG(Holds == 0, "%d holds of the address space are left (restart %d)", Holds, Restart);
    HOST_CHECK_MSG(IdleCalls == (ULONG)NeedsIdle, "the address space is held %u times in one flush", IdleCalls);
    HOST_CHECK_MSG(!Restart || (Shared != NULL && !Shared->PlacementPending), "the flush started over and placed the new table");
    PagingSupported = FALSE;
    Adapter.GpuMmuCaps.PageTableUpdateRequireAddressSpaceIdle = FALSE;
    if (Shared != NULL)
    {
        ExFreePoolWithTag(Shared->Entries, TAG_DXGK_GPUVA_PT);
        ExFreePoolWithTag(Shared, TAG_DXGK_GPUVA_PT);
    }
    Delete(Table);
}

static VOID
TestCompletedUpdate(BOOLEAN Restart, BOOLEAN Queued)
{
    static DXGKRNL_DEVICE Owned;
    static volatile LONG64 Counter;
    DXGK_GPUVA_FLUSH_SIGNAL Signal = { &Owned, 1, &Counter, 0 };
    PDXGKRNL_GPUVA_PAGE_TABLE Table = Create(1, PlaceMapped);
    NTSTATUS Status;

    Owned.ProcessRecord = &Process;
    Owned.Adapter = &Adapter;
    Owned.hMiniportDevice = &Device;
    Adapter.GpuMmuCaps.PageTableUpdateRequireAddressSpaceIdle = TRUE;
    Process.PageTableUpdatePending = TRUE;
    Process.PageTableUpdateEnd = PAGE_SIZE;
    PagingSupported = TRUE;
    IdleStatus = STATUS_SUCCESS;
    Counter = 0;
    IdleCalls = Releases = Batches = Waits = Updates = Flushes = 0;
    Holds = 0;
    Retired = FALSE;
    Shared = NULL;
    HeldPoint = Restart ? OtherAllocation : NULL;
    Status = DxgkpGpuVaFlushPageTableUpdatesOnce(&Process, &Owned, Queued ? &Signal : NULL);
    HOST_CHECK(HeldPoint == NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the update returned %#x", Status);
    HOST_CHECK_MSG(Updates == 1 + (ULONG)Restart && Batches == Updates && Flushes == Batches, "%u packets, %u tables, %u TLB flushes", Batches, Updates, Flushes);
    HOST_CHECK_MSG(IdleCalls == 1, "the address space is held %u times in one update", IdleCalls);
    HOST_CHECK_MSG(Retired && Waits == 1, "the update waited %u times for its fence", Waits);
    HOST_CHECK_MSG(Releases == 1 && Holds == 0, "%u releases, %d holds left (restart %d)", Releases, Holds, Restart);
    HOST_CHECK(Counter == Queued && Signal.FenceValue == (ULONGLONG)Queued);
    HOST_CHECK(!Process.PageTableUpdatePending && !Table->InitialUpdatePending && Process.GpuVaChangedTableCount == 0);
    HOST_CHECK(!Restart || (Shared != NULL && !Shared->PlacementPending && !Shared->InitialUpdatePending));
    PagingSupported = FALSE;
    Adapter.GpuMmuCaps.PageTableUpdateRequireAddressSpaceIdle = FALSE;
    if (Shared != NULL)
    {
        ExFreePoolWithTag(Shared->Entries, TAG_DXGK_GPUVA_PT);
        ExFreePoolWithTag(Shared, TAG_DXGK_GPUVA_PT);
    }
    Delete(Table);
}

/* The update needed several packets: the last ones wrote nothing and so signal nothing, or failed after the first ones were queued */
static VOID
TestPartlyQueuedUpdate(NTSTATUS Result)
{
    static DXGKRNL_DEVICE Owned;
    static volatile LONG64 Counter;
    DXGK_GPUVA_FLUSH_SIGNAL Signal = { &Owned, 1, &Counter, 0 };
    PDXGKRNL_GPUVA_PAGE_TABLE Table = Create(1, PlaceMapped);
    NTSTATUS Status;

    Owned.ProcessRecord = &Process;
    Owned.Adapter = &Adapter;
    Owned.hMiniportDevice = &Device;
    Adapter.GpuMmuCaps.PageTableUpdateRequireAddressSpaceIdle = TRUE;
    Process.PageTableUpdatePending = TRUE;
    Process.PageTableUpdateEnd = PAGE_SIZE;
    PagingSupported = Unsignaled = TRUE;
    IdleStatus = STATUS_SUCCESS;
    BatchStatus = Result;
    IdleCalls = Releases = Batches = Waits = Updates = Flushes = 0;
    Holds = 0;
    Retired = FALSE;
    Status = DxgkpGpuVaFlushPageTableUpdatesOnce(&Process, &Owned, &Signal);
    HOST_CHECK_MSG(Status == Result, "the update returned %#x, not %#x", Status, Result);
    HOST_CHECK_MSG(Retired && Waits == 1, "the update %#x waited %u times for the packets that were queued", Result, Waits);
    HOST_CHECK_MSG(Counter == 0 && Signal.FenceValue == 0, "the update %#x promises fence value %u, which nothing signals", Result, (unsigned)Signal.FenceValue);
    HOST_CHECK(Releases == 1 && Holds == 0 && Process.PageTableFenceId == 0);
    HOST_CHECK_MSG(Process.PageTableUpdatePending == !NT_SUCCESS(Result) && Table->InitialUpdatePending == !NT_SUCCESS(Result),
                   "the table of the update %#x is %ssent again", Result, Table->InitialUpdatePending ? "" : "not ");
    PagingSupported = Unsignaled = FALSE;
    BatchStatus = STATUS_SUCCESS;
    Process.PageTableUpdatePending = FALSE;
    Adapter.GpuMmuCaps.PageTableUpdateRequireAddressSpaceIdle = FALSE;
    Delete(Table);
}

int
main(void)
{
    TestClear();
    TestContextCreation();
    TestContention();
    TestAddressSpaceHold(FALSE, FALSE, STATUS_SUCCESS);
    TestAddressSpaceHold(TRUE, FALSE, STATUS_SUCCESS);
    TestAddressSpaceHold(TRUE, FALSE, STATUS_DELETE_PENDING);
    TestAddressSpaceHold(TRUE, TRUE, STATUS_SUCCESS);
    TestCompletedUpdate(FALSE, FALSE);
    TestCompletedUpdate(TRUE, FALSE);
    TestCompletedUpdate(FALSE, TRUE);
    TestCompletedUpdate(TRUE, TRUE);
    TestPartlyQueuedUpdate(STATUS_SUCCESS);
    TestPartlyQueuedUpdate(STATUS_INVALID_PARAMETER);
    return HOST_CHECK_DONE();
}
