/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The state of a device in each sleep, and the devices that end one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"

#define BUS_PMC_D1          0x0200
#define BUS_PMC_D2          0x0400
#define BUS_PMC_SIGNAL_D0   0x0800
#define BUS_PMC_SIGNALS     0xF800
#define BUS_DEEPEST_SXW     4

typedef struct _BUS_POWER_MAP
{
    DEVICE_POWER_STATE States[PowerSystemMaximum];
    BOOLEAN Middle[2], Signals[4];
    SYSTEM_POWER_STATE SystemWake;
    DEVICE_POWER_STATE DeviceWake;
    BUS_WAKE_EVENT Event;
} BUS_POWER_MAP;

/* The spin lock guards the requests and the list of armed devices; what the firmware was told belongs to the AML mutex */
static KSPIN_LOCK LbpWakeLock;
static LIST_ENTRY LbpArmed = {&LbpArmed, &LbpArmed}, LbpSleepers = {&LbpSleepers, &LbpSleepers};
static KMUTEX LbpWakeSetup;

static WORKER_THREAD_ROUTINE LbpWakeWorker, LbpWaitWorker;
static DRIVER_CANCEL LbpCancelWake;

VOID
LbpInitializeWake(VOID)
{
    KeInitializeSpinLock(&LbpWakeLock);
    KeInitializeMutex(&LbpWakeSetup, 0);
}

VOID
LbpCreateWake(PBUS_DEVICE Device)
{
    InitializeListHead(&Device->Wake.Irps);
    InitializeListHead(&Device->Wake.Ended);
    InitializeListHead(&Device->Wake.Link);
    InitializeListHead(&Device->Wake.Sleeper);
    ExInitializeWorkItem(&Device->Wake.Work, LbpWakeWorker, Device);
}

/* The bridge a function is behind; the host bridge is a device of the ACPI bus */
static PBUS_DEVICE
LbpAbove(PBUS_DEVICE Device)
{
    PBUS_DEVICE Above;

    ASSERT(!Device->Fdo);
    if (!Device->Pci || Device->Bridge)
        return Device->Bridge;
    Above = LbpOurDevice(Device->Parent->Physical);
    ASSERT(!Above || !Above->Fdo);
    return Above;
}

static BOOLEAN
LbpHasState(const BUS_POWER_MAP *Map, DEVICE_POWER_STATE State)
{
    ASSERT(State >= PowerDeviceD0 && State <= PowerDeviceD3);
    return State == PowerDeviceD0 || State == PowerDeviceD3 || Map->Middle[State - PowerDeviceD1];
}

/* _PRW: the event, and the deepest sleep it ends */
static BOOLEAN
LbpReadWakeEvent(AML_CONTEXT *Context, AML_NODE *Node, BUS_WAKE_EVENT *Event)
{
    static const CHAR Digits[] = "0123456789ABCDEF";
    CHAR Level[] = "_L00", Edge[] = "_E00";
    AML_VALUE Package, *Number;
    AML_NODE *Scope;

    ASSERT(LbpAmlOwned());
    RtlZeroMemory(Event, sizeof(*Event));
    if (!AmlChild(Node, "_PRW"))
        return FALSE;
    if (!LbpValue(Context, Node, "_PRW", &Package) || Package.Kind != AmlPackage || Package.Size < 2 ||
        Package.Items[1].Kind != AmlInteger || Package.Items[1].Number > PowerSystemShutdown - PowerSystemWorking)
        return FALSE;
    Number = &Package.Items[0];
    if (Number->Kind == AmlPackage && Number->Size == 2 && Number->Items[0].Kind == AmlReference)
    {
        Event->GpeDevice = Number->Items[0].Object;
        if (!Event->GpeDevice)
            return FALSE;
        ++Number->Items;
        Number = Number->Items;
    }
    if (Number->Kind != AmlInteger || Number->Number > MAXUSHORT || !LbpWakeEventExists(Event->GpeDevice, (USHORT)Number->Number))
        return FALSE;
    Event->Gpe = (USHORT)Number->Number;
    Event->State = (SYSTEM_POWER_STATE)(PowerSystemWorking + Package.Items[1].Number);
    Scope = Event->GpeDevice ? Event->GpeDevice : AmlChild(LbpFirmwareRoot(), "_GPE");
    Level[2] = Edge[2] = Digits[(Event->Gpe >> 4) & 15];
    Level[3] = Edge[3] = Digits[Event->Gpe & 15];
    Event->Method = Scope && Event->Gpe <= MAXUCHAR && (AmlChild(Scope, Level) || AmlChild(Scope, Edge));
    return TRUE;
}

