/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS takes an NDIS 6 miniport to D3 when the system sleeps and back to D0 when it wakes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/network/ndis/ndis/60driver.c"
#include "drivers/network/ndis/ndis/60adapter.c"
#include <hostrt.h>

#define MINIPORT_CONTEXT ((NDIS_HANDLE)(ULONG_PTR)0x5A5A0000)

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Fdo, Pdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;

static ULONG Requests;
static DEVICE_POWER_STATE RequestedState;
static PREQUEST_POWER_COMPLETE RequestDone;
static PVOID RequestContext;
static NTSTATUS RequestStatus;

static ULONG SystemForwards, DeviceForwards, MiniportCalls, MiniportCallsBeforeForward;
static DEVICE_POWER_STATE MiniportState, ProtocolState;
static PWORK_QUEUE_ITEM Queued;

/* The miniport publishes its context and its general attributes from InitializeEx */
static NDIS_STATUS NTAPI FakeInitializeEx(NDIS_HANDLE MiniportAdapterHandle, NDIS_HANDLE MiniportDriverContext,
                                          PNDIS_MINIPORT_INIT_PARAMETERS MiniportInitParameters)
{
    PNDIS6_ADAPTER_EXT AdapterExt = NDIS6_EXT((PLOGICAL_ADAPTER)MiniportAdapterHandle);

    (void)MiniportDriverContext; (void)MiniportInitParameters;
    AdapterExt->MiniportAdapterContext = MINIPORT_CONTEXT;
    AdapterExt->GeneralAttrsValid = TRUE;
    return NDIS_STATUS_SUCCESS;
}

NDIS_STATUS Ndis6SetMiniportDevicePowerState(PNDIS6_ADAPTER_EXT AdapterExt, DEVICE_POWER_STATE State)
{
    HOST_CHECK(AdapterExt == &Ext && KeGetCurrentIrql() == PASSIVE_LEVEL);
    MiniportCalls++;
    MiniportState = State;
    return NDIS_STATUS_SUCCESS;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    HOST_CHECK(DeviceObject == &Pdo && MinorFunction == IRP_MN_SET_POWER && Irp == NULL);
    HOST_CHECK_MSG(SystemForwards == 0, "the system request went down before the device followed it");
    Requests++;
    RequestedState = PowerState.DeviceState;
    RequestDone = CompletionFunction;
    RequestContext = Context;
    return RequestStatus;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(DeviceObject == &Fdo && Type == DevicePowerState);
    return State;
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    (void)QueueType;
    HOST_CHECK(Queued == NULL);
    Queued = WorkItem;
}

/* The bus finishes a device request at once, at DISPATCH_LEVEL */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Irp);

    HOST_CHECK(DeviceObject == &LowerDevice);
    if (Next->Parameters.Power.Type == SystemPowerState)
    {
        SystemForwards++;
        return STATUS_SUCCESS;
    }
    DeviceForwards++;
    MiniportCallsBeforeForward = MiniportCalls;
    if (Next->CompletionRoutine != NULL)
    {
        KIRQL Irql = HostIrql;

        HostIrql = DISPATCH_LEVEL;
        Irp->IoStatus.Status = STATUS_SUCCESS;
        HOST_CHECK(Next->CompletionRoutine(&Fdo, Irp, Next->Context) == STATUS_MORE_PROCESSING_REQUIRED);
        HostIrql = Irql;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    return IofCallDriver(DeviceObject, Irp);
}

