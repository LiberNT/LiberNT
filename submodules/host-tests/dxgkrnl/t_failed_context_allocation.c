/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of live context allocations forgets one that could not be created before its memory is freed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include "drivers/directx/dxgkrnl/residency_core.c"
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"
#include <hostrt.h>
#include <stdlib.h>

#define GPU_ADDRESS     0x20000ULL
#define ALLOCATION_SIZE (4 * PAGE_SIZE)

typedef enum _FAILURE
{
    NoFailure,
    NoHandleMemory,
    NoSegmentSpace,
    MapFails,
    FlushTimesOut,
    InitializationFails
} FAILURE;

static DXGKRNL_SEGMENT Segment;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKRNL_PROCESS Process;
static UCHAR VideoMemory[0x100000];
static ULONGLONG NextOffset;
static PCSTR Case;
static FAILURE Failure;
static PDXGKVMM_ALLOCATION LastBlock;
static PDXGKVMM_ALLOCATION FreedBlock;
static ULONG FailuresHit;

static DXGKP_CONTEXT_ALLOCATION_RANGE *
FindEntry(PVOID Block)
{
    ULONG Index;

    for (Index = 0; Index < DXGKP_CONTEXT_ALLOCATION_SLOTS; Index++)
    {
        if (DxgkpContextAllocationRanges[Index].Allocation == Block)
            return &DxgkpContextAllocationRanges[Index];
    }
    return NULL;
}

static BOOLEAN
FailsNow(FAILURE Step)
{
    if (Failure != Step)
        return FALSE;
    Failure = NoFailure;
    FailuresHit++;
    return TRUE;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Block;

    if (Tag == TAG_VIDMM_ALLOC && NumberOfBytes == sizeof(DXGKP_CONTEXT_ALLOCATION_HANDLE) && FailsNow(NoHandleMemory))
        return NULL;
    Block = malloc(NumberOfBytes);
    HOST_CHECK(Block != NULL);
    memset(Block, 0xCC, NumberOfBytes);
    if (Tag == TAG_VIDMM_ALLOC && NumberOfBytes == sizeof(DXGKVMM_ALLOCATION))
        LastBlock = Block;
    return Block;
}

/* A freed allocation is kept, so that the test sees who still reads it */
VOID NTAPI ExFreePool(PVOID Block)
{
    HOST_CHECK_MSG(FindEntry(Block) == NULL, "%s: the memory is freed while the list names it", Case);
    if (Block == LastBlock)
        FreedBlock = Block;
    else
        free(Block);
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    return STATUS_INSUFFICIENT_RESOURCES;
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    WorkItem->WorkerRoutine(WorkItem->Parameter);
}

PMDL NTAPI MmAllocatePagesForMdlEx(PHYSICAL_ADDRESS LowAddress, PHYSICAL_ADDRESS HighAddress, PHYSICAL_ADDRESS SkipBytes,
                                   SIZE_T TotalBytes, MEMORY_CACHING_TYPE CacheType, ULONG Flags)
{
    PMDL Mdl = calloc(1, sizeof(MDL) + TotalBytes);

    HOST_CHECK(Mdl != NULL);
    Mdl->ByteCount = (ULONG)TotalBytes;
    Mdl->MappedSystemVa = Mdl + 1;
    return Mdl;
}

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType,
                                         PVOID RequestedAddress, ULONG BugCheckOnFailure, ULONG Priority)
{
    return Mdl->MappedSystemVa;
}

VOID NTAPI MmUnmapLockedPages(PVOID BaseAddress, PMDL Mdl)
{
}

VOID NTAPI MmFreePagesFromMdl(PMDL Mdl)
{
}

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T NumberOfBytes, PHYSICAL_ADDRESS LowestAcceptableAddress,
                                                   PHYSICAL_ADDRESS HighestAcceptableAddress,
                                                   PHYSICAL_ADDRESS BoundaryAddressMultiple, MEMORY_CACHING_TYPE CacheType)
{
    return NULL;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

VOID FASTCALL KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length)
{
}

