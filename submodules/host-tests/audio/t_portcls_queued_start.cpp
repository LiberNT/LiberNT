/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The start request of an audio adapter completes once, with and without memory for its work item
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * A dispatch routine that returns STATUS_PENDING has marked the request pending and completes it later; one that
 * returns another status has completed the request with that status. A removal waits for the remove lock.
 */

#include "drivers/audio/portcls/adapter.cpp"
#include "drivers/audio/portcls/power.cpp"
#include <hostrt.h>

static PIRP SystemIrp;
static BOOLEAN WithoutMemory, Removing;
static ULONG Allocations, Starts, Locks, Forwards;
static NTSTATUS StartStatus;
static BOOLEAN StartedUnlocked;
static struct { PIO_WORKITEM_ROUTINE_EX Routine; PVOID Context; PVOID Object; BOOLEAN Queued; ULONG Freed; } Work;

extern "C"
{
PIO_WORKITEM NTAPI IoAllocateWorkItem(PDEVICE_OBJECT DeviceObject)
{
    Allocations++;
    Work.Object = DeviceObject;
    return WithoutMemory ? NULL : reinterpret_cast<PIO_WORKITEM>(&Work);
}

VOID NTAPI IoQueueWorkItemEx(PIO_WORKITEM WorkItem, PIO_WORKITEM_ROUTINE_EX Routine, WORK_QUEUE_TYPE Queue, PVOID Context)
{
    HOST_CHECK(WorkItem == reinterpret_cast<PIO_WORKITEM>(&Work) && !Work.Queued);
    HOST_CHECK(Queue == DelayedWorkQueue);
    Work.Routine = Routine;
    Work.Context = Context;
    Work.Queued = TRUE;
}

VOID NTAPI IoFreeWorkItem(PIO_WORKITEM WorkItem)
{
    HOST_CHECK(WorkItem == reinterpret_cast<PIO_WORKITEM>(&Work) && !Work.Queued);
    Work.Freed++;
}

NTSTATUS NTAPI IoAcquireRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{
    if (Removing)
        return STATUS_DELETE_PENDING;
    Locks++;
    return STATUS_SUCCESS;
}

VOID NTAPI IoReleaseRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    if (!SystemIrp)
        HOST_CHECK_MSG(HostCompletedIrps == 1, "the remove lock is released before the request is complete");
    Locks--;
}

NTSTATUS NTAPI KsForwardAndCatchIrp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PFILE_OBJECT FileObject, KSSTACK_USE StackUse)
{
    Forwards++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PcNewResourceList(PRESOURCELIST *List, PUNKNOWN Outer, POOL_TYPE PoolType, PCM_RESOURCE_LIST Translated, PCM_RESOURCE_LIST Raw)
{
    *List = NULL;
    return STATUS_SUCCESS;
}
}

static NTSTATUS NTAPI StartAdapter(PDEVICE_OBJECT DeviceObject, PIRP Irp, PRESOURCELIST Resources)
{
    Starts++;
    if (Locks != 1)
        StartedUnlocked = TRUE;
    return StartStatus;
}

