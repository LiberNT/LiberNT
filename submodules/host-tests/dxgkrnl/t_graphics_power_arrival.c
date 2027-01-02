/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The graphics power interface arrives only once the adapter has read the connection state of its children
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/sharedpower.c"
#include <hostrt.h>

static ULONG EnableCalls;
static ULONG DisableCalls;

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT PhysicalDeviceObject, CONST GUID *InterfaceClassGuid,
                                         PUNICODE_STRING ReferenceString, PUNICODE_STRING SymbolicLinkName)
{
    HOST_CHECK_MSG(IsEqualGUID(InterfaceClassGuid, &GUID_DEVINTERFACE_GRAPHICSPOWER),
                   "the adapter registered an interface other than GRAPHICSPOWER");
    return RtlCreateUnicodeString(SymbolicLinkName, L"\\??\\PCI#VEN_8086&DEV_46D1#GRAPHICSPOWER") ? STATUS_SUCCESS
                                                                                              : STATUS_NO_MEMORY;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING SymbolicLinkName, BOOLEAN Enable)
{
    HOST_CHECK_MSG(SymbolicLinkName->Buffer != NULL, "the interface state was set through a freed name");
    if (Enable)
        EnableCalls++;
    else
        DisableCalls++;
    return STATUS_SUCCESS;
}

static DXGKRNL_POWER_COMPONENT Components[2];
static DXGKRNL_MINIPORT_CONTEXT MiniportContext;
static LONG Transactions;

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Adapter) { Transactions++; return TRUE; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Adapter) { Transactions--; }
VOID DxgkDisplayLoadOutputOrders(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkDisplaySaveOutputOrders(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkpBeginSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Adapter) { Adapter->SharedSurfaceMutationDepth++; }
VOID DxgkpEndSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Adapter) { Adapter->SharedSurfaceMutationDepth--; }

static ULONG Commits;

NTSTATUS
DxgkpDisplayCommitVidPnCandidate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _Out_ PDXGKP_DISPLAY_COMMIT_RESULT Result)
{
    Commits++;
    RtlZeroMemory(Result, sizeof(*Result));
    Result->VidPnCommitted = TRUE;
    return STATUS_SUCCESS;
}

