/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queue GPU virtual address updates behind their rendering fence
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "dxgkrnl_private.h"

#define NDEBUG
#include <debug.h>

#define DXGK_GPUVA_UPDATE_TAG 'uVgD'

typedef enum _DXGK_GPUVA_UPDATE_STATE
{
    DxgkGpuVaUpdateWaiting = 1,
    DxgkGpuVaUpdateReady,
    DxgkGpuVaUpdateApplying,
    DxgkGpuVaUpdateCancelled
} DXGK_GPUVA_UPDATE_STATE;

typedef struct _DXGKRNL_GPUVA_UPDATE
{
    LIST_ENTRY Link;
    PDXGKRNL_DEVICE Device;
    PDXGKRNL_CONTEXT Context;
    PEPROCESS Process;
    PVOID Fence;
    UINT64 FenceValue;
    DXGK_GPUVA_UPDATE_STATE State;
    NTSTATUS WaitStatus;
    NTSTATUS ApplyStatus;
    DXGKRNL_FENCE_WAIT Wait;
    WORK_QUEUE_ITEM WorkItem;
    DXGKRNL_GPUVA_PENDING_UPDATE Pending;
    UINT NumOperations;
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Operations[ANYSIZE_ARRAY];
} DXGKRNL_GPUVA_UPDATE, *PDXGKRNL_GPUVA_UPDATE;

VOID
DxgkGpuVaUpdateQueueInitialize(
    _Out_ PDXGKRNL_GPUVA_UPDATE_QUEUE Queue)
{
    ExInitializeFastMutex(&Queue->Lock);
    InitializeListHead(&Queue->Pending);
    Queue->QueuedOperations = 0;
    Queue->Applying = FALSE;
    KeInitializeEvent(&Queue->Room, NotificationEvent, TRUE);
}

static BOOLEAN
DxgkpGpuVaUpdateDeviceActive(
    _In_ PDXGKRNL_DEVICE Device)
{
    return InterlockedCompareExchange(&Device->Destroying, 0, 0) == 0 &&
           InterlockedCompareExchange(&Device->ExecutionState, 0, 0) == D3DKMT_DEVICEEXECUTION_ACTIVE;
}

static VOID
DxgkpGpuVaUpdateFree(
    _In_ _Post_invalid_ PDXGKRNL_GPUVA_UPDATE Update)
{
    PDXGKRNL_DEVICE Device = Update->Device;

    PAGED_CODE();
    ASSERT(Update->State != DxgkGpuVaUpdateWaiting);
    ASSERT(Update->State != DxgkGpuVaUpdateApplying);
    ASSERT(Update->Wait.Object == NULL || IsListEmpty(&Update->Wait.CoreRequest.RegistryEntry));
    DxgkGpuVaForgetUpdate(Device->ProcessRecord, &Update->Pending);
    if (Update->Fence != NULL)
        DxgkSyncObjectDereferenceUpdateFence(Update->Fence);
    ObDereferenceObject(Update->Process);
    ExFreePoolWithTag(Update, DXGK_GPUVA_UPDATE_TAG);
    DxgkDereferenceDevice(Device);
}

static VOID
DxgkpGpuVaUpdateFreeList(
    _Inout_ PLIST_ENTRY Done)
{
    while (!IsListEmpty(Done))
        DxgkpGpuVaUpdateFree(CONTAINING_RECORD(RemoveHeadList(Done), DXGKRNL_GPUVA_UPDATE, Link));
}

static NTSTATUS
DxgkpGpuVaUpdateApply(
    _Inout_ PDXGKRNL_GPUVA_UPDATE Update)
{
    PDXGKRNL_DEVICE Device = Update->Device;
    KAPC_STATE ApcState;
    NTSTATUS FlushStatus;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Update->State == DxgkGpuVaUpdateApplying);
    ASSERT(Update->NumOperations != 0);
    if (!DxgkpGpuVaUpdateDeviceActive(Device))
        return STATUS_DEVICE_REMOVED;
    if (DxgkIsProcessExiting(Update->Process))
        return STATUS_PROCESS_IS_TERMINATING;
    KeStackAttachProcess((PRKPROCESS)Update->Process, &ApcState);
    Status = DxgkGpuVaApplyUpdate(Device->Adapter, Device->ProcessRecord, &Update->Pending);
    FlushStatus = DxgkGpuVaFlushPageTableUpdates(Device->ProcessRecord);
    if (NT_SUCCESS(Status) && !NT_SUCCESS(FlushStatus))
        Status = FlushStatus;
    KeUnstackDetachProcess(&ApcState);
    if (NT_SUCCESS(Status) && Update->Fence != NULL)
        Status = DxgkSyncObjectSignalUpdateFence(Update->Fence, Update->FenceValue + 1);
    return Status;
}

