/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cancelling a device's work cancels the queued work of each of its contexts and of no other
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include <hostrt.h>

#define NODE_COUNT 2
#define CONTEXTS 3

DPT_BANK g_DxgPresentTrace;
static DXGKRNL_ADAPTER Adapter;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engines[NODE_COUNT];
static DXGKRNL_DEVICE Device;
static DXGKRNL_DEVICE OtherDevice;
static DXGKRNL_CONTEXT Contexts[CONTEXTS];
static DXGKRNL_CONTEXT OtherContext;
static ULONG Cancelled[CONTEXTS];
static ULONG OtherCancelled;
static ULONG DeviceCancelled;
static ULONG Kicks;
static LONG References[CONTEXTS];
static NTSTATUS SeenStatus;

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkRetireCompletedDmaBuffers(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkNotifySubmissionFenceTermination(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ ULONG NodeOrdinal, _In_ ULONG FenceId) { (void)CallAdapter; (void)NodeOrdinal; (void)FenceId; }

BOOLEAN
DxgkReferenceContext(PDXGKRNL_CONTEXT Context)
{
    HOST_CHECK_MSG(Context >= &Contexts[0] && Context < &Contexts[CONTEXTS], "a context of another device is referenced");
    References[Context - Contexts]++;
    return TRUE;
}

VOID
DxgkDereferenceContext(PDXGKRNL_CONTEXT Context)
{
    HOST_CHECK(Context >= &Contexts[0] && Context < &Contexts[CONTEXTS]);
    HOST_CHECK(References[Context - Contexts] > 0);
    References[Context - Contexts]--;
}

static NTSTATUS NTAPI QueryEngine(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    (void)Handle; (void)EngineOrdinal;
    Status->State = Dxgmms2EngineIdle;
    Status->PendingPacketCount = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI DrainRetirements(DXGMMS2_SCHEDULER_HANDLE Handle, DXGMMS2_SCHEDULER_RETIREMENT_V1 *Records, ULONG Capacity, PULONG Count)
{
    (void)Handle; (void)Records; (void)Capacity;
    *Count = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI ClaimNextPacket(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_CLAIM_V1 *Claim)
{
    (void)Handle; (void)EngineOrdinal; (void)Claim;
    Kicks++;
    return STATUS_NO_MORE_ENTRIES;
}

static ULONG NTAPI ReadEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal)
{
    (void)Handle; (void)EngineOrdinal;
    return VidSchEngineIdle;
}

static NTSTATUS NTAPI CancelOwnerPackets(DXGMMS2_SCHEDULER_HANDLE Handle, ULONGLONG OwnerCookie, NTSTATUS CancelStatus)
{
    ULONG Index;

    (void)Handle;
    SeenStatus = CancelStatus;
    if (OwnerCookie == (ULONGLONG)(ULONG_PTR)&Device)
    {
        DeviceCancelled++;
        return STATUS_SUCCESS;
    }
    if (OwnerCookie == (ULONGLONG)(ULONG_PTR)&OtherContext || OwnerCookie == (ULONGLONG)(ULONG_PTR)&OtherDevice)
    {
        OtherCancelled++;
        return STATUS_SUCCESS;
    }
    for (Index = 0; Index < CONTEXTS; Index++)
    {
        if (OwnerCookie == (ULONGLONG)(ULONG_PTR)&Contexts[Index])
        {
            HOST_CHECK_MSG(References[Index] > 0, "context %lu is cancelled without a reference", Index);
            Cancelled[Index]++;
            return STATUS_SUCCESS;
        }
    }
    HOST_CHECK_MSG(FALSE, "an unknown owner is cancelled");
    return STATUS_SUCCESS;
}

int main(void)
{
    ULONG Index;

    Adapter.VidSchContext = &Scheduler;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2SchedulerInterface.QueryEngineStatus = QueryEngine;
    Adapter.Mms2SchedulerInterface.DrainRetirements = DrainRetirements;
    Adapter.Mms2SchedulerInterface.ClaimNextPacket = ClaimNextPacket;
    Adapter.Mms2SchedulerInterface.ReadEngineState = ReadEngineState;
    Adapter.Mms2SchedulerInterface.CancelOwnerPackets = CancelOwnerPackets;
    for (Index = 0; Index < NODE_COUNT; Index++)
    {
        Engines[Index].Adapter = &Adapter;
        Engines[Index].Scheduler = &Scheduler;
        Engines[Index].SchedulerOrdinal = Index;
        KeInitializeSpinLock(&Engines[Index].QueueLock);
        InitializeListHead(&Engines[Index].ActivePacketList);
    }
    Scheduler.Engines = Engines;
    Scheduler.EngineCount = NODE_COUNT;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);

    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    HOST_CHECK_MSG(!VidSchpDeviceWorkMustFail(&Device), "an active device's work is refused");
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_HUNG;
    HOST_CHECK_MSG(VidSchpDeviceWorkMustFail(&Device), "a hung device's work may still run or complete as done");
    HOST_CHECK_MSG(VidSchpDeviceWorkFailStatus(&Device) == STATUS_DEVICE_REMOVED, "a hung device's work ends with 0x%08X", VidSchpDeviceWorkFailStatus(&Device));
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT;
    HOST_CHECK_MSG(VidSchpDeviceWorkFailStatus(&Device) == STATUS_GRAPHICS_GPU_EXCEPTION_ON_DEVICE, "a faulted device's work ends with 0x%08X", VidSchpDeviceWorkFailStatus(&Device));
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_HUNG;
    ExInitializeFastMutex(&Device.DeviceMutex);
    InitializeListHead(&Device.ContextListHead);
    for (Index = 0; Index < CONTEXTS; Index++)
    {
        Contexts[Index].Device = &Device;
        InsertTailList(&Device.ContextListHead, &Contexts[Index].ContextListEntry);
    }
    OtherDevice.Adapter = &Adapter;
    OtherDevice.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    ExInitializeFastMutex(&OtherDevice.DeviceMutex);
    InitializeListHead(&OtherDevice.ContextListHead);
    OtherContext.Device = &OtherDevice;
    InsertTailList(&OtherDevice.ContextListHead, &OtherContext.ContextListEntry);

    VidSchCancelDevicePackets(&Adapter, &Device, STATUS_DEVICE_REMOVED);
    for (Index = 0; Index < CONTEXTS; Index++)
    {
        HOST_CHECK_MSG(Cancelled[Index] == 1, "context %lu of the device is cancelled %lu times", Index, Cancelled[Index]);
        HOST_CHECK_MSG(References[Index] == 0, "context %lu keeps %ld references", Index, References[Index]);
    }
    HOST_CHECK_MSG(DeviceCancelled == 1, "the device's own packets are cancelled %lu times", DeviceCancelled);
    HOST_CHECK_MSG(OtherCancelled == 0, "another device's work is cancelled");
    HOST_CHECK_MSG(Kicks != 0, "the engines are not restarted after the cancel");
    HOST_CHECK_MSG(SeenStatus == STATUS_DEVICE_REMOVED, "the work ends with 0x%08X", SeenStatus);

    RtlZeroMemory(Cancelled, sizeof(Cancelled));
    DeviceCancelled = 0;
    InitializeListHead(&Device.ContextListHead);
    VidSchCancelDevicePackets(&Adapter, &Device, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(DeviceCancelled == 1, "a device with no contexts keeps its own packets");
    for (Index = 0; Index < CONTEXTS; Index++)
        HOST_CHECK_MSG(Cancelled[Index] == 0, "a device with no contexts cancels context %lu", Index);

    DeviceCancelled = 0;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_STOPPED;
    VidSchCancelDevicePackets(&Adapter, &Device, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(DeviceCancelled == 1, "a hung device closed during its engine's reset keeps its own packets");
    return HOST_CHECK_DONE();
}
