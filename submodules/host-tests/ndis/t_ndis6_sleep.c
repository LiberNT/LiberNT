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
static ULONG ArmedPatterns, WakeRequests;
static NDIS_STATUS InitializeStatus;
static BOOLEAN StopsForSleep, OnBattery;
static BOOLEAN WorkerIsFaster;
static BOOLEAN Removing;
static NDIS_STATUS AttachStatus;
static ULONG LegacyBinds;
static IO_STACK_LOCATION Finished;
static ULONG DeviceCompletions;

VOID Ndis6DeregisterPowerSwitches(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL); }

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
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !AdapterExt->GeneralAttrsValid && AdapterExt->MiniportAdapterContext == NULL);
    Step('i');
    if (InitializeStatus != NDIS_STATUS_SUCCESS)
        return InitializeStatus;
    AdapterExt->MiniportAdapterContext = MINIPORT_CONTEXT;
    AdapterExt->GeneralAttrsValid = TRUE;
    HOST_CHECK_MSG(!AdapterExt->Initialized || !Ndis6AcquireMiniport(AdapterExt), "a request reaches the miniport before it is initialized");
    return NDIS_STATUS_SUCCESS;
}

static VOID NTAPI FakeHaltEx(NDIS_HANDLE MiniportAdapterContext, NDIS_HALT_ACTION HaltAction)
{
    HOST_CHECK(MiniportAdapterContext == MINIPORT_CONTEXT && KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK_MSG(HaltAction == NdisHaltDevicePoweredDown, "halted for reason %d", HaltAction);
    HOST_CHECK(Ext.PauseState == NDIS6_PAUSE_STATE_PAUSED && Ext.StackTransitionMutex.Header.SignalState <= 0);
    HOST_CHECK_MSG(!Ndis6AcquireMiniport(&Ext), "a request reaches the miniport while it halts");
    HOST_CHECK_MSG(!ExAcquireRundownProtection(&Ext.LegacyRequestRundown), "a legacy request reaches the miniport while it halts");
    Step('h');
}

static NDIS_STATUS NTAPI FakePauseEx(NDIS_HANDLE MiniportAdapterContext, PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    HOST_CHECK(MiniportAdapterContext == MINIPORT_CONTEXT);
    HOST_CHECK_MSG(PauseParameters->PauseReason == NDIS_PAUSE_NDIS_INTERNAL, "paused for reason 0x%lx", PauseParameters->PauseReason);
    if (StopsForSleep)
        Step('P');
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS NTAPI FakeRestartEx(NDIS_HANDLE MiniportAdapterContext, PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    (void)RestartParameters;
    HOST_CHECK(MiniportAdapterContext == MINIPORT_CONTEXT);
    if (StopsForSleep)
        Step('r');
    return NDIS_STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwPowerInformation(POWER_INFORMATION_LEVEL Level, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    HOST_CHECK(Level == SystemBatteryState && Input == NULL && InputLength == 0 && OutputLength == sizeof(SYSTEM_BATTERY_STATE));
    RtlZeroMemory(Output, OutputLength);
    ((PSYSTEM_BATTERY_STATE)Output)->AcOnLine = !OnBattery;
    return STATUS_SUCCESS;
}

/* The filters pass the notice to the miniport, which must be able to take it but does not run yet */
VOID Ndis6FilterDispatchDevicePnPEvent(PLOGICAL_ADAPTER LogicalAdapter, PNET_DEVICE_PNP_EVENT Event)
{
    HOST_CHECK(LogicalAdapter == &Adapter && KeGetCurrentIrql() == PASSIVE_LEVEL && Ext.MiniportAdapterContext == MINIPORT_CONTEXT);
    HOST_CHECK(Event->DevicePnPEvent == NdisDevicePnPEventPowerProfileChanged && Event->InformationBufferLength == sizeof(ULONG));
    HOST_CHECK(*(PULONG)Event->InformationBuffer == (ULONG)(OnBattery ? NdisPowerProfileBattery : NdisPowerProfileAcOnLine));
    HOST_CHECK(Ext.PauseState == NDIS6_PAUSE_STATE_PAUSED && Ext.DevicePowerState == PowerDeviceD0);
    Step('e');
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

static BOOLEAN BusIsLate;
static PIRP Late;

static VOID BusFinishes(PIRP Irp)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Irp);
    BOOLEAN System = Next->Parameters.Power.Type == SystemPowerState;
    KIRQL Irql = HostIrql;

    HostIrql = DISPATCH_LEVEL;
    Irp->IoStatus.Status = BusStatus;
    if ((Next->CompletionRoutine == NULL || Next->CompletionRoutine(&Fdo, Irp, Next->Context) != STATUS_MORE_PROCESSING_REQUIRED) && System)
    {
        SystemCompletions++;
        SystemStatus = Irp->IoStatus.Status;
        Step('c');
    }
    HostIrql = Irql;
}

/* What a bus that took its time does after everybody has returned */
static VOID LateBusFinishes(VOID)
{
    PIRP Irp = Late;

    Late = NULL;
    if (Irp != NULL)
        BusFinishes(Irp);
}

/* The bus finishes a request at once, at DISPATCH_LEVEL, unless it is late */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Irp);
    BOOLEAN System = Next->Parameters.Power.Type == SystemPowerState;

    HOST_CHECK(DeviceObject == &LowerDevice);
    HOST_CHECK_MSG(!(DeviceObject->Flags & DO_POWER_PAGABLE) || KeGetCurrentIrql() == PASSIVE_LEVEL, "pageable bus called at IRQL %u", KeGetCurrentIrql());
    Step(System ? 'S' : 'D');
    if (System)
        SystemForwards++;
    else
        DeviceForwards++;
    if (BusIsLate)
    {
        HOST_CHECK(Late == NULL);
        Late = Irp;
        return STATUS_PENDING;
    }
    BusFinishes(Irp);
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
/* u and b unbind the protocols, d detaches the filters, f attaches them, B binds the protocols, all while the adapter is paused */
static VOID StackStep(char Letter)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Ext.PauseState == NDIS6_PAUSE_STATE_PAUSED);
    if (!StopsForSleep || Removing)
        return;
    HOST_CHECK_MSG(Ndis6AcquireMiniport(&Ext), "%c: the miniport is gone", Letter);
    Ndis6ReleaseMiniport(&Ext);
    HOST_CHECK_MSG((Ext.ProtocolBindingsClosing != 0) == (Letter == 'u' || Letter == 'b' || Letter == 'd'), "%c: closing %ld", Letter, Ext.ProtocolBindingsClosing);
    Step(Letter);
}
VOID Ndis6UnbindAllProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { HOST_CHECK(LogicalAdapter == &Adapter); StackStep('u'); }
VOID NTAPI ndisUnbindProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { HOST_CHECK(LogicalAdapter == &Adapter); StackStep('b'); }
VOID Ndis6DetachFiltersFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { HOST_CHECK(LogicalAdapter == &Adapter); StackStep('d'); }
NDIS_STATUS Ndis6AttachFiltersToAdapter(PLOGICAL_ADAPTER LogicalAdapter) { HOST_CHECK(LogicalAdapter == &Adapter); StackStep('f'); return AttachStatus; }
VOID Ndis6BindAllProtocolsToAdapter(PLOGICAL_ADAPTER LogicalAdapter) { HOST_CHECK(LogicalAdapter == &Adapter); StackStep('B'); }
VOID NTAPI ndisQueueProtocolBinding(VOID) { HOST_CHECK(Ext.TxAccepting); LegacyBinds++; }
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

