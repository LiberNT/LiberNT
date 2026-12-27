/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Destroying allocations or a resource waits out another program's engine reset instead of failing
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include <hostrt.h>

#define DEVICE_HANDLE 0x40000010
#define RESOURCE_HANDLE 0x40000020
#define UNKNOWN_ALLOCATION 0x40000030

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKVMM_RESOURCE Resource;
static PCSTR Case;
static BOOLEAN ResetActive;
static LONG Depth;
static ULONG Begins, AcrossResetBegins, Ends;
static LONG KmdCalls;

NTSTATUS
DxgkReferenceDeviceByHandle(D3DKMT_HANDLE Handle, PEPROCESS OwnerProcess, PDXGKRNL_ADAPTER *OutAdapter, PDXGKRNL_DEVICE *OutDevice)
{
    HOST_CHECK_MSG(Handle == DEVICE_HANDLE, "%s: another device is looked up", Case);
    *OutAdapter = &Adapter;
    *OutDevice = &Device;
    return STATUS_SUCCESS;
}

VOID
DxgkGpuVaRecordEvent(CHAR Op, ULONGLONG Address, ULONGLONG Size, ULONG Handle)
{
}

VOID
DxgkDereferenceDevice(PDXGKRNL_DEVICE CallDevice)
{
    HOST_CHECK(CallDevice == &Device);
}

static BOOLEAN
Begin(VOID)
{
    if (ResetActive && Depth == 0)
        return FALSE;
    Depth++;
    Begins++;
    return TRUE;
}

BOOLEAN
DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "%s: a transaction on another adapter", Case);
    return Begin();
}

BOOLEAN
DxgkBeginKmdTransactionPastMonitorPower(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "%s: a transaction on another adapter", Case);
    return Begin();
}

BOOLEAN
DxgkBeginKmdTransactionAcrossEngineReset(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "%s: the reset wait is for another adapter", Case);
    HOST_CHECK_MSG(Depth == 0, "%s: the reset wait runs inside a transaction", Case);
    AcrossResetBegins++;
    ResetActive = FALSE;
    return Begin();
}

BOOLEAN
DxgkAcquireKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "%s: a driver call on another adapter", Case);
    if (ResetActive)
        return FALSE;
    KmdCalls++;
    return TRUE;
}

VOID
DxgkReleaseKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "%s: a driver call ends on another adapter", Case);
    HOST_CHECK_MSG(KmdCalls > 0, "%s: a driver call ends that was not begun", Case);
    KmdCalls--;
}

BOOLEAN
DxgkReserveKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    return DxgkAcquireKmdCall(CallAdapter);
}

VOID
DxgkReleaseReservedKmdCall(PDXGKRNL_ADAPTER CallAdapter)
{
    DxgkReleaseKmdCall(CallAdapter);
}

VOID
DxgkEndKmdTransaction(PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "%s: a transaction ends on another adapter", Case);
    HOST_CHECK_MSG(Depth > 0, "%s: a transaction ends that was not begun", Case);
    Depth--;
    Ends++;
}

static VOID
Start(PCSTR Name)
{
    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(&Device, sizeof(Device));
    Adapter.MiniportContext = &Miniport;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.KmdCallsBlocked = 1;
    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    ResetActive = TRUE;
    Depth = 0;
    Begins = AcrossResetBegins = Ends = 0;
    DxgkpVidMmEnsureGlobalsInitialized();
}

static VOID
DestroyAllocations(VOID)
{
    D3DKMT_HANDLE Handles[1] = { UNKNOWN_ALLOCATION };
    D3DKMT_DESTROYALLOCATION Destroy;
    NTSTATUS Status;

    Start("allocations destroyed during another program's engine reset");
    RtlZeroMemory(&Destroy, sizeof(Destroy));
    Destroy.hDevice = DEVICE_HANDLE;
    Destroy.phAllocationList = Handles;
    Destroy.AllocationCount = 1;
    Status = DxgkDestroyAllocation(&Destroy);
    HOST_CHECK_MSG(Status != STATUS_DEVICE_NOT_READY, "%s: the reset fails the destroy", Case);
    HOST_CHECK_MSG(AcrossResetBegins == 1, "%s: the destroy waits %lu times for the reset", Case, AcrossResetBegins);
    HOST_CHECK_MSG(Depth == 0 && Begins == Ends, "%s: %lu transactions begun, %lu ended", Case, Begins, Ends);
}

static VOID
DestroyResource(VOID)
{
    D3DKMT_DESTROYALLOCATION Destroy;
    NTSTATUS Status;

    Start("a resource destroyed during another program's engine reset");
    RtlZeroMemory(&Resource, sizeof(Resource));
    Resource.Adapter = &Adapter;
    Resource.Device = &Device;
    Resource.Handle = RESOURCE_HANDLE;
    Resource.ReferenceCount = 1;
    InitializeListHead(&Resource.AllocationList);
    KeInitializeMutex(&Resource.ResourceOperationLock, 0);
    KeInitializeMutex(&Resource.MiniportResourceLock, 0);
    ExAcquireFastMutex(&DxgkVidMmResourceListLock);
    DxgkpVidMmPublishResourceLocked(&Resource);
    ExReleaseFastMutex(&DxgkVidMmResourceListLock);
    RtlZeroMemory(&Destroy, sizeof(Destroy));
    Destroy.hDevice = DEVICE_HANDLE;
    Destroy.hResource = RESOURCE_HANDLE;
    Status = DxgkDestroyAllocation(&Destroy);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the destroy returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(AcrossResetBegins == 1, "%s: the destroy waits %lu times for the reset", Case, AcrossResetBegins);
    HOST_CHECK_MSG(Depth == 0 && Begins == Ends, "%s: %lu transactions begun, %lu ended", Case, Begins, Ends);
    HOST_CHECK_MSG(Resource.Destroying != 0, "%s: the resource is not destroyed", Case);
}

int
main(void)
{
    DestroyAllocations();
    DestroyResource();
    return HOST_CHECK_DONE();
}
