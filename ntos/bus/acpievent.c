/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System control interrupt, notifications, embedded controllers and buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include "event.h"
#include "ec.h"
#include <libernt/drivers/acpi/acpi.h>
#include <oprghdlr.h>

#define BUS_NO_VECTOR MAXULONG
#define BUS_SCI_ENABLED 0x0001u
#define BUS_FADT_POWER_BUTTON (1u << 4)
#define BUS_FADT_SLEEP_BUTTON (1u << 5)
#define BUS_FADT_HARDWARE_REDUCED (1u << 20)
#define BUS_EC_LIMIT 500

typedef struct _BUS_WORK
{
    LIST_ENTRY Link;
    WORK_QUEUE_ITEM Item;
    void (*Routine)(void *);
    PVOID Context;
    BOOLEAN Notification, Queued;
} BUS_WORK;

typedef struct _BUS_LINE
{
    struct _BUS_LINE *Next;
    PKINTERRUPT Interrupt;
    unsigned (*Routine)(void *);
    PVOID Context;
} BUS_LINE;

typedef struct _BUS_REGISTER
{
    PUCHAR Base;
    BOOLEAN Port;
} BUS_REGISTER;

typedef struct _BUS_CONTROLLER
{
    struct _BUS_CONTROLLER *Next;
    AML_NODE *Node, *GpeDevice;
    PVOID Registers[2];
    EC_CONTROLLER Protocol;
    KMUTEX Transfer;
    BUS_WORK *Work;
    USHORT Gpe;
    BOOLEAN Locked, Listening;
} BUS_CONTROLLER;

typedef struct _BUS_GPE
{
    PBUS_DEVICE Device;
    PGPE_SERVICE_ROUTINE Routine;
    PVOID Context;
    volatile LONG Enabled;
    USHORT Index;
} BUS_GPE;

static AML_EVENTS *LbpEvents;
static PBUS_DEVICE LbpEventBus;
static EX_RUNDOWN_REF LbpEventRundown;
static KMUTEX LbpEventMutex;
static KSPIN_LOCK LbpEventLock, LbpNotifyLock;
static KDPC LbpEventDpc;
static KEVENT LbpEventIdle, LbpLockEvent;
static LIST_ENTRY LbpWorkQueue = {&LbpWorkQueue, &LbpWorkQueue}, LbpNotifyQueue = {&LbpNotifyQueue, &LbpNotifyQueue};
static WORK_QUEUE_ITEM LbpNotifyItem, LbpFinalizeItem;
static volatile LONG LbpPendingWork;
static BOOLEAN LbpNotifyActive, LbpLockHeld;
static volatile LONG LbpLockSignal, LbpFinalizeQueued;
static uint32_t LbpLockSequence;
static BUS_LINE *LbpLines;
static BUS_CONTROLLER *LbpControllers;
static CM_PARTIAL_RESOURCE_DESCRIPTOR LbpEventInterrupt;
static BUS_WORK *LbpFixedWork[2];

static void *
LbpEventAllocate(size_t Size)
{
    return ExAllocatePoolWithTag(NonPagedPoolNx, Size, BUS_TAG);
}

static void
LbpEventFree(void *Block)
{
    ExFreePoolWithTag(Block, BUS_TAG);
}

static uintptr_t
LbpLockEvents(void)
{
    KIRQL Irql, Level = DISPATCH_LEVEL;

    if (LbpEventInterrupt.Type == CmResourceTypeInterrupt)
        Level = (KIRQL)max(Level, LbpEventInterrupt.u.Interrupt.Level);
    ASSERT(KeGetCurrentIrql() <= Level);
    KeRaiseIrql(Level, &Irql);
    KeAcquireSpinLockAtDpcLevel(&LbpEventLock);
    return Irql;
}

static void
LbpUnlockEvents(uintptr_t Irql)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(KeGetCurrentIrql() >= Irql);
    KeReleaseSpinLockFromDpcLevel(&LbpEventLock);
    KeLowerIrql((KIRQL)Irql);
}

static void
LbpEnterEvents(void)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&LbpEventMutex, Executive, KernelMode, FALSE, NULL);
}

static void
LbpLeaveEvents(void)
{
    KeReleaseMutex(&LbpEventMutex, FALSE);
}

static int
LbpMapEventRegister(unsigned Space, uint64_t Address, unsigned Length, void **Handle)
{
    BUS_REGISTER *Register;
    PHYSICAL_ADDRESS Physical;
    ULONG Type = Space == ACPI_OPREGION_REGION_SPACE_IO;

    ASSERT(Length > 0);
    if (Space != ACPI_OPREGION_REGION_SPACE_IO && Space != ACPI_OPREGION_REGION_SPACE_MEMORY)
        return 0;
    if (Type && (Address > MAXUSHORT || Length > MAXUSHORT + 1 - Address))
        return 0;
    Physical.QuadPart = (LONGLONG)Address;
    if (Type && !HalTranslateBusAddress(PCIBus, 0, Physical, &Type, &Physical))
        return 0;
    Register = LbpEventAllocate(sizeof(*Register));
    if (!Register)
        return 0;
    Register->Port = Type != 0;
    Register->Base = Type ? (PUCHAR)(ULONG_PTR)Physical.QuadPart : MmMapIoSpace(Physical, Length, MmNonCached);
    if (!Register->Port && !Register->Base)
    {
        LbpEventFree(Register);
        return 0;
    }
    *Handle = Register;
    return 1;
}

static void
LbpUnmapEventRegister(void *Handle, unsigned Length)
{
    BUS_REGISTER *Register = Handle;

    if (!Register->Port)
        MmUnmapIoSpace(Register->Base, Length);
    LbpEventFree(Register);
}

static int
LbpReadEventRegister(void *Handle, unsigned Offset, unsigned Width, uint32_t *Value)
{
    BUS_REGISTER *Register = Handle;
    uint64_t Data = 0;

    (Register->Port ? LbpAccessPort : LbpAccessRegister)(Register->Base + Offset, Width, 0, &Data);
    *Value = (uint32_t)Data;
    return 1;
}

static int
LbpWriteEventRegister(void *Handle, unsigned Offset, unsigned Width, uint32_t Value)
{
    BUS_REGISTER *Register = Handle;
    uint64_t Data = Value;

    (Register->Port ? LbpAccessPort : LbpAccessRegister)(Register->Base + Offset, Width, 1, &Data);
    return 1;
}

static VOID
LbpRunWork(BUS_WORK *Work)
{
    void (*Routine)(void *) = Work->Routine;
    PVOID Context = Work->Context;
    uintptr_t Irql;
    LONG Pending;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Work->Notification)
    {
        Irql = LbpLockEvents();
        ASSERT(Work->Queued);
        Work->Queued = FALSE;
        LbpUnlockEvents(Irql);
    }
    Routine(Context);
    ASSERT(!LbpAmlOwned());
    Pending = InterlockedDecrement(&LbpPendingWork);
    ASSERT(Pending >= 0);
    if (!Pending)
        KeSetEvent(&LbpEventIdle, IO_NO_INCREMENT, FALSE);
}

static VOID NTAPI
LbpEventWorker(PVOID Parameter)
{
    LbpRunWork(Parameter);
}

static VOID NTAPI
LbpNotifyWorker(PVOID Parameter)
{
    BUS_WORK *Work;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(Parameter);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    for (;;)
    {
        KeAcquireSpinLock(&LbpNotifyLock, &Irql);
        ASSERT(LbpNotifyActive);
        if (IsListEmpty(&LbpNotifyQueue))
        {
            LbpNotifyActive = FALSE;
            KeReleaseSpinLock(&LbpNotifyLock, Irql);
            return;
        }
        Work = CONTAINING_RECORD(RemoveHeadList(&LbpNotifyQueue), BUS_WORK, Link);
        ASSERT(Work->Notification);
        ASSERT(Work->Queued);
        Work->Queued = FALSE;
        KeReleaseSpinLock(&LbpNotifyLock, Irql);
        LbpRunWork(Work);
    }
}

