/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A finished paging buffer comes back to the update that waits for it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef __MINGW_ATTRIB_UNUSED
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#endif
#include "drivers/directx/dxgkrnl/tracked_work_core.c"
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"
#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

#define RENDER_NODE 0
#define PAGING_NODE 3
#define POOL_BUFFERS 4
#define PICTURES 2
#define CHILD_UID 7

typedef enum _FINISH
{
    FinishBeforeWorker,
    FinishWhileWorkerWaits,
    FinishBeforeCommit,
    FailWhileWorkerWaits,
    FinishDuringMonitorPower
} FINISH;

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKVMM_ALLOCATION Primary[PICTURES];
static DXGKRNL_DMA_BUFFER PagingBuffer[POOL_BUFFERS];
static UCHAR BufferMemory[PAGE_SIZE];
static PDXGKRNL_SUBMIT_DMA_BUFFER PagingEntry[POOL_BUFFERS];
static ULONG64 Shown[PICTURES];
static ULONG ShownCount;
static FINISH Finish;
static ULONG Updates;
static DEVICE_OBJECT ChildPdo;
static DXGK_CHILD_PDO_EXTENSION Child;
static ULONG Delays;
static ULONG MonitorCalls;
static BOOLEAN OtherWaiter;
static BOOLEAN FinishInWait;
static PDXGKRNL_DMA_BUFFER OtherBuffer;

DPT_BANK g_DxgPresentTrace;

static ULONG
PoolCount(VOID)
{
    PLIST_ENTRY Link;
    ULONG Count = 0;

    for (Link = Adapter.PagingBufferPoolList.Flink; Link != &Adapter.PagingBufferPoolList; Link = Link->Flink)
        ++Count;
    return Count;
}

static VOID
FinishPaging(VOID)
{
    Adapter.NodeLastCompletedFenceId[PAGING_NODE] = POOL_BUFFERS;
    DxgkRetireCompletedDmaBuffers(&Adapter);
}

NTSTATUS
NTAPI
KeWaitForSingleObject(
    PVOID Object,
    KWAIT_REASON WaitReason,
    KPROCESSOR_MODE WaitMode,
    BOOLEAN Alertable,
    PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Object == &Adapter.KmdExclusiveMutex || Object == &Adapter.MiniportCallbackMutex)
    {
        Header->SignalState--;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Object == &Adapter.PagingBufferPoolEvent && Timeout != NULL);
    if (OtherWaiter)
    {
        OtherWaiter = FALSE;
        FinishInWait = TRUE;
        HOST_CHECK(DxgkAcquirePagingDmaBuffer(&Adapter, &OtherBuffer) == STATUS_SUCCESS);
    }
    else if (FinishInWait)
    {
        FinishInWait = FALSE;
        FinishPaging();
        HostRunWorkItems();
    }
    if (Header->SignalState == 0)
        return STATUS_TIMEOUT;
    Header->SignalState = 0;
    return STATUS_SUCCESS;
}

/* The monitor power change waits here for the update that is in a driver call */
NTSTATUS
NTAPI
KeDelayExecutionThread(
    KPROCESSOR_MODE WaitMode,
    BOOLEAN Alertable,
    PLARGE_INTEGER Interval)
{
    HOST_CHECK(Finish == FinishDuringMonitorPower);
    if (++Delays > 1)
        HostFail("the update still holds %d driver calls", (int)Adapter.KmdActiveCalls);
    HOST_CHECK_MSG(MonitorCalls == 0, "the monitor changes its power during a driver call");
    HOST_CHECK_MSG(!DxgkAcquireKmdCall(&Adapter), "a new call is let in during the power change");
    HOST_CHECK_MSG(DxgkAcquireKmdCallForDispatch(&Adapter), "queued paging work is not sent during the power change");
    DxgkReleaseKmdCall(&Adapter);
    HostRunWorkItems();
    return STATUS_SUCCESS;
}

