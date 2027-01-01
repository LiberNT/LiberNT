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
DPT_BANK g_DxgPresentTrace;
static PDXGKVMM_ALLOCATION UpdatedContext;
static BOOLEAN CreatesContext, NoRetiredBacking;
static VOID (*OtherThread)(VOID);
static PUCHAR FreedPages;
static ULONG PageFrees, WritesToFreedPages;
static DECLSPEC_ALIGN(4096) UCHAR ProgramMemory[SIZE];
static LONG Program, ProgramLockedPages;
volatile LONG64 DxgkDiagGlobalSequence;

static VOID
RunCardUntil(ULONG Count)
{
    for (; PacketsDone < Count; PacketsDone++)
    {
        PACKET *Packet = &Packets[PacketsDone];

        if (FreedPages != NULL && Packet->Target >= FreedPages && Packet->Target < FreedPages + SIZE)
            WritesToFreedPages++;
        else if (Packet->Source != NULL)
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

PVOID NTAPI
ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T Bytes, ULONG Tag)
{
    if (NoRetiredBacking && Bytes == sizeof(DXGKVMM_RETIRED_BACKING))
    {
        NoRetiredBacking = FALSE;
        return NULL;
    }
    return malloc(Bytes ? Bytes : 1);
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

VOID NTAPI KeStackAttachProcess(PKPROCESS Process, PKAPC_STATE ApcState) { }
VOID NTAPI KeUnstackDetachProcess(PKAPC_STATE ApcState) { }
VOID NTAPI MmUnmapLockedPages(PVOID BaseAddress, PMDL Mdl) { }
VOID NTAPI IoBuildPartialMdl(PMDL Source, PMDL Target, PVOID VirtualAddress, ULONG Length) { }

VOID NTAPI
MmFreePagesFromMdl(PMDL Mdl)
{
    FreedPages = Mdl->MappedSystemVa;
    PageFrees++;
}

/* The pages of the program: the count of locked pages lives in its process */
VOID NTAPI
MmProbeAndLockPages(PMDL Mdl, KPROCESSOR_MODE AccessMode, LOCK_OPERATION Operation)
{
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
    Mdl->MappedSystemVa = ProgramMemory;
    Mdl->Process = (PEPROCESS)&Program;
    ProgramLockedPages += ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl));
}

VOID NTAPI
MmUnlockPages(PMDL Mdl)
{
    HOST_CHECK_MSG(Program > 0, "the pages are unlocked after their process is gone");
    HOST_CHECK(Mdl->Process == (PEPROCESS)&Program && (Mdl->MdlFlags & MDL_PAGES_LOCKED));
    Mdl->MdlFlags &= ~MDL_PAGES_LOCKED;
    ProgramLockedPages -= ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), MmGetMdlByteCount(Mdl));
    FreedPages = Mdl->MappedSystemVa;
    PageFrees++;
}

LONG_PTR FASTCALL
ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Program && Program > 0);
    return ++Program;
}

LONG_PTR FASTCALL
ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Program && Program > 0);
    return --Program;
}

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
        if (CreatesContext)
        {
            PDXGKVMM_ALLOCATION Context = CONTAINING_RECORD(DxgkVidMmAllocationListHead.Flink, DXGKVMM_ALLOCATION, GlobalAllocationEntry);
            BOOLEAN Unmap;

            HOST_CHECK(Context->ContextAllocation && Context->Resident);
            HOST_CHECK_MSG(DxgkpVidMmPrepareEvictionOwned(Context, &Unmap) == STATUS_DEVICE_BUSY, "new context memory can be moved while the card writes it");
        }
        if (UpdatedContext != NULL)
        {
            BOOLEAN Unmap;

            HOST_CHECK_MSG(DxgkpVidMmPrepareEvictionOwned(UpdatedContext, &Unmap) == STATUS_DEVICE_BUSY, "context memory can be moved while the card writes it");
        }
        HostSetInterruptTime(KeQueryInterruptTime() + 600ULL * 10000000);
        return STATUS_TIMEOUT;
    }
    HOST_CHECK(Header->SignalState > 0);
    if (Header->Type != NotificationEvent)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