static KDEFERRED_ROUTINE LbpEventDeferred;

static VOID NTAPI
LbpEventDeferred(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2)
{
    BUS_WORK *Work;
    uintptr_t Irql;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    if (InterlockedExchange(&LbpLockSignal, 0))
        KeSetEvent(&LbpLockEvent, IO_NO_INCREMENT, FALSE);
    for (;;)
    {
        Irql = LbpLockEvents();
        if (IsListEmpty(&LbpWorkQueue))
        {
            LbpUnlockEvents(Irql);
            return;
        }
        Work = CONTAINING_RECORD(RemoveHeadList(&LbpWorkQueue), BUS_WORK, Link);
        ASSERT(!Work->Notification);
        ASSERT(Work->Queued);
        LbpUnlockEvents(Irql);
        ExQueueWorkItem(&Work->Item, DelayedWorkQueue);
    }
}

static void *
LbpCreateWork(void)
{
    BUS_WORK *Work = LbpEventAllocate(sizeof(*Work));

    if (!Work)
        return NULL;
    RtlZeroMemory(Work, sizeof(*Work));
    ExInitializeWorkItem(&Work->Item, LbpEventWorker, Work);
    return Work;
}

static void
LbpDeleteWork(void *Handle)
{
    ASSERT(!((BUS_WORK *)Handle)->Queued);
    LbpEventFree(Handle);
}

static void
LbpQueueWork(void *Handle, int Notification, void (*Routine)(void *), void *Context)
{
    BUS_WORK *Work = Handle;
    KIRQL Irql;
    BOOLEAN Start;
    LONG Pending;

    if (Notification)
    {
        ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
        KeAcquireSpinLock(&LbpNotifyLock, &Irql);
    }
    else
        Irql = (KIRQL)LbpLockEvents();
    ASSERT(!Work->Queued);
    Work->Queued = TRUE;
    Work->Notification = Notification != 0;
    Work->Routine = Routine;
    Work->Context = Context;
    Pending = InterlockedIncrement(&LbpPendingWork);
    ASSERT(Pending > 0);
    if (Notification)
    {
        Start = !LbpNotifyActive;
        LbpNotifyActive = TRUE;
        InsertTailList(&LbpNotifyQueue, &Work->Link);
        KeReleaseSpinLock(&LbpNotifyLock, Irql);
        if (Start)
            ExQueueWorkItem(&LbpNotifyItem, DelayedWorkQueue);
        return;
    }
    InsertTailList(&LbpWorkQueue, &Work->Link);
    LbpUnlockEvents(Irql);
    KeInsertQueueDpc(&LbpEventDpc, NULL, NULL);
}

static BOOLEAN NTAPI
LbpPassInterrupt(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return TRUE;
}

static void
LbpDrainEvents(void)
{
    BUS_LINE *Line;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!LbpAmlOwned());
    for (Line = LbpLines; Line; Line = Line->Next)
        KeSynchronizeExecution(Line->Interrupt, LbpPassInterrupt, NULL);
    for (;;)
    {
        KeClearEvent(&LbpEventIdle);
        if (!LbpNotificationsPending())
            break;
        KeWaitForSingleObject(&LbpEventIdle, Executive, KernelMode, FALSE, NULL);
    }
    KeSetEvent(&LbpEventIdle, IO_NO_INCREMENT, FALSE);
}

static BOOLEAN NTAPI
LbpServiceInterrupt(PKINTERRUPT Interrupt, PVOID Context)
{
    BUS_LINE *Line = Context;

    UNREFERENCED_PARAMETER(Interrupt);
    ASSERT(LbpEventInterrupt.Type == CmResourceTypeInterrupt);
    ASSERT(KeGetCurrentIrql() == LbpEventInterrupt.u.Interrupt.Level);
    return (Line->Routine(Line->Context) & AML_EVENT_HANDLED) != 0;
}

static int
LbpConnectEvent(uint32_t Vector, unsigned (*Routine)(void *), void *Context, void **Handle)
{
    IO_CONNECT_INTERRUPT_PARAMETERS Parameters = {0};
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Source = &LbpEventInterrupt;
    BUS_LINE *Line;
    NTSTATUS Status;

    *Handle = NULL;
    if (Vector == BUS_NO_VECTOR)
        return 1;
    if (Source->Type != CmResourceTypeInterrupt || Vector != Source->u.Interrupt.Vector)
        return 0;
    Line = LbpEventAllocate(sizeof(*Line));
    if (!Line)
        return 0;
    Line->Routine = Routine;
    Line->Context = Context;
    Line->Interrupt = NULL;
    Parameters.Version = CONNECT_FULLY_SPECIFIED;
    Parameters.FullySpecified.PhysicalDeviceObject = LbpEventBus->Physical;
    Parameters.FullySpecified.InterruptObject = &Line->Interrupt;
    Parameters.FullySpecified.ServiceRoutine = LbpServiceInterrupt;
    Parameters.FullySpecified.ServiceContext = Line;
    Parameters.FullySpecified.SynchronizeIrql = (KIRQL)Source->u.Interrupt.Level;
    Parameters.FullySpecified.ShareVector = Source->ShareDisposition == CmResourceShareShared;
    Parameters.FullySpecified.Vector = Source->u.Interrupt.Vector;
    Parameters.FullySpecified.Irql = (KIRQL)Source->u.Interrupt.Level;
    Parameters.FullySpecified.InterruptMode = Source->Flags & CM_RESOURCE_INTERRUPT_LATCHED ? Latched : LevelSensitive;
    Parameters.FullySpecified.ProcessorEnableMask = Source->u.Interrupt.Affinity;
    Status = IoConnectInterruptEx(&Parameters);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("ACPI: system control interrupt %lu not connected: 0x%08lx\n", Vector, Status);
        LbpEventFree(Line);
        return 0;
    }
    ASSERT(Line->Interrupt != NULL);
    Line->Next = LbpLines;
    LbpLines = Line;
    *Handle = Line;
    return 1;
}

static void
LbpDisconnectEvent(void *Handle)
{
    IO_DISCONNECT_INTERRUPT_PARAMETERS Parameters = {0};
    BUS_LINE *Line = Handle, **Link;

    if (!Line)
        return;
    for (Link = &LbpLines; *Link != Line; Link = &(*Link)->Next)
        ASSERT(*Link != NULL);
    *Link = Line->Next;
    Parameters.Version = CONNECT_FULLY_SPECIFIED;
    Parameters.ConnectionContext.InterruptObject = Line->Interrupt;
    IoDisconnectInterruptEx(&Parameters);
    LbpEventFree(Line);
}

static VOID
LbpRunMethod(AML_NODE *Method)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Result;

    ASSERT(LbpAmlOwned());
    if (LbpEventBus->AmlStopping)
        return;
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = LbpEventBus;
    if (!AmlEvaluate(&Context, Method, NULL, 0, &Result))
        DPRINT1("ACPI: event method %.4s failed, error %u\n", Method->Name, Context.Error);
    LbpFreeHeap(&Heap);
}

static void
LbpEvaluateEvent(AML_NODE *const volatile *Method)
{
    AML_NODE *Node;

    LbpAcquireAml();
    Node = *Method;
    if (Node)
        LbpRunMethod(Node);
    LbpReleaseAml();
}

static int
LbpWaitGlobalLock(unsigned Timeout)
{
    LARGE_INTEGER Interval;
    ULONG Depth = LbpSuspendAml();
    NTSTATUS Status;

    if (!Depth)
        return 0;
    Interval.QuadPart = -(LONGLONG)Timeout * 10000;
    Status = KeWaitForSingleObject(&LbpLockEvent, Executive, KernelMode, FALSE, Timeout == MAXUSHORT ? NULL : &Interval);
    LbpResumeAml(Depth);
    return Status == STATUS_SUCCESS;
}

static void
LbpSignalGlobalLock(void)
{
    InterlockedExchange(&LbpLockSignal, 1);
    KeInsertQueueDpc(&LbpEventDpc, NULL, NULL);
}