VOID DxgkpDisplayPublishInitialMode(PDXGKRNL_ADAPTER Adapter, BOOLEAN RequestedMode) { }
VOID DxgkDisplayNotifyMonitorEvent(PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS DxgkPnpEnumerateStartedAdapter(PDXGKRNL_ADAPTER Adapter) { return STATUS_RETRY; }
VOID DxgkDisplayPresentBootScreen(PDXGKRNL_ADAPTER Adapter) { }
BOOLEAN DxgkPnpReleaseRebuiltMonitorsLocked(PDXGKRNL_ADAPTER Adapter) { return FALSE; }
VOID DxgkBeginAdapterRundown(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK_MSG(FALSE, "a hot-plug pass gave the adapter up"); }

static PDXGKRNL_ADAPTER Tested;

static BOOLEAN
IsMutex(
    _In_ PVOID Object)
{
    return Object == &g_PostDisplayOwnershipMutex ||
           (Tested != NULL && (Object == &Tested->AdapterMutex || Object == &Tested->SharedPrimaryMutex ||
                               Object == &Tested->VidPnMutex));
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

static VOID
InitializeAdapter(
    _Out_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Sources)
{
    RtlZeroMemory(Adapter, sizeof(*Adapter));
    RtlZeroMemory(&MiniportContext, sizeof(MiniportContext));
    Tested = Adapter;
    KeInitializeMutex(&Adapter->AdapterMutex, 0);
    KeInitializeMutex(&Adapter->SharedPrimaryMutex, 0);
    KeInitializeMutex(&Adapter->VidPnMutex, 0);
    KeInitializeSpinLock(&Adapter->ChildListLock);
    KeInitializeSpinLock(&Adapter->SharedPowerLock);
    InitializeListHead(&Adapter->ChildListHead);
    InitializeListHead(&Adapter->SharedPowerRegistrations);
    KeInitializeEvent(&Adapter->AdapterStartCompletedEvent, NotificationEvent, FALSE);
    DxgkVidPnInitializeHotPlugWorker(Adapter);
    Adapter->MiniportContext = &MiniportContext;
    Adapter->NumberOfVideoPresentSources = Sources;
    Components[1].Info.ComponentMapping.ComponentType = DXGK_POWER_COMPONENT_SHARED;
    Adapter->PowerComponents = Components;
    Adapter->PowerComponentCount = RTL_NUMBER_OF(Components);
    Adapter->PoFxHandle = (POHANDLE)Adapter;
    Adapter->State = DxgkAdapterStateStarting;
    Adapter->AdapterStartGeneration = 1;
    EnableCalls = DisableCalls = 0;
    DxgkpSharedPowerRegisterInterface(Adapter);
    HOST_CHECK_MSG(Adapter->GraphicsPowerInterfaceName.Buffer != NULL,
                   "an adapter with a shared power component registered no GRAPHICSPOWER interface");
}

/* Lets the hot-plug rebuild get as far as reading the connection state of the children */
static VOID
RebuildReadsTheChildren(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_VIDPN VidPn = DxgkpAllocateVidPn(Adapter, 1);

    HOST_CHECK_MSG(VidPn != NULL, "no committed topology for the rebuild to start from");
    VidPn->NumSources = 1;
    VidPn->NumTargets = 1;
    Adapter->VidPn = VidPn;
    MiniportContext.InitData.s.DxgkDdiSetTimingsFromVidPn = DriverSetTimings;
}

static VOID
ReleaseTopology(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    HOST_CHECK_MSG(Transactions == 0, "a hot-plug pass left %d driver transactions open", (int)Transactions);
    HOST_CHECK_MSG(Adapter->SharedSurfaceMutationDepth == 0, "a hot-plug pass left the shared surfaces in mutation");
    if (Adapter->VidPn != NULL)
        DxgkVidPnDestroy((D3DKMDT_HVIDPN)Adapter->VidPn);
    Adapter->VidPn = NULL;
}

static VOID
DrainConnectionChanges(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    LONG64 Generation = Adapter->HotPlugGeneration;

    HOST_CHECK_MSG(NT_SUCCESS(DxgkVidPnQueueConnectionChangeDrain(Adapter)), "the connection-change drain was not queued");
    HostRunWorkItems();
    HOST_CHECK_MSG(Adapter->HotPlugGeneration == Generation, "a drain without a connection change published a hot-plug generation");
    HOST_CHECK_MSG(Adapter->HotPlugWorkActive == 0, "the hot-plug worker stayed active after an idle drain");
}

static VOID
EnumerateChildren(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    KIRQL OldIrql;
    LONG64 Epoch;

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    Epoch = DxgkHotPlugWorkCoreBeginEnumerationEpochLocked(&Adapter->ChildEnumerationEpoch,
                                                           &Adapter->ChildRelationsEnumerated);
    if (DxgkHotPlugWorkCorePublishEnumerationLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated,
                                                    Epoch))
    {
        (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    (VOID)DxgkVidPnQueueHotPlugRebuild(Adapter);
}

static VOID
TestArrivalWaitsForTheChildren(VOID)
{
    static DXGKRNL_ADAPTER Adapter;

    InitializeAdapter(&Adapter, 1);
    RebuildReadsTheChildren(&Adapter);
    DxgkpCompleteAdapterStart(&Adapter, 1, STATUS_SUCCESS, TRUE);
    HOST_CHECK_MSG(Adapter.State == DxgkAdapterStateStarted, "the adapter did not reach the started state");
    HOST_CHECK_MSG(EnableCalls == 0,
                   "the GRAPHICSPOWER interface arrived before the adapter read the connection state of its children");

    HostRunWorkItems();
    HOST_CHECK_MSG(EnableCalls == 0,
                   "the GRAPHICSPOWER interface arrived from a hot-plug pass that ran before the children were enumerated");

    EnumerateChildren(&Adapter);
    HostRunWorkItems();
    HOST_CHECK_MSG(EnableCalls == 1, "the GRAPHICSPOWER interface did not arrive once the children were enumerated");
    HOST_CHECK_MSG(Adapter.GraphicsPowerInterfaceEnabled, "the adapter does not record the interface as enabled");
    HOST_CHECK_MSG(Adapter.SharedPowerOpen, "the adapter refuses shared power registrations after the arrival");

    EnumerateChildren(&Adapter);
    HostRunWorkItems();
    HOST_CHECK_MSG(EnableCalls == 1, "a later hot-plug pass announced the GRAPHICSPOWER interface again");

    DxgkpSharedPowerShutdown(&Adapter);
    HOST_CHECK_MSG(DisableCalls == 1, "stopping the adapter did not withdraw the GRAPHICSPOWER interface");
    HOST_CHECK_MSG(!Adapter.SharedPowerOpen, "stopping the adapter left shared power registrations open");
    ReleaseTopology(&Adapter);
}

static VOID
TestOnlyAPassThatReadsTheChildrenAnnounces(VOID)
{
    static DXGKRNL_ADAPTER Adapter;

    InitializeAdapter(&Adapter, 1);
    DxgkpCompleteAdapterStart(&Adapter, 1, STATUS_SUCCESS, TRUE);
    EnumerateChildren(&Adapter);
    HostRunWorkItems();
    HOST_CHECK_MSG(EnableCalls == 0,
                   "the GRAPHICSPOWER interface arrived from a hot-plug pass that failed before reading the children");

    DrainConnectionChanges(&Adapter);
    HOST_CHECK_MSG(EnableCalls == 0,
                   "the GRAPHICSPOWER interface arrived from an idle hot-plug pass after a failed one");

    RebuildReadsTheChildren(&Adapter);
    EnumerateChildren(&Adapter);
    HostRunWorkItems();
    HOST_CHECK_MSG(EnableCalls == 1, "the GRAPHICSPOWER interface did not arrive once a pass read the children");

    DrainConnectionChanges(&Adapter);
    HOST_CHECK_MSG(EnableCalls == 1, "an idle hot-plug pass announced the GRAPHICSPOWER interface again");

    (VOID)DxgkVidPnQueueHotPlugRebuild(&Adapter);
    HostRunWorkItems();
    EnumerateChildren(&Adapter);
    HostRunWorkItems();
    HOST_CHECK_MSG(EnableCalls == 1, "a later hot-plug pass announced the GRAPHICSPOWER interface again");

    DxgkpSharedPowerShutdown(&Adapter);
    HOST_CHECK_MSG(DisableCalls == 1, "stopping the adapter did not withdraw the GRAPHICSPOWER interface");
    ReleaseTopology(&Adapter);
}

static VOID
TestStopBeforeEnumerationAnnouncesNothing(VOID)
{
    static DXGKRNL_ADAPTER Adapter;

    InitializeAdapter(&Adapter, 1);
    DxgkpCompleteAdapterStart(&Adapter, 1, STATUS_SUCCESS, TRUE);
    HostRunWorkItems();
    DxgkpSharedPowerShutdown(&Adapter);
    HOST_CHECK_MSG(Adapter.GraphicsPowerInterfaceName.Buffer == NULL, "stopping the adapter kept the interface name");

    EnumerateChildren(&Adapter);
    HostRunWorkItems();
    HOST_CHECK_MSG(EnableCalls == 0, "the GRAPHICSPOWER interface arrived after the adapter stopped");
    HOST_CHECK_MSG(!Adapter.SharedPowerOpen, "shared power registrations opened after the adapter stopped");
}

static VOID
TestAdapterWithoutOutputsAnnouncesAtStart(VOID)
{
    static DXGKRNL_ADAPTER Adapter;

    InitializeAdapter(&Adapter, 0);
    DxgkpCompleteAdapterStart(&Adapter, 1, STATUS_SUCCESS, TRUE);
    HOST_CHECK_MSG(EnableCalls == 1, "an adapter without outputs never announced its GRAPHICSPOWER interface");
    HOST_CHECK_MSG(Adapter.SharedPowerOpen, "an adapter without outputs refuses shared power registrations");
    DxgkpSharedPowerShutdown(&Adapter);
}

int main(void)
{
    KeInitializeMutex(&g_PostDisplayOwnershipMutex, 0);
    TestArrivalWaitsForTheChildren();
    TestOnlyAPassThatReadsTheChildrenAnnounces();
    TestStopBeforeEnumerationAnnouncesNothing();
    TestAdapterWithoutOutputsAnnouncesAtStart();
    return HOST_CHECK_DONE();
}
