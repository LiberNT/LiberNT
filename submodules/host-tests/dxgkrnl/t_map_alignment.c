/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check GPU address placement, alignment and conflicts with existing ranges
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

VOID
DxgkSyncDetachProcessFenceStorage(PDXGKRNL_PROCESS Process)
{
    HOST_CHECK(IsListEmpty(&Process->FenceStoragePageList));
}

#define LEVELS 4
#define INDEX_BITS 9
#define TABLES 64
#define WINDOW_START 0x200000000ULL
#define WINDOW_LAST 0x2FFFFFFFFULL
#define UNIT 0x10000ULL

static DECLSPEC_ALIGN(4096) UCHAR Tables[TABLES][PAGE_SIZE];
static ULONG TablesUsed;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process;
static DXGKVMM_ALLOCATION Allocation;
static LONG References;

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
                                       MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(Bytes == PAGE_SIZE && TablesUsed < TABLES);
    return Tables[TablesUsed++];
}

VOID NTAPI
MmFreeContiguousMemorySpecifyCache(PVOID Base, SIZE_T Bytes, MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(Bytes == PAGE_SIZE && (ULONG_PTR)Base - (ULONG_PTR)Tables < TablesUsed * PAGE_SIZE);
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

NTSTATUS
DxgkVidMmAcquireGpuVaBindingReferences(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, PDXGKVMM_ALLOCATION *Logical, PDXGKVMM_ALLOCATION *Backing)
{
    HOST_CHECK(a == &Adapter && p == &Process);
    References += 2;
    *Logical = *Backing = &Allocation;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { References--; }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION a) { References--; }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }

static VOID
Start(VOID)
{
    ULONG i;

    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Tables, sizeof(Tables));
    TablesUsed = 0;
    Adapter.PageTableLevelsValid = TRUE;
    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    Adapter.GpuMmuCaps.PageTableLevelCount = LEVELS;
    Adapter.GpuMmuCaps.VirtualAddressBitCount = 48;
    for (i = 0; i < LEVELS; i++)
    {
        Adapter.PageTableLevels[i].PageTableIndexBitCount = INDEX_BITS;
        Adapter.PageTableLevels[i].PageTableSizeInBytes = PAGE_SIZE;
    }
    Process.Adapter = &Adapter;
    Process.GpuVaPageTableBudget = 1ULL << 30;
    InitializeListHead(&Process.GpuVaPinList);
    InitializeListHead(&Process.FenceStoragePageList);
    InitializeListHead(&Process.GpuVaPageTableList);
    InitializeListHead(&Process.GpuVaChangedTableList);
    ExInitializeFastMutex(&Process.GpuVaLock);
    ExInitializeFastMutex(&Adapter.RetiredBackingLock);
    GpuVaInitializeRanges(&Process);
}

static NTSTATUS
Map(ULONG Alignment, ULONGLONG Size, D3DGPU_VIRTUAL_ADDRESS Base, D3DGPU_VIRTUAL_ADDRESS Last, D3DGPU_VIRTUAL_ADDRESS *Address)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = { 0 };

    Protection.Write = 1;
    RtlZeroMemory(&Allocation, sizeof(Allocation));
    Allocation.Adapter = &Adapter;
    Allocation.Alignment = Alignment;
    Allocation.Size = Size;
    Allocation.SystemMemory = (PVOID)(ULONG_PTR)0x40000000;
    *Address = 0;
    return DxgkGpuVaMap(&Adapter, &Process, &Allocation, 1, 0, Base, WINDOW_START, Last, Size, Protection, 0, 0, Address);
}

static VOID
TestAlignment(ULONG Alignment)
{
    const ULONGLONG Expected = max((ULONGLONG)Alignment, UNIT);
    D3DGPU_VIRTUAL_ADDRESS First, Second, Third, Fourth;

    Start();
    HOST_CHECK(Map(PAGE_SIZE, UNIT, 0, WINDOW_LAST, &First) == STATUS_SUCCESS);
    HOST_CHECK(First == WINDOW_START);
    HOST_CHECK(Map(Alignment, 3 * UNIT, 0, WINDOW_LAST, &Second) == STATUS_SUCCESS);
    HOST_CHECK_MSG((Second & (Expected - 1)) == 0, "an allocation with alignment %#x is mapped at %#llx", Alignment, Second);
    HOST_CHECK_MSG(Second == GpuVaAlignUp(First + UNIT, Expected), "alignment %#x: %#llx is not the first fit", Alignment, Second);
    HOST_CHECK(Map(PAGE_SIZE, UNIT, 0, WINDOW_LAST, &Third) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Third == (Second == First + UNIT ? Second + 3 * UNIT : First + UNIT), "alignment %#x: the next mapping is at %#llx", Alignment, Third);
    HOST_CHECK(Map(Alignment, PAGE_SIZE, WINDOW_LAST + 1 + PAGE_SIZE, 0, &Fourth) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Fourth == WINDOW_LAST + 1 + PAGE_SIZE, "alignment %#x: an address chosen by the caller became %#llx", Alignment, Fourth);
    HOST_CHECK(Process.GpuVaRangeCount == 4 && Process.GpuVaTotalMapped == 5 * UNIT + PAGE_SIZE);
}