static uint32_t
LbpExchangeLock(volatile uint32_t *Target, uint32_t Value, uint32_t Expected)
{
    return (uint32_t)InterlockedCompareExchange((volatile LONG *)Target, (LONG)Value, (LONG)Expected);
}

static void
LbpReportWake(void)
{
    PopReportWake(PowerSystemMaximum - 1);
}

static const AML_EVENT_HOST LbpEventHost = {
    .Allocate = LbpEventAllocate, .Free = LbpEventFree, .Lock = LbpLockEvents, .Unlock = LbpUnlockEvents,
    .Enter = LbpEnterEvents, .Leave = LbpLeaveEvents, .EnterNamespace = LbpAcquireAml, .LeaveNamespace = LbpReleaseAml,
    .Map = LbpMapEventRegister, .Unmap = LbpUnmapEventRegister, .Read = LbpReadEventRegister, .Write = LbpWriteEventRegister,
    .CreateWork = LbpCreateWork, .DeleteWork = LbpDeleteWork, .Queue = LbpQueueWork, .Drain = LbpDrainEvents, .Wake = LbpReportWake,
    .Connect = LbpConnectEvent, .Disconnect = LbpDisconnectEvent, .Evaluate = LbpEvaluateEvent,
    .WaitGlobalLock = LbpWaitGlobalLock, .SignalGlobalLock = LbpSignalGlobalLock, .Exchange = LbpExchangeLock
};

AML_WAIT_RESULT
LbpFirmwareLock(AML_CONTEXT *Context, int Acquire, unsigned Timeout)
{
    AML_EVENT_STATUS Status;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(LbpAmlOwned());
    if (!LbpEvents)
        return AmlWaitGranted;
    if (!Acquire)
    {
        if (LbpLockHeld)
        {
            LbpLockHeld = FALSE;
            Status = AmlReleaseGlobalLock(LbpEvents, LbpLockSequence);
            ASSERT(Status == AmlEventSuccess);
        }
        return AmlWaitGranted;
    }
    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return AmlWaitFailed;
    Status = AmlAcquireGlobalLock(LbpEvents, Timeout, &LbpLockSequence);
    ExReleaseRundownProtection(&LbpEventRundown);
    if (Status != AmlEventSuccess)
        return AmlWaitTimedOut;
    ASSERT(!LbpLockHeld);
    LbpLockHeld = TRUE;
    return AmlWaitGranted;
}

BOOLEAN
LbpNotificationsPending(VOID)
{
    return ReadAcquire(&LbpPendingWork) != 0;
}

static VOID NTAPI
LbpFinalizeWorker(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    InterlockedExchange(&LbpFinalizeQueued, 0);
    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return;
    AmlFinalizeEvents(LbpEvents);
    ExReleaseRundownProtection(&LbpEventRundown);
}

void
LbpTablesChanged(AML_TABLE *Table, int Loaded)
{
    ASSERT(LbpAmlOwned());
    if (!Loaded && AmlTableBound(Table))
        LbpRequestCheck(LbpFirmwareRoot()->Binding);
    if (!LbpEvents)
        return;
    if (!Loaded)
    {
        AmlForgetEvents(LbpEvents, Table);
        return;
    }
    if (AmlMatchEvents(LbpEvents) != AmlEventSuccess)
        DPRINT1("ACPI: events of a loaded table were not all registered\n");
    if (!InterlockedExchange(&LbpFinalizeQueued, 1))
        ExQueueWorkItem(&LbpFinalizeItem, DelayedWorkQueue);
}

VOID
LbpSendNotify(AML_NODE *Node, ULONGLONG Code)
{
    ASSERT(LbpAmlOwned());
    if (LbpEvents && AmlSendNotify(LbpEvents, Node, Code) != AmlEventSuccess)
        DPRINT1("ACPI: notification %I64x for %.4s lost\n", Code, Node->Name);
}

static VOID NTAPI
LbpCancelButton(PDEVICE_OBJECT Object, PIRP Irp)
{
    UNREFERENCED_PARAMETER(Object);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static PIRP
LbpNextButtonIrp(BUS_BUTTON *Button)
{
    PDRIVER_CANCEL Cancel;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (IsListEmpty(&Button->Irps))
        return NULL;
    Irp = CONTAINING_RECORD(RemoveHeadList(&Button->Irps), IRP, Tail.Overlay.ListEntry);
    Cancel = IoSetCancelRoutine(Irp, NULL);
    ASSERT(Cancel == LbpCancelButton);
    return Irp;
}

static VOID
LbpPressButton(BUS_BUTTON *Button, ULONG Events)
{
    ULONG Bits = 0;
    PIRP Irp = NULL;
    KIRQL Irql;

    ASSERT(Events != 0);
    IoAcquireCancelSpinLock(&Irql);
    if (Events & SYS_BUTTON_LID_STATE_MASK)
        Button->Events &= ~SYS_BUTTON_LID_STATE_MASK;
    Button->Events |= Events;
    Irp = LbpNextButtonIrp(Button);
    if (Irp)
    {
        Bits = Button->Events;
        Button->Events = 0;
    }
    IoReleaseCancelSpinLock(Irql);
    if (!Irp)
        return;
    *(PULONG)Irp->AssociatedIrp.SystemBuffer = Bits;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(ULONG);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

NTSTATUS
LbpButtonControl(PBUS_DEVICE Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    BUS_BUTTON *Button = &Device->Button;
    PULONG Output = Irp->AssociatedIrp.SystemBuffer;
    NTSTATUS Status = STATUS_SUCCESS;
    PDRIVER_CANCEL Cancel;
    KIRQL Irql;

    ASSERT(Button->Caps != 0);
    if (Stack->Parameters.DeviceIoControl.IoControlCode != IOCTL_GET_SYS_BUTTON_CAPS &&
        Stack->Parameters.DeviceIoControl.IoControlCode != IOCTL_GET_SYS_BUTTON_EVENT)
        return STATUS_NOT_SUPPORTED;
    /* Only the power manager hears of the buttons, a program gets nothing and does not wait */
    if (Irp->RequestorMode != KernelMode)
        return STATUS_SUCCESS;
    if (!Output || Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Output))
        return STATUS_BUFFER_TOO_SMALL;
    if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_GET_SYS_BUTTON_CAPS)
    {
        *Output = Button->Caps;
        Irp->IoStatus.Information = sizeof(*Output);
        return STATUS_SUCCESS;
    }
    IoAcquireCancelSpinLock(&Irql);
    if (Irp->Cancel)
        Status = STATUS_CANCELLED;
    else if (Button->Removed)
        Status = STATUS_NO_SUCH_DEVICE;
    else if (Button->Events)
    {
        *Output = Button->Events;
        Button->Events = 0;
        Irp->IoStatus.Information = sizeof(*Output);
    }
    else
    {
        IoMarkIrpPending(Irp);
        InsertTailList(&Button->Irps, &Irp->Tail.Overlay.ListEntry);
        Cancel = IoSetCancelRoutine(Irp, LbpCancelButton);
        ASSERT(!Cancel);
        Status = STATUS_PENDING;
    }
    IoReleaseCancelSpinLock(Irql);
    return Status;
}

VOID
LbpStopButton(PBUS_DEVICE Device, BOOLEAN Removed)
{
    BUS_BUTTON *Button = &Device->Button;
    PIRP Irp;
    KIRQL Irql;

    ASSERT(Button->Caps != 0);
    do
    {
        IoAcquireCancelSpinLock(&Irql);
        Button->Removed = Removed;
        Irp = Removed ? LbpNextButtonIrp(Button) : NULL;
        IoReleaseCancelSpinLock(Irql);
        if (Irp)
        {
            Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
        }
    } while (Irp);
}

VOID
LbpCreateButton(PBUS_DEVICE Device, ULONG Caps)
{
    ASSERT(Caps != 0);
    ASSERT(!Device->Button.Caps);
    InitializeListHead(&Device->Button.Irps);
    Device->Button.Caps = Caps;
}

