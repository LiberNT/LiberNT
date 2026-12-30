/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Video memory stays out of use while abandoned paging work can still write it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include "drivers/directx/dxgmms2/dxgmms2_private.h"
#include <hostrt.h>

#define SIZE 12288
#define PARTS 3
#define PASS_BYTES 4096
#define NODE 0
#define OLD_DATA 0x11
#define NEW_DATA 0x5A

typedef struct _PACKET
{
    ULONG FenceId;
    PUCHAR Target;
    SIZE_T Bytes;
    const UCHAR *Source;
} PACKET;

static DECLSPEC_ALIGN(4096) UCHAR Video[PARTS * SIZE], OldMemory[SIZE], NewMemory[SIZE];
static DXGMMS2_ADAPTER_CONTEXT Ledger;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_CONTEXT PagingContext;
static DXGKRNL_DEVICE Device;
static DXGKRNL_SEGMENT Segment;
static PDXGKRNL_ADAPTER Adapter;
static PACKET Packets[8];
static ULONG PacketCount, PacketsDone, NextFence;
static ULONG Passes, FailingPass, Submissions, FailingSubmission;
static BOOLEAN CardRuns;
static DXGKRNL_DMA_BUFFER Buffers[4];
static UCHAR BufferMemory[RTL_NUMBER_OF(Buffers)][65536];
static ULONG BufferCount;
static ULONG Recoveries;
static PUCHAR ContextMemory;
volatile LONG64 DxgkDiagGlobalSequence;

static VOID
RunCardUntil(ULONG Count)
{
    for (; PacketsDone < Count; PacketsDone++)
    {
        PACKET *Packet = &Packets[PacketsDone];

        if (Packet->Source != NULL)
            RtlCopyMemory(Packet->Target, Packet->Source, Packet->Bytes);
        else
            RtlZeroMemory(Packet->Target, Packet->Bytes);
        Adapter->NodeLastCompletedFenceId[NODE] = Packet->FenceId;
    }
}

static VOID
RunCard(VOID)
{
    RunCardUntil(PacketCount);
}

PDXGMMS2_ADAPTER_CONTEXT Dxgmms2ReferenceAdapterContext(DXGMMS2_ADAPTER_HANDLE Handle) { return &Ledger; }
VOID Dxgmms2DereferenceAdapterContext(PDXGMMS2_ADAPTER_CONTEXT Context) { }
BOOLEAN NTAPI DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) { }
VOID DxgkEnterSchedulerClass(PDXGKRNL_ADAPTER a) { }
VOID DxgkLeaveSchedulerClass(PDXGKRNL_ADAPTER a) { }
VOID NTAPI DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER a) { }
VOID DxgkFreeDmaBuffer(PDXGKRNL_DMA_BUFFER DmaBuffer) { HOST_CHECK(DmaBuffer >= Buffers && DmaBuffer < &Buffers[RTL_NUMBER_OF(Buffers)]); }
VOID DxgkpRequestAdapterTimeoutRecovery(PDXGKRNL_ADAPTER a) { Recoveries++; }
BOOLEAN DxgkRefreshAllocationMappings(PDXGKRNL_ADAPTER a, PDXGKVMM_ALLOCATION Allocation, BOOLEAN Flush) { return TRUE; }
BOOLEAN DxgkSubmissionResidencyPinIsHeld(volatile const LONG *PinCount) { return *PinCount != 0; }
BOOLEAN DxgkGpuVaPagingScratchAvailable(PDXGKRNL_ADAPTER a) { return FALSE; }
VOID FASTCALL KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length) { }
BOOLEAN NTAPI MmIsAddressValid(PVOID VirtualAddress) { return FALSE; }
PETHREAD NTAPI PsGetCurrentThread(VOID) { return (PETHREAD)(ULONG_PTR)0x1000; }

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { }
BOOLEAN DxgkReserveKmdCall(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkReleaseReservedKmdCall(PDXGKRNL_ADAPTER a) { }
BOOLEAN DxgkReferenceAdapter(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkDereferenceAdapter(PDXGKRNL_ADAPTER a) { }
VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType) { WorkItem->WorkerRoutine(WorkItem->Parameter); }

NTSTATUS NTAPI
PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes, HANDLE ProcessHandle,
                     PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    return STATUS_INSUFFICIENT_RESOURCES;
}