static VOID
TestWindow(VOID)
{
    D3DGPU_VIRTUAL_ADDRESS First, Second;

    Start();
    HOST_CHECK(Map(PAGE_SIZE, UNIT, 0, WINDOW_LAST, &First) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Map(4 * UNIT, UNIT, 0, WINDOW_START + 4 * UNIT - 1, &Second) == STATUS_NO_MEMORY, "mapped at %#llx, no aligned address is in the window", Second);
    HOST_CHECK(Process.GpuVaRangeCount == 1 && Process.GpuVaTotalMapped == UNIT && References == 2);
    HOST_CHECK(Map(4 * UNIT, UNIT, 0, WINDOW_START + 5 * UNIT - 1, &Second) == STATUS_SUCCESS);
    HOST_CHECK(Second == WINDOW_START + 4 * UNIT);
}

static NTSTATUS
Reserve(D3DGPU_VIRTUAL_ADDRESS Base, D3DGPU_VIRTUAL_ADDRESS Min, D3DGPU_VIRTUAL_ADDRESS Max, D3DGPU_VIRTUAL_ADDRESS *Address)
{
    return DxgkGpuVaReserve(&Process, Base, Min, Max, UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, Address);
}

static VOID
TestFixedBase(VOID)
{
    const D3DGPU_VIRTUAL_ADDRESS Base = UNIT, Fixed = 0x100000000ULL;
    D3DGPU_VIRTUAL_ADDRESS First, Second, Address;
    PDXGKRNL_GPUVA_RANGE Range;
    static DECLSPEC_ALIGN(4096) UCHAR Fence[PAGE_SIZE];

    Start();
    HOST_CHECK(Reserve(0, 0, 0, &First) == STATUS_SUCCESS && First == Base);
    HOST_CHECK(Reserve(0, 0, 0, &Second) == STATUS_SUCCESS && Second == Base + UNIT);
    HOST_CHECK(Reserve(0, 0, 2 * UNIT, &Address) == STATUS_NO_MEMORY && Address == 0);
    HOST_CHECK(Reserve(Fixed, 0, 0, &Address) == STATUS_SUCCESS && Address == Fixed);
    HOST_CHECK(Reserve(Base, 0, 0, &Address) == STATUS_CONFLICTING_ADDRESSES && Address == 0);
    HOST_CHECK(Process.GpuVaRangeCount == 3 && Process.GpuVaTotalReserved == 3 * UNIT && Process.GpuVaTotalMapped == 0);
    HOST_CHECK(DxgkGpuVaFree(&Process, First, UNIT) == STATUS_SUCCESS);
    HOST_CHECK(Reserve(Base, UNIT, 2 * UNIT, &Address) == STATUS_SUCCESS && Address == Base);
    HOST_CHECK(DxgkGpuVaFree(&Process, Second, UNIT) == STATUS_SUCCESS);
    HOST_CHECK(DxgkGpuVaFree(&Process, Base, UNIT) == STATUS_SUCCESS);
    HOST_CHECK(DxgkGpuVaFree(&Process, Fixed, UNIT) == STATUS_SUCCESS);
    HOST_CHECK(Process.GpuVaRangeCount == 0 && Process.GpuVaTotalReserved == 0);

    HOST_CHECK(DxgkGpuVaMapFencePage(&Adapter, &Process, Fence, &First) == STATUS_SUCCESS && First == Base);
    HOST_CHECK(Reserve(Base, 0, 0, &Address) == STATUS_CONFLICTING_ADDRESSES && Address == 0);
    HOST_CHECK(Process.GpuVaRangeCount == 1 && Process.GpuVaTotalReserved == PAGE_SIZE && Process.GpuVaTotalMapped == PAGE_SIZE);
    ExAcquireFastMutex(&Process.GpuVaLock);
    Range = GpuVaFindOverlapping(&Process, Base, UNIT);
    HOST_CHECK(Range != NULL && Range->Protection.SystemUseOnly && Range->State == GpuVaStateMapped);
    ExReleaseFastMutex(&Process.GpuVaLock);
    DxgkGpuVaDestroyProcess(&Adapter, &Process);
}

int
main(void)
{
    static const ULONG Alignments[] = { PAGE_SIZE, 0x10000, 0x20000, 0x40000, 0x200000, 0x400000 };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Alignments); i++)
    {
        TestAlignment(Alignments[i]);
        DxgkGpuVaDestroyProcess(&Adapter, &Process);
    }
    TestWindow();
    DxgkGpuVaDestroyProcess(&Adapter, &Process);
    TestFixedBase();
    HOST_CHECK(References == 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