static NTSTATUS
APIENTRY
SetMonitorPower(
    const HANDLE Context,
    ULONG DeviceUid,
    DEVICE_POWER_STATE State,
    POWER_ACTION Action)
{
    HOST_CHECK(DeviceUid == CHILD_UID && State == PowerDeviceD3);
    HOST_CHECK(Adapter.KmdActiveCalls == 1);
    ++MonitorCalls;
    return STATUS_SUCCESS;
}

POWER_STATE
NTAPI
PoSetPowerState(
    PDEVICE_OBJECT DeviceObject,
    POWER_STATE_TYPE Type,
    POWER_STATE State)
{
    return State;
}

VOID
DxgkVidMmKickDeferredDestroyBatches(PDXGKRNL_ADAPTER KickAdapter)
{
}

static VOID
NTAPI
Kick(PVOID Context)
{
    InterlockedExchange(&Adapter.SchedulerClassKickQueued, 0);
}

BOOLEAN
DxgkVidMmDuplicateAllocationReference(PDXGKVMM_ALLOCATION Allocation)
{
    return TRUE;
}

VOID
DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation)
{
}

PHYSICAL_ADDRESS
DxgkVidMmGetAllocationPrimaryAddress(PDXGKVMM_ALLOCATION Allocation)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = 0x1000 * (1 + (Allocation - Primary));
    return Address;
}

VOID
DxgkVidMmReapRetiredBackings(PDXGKRNL_ADAPTER ReapAdapter, BOOLEAN Force)
{
}

VOID
DxgkVidMmTrackedWorkEnded(PDXGKRNL_ADAPTER WorkAdapter, PDXGKVMM_ALLOCATION *Allocations, UINT Count)
{
    HOST_CHECK(Count == 0);
}

VOID
DxgkSyncObjectReleaseTrackedSignal(PVOID SyncObject, BOOLEAN Cancelled, ULONG64 Value)
{
}

static VOID
Update(VOID)
{
    PDXGKRNL_DMA_BUFFER Buffer[POOL_BUFFERS];
    NTSTATUS UpdateStatus;
    ULONG Index;

    ++Updates;
    for (Index = 0; Index < POOL_BUFFERS; ++Index)
    {
        UpdateStatus = DxgkAcquirePagingDmaBuffer(&Adapter, &Buffer[Index]);
        HOST_CHECK_MSG(UpdateStatus == STATUS_SUCCESS, "finish %d: update %u gets no paging buffer 0x%08x", Finish,
                       (unsigned)Index, (unsigned)UpdateStatus);
        if (!NT_SUCCESS(UpdateStatus))
            break;
    }
    while (Index != 0)
        DxgkFreeDmaBuffer(Buffer[--Index]);
}

/* The worker stands here until the update that owns the transaction is done */
NTSTATUS
DxgkpProgramSharedPrimaryScanout(
    PDXGKRNL_ADAPTER ScanoutAdapter,
    PDXGKVMM_ALLOCATION Allocation,
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    D3DKMT_HANDLE AllocationHandle,
    ULONG64 PresentId,
    D3DDDI_FLIPINTERVAL_TYPE FlipInterval,
    PDXGKRNL_DEVICE Device,
    ULONG_PTR Window,
    ULONG64 CompositorGeneration,
    BOOLEAN RetiredFlip)
{
    ULONG Index;

    if (ShownCount == 0)
    {
        if (Finish == FinishWhileWorkerWaits || Finish == FinishDuringMonitorPower)
            FinishPaging();
        if (Finish == FailWhileWorkerWaits)
        {
            for (Index = 0; Index < POOL_BUFFERS; ++Index)
                HOST_CHECK(DxgkFailTrackedDmaBuffer(&Adapter, PagingEntry[Index]));
        }
        Update();
        if (Finish == FinishDuringMonitorPower)
            DxgkReleaseKmdCall(&Adapter);
    }
    HOST_CHECK(ShownCount < PICTURES);
    if (ShownCount < PICTURES)
        Shown[ShownCount++] = PresentId;
    return STATUS_SUCCESS;
}