PMDL NTAPI
MmAllocatePagesForMdlEx(PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Skip, SIZE_T Bytes, MEMORY_CACHING_TYPE CacheType, ULONG Flags)
{
    PMDL Mdl = ExAllocatePoolZero(NonPagedPool, sizeof(MDL) + Bytes, 'ldMT');

    Mdl->ByteCount = (ULONG)Bytes;
    Mdl->MappedSystemVa = Mdl + 1;
    return Mdl;
}

PVOID NTAPI
MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType, PVOID RequestedAddress, ULONG BugCheck, ULONG Priority)
{
    return Mdl->MappedSystemVa;
}

VOID NTAPI MmUnmapLockedPages(PVOID BaseAddress, PMDL Mdl) { }
VOID NTAPI IoBuildPartialMdl(PMDL Source, PMDL Target, PVOID VirtualAddress, ULONG Length) { }

VOID NTAPI MmFreePagesFromMdl(PMDL Mdl) { }

PVOID NTAPI
MmAllocateContiguousMemorySpecifyCache(SIZE_T Bytes, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE CacheType)
{
    return NULL;
}

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID BaseAddress)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = (LONGLONG)(ULONG_PTR)BaseAddress;
    return Address;
}

NTSTATUS NTAPI
DxgkAllocateDmaBufferWithPrivateData(PDXGKRNL_ADAPTER a, ULONG Bytes, ULONG PrivateBytes, PDXGKRNL_DMA_BUFFER *Out)
{
    ULONG Index = BufferCount++ % RTL_NUMBER_OF(Buffers);

    HOST_CHECK(Bytes <= sizeof(BufferMemory[0]) && PrivateBytes == 0);
    RtlZeroMemory(&Buffers[Index], sizeof(Buffers[Index]));
    Buffers[Index].VirtualAddress = BufferMemory[Index];
    Buffers[Index].Capacity = Bytes;
    *Out = &Buffers[Index];
    return STATUS_SUCCESS;
}

/* The driver describes one page of the work in each buffer */
static NTSTATUS APIENTRY
BuildPagingBuffer(CONST HANDLE Context, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    PACKET *Packet = Args->pDmaBuffer;
    SIZE_T Total = SIZE;

    if (++Passes == FailingPass)
        return STATUS_UNSUCCESSFUL;
    RtlZeroMemory(Packet, sizeof(*Packet));
    Packet->Bytes = PASS_BYTES;
    switch (Args->Operation)
    {
        case DXGK_OPERATION_FILL:
            Total = Args->Fill.FillSize;
            Packet->Target = Video + Args->Fill.Destination.SegmentAddress.QuadPart;
            break;
        case DXGK_OPERATION_TRANSFER:
            Total = Args->Transfer.TransferSize;
            if (Args->Transfer.Source.SegmentId == 0)
            {
                Packet->Target = Video + Args->Transfer.Destination.SegmentAddress.QuadPart;
                Packet->Source = MmGetMdlVirtualAddress(Args->Transfer.Source.pMdl);
            }
            else
            {
                HOST_CHECK(Args->Transfer.Destination.SegmentId == 0);
                Packet->Target = MmGetMdlVirtualAddress(Args->Transfer.Destination.pMdl);
                Packet->Source = Video + Args->Transfer.Source.SegmentAddress.QuadPart;
            }
            Packet->Source += Args->MultipassOffset;
            break;
        case DXGK_OPERATION_INIT_CONTEXT_RESOURCE:
            ContextMemory = Packet->Target = Video + Args->InitContextResource.Destination.SegmentAddress.QuadPart;
            break;
        case DXGK_OPERATION_UPDATE_CONTEXT_ALLOCATION:
            Packet->Target = ContextMemory;
            break;
        default:
            HOST_CHECK_MSG(FALSE, "unexpected paging operation %d", (int)Args->Operation);
            return STATUS_NOT_SUPPORTED;
    }
    Packet->Target += Args->MultipassOffset;
    Args->MultipassOffset += PASS_BYTES;
    Args->pDmaBuffer = Packet + 1;
    return Args->MultipassOffset < Total ? STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER : STATUS_SUCCESS;
}