static void Start(BOOLEAN NoMemory, NTSTATUS Result)
{
    static struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } Request;
    static DEVICE_OBJECT Object;
    static PCP_EXTENSION Extension;
    static PCP_DEVICE Device;
    const NTSTATUS Expected = NoMemory ? STATUS_INSUFFICIENT_RESOURCES : Result;
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Work, sizeof(Work));
    Allocations = HostCompletedIrps = Starts = Locks = Forwards = 0;
    WithoutMemory = NoMemory;
    StartStatus = Result;
    StartedUnlocked = FALSE;
    Extension.Device = &Device;
    Object.DeviceExtension = &Extension;
    Device.DeviceObject = &Object;
    Device.StartDevice = StartAdapter;
    InitializeListHead(&Device.Subdevices);
    InitializeListHead(&Device.Connections);
    ExInitializeFastMutex(&Device.Mutex);
    Request.Irp.StackCount = 2;
    Request.Irp.CurrentLocation = 2;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack[1];
    Request.Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Request.Stack[1].MajorFunction = IRP_MJ_PNP;
    Request.Stack[1].MinorFunction = IRP_MN_START_DEVICE;

    Status = PcpDispatchPnp(&Object, &Request.Irp);
    HOST_CHECK_MSG(Allocations == 1, "%u work items allocated", (unsigned)Allocations);
    if (NoMemory)
    {
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "dispatch returned 0x%08X", (unsigned)Status);
        HOST_CHECK((Request.Stack[1].Control & SL_PENDING_RETURNED) == 0);
        HOST_CHECK(!Work.Queued && Work.Freed == 0);
        HOST_CHECK_MSG(Starts == 0 && Forwards == 0, "the device is started without a work item");
        HOST_CHECK(!Device.Started);
    }
    else
    {
        HOST_CHECK_MSG(Status == STATUS_PENDING, "dispatch returned 0x%08X", (unsigned)Status);
        HOST_CHECK((Request.Stack[1].Control & SL_PENDING_RETURNED) != 0);
        HOST_CHECK_MSG(Starts == 0 && HostCompletedIrps == 0, "the start runs in the dispatch routine");
        HOST_CHECK_MSG(Locks == 1, "a removal does not wait for the start");
        HOST_CHECK(Work.Queued);
        if (Work.Queued)
        {
            Work.Queued = FALSE;
            Work.Routine(Work.Object, Work.Context, reinterpret_cast<PIO_WORKITEM>(&Work));
        }
        HOST_CHECK(Starts == 1 && Forwards == 1 && !StartedUnlocked);
        HOST_CHECK(Work.Freed == 1);
        HOST_CHECK(Device.Started == NT_SUCCESS(Result));
    }
    HOST_CHECK_MSG(HostCompletedIrps == 1, "the request is completed %u times", (unsigned)HostCompletedIrps);
    HOST_CHECK_MSG(Request.Irp.IoStatus.Status == Expected, "completed with 0x%08X", (unsigned)Request.Irp.IoStatus.Status);
    HOST_CHECK_MSG(Locks == 0, "a removal waits forever");
}

static SYSTEM_POWER_STATE BusState;
static DEVICE_POWER_STATE Reported;
static BOOLEAN FailIssue, FailWake;
static ULONG Requests, Notifications;
static PIRP DelayedIrp;
static BOOLEAN DelaySystem;

class TestPort : public IPcpPort
{
public:
    DEVICE_POWER_STATE State = PowerDeviceD0;

    STDMETHODIMP QueryInterface(REFIID, PVOID *) { return STATUS_NOT_SUPPORTED; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP_(const PCFILTER_DESCRIPTOR *) GetFilterDescriptor() { return NULL; }
    STDMETHODIMP_(const GUID *) GetCategories(PULONG) { return NULL; }
    STDMETHODIMP_(NTSTATUS) CreateFilter(PIRP) { return STATUS_NOT_SUPPORTED; }
    STDMETHODIMP_(VOID) StopStreams() { HOST_CHECK(FALSE); }
    STDMETHODIMP_(VOID) PowerChange(POWER_STATE Power)
    {
        HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
        State = Power.DeviceState;
        Notifications++;
    }
};

extern "C" POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Type == DevicePowerState);
    Reported = State.DeviceState;
    return State;
}