BOOLEAN DxgkPagingCoreReadContextResourceHints(PVOID DriverAllocation, PULONG AllocationClass, PVOID *ContextResource)
{
    *AllocationClass = 0;
    *ContextResource = NULL;
    return FALSE;
}

LONG64 DxgkDiagSequence(VOID)
{
    static LONG64 Sequence;

    return ++Sequence;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
    return TRUE;
}

VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
}

BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    return DxgkBeginKmdTransaction(CallAdapter);
}

VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    DxgkEndKmdTransaction(CallAdapter);
}

BOOLEAN DxgkReserveKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    return DxgkBeginKmdTransaction(CallAdapter);
}

VOID DxgkReleaseReservedKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    DxgkEndKmdTransaction(CallAdapter);
}

BOOLEAN DxgkReferenceAdapter(PDXGKRNL_ADAPTER CallAdapter)
{
    return DxgkBeginKmdTransaction(CallAdapter);
}

VOID DxgkDereferenceAdapter(PDXGKRNL_ADAPTER CallAdapter)
{
    DxgkEndKmdTransaction(CallAdapter);
}

BOOLEAN DxgkRefreshAllocationMappings(PDXGKRNL_ADAPTER Owner, PDXGKVMM_ALLOCATION Allocation, BOOLEAN Flush)
{
    return TRUE;
}

VOID DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
}

