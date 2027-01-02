/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PnP manager hears of a connected monitor once the displays were rebuilt for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/pnp.c"
#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/child_core.c"
#include "drivers/directx/dxgkrnl/sharedpower.c"
#include <hostrt.h>

#define CHILD_UID 0x20

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT MiniportContext;
static DRIVER_OBJECT DriverObject;
static DRIVER_EXTENSION DriverExtension;
static DEVICE_OBJECT FunctionalDevice, PhysicalDevice;
static LONG Transactions;
static ULONG Questions;

NTSTATUS DxgkBeginKmdTransactionWithin(PDXGKRNL_ADAPTER Tested, ULONG Milliseconds) { Transactions++; return STATUS_SUCCESS; }
BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Tested) { Transactions++; return TRUE; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Tested) { Transactions--; }
VOID DxgkDisplayLoadOutputOrders(PDXGKRNL_ADAPTER Tested) { }
VOID DxgkDisplaySaveOutputOrders(PDXGKRNL_ADAPTER Tested) { }
VOID DxgkpBeginSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Tested) { Tested->SharedSurfaceMutationDepth++; }
VOID DxgkpEndSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Tested) { Tested->SharedSurfaceMutationDepth--; }
VOID DxgkpDisplayPublishInitialMode(PDXGKRNL_ADAPTER Tested, BOOLEAN RequestedMode) { }
VOID DxgkDisplayNotifyMonitorEvent(PDXGKRNL_ADAPTER Tested) { }
VOID DxgkDisplayPresentBootScreen(PDXGKRNL_ADAPTER Tested) { }

VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK_MSG(DeviceObject == &PhysicalDevice && Type == BusRelations, "the wrong relations were invalidated");
    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL, "the PnP manager was called under a spin lock");
    Questions++;
}

NTSTATUS
DxgkpDisplayCommitVidPnCandidate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _Out_ PDXGKP_DISPLAY_COMMIT_RESULT Result)
{
    RtlZeroMemory(Result, sizeof(*Result));
    Result->VidPnCommitted = TRUE;
    return STATUS_SUCCESS;
}

static BOOLEAN
IsMutex(
    _In_ PVOID Object)
{
    return Object == &g_PostDisplayOwnershipMutex ||
           Object == &Adapter.AdapterMutex || Object == &Adapter.SharedPrimaryMutex || Object == &Adapter.VidPnMutex;
}

/* The mutexes know their owner, and the owner can take them again */
NTSTATUS
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (IsMutex(Object))
    {
        PKMUTEX Mutex = Object;

        HOST_CHECK_MSG(Header->SignalState > 0 || Mutex->OwnerThread == KeGetCurrentThread(), "a mutex wait would block");
        Mutex->OwnerThread = KeGetCurrentThread();
        Header->SignalState--;
        return STATUS_SUCCESS;
    }
    if (Header->SignalState <= 0)
    {
        HOST_CHECK_MSG(Timeout != NULL && Timeout->QuadPart == 0, "a wait on an unsignalled object would block");
        return STATUS_TIMEOUT;
    }
    if (Header->Type == SynchronizationEvent)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

LONG
KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK_MSG(IsMutex(Mutex) && Mutex->OwnerThread == KeGetCurrentThread() && Mutex->Header.SignalState <= 0,
                   "a mutex was released by a thread that does not hold it");
    if (Mutex->Header.SignalState == 0)
        Mutex->OwnerThread = NULL;
    return Mutex->Header.SignalState++;
}

static NTSTATUS APIENTRY
DriverSetTimings(
    IN_CONST_HANDLE Context,
    IN_OUT_PDXGKARG_SETTIMINGSFROMVIDPN Args)
{
    return STATUS_SUCCESS;
}

/* A started adapter whose only output has no monitor, with every rebuild behind it */
static PDXGK_CHILD_PDO_EXTENSION
StartAdapter(VOID)
{
    PDXGK_CHILD_DESCRIPTOR Children;
    ULONG Generation = 0;
    PDXGKP_VIDPN VidPn;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&MiniportContext, sizeof(MiniportContext));
    Questions = 0;
    DriverObject.DriverExtension = &DriverExtension;
    FunctionalDevice.DriverObject = &DriverObject;
    MiniportContext.InitData.s.DxgkDdiSetTimingsFromVidPn = DriverSetTimings;
    KeInitializeMutex(&Adapter.AdapterMutex, 0);
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeSpinLock(&Adapter.ChildListLock);
    KeInitializeSpinLock(&Adapter.SharedPowerLock);
    KeInitializeEvent(&Adapter.AdapterStartCompletedEvent, NotificationEvent, FALSE);
    InitializeListHead(&Adapter.ChildListHead);
    InitializeListHead(&Adapter.SharedPowerRegistrations);
    DxgkVidPnInitializeHotPlugWorker(&Adapter);
    Adapter.MiniportContext = &MiniportContext;
    Adapter.FunctionalDeviceObject = &FunctionalDevice;
    Adapter.PhysicalDeviceObject = &PhysicalDevice;
    Adapter.State = DxgkAdapterStateStopped;
    HOST_CHECK_MSG(NT_SUCCESS(DxgkpBeginAdapterStart(&Adapter, &Generation)), "the adapter start did not begin");
    Children = ExAllocatePoolZero(NonPagedPool, 2 * sizeof(*Children), TAG_DXGK_RESOURCES);
    Children[0].ChildDeviceType = TypeVideoOutput;
    Children[0].ChildUid = CHILD_UID;
    Children[0].ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible;
    Adapter.ChildDescriptors = Children;
    Adapter.NumberOfChildren = 1;
    Adapter.NumberOfVideoPresentSources = 1;
    VidPn = DxgkpAllocateVidPn(&Adapter, 1);
    HOST_CHECK(VidPn != NULL);
    VidPn->NumSources = 1;
    VidPn->NumTargets = 1;
    Adapter.VidPn = VidPn;
    DxgkpCompleteAdapterStart(&Adapter, Generation, STATUS_SUCCESS, TRUE);
    HOST_CHECK(NT_SUCCESS(DxgkpEnumerateChildren(&Adapter, DxgkpReadChildEnumerationEpoch(&Adapter))));
    HostRunWorkItems();
    HOST_CHECK_MSG(Adapter.HotPlugRebuiltGeneration == Adapter.HotPlugGeneration, "the start left a rebuild open");
    HOST_CHECK(!IsListEmpty(&Adapter.ChildListHead));
    HOST_CHECK_MSG(Questions == 0, "a rebuild without a waiting monitor bothered the PnP manager");
    return CONTAINING_RECORD(Adapter.ChildListHead.Flink, DXGK_CHILD_PDO_EXTENSION, ListEntry);
}