/* What another thread does before this one gets the lock runs here */
VOID NTAPI
ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    VOID (*Other)(VOID) = OtherThread;
    KIRQL OldIrql;

    if (Other != NULL && Mutex == &Adapter->RetiredBackingLock)
    {
        OtherThread = NULL;
        Other();
    }
    OldIrql = KfRaiseIrql(APC_LEVEL);
    ExAcquireFastMutexUnsafe(Mutex);
    Mutex->OldIrql = OldIrql;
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
    ContextMemory = FreedPages = NULL;
    PageFrees = WritesToFreedPages = 0;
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
    HOST_CHECK(DxgkpVidMmZeroFillPlacement(Adapter, &Old, NULL) == STATUS_IO_TIMEOUT);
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
    CreatesContext = !Update;
    Status = CreateContextMemory(&Handle);
    CreatesContext = FALSE;
    if (Update)
    {
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Handle != NULL, "%s: the context memory is not created: 0x%08x", Name, (unsigned)Status);
        CardRuns = FALSE;
        UpdatedContext = CONTAINING_RECORD(DxgkVidMmAllocationListHead.Flink, DXGKVMM_ALLOCATION, GlobalAllocationEntry);
        HOST_CHECK(UpdatedContext->ContextAllocation);
        Status = DxgkVidMmUpdateContextAllocation(Adapter, Handle, NULL, 0);
        HOST_CHECK(UpdatedContext->SubmissionResidencyPinCount == 0);
        UpdatedContext = NULL;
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

typedef enum _EVICTION_END
{
    CardFinishes,
    CardFinishesFirst,
    CardIsReset,
    DriverStops
} EVICTION_END;

/* System memory that an eviction fills stays allocated until the card is done with it */
static VOID
EvictedOwnerLeaves(PCSTR Name, EVICTION_END End, BOOLEAN ProgramPages)
{
    PDXGKVMM_ALLOCATION Allocation;
    DXGK_ALLOCATIONINFO Info;
    HANDLE Handle;
    NTSTATUS Status;

    Setup(PARTS);
    Segment.Flags.CpuVisible = 0;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = SIZE;
    Info.SupportedWriteSegmentSet = 1;
    HOST_CHECK(DxgkpVidMmCreateSystemAllocation(Adapter, NULL, &Info, &Handle, &Allocation) == STATUS_SUCCESS);
    Program = 1;
    ProgramLockedPages = 0;
    if (ProgramPages)
    {
        Allocation->Initializing = TRUE;
        HOST_CHECK(DxgkpVidMmAttachUserSystemBacking(Allocation, ProgramMemory, UserMode) == STATUS_SUCCESS);
        Allocation->Initializing = FALSE;
        HOST_CHECK(Allocation->SystemMemory == ProgramMemory && Allocation->SysMemMdl != NULL);
        FreedPages = NULL;
        PageFrees = 0;
    }
    CardRuns = TRUE;
    HOST_CHECK(MakeResident(Allocation) == STATUS_SUCCESS && Allocation->Resident);
    CardRuns = FALSE;
    Status = DxgkpVidMmEvictOwned(Allocation);
    HOST_CHECK_MSG(Status == STATUS_IO_TIMEOUT && Allocation->Resident, "%s: the eviction returns 0x%08x", Name, (unsigned)Status);
    HOST_CHECK(PacketsDone < PacketCount && Packets[PacketsDone].Target == Allocation->SystemMemory);
    if (End == CardFinishesFirst)
        RunCard();
    DxgkVidMmDereferenceAllocation(Allocation);
    HOST_CHECK(DxgkVidMmDestroyAllocation(Adapter, Handle) == STATUS_SUCCESS);
    Program--;
    if (End != CardFinishesFirst)
    {
        DxgkVidMmReapRetiredBackings(Adapter, FALSE);
        HOST_CHECK_MSG(PageFrees == 0, "%s: the memory is freed while the card can write it", Name);
        HOST_CHECK(ProgramLockedPages == (ProgramPages ? SIZE / PAGE_SIZE : 0) && Program == (ProgramPages ? 1 : 0));
        RunCardUntil(PacketCount - 1);
        DxgkVidMmReapRetiredBackings(Adapter, FALSE);
        HOST_CHECK_MSG(PageFrees == 0, "%s: the memory is freed before the last part is done", Name);
    }
    if (End == CardFinishes)
    {
        RunCard();
        DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    }
    else if (End == CardIsReset)
    {
        Adapter->SubmittedFenceIdentityEpoch++;
        Reset();
        DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    }
    else if (End == DriverStops)
        DxgkpVidMmRetireOwnerLedger(Adapter);
    HOST_CHECK_MSG(WritesToFreedPages == 0, "%s: the card writes freed memory %u times", Name, (unsigned)WritesToFreedPages);
    HOST_CHECK_MSG(PageFrees == 1, "%s: the memory is freed %u times", Name, (unsigned)PageFrees);
    HOST_CHECK(Adapter->RetiredBackingBytes == 0 && IsListEmpty(&Adapter->RetiredBackingListHead));
    HOST_CHECK_MSG(Program == 0, "%s: the process keeps %d references", Name, (int)Program);
    HOST_CHECK_MSG(ProgramLockedPages == 0, "%s: %d pages stay counted as locked", Name, (int)ProgramLockedPages);
    Finish();
}

