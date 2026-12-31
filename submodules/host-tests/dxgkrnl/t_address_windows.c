/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPU addresses without a bound leave the bounded address windows of the drivers free
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

#define LEVELS 4
#define INDEX_BITS 9
#define TABLES 4096
#define KB 1024ULL
#define MB (1024ULL * KB)
#define GB (1024ULL * MB)
#define UNIT (64 * KB)
#define CONTEXT_PAGES 21
#define DRIVER_WINDOW (2 * MB)
#define BLOCK (64 * MB)
#define BLOCKS 70

static DECLSPEC_ALIGN(4096) UCHAR Tables[TABLES][PAGE_SIZE];
static DECLSPEC_ALIGN(4096) UCHAR FencePage[PAGE_SIZE];
static ULONG TablesUsed;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process, Second;
static DXGKVMM_ALLOCATION Context;

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary,
                                       MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(Bytes == PAGE_SIZE && TablesUsed < TABLES);
    return Tables[TablesUsed++];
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
    HOST_CHECK(a == &Adapter);
    *Logical = *Backing = &Context;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION a) { }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }

static VOID
StartProcess(PDXGKRNL_PROCESS Target)
{
    RtlZeroMemory(Target, sizeof(*Target));
    Target->Adapter = &Adapter;
    Target->GpuVaPageTableBudget = 1ULL << 30;
    InitializeListHead(&Target->GpuVaPinList);
    InitializeListHead(&Target->GpuVaPageTableList);
    InitializeListHead(&Target->GpuVaChangedTableList);
    ExInitializeFastMutex(&Target->GpuVaLock);
    GpuVaInitializeRanges(Target);
}

static VOID
StartAdapter(ULONG AddressBits)
{
    ULONG i;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Tables, sizeof(Tables));
    TablesUsed = 0;
    SharedUserData->NumberOfPhysicalPages = 8 * GB / PAGE_SIZE;
    Adapter.PageTableLevelsValid = TRUE;
    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    Adapter.GpuMmuCaps.PageTableLevelCount = LEVELS;
    Adapter.GpuMmuCaps.VirtualAddressBitCount = AddressBits;
    for (i = 0; i < LEVELS; i++)
    {
        Adapter.PageTableLevels[i].PageTableIndexBitCount = INDEX_BITS;
        Adapter.PageTableLevels[i].PageTableSizeInBytes = PAGE_SIZE;
    }
    RtlZeroMemory(&Context, sizeof(Context));
    Context.Adapter = &Adapter;
    Context.ContextAllocation = TRUE;
    Context.Alignment = PAGE_SIZE;
    Context.Size = CONTEXT_PAGES * PAGE_SIZE;
    Context.SystemMemory = (PVOID)(ULONG_PTR)0x40000000;
    StartProcess(&Process);
    StartProcess(&Second);
}

static NTSTATUS
MapContext(PDXGKRNL_PROCESS Target, ULONGLONG Maximum, D3DGPU_VIRTUAL_ADDRESS *Address)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = { 0 };

    Protection.Write = 1;
    return DxgkGpuVaMap(&Adapter, Target, &Context, 1, 0, 0, 0, Maximum, Context.Size, Protection, 0, 0, Address);
}

static NTSTATUS
Reserve(PDXGKRNL_PROCESS Target, ULONGLONG Base, ULONGLONG Minimum, ULONGLONG Maximum, ULONGLONG Size, D3DGPU_VIRTUAL_ADDRESS *Address)
{
    return DxgkGpuVaReserve(Target, Base, Minimum, Maximum, Size, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, Address);
}

/* A program that uses more than 4 GB, on a driver with context allocations below 2 MB and a user part that needs
 * addresses from 4 GB to 8 GB. */
static VOID
TestBoundedWindows(ULONGLONG Window, ULONG Contexts)
{
    D3DGPU_VIRTUAL_ADDRESS Address, Fence, Highest = 0;
    NTSTATUS Status;
    ULONG i;

    StartAdapter(48);
    Status = MapContext(&Process, Window, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address + Context.Size <= Window, "the first context: %#x at %#llx", Status, Address);
    Status = DxgkGpuVaMapFencePage(&Adapter, &Process, FencePage, &Fence);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Fence >= Window, "the fence page: %#x at %#llx", Status, Fence);
    Status = Reserve(&Process, 4 * GB, 0, 0, UNIT, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address == 4 * GB, "the fixed block at 4 GB: %#x", Status);

    for (i = 0; i < BLOCKS; i++)
    {
        Status = Reserve(&Process, 0, 0, 0, BLOCK, &Address);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "block %u: %#x", i, Status);
        HOST_CHECK_MSG(Address >= Window, "block %u is in the driver's window at %#llx", i, Address);
        Highest = max(Highest, Address + BLOCK);
    }
    HOST_CHECK_MSG(Highest < 5 * GB, "%u blocks of 64 MB reach up to %#llx", BLOCKS, Highest);
    for (i = 0; i < 40; i++)
    {
        Status = Reserve(&Process, 0, 4 * GB, 8 * GB, BLOCK, &Address);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address >= 4 * GB && Address + BLOCK <= 8 * GB, "block %u between 4 GB and 8 GB: %#x at %#llx", i, Status, Address);
    }
    for (i = 1; i < Contexts; i++)
    {
        Status = MapContext(&Process, Window, &Address);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address + Context.Size <= Window, "context %u: %#x at %#llx", i, Status, Address);
    }

    /* The window belongs to the driver, not to the process that showed it first. */
    Status = Reserve(&Second, 0, 0, 0, UNIT, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address >= Window && Address < Window + 2 * UNIT, "the second process: %#x at %#llx", Status, Address);
}

/* Without a driver window the lowest address is used. */
static VOID
TestNoWindow(ULONGLONG Maximum)
{
    D3DGPU_VIRTUAL_ADDRESS Address;
    NTSTATUS Status;

    StartAdapter(48);
    Status = MapContext(&Process, Maximum, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address == UNIT, "a context below %#llx: %#x at %#llx", Maximum, Status, Address);
    Status = Reserve(&Process, 0, 0, 0, UNIT, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address == 3 * UNIT, "after a context below %#llx: %#x at %#llx", Maximum, Status, Address);
    Status = Reserve(&Second, 0, 0, 0, UNIT, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address == UNIT, "a new process: %#x at %#llx", Status, Address);
}

/* A full space gives the driver's window away last. */
static VOID
TestSmallSpace(VOID)
{
    D3DGPU_VIRTUAL_ADDRESS Address;
    NTSTATUS Status;
    ULONG i;

    StartAdapter(32);
    HOST_CHECK(MapContext(&Process, DRIVER_WINDOW, &Address) == STATUS_SUCCESS);
    for (i = 0; i < 4 * GB / BLOCK - 1; i++)
    {
        Status = Reserve(&Process, 0, 0, 0, BLOCK, &Address);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address >= DRIVER_WINDOW, "small space, block %u: %#x at %#llx", i, Status, Address);
    }
    Status = Reserve(&Process, 0, 0, 0, BLOCK - DRIVER_WINDOW - UNIT, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address >= DRIVER_WINDOW, "small space, the rest: %#x at %#llx", Status, Address);
    Status = Reserve(&Process, 0, 0, 0, MB, &Address);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Address < DRIVER_WINDOW, "small space, the last megabyte: %#x at %#llx", Status, Address);
}

int
main(void)
{
    TestBoundedWindows(2 * MB, 15);
    TestBoundedWindows(32 * MB, 200);
    TestNoWindow(0);
    TestNoWindow(1ULL << 47);
    TestSmallSpace();
    return HOST_CHECK_DONE();
}