NTSTATUS
VidSchSubmitCommandTracked(PDXGKRNL_ADAPTER a, ULONG Node, ULONG Engine, PDXGKRNL_DMA_BUFFER DmaBuffer, CONST VOID *PrivateData,
                           ULONG PrivateDataSize, CONST DXGK_ALLOCATIONLIST *Allocations, ULONG AllocationCount,
                           CONST D3DDDI_PATCHLOCATIONLIST *Patches, ULONG PatchCount, HANDLE hDevice, HANDLE hContext, LONG Priority,
                           const DXGKRNL_TRACK_DMA_ARGS *TrackArgs, ULONG Flags, ULONG VidPnSourceId, ULONG *OutFenceId)
{
    HOST_CHECK(Node == NODE && PacketCount < RTL_NUMBER_OF(Packets));
    if (++Submissions == FailingSubmission)
    {
        *OutFenceId = 0;
        return STATUS_UNSUCCESSFUL;
    }
    Packets[PacketCount] = *(PACKET *)DmaBuffer->VirtualAddress;
    Packets[PacketCount].FenceId = *OutFenceId = ++NextFence;
    PacketCount++;
    if (CardRuns)
        RunCard();
    return STATUS_SUCCESS;
}

/* The card reports nothing until the wait is over */
NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Object == &Adapter->FenceProgressEvent)
    {
        HostSetInterruptTime(KeQueryInterruptTime() + 600ULL * 10000000);
        return STATUS_TIMEOUT;
    }
    HOST_CHECK(Header->SignalState > 0);
    if (Header->Type != NotificationEvent)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

static VOID
Setup(ULONG Parts)
{
    DXGMMS2_VIDMM_SEGMENT_DESC_V1 Desc;
    PDXGMMS2_VIDMM_INTERFACE_V1 VidMm;

    Adapter = ExAllocatePoolZero(NonPagedPool, sizeof(*Adapter), 'tseT');
    RtlZeroMemory(&Segment, sizeof(Segment));
    RtlZeroMemory(&Ledger, sizeof(Ledger));
    RtlFillMemory(Video, sizeof(Video), 0xEE);
    RtlFillMemory(OldMemory, SIZE, OLD_DATA);
    RtlFillMemory(NewMemory, SIZE, NEW_DATA);
    PacketCount = PacketsDone = NextFence = Passes = FailingPass = Submissions = FailingSubmission = Recoveries = 0;
    CardRuns = FALSE;
    ContextMemory = NULL;
    DxgkpVidMmEnsureGlobalsInitialized();
    ExInitializeFastMutex(&Segment.Lock);
    ExInitializeFastMutex(&DxgkVidMmPolicyLock);
    InitializeListHead(&Segment.AllocationList);
    Segment.SegmentId = 1;
    Segment.Size = Segment.CommitLimit = (ULONGLONG)Parts * SIZE;
    Segment.Flags.CpuVisible = 1;
    Segment.CpuBase = Video;
    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION_WDDM2_0;
    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = BuildPagingBuffer;
    PagingContext.hMiniportContext = &PagingContext;
    KeInitializeEvent(&Adapter->FenceProgressEvent, NotificationEvent, FALSE);
    KeInitializeSpinLock(&Adapter->SubmitDmaLock);
    KeInitializeMutex(&Adapter->SwizzlingRangeLock, 0);
    KeInitializeEvent(&Adapter->VidMmDestroyWorkersDrainedEvent, NotificationEvent, TRUE);
    ExInitializeFastMutex(&Adapter->RetiredBackingLock);
    InitializeListHead(&Adapter->RetiredBackingListHead);
    Adapter->SubmittedFenceIdentityEpoch = 1;
    Adapter->State = DxgkAdapterStateStarted;
    Adapter->MiniportCallbacksValid = 1;
    RtlZeroMemory(&Device, sizeof(Device));
    Device.Adapter = Adapter;
    Adapter->MiniportContext = &Miniport;
    Adapter->MiniportDeviceContext = Adapter;
    Adapter->PagingSystemContext = &PagingContext;
    Adapter->NodeCount = 1;
    Adapter->Segments = &Segment;
    Adapter->SegmentCount = 1;

    Ledger.Signature = DXGMMS2_ADAPTER_SIGNATURE;
    HOST_CHECK(NT_SUCCESS(Dxgmms2VidMmInitializeContext(&Ledger)));
    VidMm = &Adapter->Mms2VidMmInterface;
    VidMm->Size = DXGMMS2_VIDMM_INTERFACE_V1_SIZE;
    VidMm->Version = DXGMMS2_VIDMM_VERSION_1;
    HOST_CHECK(NT_SUCCESS(Dxgmms2QueryVidMmInterface(&Ledger, VidMm)));
    RtlZeroMemory(&Desc, sizeof(Desc));
    Desc.Size = Desc.CommitLimit = Segment.Size;
    Desc.Flags = DXGMMS2_VIDMM_SEGMENT_CPU_VISIBLE;
    HOST_CHECK(NT_SUCCESS(VidMm->Start(VidMm->VidMmHandle, 1)));
    HOST_CHECK(NT_SUCCESS(VidMm->SetSegment(VidMm->VidMmHandle, 0, &Desc)));
    Adapter->Mms2VidMmValid = 1;
}