/* An allocation whose first eviction is given up, and whose second one needs no paging work */
static PDXGKVMM_ALLOCATION
EvictTwice(PHANDLE Handle)
{
    PDXGKVMM_ALLOCATION Allocation;
    DXGK_ALLOCATIONINFO Info;

    Segment.Flags.CpuVisible = 0;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = SIZE;
    Info.SupportedWriteSegmentSet = 1;
    HOST_CHECK(DxgkpVidMmCreateSystemAllocation(Adapter, NULL, &Info, Handle, &Allocation) == STATUS_SUCCESS);
    CardRuns = TRUE;
    HOST_CHECK(MakeResident(Allocation) == STATUS_SUCCESS && Allocation->Resident);
    CardRuns = FALSE;
    HOST_CHECK(DxgkpVidMmEvictOwned(Allocation) == STATUS_IO_TIMEOUT && Allocation->Resident);
    HOST_CHECK(PacketsDone < PacketCount && Packets[PacketsDone].Target == Allocation->SystemMemory);
    Segment.Flags.CpuVisible = 1;
    HOST_CHECK(DxgkpVidMmEvictOwned(Allocation) == STATUS_SUCCESS && !Allocation->Resident);
    HOST_CHECK(PacketsDone < PacketCount);
    return Allocation;
}

typedef enum _MEMORY_END
{
    AllocationGoes,
    OfferIsTaken,
    MemoryIsRenamed
} MEMORY_END;

static VOID
EvictedTwice(PCSTR Name, MEMORY_END End)
{
    PDXGKVMM_ALLOCATION Allocation;
    HANDLE Handle;

    Setup(PARTS);
    Allocation = EvictTwice(&Handle);
    if (End == OfferIsTaken)
    {
        Allocation->Offered = Allocation->OfferAllowDecommit = TRUE;
        DxgkpVidMmCompleteOfferedEvictionOwned(Allocation);
        HOST_CHECK(Allocation->OfferDecommitted && Allocation->SystemMemory == NULL);
    }
    else if (End == MemoryIsRenamed)
        HOST_CHECK(DxgkVidMmTryRenameForDiscard(Adapter, Allocation) == STATUS_SUCCESS);
    else
    {
        DxgkVidMmDereferenceAllocation(Allocation);
        HOST_CHECK(DxgkVidMmDestroyAllocation(Adapter, Handle) == STATUS_SUCCESS);
    }
    DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    HOST_CHECK_MSG(PageFrees == 0, "%s: the memory is freed while the card can write it", Name);
    RunCard();
    DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    HOST_CHECK_MSG(WritesToFreedPages == 0, "%s: the card writes freed memory %u times", Name, (unsigned)WritesToFreedPages);
    HOST_CHECK_MSG(PageFrees == 1, "%s: the memory is freed %u times", Name, (unsigned)PageFrees);
    HOST_CHECK(Adapter->RetiredBackingBytes == 0 && IsListEmpty(&Adapter->RetiredBackingListHead));
    if (End != AllocationGoes)
    {
        DxgkVidMmDereferenceAllocation(Allocation);
        HOST_CHECK(DxgkVidMmDestroyAllocation(Adapter, Handle) == STATUS_SUCCESS);
        HOST_CHECK(PageFrees == (End == MemoryIsRenamed ? 2 : 1));
    }
    Finish();
}