static ULONG
LbpLidState(PBUS_DEVICE Device)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Value;
    ULONG State = 0;

    LbpAcquireAml();
    if (Device->Node && LbpEventBus && !LbpEventBus->AmlStopping)
    {
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = LbpEventBus;
        if (AmlEvaluate(&Context, AmlChild(Device->Node, "_LID"), NULL, 0, &Value) && Value.Kind == AmlInteger)
            State = SYS_BUTTON_LID | (Value.Number ? SYS_BUTTON_LID_OPEN : SYS_BUTTON_LID_CLOSED);
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
    return State;
}

VOID
LbpStartButton(PBUS_DEVICE Device)
{
    ULONG State;

    LbpStopButton(Device, FALSE);
    if (!(Device->Button.Caps & SYS_BUTTON_LID))
        return;
    State = LbpLidState(Device);
    if (State)
        LbpPressButton(&Device->Button, State | SYS_BUTTON_LID_INITIAL);
}

static VOID
LbpNotifyButton(PBUS_DEVICE Device, ULONG Code)
{
    ULONG State;

    if (Code == AML_NOTIFY_DEVICE_WAKE)
        LbpPressButton(&Device->Button, (Device->Button.Caps & (SYS_BUTTON_POWER | SYS_BUTTON_SLEEP)) | SYS_BUTTON_WAKE);
    else if (Code != 0x80)
        return;
    else if (Device->Button.Caps & SYS_BUTTON_LID)
    {
        State = LbpLidState(Device);
        if (State)
            LbpPressButton(&Device->Button, State | SYS_BUTTON_LID_CHANGED);
    }
    else
        LbpPressButton(&Device->Button, Device->Button.Caps);
}

static void
LbpDeliverNotify(void *Opaque, AML_NODE *Node, uint64_t Code)
{
    PBUS_DEVICE Device;
    KIRQL Irql;

    UNREFERENCED_PARAMETER(Opaque);
    LbpAcquireAml();
    Device = LbpController(Node);
    if (Device && (Device->Fdo || Device->Missing))
        Device = NULL;
    if (Device)
        ObReferenceObject(Device->Self);
    LbpReleaseAml();
    if (!Device)
        return;
    if (Device->Button.Caps)
        LbpNotifyButton(Device, (ULONG)Code);
    if (Device->Thermal.Present)
        LbpNotifyThermal(Device, (ULONG)Code);
    if (Code == AML_NOTIFY_DEVICE_WAKE)
        LbpSignalWake(Device);
    KeAcquireSpinLock(&Device->NotifyLock, &Irql);
    if (Device->NotifyCallback)
    {
        ASSERT(!Device->NotifyThread);
        Device->NotifyThread = KeGetCurrentThread();
        Device->NotifyCallback(Device->NotifyContext, (ULONG)Code);
        Device->NotifyThread = NULL;
    }
    KeReleaseSpinLock(&Device->NotifyLock, Irql);
    ObDereferenceObject(Device->Self);
}

static NTSTATUS
LbpRegisterNotify(PBUS_DEVICE Device, PDEVICE_NOTIFY_CALLBACK Callback, PVOID Context)
{
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Callback)
        return STATUS_INVALID_PARAMETER;
    KeAcquireSpinLock(&Device->NotifyLock, &Irql);
    if (Device->NotifyCallback)
        Status = STATUS_OBJECT_NAME_COLLISION;
    else
    {
        Device->NotifyContext = Context;
        Device->NotifyCallback = Callback;
    }
    KeReleaseSpinLock(&Device->NotifyLock, Irql);
    return Status;
}

static VOID
LbpUnregisterNotify(PBUS_DEVICE Device, PDEVICE_NOTIFY_CALLBACK Callback)
{
    BOOLEAN Nested = ReadPointerAcquire(&Device->NotifyThread) == KeGetCurrentThread();
    KIRQL Irql = DISPATCH_LEVEL;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Nested)
        KeAcquireSpinLock(&Device->NotifyLock, &Irql);
    if (!Callback || Device->NotifyCallback == Callback)
        Device->NotifyCallback = NULL;
    if (!Nested)
        KeReleaseSpinLock(&Device->NotifyLock, Irql);
}

static NTSTATUS
LbpEventStatus(AML_EVENT_STATUS Status)
{
    switch (Status)
    {
        case AmlEventSuccess: return STATUS_SUCCESS;
        case AmlEventNotFound: return STATUS_NOT_FOUND;
        case AmlEventExists: return STATUS_OBJECT_NAME_COLLISION;
        case AmlEventNoMemory: return STATUS_INSUFFICIENT_RESOURCES;
        case AmlEventHardware: return STATUS_IO_DEVICE_ERROR;
        case AmlEventTimeout: return STATUS_IO_TIMEOUT;
        default: return STATUS_INVALID_PARAMETER;
    }
}

static unsigned
LbpServiceGpe(void *Opaque, AML_NODE *Block, uint16_t Index)
{
    BUS_GPE *Gpe = Opaque;

    UNREFERENCED_PARAMETER(Block);
    ASSERT(Index == Gpe->Index);
    return AML_EVENT_REENABLE | (Gpe->Routine(Gpe, Gpe->Context) ? AML_EVENT_HANDLED : 0);
}

static NTSTATUS
LbpChangeGpe(BUS_GPE *Gpe, BOOLEAN Enable)
{
    AML_EVENT_STATUS Status;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (InterlockedCompareExchange(&Gpe->Enabled, Enable, !Enable) == Enable)
        return STATUS_SUCCESS;
    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return STATUS_DELETE_PENDING;
    Status = (Enable ? AmlEnableEvent : AmlDisableEvent)(LbpEvents, NULL, Gpe->Index);
    ExReleaseRundownProtection(&LbpEventRundown);
    if (Status != AmlEventSuccess)
        InterlockedExchange(&Gpe->Enabled, !Enable);
    return LbpEventStatus(Status);
}