/* The shallowest state all of whose power resources are still on in a sleep */
static DEVICE_POWER_STATE
LbpPoweredState(AML_CONTEXT *Context, AML_NODE *Node, ULONG Sleep)
{
    CHAR Name[] = "_PR0";
    AML_VALUE List;
    ULONG State, I;

    for (State = 0; State < PowerDeviceD3 - PowerDeviceD0; ++State)
    {
        Name[3] = (CHAR)('0' + State);
        if (!LbpValue(Context, Node, Name, &List) || List.Kind != AmlPackage)
            continue;
        for (I = 0; I < List.Size; ++I)
            if (List.Items[I].Kind != AmlReference || !List.Items[I].Object || List.Items[I].Object->Value.Kind != AmlPower ||
                (List.Items[I].Object->Address & MAXUCHAR) < Sleep)
                break;
        if (I == List.Size)
            break;
    }
    return (DEVICE_POWER_STATE)(PowerDeviceD0 + State);
}

/* _SxW; a function has to be able to signal from that state as well */
static BOOLEAN
LbpReadWakeState(AML_CONTEXT *Context, PBUS_DEVICE Device, const BUS_POWER_MAP *Map, ULONG Sleep, PDEVICE_POWER_STATE State)
{
    CHAR Name[] = "_S0W";
    ULONGLONG Value;

    ASSERT(Sleep >= 1 && Sleep <= BUS_DEEPEST_SXW);
    Name[2] = (CHAR)('0' + Sleep);
    Value = LbpInteger(Context, Device->Node, Name, MAXULONGLONG);
    if (Value > BUS_DEEPEST_SXW)
        return FALSE;
    Value = min(Value, PowerDeviceD3 - PowerDeviceD0);
    if (Device->Pci && !Map->Signals[Value])
        return FALSE;
    *State = (DEVICE_POWER_STATE)(PowerDeviceD0 + Value);
    return TRUE;
}

/* The state is named for the sleep itself, for a deeper one, or for a shallower one */
static BOOLEAN
LbpFindWakeState(AML_CONTEXT *Context, PBUS_DEVICE Device, const BUS_POWER_MAP *Map, ULONG Sleep, PDEVICE_POWER_STATE State)
{
    ULONG I;

    for (I = Sleep; Sleep && I <= BUS_DEEPEST_SXW; ++I)
        if (LbpReadWakeState(Context, Device, Map, I, State))
            return TRUE;
    for (I = min(Sleep, BUS_DEEPEST_SXW + 1); I > 1; --I)
        if (LbpReadWakeState(Context, Device, Map, I - 1, State))
            return TRUE;
    return FALSE;
}

/* A function follows the bridge above it, in the next deeper state that it has */
static VOID
LbpFunctionStates(PBUS_DEVICE Device, BUS_POWER_MAP *Map)
{
    ULONG State, I;

    ASSERT(Device->Pci);
    Map->Middle[0] = (Device->PowerAbility & BUS_PMC_D1) != 0;
    Map->Middle[1] = (Device->PowerAbility & BUS_PMC_D2) != 0;
    for (I = 0; I < RTL_NUMBER_OF(Map->Signals); ++I)
        Map->Signals[I] = (Device->PowerAbility & (BUS_PMC_SIGNAL_D0 << I)) != 0;
    if (!Device->PowerAbility)
        return;
    for (State = PowerSystemSleeping1; State <= PowerSystemSleeping3; ++State)
        while (Map->States[State] != PowerDeviceUnspecified && !LbpHasState(Map, Map->States[State]))
            ++Map->States[State];
}