NTSTATUS
DxgkGpuVaMap(PDXGKRNL_ADAPTER Owner, PDXGKRNL_PROCESS Space, PDXGKVMM_ALLOCATION Allocation, D3DKMT_HANDLE hAllocation,
             ULONGLONG AllocationOffset, D3DGPU_VIRTUAL_ADDRESS BaseAddress, D3DGPU_VIRTUAL_ADDRESS MinAddress,
             D3DGPU_VIRTUAL_ADDRESS MaxAddress, ULONGLONG SizeInBytes, D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection,
             UINT64 DriverProtection, D3DGPU_VIRTUAL_ADDRESS PlannedAddress, D3DGPU_VIRTUAL_ADDRESS *OutAddress)
{
    HOST_CHECK(Owner == &Adapter && Space == &Process && Allocation == LastBlock && SizeInBytes == ALLOCATION_SIZE);
    *OutAddress = 0;
    if (FailsNow(MapFails))
        return STATUS_NO_MEMORY;
    *OutAddress = GPU_ADDRESS;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkGpuVaFlushPageTableUpdates(PDXGKRNL_PROCESS Space)
{
    HOST_CHECK(Space == &Process);
    return FailsNow(FlushTimesOut) ? STATUS_IO_TIMEOUT : STATUS_SUCCESS;
}

VOID DxgkGpuVaInvalidateAllocation(PDXGKRNL_ADAPTER Owner, PDXGKRNL_PROCESS Space, PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK(Owner == &Adapter && Space == &Process && Allocation == LastBlock);
}

NTSTATUS DxgkPagingExecuteSynchronous(PDXGKRNL_ADAPTER Owner, PDXGKRNL_DEVICE Owning, CONST DXGKRNL_PAGING_OP *Op)
{
    HOST_CHECK(Owner == &Adapter && Owning == &Device && Op->Type == DxgkPagingOpInitContextResource);
    return FailsNow(InitializationFails) ? STATUS_IO_TIMEOUT : STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Reserve(PVOID Handle, ULONG SegmentIndex, CONST DXGMMS2_VIDMM_RESERVE_INFO_V1 *Info, PULONGLONG Offset)
{
    HOST_CHECK(SegmentIndex == 0 && NextOffset + Info->Size <= sizeof(VideoMemory));
    if (FailsNow(NoSegmentSpace))
        return STATUS_NO_MEMORY;
    *Offset = NextOffset;
    NextOffset += Info->Size;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Release(PVOID Handle, ULONG SegmentIndex, ULONGLONG OwnerCookie)
{
    return STATUS_SUCCESS;
}

static NTSTATUS
Create(HANDLE DriverAllocation, PHANDLE Allocation)
{
    DXGK_SEGMENTPREFERENCE Preferred;
    DXGK_SEGMENTBANKPREFERENCE Bank;
    DXGK_ALLOCATIONINFOFLAGS Flags;

    Preferred.Value = 0;
    Bank.Value = 0;
    Flags.Value = 0;
    return DxgkVidMmCreateContextAllocation(&Adapter, &Device, DriverAllocation, ALLOCATION_SIZE, PAGE_SIZE, 1, 0,
                                            Preferred, Bank, Flags, TRUE, Allocation);
}

static VOID
FailThenCreate(PCSTR Name, FAILURE Step)
{
    static UCHAR DriverObjects[2];
    static UCHAR Contexts[1];
    DXGKP_CONTEXT_ALLOCATION_RANGE *Entry;
    PDXGKVMM_ALLOCATION Block;
    HANDLE Allocation = NULL;
    NTSTATUS Status;

    Case = Name;
    Failure = Step;
    FailuresHit = 0;
    NextOffset = 0;
    FreedBlock = NULL;
    Status = Create(&DriverObjects[0], &Allocation);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && Allocation == NULL, "%s: the creation returns 0x%08X", Case, (unsigned)Status);
    HOST_CHECK_MSG(FailuresHit == 1, "%s: the creation did not get that far", Case);
    HOST_CHECK_MSG(FreedBlock != NULL && FreedBlock == LastBlock, "%s: the memory is not freed", Case);
    HOST_CHECK_MSG(FindEntry(FreedBlock) == NULL, "%s: the list names freed memory", Case);
    Block = FreedBlock;

    Case = "the next context";
    Status = Create(&DriverObjects[1], &Allocation);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Allocation != NULL, "%s after %s: 0x%08X", Case, Name, (unsigned)Status);
    /* The freed memory may hold anything by now, so nothing in it may decide where the context goes */
    memset(Block, 0, sizeof(*Block));
    Block->ContextAllocationHandle = Allocation;
    DxgkVidMmTagContextAllocation(Allocation, &Contexts[0]);
    Entry = FindEntry(LastBlock);
    HOST_CHECK_MSG(Entry != NULL && Entry->hContext == &Contexts[0], "after %s the search for the next context reads freed memory", Name);

    HOST_CHECK(DxgkVidMmDestroyContextAllocation(&Adapter, Allocation) == STATUS_SUCCESS);
    HOST_CHECK_MSG(FindEntry(LastBlock) == NULL, "%s after %s stays in the list", Case, Name);
    HOST_CHECK_MSG(FreedBlock == LastBlock, "%s after %s is not freed", Case, Name);
    free(Block);
    free(LastBlock);
}

int main(void)
{
    ULONG Index;

    Case = "start";
    Segment.SegmentId = 1;
    Segment.Flags.CpuVisible = 1;
    Segment.CpuBase = VideoMemory;
    Segment.Size = sizeof(VideoMemory);
    Segment.CommitLimit = sizeof(VideoMemory);
    InitializeListHead(&Segment.AllocationList);
    ExInitializeFastMutex(&Segment.Lock);
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Adapter.MiniportContext = &Miniport;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.Mms2VidMmInterface.ReservePlacement = Reserve;
    Adapter.Mms2VidMmInterface.ReleasePlacement = Release;
    Adapter.Mms2VidMmValid = TRUE;
    Adapter.GpuMmuCapsValid = TRUE;
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    KeInitializeEvent(&Adapter.VidMmDestroyWorkersDrainedEvent, NotificationEvent, TRUE);
    Device.Adapter = &Adapter;
    Device.ProcessRecord = &Process;
    Process.Adapter = &Adapter;
    DxgkpVidMmEnsureGlobalsInitialized();

    FailThenCreate("no memory for the handle", NoHandleMemory);
    FailThenCreate("no room in video memory", NoSegmentSpace);
    FailThenCreate("a failed mapping", MapFails);
    FailThenCreate("a page table update that timed out", FlushTimesOut);
    FailThenCreate("a failed initialization", InitializationFails);

    for (Index = 0; Index < DXGKP_CONTEXT_ALLOCATION_SLOTS; Index++)
        HOST_CHECK_MSG(DxgkpContextAllocationRanges[Index].Allocation == NULL, "entry %u is still in use", (unsigned)Index);
    return HOST_CHECK_DONE();
}
