/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power of one device, and what the system is asked to keep on
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/psw32.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/


static WORK_QUEUE_ITEM PopSystemTimeChangeWorkItem;
static volatile LONG PopSystemTimeChangeQueued;

/* What one caller asks the system to keep on, and for how long */
typedef struct _POP_KEEP_ON
{
    LIST_ENTRY Entry;
    EXECUTION_STATE Flags;
    PETHREAD Thread;
} POP_KEEP_ON, *PPOP_KEEP_ON;

typedef enum _POP_POWER_TURN_STATE
{
    PopPowerTurnWaiting,
    PopPowerTurnQueued,
    PopPowerTurnDelivering,
    PopPowerTurnDone
} POP_POWER_TURN_STATE;

typedef struct _POP_POWER_TURN
{
    LIST_ENTRY Entry;
    PDEVICE_OBJECT DeviceObject;
    ULONGLONG Sequence;
    POP_POWER_TURN_STATE State;
} POP_POWER_TURN, *PPOP_POWER_TURN;

/* What is riding on one power request made for a driver */
typedef struct _POP_ASKED_POWER
{
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT RequestedDevice;
    PREQUEST_POWER_COMPLETE CompletionFunction;
    PVOID Context;
    UCHAR MinorFunction;
    POWER_STATE PowerState;
    PIRP Irp;
    volatile LONG References;
    POP_POWER_TURN Turn;
    WORK_QUEUE_ITEM WorkItem;
} POP_ASKED_POWER, *PPOP_ASKED_POWER;

static LIST_ENTRY PopPowerTurns;
static KSPIN_LOCK PopPowerTurnLock;
static ULONGLONG PopPowerTurnSequence;

static LIST_ENTRY PopKeepOnList;
static KSPIN_LOCK PopKeepOnLock;
static EXECUTION_STATE PopKeptOn = 0;

KSPIN_LOCK PopDopeGlobalLock;
BOOLEAN PopAcpiPresent = FALSE;
ULONG PopVSyncState = 0;
ULONG PopLatencySensitivityState = 0;
ULONG PopLatencySensitivityTime = 0;
ULONG PopUserPresentReason = 0;
ULONG PopUserPresentSequence = 0;
LARGE_INTEGER PopUserPresentTime;
static PIRP PopWakeRequest = NULL;

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * The room a device keeps its power in. A device that was never asked about
 * its power has none, so the first question settles it.
 */
PDEVICE_OBJECT_POWER_EXTENSION
NTAPI
PopGetDope(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PDEVICE_OBJECT_POWER_EXTENSION Dope;
    PDEVICE_OBJECT_POWER_EXTENSION Made;
    KIRQL OldIrql;

    Dope = DeviceObject->DeviceObjectExtension->Dope;
    if (Dope != NULL) return Dope;

    Made = ExAllocatePoolWithTag(NonPagedPool,
                                 sizeof(DEVICE_OBJECT_POWER_EXTENSION),
                                 'ePoP');
    if (Made == NULL) return NULL;

    RtlZeroMemory(Made, sizeof(*Made));
    Made->DeviceObject = DeviceObject;
    Made->State = PowerDeviceD0;
    InitializeListHead(&Made->Volume);

    KeAcquireSpinLock(&PopDopeGlobalLock, &OldIrql);

    /* Two callers asking at once settle it once between them */
    Dope = DeviceObject->DeviceObjectExtension->Dope;
    if (Dope == NULL)
    {
        DeviceObject->DeviceObjectExtension->Dope = Made;
        Dope = Made;
        Made = NULL;
    }

    KeReleaseSpinLock(&PopDopeGlobalLock, OldIrql);

    if (Made != NULL) ExFreePoolWithTag(Made, 'ePoP');

    return Dope;
}

