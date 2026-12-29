/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The number of GPU address ranges of a process follows the installed memory and stays bounded
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

#define LEVELS 4
#define INDEX_BITS 9
#define TABLES 64
#define UNIT 0x10000ULL
#define MEBIBYTE_PAGES (0x100000 / PAGE_SIZE)
#define SMALLEST_LIMIT 16384
#define LARGEST_LIMIT 0x100000
#define MANY 20000

static DECLSPEC_ALIGN(4096) UCHAR Tables[TABLES][PAGE_SIZE];
static ULONG TablesUsed;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_PROCESS Process;
static DXGKVMM_ALLOCATION Allocation;
static LONG References;
static D3DGPU_VIRTUAL_ADDRESS Addresses[LARGEST_LIMIT];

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
    HOST_CHECK(a == &Adapter && p == &Process);
    References += 2;
    *Logical = *Backing = &Allocation;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { References--; }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION a) { References--; }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }

static VOID
Start(ULONG Mebibytes)
{
    ULONG i;

    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Tables, sizeof(Tables));
    TablesUsed = 0;
    SharedUserData->NumberOfPhysicalPages = Mebibytes * MEBIBYTE_PAGES;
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
    InitializeListHead(&Process.GpuVaPageTableList);
    InitializeListHead(&Process.GpuVaChangedTableList);
    ExInitializeFastMutex(&Process.GpuVaLock);
    GpuVaInitializeRanges(&Process);
}

static NTSTATUS
Reserve(D3DGPU_VIRTUAL_ADDRESS *Address)
{
    return DxgkGpuVaReserve(&Process, 0, 0, 0, UNIT, D3DDDIGPUVIRTUALADDRESS_RESERVE_NO_ACCESS, 0, Address);
}

static ULONG
ReserveUpTo(ULONG Count, NTSTATUS *Status)
{
    ULONG Reserved;

    *Status = STATUS_SUCCESS;
    for (Reserved = 0; Reserved < Count; Reserved++)
    {
        *Status = Reserve(&Addresses[Reserved]);
        if (!NT_SUCCESS(*Status))
            break;
    }
    return Reserved;
}

static VOID
FreeAll(ULONG Count)
{
    ULONG Failures = 0;

    while (Count != 0)
        Failures += !NT_SUCCESS(DxgkGpuVaFree(&Process, Addresses[--Count], UNIT));
    HOST_CHECK_MSG(Failures == 0, "%u ranges could not be freed", Failures);
    HOST_CHECK(Process.GpuVaRangeCount == 0 && Process.GpuVaTotalReserved == 0);
}

static VOID
TestManyRanges(VOID)
{
    NTSTATUS Status;
    ULONG Reserved;

    Start(8192);
    Reserved = ReserveUpTo(MANY, &Status);
    HOST_CHECK_MSG(Reserved == MANY, "8 GiB: reservation %u returned %#x", Reserved, Status);
    HOST_CHECK(Process.GpuVaRangeCount == Reserved && Process.GpuVaTotalReserved == Reserved * UNIT);
    FreeAll(Reserved);
}

static VOID
TestLimit(ULONG Mebibytes, ULONG Limit)
{
    D3DGPU_VIRTUAL_ADDRESS Extra;
    NTSTATUS Status;
    ULONG Reserved;

    Start(Mebibytes);
    Reserved = ReserveUpTo(Limit, &Status);
    HOST_CHECK_MSG(Reserved == Limit, "%u MiB: reservation %u of %u returned %#x", Mebibytes, Reserved, Limit, Status);
    Status = Reserve(&Extra);
    HOST_CHECK_MSG(Status == STATUS_QUOTA_EXCEEDED, "%u MiB: a reservation past the limit returned %#x", Mebibytes, Status);
    HOST_CHECK(Process.GpuVaRangeCount == Reserved && Process.GpuVaTotalReserved == Reserved * UNIT);
    HOST_CHECK(DxgkGpuVaFree(&Process, Addresses[Reserved - 1], UNIT) == STATUS_SUCCESS);
    HOST_CHECK(Reserve(&Addresses[Reserved - 1]) == STATUS_SUCCESS);
    FreeAll(Reserved);
}

static VOID
TestRepeatedMapping(ULONG Mebibytes, NTSTATUS Expected)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = { 0 };
    const ULONGLONG Size = (ULONGLONG)MANY * PAGE_SIZE;
    D3DGPU_VIRTUAL_ADDRESS Address;
    NTSTATUS Status;

    Start(Mebibytes);
    References = 0;
    Protection.Write = 1;
    RtlZeroMemory(&Allocation, sizeof(Allocation));
    Allocation.Adapter = &Adapter;
    Allocation.Alignment = PAGE_SIZE;
    Allocation.Size = PAGE_SIZE;
    Allocation.SystemMemory = (PVOID)(ULONG_PTR)0x40000000;
    Status = DxgkGpuVaMap(&Adapter, &Process, &Allocation, 1, 0, 0, 0, 0, Size, Protection, 0, 0, &Address);
    HOST_CHECK_MSG(Status == Expected, "%u MiB: a page mapped %u times returned %#x", Mebibytes, MANY, Status);
    HOST_CHECK(Process.GpuVaRangeCount == (NT_SUCCESS(Status) ? MANY : 0));
    HOST_CHECK(Process.GpuVaTotalMapped == (NT_SUCCESS(Status) ? Size : 0));
    if (NT_SUCCESS(Status))
        HOST_CHECK(DxgkGpuVaFree(&Process, Address, Size) == STATUS_SUCCESS);
    HOST_CHECK(Process.GpuVaRangeCount == 0 && Process.GpuVaTotalMapped == 0 && References == 0);
}

int
main(void)
{
    TestManyRanges();
    TestLimit(64, SMALLEST_LIMIT);
    TestLimit(1024 * 1024, LARGEST_LIMIT);
    TestRepeatedMapping(8192, STATUS_SUCCESS);
    TestRepeatedMapping(64, STATUS_QUOTA_EXCEEDED);
    return HOST_CHECK_DONE();
}