static NTSTATUS NTAPI LowerPower(PDEVICE_OBJECT Object, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(!(Object->Flags & DO_POWER_PAGABLE) || HostIrql == PASSIVE_LEVEL);
    if (Stack->Parameters.Power.Type == SystemPowerState)
        BusState = Stack->Parameters.Power.State.SystemState;
    else if (Stack->Parameters.Power.State.DeviceState == PowerDeviceD0 && (BusState != PowerSystemWorking || FailWake))
        Status = STATUS_DEVICE_NOT_READY;
    Irp->IoStatus.Status = Status;
    if (DelaySystem && Stack->Parameters.Power.Type == SystemPowerState)
    {
        DelayedIrp = Irp;
        IoMarkIrpPending(Irp);
        return STATUS_PENDING;
    }
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

extern "C" NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Object, UCHAR Minor, POWER_STATE State,
                                            PREQUEST_POWER_COMPLETE Done, PVOID Context, PIRP *Out)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Requests++;
    HOST_CHECK(Minor == IRP_MN_SET_POWER && !Out);
    HOST_CHECK(BusState == PcpDevice(Object)->SystemState);
    HOST_CHECK(Locks == 1 && SystemIrp == Context);
    if (FailIssue)
    {
        free(Irp);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = Object;
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State = State;
    HostIrql = Object->Flags & DO_POWER_PAGABLE ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    PcpDispatchPowerIrp(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    HOST_CHECK(Locks == 1 && SystemIrp->CurrentLocation <= SystemIrp->StackCount);
    Done(Object, Minor, State, Context, &Irp->IoStatus);
    free(Irp);
    return STATUS_PENDING;
}

static void SetSystem(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State, BOOLEAN Recover = FALSE)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    SystemIrp = Irp;
    Requests = HostCompletedIrps = 0;
    Stack->DeviceObject = Object;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    HOST_CHECK(PcpDispatchPowerIrp(Object, Irp) == STATUS_PENDING);
    if (DelayedIrp)
    {
        HOST_CHECK(DelayedIrp == Irp && Requests == 0 && Locks == 1);
        IoCompleteRequest(DelayedIrp, IO_NO_INCREMENT);
        DelayedIrp = NULL;
    }
    BOOLEAN Retry = FailIssue && State == PowerSystemWorking;
    if (Retry)
    {
        HOST_CHECK(Work.Queued && Locks == 1 && !HostCompletedIrps);
        HOST_CHECK(PcpDevice(Object)->PowerState == PowerDeviceD3 && Reported == PowerDeviceD3);
        if (Recover)
            FailIssue = FALSE;
        if (Work.Queued)
        {
            Work.Queued = FALSE;
            Work.Routine(Work.Object, Work.Context, reinterpret_cast<PIO_WORKITEM>(&Work));
        }
    }
    HOST_CHECK(BusState == State && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Requests == (Retry && PcpDevice(Object)->Started ? 2u : 1u) && Locks == 0 && !Work.Queued);
    HOST_CHECK(HostCompletedIrps == (FailIssue ? 1u : 2u));
    SystemIrp = NULL;
    free(Irp);
}

extern "C" NTSTATUS NTAPI KsAllocateDeviceHeader(KSDEVICE_HEADER *Header, ULONG Count, PKSOBJECT_CREATE_ITEM Items)
{
    *Header = NULL;
    return STATUS_SUCCESS;
}

extern "C" VOID NTAPI KsSetDevicePnpAndBaseObject(KSDEVICE_HEADER Header, PDEVICE_OBJECT Pdo, PDEVICE_OBJECT Object)
{
}

static ULONG CheckFlags(ULONG Flags)
{
    DRIVER_OBJECT Driver = {};
    DEVICE_OBJECT Lower = {};
    Lower.Flags = Flags;
    Lower.StackSize = 1;
    HOST_CHECK(PcAddAdapterDevice(&Driver, &Lower, StartAdapter, 1, 0) == STATUS_SUCCESS);
    PDEVICE_OBJECT Object = Driver.DeviceObject;
    if (!Object)
        return 0;
    HOST_CHECK((Object->Flags & DO_POWER_PAGABLE) == Flags);
    ULONG Actual = Object->Flags & DO_POWER_PAGABLE;
    IoFreeWorkItem(PcpDevice(Object)->WakeWork);
    ExFreePoolWithTag(PcpDevice(Object), PCP_TAG);
    IoDetachDevice(&Lower);
    IoDeleteDevice(Object);
    return Actual;
}