static VOID
Finish(VOID)
{
    Dxgmms2VidMmTeardownContext(&Ledger);
    ExFreePool(Adapter);
}

static VOID
NewAllocation(PDXGKVMM_ALLOCATION Allocation, PVOID Contents)
{
    RtlZeroMemory(Allocation, sizeof(*Allocation));
    DxgkpVidMmInitializeAllocationLifetime(Allocation);
    KeInitializeMutex(&Allocation->ResidencyLock, 0);
    InitializeListHead(&Allocation->SegmentEntry);
    Allocation->Adapter = Adapter;
    Allocation->Size = SIZE;
    Allocation->Alignment = PAGE_SIZE;
    Allocation->SystemMemory = Contents;
}

static NTSTATUS
MakeResident(PDXGKVMM_ALLOCATION Allocation)
{
    NTSTATUS Status = DxgkVidMmTryPlaceInSegment(&Segment, Allocation);

    if (!NT_SUCCESS(Status))
        return Status;
    return DxgkpVidMmCompleteResidencyOwned(Allocation, Adapter, FALSE, NULL);
}

static BOOLEAN
Holds(PDXGKVMM_ALLOCATION Allocation, UCHAR Value)
{
    ULONG Index;

    if (!Allocation->Resident)
        return FALSE;
    for (Index = 0; Index < SIZE; Index++)
    {
        if (Video[Allocation->SegmentOffset + Index] != Value)
            return FALSE;
    }
    return TRUE;
}

static VOID
Abandon(PDXGKVMM_ALLOCATION Allocation, BOOLEAN Upload)
{
    NTSTATUS Status;

    NewAllocation(Allocation, Upload ? OldMemory : NULL);
    if (Upload)
        Allocation->Swizzled = Allocation->BackingLinear = TRUE;
    Status = MakeResident(Allocation);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && !Allocation->Resident, "abandoned work: 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(PacketCount != 0 && PacketsDone == 0, "abandoned work: %u packets sent, %u done", (unsigned)PacketCount, (unsigned)PacketsDone);
}

static VOID
LateWrite(PCSTR Name, BOOLEAN Upload, ULONG FailPass, ULONG FailSubmission, BOOLEAN SameObject)
{
    DXGKVMM_ALLOCATION Old, New;
    PDXGKVMM_ALLOCATION Next = SameObject ? &Old : &New;
    NTSTATUS Status;

    Setup(PARTS);
    FailingPass = FailPass;
    FailingSubmission = FailSubmission;
    Abandon(&Old, Upload);
    FailingPass = FailingSubmission = 0;
    NewAllocation(Next, NewMemory);
    Status = MakeResident(Next);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Holds(Next, NEW_DATA), "%s: the next allocation is not placed: 0x%08x", Name, (unsigned)Status);
    RunCard();
    HOST_CHECK_MSG(Holds(Next, NEW_DATA), "%s: the late write changed the next allocation", Name);
    DxgkpVidMmReleaseSegmentPlacement(Next);
    Finish();
}