static VOID
StopAdapter(VOID)
{
    PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(RemoveHeadList(&Adapter.ChildListHead), DXGK_CHILD_PDO_EXTENSION, ListEntry);

    HOST_CHECK(IsListEmpty(&Adapter.ChildListHead));
    HOST_CHECK(Transactions == 0 && Adapter.SharedSurfaceMutationDepth == 0);
    if (Child->DeviceObject != NULL)
        IoDeleteDevice(Child->DeviceObject);
    ExFreePoolWithTag(Child, TAG_DXGK_CHILD_PDO);
    ExFreePoolWithTag(Adapter.ChildDescriptors, TAG_DXGK_RESOURCES);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Adapter.VidPn);
}

static ULONG
CountMonitors(VOID)
{
    PDEVICE_RELATIONS Relations = NULL;
    ULONG Count;

    HOST_CHECK_MSG(NT_SUCCESS(DxgkpQueryBusRelations(&Adapter, &Relations)) && Relations != NULL, "the PnP manager got no relations");
    Count = Relations->Count;
    ExFreePoolWithTag(Relations, TAG_DXGK_RESOURCES);
    return Count;
}

static VOID
Connect(
    _In_ BOOLEAN Connected)
{
    BOOLEAN Changed = FALSE;

    HOST_CHECK(NT_SUCCESS(DxgkPnpIndicateChildConnection(&Adapter, CHILD_UID, Connected, &Changed)) && Changed);
    HOST_CHECK(NT_SUCCESS(DxgkVidPnQueueHotPlugRebuild(&Adapter)));
}

/* The PnP manager can ask between the connection and the rebuild that finds out what the monitor can show */
static VOID
TestQuestionBeforeTheRebuild(VOID)
{
    PDXGK_CHILD_PDO_EXTENSION Child = StartAdapter();

    HOST_CHECK(CountMonitors() == 0);
    Connect(TRUE);
    HOST_CHECK_MSG(Adapter.HotPlugRebuiltGeneration < (LONG64)Child->ConnectSequence, "the rebuild ran too early for this test");
    HOST_CHECK_MSG(CountMonitors() == 0, "a monitor was announced before the displays were rebuilt for it");
    HOST_CHECK_MSG(!Child->Reported, "the withheld monitor counts as reported");
    HOST_CHECK(Questions == 0);
    HostRunWorkItems();
    HOST_CHECK_MSG(Adapter.HotPlugRebuiltGeneration >= (LONG64)Child->ConnectSequence, "the displays were not rebuilt");
    HOST_CHECK_MSG(Questions == 1, "the PnP manager was told %u times to ask again", (unsigned)Questions);
    HOST_CHECK_MSG(CountMonitors() == 1, "the monitor stayed away after the rebuild");
    HOST_CHECK(Child->Reported && Child->ReportedConnectSequence == Child->ConnectSequence);
    HOST_CHECK(NT_SUCCESS(DxgkVidPnQueueHotPlugRebuild(&Adapter)));
    HOST_CHECK_MSG(CountMonitors() == 1, "an unrelated rebuild took the monitor away");
    HostRunWorkItems();
    HOST_CHECK_MSG(Questions == 1, "a later rebuild bothered the PnP manager");
    StopAdapter();
}

static VOID
TestQuestionAfterTheRebuild(VOID)
{
    StartAdapter();
    Connect(TRUE);
    HostRunWorkItems();
    HOST_CHECK_MSG(CountMonitors() == 1, "a monitor was withheld after its rebuild");
    HOST_CHECK_MSG(Questions == 0, "nobody waited and the PnP manager was told to ask again");
    StopAdapter();
}

static VOID
TestMonitorLeavesBeforeTheRebuild(VOID)
{
    PDXGK_CHILD_PDO_EXTENSION Child = StartAdapter();

    Connect(TRUE);
    HOST_CHECK(CountMonitors() == 0);
    Connect(FALSE);
    HostRunWorkItems();
    HOST_CHECK_MSG(Questions == 0, "the PnP manager was told of a monitor that is gone");
    HOST_CHECK(CountMonitors() == 0 && !Child->AwaitsRebuild);
    Connect(TRUE);
    HOST_CHECK(CountMonitors() == 0);
    HostRunWorkItems();
    HOST_CHECK(Questions == 1 && CountMonitors() == 1);
    StopAdapter();
}

int main(void)
{
    KeInitializeMutex(&g_PostDisplayOwnershipMutex, 0);
    TestQuestionBeforeTheRebuild();
    TestQuestionAfterTheRebuild();
    TestMonitorLeavesBeforeTheRebuild();
    return HOST_CHECK_DONE();
}