static void PowerCycle()
{
    DRIVER_OBJECT Driver = {};
    DEVICE_OBJECT Object = {}, Lower = {};
    PCP_EXTENSION Extension = {};
    PCP_DEVICE Device = {};
    PCP_SUBDEVICE Subdevice = {};
    TestPort Port;

    WithoutMemory = FALSE;
    ULONG NonPageableFlags = CheckFlags(0);
    Driver.MajorFunction[IRP_MJ_POWER] = LowerPower;
    Lower.DriverObject = &Driver;
    Object.DeviceExtension = &Extension;
    Lower.Flags = DO_POWER_PAGABLE;
    Object.Flags = CheckFlags(Lower.Flags);
    Extension.Device = &Device;
    Device.DeviceObject = &Object;
    Device.LowerDevice = &Lower;
    Device.WakeWork = IoAllocateWorkItem(&Object);
    Device.Started = TRUE;
    Device.SystemState = BusState = PowerSystemWorking;
    Device.PowerState = Reported = PowerDeviceD0;
    ExInitializeFastMutex(&Device.Mutex);
    InitializeListHead(&Device.Subdevices);
    Subdevice.Port = &Port;
    InsertTailList(&Device.Subdevices, &Subdevice.ListEntry);
    SetSystem(&Object, PowerSystemSleeping3);
    HOST_CHECK(Port.State == PowerDeviceD3 && Reported == PowerDeviceD3);
    SetSystem(&Object, PowerSystemWorking);
    HOST_CHECK(Port.State == PowerDeviceD0 && Reported == PowerDeviceD0);
    HOST_CHECK(Notifications == 2);
    DelaySystem = TRUE;
    Device.PowerMap[PowerSystemSleeping1] = PowerDeviceD1;
    SetSystem(&Object, PowerSystemSleeping1);
    HOST_CHECK(Port.State == PowerDeviceD1);
    FailWake = TRUE;
    SetSystem(&Object, PowerSystemWorking);
    HOST_CHECK(Port.State == PowerDeviceD1);
    FailWake = FALSE;
    SetSystem(&Object, PowerSystemWorking);
    HOST_CHECK(Port.State == PowerDeviceD0);
    Lower.Flags = 0;
    Object.Flags = NonPageableFlags;
    SetSystem(&Object, PowerSystemSleeping3);
    HOST_CHECK(Port.State == PowerDeviceD3);
    SetSystem(&Object, PowerSystemWorking);
    HOST_CHECK(Port.State == PowerDeviceD0);
    SetSystem(&Object, PowerSystemSleeping3);
    FailIssue = TRUE;
    ULONG Before = Notifications;
    SetSystem(&Object, PowerSystemWorking, TRUE);
    HOST_CHECK(Port.State == PowerDeviceD0 && Device.PowerState == PowerDeviceD0 && Reported == PowerDeviceD0);
    HOST_CHECK(Notifications == Before + 1);
    if (Device.PowerState == PowerDeviceD0)
        HOST_CHECK(PcRequestNewPowerState(&Object, PowerDeviceD0) == STATUS_SUCCESS && Requests == 2);
    FailIssue = TRUE;
    SetSystem(&Object, PowerSystemSleeping3);
    HOST_CHECK(Port.State == PowerDeviceD0);
    FailIssue = FALSE;
    SetSystem(&Object, PowerSystemSleeping3);
    FailIssue = TRUE;
    SetSystem(&Object, PowerSystemWorking);
    HOST_CHECK(Port.State == PowerDeviceD3 && Device.PowerState == PowerDeviceD3 && Reported == PowerDeviceD3);
    Device.Started = FALSE;
    SetSystem(&Object, PowerSystemWorking);
    HOST_CHECK(Port.State == PowerDeviceD3 && !Work.Queued && Locks == 0);
    Removing = TRUE;
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = PowerSystemWorking;
    HOST_CHECK(PcpDispatchPowerIrp(&Object, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS && Irp->CurrentLocation == 3 && !Locks);
    IoFreeWorkItem(Device.WakeWork);
    free(Irp);
}

int main()
{
    Start(FALSE, STATUS_SUCCESS);
    Start(FALSE, STATUS_DEVICE_CONFIGURATION_ERROR);
    Start(TRUE, STATUS_SUCCESS);
    PowerCycle();
    return HOST_CHECK_DONE();
}
