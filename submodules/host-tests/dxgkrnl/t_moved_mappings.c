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
static PDXGKRNL_PROCESS RefreshedProcess;
static PDXGKVMM_ALLOCATION RefreshedAllocation;
static BOOLEAN ResidentAtRefresh;
static ULONG Refreshes, Flushes, FlushesBeforeRefresh;

BOOLEAN
DxgkGpuVaRefreshAllocation(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PROCESS Process, PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK(Adapter != NULL);
    Refreshes++;
    RefreshedProcess = Process;
    RefreshedAllocation = Allocation;
    ResidentAtRefresh = Allocation->Resident;
    return TRUE;
}

NTSTATUS
DxgkGpuVaFlushPageTableUpdates(PDXGKRNL_PROCESS Process)
{
    HOST_CHECK(Process != NULL);
    if (Refreshes == 0)
        FlushesBeforeRefresh++;
    Flushes++;
    return STATUS_SUCCESS;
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
    Refreshes = Flushes = FlushesBeforeRefresh = 0;
    RefreshedProcess = NULL;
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
    HOST_CHECK_MSG(RefreshedProcess == &Process && RefreshedAllocation == &Allocation, "make resident: the owner's mappings of this allocation were rewritten");
    HOST_CHECK_MSG(ResidentAtRefresh, "make resident: the mappings were rewritten after the move");
    HOST_CHECK_MSG(Flushes == 1 && FlushesBeforeRefresh == 0, "make resident: the rewritten page tables were flushed once, after the rewrite");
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
    HOST_CHECK_MSG(RefreshedProcess == &Process && RefreshedAllocation == &Allocation, "evict: the owner's mappings of this allocation were rewritten");
    HOST_CHECK_MSG(!ResidentAtRefresh, "evict: the mappings were rewritten after the placement was released");
    HOST_CHECK_MSG(Flushes == 1 && FlushesBeforeRefresh == 0, "evict: the rewritten page tables were flushed once, after the rewrite");
    ExFreePool(Adapter);
}

int main(void)
{
    MadeResident();
    Evicted();
    return HOST_CHECK_DONE();
}