static NTSTATUS
LbpConnectGpe(PBUS_DEVICE Device, ULONG Number, KINTERRUPT_MODE Mode, PGPE_SERVICE_ROUTINE Routine, PVOID Context, PVOID *Handle)
{
    AML_EVENT_STATUS Status;
    NTSTATUS Result;
    BUS_GPE *Gpe;

    if (!Routine || !Handle || Number > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;
    *Handle = NULL;
    /* TODO: connecting and disconnecting a GPE at DISPATCH_LEVEL is refused */
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return STATUS_DELETE_PENDING;
    Gpe = LbpEventAllocate(sizeof(*Gpe));
    Result = STATUS_INSUFFICIENT_RESOURCES;
    if (Gpe)
    {
        Gpe->Device = Device;
        Gpe->Routine = Routine;
        Gpe->Context = Context;
        Gpe->Index = (USHORT)Number;
        Gpe->Enabled = 0;
        Status = AmlInstallEvent(LbpEvents, NULL, Gpe->Index, Mode == Latched ? AmlEventEdge : AmlEventLevel, 0, LbpServiceGpe, Gpe);
        Result = LbpEventStatus(Status);
        if (Status == AmlEventSuccess)
        {
            *Handle = Gpe;
            Result = LbpChangeGpe(Gpe, TRUE);
            if (!NT_SUCCESS(Result))
            {
                *Handle = NULL;
                Status = AmlRemoveEvent(LbpEvents, NULL, Gpe->Index, LbpServiceGpe);
                ASSERT(Status == AmlEventSuccess);
            }
        }
        if (!NT_SUCCESS(Result))
            LbpEventFree(Gpe);
    }
    ExReleaseRundownProtection(&LbpEventRundown);
    return Result;
}

static NTSTATUS
LbpDisconnectGpe(BUS_GPE *Gpe)
{
    AML_EVENT_STATUS Status;

    if (!Gpe)
        return STATUS_INVALID_PARAMETER;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    (void)LbpChangeGpe(Gpe, FALSE);
    if (ExAcquireRundownProtection(&LbpEventRundown))
    {
        Status = AmlRemoveEvent(LbpEvents, NULL, Gpe->Index, LbpServiceGpe);
        ExReleaseRundownProtection(&LbpEventRundown);
        if (Status != AmlEventSuccess)
            return LbpEventStatus(Status);
    }
    LbpEventFree(Gpe);
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpClearGpe(BUS_GPE *Gpe)
{
    AML_EVENT_STATUS Status;

    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return STATUS_DELETE_PENDING;
    Status = AmlClearEvent(LbpEvents, NULL, Gpe->Index);
    ExReleaseRundownProtection(&LbpEventRundown);
    return LbpEventStatus(Status);
}

#define LbpInterfaceDevice(Context) ((PBUS_DEVICE)((PDEVICE_OBJECT)(Context))->DeviceExtension)

static VOID NTAPI
LbpReferenceObject(PVOID Context)
{
    ObReferenceObject(Context);
}

static VOID NTAPI
LbpDereferenceObject(PVOID Context)
{
    ObDereferenceObject(Context);
}

static NTSTATUS NTAPI
LbpGpeConnect(PDEVICE_OBJECT Object, ULONG Number, KINTERRUPT_MODE Mode, BOOLEAN Shareable, PGPE_SERVICE_ROUTINE Routine, PVOID Context, PVOID Handle)
{
    UNREFERENCED_PARAMETER(Shareable);
    return LbpConnectGpe(LbpInterfaceDevice(Object), Number, Mode, Routine, Context, Handle);
}

static NTSTATUS NTAPI
LbpGpeConnect2(PVOID Object, ULONG Number, KINTERRUPT_MODE Mode, BOOLEAN Shareable, PGPE_SERVICE_ROUTINE Routine, PVOID Context, PVOID *Handle)
{
    UNREFERENCED_PARAMETER(Shareable);
    return LbpConnectGpe(LbpInterfaceDevice(Object), Number, Mode, Routine, Context, Handle);
}

static NTSTATUS NTAPI
LbpGpeDisconnect(PVOID Handle)
{
    return LbpDisconnectGpe(Handle);
}

static NTSTATUS NTAPI
LbpGpeDisconnect2(PVOID Object, PVOID Handle)
{
    UNREFERENCED_PARAMETER(Object);
    return LbpDisconnectGpe(Handle);
}

static NTSTATUS NTAPI
LbpGpeEnable(PDEVICE_OBJECT Object, PVOID Handle)
{
    UNREFERENCED_PARAMETER(Object);
    return Handle ? LbpChangeGpe(Handle, TRUE) : STATUS_INVALID_PARAMETER;
}

static NTSTATUS NTAPI
LbpGpeDisable(PDEVICE_OBJECT Object, PVOID Handle)
{
    UNREFERENCED_PARAMETER(Object);
    return Handle ? LbpChangeGpe(Handle, FALSE) : STATUS_INVALID_PARAMETER;
}

static NTSTATUS NTAPI
LbpGpeClear(PDEVICE_OBJECT Object, PVOID Handle)
{
    UNREFERENCED_PARAMETER(Object);
    return Handle ? LbpClearGpe(Handle) : STATUS_INVALID_PARAMETER;
}

static NTSTATUS NTAPI
LbpGpeEnable2(PVOID Object, PVOID Handle)
{
    return LbpGpeEnable(Object, Handle);
}

static NTSTATUS NTAPI
LbpGpeDisable2(PVOID Object, PVOID Handle)
{
    return LbpGpeDisable(Object, Handle);
}

static NTSTATUS NTAPI
LbpGpeClear2(PVOID Object, PVOID Handle)
{
    return LbpGpeClear(Object, Handle);
}

static NTSTATUS NTAPI
LbpNotifyRegister(PDEVICE_OBJECT Object, PDEVICE_NOTIFY_CALLBACK Callback, PVOID Context)
{
    return LbpRegisterNotify(LbpInterfaceDevice(Object), Callback, Context);
}

static VOID NTAPI
LbpNotifyUnregister(PDEVICE_OBJECT Object, PDEVICE_NOTIFY_CALLBACK Callback)
{
    LbpUnregisterNotify(LbpInterfaceDevice(Object), Callback);
}

static NTSTATUS NTAPI
LbpNotifyRegister2(PVOID Object, PDEVICE_NOTIFY_CALLBACK2 Callback, PVOID Context)
{
    return LbpRegisterNotify(LbpInterfaceDevice(Object), Callback, Context);
}

static VOID NTAPI
LbpNotifyUnregister2(PVOID Object)
{
    LbpUnregisterNotify(LbpInterfaceDevice(Object), NULL);
}

NTSTATUS
LbpQueryAcpiInterface(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack)
{
    PACPI_INTERFACE_STANDARD First = (PVOID)Stack->Parameters.QueryInterface.Interface;
    PACPI_INTERFACE_STANDARD2 Second = (PVOID)Stack->Parameters.QueryInterface.Interface;

    ASSERT(!Device->Fdo);
    C_ASSERT(sizeof(ACPI_INTERFACE_STANDARD) == sizeof(ACPI_INTERFACE_STANDARD2));
    if (!First || Stack->Parameters.QueryInterface.Size < sizeof(*First))
        return STATUS_INVALID_PARAMETER;
    First->Size = sizeof(*First);
    First->Context = Device->Self;
    First->InterfaceReference = LbpReferenceObject;
    First->InterfaceDereference = LbpDereferenceObject;
    if (IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_ACPI_INTERFACE_STANDARD))
    {
        First->Version = 1;
        First->GpeConnectVector = LbpGpeConnect;
        First->GpeDisconnectVector = LbpGpeDisconnect;
        First->GpeEnableEvent = LbpGpeEnable;
        First->GpeDisableEvent = LbpGpeDisable;
        First->GpeClearStatus = LbpGpeClear;
        First->RegisterForDeviceNotifications = LbpNotifyRegister;
        First->UnregisterForDeviceNotifications = LbpNotifyUnregister;
    }
    else
    {
        Second->Version = 2;
        Second->GpeConnectVector = LbpGpeConnect2;
        Second->GpeDisconnectVector = LbpGpeDisconnect2;
        Second->GpeEnableEvent = LbpGpeEnable2;
        Second->GpeDisableEvent = LbpGpeDisable2;
        Second->GpeClearStatus = LbpGpeClear2;
        Second->RegisterForDeviceNotifications = LbpNotifyRegister2;
        Second->UnregisterForDeviceNotifications = LbpNotifyUnregister2;
    }
    ObReferenceObject(Device->Self);
    return STATUS_SUCCESS;
}

static int
LbpReadController(void *Context, int Command, uint8_t *Value)
{
    BUS_CONTROLLER *Controller = Context;
    uint32_t Data;

    if (!LbpReadEventRegister(Controller->Registers[Command != 0], 0, 1, &Data))
        return 0;
    *Value = (uint8_t)Data;
    return 1;
}

static int
LbpWriteController(void *Context, int Command, uint8_t Value)
{
    BUS_CONTROLLER *Controller = Context;
    return LbpWriteEventRegister(Controller->Registers[Command != 0], 0, 1, Value);
}

static int
LbpPauseController(void *Context, unsigned Attempt)
{
    BUS_CONTROLLER *Controller = Context;
    LARGE_INTEGER Interval = {.QuadPart = -10000};

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!LbpAmlOwned());
    ASSERT(Controller->Transfer.OwnerThread == KeGetCurrentThread());
    if (Attempt < 100)
        KeStallExecutionProcessor(10);
    else if (Attempt < 100 + BUS_EC_LIMIT)
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    else
        return 0;
    return 1;
}

static const EC_HOST LbpControllerHost = {LbpReadController, LbpWriteController, LbpPauseController};