static BOOLEAN LegacyRequestPasses(PNDIS6_ADAPTER_EXT AdapterExt)
{
    if (!ExAcquireRundownProtection(&AdapterExt->LegacyRequestRundown))
        return FALSE;
    ExReleaseRundownProtection(&AdapterExt->LegacyRequestRundown);
    return AdapterExt->MiniportAdapterContext != NULL;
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
    Block.Characteristics.HaltHandlerEx = FakeHaltEx;
    Block.Characteristics.PauseHandler = FakePauseEx;
    Block.Characteristics.RestartHandler = FakeRestartEx;
    Ext.Adapter = &Adapter;
    Ext.DriverBlock = &Block;
    Ext.FunctionalDeviceObject = &Fdo;
    Ext.DevicePowerState = PowerDeviceD0;
    KeInitializeEvent(&Ext.TxDrainEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Ext.PowerWorkIdleEvent, NotificationEvent, TRUE);
    Ndis6InitializeWake(&Ext);
    ExInitializeRundownProtection(&Ext.MiniportRundown);
    ExInitializeRundownProtection(&Ext.LegacyRequestRundown);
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
    InitializeStatus = NDIS_STATUS_SUCCESS;
    StopsForSleep = FALSE;
    Removing = FALSE;
    AttachStatus = NDIS_STATUS_SUCCESS;
    LegacyBinds = 0;
    if (Started)
    {
        HOST_CHECK(Ndis6CallMiniportInitializeEx(&Adapter) == NDIS_STATUS_SUCCESS);
        Ext.Initialized = TRUE;
        HOST_CHECK(Ndis6RestartDriverStack(&Adapter) == NDIS_STATUS_SUCCESS);
        HOST_CHECK(Ndis6AcquireMiniport(&Ext));
        Ndis6ReleaseMiniport(&Ext);
        Ext.PmCapabilities.Header.Revision = NDIS_PM_CAPABILITIES_REVISION_2;
        Ext.PmCapabilities.Header.Size = NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_2;
        Steps[0] = 0;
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
    if (BusIsLate && RequestedMinor == IRP_MN_SET_POWER && RequestedState == PowerDeviceD0)
        HOST_CHECK_MSG(Late == Irp && Queued == NULL, "the miniport starts before the bus is done");
    if (Queued == NULL)
        LateBusFinishes();
    HOST_CHECK((Queued != NULL) == (RequestedMinor == IRP_MN_SET_POWER && (RequestedState == PowerDeviceD0 || Irql != PASSIVE_LEVEL)));
    if (Queued != NULL)
    {
        PWORK_QUEUE_ITEM Item = Queued;

        HOST_CHECK_MSG(Status == STATUS_PENDING, "the request waits for a worker, but the caller got 0x%lx", (ULONG)Status);
        HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED);
        Queued = NULL;
        Item->WorkerRoutine(Item->Parameter);
    }
    LateBusFinishes();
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

static VOID RunFailedDeviceRequest(KIRQL Irql, NTSTATUS Result)
{
    PIRP Irp = PowerIrp(RequestedMinor, DevicePowerState, RequestedState);
    IO_STATUS_BLOCK Iosb = { 0 };
    POWER_STATE State;

    HostIrql = Irql;
    Ndis6DispatchPower(&Fdo, Irp);
    HostIrql = PASSIVE_LEVEL;
    if (Queued != NULL)
    {
        PWORK_QUEUE_ITEM Item = Queued;

        HOST_CHECK_MSG(RequestedState != PowerDeviceD0, "the miniport is started on a bus that refused");
        Queued = NULL;
        Item->WorkerRoutine(Item->Parameter);
    }
    LateBusFinishes();
    HOST_CHECK(Queued == NULL);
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
 * q OID_PNP_QUERY_POWER, p OID_PM_PARAMETERS, m OID_PNP_SET_POWER. A miniport without NDIS_PM_CAPABILITIES gets none of them:
 * P it is paused, h halted, i initialized, r restarted. */
static VOID Follow(UCHAR Minor, SYSTEM_POWER_STATE System, DEVICE_POWER_STATE Expected, KIRQL Irql, NTSTATUS Result, const char *Order)
{
    PIRP Irp = PowerIrp(Minor, SystemPowerState, System);
    NTSTATUS Status;

    Requests = SystemForwards = SystemCompletions = 0;
    Steps[0] = 0;
    SystemIrp = Irp;
    Status = Ndis6DispatchPower(&Fdo, Irp);
    if (BusIsLate && (Minor == IRP_MN_QUERY_POWER || System == PowerSystemWorking))
        HOST_CHECK_MSG(Late == Irp && Requests == 0, "S%d: %u device requests before the bus is done", System - PowerSystemWorking, Requests);
    LateBusFinishes();
    HOST_CHECK_MSG(Requests == 1, "S%d: %lu device requests", System - PowerSystemWorking, Requests);
    if (Requests == 1)
    {
        HOST_CHECK_MSG(Status == STATUS_PENDING, "S%d: 0x%lx", System - PowerSystemWorking, (ULONG)Status);
        HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->Control & SL_PENDING_RETURNED);
        HOST_CHECK(RequestedMinor == Minor);
        HOST_CHECK_MSG(RequestedState == Expected, "S%d: asked for D%d", System - PowerSystemWorking, RequestedState - PowerDeviceD0);
        RunDeviceRequest(Irql, Result);
        if (Queued != NULL)
        {
            PWORK_QUEUE_ITEM Item = Queued;

            HOST_CHECK(SystemForwards == 0 && SystemCompletions == 0);
            HOST_CHECK(Ext.LifecycleRundown.Count != 0);
            Queued = NULL;
            Item->WorkerRoutine(Item->Parameter);
        }
        LateBusFinishes();
    }
    HOST_CHECK_MSG(!strcmp(Steps, Order), "S%d minor %u: %s, not %s", System - PowerSystemWorking, Minor, Steps, Order);
    HOST_CHECK_MSG(SystemForwards == 1 && SystemCompletions == 1, "S%d: went down %lu times, done %lu times",
                   System - PowerSystemWorking, SystemForwards, SystemCompletions);
    HOST_CHECK_MSG(SystemStatus == (Minor == IRP_MN_QUERY_POWER ? Result : STATUS_SUCCESS), "S%d: done with 0x%lx",
                   System - PowerSystemWorking, (ULONG)SystemStatus);
    HOST_CHECK(Ext.PowerWorkBusy == 0);
    if (Minor == IRP_MN_SET_POWER)
    {
        HOST_CHECK((StopsForSleep || MiniportState == Expected) && Ext.DevicePowerState == Expected);
        HOST_CHECK_MSG(ProtocolState == Expected, "S%d: the protocols know of D%d", System - PowerSystemWorking, ProtocolState - PowerDeviceD0);
    }
    else
    {
        HOST_CHECK((StopsForSleep || QueriedState == Expected) && MiniportCalls == 0 && Ext.DevicePowerState == PowerDeviceD0);
    }
    free(Irp);
}

static VOID SleepAndWake(SYSTEM_POWER_STATE System, KIRQL Irql)
{
    Reset(TRUE);
    OnBattery = !OnBattery;
    Follow(IRP_MN_QUERY_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "qSRDc");
    Follow(IRP_MN_SET_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "RpmDSc");
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, Irql, STATUS_SUCCESS, "SRcDme");
    Follow(IRP_MN_SET_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "RpmDSc");
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, Irql, STATUS_UNSUCCESSFUL, "SRcDme");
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
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDme");
    HOST_CHECK(WakeRequests == 1);
}

