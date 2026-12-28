/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     After an adapter reset no GPU mapping reaches video memory that its allocation lost
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/gpuva.c"
#include <hostrt.h>

#define LEVELS 4
#define INDEX_BITS 9
#define TABLES 16
#define ADDRESS 0x200000000ULL
#define SIZE 0x10000ULL
#define OFFSET 0x300000ULL
#define SYSTEM 0x40000000ULL

static DECLSPEC_ALIGN(4096) UCHAR Tables[TABLES][PAGE_SIZE];
static ULONG TablesUsed;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_SEGMENT Segment;
static DXGKRNL_PROCESS Process;
static DXGKVMM_ALLOCATION Allocation;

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

PETHREAD NTAPI
PsGetCurrentThread(VOID)
{
    return (PETHREAD)(ULONG_PTR)0x1000;
}

NTSTATUS
DxgkVidMmAcquireGpuVaBindingReferences(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, PDXGKVMM_ALLOCATION *Logical, PDXGKVMM_ALLOCATION *Backing)
{
    HOST_CHECK(a == &Adapter && p == &Process);
    *Logical = *Backing = &Allocation;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION a) { HOST_CHECK(a == &Allocation); }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION a) { HOST_CHECK(a == &Allocation); }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }

static VOID
Start(BOOLEAN SystemCopy)
{
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection = { 0 };
    D3DGPU_VIRTUAL_ADDRESS Address = 0;
    ULONG i;

    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Segment, sizeof(Segment));
    RtlZeroMemory(&Allocation, sizeof(Allocation));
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
    Segment.SegmentId = 1;
    Segment.Size = 0x1000000;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    Process.Adapter = &Adapter;
    Process.GpuVaPageTableBudget = 1ULL << 30;
    InitializeListHead(&Process.GpuVaPinList);
    InitializeListHead(&Process.GpuVaPageTableList);
    InitializeListHead(&Process.GpuVaChangedTableList);
    ExInitializeFastMutex(&Process.GpuVaLock);
    GpuVaInitializeRanges(&Process);
    Allocation.Adapter = &Adapter;
    Allocation.Alignment = PAGE_SIZE;
    Allocation.Size = SIZE;
    Allocation.Resident = TRUE;
    Allocation.SegmentId = 1;
    Allocation.SegmentOffset = OFFSET;
    if (SystemCopy)
        Allocation.SystemMemory = (PVOID)(ULONG_PTR)SYSTEM;
    Protection.Write = 1;
    HOST_CHECK(DxgkGpuVaMap(&Adapter, &Process, &Allocation, 1, 0, ADDRESS, 0, 0, SIZE, Protection, 0, 0, &Address) == STATUS_SUCCESS);
    HOST_CHECK(Address == ADDRESS);
}

static VOID
CheckEntries(PCSTR Case, BOOLEAN Valid, ULONG SegmentId, ULONGLONG Address)
{
    PDXGKRNL_GPUVA_PAGE_TABLE Table = (PDXGKRNL_GPUVA_PAGE_TABLE)Process.hRootPageTable;
    ULONG Level, Page, First;

    for (Level = LEVELS - 1; Level != 0 && Table != NULL; Level--)
        Table = Table->Children[(ADDRESS >> (12 + Level * INDEX_BITS)) & ((1 << INDEX_BITS) - 1)];
    HOST_CHECK(Table != NULL && Table->Level == 0);
    if (Table == NULL)
        return;
    First = (ULONG)(ADDRESS >> 12) & ((1 << INDEX_BITS) - 1);
    for (Page = 0; Page < SIZE / PAGE_SIZE; Page++)
    {
        const DXGK_PTE *Entry = &Table->Entries[First + Page];

        HOST_CHECK_MSG(Entry->Valid == Valid, "%s: page %u is %svalid", Case, Page, Entry->Valid ? "" : "not ");
        if (Valid)
            HOST_CHECK_MSG(Entry->Segment == SegmentId && Entry->PageAddress == GpuVaPteAddress(Address + Page * PAGE_SIZE),
                           "%s: page %u reaches segment %u page %#llx", Case, Page, (ULONG)Entry->Segment, (ULONGLONG)Entry->PageAddress);
    }
}

static VOID
Reset(PCSTR Case, BOOLEAN SystemCopy, BOOLEAN KeepsPlacement)
{
    Start(SystemCopy);
    CheckEntries(Case, TRUE, 1, OFFSET);
    if (!KeepsPlacement)
    {
        Allocation.Resident = FALSE;
        Allocation.SegmentId = 0;
        Allocation.SegmentOffset = 0;
    }
    DxgkGpuVaMarkProcessTablesLost(&Adapter, &Process);
    if (KeepsPlacement)
        CheckEntries(Case, TRUE, 1, OFFSET);
    else
        CheckEntries(Case, SystemCopy, 0, SYSTEM);
    HOST_CHECK_MSG(Process.PageTableUpdatePending && Process.PageTableUpdateStart == 0, "%s: the page tables are written again", Case);
}

int
main(void)
{
    Reset("purged", FALSE, FALSE);
    Reset("purged, with a system copy", TRUE, FALSE);
    Reset("still placed", FALSE, TRUE);
    Reset("still placed, with a system copy", TRUE, TRUE);
    return HOST_CHECK_DONE();
}
