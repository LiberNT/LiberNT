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

static VOID
InitializeAdapter(
    _Out_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Sources)
{
    RtlZeroMemory(Adapter, sizeof(*Adapter));
    KeInitializeMutex(&Adapter->AdapterMutex, 0);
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
    TestStopBeforeEnumerationAnnouncesNothing();
    TestAdapterWithoutOutputsAnnouncesAtStart();
    return HOST_CHECK_DONE();
}
