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
static ULONG Refreshes, FailedFlushes, Releases, Recoveries, ReleasesAtRefresh[2];
static PDXGKVMM_ALLOCATION Rival;
static NTSTATUS RivalStatus;
static PDXGKRNL_ADAPTER EvictingAdapter;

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
    if (Rival != NULL && Releases != 0)
        RivalStatus = DxgkVidMmTryPlaceInSegment(Adapter->Segments, Rival);
    if (FailedFlushes == 0)
        return TRUE;
    FailedFlushes--;
    return FALSE;
}

static NTSTATUS NTAPI
ReservePlacement(DXGMMS2_VIDMM_HANDLE Handle, ULONG SegmentIndex, const DXGMMS2_VIDMM_RESERVE_INFO_V1 *Info, ULONGLONG *Offset)
{
    HOST_CHECK(Handle == (DXGMMS2_VIDMM_HANDLE)Video && SegmentIndex == 0 && Info->Size == SIZE);
    if (EvictingAdapter != NULL)
        InterlockedIncrement(&EvictingAdapter->StaleMappingRetries);
    *Offset = 0;
    return STATUS_SUCCESS;
}

VOID
DxgkpRequestAdapterTimeoutRecovery(PDXGKRNL_ADAPTER Adapter)
{
    HOST_CHECK(Adapter != NULL);
    Recoveries++;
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
    Adapter->Mms2VidMmInterface.ReservePlacement = ReservePlacement;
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
    Recoveries = 0;
    Rival = NULL;
    RivalStatus = STATUS_PENDING;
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
    HOST_CHECK_MSG(Recoveries == 0, "evict, failed flush: %lu adapter recoveries requested, expected none", Recoveries);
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
EvictedWithoutMappings(BOOLEAN ByRequest)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    PDXGKVMM_ALLOCATION List[1] = { &Allocation };
    ULONGLONG BytesToTrim = 1;
    NTSTATUS Status;

    if (ByRequest)
        Reference(&Allocation);
    FailedFlushes = 2;
    Status = ByRequest ? DxgkVidMmEvictBatch(Adapter, &Device, List, 1, FALSE, &BytesToTrim) : DxgkpVidMmEvictOwned(&Allocation);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "evict, both flushes failed, by request %d: 0x%08lx, expected a failure", ByRequest, Status);
    HOST_CHECK_MSG(Refreshes == 2 && FailedFlushes == 0, "evict, both flushes failed, by request %d: %lu flushes, expected two", ByRequest, Refreshes);
    HOST_CHECK_MSG(Recoveries == 1, "evict, both flushes failed, by request %d: %lu adapter recoveries requested, expected one", ByRequest, Recoveries);
    HOST_CHECK_MSG(!Allocation.Resident && Allocation.SegmentId == 0 && IsListEmpty(&Segment.AllocationList), "evict, both flushes failed, by request %d: the allocation holds no video memory", ByRequest);
    CheckReleasedLast("evict, both flushes failed");
    ExFreePool(Adapter);
}

static VOID
MemoryNotReusedWhileMapped(ULONG Failures)
{
    DXGKVMM_ALLOCATION Allocation, Other;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    NTSTATUS Status;

    RtlZeroMemory(&Other, sizeof(Other));
    Other.Adapter = Adapter;
    Other.Size = SIZE;
    Other.Alignment = PAGE_SIZE;
    InitializeListHead(&Other.SegmentEntry);
    Segment.CommitLimit = SIZE;
    FailedFlushes = Failures;
    Rival = &Other;
    Status = DxgkpVidMmEvictOwned(&Allocation);
    Rival = NULL;
    HOST_CHECK_MSG(NT_SUCCESS(Status) == (Failures < 2), "%lu failed flushes: 0x%08lx", Failures, Status);
    HOST_CHECK_MSG(!NT_SUCCESS(RivalStatus), "%lu failed flushes: another allocation got the memory before the flush was repeated", Failures);
    if (Failures == 2)
    {
        if (!Other.Resident)
            (VOID)DxgkVidMmTryPlaceInSegment(&Segment, &Other);
        HOST_CHECK_MSG(!Other.Resident, "%lu failed flushes: another allocation got the memory before the adapter was reset", Failures);
        Adapter->VidMmDestroyQueuesBlocked = 1;
        Adapter->KmdExclusiveOwnerThread = PsGetCurrentThread();
        Status = DxgkVidMmRecoverFromTimeout(Adapter);
        HOST_CHECK_MSG(NT_SUCCESS(Status), "%lu failed flushes: reset 0x%08lx", Failures, Status);
    }
    if (!Other.Resident)
        Status = DxgkVidMmTryPlaceInSegment(&Segment, &Other);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && Other.Resident, "%lu failed flushes: the memory is usable again: 0x%08lx", Failures, Status);
    ExFreePool(Adapter);
}

static VOID
MemoryFreedDuringPlacement(VOID)
{
    DXGKVMM_ALLOCATION Allocation;
    PDXGKRNL_ADAPTER Adapter = Setup(&Allocation);
    NTSTATUS Status;

    Status = DxgkpVidMmEvictOwned(&Allocation);
    HOST_CHECK(NT_SUCCESS(Status) && Releases == 1);
    Allocation.Alignment = PAGE_SIZE;
    Segment.CommitLimit = SIZE;
    EvictingAdapter = Adapter;
    Status = DxgkVidMmTryPlaceInSegment(&Segment, &Allocation);
    EvictingAdapter = NULL;
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && !Allocation.Resident, "memory freed during a placement: 0x%08lx, expected a refusal", Status);
    HOST_CHECK_MSG(Releases == 2, "memory freed during a placement: %lu releases, expected the new range to be given back", Releases);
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
    EvictedWithoutMappings(FALSE);
    EvictedWithoutMappings(TRUE);
    MemoryNotReusedWhileMapped(1);
    MemoryNotReusedWhileMapped(2);
    MemoryFreedDuringPlacement();
    MadeResidentInTransaction();
    EvictedByRequest();
    ResidencyUndone(TRUE);
    ResidencyUndone(FALSE);
    return HOST_CHECK_DONE();
}