/* Windows 11 sends such a miniport no power request at all, but halts it and initializes it again */
static VOID StopAndStart(SYSTEM_POWER_STATE System, KIRQL Irql)
{
    ULONG Round;

    Reset(TRUE);
    RtlZeroMemory(&Ext.PmCapabilities, sizeof(Ext.PmCapabilities));
    StopsForSleep = TRUE;
    for (Round = 0; Round < 2; Round++)
    {
        Follow(IRP_MN_QUERY_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "SRDc");
        HOST_CHECK(Ndis6AcquireMiniport(&Ext));
        Ndis6ReleaseMiniport(&Ext);
        Follow(IRP_MN_SET_POWER, System, PowerDeviceD3, Irql, STATUS_SUCCESS, "RPubdhDSc");
        HOST_CHECK(Ext.Initialized && Ext.MiniportAdapterContext == NULL && !Ndis6AcquireMiniport(&Ext));
        HOST_CHECK(!LegacyRequestPasses(&Ext));
        HOST_CHECK_MSG(Ndis6RestartDriverStack(&Adapter) != NDIS_STATUS_SUCCESS && !Ext.TxAccepting, "a stopped miniport is restarted");
        Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, Irql, STATUS_SUCCESS, "SRcDiefBr");
        HOST_CHECK(Ext.MiniportAdapterContext == MINIPORT_CONTEXT && Ext.TxAccepting && !Ext.PowerPaused);
        HOST_CHECK(LegacyRequestPasses(&Ext));
        HOST_CHECK_MSG(LegacyBinds == Round + 1, "older protocols bound %lu times", LegacyBinds);
    }
    HOST_CHECK(MiniportCalls == 0);
}