static VOID
LbpFirmwareStates(AML_CONTEXT *Context, PBUS_DEVICE Device, BUS_POWER_MAP *Map)
{
    CHAR List[] = "_PR0", Method[] = "_PS0", Name[] = "_S1D";
    BOOLEAN Lists[4], Methods[4], AnyList = FALSE, AnyMethod = FALSE, Controlled, Named[PowerSystemMaximum] = {FALSE};
    AML_NODE *Node = Device->Node;
    ULONGLONG Value;
    ULONG I, State;

    ASSERT(LbpAmlOwned());
    for (I = 0; I < RTL_NUMBER_OF(Lists); ++I)
    {
        List[3] = Method[3] = (CHAR)('0' + I);
        AnyList |= Lists[I] = AmlChild(Node, List) != NULL;
        AnyMethod |= Methods[I] = AmlChild(Node, Method) != NULL;
    }
    Controlled = !Device->Pci || AnyList || AnyMethod;
    if (Controlled)
    {
        Map->Middle[0] = AnyList ? Lists[1] : Methods[1];
        Map->Middle[1] = AnyList ? Lists[2] : Methods[2];
    }
    /* A function that nobody switches and that has only D0 and D3 follows the bridge, whatever the firmware wants for it */
    Controlled |= Map->Middle[0] | Map->Middle[1];
    for (State = PowerSystemSleeping1; Controlled && State <= PowerSystemSleeping3; ++State)
    {
        if (Map->States[State] == PowerDeviceUnspecified)
            continue;
        Name[2] = (CHAR)('0' + State - PowerSystemWorking);
        Value = LbpInteger(Context, Node, Name, MAXULONGLONG);
        Named[State] = Value <= PowerDeviceD3 - PowerDeviceD0;
        if (Named[State])
            Map->States[State] = (DEVICE_POWER_STATE)(PowerDeviceD0 + Value);
        else if (AnyList)
            Map->States[State] = max(Map->States[State], LbpPoweredState(Context, Node, State - PowerSystemWorking));
    }
    if (!LbpReadWakeEvent(Context, Node, &Map->Event) || Map->States[Map->Event.State] == PowerDeviceUnspecified)
        return;
    Map->SystemWake = Map->Event.State;
    if (!LbpFindWakeState(Context, Device, Map, Map->SystemWake - PowerSystemWorking, &Map->DeviceWake))
    {
        Map->DeviceWake = Map->States[Map->SystemWake];
        Controlled &= !Named[Map->SystemWake];
    }
    if (!Controlled || !LbpHasState(Map, Map->DeviceWake))
        return;
    /* The device is put where it can still signal */
    for (State = PowerSystemSleeping1; State <= PowerSystemSleeping3 && State <= Map->SystemWake; ++State)
        if (Map->States[State] != PowerDeviceUnspecified && !Named[State])
            Map->States[State] = max(Map->States[State], Map->DeviceWake);
}

static VOID
LbpMapPower(PBUS_DEVICE Device, BUS_POWER_MAP *Map)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Step;
    ULONG Depth = 0, State, I;

    PAGED_CODE();
    RtlZeroMemory(Map, sizeof(*Map));
    Map->States[PowerSystemWorking] = PowerDeviceD0;
    LbpAcquireAml();
    for (State = PowerSystemSleeping1; State < PowerSystemMaximum; ++State)
        if (LbpSleepOffered((SYSTEM_POWER_STATE)State))
            Map->States[State] = State <= PowerSystemSleeping3 ? PowerDeviceD0 : PowerDeviceD3;
    for (Step = Device; Step; Step = LbpAbove(Step))
        ++Depth;
    /* What a device does in a sleep starts at the top of its branch */
    for (; Depth; --Depth)
    {
        for (Step = Device, I = 1; I < Depth; ++I)
            Step = LbpAbove(Step);
        Map->SystemWake = PowerSystemUnspecified;
        Map->DeviceWake = PowerDeviceUnspecified;
        RtlZeroMemory(&Map->Event, sizeof(Map->Event));
        if (Step->Pci)
            LbpFunctionStates(Step, Map);
        if (!Step->Node)
            continue;
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Step->Parent;
        LbpFirmwareStates(&Context, Step, Map);
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
    ASSERT(Map->States[PowerSystemWorking] == PowerDeviceD0);
    ASSERT((Map->SystemWake == PowerSystemUnspecified) == (Map->DeviceWake == PowerDeviceUnspecified));
}