static PDXGKRNL_GPUVA_UPDATE
DxgkpGpuVaUpdateNextLocked(
    _In_ PDXGKRNL_GPUVA_UPDATE_QUEUE Queue)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Earlier;

    for (Entry = Queue->Pending.Flink; Entry != &Queue->Pending; Entry = Entry->Flink)
    {
        PDXGKRNL_GPUVA_UPDATE Update = CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_UPDATE, Link);
        BOOLEAN Blocked = FALSE;

        ASSERT(Update->State != DxgkGpuVaUpdateApplying);
        if (Update->State == DxgkGpuVaUpdateWaiting)
            continue;
        for (Earlier = Queue->Pending.Flink; Earlier != Entry && !Blocked; Earlier = Earlier->Flink)
            Blocked = CONTAINING_RECORD(Earlier, DXGKRNL_GPUVA_UPDATE, Link)->Context == Update->Context;
        if (!Blocked)
            return Update;
    }
    return NULL;
}

static VOID
DxgkpGpuVaUpdateRemoveLocked(
    _Inout_ PDXGKRNL_GPUVA_UPDATE_QUEUE Queue,
    _Inout_ PDXGKRNL_GPUVA_UPDATE Update,
    _Inout_ PLIST_ENTRY Done)
{
    ASSERT(Queue->QueuedOperations >= Update->NumOperations);
    RemoveEntryList(&Update->Link);
    Queue->QueuedOperations -= Update->NumOperations;
    if (Queue->QueuedOperations <= DXGK_GPUVA_UPDATE_QUEUE_LIMIT)
        KeSetEvent(&Queue->Room, IO_NO_INCREMENT, FALSE);
    InsertTailList(Done, &Update->Link);
}

static VOID
DxgkpGpuVaUpdateRunLocked(
    _Inout_ PDXGKRNL_GPUVA_UPDATE_QUEUE Queue,
    _Inout_ PLIST_ENTRY Done)
{
    PDXGKRNL_GPUVA_UPDATE Update;

    ASSERT(Queue->Applying);
    while ((Update = DxgkpGpuVaUpdateNextLocked(Queue)) != NULL)
    {
        if (Update->State == DxgkGpuVaUpdateReady)
        {
            Update->State = DxgkGpuVaUpdateApplying;
            ExReleaseFastMutex(&Queue->Lock);
            Update->ApplyStatus = DxgkpGpuVaUpdateApply(Update);
            ExAcquireFastMutex(&Queue->Lock);
            ASSERT(Queue->Applying);
            ASSERT(Update->State == DxgkGpuVaUpdateApplying);
            Update->State = DxgkGpuVaUpdateReady;
        }
        else
        {
            ASSERT(Update->State == DxgkGpuVaUpdateCancelled);
            Update->ApplyStatus = Update->WaitStatus;
        }
        if (!NT_SUCCESS(Update->ApplyStatus))
            DPRINT1("GPU VA update of %u operations behind fence value 0x%I64x dropped: 0x%08lx\n", Update->NumOperations, Update->FenceValue, Update->ApplyStatus);
        DxgkpGpuVaUpdateRemoveLocked(Queue, Update, Done);
    }
}

static VOID
NTAPI
DxgkpGpuVaUpdateWorker(
    _In_ PVOID Parameter)
{
    PDXGKRNL_GPUVA_UPDATE Update = Parameter;
    PDXGKRNL_GPUVA_UPDATE_QUEUE Queue;
    LIST_ENTRY Done;

    PAGED_CODE();
    ASSERT(Update != NULL);
    Queue = &Update->Device->GpuVaUpdateQueue;
    InitializeListHead(&Done);
    ExAcquireFastMutex(&Queue->Lock);
    ASSERT(Update->State == DxgkGpuVaUpdateWaiting);
    Update->State = NT_SUCCESS(Update->WaitStatus) ? DxgkGpuVaUpdateReady : DxgkGpuVaUpdateCancelled;
    if (Queue->Applying)
    {
        ExReleaseFastMutex(&Queue->Lock);
        return;
    }
    Queue->Applying = TRUE;
    DxgkpGpuVaUpdateRunLocked(Queue, &Done);
    Queue->Applying = FALSE;
    ExReleaseFastMutex(&Queue->Lock);
    DxgkpGpuVaUpdateFreeList(&Done);
}

static VOID
NTAPI
DxgkpGpuVaUpdateFenceReached(
    _Inout_ PDXGK_SYNC_WAIT_CORE_REQUEST Request,
    _In_ NTSTATUS Status,
    _In_opt_ PVOID Context)
{
    PDXGKRNL_GPUVA_UPDATE Update = Context;

    ASSERT(Update != NULL);
    ASSERT(Request == &Update->Wait.CoreRequest);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    UNREFERENCED_PARAMETER(Request);
    Update->WaitStatus = Status;
    ExQueueWorkItem(&Update->WorkItem, DelayedWorkQueue);
}