static ULONG
LbpLockController(BUS_CONTROLLER *Controller, BOOLEAN Query, uint32_t *Sequence)
{
    ULONG Depth;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(LbpAmlOwned());
    ASSERT(Query || !Controller->Locked || LbpLockHeld);
    if (LbpEventBus->AmlStopping || !ExAcquireRundownProtection(&LbpEventRundown))
        return 0;
    if (Query && Controller->Locked && AmlAcquireGlobalLock(LbpEvents, BUS_EC_LIMIT, Sequence) != AmlEventSuccess)
    {
        ExReleaseRundownProtection(&LbpEventRundown);
        return 0;
    }
    Depth = LbpSuspendAml();
    if (!Depth)
    {
        if (Query && Controller->Locked)
            (void)AmlReleaseGlobalLock(LbpEvents, *Sequence);
        ExReleaseRundownProtection(&LbpEventRundown);
        return 0;
    }
    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&Controller->Transfer, Executive, KernelMode, FALSE, NULL);
    ASSERT(Controller->Transfer.OwnerThread == KeGetCurrentThread());
    ASSERT(KeReadStateMutant(&Controller->Transfer) == 0);
    return Depth;
}

static VOID
LbpUnlockController(BUS_CONTROLLER *Controller, ULONG Depth, BOOLEAN Query, uint32_t Sequence)
{
    AML_EVENT_STATUS Status;

    ASSERT(!LbpAmlOwned());
    ASSERT(Controller->Transfer.OwnerThread == KeGetCurrentThread());
    KeReleaseMutex(&Controller->Transfer, FALSE);
    LbpResumeAml(Depth);
    if (Query && Controller->Locked)
    {
        Status = AmlReleaseGlobalLock(LbpEvents, Sequence);
        ASSERT(Status == AmlEventSuccess);
    }
    ExReleaseRundownProtection(&LbpEventRundown);
}

static BUS_CONTROLLER *
LbpFindController(const AML_NODE *Region)
{
    BUS_CONTROLLER *Controller;
    const AML_NODE *Scope;

    for (Scope = Region->Parent; Scope; Scope = Scope->Parent)
        for (Controller = LbpControllers; Controller; Controller = Controller->Next)
            if (Controller->Node == Scope)
                return Controller;
    return LbpControllers;
}

BOOLEAN
LbpControllerAvailable(const AML_NODE *Region)
{
    ASSERT(LbpAmlOwned());
    return LbpFindController(Region) != NULL;
}

unsigned
LbpRegionLock(const AML_NODE *Region)
{
    BUS_CONTROLLER *Controller;

    ASSERT(LbpAmlOwned());
    if (Region->Space != ACPI_OPREGION_REGION_SPACE_EC)
        return 0;
    Controller = LbpFindController(Region);
    return Controller && Controller->Locked ? BUS_EC_LIMIT : 0;
}

int
LbpAccessController(AML_NODE *Region, uint64_t Address, unsigned Width, int Write, uint64_t *Value)
{
    BUS_CONTROLLER *Controller = LbpFindController(Region);
    ULONG Depth;
    uint64_t Data = Write ? *Value : 0;
    int Success;

    C_ASSERT(sizeof(Data) <= EC_BURST_BYTES);
    if (!Controller || Address > MAXUCHAR)
        return 0;
    Depth = LbpLockController(Controller, FALSE, NULL);
    if (!Depth)
        return 0;
    Success = EcTransfer(&Controller->Protocol, (uint8_t)Address, Width, Write, (uint8_t *)&Data);
    LbpUnlockController(Controller, Depth, FALSE, 0);
    if (LbpEventBus->AmlStopping)
        return 0;
    if (Success && !Write)
        *Value = Data;
    return Success;
}

static void
LbpQueryController(void *Opaque)
{
    static const char Hex[] = "0123456789ABCDEF";
    BUS_CONTROLLER *Controller = Opaque;
    AML_NODE *Method;
    uint32_t Sequence = 0;
    ULONG Depth;
    uint8_t Query;

    do
    {
        Query = 0;
        LbpAcquireAml();
        Depth = LbpLockController(Controller, TRUE, &Sequence);
        if (Depth)
        {
            if (!EcQuery(&Controller->Protocol, &Query))
                Query = 0;
            LbpUnlockController(Controller, Depth, TRUE, Sequence);
            if (LbpEventBus->AmlStopping)
                Query = 0;
        }
        if (Query)
        {
            char Name[4] = {'_', 'Q', Hex[Query >> 4], Hex[Query & 15]};
            Method = AmlChild(Controller->Node, Name);
            if (Method && Method->Value.Kind == AmlMethod)
                LbpRunMethod(Method);
        }
        LbpReleaseAml();
    } while (Query);
    (void)AmlFinishEvent(LbpEvents, Controller->GpeDevice, Controller->Gpe);
}

static unsigned
LbpServiceController(void *Opaque, AML_NODE *Block, uint16_t Index)
{
    BUS_CONTROLLER *Controller = Opaque;

    UNREFERENCED_PARAMETER(Block);
    ASSERT(Index == Controller->Gpe);
    LbpQueueWork(Controller->Work, 0, LbpQueryController, Controller);
    return AML_EVENT_HANDLED;
}

static VOID
LbpFreeController(BUS_CONTROLLER *Controller)
{
    if (Controller->Registers[0])
        LbpUnmapEventRegister(Controller->Registers[0], 1);
    if (Controller->Registers[1])
        LbpUnmapEventRegister(Controller->Registers[1], 1);
    if (Controller->Work)
        LbpDeleteWork(Controller->Work);
    LbpEventFree(Controller);
}

VOID
LbpAddController(AML_NODE *Node, const BUS_CONTROLLER_INFO *Info)
{
    BUS_CONTROLLER *Controller, **Link;

    ASSERT(LbpAmlOwned());
    if (!LbpEvents)
        return;
    for (Link = &LbpControllers; *Link; Link = &(*Link)->Next)
        if ((*Link)->Node == Node)
            return;
    Controller = LbpEventAllocate(sizeof(*Controller));
    if (!Controller)
        return;
    RtlZeroMemory(Controller, sizeof(*Controller));
    Controller->Node = Node;
    Controller->GpeDevice = Info->GpeDevice;
    Controller->Gpe = Info->Gpe;
    Controller->Locked = Info->Locked;
    KeInitializeMutex(&Controller->Transfer, 0);
    Controller->Protocol.Host = &LbpControllerHost;
    Controller->Protocol.Context = Controller;
    Controller->Work = LbpCreateWork();
    if (!Controller->Work ||
        !LbpMapEventRegister(Info->Space[0], Info->Address[0], 1, &Controller->Registers[0]) ||
        !LbpMapEventRegister(Info->Space[1], Info->Address[1], 1, &Controller->Registers[1]))
    {
        DPRINT1("ACPI: embedded controller %.4s has no usable registers\n", Node->Name);
        LbpFreeController(Controller);
        return;
    }
    if (Node->Table)
        ++Node->Pins;
    *Link = Controller;
    if (!LbpRegionRegistration(LbpEventBus, Node, ACPI_OPREGION_REGION_SPACE_EC, TRUE))
        DPRINT1("ACPI: _REG of embedded controller %.4s failed\n", Node->Name);
}

VOID
LbpEnableEvents(VOID)
{
    BUS_CONTROLLER *Controller;
    AML_EVENT_STATUS Status;

    ASSERT(!LbpAmlOwned());
    if (!LbpEvents)
        return;
    for (Controller = LbpControllers; Controller; Controller = Controller->Next)
    {
        Status = AmlInstallEvent(LbpEvents, Controller->GpeDevice, Controller->Gpe, AmlEventEdge, 0, LbpServiceController, Controller);
        if (Status == AmlEventSuccess)
        {
            Controller->Listening = TRUE;
            Status = AmlEnableEvent(LbpEvents, Controller->GpeDevice, Controller->Gpe);
        }
        if (Status != AmlEventSuccess)
            DPRINT1("ACPI: embedded controller %.4s event %u unavailable, error %u\n", Controller->Node->Name, Controller->Gpe, Status);
    }
    AmlFinalizeEvents(LbpEvents);
}

static void
LbpFixedPressed(void *Opaque)
{
    ULONG Caps = (ULONG)(ULONG_PTR)Opaque;
    PBUS_DEVICE Device;

    LbpAcquireAml();
    Device = LbpEventBus->FixedButton;
    if (Device)
        ObReferenceObject(Device->Self);
    LbpReleaseAml();
    if (Device)
    {
        LbpPressButton(&Device->Button, Caps);
        ObDereferenceObject(Device->Self);
    }
    (void)AmlEnableFixedEvent(LbpEvents, Caps == SYS_BUTTON_POWER ? AmlFixedPowerButton : AmlFixedSleepButton, 1);
}

