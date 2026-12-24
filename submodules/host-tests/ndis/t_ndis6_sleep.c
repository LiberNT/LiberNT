/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS takes an NDIS 6 miniport down when the system sleeps and back to D0 when it wakes, in the order of Windows 11
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/network/ndis/ndis/60driver.c"
#include "drivers/network/ndis/ndis/60adapter.c"
#include "drivers/network/ndis/ndis/60wake.c"
#include <hostrt.h>

#define MINIPORT_CONTEXT ((NDIS_HANDLE)(ULONG_PTR)0x5A5A0000)

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Fdo, Pdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;

/* The steps in the order they happened, one letter each */
static char Steps[32];
static ULONG Requests;
static UCHAR RequestedMinor;
static DEVICE_POWER_STATE RequestedState;
static PREQUEST_POWER_COMPLETE RequestDone;
static PVOID RequestContext;
static NTSTATUS RequestStatus;

static ULONG SystemForwards, SystemCompletions, DeviceForwards, MiniportCalls;
static DEVICE_POWER_STATE MiniportState, QueriedState, ProtocolState;
static NTSTATUS SystemStatus, BusStatus;
static PIRP SystemIrp;
static PWORK_QUEUE_ITEM Queued;
static BOOLEAN WorkerIsFaster;
static IO_STACK_LOCATION Finished;
static ULONG DeviceCompletions;
static ULONG ArmedPatterns, WakeRequests;

static VOID Step(char Letter)
{
    size_t Length = strlen(Steps);

    HOST_CHECK(Length + 1 < sizeof(Steps));
    Steps[Length] = Letter;
    Steps[Length + 1] = 0;
}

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
    Step('m');
    return NDIS_STATUS_SUCCESS;
}

NDIS_STATUS Ndis6QueryMiniportDevicePowerState(PNDIS6_ADAPTER_EXT AdapterExt, DEVICE_POWER_STATE State)
{
    HOST_CHECK(AdapterExt == &Ext && KeGetCurrentIrql() == PASSIVE_LEVEL);
    QueriedState = State;
    Step('q');
    return NDIS_STATUS_SUCCESS;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    HOST_CHECK(DeviceObject == &Pdo && Irp == NULL);
    if (MinorFunction == IRP_MN_WAIT_WAKE)
    {
        Step('w');
        WakeRequests++;
        return STATUS_PENDING;
    }
    HOST_CHECK(MinorFunction == IRP_MN_SET_POWER || MinorFunction == IRP_MN_QUERY_POWER);
    Step('R');
    Requests++;
    RequestedMinor = MinorFunction;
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
    if (WorkerIsFaster)
    {
        KIRQL Irql = HostIrql;

        HostIrql = PASSIVE_LEVEL;
        WorkItem->WorkerRoutine(WorkItem->Parameter);
        HostIrql = Irql;
        return;
    }
    Queued = WorkItem;
}

/* The bus finishes a request at once, at DISPATCH_LEVEL */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Irp);
    BOOLEAN System = Next->Parameters.Power.Type == SystemPowerState;
    KIRQL Irql = HostIrql;

    HOST_CHECK(DeviceObject == &LowerDevice);
    Step(System ? 'S' : 'D');
    if (System)
        SystemForwards++;
    else
        DeviceForwards++;
    if (Next->CompletionRoutine == NULL)
    {
        if (System)
        {
            SystemCompletions++;
            SystemStatus = BusStatus;
            Step('c');
        }
        return BusStatus;
    }

    HostIrql = DISPATCH_LEVEL;
    Irp->IoStatus.Status = BusStatus;
    if (Next->CompletionRoutine(&Fdo, Irp, Next->Context) != STATUS_MORE_PROCESSING_REQUIRED && System)
    {
        SystemCompletions++;
        SystemStatus = Irp->IoStatus.Status;
        Step('c');
    }
    HostIrql = Irql;
    return BusStatus;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    (void)PriorityBoost;
    if (Irp != SystemIrp)
    {
        DeviceCompletions++;
        /* Whoever still touches the finished request writes here */
        Irp->Tail.Overlay.CurrentStackLocation = &Finished;
        Irp->PendingReturned = TRUE;
        return;
    }
    SystemCompletions++;
    SystemStatus = Irp->IoStatus.Status;
    Step('c');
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