/* The miniport does not come back: nothing may reach it until the adapter is removed or started anew */
static VOID StartFails(VOID)
{
    Reset(TRUE);
    RtlZeroMemory(&Ext.PmCapabilities, sizeof(Ext.PmCapabilities));
    StopsForSleep = TRUE;
    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RPubdhDSc");
    InitializeStatus = NDIS_STATUS_FAILURE;
    ProtocolState = PowerDeviceD0;
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDi");
    HOST_CHECK(!Ndis6AcquireMiniport(&Ext) && !LegacyRequestPasses(&Ext) && !Ext.TxAccepting);
    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RDSc");
    InitializeStatus = NDIS_STATUS_SUCCESS;
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDiefBr");
    HOST_CHECK(Ndis6AcquireMiniport(&Ext));
    Ndis6ReleaseMiniport(&Ext);

    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RPubdhDSc");
    AttachStatus = NDIS_STATUS_RESOURCES;
    ProtocolState = PowerDeviceD0;
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDief");
    HOST_CHECK(!Ext.TxAccepting);
    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RubdhDSc");
    AttachStatus = NDIS_STATUS_SUCCESS;
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDiefBr");
}

/* A Wi-Fi driver says what it can do in its own way: it keeps running, hears of the power states, and is never armed */
static VOID WifiSleeps(BOOLEAN Wdi)
{
    Reset(TRUE);
    RtlZeroMemory(&Ext.PmCapabilities, sizeof(Ext.PmCapabilities));
    Block.IsWdi = Wdi;
    Block.IsLwm = !Wdi;
    HOST_CHECK(!Ndis6StopsForSleep(&Ext));
    Ext.SleepDeviceState[PowerSystemSleeping3] = PowerDeviceD3;
    Ext.BusSystemWake = PowerSystemSleeping3;
    Ext.BusDeviceWake = PowerDeviceD3;
    Ext.WakeAllowed = TRUE;
    Ndis6ApplyWakePolicy(&Ext);
    HOST_CHECK(!Ext.WakePossible && !Ext.WakeEnabled);
    WakeRequests = 0;
    Ndis6StartWake(&Ext);
    HOST_CHECK_MSG(Steps[0] == 0, "armed with %s", Steps);
    Follow(IRP_MN_QUERY_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "qSRDc");
    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RmDSc");
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDme");
    HOST_CHECK(WakeRequests == 0 && Ext.TxAccepting && Ext.MiniportAdapterContext == MINIPORT_CONTEXT);
}