/* What the system has to keep on is the sum of what everybody asked for */
static
VOID
PopRecountKeepOn(VOID)
{
    EXECUTION_STATE Flags = 0;
    PPOP_KEEP_ON Asked;
    PLIST_ENTRY Entry;

    for (Entry = PopKeepOnList.Flink;
         Entry != &PopKeepOnList;
         Entry = Entry->Flink)
    {
        Asked = CONTAINING_RECORD(Entry, POP_KEEP_ON, Entry);
        Flags |= Asked->Flags;
    }

    PopKeptOn = Flags;
}

static
VOID
PopReleaseAskedPower(
    _In_ PPOP_ASKED_POWER Asked)
{
    LONG References;

    ASSERT(Asked != NULL);
    ASSERT(Asked->References == 1 || Asked->References == 2);

    References = InterlockedDecrement(&Asked->References);
    ASSERT(References >= 0);
    if (References != 0) return;

    ASSERT(Asked->Turn.State == PopPowerTurnDone);
    ASSERT(Asked->RequestedDevice != NULL);
    ASSERT(Asked->DeviceObject != NULL);

    ObDereferenceObject(Asked->RequestedDevice);
    ObDereferenceObject(Asked->DeviceObject);
    ExFreePoolWithTag(Asked, 'rPoP');
}

static
PPOP_POWER_TURN
PopFindPowerTurn(
    _In_ PLIST_ENTRY After,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PPOP_POWER_TURN Turn;
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = After->Flink; Entry != &PopPowerTurns; Entry = Entry->Flink)
    {
        Turn = CONTAINING_RECORD(Entry, POP_POWER_TURN, Entry);
        ASSERT(Turn->DeviceObject != NULL);
        if (Turn->DeviceObject == DeviceObject) return Turn;
    }

    return NULL;
}

/* The stack can take its next request */
static
VOID
PopEndPowerTurn(
    _Inout_ PPOP_ASKED_POWER Asked)
{
    PPOP_ASKED_POWER NextAsked = NULL;
    PPOP_POWER_TURN Next;
    KIRQL OldIrql;

    KeAcquireSpinLock(&PopPowerTurnLock, &OldIrql);

    ASSERT(Asked->Turn.State == PopPowerTurnDelivering);
    ASSERT(PopFindPowerTurn(&PopPowerTurns, Asked->DeviceObject) == &Asked->Turn);

    Next = PopFindPowerTurn(&Asked->Turn.Entry, Asked->DeviceObject);
    RemoveEntryList(&Asked->Turn.Entry);
    Asked->Turn.State = PopPowerTurnDone;

    if (Next != NULL)
    {
        ASSERT(Next->State == PopPowerTurnWaiting);
        ASSERT(Next->Sequence > Asked->Turn.Sequence);
        Next->State = PopPowerTurnQueued;
        NextAsked = CONTAINING_RECORD(Next, POP_ASKED_POWER, Turn);
    }

    KeReleaseSpinLock(&PopPowerTurnLock, OldIrql);

    if (NextAsked != NULL) ExQueueWorkItem(&NextAsked->WorkItem, CriticalWorkQueue);
}

static
IO_COMPLETION_ROUTINE PopAskedPowerComplete;