/* a the magic packet pattern, p OID_PM_PARAMETERS, w the request to wake the system goes to the bus */
NDIS_STATUS Ndis6SetMiniportInformation(PNDIS6_ADAPTER_EXT AdapterExt, NDIS_OID Oid, PVOID Information, ULONG Length)
{
    (void)Length;
    HOST_CHECK(AdapterExt == &Ext && KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Oid == OID_PM_PARAMETERS)
        ArmedPatterns = ((PNDIS_PM_PARAMETERS)Information)->EnabledWoLPacketPatterns;
    Step(Oid == OID_PM_PARAMETERS ? 'p' : 'a');
    return NDIS_STATUS_SUCCESS;
}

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
    Ndis6InitializeWake(&Ext);
    KeInitializeMutex(&Ext.PauseRestartMutex, 0);
    KeInitializeMutex(&Ext.StackTransitionMutex, 0);
    InitializeListHead(&Adapter.ProtocolListHead);
    Adapter.IsNdis6 = TRUE;
    Adapter.Ndis6Context = &Ext;
    Adapter.NdisMiniportBlock.NextDeviceObject = &LowerDevice;
    Adapter.NdisMiniportBlock.PhysicalDeviceObject = &Pdo;
    Fdo.DriverObject = &Driver;
    Fdo.DeviceExtension = &Adapter;

    Requests = SystemForwards = SystemCompletions = DeviceForwards = MiniportCalls = 0;
    Steps[0] = 0;
    SystemIrp = NULL;
    BusStatus = STATUS_SUCCESS;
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
static VOID RunDeviceRequest(KIRQL Irql, NTSTATUS Result)
{
    PIRP Irp = PowerIrp(RequestedMinor, DevicePowerState, RequestedState);
    IO_STATUS_BLOCK Iosb = { 0 };
    POWER_STATE State;
    NTSTATUS Status;

    HostIrql = Irql;
    Status = Ndis6DispatchPower(&Fdo, Irp);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK((Queued != NULL) == (RequestedMinor == IRP_MN_SET_POWER && (RequestedState == PowerDeviceD0 || Irql != PASSIVE_LEVEL)));
    if (Queued != NULL)
    {
        PWORK_QUEUE_ITEM Item = Queued;

        HOST_CHECK_MSG(Status == STATUS_PENDING, "the request waits for a worker, but the caller got 0x%lx", (ULONG)Status);
        HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED);
        Queued = NULL;
        Item->WorkerRoutine(Item->Parameter);
    }
    Iosb.Status = Result;
    State.DeviceState = RequestedState;
    if (RequestDone != NULL)
    {
        HostIrql = DISPATCH_LEVEL;
        RequestDone(&Pdo, RequestedMinor, State, RequestContext, &Iosb);
        HostIrql = PASSIVE_LEVEL;
    }
    free(Irp);
}

/* One request of the system and the device request that goes with it. Order is what Windows 11 does:
 * S and D a system and a device request go to the bus, R the device request is asked for, c the system request is done,
 * q OID_PNP_QUERY_POWER, m OID_PNP_SET_POWER */