VOID
LbpQueryPower(PBUS_DEVICE Device, PDEVICE_CAPABILITIES Caps)
{
    BUS_POWER_MAP Map;

    ASSERT(!Device->Fdo);
    LbpMapPower(Device, &Map);
    RtlCopyMemory(Caps->DeviceState, Map.States, sizeof(Caps->DeviceState));
    Caps->SystemWake = Map.SystemWake;
    Caps->DeviceWake = Map.DeviceWake;
    Caps->DeviceD1 = Map.Middle[0];
    Caps->DeviceD2 = Map.Middle[1];
    /* The firmware decides from where a device that it knows wakes the system */
    Caps->WakeFromD0 = Device->Node ? Map.DeviceWake == PowerDeviceD0 : Map.Signals[0];
    Caps->WakeFromD1 = Device->Node ? Map.DeviceWake == PowerDeviceD1 : Map.Signals[1];
    Caps->WakeFromD2 = Device->Node ? Map.DeviceWake == PowerDeviceD2 : Map.Signals[2];
    Caps->WakeFromD3 = Device->Node ? Map.DeviceWake == PowerDeviceD3 : Map.Signals[3];
}

/* _DSW hears about the sleep and the state of the device, the older _PSW only whether to wake the system */
VOID
LbpTellWake(PBUS_DEVICE Device, BOOLEAN Enable, SYSTEM_POWER_STATE Sleep, DEVICE_POWER_STATE State)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Input[3], Result;
    AML_NODE *Method;
    ULONG Count = RTL_NUMBER_OF(Input);

    ASSERT(LbpAmlOwned());
    ASSERT(Sleep >= PowerSystemWorking && Sleep <= PowerSystemShutdown);
    if (!Device->Node)
        return;
    Method = AmlChild(Device->Node, "_DSW");
    if (!Method)
    {
        Method = AmlChild(Device->Node, "_PSW");
        Count = 1;
    }
    if (!Method)
        return;
    RtlZeroMemory(Input, sizeof(Input));
    Input[0].Kind = Input[1].Kind = Input[2].Kind = AmlInteger;
    Input[0].Number = Enable;
    Input[1].Number = Sleep - PowerSystemWorking;
    Input[2].Number = State == PowerDeviceUnspecified ? 0 : State - PowerDeviceD0;
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Device->Parent;
    if (!AmlEvaluate(&Context, Method, Input, Count, &Result))
        DPRINT1("ACPI: %.4s.%.4s failed, error %u\n", Device->Node->Name, Method->Name, Context.Error);
    LbpFreeHeap(&Heap);
}

/* The firmware may have left a device armed */
VOID
LbpResetWake(PBUS_DEVICE Device)
{
    ASSERT(LbpAmlOwned());
    ASSERT(!Device->Fdo);
    if (!Device->Wake.Reset && Device->Node && AmlChild(Device->Node, "_PRW"))
        LbpTellWake(Device, FALSE, PowerSystemWorking, PowerDeviceD0);
    Device->Wake.Reset = TRUE;
}