/* Without memory to note it, what the card can still write is never freed */
static VOID
EvictedWithoutMemory(VOID)
{
    PDXGKVMM_ALLOCATION Allocation;
    HANDLE Handle;

    Setup(PARTS);
    Allocation = EvictTwice(&Handle);
    DxgkVidMmDereferenceAllocation(Allocation);
    NoRetiredBacking = TRUE;
    HOST_CHECK(DxgkVidMmDestroyAllocation(Adapter, Handle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!NoRetiredBacking, "no memory: nothing was asked for");
    NoRetiredBacking = FALSE;
    HOST_CHECK(Adapter->RetiredBackingBytes == 0 && IsListEmpty(&Adapter->RetiredBackingListHead));
    RunCard();
    DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    HOST_CHECK_MSG(PageFrees == 0 && WritesToFreedPages == 0, "no memory: %u frees, %u late writes", (unsigned)PageFrees, (unsigned)WritesToFreedPages);
    Finish();
}

/* The old memory of a renamed allocation waits for the work that uses it, but not for work from before a reset */
static VOID
RenamedInUse(PCSTR Name, BOOLEAN ResetSince)
{
    PDXGKVMM_ALLOCATION Allocation;
    DXGK_ALLOCATIONINFO Info;
    HANDLE Handle;

    Setup(PARTS);
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = SIZE;
    Info.SupportedWriteSegmentSet = 1;
    HOST_CHECK(DxgkpVidMmCreateSystemAllocation(Adapter, NULL, &Info, &Handle, &Allocation) == STATUS_SUCCESS);
    Allocation->LastRefEpoch = Adapter->SubmittedFenceIdentityEpoch;
    Allocation->LastRefFenceId[NODE] = 5;
    Adapter->NodeLastCompletedFenceId[NODE] = 4;
    if (ResetSince)
        Adapter->SubmittedFenceIdentityEpoch++;
    HOST_CHECK(DxgkVidMmTryRenameForDiscard(Adapter, Allocation) == STATUS_SUCCESS);
    HOST_CHECK(Allocation->LastRefFenceId[NODE] == 0 && PageFrees == 0);
    DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    HOST_CHECK_MSG(PageFrees == (ResetSince ? 1 : 0), "%s: %u frees before the fence", Name, (unsigned)PageFrees);
    Adapter->NodeLastCompletedFenceId[NODE] = 5;
    DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    HOST_CHECK_MSG(PageFrees == 1, "%s: %u frees after the fence", Name, (unsigned)PageFrees);
    HOST_CHECK(Adapter->RetiredBackingBytes == 0 && IsListEmpty(&Adapter->RetiredBackingListHead));
    DxgkVidMmDereferenceAllocation(Allocation);
    HOST_CHECK(DxgkVidMmDestroyAllocation(Adapter, Handle) == STATUS_SUCCESS);
    HOST_CHECK(PageFrees == 2);
    Finish();
}

/* A program still holds a lock on the memory when the driver stops */
static VOID
LockedMemoryOutlivesDriver(PCSTR Name, BOOLEAN DriverGoneFirst)
{
    PDXGKVMM_ALLOCATION Allocation;
    PDXGKVMM_USER_MAPPING Mapping;
    HANDLE Handle;

    Setup(PARTS);
    Allocation = EvictTwice(&Handle);
    Mapping = ExAllocatePoolZero(NonPagedPool, sizeof(*Mapping), TAG_VIDMM_ALLOC);
    Mapping->Process = (PEPROCESS)&Program;
    Mapping->MapBase = Allocation->SystemMemory;
    Program = 1;
    Mapping->DeviceHandle = 1;
    Mapping->LockCount = 1;
    Mapping->Mdl = IoAllocateMdl(Allocation->SystemMemory, SIZE, FALSE, FALSE, NULL);
    InsertTailList(&Allocation->UserModeMappingList, &Mapping->Entry);
    Allocation->UserModeMappingCount = 1;
    Allocation->UserModeMappingRegistered = TRUE;
    InsertTailList(&DxgkVidMmUserMappingListHead, &Allocation->UserModeMappingGlobalEntry);
    Adapter->AdapterStopInProgress = 1;
    DxgkVidMmDereferenceAllocation(Allocation);
    HOST_CHECK(DxgkVidMmDestroyAllocation(Adapter, Handle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!IsListEmpty(&DxgkVidMmKeptMappingsListHead) && PageFrees == 0, "%s: the locked memory is gone", Name);
    if (DriverGoneFirst)
    {
        DxgkpVidMmRetireOwnerLedger(Adapter);
        HOST_CHECK_MSG(PageFrees == 0, "%s: the driver stop frees locked memory", Name);
        PacketsDone = PacketCount;
        DxgkVidMmReleaseKeptMappings((PEPROCESS)&Program, 1);
    }
    else
    {
        DxgkVidMmReleaseKeptMappings((PEPROCESS)&Program, 1);
        DxgkVidMmReapRetiredBackings(Adapter, FALSE);
        HOST_CHECK_MSG(PageFrees == 0, "%s: the memory is freed while the card can write it", Name);
        RunCard();
        DxgkpVidMmRetireOwnerLedger(Adapter);
    }
    HOST_CHECK_MSG(WritesToFreedPages == 0, "%s: the card writes freed memory %u times", Name, (unsigned)WritesToFreedPages);
    HOST_CHECK_MSG(PageFrees == 1, "%s: the memory is freed %u times", Name, (unsigned)PageFrees);
    HOST_CHECK(Program == 0);
    HOST_CHECK(IsListEmpty(&DxgkVidMmKeptMappingsListHead) && IsListEmpty(&Adapter->RetiredBackingListHead) && Adapter->RetiredBackingBytes == 0);
    Finish();
}

static VOID
ResetAndLateEviction(VOID)
{
    PDXGKVMM_ALLOCATION Allocation;
    HANDLE Handle;

    Adapter->SubmittedFenceIdentityEpoch++;
    Allocation = EvictTwice(&Handle);
    DxgkVidMmDereferenceAllocation(Allocation);
    HOST_CHECK(DxgkVidMmDestroyAllocation(Adapter, Handle) == STATUS_SUCCESS);
}

/* Memory that is retired after a reset is not taken for memory from before it */
static VOID
ResetDuringCleanup(VOID)
{
    Setup(PARTS);
    OtherThread = ResetAndLateEviction;
    DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    HOST_CHECK(OtherThread == NULL && PacketsDone < PacketCount);
    HOST_CHECK_MSG(PageFrees == 0, "a reset during the cleanup: the memory is freed while the card can write it");
    RunCard();
    DxgkVidMmReapRetiredBackings(Adapter, FALSE);
    HOST_CHECK_MSG(PageFrees == 1 && WritesToFreedPages == 0, "a reset during the cleanup: %u frees, %u late writes", (unsigned)PageFrees, (unsigned)WritesToFreedPages);
    Finish();
}

static BOOLEAN
ReadsZero(PDXGKVMM_ALLOCATION Allocation)
{
    PUCHAR Contents = Allocation->Resident ? Video + Allocation->SegmentOffset : Allocation->SystemMemory;
    ULONG Index;

    for (Index = 0; Index < SIZE; Index++)
    {
        if (Contents[Index] != 0)
            return FALSE;
    }
    return TRUE;
}

typedef struct _NEW_SURFACE
{
    PCSTR Name;
    ULONG Parts, FailPass, FailSubmission;
    BOOLEAN CardAnswers, Kernel, Hidden, Stopping, Primary, InSystemMemory;
} NEW_SURFACE;

static VOID
NewSurface(const NEW_SURFACE *Case)
{
    DXGK_CREATEALLOCATIONFLAGS Flags = {0};
    PDXGKVMM_ALLOCATION Allocation = NULL;
    DXGK_ALLOCATIONINFO Info;
    DXGKRNL_DEVICE Device;
    HANDLE Handle;
    NTSTATUS Status;

    Setup(Case->Parts);
    CardRuns = Case->CardAnswers;
    FailingPass = Case->FailPass;
    FailingSubmission = Case->FailSubmission;
    Segment.Flags.CpuVisible = !Case->Hidden;
    Adapter->SubmitDmaStopping = Case->Stopping;
    Adapter->NumberOfVideoPresentSources = 1;
    RtlZeroMemory(&Device, sizeof(Device));
    Device.Adapter = Adapter;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = SIZE;
    Info.SupportedWriteSegmentSet = 1;
    Info.PreferredSegment.SegmentId0 = 1;
    Status = DxgkpVidMmCreateAllocationTracked(Adapter, Case->Kernel ? NULL : &Device, &Info, NULL, 0, NULL, Flags,
                                               Case->Primary ? 0 : D3DDDI_ID_UNINITIALIZED, FALSE, &Handle, NULL, &Allocation);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the surface is not created: 0x%08x", Case->Name, (unsigned)Status);
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK_MSG(Allocation->Resident == !Case->InSystemMemory, "%s: in video memory: %u", Case->Name, Allocation->Resident);
        if (!Case->Kernel || Case->InSystemMemory)
            HOST_CHECK_MSG(ReadsZero(Allocation), "%s: the surface shows old contents", Case->Name);
        FailingPass = FailingSubmission = 0;
        Adapter->SubmitDmaStopping = 0;
        if (Case->Hidden)
            CardRuns = TRUE;
        if (!Allocation->Resident)
        {
            RtlFillMemory(Allocation->SystemMemory, SIZE, NEW_DATA);
            Status = MakeResident(Allocation);
            if (Case->Parts == 1 && PacketCount != 0)
            {
                HOST_CHECK_MSG(Status == STATUS_NO_MEMORY && !Allocation->Resident, "%s: 0x%08x while the clear is out", Case->Name, (unsigned)Status);
                RunCard();
                if (!Allocation->Resident)
                    Status = MakeResident(Allocation);
            }
            HOST_CHECK_MSG(Status == STATUS_SUCCESS && Holds(Allocation, NEW_DATA), "%s: the first use fails: 0x%08x", Case->Name, (unsigned)Status);
            RunCard();
            HOST_CHECK_MSG(Holds(Allocation, NEW_DATA), "%s: the late clear changed the surface", Case->Name);
        }
        RunCard();
        RemoveEntryList(&Allocation->GlobalAllocationEntry);
        DxgkpVidMmReleaseSegmentPlacement(Allocation);
        Reset();
        HOST_CHECK(Ledger.VidMmCore.LiveRangeCount == 0 && Ledger.VidMmCore.Segments[0].UsedSize == 0);
    }
    Finish();
}

static const NEW_SURFACE NewSurfaces[] =
{
    { "a cleared surface", PARTS, .CardAnswers = TRUE },
    { "a clear that is not done in time", PARTS, .InSystemMemory = TRUE },
    { "a clear that is not described to its end", PARTS, .FailPass = 3, .InSystemMemory = TRUE },
    { "a clear that is not sent", PARTS, .FailSubmission = 1, .InSystemMemory = TRUE },
    { "a clear that is not done in time, only the old place is free", 1, .InSystemMemory = TRUE },
    { "a primary of a program", PARTS, .Primary = TRUE, .InSystemMemory = TRUE },
    { "video memory that only the card can write", PARTS, .Hidden = TRUE, .InSystemMemory = TRUE },
    { "an adapter that stops", PARTS, .Stopping = TRUE, .InSystemMemory = TRUE },
    { "a primary of the kernel", PARTS, .Kernel = TRUE, .Primary = TRUE, .InSystemMemory = TRUE },
    { "a primary of the kernel that only the card can write", PARTS, .Kernel = TRUE, .Primary = TRUE, .Hidden = TRUE },
    { "a primary of the kernel while the adapter stops", PARTS, .Kernel = TRUE, .Primary = TRUE, .Stopping = TRUE },
};

int
main(void)
{
    ULONG Index;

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
    EvictedOwnerLeaves("an eviction that ends late", CardFinishes, FALSE);
    EvictedOwnerLeaves("an eviction that ends before its owner leaves", CardFinishesFirst, FALSE);
    EvictedOwnerLeaves("an eviction that a reset ends", CardIsReset, FALSE);
    EvictedOwnerLeaves("an eviction that the driver stop ends", DriverStops, FALSE);
    EvictedOwnerLeaves("the program's memory, an eviction that ends late", CardFinishes, TRUE);
    EvictedOwnerLeaves("the program's memory, an eviction that ends before its owner leaves", CardFinishesFirst, TRUE);
    EvictedOwnerLeaves("the program's memory, an eviction that a reset ends", CardIsReset, TRUE);
    EvictedOwnerLeaves("the program's memory, an eviction that the driver stop ends", DriverStops, TRUE);
    EvictedTwice("an allocation that is evicted twice", AllocationGoes);
    EvictedTwice("an offered allocation that is evicted twice", OfferIsTaken);
    EvictedTwice("an allocation that is evicted twice and renamed", MemoryIsRenamed);
    EvictedWithoutMemory();
    RenamedInUse("renamed memory in use", FALSE);
    RenamedInUse("renamed memory in use before a reset", TRUE);
    LockedMemoryOutlivesDriver("locked memory, unlocked before the driver is gone", FALSE);
    LockedMemoryOutlivesDriver("locked memory, unlocked after the driver is gone", TRUE);
    ResetDuringCleanup();

    for (Index = 0; Index < RTL_NUMBER_OF(NewSurfaces); Index++)
        NewSurface(&NewSurfaces[Index]);
    return HOST_CHECK_DONE();
}