static
NTSTATUS
NTAPI
PopAskedPowerComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PPOP_ASKED_POWER Asked = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Asked != NULL);
    ASSERT(Asked->Irp == Irp);
    ASSERT(Asked->DeviceObject != NULL);
    ASSERT(Asked->RequestedDevice != NULL);
    ASSERT(Asked->Turn.State == PopPowerTurnDelivering ||
           Asked->Turn.State == PopPowerTurnDone);

    if (Asked->CompletionFunction != NULL)
    {
        Asked->CompletionFunction(Asked->RequestedDevice,
                                  Asked->MinorFunction,
                                  Asked->PowerState,
                                  Asked->Context,
                                  &Irp->IoStatus);
    }

    if (Asked->MinorFunction == IRP_MN_WAIT_WAKE)
        ASSERT(Asked->Turn.State == PopPowerTurnDone);
    else
        PopEndPowerTurn(Asked);

    IoFreeIrp(Irp);

    PopReleaseAskedPower(Asked);

    /* The request was made by the system, so nobody is waiting on the irp */
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
NTAPI
PopDeliverAskedPower(
    _In_ PVOID Parameter)
{
    PPOP_ASKED_POWER Asked = Parameter;
    PIO_STACK_LOCATION Stack;
    PDEVICE_OBJECT Top;
    KIRQL OldIrql;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Asked != NULL);

    Top = Asked->DeviceObject;
    Irp = Asked->Irp;

    ASSERT(Top != NULL);
    ASSERT(Irp != NULL);

    Stack = IoGetNextIrpStackLocation(Irp);
    ASSERT(Stack->MajorFunction == IRP_MJ_POWER);
    ASSERT(Stack->MinorFunction == Asked->MinorFunction);
    ASSERT(Stack->MinorFunction == IRP_MN_QUERY_POWER || Stack->MinorFunction == IRP_MN_SET_POWER);

    KeAcquireSpinLock(&PopPowerTurnLock, &OldIrql);

    ASSERT(Asked->Turn.State == PopPowerTurnQueued);
    ASSERT(Asked->Turn.DeviceObject == Top);
    ASSERT(Asked->References == 2);
    ASSERT(PopFindPowerTurn(&PopPowerTurns, Top) == &Asked->Turn);

    Asked->Turn.State = PopPowerTurnDelivering;

    KeReleaseSpinLock(&PopPowerTurnLock, OldIrql);

    IoCallDriver(Top, Irp);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    PopReleaseAskedPower(Asked);
}

/* PUBLIC FUNCTIONS ***********************************************************/

CODE_SEG("INIT")
VOID
NTAPI
PopInitializeDevicePower(VOID)
{
    PAGED_CODE();

    KeInitializeSpinLock(&PopDopeGlobalLock);
    KeInitializeSpinLock(&PopKeepOnLock);
    KeInitializeSpinLock(&PopPowerTurnLock);
    InitializeListHead(&PopPowerTurns);
    InitializeListHead(&PopKeepOnList);
}

VOID
NTAPI
PoInitializeDeviceObject(
    _Inout_ PDEVOBJ_EXTENSION DeviceObjectExtension)
{
    DeviceObjectExtension->PowerFlags = 0;
    DeviceObjectExtension->Dope = NULL;
}

/*
 * Carries a power request down a device's stack. A request about power is
 * never turned back by the system, only passed on.
 */
NTSTATUS
NTAPI
PoCallDriver(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    if (Stack->MajorFunction != IRP_MJ_POWER) return STATUS_INVALID_PARAMETER;

    return IoCallDriver(DeviceObject, Irp);
}

VOID
NTAPI
PoStartNextPowerIrp(
    _Inout_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Irp);
}

/*
 * Asks a device about its power on a driver's behalf, and tells the driver
 * what came of it once the stack has answered.
 */