/* The nearest device on the way up whose event stands for the signal of this one */
static PBUS_DEVICE
LbpWakeSource(PBUS_DEVICE Device, BUS_WAKE_EVENT *Event)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Source;
    BOOLEAN Found = FALSE;

    LbpAcquireAml();
    for (Source = Device; Source; Source = LbpAbove(Source))
    {
        if (!Source->Node)
            continue;
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Source->Parent;
        Found = LbpReadWakeEvent(&Context, Source->Node, Event) && LbpSleepOffered(Event->State);
        LbpFreeHeap(&Heap);
        if (Found)
            break;
    }
    LbpReleaseAml();
    return Source;
}

/* This waits for the events in progress, so no lock that a notification takes may be held */
static BOOLEAN
LbpPrepareEvent(PBUS_DEVICE Source, const BUS_WAKE_EVENT *Event)
{
    BOOLEAN Ready;

    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&LbpWakeSetup, Executive, KernelMode, FALSE, NULL);
    if (!Source->Wake.Prepared)
    {
        if (!Event->Method)
        {
            /* TODO: a table with a device that an event without a method stands for cannot be unloaded any more */
            LbpAcquireAml();
            if (Source->Node && Source->Node->Table)
                ++Source->Node->Pins;
            LbpReleaseAml();
        }
        Source->Wake.Prepared = LbpPrepareWakeEvent(Event->GpeDevice, Event->Gpe, Event->Method ? NULL : Source->Node);
    }
    Ready = Source->Wake.Prepared;
    KeReleaseMutex(&LbpWakeSetup, FALSE);
    return Ready;
}

/* Brings the function, the firmware and the event in line with whether requests wait */
static VOID
LbpArm(PBUS_DEVICE Device, BOOLEAN Signalled)
{
    BUS_WAKE *Wake = &Device->Wake;
    BOOLEAN Wanted;
    KIRQL Irql;

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Wanted = !IsListEmpty(&Wake->Irps);
    if (Wanted != Wake->Armed)
    {
        if (Wanted)
            InsertTailList(&LbpArmed, &Wake->Link);
        else
            RemoveEntryList(&Wake->Link);
    }
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    if (Wanted != Wake->Armed)
    {
        if (Wanted && Wake->Source && !Wake->Event.Method)
            LbpSwitchWakeEvent(Wake->Event.GpeDevice, Wake->Event.Gpe, TRUE);
        if (Device->Pci)
            LbpSwitchSignal(Device, Wanted, TRUE);
        LbpAcquireAml();
        Wake->Armed = Wanted;
        if (!Wake->Signals)
            LbpTellWake(Device, Wanted, PowerSystemWorking, Signalled && !Wanted ? PowerDeviceD0 : Wake->State);
        LbpReleaseAml();
        if (!Wanted && Wake->Source && !Wake->Event.Method)
            LbpSwitchWakeEvent(Wake->Event.GpeDevice, Wake->Event.Gpe, FALSE);
    }
    KeReleaseMutex(&Device->Lock, FALSE);
}

/* The requests that ended have left the list, each still holds the remove lock */
static VOID NTAPI
LbpWakeWorker(PVOID Context)
{
    PBUS_DEVICE Device = Context;
    BUS_WAKE *Wake = &Device->Wake;
    LIST_ENTRY Ended;
    BOOLEAN Signalled, Last;
    PIRP Irp;
    KIRQL Irql;

    InitializeListHead(&Ended);
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    ASSERT(Wake->Queued);
    ASSERT(!IsListEmpty(&Wake->Ended));
    while (!IsListEmpty(&Wake->Ended))
        InsertTailList(&Ended, RemoveHeadList(&Wake->Ended));
    Signalled = Wake->Signalled;
    Wake->Signalled = Wake->Queued = FALSE;
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    LbpArm(Device, Signalled);
    do
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&Ended), IRP, Tail.Overlay.ListEntry);
        Last = IsListEmpty(&Ended);
        IoReleaseRemoveLock(&Device->RemoveLock, Irp);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    } while (!Last);
}

static VOID
LbpEndWait(PBUS_DEVICE Device, PIRP Irp, NTSTATUS Status)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!Irp->CancelRoutine);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    InsertTailList(&Device->Wake.Ended, &Irp->Tail.Overlay.ListEntry);
    if (!Device->Wake.Queued)
    {
        Device->Wake.Queued = TRUE;
        ExQueueWorkItem(&Device->Wake.Work, DelayedWorkQueue);
    }
}