static VOID
ShortOfMemory(VOID)
{
    DXGKVMM_ALLOCATION Old, New;
    ULONGLONG Victim = 0;
    NTSTATUS Status;

    Setup(1);
    Abandon(&Old, FALSE);
    HOST_CHECK_MSG(!Adapter->Mms2VidMmInterface.FindEvictionCandidate(Adapter->Mms2VidMmInterface.VidMmHandle, 0, 0, &Victim),
                   "short of memory: the range of the late write is offered for eviction");
    NewAllocation(&New, NewMemory);
    Status = MakeResident(&New);
    HOST_CHECK_MSG(Status == STATUS_NO_MEMORY && !New.Resident, "short of memory: 0x%08x while the write is out", (unsigned)Status);
    if (New.Resident)
        DxgkpVidMmReleaseSegmentPlacement(&New);
    RunCard();
    Status = MakeResident(&New);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Holds(&New, NEW_DATA), "short of memory: 0x%08x after the write", (unsigned)Status);
    HOST_CHECK(Ledger.VidMmCore.LiveRangeCount == 1);
    DxgkpVidMmReleaseSegmentPlacement(&New);
    HOST_CHECK(Ledger.VidMmCore.LiveRangeCount == 0 && Ledger.VidMmCore.Segments[0].UsedSize == 0);
    Finish();
}

/* The reset ends all work without completing its fences */
static VOID
Reset(VOID)
{
    NTSTATUS Status;

    PacketsDone = PacketCount;
    Adapter->VidMmDestroyQueuesBlocked = 1;
    Adapter->KmdExclusiveOwnerThread = PsGetCurrentThread();
    Status = DxgkVidMmRecoverFromTimeout(Adapter);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "reset: 0x%08x", (unsigned)Status);
    Adapter->KmdExclusiveOwnerThread = NULL;
    Adapter->VidMmDestroyQueuesBlocked = 0;
}

static VOID
ResetWithoutCompletion(VOID)
{
    DXGKVMM_ALLOCATION Old, New;
    NTSTATUS Status;

    Setup(1);
    Abandon(&Old, FALSE);
    NewAllocation(&New, NewMemory);
    Status = MakeResident(&New);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "reset: the range is used before the reset");
    if (New.Resident)
        DxgkpVidMmReleaseSegmentPlacement(&New);
    Reset();
    HOST_CHECK_MSG(Ledger.VidMmCore.LiveRangeCount == 0, "reset: %u ranges stay out of use", (unsigned)Ledger.VidMmCore.LiveRangeCount);
    Status = MakeResident(&New);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Holds(&New, NEW_DATA), "reset: 0x%08x after the reset", (unsigned)Status);
    DxgkpVidMmReleaseSegmentPlacement(&New);
    Finish();
}

