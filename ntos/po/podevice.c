/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power of one device, and what the system is asked to keep on
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

extern PKWIN32_POWEREVENT_CALLOUT PopEventCallout;

static WORK_QUEUE_ITEM PopSystemTimeChangeWorkItem;
static volatile LONG PopSystemTimeChangeQueued;

/* What one caller asks the system to keep on, and for how long */
typedef struct _POP_KEEP_ON
{
    LIST_ENTRY Entry;
    EXECUTION_STATE Flags;
    PETHREAD Thread;
} POP_KEEP_ON, *PPOP_KEEP_ON;

/* What is riding on one power request made for a driver */
typedef struct _POP_ASKED_POWER
{
    PDEVICE_OBJECT DeviceObject;
    PREQUEST_POWER_COMPLETE CompletionFunction;
    PVOID Context;
    UCHAR MinorFunction;
    POWER_STATE PowerState;
} POP_ASKED_POWER, *PPOP_ASKED_POWER;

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

    if (Asked->CompletionFunction != NULL)
    {
        Asked->CompletionFunction(Asked->DeviceObject,
                                  Asked->MinorFunction,
                                  Asked->PowerState,
                                  Asked->Context,
                                  &Irp->IoStatus);
    }

    ObDereferenceObject(Asked->DeviceObject);
    ExFreePoolWithTag(Asked, 'rPoP');

    IoFreeIrp(Irp);

    /* The request was made by the system, so nobody is waiting on the irp */
    return STATUS_MORE_PROCESSING_REQUIRED;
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
    PIRP Irp;

    if (MinorFunction != IRP_MN_QUERY_POWER &&
        MinorFunction != IRP_MN_SET_POWER &&
        MinorFunction != IRP_MN_WAIT_WAKE)
    {
        return STATUS_INVALID_PARAMETER_2;
    }

    Top = IoGetAttachedDeviceReference(DeviceObject);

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

    Asked->DeviceObject = Top;
    Asked->CompletionFunction = CompletionFunction;
    Asked->Context = Context;
    Asked->MinorFunction = MinorFunction;
    Asked->PowerState = PowerState;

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
        Stack->Parameters.Power.Type = DevicePowerState;
        Stack->Parameters.Power.State = PowerState;
        Stack->Parameters.Power.ShutdownType = PowerActionNone;
    }

    if (IrpOut != NULL) *IrpOut = Irp;

    IoCallDriver(Top, Irp);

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
    if (Flags & ES_DISPLAY_REQUIRED)
        PopNoteDisplayActivity();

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

static
VOID
NTAPI
PopNotifySystemTimeWorker(
    _In_ PVOID Context)
{
    WIN32_POWEREVENT_PARAMETERS Parameters;
    KAPC_STATE ApcState;
    PVOID Session;

    UNREFERENCED_PARAMETER(Context);

    InterlockedExchange(&PopSystemTimeChangeQueued, FALSE);

    if (SetSystemTimeCallback != NULL)
        ExNotifyCallback(SetSystemTimeCallback, NULL, NULL);

    if (PopEventCallout == NULL)
        return;
    Parameters.EventNumber = PsW32SystemTime;
    Parameters.Code = 0;
    for (Session = MmGetNextSession(NULL); Session != NULL; Session = MmGetNextSession(Session))
    {
        if (!NT_SUCCESS(MmAttachSession(Session, &ApcState)))
            continue;
        if (MmIsSessionImageAddress((PVOID)PopEventCallout))
            (VOID)PopEventCallout(&Parameters);
        MmDetachSession(Session, &ApcState);
    }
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

typedef struct _POP_EPM_REGISTRATION
{
    LIST_ENTRY Links;
    PPO_EFFECTIVE_POWER_MODE_CALLBACK Callback;
    PVOID Context;
    ULONG Version;
} POP_EPM_REGISTRATION;

#define POP_EPM_TAG 'mpEP'

static LIST_ENTRY PopEpmRegistrations = { &PopEpmRegistrations, &PopEpmRegistrations };
static KGUARDED_MUTEX PopEpmLock;
static LONG PopEpmLockInitialized;

static
VOID
PopInitializeEpmLock(VOID)
{
    if (InterlockedCompareExchange(&PopEpmLockInitialized, 2, 0) == 0)
    {
        KeInitializeGuardedMutex(&PopEpmLock);
        InterlockedExchange(&PopEpmLockInitialized, 1);
    }
    while (ReadAcquire(&PopEpmLockInitialized) != 1)
        YieldProcessor();
}

NTSTATUS
NTAPI
PoRegisterForEffectivePowerModeNotifications(
    _In_ ULONG Version,
    _In_ PPO_EFFECTIVE_POWER_MODE_CALLBACK Callback,
    _In_opt_ PVOID Context,
    _Outptr_ PO_EPM_HANDLE *RegistrationHandle,
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    POP_EPM_REGISTRATION *Registration;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);

    if (RegistrationHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *RegistrationHandle = NULL;
    if (Callback == NULL || Version < 1 || Version > PO_EFFECTIVE_POWER_MODE_VMAX)
        return STATUS_INVALID_PARAMETER;

    Registration = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Registration), POP_EPM_TAG);
    if (Registration == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Registration->Callback = Callback;
    Registration->Context = Context;
    Registration->Version = Version;

    PopInitializeEpmLock();
    KeAcquireGuardedMutex(&PopEpmLock);
    InsertTailList(&PopEpmRegistrations, &Registration->Links);
    KeReleaseGuardedMutex(&PopEpmLock);

    /* FIXME: no power policy changes the mode, so every registrant sees the balanced mode once */
    Callback(PoEffectivePowerModeBalanced, Context);
    *RegistrationHandle = (PO_EPM_HANDLE)Registration;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PoUnregisterFromEffectivePowerModeNotifications(
    _In_ PO_EPM_HANDLE RegistrationHandle)
{
    PLIST_ENTRY Link;
    BOOLEAN Found = FALSE;

    PAGED_CODE();

    if (RegistrationHandle == NULL)
        return STATUS_INVALID_PARAMETER;

    PopInitializeEpmLock();
    KeAcquireGuardedMutex(&PopEpmLock);
    for (Link = PopEpmRegistrations.Flink; Link != &PopEpmRegistrations; Link = Link->Flink)
    {
        if (Link == &((POP_EPM_REGISTRATION *)RegistrationHandle)->Links)
        {
            RemoveEntryList(Link);
            Found = TRUE;
            break;
        }
    }
    KeReleaseGuardedMutex(&PopEpmLock);

    if (!Found)
        return STATUS_INVALID_PARAMETER;
    ExFreePoolWithTag(RegistrationHandle, POP_EPM_TAG);
    return STATUS_SUCCESS;
}