static VOID
Reset(VOID)
{
    ULONG Index;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(PagingBuffer, sizeof(PagingBuffer));
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.NodeCount = PAGING_NODE + 1;
    Adapter.DmaBufferCacheStopping = 1;
    InitializeListHead(&Adapter.SubmitDmaListHead);
    InitializeListHead(&Adapter.SubmitDmaRetireListHead);
    InitializeListHead(&Adapter.DmaBufferDestroyListHead);
    InitializeListHead(&Adapter.PagingBufferPoolList);
    KeInitializeEvent(&Adapter.PagingBufferPoolEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Adapter.SubmitDmaRetireDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter.SubmitDmaReservationsDrainedEvent, NotificationEvent, TRUE);
    ExInitializeRundownProtection(&Adapter.SharedSurfaceRundown);
    ExInitializeRundownProtection(&Adapter.RundownRef);
    ExInitializeRundownProtection(&Adapter.RemoveRundownRef);
    KeInitializeMutex(&Adapter.KmdExclusiveMutex, 0);
    KeInitializeMutex(&Adapter.MiniportCallbackMutex, 0);
    ExInitializeWorkItem(&Adapter.SchedulerClassKickWorkItem, Kick, NULL);
    Adapter.MiniportCallbacksValid = 1;
    Adapter.DevicePowerState = PowerDeviceD0;
    Miniport.InitData.s.DxgkDdiSetPowerState = SetMonitorPower;
    RtlZeroMemory(&Child, sizeof(Child));
    Child.ParentAdapter = &Adapter;
    Child.Descriptor.ChildUid = CHILD_UID;
    Child.DevicePowerState = PowerDeviceD0;
    Delays = 0;
    MonitorCalls = 0;
    ExInitializeWorkItem(&Adapter.SubmitDmaRetireWorkItem, DxgkpRetireSubmittedDmaBuffersWorker, &Adapter);
    for (Index = 0; Index < POOL_BUFFERS; ++Index)
    {
        PagingBuffer[Index].OwnerAdapter = &Adapter;
        PagingBuffer[Index].PagingPoolOwned = TRUE;
        PagingBuffer[Index].Capacity = PAGE_SIZE;
        PagingBuffer[Index].VirtualAddress = BufferMemory;
        DxgkFreeDmaBuffer(&PagingBuffer[Index]);
    }
    ShownCount = 0;
    Updates = 0;
}

static PDXGKRNL_SUBMIT_DMA_BUFFER
Submit(
    ULONG Node,
    ULONG Fence,
    PDXGKRNL_DMA_BUFFER Buffer,
    PDXGKVMM_ALLOCATION Picture)
{
    PDXGKRNL_SUBMIT_DMA_BUFFER Entry;
    DXGKRNL_TRACK_DMA_ARGS Args;
    NTSTATUS Status;

    RtlZeroMemory(&Args, sizeof(Args));
    Args.DmaBuffer = Buffer;
    Args.NodeOrdinal = Node;
    Args.SubmissionFenceId = Fence;
    if (Picture != NULL)
    {
        Picture->Adapter = &Adapter;
        Args.HoldSharedSurfaceRundown = TRUE;
        Args.PresentId = Fence;
        Args.SourceAllocation = Picture;
        Args.SourceAllocationHandle = (HANDLE)Picture;
        Args.ProgramSourceScanoutOnRetire = TRUE;
    }
    Status = DxgkPrepareTrackedDmaBuffer(&Adapter, &Args, &Entry);
    if (!NT_SUCCESS(Status))
        HostFail("submission not tracked 0x%08x", (unsigned)Status);
    if (Picture != NULL)
        DxgkTakeTrackedSurface(&Adapter, Entry);
    DxgkCommitTrackedDmaBuffer(&Adapter, Entry);
    return Entry;
}

static VOID
SubmitPaging(VOID)
{
    PDXGKRNL_DMA_BUFFER Buffer;
    ULONG Index;

    for (Index = 0; Index < POOL_BUFFERS; ++Index)
    {
        HOST_CHECK(DxgkAcquirePagingDmaBuffer(&Adapter, &Buffer) == STATUS_SUCCESS);
        PagingEntry[Index] = Submit(PAGING_NODE, Index + 1, Buffer, NULL);
    }
}