static VOID NTAPI
LbpCancelWake(PDEVICE_OBJECT Object, PIRP Irp)
{
    PBUS_DEVICE Device = Object->DeviceExtension;
    KIRQL Irql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    LbpEndWait(Device, Irp, STATUS_CANCELLED);
    KeReleaseSpinLock(&LbpWakeLock, Irql);
}

/* One signal ends every request; one that is being cancelled is left to its cancel routine */
static VOID
LbpEndWaits(PBUS_DEVICE Device, NTSTATUS Status, BOOLEAN Removed)
{
    BUS_WAKE *Wake = &Device->Wake;
    PLIST_ENTRY Link, Next;
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Wake->Removed |= Removed;
    for (Link = Wake->Irps.Flink; Link != &Wake->Irps; Link = Next)
    {
        PIRP Irp = CONTAINING_RECORD(Link, IRP, Tail.Overlay.ListEntry);

        Next = Link->Flink;
        if (!IoSetCancelRoutine(Irp, NULL))
            continue;
        Wake->Signalled |= NT_SUCCESS(Status);
        LbpEndWait(Device, Irp, Status);
    }
    KeReleaseSpinLock(&LbpWakeLock, Irql);
}

VOID
LbpStopWake(PBUS_DEVICE Device)
{
    LbpEndWaits(Device, STATUS_NO_SUCH_DEVICE, TRUE);
}

VOID
LbpStartWake(PBUS_DEVICE Device)
{
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Device->Wake.Removed = FALSE;
    KeReleaseSpinLock(&LbpWakeLock, Irql);
}

static NTSTATUS
LbpInsertWait(PBUS_DEVICE Device, PIRP Irp)
{
    BUS_WAKE *Wake = &Device->Wake;
    NTSTATUS Status = STATUS_PENDING;
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    if (Wake->Removed)
        Status = STATUS_NO_SUCH_DEVICE;
    else if (Wake->Signals && !IsListEmpty(&Wake->Irps))
        Status = STATUS_DEVICE_BUSY;
    else
    {
        IoMarkIrpPending(Irp);
        InsertTailList(&Wake->Irps, &Irp->Tail.Overlay.ListEntry);
        (void)IoSetCancelRoutine(Irp, LbpCancelWake);
        /* A cancel routine that already runs waits for the lock and ends the request itself */
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
            LbpEndWait(Device, Irp, STATUS_CANCELLED);
    }
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    return Status;
}

static NTSTATUS
LbpBeginWait(PBUS_DEVICE Device, PIRP Irp)
{
    SYSTEM_POWER_STATE State = IoGetCurrentIrpStackLocation(Irp)->Parameters.WaitWake.PowerState;
    BUS_WAKE *Wake = &Device->Wake;
    BUS_WAKE_EVENT Event;
    BUS_POWER_MAP Map;
    PBUS_DEVICE Source;
    BOOLEAN Signals;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!Device->Fdo);
    Signals = Device->Pci && (Device->PowerAbility & BUS_PMC_SIGNALS);
    /* TODO: a PCI Express function that no firmware event stands for needs the PME interrupt of its root port */
    Source = LbpWakeSource(Device, &Event);
    if (Signals)
    {
        if (State <= PowerSystemWorking || State > PowerSystemShutdown)
            return STATUS_INVALID_DEVICE_REQUEST;
    }
    else
    {
        if (Source != Device)
            return Device->Pci ? STATUS_INVALID_DEVICE_STATE : STATUS_NOT_IMPLEMENTED;
        LbpMapPower(Device, &Map);
        if (State > Map.SystemWake || Device->PowerState > Map.DeviceWake)
            return STATUS_INVALID_DEVICE_STATE;
    }
    if (Source && !LbpPrepareEvent(Source, &Event))
    {
        if (!Signals)
            return STATUS_ACPI_INVALID_DATA;
        Source = NULL;
    }
    Status = IoAcquireRemoveLock(&Device->RemoveLock, &Device->Wake);
    if (!NT_SUCCESS(Status))
        return Status;
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    if (!Wake->Armed)
    {
        Wake->Signals = Signals;
        Wake->Source = Source;
        Wake->Event = Event;
        Wake->State = Signals ? PowerDeviceUnspecified : Map.DeviceWake;
    }
    KeReleaseMutex(&Device->Lock, FALSE);
    Status = LbpInsertWait(Device, Irp);
    if (Status == STATUS_PENDING)
        LbpArm(Device, FALSE);
    IoReleaseRemoveLock(&Device->RemoveLock, &Device->Wake);
    return Status;
}

