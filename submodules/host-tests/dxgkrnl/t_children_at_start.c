/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A started adapter knows its children before the PnP manager asks for them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/pnp.c"
#include "drivers/directx/dxgkrnl/child_core.c"
#include "drivers/directx/dxgkrnl/sharedpower.c"
#include <hostrt.h>

#define CHILDREN 3
#define CONNECTED_UID 0x20

static const ULONG ChildUids[CHILDREN] = { 0x10, CONNECTED_UID, 0x30 };

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT MiniportContext;
static DRIVER_OBJECT DriverObject;
static DRIVER_EXTENSION DriverExtension;
static DEVICE_OBJECT FunctionalDevice;
static ULONG StatusQueries, Rebuilds, RebuildsAwaitingChildren;
static LONG Transactions;

NTSTATUS DxgkBeginKmdTransactionWithin(PDXGKRNL_ADAPTER Tested, ULONG Milliseconds)
{
    HOST_CHECK_MSG(Transactions == 0, "a driver call began inside another one");
    Transactions++;
    Tested->KmdTransactionOwnerThread = PsGetCurrentThread();
    return STATUS_SUCCESS;
}

VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER Tested)
{
    Transactions--;
    Tested->KmdTransactionOwnerThread = NULL;
}

BOOLEAN DxgkVidPnHasHotPlugWork(PDXGKRNL_ADAPTER Tested) { return TRUE; }
VOID DxgkVidPnRefreshConnectedChildEdids(PDXGKRNL_ADAPTER Tested) { }

NTSTATUS DxgkVidPnQueueHotPlugRebuild(PDXGKRNL_ADAPTER Tested)
{
    Rebuilds++;
    if (DxgkHotPlugWorkCoreAwaitsEnumerationLocked(&Tested->ChildRelationsEnumerated))
        RebuildsAwaitingChildren++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
QueryChildRelations(
    IN_CONST_PVOID Context,
    PDXGK_CHILD_DESCRIPTOR Children,
    ULONG Size)
{
    HostFail("the connectors were read from the driver again");
}

static NTSTATUS APIENTRY
QueryChildStatus(
    IN_CONST_PVOID Context,
    INOUT_PDXGK_CHILD_STATUS Status,
    IN_BOOLEAN NonDestructiveOnly)
{
    StatusQueries++;
    Status->HotPlug.Connected = Status->ChildUid == CONNECTED_UID;
    return STATUS_SUCCESS;
}

static ULONG
CountChildren(
    _Out_ PDXGK_CHILD_PDO_EXTENSION *Connected)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    *Connected = NULL;
    for (Entry = Adapter.ChildListHead.Flink; Entry != &Adapter.ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        Count++;
        HOST_CHECK_MSG(!Child->Reported, "child %u counts as reported before the PnP manager asked", (unsigned)Child->Descriptor.ChildUid);
        if (Child->Connected)
        {
            HOST_CHECK_MSG(*Connected == NULL, "two outputs are connected");
            *Connected = Child;
        }
    }
    return Count;
}

static ULONG
BeginStart(VOID)
{
    PDXGK_CHILD_DESCRIPTOR Children;
    ULONG Generation = 0, i;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&MiniportContext, sizeof(MiniportContext));
    StatusQueries = Rebuilds = RebuildsAwaitingChildren = 0;
    DriverObject.DriverExtension = &DriverExtension;
    FunctionalDevice.DriverObject = &DriverObject;
    MiniportContext.InitData.s.DxgkDdiQueryChildRelations = QueryChildRelations;
    MiniportContext.InitData.s.DxgkDdiQueryChildStatus = QueryChildStatus;
    KeInitializeMutex(&Adapter.AdapterMutex, 0);
    KeInitializeSpinLock(&Adapter.ChildListLock);
    KeInitializeSpinLock(&Adapter.SharedPowerLock);
    KeInitializeEvent(&Adapter.AdapterStartCompletedEvent, NotificationEvent, FALSE);
    InitializeListHead(&Adapter.ChildListHead);
    Adapter.MiniportContext = &MiniportContext;
    Adapter.FunctionalDeviceObject = &FunctionalDevice;
    Adapter.State = DxgkAdapterStateStopped;
    HOST_CHECK_MSG(NT_SUCCESS(DxgkpBeginAdapterStart(&Adapter, &Generation)), "the adapter start did not begin");

    Children = ExAllocatePoolZero(NonPagedPool, (CHILDREN + 1) * sizeof(*Children), TAG_DXGK_RESOURCES);
    for (i = 0; i < CHILDREN; i++)
    {
        Children[i].ChildDeviceType = TypeVideoOutput;
        Children[i].ChildUid = ChildUids[i];
        Children[i].ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible;
    }
    Adapter.ChildDescriptors = Children;
    Adapter.NumberOfChildren = CHILDREN;
    Adapter.NumberOfVideoPresentSources = 1;
    return Generation;
}