static VOID
TwoRanges(VOID)
{
    DXGKVMM_ALLOCATION First, Second, New[2];
    ULONG FirstPackets;

    Setup(2);
    Abandon(&First, FALSE);
    FirstPackets = PacketCount;
    Abandon(&Second, FALSE);
    HOST_CHECK_MSG(Ledger.VidMmCore.LiveRangeCount == 2, "two ranges: %u are kept", (unsigned)Ledger.VidMmCore.LiveRangeCount);
    RunCardUntil(FirstPackets);
    NewAllocation(&New[0], NewMemory);
    NewAllocation(&New[1], NewMemory);
    HOST_CHECK(MakeResident(&New[0]) == STATUS_SUCCESS && New[0].SegmentOffset == 0);
    HOST_CHECK_MSG(MakeResident(&New[1]) == STATUS_NO_MEMORY, "two ranges: the second one is used before its work is done");
    if (New[1].Resident)
        DxgkpVidMmReleaseSegmentPlacement(&New[1]);
    RunCardUntil(PacketCount - 1);
    HOST_CHECK_MSG(MakeResident(&New[1]) == STATUS_NO_MEMORY, "two ranges: the second one is used before its last part is done");
    if (New[1].Resident)
        DxgkpVidMmReleaseSegmentPlacement(&New[1]);
    RunCard();
    HOST_CHECK(MakeResident(&New[1]) == STATUS_SUCCESS && New[1].SegmentOffset == SIZE);
    HOST_CHECK_MSG(Holds(&New[0], NEW_DATA) && Holds(&New[1], NEW_DATA), "two ranges: a late write changed the next allocation");
    HOST_CHECK(Ledger.VidMmCore.LiveRangeCount == 2 && Ledger.VidMmCore.Segments[0].UsedSize == 2 * SIZE);
    Reset();
    HOST_CHECK_MSG(Ledger.VidMmCore.LiveRangeCount == 2, "two ranges: the reset takes ranges that have a new owner");
    DxgkpVidMmReleaseSegmentPlacement(&New[0]);
    DxgkpVidMmReleaseSegmentPlacement(&New[1]);
    HOST_CHECK(Ledger.VidMmCore.LiveRangeCount == 0 && Ledger.VidMmCore.Segments[0].UsedSize == 0);
    Finish();
}

static VOID
OwnerLeavesLater(VOID)
{
    DXGKVMM_ALLOCATION Old, New;
    NTSTATUS Status;

    Setup(PARTS);
    CardRuns = TRUE;
    NewAllocation(&Old, NULL);
    HOST_CHECK(MakeResident(&Old) == STATUS_SUCCESS && Holds(&Old, 0));
    CardRuns = FALSE;
    HOST_CHECK(DxgkpVidMmZeroFillPlacement(Adapter, &Old) == STATUS_IO_TIMEOUT);
    DxgkpVidMmReleaseSegmentPlacement(&Old);
    NewAllocation(&New, NewMemory);
    Status = MakeResident(&New);
    HOST_CHECK(Status == STATUS_SUCCESS);
    RunCard();
    HOST_CHECK_MSG(Holds(&New, NEW_DATA), "owner evicted later: the late write changed the next allocation");
    DxgkpVidMmReleaseSegmentPlacement(&New);
    Finish();
}

static VOID
FinishedWork(VOID)
{
    DXGKVMM_ALLOCATION Old, New;

    Setup(1);
    CardRuns = TRUE;
    NewAllocation(&Old, NULL);
    HOST_CHECK(MakeResident(&Old) == STATUS_SUCCESS && Holds(&Old, 0));
    DxgkpVidMmReleaseSegmentPlacement(&Old);
    HOST_CHECK_MSG(Ledger.VidMmCore.LiveRangeCount == 0, "finished work keeps its range");
    NewAllocation(&New, NewMemory);
    HOST_CHECK(MakeResident(&New) == STATUS_SUCCESS && Holds(&New, NEW_DATA));
    DxgkpVidMmReleaseSegmentPlacement(&New);
    Finish();
}

static VOID NTAPI
StopLedger(DXGMMS2_VIDMM_HANDLE Handle)
{
    HOST_CHECK_MSG(Ledger.VidMmCore.LiveRangeCount == 0, "driver stop: %u ranges were not given back", (unsigned)Ledger.VidMmCore.LiveRangeCount);
    Dxgmms2VidMmStopAdapter(&Ledger);
}

static VOID
DriverStop(VOID)
{
    DXGKVMM_ALLOCATION Old;

    Setup(PARTS);
    Abandon(&Old, FALSE);
    Adapter->Mms2VidMmInterface.Stop = StopLedger;
    DxgkpVidMmRetireOwnerLedger(Adapter);
    HOST_CHECK(Ledger.VidMmCore.LiveRangeCount == 0 && !Ledger.VidMmCore.Started);
    HOST_CHECK(Adapter->Mms2VidMmValid == 0);
    Finish();
}

static NTSTATUS
CreateContextMemory(PHANDLE Handle)
{
    static UCHAR DriverAllocation;
    DXGK_SEGMENTPREFERENCE Preferred = {0};
    DXGK_SEGMENTBANKPREFERENCE Bank = {0};
    DXGK_ALLOCATIONINFOFLAGS Flags = {0};

    return DxgkVidMmCreateContextAllocation(Adapter, &Device, &DriverAllocation, SIZE, PAGE_SIZE, 1, 0, Preferred, Bank, Flags, FALSE, Handle);
}