/* The rest of the stack is empty */
VOID MiniStopHangTimer(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID Ndis6UnbindAllProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID ndisUnbindProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID Ndis6DetachFiltersFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
NDIS_STATUS Ndis6PauseProtocolBindings(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
VOID Ndis6RestartProtocolBindings(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
NDIS_STATUS Ndis6PauseFilterModules(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
NDIS_STATUS Ndis6RestartFilterModules(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
NDIS_STATUS Ndis6NotifyProtocolBindingsPower(PLOGICAL_ADAPTER LogicalAdapter, DEVICE_POWER_STATE State)
{
    (void)LogicalAdapter;
    ProtocolState = State;
    return NDIS_STATUS_SUCCESS;
}
VOID Ndis6FreePorts(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; }

static VOID NTAPI FakeShutdownEx(NDIS_HANDLE MiniportAdapterContext, NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    (void)MiniportAdapterContext; (void)ShutdownAction;
}

static VOID Reset(BOOLEAN Started)
{
    RtlZeroMemory(&Driver, sizeof(Driver));
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Ext, sizeof(Ext));
    RtlZeroMemory(&Block, sizeof(Block));

    Block.Characteristics.InitializeHandlerEx = FakeInitializeEx;
    Block.Characteristics.ShutdownHandlerEx = FakeShutdownEx;
    Ext.Adapter = &Adapter;
    Ext.DriverBlock = &Block;
    Ext.FunctionalDeviceObject = &Fdo;
    Ext.DevicePowerState = PowerDeviceD0;
    KeInitializeEvent(&Ext.TxDrainEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Ext.PowerWorkIdleEvent, NotificationEvent, TRUE);
    KeInitializeMutex(&Ext.PauseRestartMutex, 0);
    KeInitializeMutex(&Ext.StackTransitionMutex, 0);
    InitializeListHead(&Adapter.ProtocolListHead);
    Adapter.IsNdis6 = TRUE;
    Adapter.Ndis6Context = &Ext;
    Adapter.NdisMiniportBlock.NextDeviceObject = &LowerDevice;
    Adapter.NdisMiniportBlock.PhysicalDeviceObject = &Pdo;
    Fdo.DriverObject = &Driver;
    Fdo.DeviceExtension = &Adapter;

    Requests = SystemForwards = DeviceForwards = MiniportCalls = MiniportCallsBeforeForward = 0;
    RequestDone = NULL;
    RequestStatus = STATUS_PENDING;
    Queued = NULL;
    HostIrql = PASSIVE_LEVEL;
    if (Started)
    {
        HOST_CHECK(Ndis6CallMiniportInitializeEx(&Adapter) == NDIS_STATUS_SUCCESS);
        Ext.Initialized = TRUE;
    }
}

static PIRP PowerIrp(UCHAR Minor, POWER_STATE_TYPE Type, ULONG State)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = &Fdo;
    Stack->Parameters.Power.Type = Type;
    if (Type == SystemPowerState)
        Stack->Parameters.Power.State.SystemState = (SYSTEM_POWER_STATE)State;
    else
        Stack->Parameters.Power.State.DeviceState = (DEVICE_POWER_STATE)State;
    return Irp;
}

/* What the power manager does with the request: it reaches the same driver, then its requester hears of it */
static VOID RunDeviceRequest(NTSTATUS Result)
{
    PIRP Irp = PowerIrp(IRP_MN_SET_POWER, DevicePowerState, RequestedState);
    IO_STATUS_BLOCK Iosb = { 0 };
    POWER_STATE State;
    NTSTATUS Status;

    Status = Ndis6DispatchPower(&Fdo, Irp);
    HOST_CHECK((Queued != NULL) == (RequestedState == PowerDeviceD0));
    if (Queued != NULL)
    {
        PWORK_QUEUE_ITEM Item = Queued;

        HOST_CHECK_MSG(Status == STATUS_PENDING, "D0 waits for a worker, but the caller got 0x%lx", (ULONG)Status);
        HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED);
        Queued = NULL;
        Item->WorkerRoutine(Item->Parameter);
    }
    HOST_CHECK_MSG(SystemForwards == 0, "the system request did not wait for the device");
    Iosb.Status = Result;
    State.DeviceState = RequestedState;
    HOST_CHECK(RequestDone != NULL);
    if (RequestDone != NULL)
    {
        HostIrql = DISPATCH_LEVEL;
        RequestDone(&Pdo, IRP_MN_SET_POWER, State, RequestContext, &Iosb);
        HostIrql = PASSIVE_LEVEL;
    }
    free(Irp);
}

static VOID Follow(SYSTEM_POWER_STATE System, DEVICE_POWER_STATE Expected, NTSTATUS Result)
{
    PIRP Irp = PowerIrp(IRP_MN_SET_POWER, SystemPowerState, System);
    ULONG Calls = MiniportCalls, Forwards = DeviceForwards;
    NTSTATUS Status;

    Requests = SystemForwards = 0;
    Status = Ndis6DispatchPower(&Fdo, Irp);
    HOST_CHECK_MSG(Requests == 1, "S%d: %lu device requests", System - PowerSystemWorking, Requests);
    if (Requests == 1)
    {
        HOST_CHECK_MSG(Status == STATUS_PENDING, "S%d: 0x%lx", System - PowerSystemWorking, (ULONG)Status);
        HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED);
        HOST_CHECK_MSG(RequestedState == Expected, "S%d: asked for D%d", System - PowerSystemWorking, RequestedState - PowerDeviceD0);
        RunDeviceRequest(Result);
    }
    HOST_CHECK_MSG(MiniportCalls == Calls + 1 && MiniportState == Expected, "S%d: %lu calls, the miniport is in D%d",
                   System - PowerSystemWorking, MiniportCalls - Calls, MiniportState - PowerDeviceD0);
    HOST_CHECK(DeviceForwards == Forwards + 1);
    HOST_CHECK_MSG(ProtocolState == Expected, "S%d: the protocols know of D%d", System - PowerSystemWorking, ProtocolState - PowerDeviceD0);
    HOST_CHECK_MSG(MiniportCallsBeforeForward == (Expected == PowerDeviceD0 ? Calls : Calls + 1),
                   "S%d: the bus and the miniport changed in the wrong order", System - PowerSystemWorking);
    HOST_CHECK_MSG(SystemForwards == 1, "S%d: went down %lu times", System - PowerSystemWorking, SystemForwards);
    HOST_CHECK(Ext.DevicePowerState == Expected && Ext.PowerWorkBusy == 0);
    free(Irp);
}

static VOID SleepAndWake(SYSTEM_POWER_STATE System)
{
    Reset(TRUE);
    Follow(System, PowerDeviceD3, STATUS_SUCCESS);
    Follow(PowerSystemWorking, PowerDeviceD0, STATUS_SUCCESS);
    Follow(System, PowerDeviceD3, STATUS_SUCCESS);
    Follow(PowerSystemWorking, PowerDeviceD0, STATUS_UNSUCCESSFUL);
}

/* A set request may not fail: without a device request it goes down as it is */
static VOID GoesDown(UCHAR Minor, SYSTEM_POWER_STATE System, ULONG ExpectedRequests)
{
    PIRP Irp = PowerIrp(Minor, SystemPowerState, System);

    Ndis6DispatchPower(&Fdo, Irp);
    HOST_CHECK_MSG(Requests == ExpectedRequests, "%lu device requests", Requests);
    HOST_CHECK_MSG(SystemForwards == 1, "went down %lu times", SystemForwards);
    HOST_CHECK(MiniportCalls == 0);
    free(Irp);
}

int main(void)
{
    SYSTEM_POWER_STATE System;

    for (System = PowerSystemSleeping1; System <= PowerSystemHibernate; System++)
        SleepAndWake(System);

    Reset(TRUE);
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    GoesDown(IRP_MN_SET_POWER, PowerSystemSleeping3, 1);
    Reset(FALSE);
    GoesDown(IRP_MN_SET_POWER, PowerSystemSleeping3, 0);
    Reset(TRUE);
    GoesDown(IRP_MN_QUERY_POWER, PowerSystemSleeping3, 0);
    Reset(TRUE);
    GoesDown(IRP_MN_SET_POWER, PowerSystemShutdown, 0);
    return HOST_CHECK_DONE();
}