static VOID NTAPI
LbpWaitWorker(PVOID Context)
{
    PIRP Irp = Context;
    PBUS_DEVICE Device = IoGetCurrentIrpStackLocation(Irp)->DeviceObject->DeviceExtension;
    NTSTATUS Status = LbpBeginWait(Device, Irp);

    if (Status == STATUS_PENDING)
        return;
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* The request holds the remove lock for as long as it is pending */
NTSTATUS
LbpWaitWake(PBUS_DEVICE Device, PIRP Irp)
{
    PWORK_QUEUE_ITEM Work = (PWORK_QUEUE_ITEM)Irp->Tail.Overlay.DriverContext;

    C_ASSERT(sizeof(*Work) <= sizeof(Irp->Tail.Overlay.DriverContext));
    if (KeGetCurrentIrql() == PASSIVE_LEVEL)
        return LbpBeginWait(Device, Irp);
    IoMarkIrpPending(Irp);
    ExInitializeWorkItem(Work, LbpWaitWorker, Irp);
    ExQueueWorkItem(Work, DelayedWorkQueue);
    return STATUS_PENDING;
}

/* The armed device with the next higher address, with its remove lock held; the one before is let go */
static PBUS_DEVICE
LbpNextArmed(PBUS_DEVICE Last)
{
    PBUS_DEVICE Device, Next;
    PLIST_ENTRY Link;
    ULONG_PTR Floor = (ULONG_PTR)Last;
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    do
    {
        Next = NULL;
        for (Link = LbpArmed.Flink; Link != &LbpArmed; Link = Link->Flink)
        {
            Device = CONTAINING_RECORD(Link, BUS_DEVICE, Wake.Link);
            if ((ULONG_PTR)Device > Floor && (!Next || Device < Next))
                Next = Device;
        }
        Floor = (ULONG_PTR)Next;
    } while (Next && !NT_SUCCESS(IoAcquireRemoveLock(&Next->RemoveLock, &LbpArmed)));
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    if (Last)
        IoReleaseRemoveLock(&Last->RemoveLock, &LbpArmed);
    return Next;
}

/* Named: the firmware names this very device, which may have no power to answer with */
VOID
LbpCheckSignal(PBUS_DEVICE Device, BOOLEAN Named)
{
    BOOLEAN Waiting, Signalled = TRUE;
    KIRQL Irql;

    PAGED_CODE();
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Waiting = !IsListEmpty(&Device->Wake.Irps);
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    if (!Waiting)
        return;
    if (Device->Pci)
    {
        KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
        Signalled = LbpTakeSignal(Device, Named);
        KeReleaseMutex(&Device->Lock, FALSE);
    }
    if (Signalled)
        LbpEndWaits(Device, STATUS_SUCCESS, FALSE);
}

/* The firmware names the function that signalled, or a bridge above it */
VOID
LbpSignalWake(PBUS_DEVICE Device)
{
    PBUS_DEVICE Next, Step;

    PAGED_CODE();
    if (!NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &LbpSleepers)))
        return;
    LbpCheckSignal(Device, TRUE);
    for (Next = LbpNextArmed(NULL); Next; Next = LbpNextArmed(Next))
    {
        if (Next == Device || !Next->Wake.Signals)
            continue;
        for (Step = LbpAbove(Next); Step && Step != Device; Step = LbpAbove(Step))
            ;
        if (Step)
            LbpCheckSignal(Next, FALSE);
    }
    IoReleaseRemoveLock(&Device->RemoveLock, &LbpSleepers);
}