static VOID
CheckUpdateBehindPictures(FINISH How)
{
    PDXGKRNL_DMA_BUFFER Buffer;
    ULONG Index;

    Finish = How;
    Reset();
    for (Index = 0; Index < PICTURES; ++Index)
    {
        Buffer = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Buffer), TAG_DXGK_SUBMITDMA);
        if (Buffer == NULL)
            HostFail("no picture buffer");
        RtlZeroMemory(Buffer, sizeof(*Buffer));
        Buffer->OwnerAdapter = &Adapter;
        Buffer->VirtualAddress = BufferMemory;
        Submit(RENDER_NODE, Index + 1, Buffer, &Primary[Index]);
    }
    if (How == FinishBeforeCommit)
        Adapter.NodeLastCompletedFenceId[PAGING_NODE] = POOL_BUFFERS;
    Adapter.NodeLastCompletedFenceId[RENDER_NODE] = PICTURES;
    if (How == FinishBeforeCommit)
        DxgkRetireCompletedDmaBuffers(&Adapter);
    SubmitPaging();
    HOST_CHECK(How == FinishBeforeCommit || PoolCount() == 0);
    if (How == FinishBeforeWorker)
        Adapter.NodeLastCompletedFenceId[PAGING_NODE] = POOL_BUFFERS;
    DxgkRetireCompletedDmaBuffers(&Adapter);
    if (How == FinishDuringMonitorPower)
    {
        HOST_CHECK(DxgkAcquireKmdCall(&Adapter));
        DxgkpChildApplyDevicePower(&ChildPdo, &Child, PowerDeviceD3, PowerActionNone);
        HOST_CHECK_MSG(Delays == 1 && MonitorCalls == 1, "%u waits and %u power calls", (unsigned)Delays,
                       (unsigned)MonitorCalls);
        HOST_CHECK(Child.DevicePowerState == PowerDeviceD3);
        HOST_CHECK(Adapter.KmdMonitorPowerWindow == 0);
        HOST_CHECK_MSG(DxgkAcquireKmdCall(&Adapter), "no call is let in after the power change");
        DxgkReleaseKmdCall(&Adapter);
        HOST_CHECK(Adapter.KmdActiveCalls == 0);
    }
    HostRunWorkItems();

    HOST_CHECK(Updates == 1);
    HOST_CHECK_MSG(ShownCount == PICTURES, "finish %d: %u pictures shown", How, (unsigned)ShownCount);
    for (Index = 0; Index < PICTURES; ++Index)
        HOST_CHECK_MSG(Shown[Index] == Index + 1, "finish %d: picture %u shown at place %u", How,
                       (unsigned)Shown[Index], (unsigned)Index + 1);
    HOST_CHECK_MSG(PoolCount() == POOL_BUFFERS, "finish %d: %u buffers in the pool", How, (unsigned)PoolCount());
    HOST_CHECK(IsListEmpty(&Adapter.SubmitDmaListHead));
    HOST_CHECK(IsListEmpty(&Adapter.SubmitDmaRetireListHead));
    HOST_CHECK(Adapter.SubmitDmaRetireActiveWorkers == 0);
}

static VOID
CheckTwoWaiters(VOID)
{
    PDXGKRNL_DMA_BUFFER Buffer = NULL;
    NTSTATUS Status;

    Reset();
    SubmitPaging();
    OtherBuffer = NULL;
    OtherWaiter = TRUE;
    Status = DxgkAcquirePagingDmaBuffer(&Adapter, &Buffer);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "second waiter 0x%08x with %u free buffers", (unsigned)Status,
                   (unsigned)PoolCount());
    HOST_CHECK(OtherBuffer != NULL && OtherBuffer != Buffer);
}

int main(void)
{
    CheckUpdateBehindPictures(FinishBeforeWorker);
    CheckUpdateBehindPictures(FinishWhileWorkerWaits);
    CheckUpdateBehindPictures(FinishBeforeCommit);
    CheckUpdateBehindPictures(FailWhileWorkerWaits);
    CheckUpdateBehindPictures(FinishDuringMonitorPower);
    CheckTwoWaiters();
    return HOST_CHECK_DONE();
}