/* A bus whose driver has no power routine fails every request: each one still ends once, and nothing is left busy */
static VOID BusWithoutPower(SYSTEM_POWER_STATE System, KIRQL Irql, NTSTATUS Failure)
{
    static const UCHAR Minors[] = { IRP_MN_QUERY_POWER, IRP_MN_SET_POWER, IRP_MN_SET_POWER };
    ULONG Step;

    Reset(TRUE);
    BusStatus = Failure;
    for (Step = 0; Step < RTL_NUMBER_OF(Minors); Step++)
    {
        PIRP Irp = PowerIrp(Minors[Step], SystemPowerState, Step == 2 ? PowerSystemWorking : System);

        Requests = SystemForwards = SystemCompletions = 0;
        Steps[0] = 0;
        SystemIrp = Irp;
        Ndis6DispatchPower(&Fdo, Irp);
        LateBusFinishes();
        if (Requests != 0)
            RunFailedDeviceRequest(Irql, Failure);
        LateBusFinishes();
        HOST_CHECK_MSG(SystemForwards == 1 && SystemCompletions == 1, "step %u went down %u times, done %u times", Step, SystemForwards, SystemCompletions);
        HOST_CHECK_MSG(SystemStatus == Failure, "step %u done with 0x%x", Step, (ULONG)SystemStatus);
        HOST_CHECK(Ext.PowerWorkBusy == 0 && Queued == NULL && Late == NULL);
        free(Irp);
    }
    HOST_CHECK(ExAcquireRundownProtection(&Ext.LifecycleRundown));
    ExReleaseRundownProtection(&Ext.LifecycleRundown);
    BusStatus = STATUS_SUCCESS;
}

