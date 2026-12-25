/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPU virtual mappings follow an allocation that moves into or out of video memory
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define SIZE 8192

static DECLSPEC_ALIGN(4096) UCHAR Video[SIZE], System[SIZE];
static PDXGKRNL_ADAPTER RefreshedAdapter;
static PDXGKVMM_ALLOCATION RefreshedAllocation;
static BOOLEAN ResidentAtRefresh, RefreshFlushed;
static ULONG Refreshes;

VOID
DxgkRefreshAllocationMappings(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION Allocation, BOOLEAN Flush)
{
    Refreshes++;
    RefreshedAdapter = Adapter;
    RefreshedAllocation = Allocation;
    ResidentAtRefresh = Allocation->Resident;
    RefreshFlushed = Flush;
}

NTSTATUS
DxgkProcessWaitForQueuedWork(PDXGKRNL_PROCESS ProcessRecord, ULONG TimeoutMs)
{
    HOST_CHECK(ProcessRecord != NULL);
    UNREFERENCED_PARAMETER(TimeoutMs);
    return STATUS_SUCCESS;
}

VOID
DxgkGpuVaRecordEvent(CHAR Kind, ULONGLONG A, ULONGLONG B, ULONG C)
{
    UNREFERENCED_PARAMETER(Kind);
    UNREFERENCED_PARAMETER(A);
    UNREFERENCED_PARAMETER(B);
    UNREFERENCED_PARAMETER(C);
}

BOOLEAN
DxgkSubmissionResidencyPinIsHeld(volatile const LONG *PinCount)
{
    return *PinCount != 0;
}

VOID FASTCALL
KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length)
{
    HOST_CHECK(BaseAddress != NULL && Length != 0);
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID BaseAddress)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = (LONGLONG)(ULONG_PTR)BaseAddress;
    return Address;
}

VOID NTAPI
RtlRbInsertNodeEx(PRTL_RB_TREE Tree, PRTL_BALANCED_NODE Parent, BOOLEAN Right, PRTL_BALANCED_NODE Node)
{
    HOST_CHECK(Tree->Root == NULL && Parent == NULL);
    UNREFERENCED_PARAMETER(Right);
    RtlZeroMemory(Node, sizeof(*Node));
    Tree->Root = Node;
}

VOID NTAPI
RtlRbRemoveNode(PRTL_RB_TREE Tree, PRTL_BALANCED_NODE Node)
{
    HOST_CHECK(Tree->Root == Node);
    Tree->Root = NULL;
}

PETHREAD NTAPI
PsGetCurrentThread(VOID)
{
    return (PETHREAD)(ULONG_PTR)0x1000;
}

static DXGKRNL_SEGMENT Segment;
static DXGKRNL_PROCESS Process;
static DXGKRNL_DEVICE Device;

static PDXGKRNL_ADAPTER
Setup(PDXGKVMM_ALLOCATION Allocation)
{
    PDXGKRNL_ADAPTER Adapter = ExAllocatePoolZero(NonPagedPool, sizeof(*Adapter), 'tseT');

    RtlZeroMemory(&Segment, sizeof(Segment));
    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(Allocation, sizeof(*Allocation));
    DxgkpVidMmInitializeAllocationLifetime(Allocation);
    KeInitializeMutex(&Allocation->ResidencyLock, 0);
    ExInitializeFastMutex(&Segment.Lock);
    InitializeListHead(&Segment.AllocationList);
    Segment.SegmentId = 1;
    Segment.Size = SIZE;
    Segment.Flags.CpuVisible = 1;
    Segment.CpuBase = Video;
    Adapter->Segments = &Segment;
    Adapter->SegmentCount = 1;
    Process.Adapter = Adapter;
    Device.Adapter = Adapter;
    Device.ProcessRecord = &Process;
    Allocation->Adapter = Adapter;
    Allocation->Device = &Device;
    Allocation->Size = SIZE;
    Allocation->SegmentId = 1;
    Allocation->SegmentOffset = 0;
    Allocation->Resident = TRUE;
    Allocation->SystemMemory = System;
    InitializeListHead(&Allocation->SegmentEntry);
    ExAcquireFastMutex(&Segment.Lock);
    DxgkpVidMmInsertSegmentEntryLocked(&Segment, Allocation);
    ExReleaseFastMutex(&Segment.Lock);
    Refreshes = 0;
    RefreshedAdapter = NULL;
    RefreshedAllocation = NULL;
    return Adapter;
}

static VOID
MadeResident(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    NTSTATUS Status;

    RtlFillMemory(System, SIZE, 0x5A);
    RtlZeroMemory(Video, SIZE);
    Status = DxgkpVidMmCompleteResidencyOwned(&Allocation, Adapter, FALSE, NULL);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "make resident: 0x%08lx", Status);
    HOST_CHECK_MSG(Video[0] == 0x5A && Video[SIZE - 1] == 0x5A, "make resident: the contents reached video memory");
    HOST_CHECK_MSG(Refreshes == 1, "make resident: the mappings were rewritten %lu time(s), expected once", Refreshes);
    HOST_CHECK_MSG(RefreshedAdapter == Adapter && RefreshedAllocation == &Allocation, "make resident: the mappings of this allocation on its adapter were rewritten");
    HOST_CHECK_MSG(ResidentAtRefresh, "make resident: the mappings were rewritten after the move");
    HOST_CHECK_MSG(RefreshFlushed, "make resident: the rewritten page tables are flushed outside a miniport transaction");
    ExFreePool(Adapter);
}

static VOID
Evicted(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    NTSTATUS Status;

    RtlFillMemory(Video, SIZE, 0xA5);
    RtlZeroMemory(System, SIZE);
    Status = DxgkpVidMmEvictOwned(&Allocation);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "evict: 0x%08lx", Status);
    HOST_CHECK_MSG(!Allocation.Resident, "evict: the allocation left video memory");
    HOST_CHECK_MSG(System[0] == 0xA5 && System[SIZE - 1] == 0xA5, "evict: the contents reached system memory");
    HOST_CHECK_MSG(Refreshes == 1, "evict: the mappings were rewritten %lu time(s), expected once", Refreshes);
    HOST_CHECK_MSG(RefreshedAdapter == Adapter && RefreshedAllocation == &Allocation, "evict: the mappings of this allocation on its adapter were rewritten");
    HOST_CHECK_MSG(!ResidentAtRefresh, "evict: the mappings were rewritten after the placement was released");
    HOST_CHECK_MSG(RefreshFlushed, "evict: the rewritten page tables are flushed outside a miniport transaction");
    ExFreePool(Adapter);
}

static VOID
MadeResidentInTransaction(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    NTSTATUS Status;

    Adapter->KmdTransactionOwnerThread = PsGetCurrentThread();
    Status = DxgkpVidMmCompleteResidencyOwned(&Allocation, Adapter, FALSE, NULL);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "make resident in a transaction: 0x%08lx", Status);
    HOST_CHECK_MSG(Refreshes == 1 && RefreshedAllocation == &Allocation, "make resident in a transaction: the mappings were rewritten once");
    HOST_CHECK_MSG(!RefreshFlushed, "make resident in a transaction: no flush is started inside the miniport transaction");
    ExFreePool(Adapter);
}

int main(void)
{
    MadeResident();
    Evicted();
    MadeResidentInTransaction();
    return HOST_CHECK_DONE();
}