static VOID Follow(UCHAR Minor, SYSTEM_POWER_STATE System, DEVICE_POWER_STATE Expected, KIRQL Irql, NTSTATUS Result, const char *Order)
{
    PIRP Irp = PowerIrp(Minor, SystemPowerState, System);
    NTSTATUS Status;

    Requests = SystemForwards = SystemCompletions = 0;
    Steps[0] = 0;
    SystemIrp = Irp;
    Status = Ndis6DispatchPower(&Fdo, Irp);
    HOST_CHECK_MSG(Requests == 1, "S%d: %lu device requests", System - PowerSystemWorking, Requests);
    if (Requests == 1)
    {
        HOST_CHECK_MSG(Status == STATUS_PENDING, "S%d: 0x%lx", System - PowerSystemWorking, (ULONG)Status);
        HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED);
        HOST_CHECK(RequestedMinor == Minor);
        HOST_CHECK_MSG(RequestedState == Expected, "S%d: asked for D%d", System - PowerSystemWorking, RequestedState - PowerDeviceD0);
        RunDeviceRequest(Irql, Result);
    }
    HOST_CHECK_MSG(!strcmp(Steps, Order), "S%d minor %u: %s, not %s", System - PowerSystemWorking, Minor, Steps, Order);
    HOST_CHECK_MSG(SystemForwards == 1 && SystemCompletions == 1, "S%d: went down %lu times, done %lu times",
                   System - PowerSystemWorking, SystemForwards, SystemCompletions);
    HOST_CHECK_MSG(SystemStatus == (Minor == IRP_MN_QUERY_POWER ? Result : STATUS_SUCCESS), "S%d: done with 0x%lx",
                   System - PowerSystemWorking, (ULONG)SystemStatus);
    HOST_CHECK(Ext.PowerWorkBusy == 0);
    if (Minor == IRP_MN_SET_POWER)
    {
        HOST_CHECK(MiniportState == Expected && Ext.DevicePowerState == Expected);
        HOST_CHECK_MSG(ProtocolState == Expected, "S%d: the protocols know of D%d", System - PowerSystemWorking, ProtocolState - PowerDeviceD0);
    }
    else
    {
        HOST_CHECK(QueriedState == Expected && MiniportCalls == 0 && Ext.DevicePowerState == PowerDeviceD0);
    }
    free(Irp);
}

static VOID SleepAndWake(SYSTEM_POWER_STATE System, KIRQL Irql)
{
    Reset(TRUE);
    Follow(IRP_MN_QUERY_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "qSRDc");
    Follow(IRP_MN_SET_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "RmDSc");
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, Irql, STATUS_SUCCESS, "SRcDm");
    Follow(IRP_MN_SET_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "RmDSc");
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, Irql, STATUS_UNSUCCESSFUL, "SRcDm");
}

/* A request that a worker finishes before the completion routine returns is no longer the driver's to touch */
static VOID WorkerFinishesFirst(BOOLEAN PendingBelow)
{
    PIRP Irp;

    Reset(TRUE);
    Irp = PowerIrp(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD3);
    HOST_CHECK(Ndis6DispatchPower(&Fdo, Irp) == STATUS_SUCCESS && Ext.DevicePowerState == PowerDeviceD3);
    free(Irp);
    RtlZeroMemory(&Finished, sizeof(Finished));
    DeviceCompletions = 0;
    Irp = PowerIrp(IRP_MN_SET_POWER, DevicePowerState, PowerDeviceD0);
    Irp->PendingReturned = PendingBelow;
    WorkerIsFaster = TRUE;
    HOST_CHECK(Ndis6DispatchPower(&Fdo, Irp) == STATUS_PENDING);
    WorkerIsFaster = FALSE;
    HOST_CHECK_MSG(DeviceCompletions == 1, "finished %lu times", DeviceCompletions);
    HOST_CHECK_MSG(Finished.Control == 0, "the finished request was changed: 0x%x", Finished.Control);
    HOST_CHECK(Ext.PowerWorkBusy == 0 && Ext.DevicePowerState == PowerDeviceD0);
    free(Irp);
}

/* Without a device request the system request still goes down and ends once */
static VOID GoesDown(UCHAR Minor, SYSTEM_POWER_STATE System, ULONG ExpectedRequests, NTSTATUS Expected)
{
    PIRP Irp = PowerIrp(Minor, SystemPowerState, System);

    SystemIrp = Irp;
    Ndis6DispatchPower(&Fdo, Irp);
    HOST_CHECK_MSG(Requests == ExpectedRequests, "%lu device requests", Requests);
    HOST_CHECK_MSG(SystemForwards == 1 && SystemCompletions == 1, "went down %lu times, done %lu times", SystemForwards, SystemCompletions);
    HOST_CHECK_MSG(SystemStatus == Expected, "done with 0x%lx", (ULONG)SystemStatus);
    HOST_CHECK(MiniportCalls == 0);
    HOST_CHECK(ExAcquireRundownProtection(&Ext.LifecycleRundown));
    free(Irp);
}

