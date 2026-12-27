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
static ULONG Refreshes, FailedFlushes, Releases, ReleasesAtRefresh[2];

BOOLEAN
DxgkRefreshAllocationMappings(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION Allocation, BOOLEAN Flush)
{
    if (Refreshes < RTL_NUMBER_OF(ReleasesAtRefresh))
        ReleasesAtRefresh[Refreshes] = Releases;
    Refreshes++;
    RefreshedAdapter = Adapter;
    RefreshedAllocation = Allocation;
    ResidentAtRefresh = Allocation->Resident;
    RefreshFlushed = Flush;
    if (FailedFlushes == 0)
        return TRUE;
    FailedFlushes--;
    return FALSE;
}

static NTSTATUS NTAPI
ReleasePlacement(DXGMMS2_VIDMM_HANDLE Handle, ULONG SegmentIndex, ULONGLONG OwnerCookie)
{
    HOST_CHECK(Handle == (DXGMMS2_VIDMM_HANDLE)Video && SegmentIndex == 0 && OwnerCookie != 0);
    Releases++;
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
    ExInitializeFastMutex(&DxgkVidMmPolicyLock);
    InitializeListHead(&Segment.AllocationList);
    Segment.SegmentId = 1;
    Segment.Size = SIZE;
    Segment.Flags.CpuVisible = 1;
    Segment.CpuBase = Video;
    Adapter->Segments = &Segment;
    Adapter->SegmentCount = 1;
    Adapter->Mms2VidMmInterface.VidMmHandle = (DXGMMS2_VIDMM_HANDLE)Video;
    Adapter->Mms2VidMmInterface.ReleasePlacement = ReleasePlacement;
    Adapter->Mms2VidMmValid = 1;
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
    FailedFlushes = 0;
    Releases = 0;
    RtlZeroMemory(ReleasesAtRefresh, sizeof(ReleasesAtRefresh));
    ResidentAtRefresh = TRUE;
    RefreshFlushed = FALSE;
    RefreshedAdapter = NULL;
    RefreshedAllocation = NULL;
    return Adapter;
}

static VOID
CheckReleasedLast(PCSTR Case)
{
    HOST_CHECK_MSG(ReleasesAtRefresh[0] == 0, "%s: the mappings were rewritten before the video memory was given back", Case);
    HOST_CHECK_MSG(Releases == 1, "%s: the video memory was given back %lu time(s), expected once", Case, Releases);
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
    HOST_CHECK_MSG(!ResidentAtRefresh, "evict: the mappings were rewritten for system memory");
    CheckReleasedLast("evict");
    HOST_CHECK_MSG(RefreshFlushed, "evict: the rewritten page tables are flushed outside a miniport transaction");
    ExFreePool(Adapter);
}

static VOID
EvictedWithFailedFlush(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    NTSTATUS Status;

    FailedFlushes = 1;
    Status = DxgkpVidMmEvictOwned(&Allocation);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "evict, failed flush: 0x%08lx", Status);
    HOST_CHECK_MSG(!Allocation.Resident, "evict, failed flush: the allocation left video memory");
    CheckReleasedLast("evict, failed flush");
    HOST_CHECK_MSG(Refreshes == 2 && ReleasesAtRefresh[1] == 1, "evict, failed flush: the flush was repeated once there was free video memory");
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

static VOID
Reference(PDXGKVMM_ALLOCATION Allocation)
{
    KeWaitForSingleObject(&Allocation->ResidencyLock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(NT_SUCCESS(DxgkpVidMmAcquireDeviceResidencyReferencesLocked(Allocation, &Device, 1)));
    KeReleaseMutex(&Allocation->ResidencyLock, FALSE);
}

static VOID
EvictedByRequest(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    PDXGKVMM_ALLOCATION List[1] = { &Allocation };
    ULONGLONG BytesToTrim;
    NTSTATUS Status;

    RtlFillMemory(Video, SIZE, 0xA5);
    RtlZeroMemory(System, SIZE);
    Reference(&Allocation);
    Reference(&Allocation);

    Status = DxgkVidMmEvictBatch(Adapter, &Device, List, 1, FALSE, &BytesToTrim);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "evict request, one reference left: 0x%08lx", Status);
    HOST_CHECK_MSG(Allocation.Resident, "evict request, one reference left: the allocation stays in video memory");
    HOST_CHECK_MSG(Refreshes == 0, "evict request, one reference left: the mappings were rewritten %lu time(s), expected none", Refreshes);

    Status = DxgkVidMmEvictBatch(Adapter, &Device, List, 1, FALSE, &BytesToTrim);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "evict request: 0x%08lx", Status);
    HOST_CHECK_MSG(!Allocation.Resident, "evict request: the allocation left video memory");
    HOST_CHECK_MSG(System[0] == 0xA5 && System[SIZE - 1] == 0xA5, "evict request: the contents reached system memory");
    HOST_CHECK_MSG(Refreshes == 1, "evict request: the mappings were rewritten %lu time(s), expected once", Refreshes);
    HOST_CHECK_MSG(RefreshedAdapter == Adapter && RefreshedAllocation == &Allocation, "evict request: the mappings of this allocation on its adapter were rewritten");
    HOST_CHECK_MSG(!ResidentAtRefresh, "evict request: the mappings were rewritten for system memory");
    CheckReleasedLast("evict request");
    HOST_CHECK_MSG(RefreshFlushed, "evict request: the rewritten page tables are flushed outside a miniport transaction");
    ExFreePool(Adapter);
}

static VOID
ResidencyUndone(BOOLEAN PlacementOwned)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    DXGKP_VIDMM_BATCH_ENTRY Entry;
    BOOLEAN ReachedZero;
    ULONG Owner;

    KeWaitForSingleObject(&Allocation.ResidencyLock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(DxgkpVidMmReleaseDeviceResidencyReferenceLocked(&Allocation, &Device, &ReachedZero) && ReachedZero);
    KeReleaseMutex(&Allocation.ResidencyLock, FALSE);
    RtlZeroMemory(&Entry, sizeof(Entry));
    Reference(&Allocation);
    Entry.Allocation = &Allocation;
    Entry.RequestReferenceCount = 1;
    Entry.ReferencesAcquired = TRUE;
    Entry.PlacementOwned = PlacementOwned;
    Allocation.ResidencyTransactionOwner = &Owner;
    DxgkpVidMmRollbackMakeResidentBatchEntry(&Entry, &Device, &Owner);
    HOST_CHECK_MSG(Allocation.Resident == !PlacementOwned, "refused residency, own placement %d: only a placement of the request is released", PlacementOwned);
    HOST_CHECK_MSG(Refreshes == (PlacementOwned ? 1 : 0), "refused residency, own placement %d: the mappings were rewritten %lu time(s)", PlacementOwned, Refreshes);
    if (PlacementOwned)
    {
        HOST_CHECK_MSG(RefreshedAdapter == Adapter && RefreshedAllocation == &Allocation, "refused residency: the mappings of this allocation on its adapter were rewritten");
        HOST_CHECK_MSG(!ResidentAtRefresh, "refused residency: the mappings were rewritten for system memory");
        CheckReleasedLast("refused residency");
        HOST_CHECK_MSG(RefreshFlushed, "refused residency: the rewritten page tables are flushed outside a miniport transaction");
    }
    ExFreePool(Adapter);
}

int main(void)
{
    MadeResident();
    Evicted();
    EvictedWithFailedFlush();
    MadeResidentInTransaction();
    EvictedByRequest();
    ResidencyUndone(TRUE);
    ResidencyUndone(FALSE);
    return HOST_CHECK_DONE();
}