static VOID
EndTest(VOID)
{
    while (!IsListEmpty(&Adapter.ChildListHead))
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(RemoveHeadList(&Adapter.ChildListHead), DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->DeviceObject != NULL)
            IoDeleteDevice(Child->DeviceObject);
        ExFreePoolWithTag(Child, TAG_DXGK_CHILD_PDO);
    }
    ExFreePoolWithTag(Adapter.ChildDescriptors, TAG_DXGK_RESOURCES);
    HOST_CHECK_MSG(Transactions == 0, "a driver call was left open");
}

static VOID
TestStartEnumerates(VOID)
{
    PDXGK_CHILD_PDO_EXTENSION Connected, Again;
    PDEVICE_RELATIONS Relations = NULL;
    ULONG Generation = BeginStart(), Queries;

    DxgkpCompleteAdapterStart(&Adapter, Generation, STATUS_SUCCESS, TRUE);
    HOST_CHECK_MSG(Adapter.ChildRelationsEnumerated != 0, "a started adapter waits for the PnP manager to learn its outputs");
    HOST_CHECK_MSG(CountChildren(&Connected) == CHILDREN, "the started adapter does not know all its outputs");
    HOST_CHECK_MSG(Connected != NULL && Connected->Descriptor.ChildUid == CONNECTED_UID, "the connected output is not known");
    if (Connected == NULL)
    {
        EndTest();
        return;
    }
    HOST_CHECK_MSG(Rebuilds != 0 && RebuildsAwaitingChildren == 0, "%u of %u display rebuilds came before the outputs were known",
                   (unsigned)RebuildsAwaitingChildren, (unsigned)Rebuilds);

    Queries = StatusQueries;
    HOST_CHECK_MSG(Queries == CHILDREN, "the outputs were asked for their state %u times", (unsigned)Queries);
    HOST_CHECK_MSG(NT_SUCCESS(DxgkpQueryBusRelations(&Adapter, &Relations)) && Relations != NULL, "the PnP manager got no relations");
    HOST_CHECK_MSG(Relations->Count == 1 && Relations->Objects[0] == Connected->DeviceObject,
                   "the PnP manager did not get the monitor the start found");
    HOST_CHECK_MSG(Connected->Reported, "the monitor does not count as reported");
    Connected->Reported = FALSE;
    HOST_CHECK_MSG(CountChildren(&Again) == CHILDREN && Again == Connected, "the PnP request made the outputs anew");
    ExFreePoolWithTag(Relations, TAG_DXGK_RESOURCES);
    EndTest();
}

static VOID
TestFailedStartDoesNotEnumerate(VOID)
{
    PDXGK_CHILD_PDO_EXTENSION Connected;
    ULONG Generation = BeginStart();

    DxgkpCompleteAdapterStart(&Adapter, Generation, STATUS_UNSUCCESSFUL, FALSE);
    HOST_CHECK_MSG(CountChildren(&Connected) == 0 && StatusQueries == 0 && Rebuilds == 0, "a failed start read the outputs");
    HOST_CHECK_MSG(Adapter.ChildRelationsEnumerated == 0, "a failed start published its outputs");
    EndTest();
}

static VOID
TestFailedAllocationLeavesThePnpRequest(VOID)
{
    PDEVICE_RELATIONS Relations = NULL;
    ULONG Generation = BeginStart();

    HostPoolFailAfter = 0;
    DxgkpCompleteAdapterStart(&Adapter, Generation, STATUS_SUCCESS, TRUE);
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Adapter.State == DxgkAdapterStateStarted, "the start failed with the enumeration");
    HOST_CHECK_MSG(Adapter.ChildRelationsEnumerated == 0, "outputs that were not read were published");

    HOST_CHECK_MSG(NT_SUCCESS(DxgkpQueryBusRelations(&Adapter, &Relations)) && Relations->Count == 1,
                   "the PnP request did not make up for the failed enumeration");
    ExFreePoolWithTag(Relations, TAG_DXGK_RESOURCES);
    HOST_CHECK_MSG(Adapter.ChildRelationsEnumerated != 0, "the PnP request did not publish the outputs");
    EndTest();
}

int main(void)
{
    KeInitializeMutex(&g_PostDisplayOwnershipMutex, 0);
    TestStartEnumerates();
    TestFailedStartDoesNotEnumerate();
    TestFailedAllocationLeavesThePnpRequest();
    return HOST_CHECK_DONE();
}