static unsigned
LbpServiceFixed(void *Opaque)
{
    ULONG Caps = (ULONG)(ULONG_PTR)Opaque;

    (void)AmlEnableFixedEvent(LbpEvents, Caps == SYS_BUTTON_POWER ? AmlFixedPowerButton : AmlFixedSleepButton, 0);
    LbpQueueWork(LbpFixedWork[Caps == SYS_BUTTON_SLEEP], 0, LbpFixedPressed, Opaque);
    return AML_EVENT_HANDLED;
}

static PFADT
LbpFixedTable(VOID)
{
    return HalGetCachedAcpiTable ? HalGetCachedAcpiTable(FADT_SIGNATURE, NULL, NULL) : NULL;
}

#define LbpFadtHas(Fadt, Field) \
    ((Fadt)->Header.Length >= FIELD_OFFSET(FADT, Field) + sizeof((Fadt)->Field))

static BOOLEAN
LbpFixedHardware(PFADT Fadt)
{
    return Fadt && LbpFadtHas(Fadt, flags) && LbpEventInterrupt.Type == CmResourceTypeInterrupt &&
           !(Fadt->Header.Revision >= 5 && (Fadt->flags & BUS_FADT_HARDWARE_REDUCED));
}

NTSTATUS
LbpCreateFixedButton(PBUS_DEVICE Bus)
{
    PFADT Fadt = LbpFixedTable();
    PBUS_NAMES Names;
    PBUS_DEVICE Device;
    ULONG Caps = 0;
    NTSTATUS Status;

    ASSERT(!Bus->FixedButton);
    if (!LbpEvents || !LbpFixedHardware(Fadt))
        return STATUS_SUCCESS;
    LbpFixedWork[0] = LbpCreateWork();
    LbpFixedWork[1] = LbpCreateWork();
    if (!LbpFixedWork[0] || !LbpFixedWork[1])
        return STATUS_INSUFFICIENT_RESOURCES;
    if (!(Fadt->flags & BUS_FADT_POWER_BUTTON) &&
        AmlInstallFixedEvent(LbpEvents, AmlFixedPowerButton, LbpServiceFixed, (PVOID)(ULONG_PTR)SYS_BUTTON_POWER) == AmlEventSuccess)
        Caps |= SYS_BUTTON_POWER;
    if (!(Fadt->flags & BUS_FADT_SLEEP_BUTTON) &&
        AmlInstallFixedEvent(LbpEvents, AmlFixedSleepButton, LbpServiceFixed, (PVOID)(ULONG_PTR)SYS_BUTTON_SLEEP) == AmlEventSuccess)
        Caps |= SYS_BUTTON_SLEEP;
    if (!Caps)
        return STATUS_SUCCESS;
    Status = LbpFixedNames(L"FixedButton", &Names);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = LbpCreateChild(Bus, &Device);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Names, BUS_TAG);
        return Status;
    }
    LbpAssignNames(Device, Names);
    LbpCreateButton(Device, Caps);
    LbpAcquireAml();
    Bus->FixedButton = Device;
    LbpReleaseAml();
    return STATUS_SUCCESS;
}

static VOID
LbpFadtRegister(AML_EVENT_REGISTER *Register, ULONG Port, const GEN_ADDR *Extended, ULONG Length)
{
    if (Extended && Extended->Address.QuadPart)
    {
        Register->Space = Extended->AddressSpaceID;
        Register->Address = (ULONGLONG)Extended->Address.QuadPart;
        Register->Length = Length ? Length : Extended->BitWidth / 8;
    }
    else if (Port)
    {
        Register->Space = ACPI_OPREGION_REGION_SPACE_IO;
        Register->Address = Port;
        Register->Length = Length;
    }
}

static VOID
LbpEnableAcpiMode(PFADT Fadt, const AML_EVENT_REGISTER *Control)
{
    LARGE_INTEGER Interval = {.QuadPart = -10000};
    PVOID Status, Command;
    uint32_t Value = 0;
    ULONG Attempt;

    if (!Control->Address || !Fadt->smi_cmd_io_port || !Fadt->acpi_on_value ||
        !LbpMapEventRegister(Control->Space, Control->Address, 2, &Status))
        return;
    LbpReadEventRegister(Status, 0, 2, &Value);
    if (!(Value & BUS_SCI_ENABLED) &&
        LbpMapEventRegister(ACPI_OPREGION_REGION_SPACE_IO, Fadt->smi_cmd_io_port, 1, &Command))
    {
        LbpWriteEventRegister(Command, 0, 1, Fadt->acpi_on_value);
        for (Attempt = 0; Attempt < 3000; ++Attempt)
        {
            LbpReadEventRegister(Status, 0, 2, &Value);
            if (Value & BUS_SCI_ENABLED)
                break;
            KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        }
        LbpUnmapEventRegister(Command, 1);
        if (!(Value & BUS_SCI_ENABLED))
            DPRINT1("ACPI: the firmware did not enter ACPI mode\n");
    }
    LbpUnmapEventRegister(Status, 2);
}

static PFACS LbpFacs;

PVOID
LbpFirmwareControl(VOID)
{
    return LbpFacs;
}

VOID
LbpMapFirmwareControl(VOID)
{
    PFADT Fadt = LbpFixedTable();
    PHYSICAL_ADDRESS Address = {0};

    if (LbpFacs || !Fadt || !LbpFadtHas(Fadt, dsdt))
        return;
    if (LbpFadtHas(Fadt, x_firmware_ctrl))
        Address = Fadt->x_firmware_ctrl;
    if (!Address.QuadPart)
        Address.QuadPart = Fadt->facs;
    if (!Address.QuadPart)
        return;
    LbpFacs = MmMapIoSpace(Address, sizeof(*LbpFacs), MmCached);
    if (LbpFacs && (LbpFacs->Signature != FACS_SIGNATURE || LbpFacs->Length < sizeof(*LbpFacs) || (Address.LowPart & 3)))
    {
        MmUnmapIoSpace(LbpFacs, sizeof(*LbpFacs));
        LbpFacs = NULL;
    }
}

VOID
LbpInitializeEvents(VOID)
{
    KeInitializeMutex(&LbpEventMutex, 0);
    KeInitializeSpinLock(&LbpEventLock);
    KeInitializeSpinLock(&LbpNotifyLock);
    KeInitializeDpc(&LbpEventDpc, LbpEventDeferred, NULL);
    KeInitializeEvent(&LbpEventIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&LbpLockEvent, SynchronizationEvent, FALSE);
    ExInitializeWorkItem(&LbpNotifyItem, LbpNotifyWorker, NULL);
    ExInitializeWorkItem(&LbpFinalizeItem, LbpFinalizeWorker, NULL);
    ExInitializeRundownProtection(&LbpEventRundown);
    ExWaitForRundownProtectionRelease(&LbpEventRundown);
    ExRundownCompleted(&LbpEventRundown);
}