NTSTATUS
NTAPI
PoRequestPowerIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PREQUEST_POWER_COMPLETE CompletionFunction,
    _In_opt_ PVOID Context,
    _Outptr_opt_ PIRP *IrpOut)
{
    PDEVICE_OBJECT Top;
    PPOP_ASKED_POWER Asked;
    PIO_STACK_LOCATION Stack;
    BOOLEAN Deliver;
    KIRQL OldIrql;
    PIRP Irp;

    if (MinorFunction != IRP_MN_QUERY_POWER &&
        MinorFunction != IRP_MN_SET_POWER &&
        MinorFunction != IRP_MN_WAIT_WAKE)
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(DeviceObject != NULL);

    Top = IoGetAttachedDeviceReference(DeviceObject);
    ASSERT(Top != NULL);

    Irp = IoAllocateIrp(Top->StackSize + 1, FALSE);
    if (Irp == NULL)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Asked = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Asked), 'rPoP');
    if (Asked == NULL)
    {
        IoFreeIrp(Irp);
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    ObReferenceObject(DeviceObject);

    Asked->DeviceObject = Top;
    Asked->RequestedDevice = DeviceObject;
    Asked->CompletionFunction = CompletionFunction;
    Asked->Context = Context;
    Asked->MinorFunction = MinorFunction;
    Asked->PowerState = PowerState;
    Asked->Irp = Irp;
    Asked->References = 2;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0;
    Irp->Flags = IRP_SYNCHRONOUS_API;

    /* The first location is the system's own, so that the request can be
     * answered for after the stack is done with it */
    IoSetNextIrpStackLocation(Irp);
    IoSetCompletionRoutine(Irp, PopAskedPowerComplete, Asked, TRUE, TRUE, TRUE);

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = MinorFunction;

    if (MinorFunction == IRP_MN_WAIT_WAKE)
    {
        Stack->Parameters.WaitWake.PowerState = PowerState.SystemState;
    }
    else
    {
        Stack->Parameters.Power.SystemContext = 0;
        Stack->Parameters.Power.Type = DevicePowerState;
        Stack->Parameters.Power.State = PowerState;
        Stack->Parameters.Power.ShutdownType = PowerActionNone;
        if (PowerState.DeviceState >= PowerDeviceD1 && PowerState.DeviceState <= PowerDeviceD3)
        {
            KeAcquireSpinLock(&PopDopeGlobalLock, &OldIrql);
            if (PopAction.IrpMinor != 0 && PopAction.SystemState != PowerSystemWorking)
            {
                ASSERT(PopAction.IrpMinor == IRP_MN_QUERY_POWER || PopAction.IrpMinor == IRP_MN_SET_POWER);
                ASSERT(PopAction.Action != PowerActionNone);
                Stack->Parameters.Power.ShutdownType = PopAction.Action;
            }
            KeReleaseSpinLock(&PopDopeGlobalLock, OldIrql);
        }
    }

    if (IrpOut != NULL) *IrpOut = Irp;

    /* A device waits for its wake signal while its power changes, and a driver may hold that change until the wake is
     * armed, so the request takes no turn and goes to the stack from here */
    if (MinorFunction == IRP_MN_WAIT_WAKE)
    {
        Asked->Turn.State = PopPowerTurnDone;
        IoCallDriver(Top, Irp);
        PopReleaseAskedPower(Asked);
        return STATUS_PENDING;
    }

    ExInitializeWorkItem(&Asked->WorkItem, PopDeliverAskedPower, Asked);
    Asked->Turn.DeviceObject = Top;

    KeAcquireSpinLock(&PopPowerTurnLock, &OldIrql);

    Asked->Turn.Sequence = ++PopPowerTurnSequence;
    ASSERT(IsListEmpty(&PopPowerTurns) ||
           CONTAINING_RECORD(PopPowerTurns.Blink, POP_POWER_TURN, Entry)->Sequence < Asked->Turn.Sequence);

    Deliver = (PopFindPowerTurn(&PopPowerTurns, Top) == NULL);
    Asked->Turn.State = Deliver ? PopPowerTurnQueued : PopPowerTurnWaiting;
    InsertTailList(&PopPowerTurns, &Asked->Turn.Entry);

    KeReleaseSpinLock(&PopPowerTurnLock, OldIrql);

    if (Deliver) ExQueueWorkItem(&Asked->WorkItem, CriticalWorkQueue);

    return STATUS_PENDING;
}

/* Records what a device says its power now is, and says what it was */
POWER_STATE
NTAPI
PoSetPowerState(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ POWER_STATE_TYPE Type,
    _In_ POWER_STATE State)
{
    PDEVICE_OBJECT_POWER_EXTENSION Dope;
    POWER_STATE Was;

    Was.DeviceState = PowerDeviceD0;

    if (Type != DevicePowerState) return Was;

    Dope = PopGetDope(DeviceObject);
    if (Dope == NULL) return Was;

    Was.DeviceState = Dope->State;
    Dope->State = State.DeviceState;

    return Was;
}

