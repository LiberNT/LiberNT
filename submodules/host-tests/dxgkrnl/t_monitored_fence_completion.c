/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DMA completion releases a CPU wait on a monitored fence from WDDM 2.0 on
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho <rivaldo.freitas.106@gmail.com>
 */

#ifndef __MINGW_ATTRIB_UNUSED
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#endif
#include "drivers/directx/dxgkrnl/sync_wait_core.c"
#include "drivers/directx/dxgkrnl/fence_core.c"
#include "drivers/directx/dxgkrnl/sync.c"
#include "drivers/directx/dxgkrnl/context.c"
#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

#define FENCE_HANDLE 0x40000002
#define EVENT_HANDLE ((HANDLE)0x44)
#define NODE 1
#define INITIAL_VALUE 16
#define WAITED_VALUE 18
#define WRITTEN_VALUE 20

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKRNL_SYNC_OBJECT Fence;
static KEVENT WaitEvent;

DPT_BANK g_DxgPresentTrace;

static POBJECT_TYPE EventType;
POBJECT_TYPE *ExEventObjectType = &EventType;

BOOLEAN
DxgkpIsWow64Caller(VOID)
{
    return FALSE;
}

NTSTATUS
NTAPI
DxgkReferenceOwnedHandle(
    D3DKMT_HANDLE Handle,
    DXGKRNL_HANDLE_TYPE Type,
    PEPROCESS OwnerProcess,
    PDXGKRNL_HANDLE_REFERENCE_ROUTINE Reference,
    PVOID *Object)
{
    if (Handle != FENCE_HANDLE)
        return STATUS_INVALID_HANDLE;
    if (!Reference(&Fence))
        return STATUS_DELETE_PENDING;
    *Object = &Fence;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ObReferenceObjectByHandle(
    HANDLE Handle,
    ACCESS_MASK Access,
    POBJECT_TYPE Type,
    KPROCESSOR_MODE Mode,
    PVOID *Object,
    POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(Handle == EVENT_HANDLE);
    *Object = &WaitEvent;
    return STATUS_SUCCESS;
}

VOID
VidSchNotifyInterrupt(
    PDXGKRNL_ADAPTER pAdapter,
    const DXGKARGCB_NOTIFY_INTERRUPT_DATA *pData)
{
}

VOID
VidSchNotifyDpc(PDXGKRNL_ADAPTER pAdapter)
{
}

VOID
DxgkContextOrderQueueDeviceWake(PDXGKRNL_DEVICE pDevice)
{
}

static VOID
CheckCompletion(
    ULONG Version,
    DXGK_INTERRUPT_TYPE Type,
    BOOLEAN Released)
{
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data;
    D3DKMT_HANDLE Handle;
    PVOID UserVa;
    UINT64 Value;
    NTSTATUS Status;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Fence, sizeof(Fence));
    RtlZeroMemory(&WaitEvent, sizeof(WaitEvent));

    Adapter.MiniportContext = &Miniport;
    Adapter.NodeCount = 2;
    Miniport.InitData.s.Version = Version;
    KeInitializeDpc(&Adapter.NotifyDpcObject, DxgkpNotifyDpcRoutine, &Adapter);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    InitializeListHead(&Adapter.SubmitDmaRetireListHead);
    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    ExInitializeFastMutex(&Device.DeviceMutex);
    DxgkSyncWaitCoreInitializeRegistry(&Device.SyncWaitRegistry);
    KeInitializeEvent(&WaitEvent, NotificationEvent, FALSE);

    Fence.Device = &Device;
    Fence.PublicType = D3DDDI_MONITORED_FENCE;
    Fence.Info.Type = D3DDDI_MONITORED_FENCE;
    Fence.RefCount = 1;
    InitializeListHead(&Fence.SyncObjListEntry);
    InitializeListHead(&Fence.ViewListHead);
    InitializeListHead(&Fence.StreamWaiterListHead);
    KeInitializeEvent(&Fence.CpuEvent, NotificationEvent, FALSE);
    ExInitializeRundownProtection(&Fence.MonitoredInterruptRundown);

    RtlZeroMemory(&Flags, sizeof(Flags));
    Flags.NoGPUAccess = 1;
    Status = DxgkSyncObjectAttachMonitoredPage(FENCE_HANDLE, INITIAL_VALUE, Flags, &UserVa, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "driver 0x%x: attach failed 0x%08x", (unsigned)Version,
                   (unsigned)Status);
    if (Status != STATUS_SUCCESS)
        return;
    HOST_CHECK_MSG(DxgkpIsListEntryLinked(&Fence.SyncObjListEntry) == Released,
                   "driver 0x%x: registered %d", (unsigned)Version, !Released);

    Handle = FENCE_HANDLE;
    Value = WAITED_VALUE;
    Status = DxgkSyncObjectCpuWaitBatch(&Device, &Handle, &Value, 1, EVENT_HANDLE, FALSE, UserMode);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "driver 0x%x: wait batch failed 0x%08x", (unsigned)Version,
                   (unsigned)Status);
    if (Status != STATUS_SUCCESS)
        return;
    HOST_CHECK(WaitEvent.Header.SignalState == 0);

    *(volatile UINT64 *)Fence.MonitoredValueKernelVa = WRITTEN_VALUE;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.InterruptType = Type;
    if (Type == DXGK_INTERRUPT_DMA_COMPLETED)
    {
        Data.DmaCompleted.SubmissionFenceId = 1;
        Data.DmaCompleted.NodeOrdinal = NODE;
    }
    else
    {
        Data.MonitoredFenceSignaled.NodeOrdinal = NODE;
    }
    HostIrql = DISPATCH_LEVEL + 1;
    DxgkCbNotifyInterrupt(&Adapter, &Data);
    HostIrql = DISPATCH_LEVEL;
    DxgkCbNotifyDpc(&Adapter);
    HostIrql = PASSIVE_LEVEL;

    HOST_CHECK_MSG((Adapter.MonitoredFencePendingNodes == (1 << NODE)) == Released,
                   "driver 0x%x: evaluation queued %d", (unsigned)Version, !Released);
    HOST_CHECK(WaitEvent.Header.SignalState == 0);

    HostRunDpc(&Adapter.NotifyDpcObject);
    HOST_CHECK(Adapter.MonitoredFencePendingNodes == 0);
    HOST_CHECK_MSG((WaitEvent.Header.SignalState != 0) == Released,
                   "driver 0x%x interrupt %d: waiter released %d", (unsigned)Version, Type, !Released);
    HOST_CHECK(Fence.FenceValue == (Released ? WRITTEN_VALUE : INITIAL_VALUE));

    DxgkpSyncUnregisterMonitoredFence(&Fence);
    DxgkSyncWaitCoreCancelObject(&Device.SyncWaitRegistry, &Fence, STATUS_DELETE_PENDING);
    HostRunWorkItems();
    HOST_CHECK(DxgkSyncWaitCoreIsEmpty(&Device.SyncWaitRegistry));
    HOST_CHECK(Fence.RefCount == 1);
    DxgkpSyncReleaseMonitoredPage(&Fence);
}

int
main(void)
{
    CheckCompletion(DXGKDDI_INTERFACE_VERSION_WDDM1_3, DXGK_INTERRUPT_DMA_COMPLETED, FALSE);
    CheckCompletion(DXGKDDI_INTERFACE_VERSION_WDDM2_0, DXGK_INTERRUPT_DMA_COMPLETED, TRUE);
    CheckCompletion(DXGKDDI_INTERFACE_VERSION_WDDM2_1, DXGK_INTERRUPT_DMA_COMPLETED, TRUE);
    CheckCompletion(DXGKDDI_INTERFACE_VERSION_WDDM2_2, DXGK_INTERRUPT_DMA_COMPLETED, TRUE);
    CheckCompletion(DXGKDDI_INTERFACE_VERSION_WDDM2_2, DXGK_INTERRUPT_MONITORED_FENCE_SIGNALED, TRUE);
    return HOST_CHECK_DONE();
}