NTSTATUS
LbpStartEvents(PBUS_DEVICE Bus, AML_NODE *Root, PCM_RESOURCE_LIST Resources)
{
    AML_EVENT_HARDWARE Hardware = {0};
    AML_EVENT_STATUS Status;
    AML_EVENTS *Events;
    PFADT Fadt = LbpFixedTable();
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG I;

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    ASSERT(!LbpEvents);
    ASSERT(Root != NULL);
    LbpEventBus = Bus;
    RtlZeroMemory(&LbpEventInterrupt, sizeof(LbpEventInterrupt));
    LbpEventInterrupt.Type = CmResourceTypeNull;
    List = Resources && Resources->Count ? &Resources->List[0].PartialResourceList : NULL;
    for (I = 0; List && I < List->Count; ++I)
        if (List->PartialDescriptors[I].Type == CmResourceTypeInterrupt)
        {
            if (List->PartialDescriptors[I].u.Interrupt.Level > HIGH_LEVEL)
                return STATUS_INVALID_PARAMETER;
            LbpEventInterrupt = List->PartialDescriptors[I];
            break;
        }
    Hardware.Vector = BUS_NO_VECTOR;
    if (LbpFixedHardware(Fadt))
    {
        Hardware.Vector = LbpEventInterrupt.u.Interrupt.Vector;
        ASSERT(Hardware.Vector != BUS_NO_VECTOR);
        Hardware.Gpe1Base = Fadt->gp1_base;
        Hardware.GlobalLock = LbpFacs ? (volatile uint32_t *)&LbpFacs->GlobalLock : NULL;
#define LBP_FADT_BLOCK(Target, Legacy, Extended, Size) \
        LbpFadtRegister(&Hardware.Target, Fadt->Legacy, LbpFadtHas(Fadt, Extended) ? &Fadt->Extended : NULL, Fadt->Size)
        LBP_FADT_BLOCK(Status[0], pm1a_evt_blk_io_port, x_pm1a_evt_blk, pm1_evt_len);
        LBP_FADT_BLOCK(Status[1], pm1b_evt_blk_io_port, x_pm1b_evt_blk, pm1_evt_len);
        LBP_FADT_BLOCK(Control[0], pm1a_ctrl_blk_io_port, x_pm1a_ctrl_blk, pm1_ctrl_len);
        LBP_FADT_BLOCK(Control[1], pm1b_ctrl_blk_io_port, x_pm1b_ctrl_blk, pm1_ctrl_len);
        LBP_FADT_BLOCK(Gpe[0], gp0_blk_io_port, x_gp0_blk, gp0_blk_len);
        LBP_FADT_BLOCK(Gpe[1], gp1_blk_io_port, x_gp1_blk, gp1_blk_len);
#undef LBP_FADT_BLOCK
        LbpEnableAcpiMode(Fadt, &Hardware.Control[0]);
    }
    Status = AmlStartEvents(&LbpEventHost, &Hardware, Root, &Events);
    if (Status != AmlEventSuccess && Hardware.Vector != BUS_NO_VECTOR)
    {
        DPRINT1("ACPI: system control events unavailable, error %u\n", Status);
        RtlZeroMemory(&Hardware, sizeof(Hardware));
        Hardware.Vector = BUS_NO_VECTOR;
        LbpEventInterrupt.Type = CmResourceTypeNull;
        Status = AmlStartEvents(&LbpEventHost, &Hardware, Root, &Events);
    }
    if (Status == AmlEventSuccess)
    {
        Status = AmlInstallNotify(Events, Root, LbpDeliverNotify, NULL);
        if (Status != AmlEventSuccess)
            AmlStopEvents(Events);
    }
    if (Status != AmlEventSuccess)
        return LbpEventStatus(Status);
    LbpAcquireAml();
    LbpEvents = Events;
    LbpReleaseAml();
    ExfReInitializeRundownProtection(&LbpEventRundown);
    DPRINT1("ACPI: events on vector %ld, global lock %s\n", (LONG)Hardware.Vector, Hardware.GlobalLock ? "shared" : "absent");
    return STATUS_SUCCESS;
}

/* An image that came from the disk was loaded by a system in legacy mode, and some firmware wakes that way too */
VOID
LbpRestoreAcpiMode(VOID)
{
    AML_EVENT_REGISTER Control = {0};
    PFADT Fadt = LbpFixedTable();

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    if (!LbpFixedHardware(Fadt))
        return;
    LbpFadtRegister(&Control, Fadt->pm1a_ctrl_blk_io_port, LbpFadtHas(Fadt, x_pm1a_ctrl_blk) ? &Fadt->x_pm1a_ctrl_blk : NULL,
                    Fadt->pm1_ctrl_len);
    LbpEnableAcpiMode(Fadt, &Control);
}

VOID
LbpStopEvents(PBUS_DEVICE Bus)
{
    BUS_CONTROLLER *Controller;
    AML_EVENT_STATUS Status;
    AML_EVENTS *Events = LbpEvents;
    ULONG I;

    PAGED_CODE();
    if (!Events || LbpEventBus != Bus)
        return;
    ASSERT(Bus->AmlStopping);
    ExWaitForRundownProtectionRelease(&LbpEventRundown);
    ExRundownCompleted(&LbpEventRundown);
    (void)AmlRemoveFixedEvent(Events, AmlFixedPowerButton);
    (void)AmlRemoveFixedEvent(Events, AmlFixedSleepButton);
    for (Controller = LbpControllers; Controller; Controller = Controller->Next)
    {
        if (!Controller->Listening)
            continue;
        Status = AmlRemoveEvent(Events, Controller->GpeDevice, Controller->Gpe, LbpServiceController);
        ASSERT(Status == AmlEventSuccess);
    }
    LbpAcquireAml();
    LbpEvents = NULL;
    LbpLockHeld = FALSE;
    while ((Controller = LbpControllers) != NULL)
    {
        LbpControllers = Controller->Next;
        if (Controller->Node->Table)
        {
            ASSERT(Controller->Node->Pins);
            --Controller->Node->Pins;
        }
        LbpFreeController(Controller);
    }
    LbpReleaseAml();
    AmlStopEvents(Events);
    for (I = 0; I < RTL_NUMBER_OF(LbpFixedWork); ++I)
    {
        if (LbpFixedWork[I])
            LbpDeleteWork(LbpFixedWork[I]);
        LbpFixedWork[I] = NULL;
    }
    LbpEventBus = NULL;
}

BOOLEAN
LbpWakeEventExists(AML_NODE *GpeDevice, USHORT Gpe)
{
    unsigned Information;

    ASSERT(LbpAmlOwned());
    return LbpEvents && AmlQueryEvent(LbpEvents, GpeDevice, Gpe, &Information) == AmlEventSuccess;
}

/* Without a method for the event, the event itself stands for the device */
BOOLEAN
LbpPrepareWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, AML_NODE *Node)
{
    AML_EVENT_STATUS Status;

    ASSERT(!LbpAmlOwned());
    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return FALSE;
    Status = Node ? AmlSetupWakeEvent(LbpEvents, GpeDevice, Gpe, Node) : AmlAllowWakeEvent(LbpEvents, GpeDevice, Gpe);
    ExReleaseRundownProtection(&LbpEventRundown);
    if (Status != AmlEventSuccess && Status != AmlEventExists)
        DPRINT1("ACPI: event %u cannot wake the system, error %u\n", Gpe, Status);
    return Status == AmlEventSuccess || Status == AmlEventExists;
}

VOID
LbpSwitchWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, BOOLEAN Enable)
{
    AML_EVENT_STATUS Status;

    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return;
    Status = (Enable ? AmlEnableEvent : AmlDisableEvent)(LbpEvents, GpeDevice, Gpe);
    if (Status != AmlEventSuccess)
        DPRINT1("ACPI: event %u not switched, error %u\n", Gpe, Status);
    ExReleaseRundownProtection(&LbpEventRundown);
}

VOID
LbpMaskWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, BOOLEAN Enable)
{
    AML_EVENT_STATUS Status;

    if (!ExAcquireRundownProtection(&LbpEventRundown))
        return;
    Status = AmlEnableWakeEvent(LbpEvents, GpeDevice, Gpe, Enable);
    ASSERT(Status == AmlEventSuccess);
    ExReleaseRundownProtection(&LbpEventRundown);
}

VOID
LbpPowerEvents(SYSTEM_POWER_STATE State)
{
    AML_EVENT_STATUS Status;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !ExAcquireRundownProtection(&LbpEventRundown))
        return;
    Status = State == PowerSystemWorking ? AmlResumeEvents(LbpEvents) : AmlEnableAllEvents(LbpEvents, 1);
    if (Status != AmlEventSuccess)
        DPRINT1("ACPI: events not switched for system state %d, error %u\n", State, Status);
    ExReleaseRundownProtection(&LbpEventRundown);
}