PULONG
NTAPI
PoRegisterDeviceForIdleDetection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ConservationIdleTime,
    _In_ ULONG PerformanceIdleTime,
    _In_ DEVICE_POWER_STATE State)
{
    PDEVICE_OBJECT_POWER_EXTENSION Dope;

    PAGED_CODE();

    Dope = PopGetDope(DeviceObject);
    if (Dope == NULL) return NULL;

    Dope->ConservationIdleTime = ConservationIdleTime;
    Dope->PerformanceIdleTime = PerformanceIdleTime;
    Dope->IdleCount = 0;

    /* A device that says it needs nothing is no longer watched */
    if (State == PowerDeviceUnspecified) return NULL;

    /* TODO: nothing counts the idle time, so the count never advances */
    return &Dope->IdleCount;
}

NTSTATUS
NTAPI
PoRegisterDeviceNotify(
    _In_ PDEVICE_OBJECT TargetDevice,
    _In_ ULONG TargetDeviceNotifyFlags,
    _In_ ULONG SourceDeviceNotifyFlags,
    _In_ ULONG Flags,
    _In_ PVOID Context,
    _Out_ PVOID *NotifyBlock)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(TargetDevice);
    UNREFERENCED_PARAMETER(TargetDeviceNotifyFlags);
    UNREFERENCED_PARAMETER(SourceDeviceNotifyFlags);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Context);

    *NotifyBlock = NULL;

    /* TODO: devices are not told about one another's power */
    return STATUS_NOT_IMPLEMENTED;
}

VOID
NTAPI
PoCancelDeviceNotify(
    _In_ PVOID NotifyBlock)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(NotifyBlock);
}

/*
 * What a caller asks the system to keep on while it works. Each asking is
 * kept on its own, so that letting one go does not let the others go.
 */
PVOID
NTAPI
PoRegisterSystemState(
    _Inout_opt_ PVOID StateHandle,
    _In_ EXECUTION_STATE Flags)
{
    PPOP_KEEP_ON Asked = StateHandle;
    KIRQL OldIrql;

    if (Asked != NULL)
    {
        KeAcquireSpinLock(&PopKeepOnLock, &OldIrql);
        Asked->Flags = Flags;
        PopRecountKeepOn();
        KeReleaseSpinLock(&PopKeepOnLock, OldIrql);
        return Asked;
    }

    Asked = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Asked), 'sPoP');
    if (Asked == NULL) return NULL;

    Asked->Flags = Flags;
    Asked->Thread = NULL;

    KeAcquireSpinLock(&PopKeepOnLock, &OldIrql);
    InsertTailList(&PopKeepOnList, &Asked->Entry);
    PopRecountKeepOn();
    KeReleaseSpinLock(&PopKeepOnLock, OldIrql);

    return Asked;
}

VOID
NTAPI
PoUnregisterSystemState(
    _Inout_ PVOID StateHandle)
{
    PPOP_KEEP_ON Asked = StateHandle;
    KIRQL OldIrql;

    PAGED_CODE();

    if (Asked == NULL) return;

    KeAcquireSpinLock(&PopKeepOnLock, &OldIrql);
    RemoveEntryList(&Asked->Entry);
    PopRecountKeepOn();
    KeReleaseSpinLock(&PopKeepOnLock, OldIrql);

    ExFreePoolWithTag(Asked, 'sPoP');
}

VOID
NTAPI
PoSetSystemState(
    _In_ EXECUTION_STATE Flags)
{
    /* An asking that nobody holds on to counts once and is forgotten */
    if (Flags & (ES_DISPLAY_REQUIRED | ES_USER_PRESENT))
        PopNoteDisplayActivity(Flags);

    /* TODO: no system idle timer exists for ES_SYSTEM_REQUIRED to put back */
}

VOID
NTAPI
PopReleaseThreadPowerObject(
    _In_ PVOID PowerObject)
{
    PAGED_CODE();

    if (PowerObject != NULL) PoUnregisterSystemState(PowerObject);
}

EXECUTION_STATE
NTAPI
PopQuerySystemState(
    _In_opt_ PVOID StateHandle)
{
    PPOP_KEEP_ON Asked = StateHandle;

    return (Asked != NULL) ? Asked->Flags : 0;
}

