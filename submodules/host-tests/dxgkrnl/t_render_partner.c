/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display-only device keeps one partner on BasicRender when several threads ask for it first
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef __MINGW_ATTRIB_UNUSED
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#endif
#include "drivers/directx/dxgkrnl/context.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER DisplayAdapter, RenderAdapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Display;
LIST_ENTRY DxgkAdapterGlobalListHead;
KSPIN_LOCK DxgkAdapterGlobalListLock;
static PCSTR Case;
static ULONG Created, Destroyed;
static VOID (*DuringCreate)(VOID);
static PDXGKRNL_DEVICE Second;
static NTSTATUS SecondStatus;

PDXGKRNL_ADAPTER DxgkReferenceBasicRender(const LUID *DisplayLuid)
{
    HOST_CHECK(DisplayLuid == &DisplayAdapter.AdapterLuid);
    HOST_CHECK(DxgkReferenceAdapter(&RenderAdapter));
    return &RenderAdapter;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Adapter) { return Adapter == &RenderAdapter; }
BOOLEAN DxgkBeginKmdTransactionAfterReset(PDXGKRNL_ADAPTER Adapter) { return Adapter == &RenderAdapter; }
BOOLEAN DxgkBeginKmdTransactionAcrossEngineReset(PDXGKRNL_ADAPTER Adapter) { return Adapter == &RenderAdapter; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &RenderAdapter); }
BOOLEAN DxgkAcquireMiniportCallback(PDXGKRNL_ADAPTER Adapter) { return Adapter == &RenderAdapter; }
VOID DxgkReleaseMiniportCallback(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &RenderAdapter); }

BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { return Adapter == &RenderAdapter; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &RenderAdapter); }

PETHREAD NTAPI PsGetCurrentThread(VOID) { return (PETHREAD)(ULONG_PTR)0x1000; }
PEPROCESS NTAPI IoThreadToProcess(PETHREAD Thread) { (void)Thread; return PsGetCurrentProcess(); }
BOOLEAN NTAPI PsIsThreadTerminating(PETHREAD Thread) { (void)Thread; return FALSE; }
NTSTATUS DxgkGpuVaCreateProcess(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PROCESS Process) { (void)Adapter; (void)Process; return STATUS_SUCCESS; }
VOID DxgkGpuVaDestroyProcess(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PROCESS Process) { (void)Adapter; (void)Process; }
BOOLEAN DxgkCapsCoreStablePowerRelease(PLONG Process, PLONG Adapter) { (void)Process; (void)Adapter; return FALSE; }
VOID DxgkGpuVaReleaseOrphans(PDXGKRNL_PROCESS Process, PVOID Owner) { (void)Process; (void)Owner; }
VOID DxgkVidMmReleaseKeptMappings(PEPROCESS Process, D3DKMT_HANDLE Device) { (void)Process; (void)Device; }
VOID DxgkVidMmReleaseProcessReservations(PEPROCESS Process) { (void)Process; }
VOID DxgkPresentNotifyDeviceRemoved(PDXGKRNL_ADAPTER Adapter) { (void)Adapter; }
VOID DxgkPresentCancelDevice(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device) { (void)Adapter; (void)Device; }
VOID DxgkVidPnCleanupDeviceOwners(PDXGKRNL_DEVICE Device) { (void)Device; }
VOID DxgkD3dkmtDeviceCleanup(PDXGKRNL_DEVICE Device) { (void)Device; }
VOID NTAPI DxgkCleanupDeviceSynchronizationObjects(PDXGKRNL_DEVICE Device) { (void)Device; }
VOID NTAPI DxgkSyncObjectCancelDeviceWaits(PDXGKRNL_DEVICE Device, NTSTATUS Status, BOOLEAN ShutDown) { (void)Device; (void)Status; (void)ShutDown; }
VOID DxgkContextOrderWakeDevice(PDXGKRNL_DEVICE Device) { (void)Device; }
NTSTATUS DxgkOverlayCleanupDevice(PDXGKRNL_DEVICE Device) { (void)Device; return STATUS_SUCCESS; }
VOID DxgkPurgeDmaBufferCacheForDevice(PDXGKRNL_DEVICE Device) { (void)Device; }
BOOLEAN DxgkVidMmLeaveDeviceToBatches(PDXGKRNL_DEVICE Device) { (void)Device; return FALSE; }
NTSTATUS DxgkVidMmCleanupDeviceAllocations(PDXGKRNL_DEVICE Device) { (void)Device; return STATUS_SUCCESS; }