/* An adapter that wakes the system from D3 by a magic packet, or, when S3 needs a deeper state than it wakes from, refuses the query */
static VOID Wakes(DEVICE_POWER_STATE DeviceWake)
{
    Reset(TRUE);
    WakeRequests = 0;
    ArmedPatterns = 0;
    Ext.PmCapabilities.Header.Revision = NDIS_PM_CAPABILITIES_REVISION_2;
    Ext.PmCapabilities.Header.Size = NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_2;
    Ext.WakeFromMagicPacket = PowerDeviceD3;
    Ext.SleepDeviceState[PowerSystemSleeping3] = PowerDeviceD3;
    Ext.BusSystemWake = PowerSystemSleeping3;
    Ext.BusDeviceWake = DeviceWake;
    Ext.WakeEnabled = TRUE;
    Ndis6StartWake(&Ext);
    HOST_CHECK_MSG(!strcmp(Steps, "aw") && WakeRequests == 1, "armed with %s", Steps);

    if (DeviceWake == PowerDeviceD3)
    {
        Follow(IRP_MN_QUERY_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "qSRDc");
        Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RpmDSc");
        HOST_CHECK(ArmedPatterns == NDIS_PM_WOL_MAGIC_PACKET_ENABLED);
    }
    else
    {
        PIRP Irp = PowerIrp(IRP_MN_QUERY_POWER, SystemPowerState, PowerSystemSleeping3);

        Requests = SystemForwards = SystemCompletions = 0;
        Steps[0] = 0;
        SystemIrp = Irp;
        Ndis6DispatchPower(&Fdo, Irp);
        HOST_CHECK_MSG(!strcmp(Steps, "c") && SystemStatus == STATUS_POWER_STATE_INVALID, "query: %s 0x%lx", Steps, (ULONG)SystemStatus);
        free(Irp);
        Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RmDSc");
        HOST_CHECK(ArmedPatterns == 0);
    }
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDm");
    HOST_CHECK(WakeRequests == 1);
}

int main(void)
{
    SYSTEM_POWER_STATE System;

    for (System = PowerSystemSleeping1; System <= PowerSystemHibernate; System++)
    {
        SleepAndWake(System, PASSIVE_LEVEL);
        SleepAndWake(System, DISPATCH_LEVEL);
    }

    Reset(TRUE);
    Follow(IRP_MN_QUERY_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_UNSUCCESSFUL, "qSRDc");

    Reset(TRUE);
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    GoesDown(IRP_MN_SET_POWER, PowerSystemSleeping3, 1, STATUS_SUCCESS);
    Reset(TRUE);
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    GoesDown(IRP_MN_SET_POWER, PowerSystemWorking, 1, STATUS_SUCCESS);
    Reset(TRUE);
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    GoesDown(IRP_MN_QUERY_POWER, PowerSystemSleeping3, 1, STATUS_INSUFFICIENT_RESOURCES);
    Reset(TRUE);
    BusStatus = STATUS_DEVICE_NOT_READY;
    GoesDown(IRP_MN_QUERY_POWER, PowerSystemSleeping3, 0, STATUS_DEVICE_NOT_READY);
    Reset(TRUE);
    GoesDown(IRP_MN_QUERY_POWER, PowerSystemWorking, 0, STATUS_SUCCESS);
    Wakes(PowerDeviceD3);
    Wakes(PowerDeviceD2);
    WorkerFinishesFirst(FALSE);
    WorkerFinishesFirst(TRUE);
    Reset(FALSE);
    GoesDown(IRP_MN_SET_POWER, PowerSystemSleeping3, 0, STATUS_SUCCESS);
    Reset(FALSE);
    GoesDown(IRP_MN_QUERY_POWER, PowerSystemSleeping3, 0, STATUS_SUCCESS);
    Reset(TRUE);
    GoesDown(IRP_MN_SET_POWER, PowerSystemShutdown, 0, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