BOOLEAN
NTAPI
PopIsDisplayRequired(VOID)
{
    return (PopKeptOn & ES_DISPLAY_REQUIRED) != 0;
}

EXECUTION_STATE
NTAPI
PopQueryKeptOnState(VOID)
{
    return PopKeptOn & (ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED | ES_AWAYMODE_REQUIRED);
}

VOID
NTAPI
PoSetUserPresent(
    _In_ ULONG Reason)
{
    PopUserPresentReason = Reason;
    PopUserPresentSequence++;
    KeQuerySystemTime(&PopUserPresentTime);
}

VOID
NTAPI
PoLatencySensitivityHint(
    _In_ ULONG Hint)
{
    PopLatencySensitivityState = Hint;
    PopLatencySensitivityTime = (ULONG)KeQueryInterruptTime();
}

VOID
NTAPI
PoNotifyVSyncChange(
    _In_ ULONG State)
{
    PopVSyncState = State;
}

/* FALSE when no window manager of the session took the event */
static
BOOLEAN
PopTellSession(
    _In_ ULONG SessionId,
    _In_ ULONG Event,
    _In_ ULONG_PTR Code,
    _In_ ULONG_PTR Argument)
{
    W32_POWER_EVENT_CALLOUT Parameters;

    PAGED_CODE();

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Header.Flags = W32_CALLOUT_FOR_SESSION;
    Parameters.Header.SessionId = &SessionId;
    Parameters.Event = Event;
    Parameters.Code = Code;
    Parameters.Argument = Argument;
    return NT_SUCCESS(PsInvokeWin32Callout(W32CalloutPowerEvent, &Parameters)) && Parameters.Taken;
}

VOID
PopTellSessions(
    _In_ ULONG Event,
    _In_ ULONG_PTR Code,
    _In_ ULONG_PTR Argument)
{
    KAPC_STATE ApcState;
    PVOID Session;

    PAGED_CODE();

    if (!PsWin32CalloutsEstablished())
        return;
    for (Session = MmGetNextSession(NULL); Session != NULL; Session = MmGetNextSession(Session))
    {
        if (!NT_SUCCESS(MmAttachSession(Session, &ApcState)))
            continue;
        (VOID)PopTellSession(MmGetSessionIdEx(PsGetCurrentProcess()), Event, Code, Argument);
        MmDetachSession(Session, &ApcState);
    }
}

BOOLEAN
PopTellConsoleSession(
    _In_ ULONG Event,
    _In_ ULONG_PTR Code,
    _In_ ULONG_PTR Argument)
{
    ULONG ConsoleId = RtlGetActiveConsoleId();

    PAGED_CODE();

    return PsWin32CalloutsEstablished() && ConsoleId != MAXULONG &&
           PopTellSession(ConsoleId, Event, Code, Argument);
}

static
VOID
NTAPI
PopNotifySystemTimeWorker(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    InterlockedExchange(&PopSystemTimeChangeQueued, FALSE);

    if (SetSystemTimeCallback != NULL)
        ExNotifyCallback(SetSystemTimeCallback, NULL, NULL);

    PopTellSessions(W32_POWER_EVENT, 0, W32_POWER_EVENT_SYSTEM_TIME);
}

VOID
NTAPI
PoNotifySystemTimeSet(VOID)
{
    if (InterlockedExchange(&PopSystemTimeChangeQueued, TRUE) != FALSE)
        return;

    ExInitializeWorkItem(&PopSystemTimeChangeWorkItem, PopNotifySystemTimeWorker, NULL);
    ExQueueWorkItem(&PopSystemTimeChangeWorkItem, DelayedWorkQueue);
}

/*
 * Remembers which request brought the machine back, so that whoever asks can
 * tell a wake from an ordinary power request. No published flag in a request
 * says this, so the request is remembered by identity instead.
 */