static SYSTEM_POWER_STATE
LbpDeepestWait(PBUS_DEVICE Device)
{
    SYSTEM_POWER_STATE State = PowerSystemUnspecified;
    PLIST_ENTRY Link;
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    for (Link = Device->Wake.Irps.Flink; Link != &Device->Wake.Irps; Link = Link->Flink)
        State = max(State, IoGetCurrentIrpStackLocation(CONTAINING_RECORD(Link, IRP, Tail.Overlay.ListEntry))->Parameters.WaitWake.PowerState);
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    return State;
}

static BOOLEAN
LbpAddSleeper(PBUS_DEVICE Device)
{
    if (!IsListEmpty(&Device->Wake.Sleeper))
        return TRUE;
    if (!NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &Device->Wake.Sleeper)))
        return FALSE;
    InsertTailList(&LbpSleepers, &Device->Wake.Sleeper);
    return TRUE;
}

/*
 * Every device has its state by now: what can end this sleep is left able to, the others are told that they must not.
 * TODO: a signal that arrives from here on is served as usual and does not call the sleep off.
 */
VOID
LbpArmSleep(SYSTEM_POWER_STATE State)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Device, Source;
    BOOLEAN Allowed;

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    ASSERT(State > PowerSystemWorking && State <= PowerSystemShutdown);
    for (Device = LbpNextArmed(NULL); Device; Device = LbpNextArmed(Device))
    {
        LbpAcquireAml();
        Source = Device->Wake.Armed ? Device->Wake.Source : NULL;
        Allowed = Source && Device->Wake.Event.State >= State && LbpDeepestWait(Device) >= State;
        if (Source && (Allowed || !Device->Wake.Signals) && LbpAddSleeper(Source) && !Source->Wake.Sleeping)
        {
            Source->Wake.Sleeping = Allowed;
            if (Allowed)
            {
                LbpOpenContext(&Context, &Heap);
                Context.EventDevice = Source->Parent;
                if (!NT_SUCCESS(LbpHoldPower(&Context, Source, &Source->Wake.Power)))
                    DPRINT1("ACPI: %.4s has no power to end the sleep with\n", Source->Node->Name);
                LbpFreeHeap(&Heap);
                Source->Wake.Mask = Device->Wake.Event;
                LbpMaskWakeEvent(Source->Wake.Mask.GpeDevice, Source->Wake.Mask.Gpe, TRUE);
            }
            LbpTellWake(Source, Allowed, State, Source->PowerState);
        }
        LbpReleaseAml();
    }
}

/* A device that still waits is told what it was told before the sleep */
VOID
LbpDisarmSleep(VOID)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Device;
    BUS_WAKE *Wake;
    BOOLEAN Waits;

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    while (!IsListEmpty(&LbpSleepers))
    {
        Device = CONTAINING_RECORD(RemoveHeadList(&LbpSleepers), BUS_DEVICE, Wake.Sleeper);
        Wake = &Device->Wake;
        InitializeListHead(&Wake->Sleeper);
        LbpAcquireAml();
        if (Wake->Sleeping)
            LbpMaskWakeEvent(Wake->Mask.GpeDevice, Wake->Mask.Gpe, FALSE);
        Wake->Sleeping = FALSE;
        Waits = Wake->Armed && !Wake->Signals;
        LbpTellWake(Device, Waits, PowerSystemWorking, Waits ? Wake->State : PowerDeviceD0);
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Device->Parent;
        LbpDropPower(&Context, &Wake->Power, TRUE);
        LbpFreeHeap(&Heap);
        LbpReleaseAml();
        IoReleaseRemoveLock(&Device->RemoveLock, &Wake->Sleeper);
    }
}