/* What another thread does at this point runs here, so the order is the same on every run. */
static NTSTATUS APIENTRY DriverCreateDevice(IN_CONST_HANDLE Adapter, INOUT_PDXGKARG_CREATEDEVICE Create)
{
    VOID (*Other)(VOID) = DuringCreate;

    (void)Adapter;
    Create->hDevice = (HANDLE)(ULONG_PTR)(0x1000 + ++Created);
    Create->pInfo = NULL;
    DuringCreate = NULL;
    if (Other != NULL)
        Other();
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DriverDestroyDevice(IN_CONST_HANDLE Device)
{
    HOST_CHECK((ULONG_PTR)Device > 0x1000 && (ULONG_PTR)Device <= 0x1000 + Created);
    Destroyed++;
    return STATUS_SUCCESS;
}

static VOID SecondThreadAsks(VOID)
{
    SecondStatus = DxgkReferenceRenderPartner(&Display, TRUE, &Second);
}

static VOID SecondThreadDestroysTheDevice(VOID)
{
    DxgkDeviceBeginDestroy(&Display);
    DxgkpDestroyRenderPartner(&Display);
}

static VOID Start(PCSTR Name, VOID (*Other)(VOID))
{
    Case = Name;
    Created = Destroyed = 0;
    DuringCreate = Other;
    Second = NULL;
    SecondStatus = STATUS_UNSUCCESSFUL;
    RtlZeroMemory(&Display, sizeof(Display));
    Display.Adapter = &DisplayAdapter;
    Display.OwnerProcess = PsGetCurrentProcess();
    KeInitializeEvent(&Display.ReferencesDrainedEvent, NotificationEvent, FALSE);
    Display.ReferenceCount = 1;
    DxgkDeviceWorkCoreInitializeLedger(&Display.WorkLedger, NULL);
}

static VOID Finish(VOID)
{
    DxgkpDestroyRenderPartner(&Display);
    HOST_CHECK_MSG(Created == Destroyed, "%s: %lu partners created, %lu destroyed", Case, (unsigned long)Created, (unsigned long)Destroyed);
    HOST_CHECK_MSG(IsListEmpty(&RenderAdapter.DeviceListHead), "%s: a partner is still on the adapter", Case);
    HOST_CHECK_MSG(RenderAdapter.RundownRef.Count == 0, "%s: adapter references are left", Case);
    HOST_CHECK_MSG(RenderAdapter.DeviceLifecycleActiveOperations == 0, "%s: device operations are left", Case);
}

static VOID CheckOnePartner(PDXGKRNL_DEVICE First, ULONG Expected)
{
    HOST_CHECK_MSG(NT_SUCCESS(SecondStatus) && Second != NULL, "%s: the second thread got %#x", Case, (unsigned)SecondStatus);
    HOST_CHECK_MSG(First == Second, "%s: the threads use different partners", Case);
    HOST_CHECK_MSG(Created == Expected && Destroyed == Expected - 1, "%s: %lu partners created, %lu destroyed", Case, (unsigned long)Created, (unsigned long)Destroyed);
    HOST_CHECK_MSG(First != NULL && (LONG)First->Handle == Display.RenderPartner, "%s: the device names another partner", Case);
    HOST_CHECK_MSG(RenderAdapter.DeviceListHead.Flink == RenderAdapter.DeviceListHead.Blink, "%s: two partners are on the adapter", Case);
    if (Second != NULL)
        DxgkDereferenceDevice(Second);
    if (First != NULL)
        DxgkDereferenceDevice(First);
}

static VOID TwoThreadsAskFirst(VOID)
{
    PDXGKRNL_DEVICE First;
    NTSTATUS Status;

    Start("two first opens", SecondThreadAsks);
    Status = DxgkReferenceRenderPartner(&Display, TRUE, &First);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "%s: the first thread got %#x", Case, (unsigned)Status);
    CheckOnePartner(First, 2);
    Finish();
}

static VOID TwoThreadsReplaceALostPartner(VOID)
{
    D3DKMT_DESTROYDEVICE Destroy;
    PDXGKRNL_DEVICE First;
    NTSTATUS Status;

    Start("two opens after the partner was lost", NULL);
    Status = DxgkReferenceRenderPartner(&Display, TRUE, &First);
    HOST_CHECK(NT_SUCCESS(Status));
    DxgkDereferenceDevice(First);
    Destroy.hDevice = (D3DKMT_HANDLE)Display.RenderPartner;
    HOST_CHECK(NT_SUCCESS(DxgkDestroyDevice(&Destroy)));
    DuringCreate = SecondThreadAsks;
    Status = DxgkReferenceRenderPartner(&Display, TRUE, &First);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "%s: the first thread got %#x", Case, (unsigned)Status);
    CheckOnePartner(First, 3);
    Finish();
}

static VOID DeviceGoesWhileThePartnerIsCreated(VOID)
{
    PDXGKRNL_DEVICE First;
    NTSTATUS Status;

    Start("a device destroyed during its first open", SecondThreadDestroysTheDevice);
    Status = DxgkReferenceRenderPartner(&Display, TRUE, &First);
    HOST_CHECK_MSG(Status == STATUS_DELETE_PENDING, "%s: the open got %#x", Case, (unsigned)Status);
    HOST_CHECK_MSG(Created == 1 && Destroyed == 1 && Display.RenderPartner == 0, "%s: the partner outlives its device", Case);
    Finish();
}

int main(void)
{
    ExInitializeFastMutex(&DxgkProcessListLock);
    InitializeListHead(&DxgkProcessListHead);
    HOST_CHECK(NT_SUCCESS(DxgkHandleManagerInitialize()));
    Miniport.InitData.s.DxgkDdiCreateDevice = DriverCreateDevice;
    Miniport.InitData.s.DxgkDdiDestroyDevice = DriverDestroyDevice;
    DisplayAdapter.MiniportContext = RenderAdapter.MiniportContext = &Miniport;
    RenderAdapter.State = DxgkAdapterStateStarted;
    RenderAdapter.MiniportCallbacksValid = 1;
    KeInitializeMutex(&RenderAdapter.AdapterMutex, 0);
    KeInitializeMutex(&RenderAdapter.StablePowerMutex, 0);
    InitializeListHead(&RenderAdapter.DeviceListHead);
    KeInitializeEvent(&RenderAdapter.DeviceLifecycleOperationsDrainedEvent, NotificationEvent, TRUE);
    ExInitializeRundownProtection(&RenderAdapter.RundownRef);
    KeInitializeSpinLock(&DxgkAdapterGlobalListLock);
    InitializeListHead(&DxgkAdapterGlobalListHead);
    InsertTailList(&DxgkAdapterGlobalListHead, &RenderAdapter.GlobalAdapterListEntry);
    TwoThreadsAskFirst();
    TwoThreadsReplaceALostPartner();
    DeviceGoesWhileThePartnerIsCreated();
    return HOST_CHECK_DONE();
}