NTSTATUS
DxgkGpuVaSubmitUpdate(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ PDXGKRNL_CONTEXT Context,
    _In_ D3DKMT_HANDLE hFenceObject,
    _In_ UINT64 FenceValue,
    _In_ BOOLEAN DoNotWait,
    _In_reads_(NumOperations) CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operations,
    _In_ UINT NumOperations,
    _In_ KPROCESSOR_MODE WaitMode)
{
    PDXGKRNL_GPUVA_UPDATE_QUEUE Queue;
    PDXGKRNL_GPUVA_UPDATE Update;
    PLIST_ENTRY Entry;
    LIST_ENTRY Done;
    BOOLEAN Reached = TRUE;
    NTSTATUS Status;
    NTSTATUS WaitStatus;

    PAGED_CODE();
    ASSERT(Device != NULL);
    ASSERT(Context != NULL);
    ASSERT(Context->Device == Device);
    ASSERT(Operations != NULL);
    ASSERT(NumOperations != 0);
    if (!DxgkpGpuVaUpdateDeviceActive(Device))
        return STATUS_DEVICE_REMOVED;
    Update = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(DXGKRNL_GPUVA_UPDATE, Operations) + sizeof(*Operations) * (SIZE_T)NumOperations, DXGK_GPUVA_UPDATE_TAG);
    if (Update == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Update, FIELD_OFFSET(DXGKRNL_GPUVA_UPDATE, Operations));
    RtlCopyMemory(Update->Operations, Operations, sizeof(*Operations) * (SIZE_T)NumOperations);
    if (!DxgkReferenceDevice(Device))
    {
        ExFreePoolWithTag(Update, DXGK_GPUVA_UPDATE_TAG);
        return STATUS_DEVICE_REMOVED;
    }
    Update->Device = Device;
    Update->Context = Context;
    Update->Process = PsGetCurrentProcess();
    ObReferenceObject(Update->Process);
    Update->FenceValue = FenceValue;
    Update->NumOperations = NumOperations;
    InitializeListHead(&Update->Pending.Link);
    Update->Pending.Operations = Update->Operations;
    Update->Pending.NumOperations = NumOperations;
    Update->ApplyStatus = STATUS_PENDING;
    Update->State = DxgkGpuVaUpdateReady;
    ExInitializeWorkItem(&Update->WorkItem, DxgkpGpuVaUpdateWorker, Update);
    InitializeListHead(&Done);
    Status = DxgkGpuVaTrackUpdate(Device->Adapter, Device->ProcessRecord, &Update->Pending);
    if (!NT_SUCCESS(Status))
    {
        Update->State = DxgkGpuVaUpdateCancelled;
        DxgkpGpuVaUpdateFree(Update);
        return Status;
    }
    if (hFenceObject != 0)
    {
        Status = DxgkSyncObjectReferenceUpdateFence(Device, hFenceObject, !DoNotWait, &Update->Fence);
        if (!NT_SUCCESS(Status))
        {
            Update->State = DxgkGpuVaUpdateCancelled;
            DxgkpGpuVaUpdateFree(Update);
            return Status;
        }
    }

    Queue = &Device->GpuVaUpdateQueue;
    ExAcquireFastMutex(&Queue->Lock);
    if (Update->Fence != NULL && !DoNotWait)
    {
        Update->State = DxgkGpuVaUpdateWaiting;
        Status = DxgkSyncObjectArmFenceWait(Device, Update->Fence, FenceValue, &Update->Wait, DxgkpGpuVaUpdateFenceReached, Update, &Reached);
        if (!NT_SUCCESS(Status))
        {
            ExReleaseFastMutex(&Queue->Lock);
            Update->State = DxgkGpuVaUpdateCancelled;
            DxgkpGpuVaUpdateFree(Update);
            return Status;
        }
        if (Reached)
            Update->State = DxgkGpuVaUpdateReady;
    }
    InsertTailList(&Queue->Pending, &Update->Link);
    Queue->QueuedOperations += NumOperations;
    if (Queue->QueuedOperations > DXGK_GPUVA_UPDATE_QUEUE_LIMIT)
        KeClearEvent(&Queue->Room);
    if (Update->State == DxgkGpuVaUpdateReady && !Queue->Applying)
    {
        Queue->Applying = TRUE;
        DxgkpGpuVaUpdateRunLocked(Queue, &Done);
        Queue->Applying = FALSE;
    }
    ExReleaseFastMutex(&Queue->Lock);

    Status = STATUS_SUCCESS;
    for (Entry = Done.Flink; Entry != &Done; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, DXGKRNL_GPUVA_UPDATE, Link) == Update)
            Status = Update->ApplyStatus;
    }
    DxgkpGpuVaUpdateFreeList(&Done);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!DxgkReferenceDevice(Device))
        return STATUS_SUCCESS;
    WaitStatus = KeWaitForSingleObject(&Queue->Room, UserRequest, WaitMode, FALSE, NULL);
    DxgkDereferenceDevice(Device);
    if (WaitStatus != STATUS_SUCCESS)
        return WaitStatus;
    return Status;
}