VOID
NTAPI
PoSetSystemWake(
    _Inout_ PIRP Irp)
{
    /* TODO: only the last request to say so is remembered, so two wake
     * sources at once collapse into one */
    InterlockedExchangePointer((PVOID volatile *)&PopWakeRequest, Irp);
}

BOOLEAN
NTAPI
PoGetSystemWake(
    _In_ PIRP Irp)
{
    return (BOOLEAN)(PopWakeRequest == Irp);
}

/* How long a device still has to answer before it is given up on */
BOOLEAN
NTAPI
PoQueryWatchdogTime(
    _In_ PDEVICE_OBJECT Pdo,
    _Out_ PULONG SecondsRemaining)
{
    UNREFERENCED_PARAMETER(Pdo);

    *SecondsRemaining = 0;

    /* TODO: no device is timed while it answers, so none is ever given up on */
    return FALSE;
}

VOID
NTAPI
PoSetDeviceBusyEx(
    _Inout_ PULONG IdlePointer)
{
    PDEVICE_OBJECT_POWER_EXTENSION Dope;

    ASSERT(IdlePointer != NULL);
    Dope = CONTAINING_RECORD(IdlePointer, DEVICE_OBJECT_POWER_EXTENSION, IdleCount);
    InterlockedIncrement((PLONG)&Dope->BusyCount);
}

VOID
NTAPI
PoStartDeviceBusy(
    _Inout_ PULONG IdlePointer)
{
    PDEVICE_OBJECT_POWER_EXTENSION Dope;

    ASSERT(IdlePointer != NULL);
    Dope = CONTAINING_RECORD(IdlePointer, DEVICE_OBJECT_POWER_EXTENSION, IdleCount);
    InterlockedIncrement((PLONG)&Dope->BusyCount);
    InterlockedIncrement((PLONG)&Dope->BusyReference);
}

VOID
NTAPI
PoEndDeviceBusy(
    _Inout_ PULONG IdlePointer)
{
    PDEVICE_OBJECT_POWER_EXTENSION Dope;
    LONG Reference;

    ASSERT(IdlePointer != NULL);
    Dope = CONTAINING_RECORD(IdlePointer, DEVICE_OBJECT_POWER_EXTENSION, IdleCount);
    Reference = InterlockedDecrement((PLONG)&Dope->BusyReference);
    ASSERT(Reference >= 0);
}

static PDEVICE_OBJECT PopWakeDevice;

VOID
NTAPI
PoSetSystemWakeDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    ASSERT(DeviceObject != NULL);
    InterlockedExchangePointer((PVOID volatile *)&PopWakeDevice, DeviceObject);
}

#define POP_DIRECTED_DRIPS_VALID_FLAGS 0x0000003F

NTSTATUS
NTAPI
PoDirectedDripsSetDeviceFlags(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG Flags)
{
    PDEVICE_NODE DeviceNode;

    if (DeviceObject == NULL || (Flags & ~POP_DIRECTED_DRIPS_VALID_FLAGS))
        return STATUS_INVALID_PARAMETER;

    DeviceNode = IoGetDevObjExtension(DeviceObject)->DeviceNode;
    if (DeviceNode == NULL)
        return STATUS_INVALID_PARAMETER;

    /* TODO: the flags are kept; no directed runtime idle transition reads them */
    InterlockedOr((volatile LONG *)&DeviceNode->DirectedDripsState.Flags, (LONG)Flags);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PoDirectedDripsClearDeviceFlags(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG Flags)
{
    PDEVICE_NODE DeviceNode;

    if (DeviceObject == NULL || (Flags & ~POP_DIRECTED_DRIPS_VALID_FLAGS))
        return STATUS_INVALID_PARAMETER;

    DeviceNode = IoGetDevObjExtension(DeviceObject)->DeviceNode;
    if (DeviceNode == NULL)
        return STATUS_INVALID_PARAMETER;

    InterlockedAnd((volatile LONG *)&DeviceNode->DirectedDripsState.Flags, ~(LONG)Flags);
    return STATUS_SUCCESS;
}