/* The memory of a context is written by paging work of its own */
static VOID
ContextLeaves(PCSTR Name, BOOLEAN Update)
{
    DXGKVMM_ALLOCATION New;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    Setup(PARTS);
    CardRuns = Update;
    Status = CreateContextMemory(&Handle);
    if (Update)
    {
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Handle != NULL, "%s: the context memory is not created: 0x%08x", Name, (unsigned)Status);
        CardRuns = FALSE;
        Status = DxgkVidMmUpdateContextAllocation(Adapter, Handle, NULL, 0);
    }
    HOST_CHECK_MSG(Status == STATUS_IO_TIMEOUT, "%s: 0x%08x", Name, (unsigned)Status);
    if (Update)
        HOST_CHECK(DxgkVidMmDestroyContextAllocation(Adapter, Handle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ContextMemory == Video && PacketsDone < PacketCount, "%s: no work is out", Name);
    HOST_CHECK_MSG(Ledger.VidMmCore.LiveRangeCount == 1, "%s: %u ranges are kept", Name, (unsigned)Ledger.VidMmCore.LiveRangeCount);
    NewAllocation(&New, NewMemory);
    Status = MakeResident(&New);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Holds(&New, NEW_DATA), "%s: the next allocation is not placed: 0x%08x", Name, (unsigned)Status);
    RunCard();
    HOST_CHECK_MSG(Holds(&New, NEW_DATA), "%s: the late write changed the next allocation", Name);
    DxgkpVidMmReleaseSegmentPlacement(&New);
    Finish();
}

/* An older fence that is noted late does not replace a newer one */
static VOID
TwoUpdates(VOID)
{
    DXGKRNL_PAGING_OP Op;
    DXGKVMM_ALLOCATION Old;

    Setup(1);
    NewAllocation(&Old, NULL);
    HOST_CHECK(NT_SUCCESS(DxgkVidMmTryPlaceInSegment(&Segment, &Old)));
    ContextMemory = Video;
    Old.UnfinishedPagingFenceId = 100;
    RtlZeroMemory(&Op, sizeof(Op));
    Op.Type = DxgkPagingOpUpdateContextAllocation;
    Op.Allocation = &Old;
    HOST_CHECK(DxgkPagingExecuteSynchronous(Adapter, NULL, &Op) == STATUS_IO_TIMEOUT);
    HOST_CHECK_MSG(PacketCount != 0 && Old.UnfinishedPagingFenceId == 100, "two updates: fence %u stays", (unsigned)Old.UnfinishedPagingFenceId);
    NextFence = 100;
    HOST_CHECK(DxgkPagingExecuteSynchronous(Adapter, NULL, &Op) == STATUS_IO_TIMEOUT);
    HOST_CHECK_MSG((ULONG)Old.UnfinishedPagingFenceId == NextFence, "two updates: fence %u stays", (unsigned)Old.UnfinishedPagingFenceId);
    RunCard();
    DxgkpVidMmReleaseSegmentPlacement(&Old);
    HOST_CHECK(Ledger.VidMmCore.LiveRangeCount == 0);
    Finish();
}

int
main(void)
{
    LateWrite("fill", FALSE, 0, 0, FALSE);
    LateWrite("upload", TRUE, 0, 0, FALSE);
    LateWrite("fill that is not described to its end", FALSE, 3, 0, FALSE);
    LateWrite("fill that is not sent to its end", FALSE, 0, 2, FALSE);
    LateWrite("reused allocation object", FALSE, 0, 0, TRUE);
    ShortOfMemory();
    ResetWithoutCompletion();
    TwoRanges();
    OwnerLeavesLater();
    FinishedWork();
    DriverStop();
    ContextLeaves("context memory that is not initialized in time", FALSE);
    ContextLeaves("context memory that is not updated in time", TRUE);
    TwoUpdates();
    return HOST_CHECK_DONE();
}