/* An adapter that is removed while it sleeps was halted already, and a new start opens it again */
static VOID RemovedAsleep(VOID)
{
    Reset(TRUE);
    RtlZeroMemory(&Ext.PmCapabilities, sizeof(Ext.PmCapabilities));
    StopsForSleep = TRUE;
    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RPubdhDSc");
    Steps[0] = 0;
    Removing = TRUE;
    Ndis6CallMiniportHaltEx(&Adapter, NdisHaltDeviceDisabled);
    HOST_CHECK_MSG(Steps[0] == 0, "halted again: %s", Steps);
    Ext.Initialized = FALSE;
    HOST_CHECK(Ndis6CallMiniportInitializeEx(&Adapter) == NDIS_STATUS_SUCCESS);
    Ext.Initialized = TRUE;
    HOST_CHECK(Ndis6AcquireMiniport(&Ext) && LegacyRequestPasses(&Ext));
    Ndis6ReleaseMiniport(&Ext);
}

static VOID RaisedSystemPower(UCHAR Minor, SYSTEM_POWER_STATE State)
{
    PIRP Irp;
    PWORK_QUEUE_ITEM Item;
    NTSTATUS Status;

    Reset(TRUE);
    SystemIrp = Irp = PowerIrp(Minor, SystemPowerState, State);
    HostIrql = DISPATCH_LEVEL;
    Status = Ndis6DispatchPower(&Fdo, Irp);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(Status == STATUS_PENDING);
    Item = Queued;
    HOST_CHECK(Item != NULL && !SystemForwards && !SystemCompletions);
    if (Item != NULL)
    {
        Queued = NULL;
        Item->WorkerRoutine(Item->Parameter);
    }
    if (Requests != 0)
        RunDeviceRequest(DISPATCH_LEVEL, STATUS_SUCCESS);
    HOST_CHECK(SystemForwards == 1 && SystemCompletions == 1);
    HOST_CHECK(Ext.LifecycleRundown.Count == 0);
    free(Irp);
}

int main(void)
{
    SYSTEM_POWER_STATE System;

    for (System = PowerSystemSleeping1; System <= PowerSystemHibernate; System++)
    {
        for (BusIsLate = FALSE; BusIsLate <= TRUE; BusIsLate++)
        {
            BusWithoutPower(System, PASSIVE_LEVEL, STATUS_INVALID_DEVICE_REQUEST);
            BusWithoutPower(System, DISPATCH_LEVEL, STATUS_NOT_SUPPORTED);
        }
        BusIsLate = TRUE;
        SleepAndWake(System, PASSIVE_LEVEL);
        SleepAndWake(System, DISPATCH_LEVEL);
        StopAndStart(System, PASSIVE_LEVEL);
        StopAndStart(System, DISPATCH_LEVEL);
        BusIsLate = FALSE;
        SleepAndWake(System, PASSIVE_LEVEL);
        SleepAndWake(System, DISPATCH_LEVEL);
        StopAndStart(System, PASSIVE_LEVEL);
        StopAndStart(System, DISPATCH_LEVEL);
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
    Reset(TRUE);
    LowerDevice.Flags = DO_POWER_PAGABLE;
    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_SUCCESS, "RpmDSc");
    Follow(IRP_MN_SET_POWER, PowerSystemWorking, PowerDeviceD0, PASSIVE_LEVEL, STATUS_SUCCESS, "SRcDme");
    WorkerIsFaster = TRUE;
    Follow(IRP_MN_SET_POWER, PowerSystemSleeping3, PowerDeviceD3, PASSIVE_LEVEL, STATUS_UNSUCCESSFUL, "RpmDSc");
    WorkerIsFaster = FALSE;
    HOST_CHECK(Ext.LifecycleRundown.Count == 0);
    LowerDevice.Flags = 0;
    RaisedSystemPower(IRP_MN_QUERY_POWER, PowerSystemSleeping3);
    RaisedSystemPower(IRP_MN_SET_POWER, PowerSystemShutdown);
    StartFails();
    RemovedAsleep();
    WifiSleeps(TRUE);
    WifiSleeps(FALSE);
    WorkerFinishesFirst(FALSE);
    WorkerFinishesFirst(TRUE);
    Wakes(PowerDeviceD3);
    Wakes(PowerDeviceD2);
    Reset(FALSE);
    GoesDown(IRP_MN_SET_POWER, PowerSystemSleeping3, 0, STATUS_SUCCESS);
    Reset(FALSE);
    GoesDown(IRP_MN_QUERY_POWER, PowerSystemSleeping3, 0, STATUS_SUCCESS);
    Reset(TRUE);
    GoesDown(IRP_MN_SET_POWER, PowerSystemShutdown, 0, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
