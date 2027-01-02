/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power of the machine as a whole
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/psw32.h>
#include <initguid.h>
#include <batclass.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

SYSTEM_POWER_CAPABILITIES PopCapabilities;
POP_POWER_ACTION PopAction;
PDEVICE_NODE PopSystemPowerDeviceNode = NULL;
ULONG PopFlushPolicy = 0;

/* PRIVATE DATA ***************************************************************/

/* One caller that asked to be told when a setting changes */
typedef struct _POP_SETTING_WATCHER
{
    LIST_ENTRY Entry;
    LIST_ENTRY PendingEntry;
    ULONG64 Turn;
    GUID Setting;
    PPOWER_SETTING_CALLBACK Callback;
    PVOID Context;
    PDEVICE_OBJECT DeviceObject;
    PVOID Session;
    ULONG SessionId;
    BOOLEAN Pending;
    BOOLEAN UnregisteredItself;
} POP_SETTING_WATCHER, *PPOP_SETTING_WATCHER;

typedef struct _POP_SETTING_WAITER
{
    LIST_ENTRY Entry;
    KEVENT CallEnded;
} POP_SETTING_WAITER, *PPOP_SETTING_WAITER;

#define POP_MAX_PROGRAM_SETTING_LENGTH 1024

/* A stored value never changes. A newer one takes its place, and the last user frees it. Behind the data is room for the copy that callbacks get */
typedef struct _POP_SETTING_VALUE
{
    LONG References;
    ULONG Length;
    DECLSPEC_ALIGN(8) UCHAR Data[ANYSIZE_ARRAY];
} POP_SETTING_VALUE, *PPOP_SETTING_VALUE;

/* What one setting is worth on each power source */
typedef struct _POP_CACHED_SETTING
{
    GUID Setting;
    PPOP_SETTING_VALUE Value[PoConditionMaximum];
} POP_CACHED_SETTING, *PPOP_CACHED_SETTING;

static LIST_ENTRY PopSettingWatchers;
static KGUARDED_MUTEX PopSettingLock;
static POP_CACHED_SETTING PopCachedSettings[POP_MAX_CACHED_POWER_SETTINGS];
static ULONG PopCachedSettingCount;
static SYSTEM_POWER_CONDITION PopPowerSource = PoAc;
static PPOP_SETTING_VALUE PopSourceValues[PoDc + 1];
static LIST_ENTRY PopPendingWatchers;
static WORK_QUEUE_ITEM PopSettingWork;
static BOOLEAN PopSettingWorkQueued;
static PPOP_SETTING_WATCHER PopCalledWatcher;
static PKTHREAD PopSettingCaller;
static ULONG64 PopSettingTurn;
static ULONG64 PopCalledTurn;
static LIST_ENTRY PopSettingWaiters;
static EX_PUSH_LOCK PopIdlenessLock;
static ULONG64 PopIdlenessTime;
static ULONG64 PopIdlenessIdleTicks;
static ULONG PopIdleness;
static BOOLEAN PopNoMoreInput;
static BOOLEAN PopHiberBootForceMonitorOff;

typedef struct _POP_SESSION_POWER_INIT
{
    PBOOLEAN NoMoreInput;
    PBOOLEAN HiberBootForceMonitorOff;
    ULONG State[12];
} POP_SESSION_POWER_INIT, *PPOP_SESSION_POWER_INIT;

C_ASSERT(sizeof(PVOID) != 8 || sizeof(POP_SESSION_POWER_INIT) == 0x40);

static const ULONG PopSessionPowerBootState[12] = { 0, 0, 0, 0, 100, 0, 100, 100, 0x100, 0, 0x100, 0 };

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Asks one device whether the machine may change state, or tells it that it
 * is changing. The same request serves both, the minor function saying which.
 */
static
NTSTATUS
PopAskDevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ SYSTEM_POWER_STATE SystemState,
    _In_ POWER_ACTION PowerAction,
    _In_ ULONG SystemContext)
{
    IO_STATUS_BLOCK IoStatusBlock;
    PIO_STACK_LOCATION Stack;
    PDEVICE_OBJECT Top;
    KEVENT Done;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();

    Top = IoGetAttachedDeviceReference(DeviceObject);

    KeInitializeEvent(&Done, NotificationEvent, FALSE);

    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_FLUSH_BUFFERS,
                                       Top,
                                       NULL,
                                       0,
                                       NULL,
                                       &Done,
                                       &IoStatusBlock);
    if (Irp == NULL)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = MinorFunction;
    Stack->Parameters.Power.SystemContext = SystemContext;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = SystemState;
    Stack->Parameters.Power.ShutdownType = PowerAction;

    Status = IoCallDriver(Top, Irp);

    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    ObDereferenceObject(Top);
    return Status;
}

NTSTATUS
PopSendQuerySystemPowerState(
    PDEVICE_OBJECT DeviceObject,
    SYSTEM_POWER_STATE SystemState,
    POWER_ACTION PowerAction,
    ULONG SystemContext)
{
    return PopAskDevice(DeviceObject,
                        IRP_MN_QUERY_POWER,
                        SystemState,
                        PowerAction,
                        SystemContext);
}

NTSTATUS
PopSendSetSystemPowerState(
    PDEVICE_OBJECT DeviceObject,
    SYSTEM_POWER_STATE SystemState,
    POWER_ACTION PowerAction,
    ULONG SystemContext)
{
    return PopAskDevice(DeviceObject,
                        IRP_MN_SET_POWER,
                        SystemState,
                        PowerAction,
                        SystemContext);
}

/*
 * Walks the devices the system knows of, asking or telling each. A device
 * that refuses stops the asking, because the machine stays as it is.
 */
static
NTSTATUS
PopWalkDevices(
    _In_ PDEVICE_NODE Node,
    _In_ UCHAR MinorFunction,
    _In_ SYSTEM_POWER_STATE SystemState,
    _In_ POWER_ACTION PowerAction)
{
    PDEVICE_NODE Child;
    NTSTATUS Status;

    PAGED_CODE();

    if (Node == NULL) return STATUS_SUCCESS;

    for (Child = Node->Child; Child != NULL; Child = Child->Sibling)
    {
        Status = PopWalkDevices(Child, MinorFunction, SystemState, PowerAction);
        if (!NT_SUCCESS(Status) && MinorFunction == IRP_MN_QUERY_POWER)
            return Status;
    }

    if (Node->PhysicalDeviceObject == NULL) return STATUS_SUCCESS;

    return PopAskDevice(Node->PhysicalDeviceObject,
                        MinorFunction,
                        SystemState,
                        PowerAction,
                        0);
}

NTSTATUS
NTAPI
PopQuerySystemPowerStateTraverse(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PVOID Context)
{
    PPOP_POWER_ACTION Action = Context;

    return PopWalkDevices(DeviceNode,
                          IRP_MN_QUERY_POWER,
                          Action->SystemState,
                          Action->Action);
}

NTSTATUS
NTAPI
PopSetSystemPowerStateTraverse(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PVOID Context)
{
    PPOP_POWER_ACTION Action = Context;

    return PopWalkDevices(DeviceNode,
                          IRP_MN_SET_POWER,
                          Action->SystemState,
                          Action->Action);
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Takes the machine to a state. Every device is asked first, and only then
 * is any of them told, so that nothing is left half way.
 */
NTSTATUS
NTAPI
PopSetSystemPowerState(
    SYSTEM_POWER_STATE PowerState,
    POWER_ACTION PowerAction)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (PopSystemPowerDeviceNode == NULL) return STATUS_SUCCESS;

    Status = PopWalkDevices(PopSystemPowerDeviceNode,
                            IRP_MN_QUERY_POWER,
                            PowerState,
                            PowerAction);
    if (!NT_SUCCESS(Status)) return Status;

    return PopWalkDevices(PopSystemPowerDeviceNode,
                          IRP_MN_SET_POWER,
                          PowerState,
                          PowerAction);
}

/* The range of memory that must survive the machine being written out */
VOID
NTAPI
PoSetHiberRange(
    _In_opt_ PVOID HiberContext,
    _In_ ULONG Flags,
    _In_ PVOID StartPage,
    _In_ ULONG_PTR Length,
    _In_ ULONG PageTag)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(HiberContext);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(StartPage);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(PageTag);

    /* TODO: a driver's own range is not added to what is written out */
}

/* SETTINGS *******************************************************************/

static
PPOP_CACHED_SETTING
PopFindCachedSetting(
    _In_ LPCGUID Setting)
{
    ULONG Index;

    for (Index = 0; Index < PopCachedSettingCount; Index++)
    {
        if (IsEqualGUIDAligned(&PopCachedSettings[Index].Setting, Setting))
        {
            return &PopCachedSettings[Index];
        }
    }

    return NULL;
}

static
VOID
PopReleaseSettingValue(
    _In_ PPOP_SETTING_VALUE Value)
{
    LONG References = InterlockedDecrement(&Value->References);

    ASSERT(References >= 0);
    if (References == 0) ExFreePoolWithTag(Value, 'vPoP');
}

/* What a setting is worth on the power source in use, with a reference for the caller */
static
PPOP_SETTING_VALUE
PopReferenceCurrentValue(
    _In_ LPCGUID Setting)
{
    PPOP_CACHED_SETTING Cached;
    PPOP_SETTING_VALUE Value;
    LONG References;

    ASSERT(PopSettingLock.Owner == KeGetCurrentThread());

    Cached = PopFindCachedSetting(Setting);
    if (Cached == NULL || Cached->Value[PopPowerSource] == NULL) return NULL;

    Value = Cached->Value[PopPowerSource];
    References = InterlockedIncrement(&Value->References);
    ASSERT(References > 1);
    return Value;
}

static
VOID
PopFreeSettingWatcher(
    _In_ PPOP_SETTING_WATCHER Watcher)
{
    if (Watcher->Session != NULL)
        MmQuitNextSession(Watcher->Session);

    ExFreePoolWithTag(Watcher, 'cPoP');
}

/* A callback in session space runs attached to the session it was registered from, whoever changed the setting */
static
VOID
PopCallSettingWatcher(
    _In_ PPOP_SETTING_WATCHER Watcher,
    _In_ LPCGUID Setting,
    _In_reads_bytes_(Length) PVOID Value,
    _In_ ULONG Length)
{
    KAPC_STATE ApcState;

    if (Watcher->Session == NULL ||
        PsGetProcessSessionIdEx(PsGetCurrentProcess()) == Watcher->SessionId)
    {
        PopNoteDisplayCallback((PVOID)(ULONG_PTR)Watcher->Callback);
        Watcher->Callback(Setting, Value, Length, Watcher->Context);
        PopNoteDisplayCallback(NULL);
        return;
    }

    if (!NT_SUCCESS(MmAttachSession(Watcher->Session, &ApcState)))
        return;

    Watcher->Callback(Setting, Value, Length, Watcher->Context);
    MmDetachSession(Watcher->Session, &ApcState);
}

/* Callbacks run one at a time on a system worker, as on Windows 11, so one callback never waits for another. Called with the lock held */
static
VOID
PopTellSettingWatcher(
    _In_ PPOP_SETTING_WATCHER Watcher)
{
    ASSERT(PopSettingLock.Owner == KeGetCurrentThread());
    ASSERT(!Watcher->UnregisteredItself);

    if (!Watcher->Pending)
    {
        Watcher->Pending = TRUE;
        Watcher->Turn = ++PopSettingTurn;
        InsertTailList(&PopPendingWatchers, &Watcher->PendingEntry);
    }

    if (!PopSettingWorkQueued)
    {
        PopSettingWorkQueued = TRUE;
        ExQueueWorkItem(&PopSettingWork, DelayedWorkQueue);
    }
}

/* Tells everyone watching one setting that it changed. Called with the lock held */
static
VOID
PopNotifySettingWatchers(
    _In_ LPCGUID Setting)
{
    PPOP_SETTING_WATCHER Watcher;
    PLIST_ENTRY Entry;

    ASSERT(PopSettingLock.Owner == KeGetCurrentThread());

    for (Entry = PopSettingWatchers.Flink;
         Entry != &PopSettingWatchers;
         Entry = Entry->Flink)
    {
        Watcher = CONTAINING_RECORD(Entry, POP_SETTING_WATCHER, Entry);
        if (IsEqualGUIDAligned(&Watcher->Setting, Setting))
            PopTellSettingWatcher(Watcher);
    }
}

static
VOID
PopWakeSettingWaiters(VOID)
{
    PPOP_SETTING_WAITER Waiter;

    ASSERT(PopSettingLock.Owner == KeGetCurrentThread());

    while (!IsListEmpty(&PopSettingWaiters))
    {
        Waiter = CONTAINING_RECORD(RemoveHeadList(&PopSettingWaiters), POP_SETTING_WAITER, Entry);
        KeSetEvent(&Waiter->CallEnded, IO_NO_INCREMENT, FALSE);
    }
}

static
VOID
NTAPI
PopSettingWorker(
    _In_ PVOID Context)
{
    PPOP_SETTING_WATCHER Watcher;
    PPOP_SETTING_VALUE Value;
    PUCHAR Copy;

    UNREFERENCED_PARAMETER(Context);
    PAGED_CODE();

    KeAcquireGuardedMutex(&PopSettingLock);
    ASSERT(PopSettingWorkQueued);
    ASSERT(PopCalledWatcher == NULL);

    while (!IsListEmpty(&PopPendingWatchers))
    {
        Watcher = CONTAINING_RECORD(RemoveHeadList(&PopPendingWatchers), POP_SETTING_WATCHER, PendingEntry);
        ASSERT(Watcher->Pending);
        Watcher->Pending = FALSE;

        Value = PopReferenceCurrentValue(&Watcher->Setting);
        if (Value == NULL) continue;

        PopCalledWatcher = Watcher;
        PopCalledTurn = Watcher->Turn;
        PopSettingCaller = KeGetCurrentThread();
        PopWakeSettingWaiters();
        KeReleaseGuardedMutex(&PopSettingLock);

        /* A driver may write to what it gets. Only this worker uses the copy */
        Copy = Value->Data + ALIGN_UP_BY(Value->Length, 8);
        RtlCopyMemory(Copy, Value->Data, Value->Length);
        PopCallSettingWatcher(Watcher, &Watcher->Setting, Copy, Value->Length);
        PopReleaseSettingValue(Value);

        KeAcquireGuardedMutex(&PopSettingLock);
        ASSERT(PopCalledWatcher == Watcher);
        ASSERT(PopSettingCaller == KeGetCurrentThread());
        PopCalledWatcher = NULL;
        PopSettingCaller = NULL;

        if (Watcher->UnregisteredItself)
        {
            ASSERT(!Watcher->Pending);
            PopFreeSettingWatcher(Watcher);
        }
    }

    PopSettingWorkQueued = FALSE;
    PopWakeSettingWaiters();
    KeReleaseGuardedMutex(&PopSettingLock);
}

/* Lets go of the lock until the worker has ended a call */
static
VOID
PopWaitForSettingCall(VOID)
{
    POP_SETTING_WAITER Waiter;

    ASSERT(PopSettingLock.Owner == KeGetCurrentThread());
    ASSERT(PopSettingCaller != KeGetCurrentThread());
    ASSERT(PopSettingWorkQueued);

    KeInitializeEvent(&Waiter.CallEnded, NotificationEvent, FALSE);
    InsertTailList(&PopSettingWaiters, &Waiter.Entry);
    KeReleaseGuardedMutex(&PopSettingLock);
    KeWaitForSingleObject(&Waiter.CallEnded, Executive, KernelMode, FALSE, NULL);
    KeAcquireGuardedMutex(&PopSettingLock);
}

/* Returns when every change made so far has been told. Not for callbacks */
VOID
NTAPI
PopWaitForSettingCalls(VOID)
{
    ULONG64 Turn;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopSettingLock);
    Turn = PopSettingTurn;

    while ((PopCalledWatcher != NULL && PopCalledTurn <= Turn) ||
           (!IsListEmpty(&PopPendingWatchers) &&
            CONTAINING_RECORD(PopPendingWatchers.Flink, POP_SETTING_WATCHER, PendingEntry)->Turn <= Turn))
    {
        PopWaitForSettingCall();
    }

    KeReleaseGuardedMutex(&PopSettingLock);
}

static
PPOP_SETTING_VALUE
PopCreateSettingValue(
    _In_reads_bytes_(Length) PVOID Data,
    _In_ ULONG Length)
{
    PPOP_SETTING_VALUE Value;

    PAGED_CODE();

    if (Length > (MAXLONG - sizeof(POP_SETTING_VALUE)) / 2) return NULL;

    /* Values are read on the way back from sleep, before the paging disk */
    Value = ExAllocatePoolWithTag(NonPagedPool,
                                  FIELD_OFFSET(POP_SETTING_VALUE, Data) + ALIGN_UP_BY(Length, 8) + (SIZE_T)Length,
                                  'vPoP');
    if (Value == NULL) return NULL;

    Value->References = 1;
    Value->Length = Length;
    RtlCopyMemory(Value->Data, Data, Length);
    return Value;
}

/* Files a value with a reference of its own, unless the same one is there already */
static
NTSTATUS
PopStoreSettingValue(
    _In_ LPCGUID Setting,
    _In_ SYSTEM_POWER_CONDITION PowerCondition,
    _Inout_ PPOP_SETTING_VALUE New,
    _Out_ PBOOLEAN Changed)
{
    PPOP_CACHED_SETTING Cached;
    PPOP_SETTING_VALUE Old = NULL;
    LONG References;

    ASSERT(PopSettingLock.Owner == KeGetCurrentThread());

    *Changed = FALSE;

    Cached = PopFindCachedSetting(Setting);
    if (Cached != NULL) Old = Cached->Value[PowerCondition];
    if (Old != NULL && Old->Length == New->Length &&
        RtlCompareMemory(Old->Data, New->Data, New->Length) == New->Length)
    {
        return STATUS_SUCCESS;
    }

    if (Cached == NULL)
    {
        if (PopCachedSettingCount == POP_MAX_CACHED_POWER_SETTINGS)
            return STATUS_INSUFFICIENT_RESOURCES;

        Cached = &PopCachedSettings[PopCachedSettingCount++];
        RtlZeroMemory(Cached, sizeof(*Cached));
        Cached->Setting = *Setting;
    }

    References = InterlockedIncrement(&New->References);
    ASSERT(References > 1);
    Cached->Value[PowerCondition] = New;
    if (Old != NULL) PopReleaseSettingValue(Old);

    *Changed = TRUE;
    return STATUS_SUCCESS;
}

/*
 * Changing the power source changes what every setting is worth, so each
 * setting that has a value for the new source is told about again, whether or
 * not the two values differ.
 */
VOID
NTAPI
PopSetPowerSource(
    _In_ SYSTEM_POWER_CONDITION PowerSource)
{
    ULONG Condition, Index;
    BOOLEAN Changed, Tell = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    ASSERT(PowerSource == PoAc || PowerSource == PoDc);

    KeAcquireGuardedMutex(&PopSettingLock);

    /* The source in use is one value, whichever source it is filed under */
    for (Condition = PoAc; Condition <= PoDc; Condition++)
    {
        Status = PopStoreSettingValue(&GUID_ACDC_POWER_SOURCE,
                                      (SYSTEM_POWER_CONDITION)Condition,
                                      PopSourceValues[PowerSource],
                                      &Changed);
        ASSERT(NT_SUCCESS(Status));
        UNREFERENCED_PARAMETER(Status);
        if (Changed && Condition == (ULONG)PopPowerSource) Tell = TRUE;
    }

    if (PopPowerSource != PowerSource)
    {
        PopPowerSource = PowerSource;

        for (Index = 0; Index < PopCachedSettingCount; Index++)
            PopNotifySettingWatchers(&PopCachedSettings[Index].Setting);
    }
    else if (Tell)
    {
        /* A caller had stored another value */
        PopNotifySettingWatchers(&GUID_ACDC_POWER_SOURCE);
    }

    KeReleaseGuardedMutex(&PopSettingLock);
}

SYSTEM_POWER_CONDITION
NTAPI
PopQueryPowerSource(VOID)
{
    return ReadAcquire((volatile LONG *)&PopPowerSource);
}

NTSTATUS
NTAPI
PopSetPowerSettingValue(
    _In_ LPCGUID SettingGuid,
    _In_ SYSTEM_POWER_CONDITION PowerCondition,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength)
{
    PPOP_SETTING_VALUE New;
    BOOLEAN Changed;
    NTSTATUS Status;

    PAGED_CODE();

    if (PowerCondition >= PoConditionMaximum) return STATUS_INVALID_PARAMETER;
    if (ValueLength == 0) return STATUS_INVALID_PARAMETER;

    New = PopCreateSettingValue(Value, ValueLength);
    if (New == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    KeAcquireGuardedMutex(&PopSettingLock);
    Status = PopStoreSettingValue(SettingGuid, PowerCondition, New, &Changed);

    /* A value filed for the source not in use changes nothing anyone sees yet */
    if (NT_SUCCESS(Status) && Changed && PowerCondition == PopPowerSource)
        PopNotifySettingWatchers(SettingGuid);

    KeReleaseGuardedMutex(&PopSettingLock);
    PopReleaseSettingValue(New);
    return Status;
}

NTSTATUS
NTAPI
PoRegisterPowerSettingCallback(
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_ LPCGUID SettingGuid,
    _In_ PPOWER_SETTING_CALLBACK Callback,
    _In_opt_ PVOID Context,
    _Outptr_opt_ PVOID *Handle)
{
    PPOP_SETTING_WATCHER Watcher;

    PAGED_CODE();

    if (SettingGuid == NULL || Callback == NULL)
        return STATUS_INVALID_PARAMETER;

    Watcher = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Watcher), 'cPoP');
    if (Watcher == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Watcher->Setting = *SettingGuid;
    Watcher->Callback = Callback;
    Watcher->Context = Context;
    Watcher->DeviceObject = DeviceObject;
    Watcher->Session = NULL;
    Watcher->SessionId = 0;
    Watcher->Pending = FALSE;
    Watcher->UnregisteredItself = FALSE;

    if (MmIsSessionAddress((PVOID)Callback))
    {
        Watcher->SessionId = PsGetProcessSessionIdEx(PsGetCurrentProcess());
        Watcher->Session = MmGetSessionById(Watcher->SessionId);
        if (Watcher->Session == NULL)
        {
            ExFreePoolWithTag(Watcher, 'cPoP');
            return STATUS_INVALID_PARAMETER;
        }
    }

    if (Handle != NULL) *Handle = Watcher;

    KeAcquireGuardedMutex(&PopSettingLock);

    InsertTailList(&PopSettingWatchers, &Watcher->Entry);

    /* Whoever starts watching is told what the setting is worth */
    PopTellSettingWatcher(Watcher);
    KeReleaseGuardedMutex(&PopSettingLock);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PoUnregisterPowerSettingCallback(
    _Inout_ PVOID Handle)
{
    PPOP_SETTING_WATCHER Watcher = NULL;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    if (Handle == NULL) return STATUS_INVALID_PARAMETER;

    /* A handle is only what it says it is while its registration is still on the list */
    KeAcquireGuardedMutex(&PopSettingLock);

    for (Entry = PopSettingWatchers.Flink;
         Entry != &PopSettingWatchers;
         Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, POP_SETTING_WATCHER, Entry) == Handle)
        {
            Watcher = Handle;
            break;
        }
    }

    if (Watcher == NULL)
    {
        KeReleaseGuardedMutex(&PopSettingLock);
        return STATUS_INVALID_PARAMETER;
    }

    ASSERT(!Watcher->UnregisteredItself);
    RemoveEntryList(&Watcher->Entry);

    if (Watcher->Pending)
    {
        RemoveEntryList(&Watcher->PendingEntry);
        Watcher->Pending = FALSE;
    }

    if (PopCalledWatcher == Watcher && PopSettingCaller == KeGetCurrentThread())
    {
        /* The worker frees it when the callback has returned */
        Watcher->UnregisteredItself = TRUE;
    }
    else
    {
        /* The caller may free what the callback uses */
        while (PopCalledWatcher == Watcher)
            PopWaitForSettingCall();

        ASSERT(!Watcher->Pending);
        PopFreeSettingWatcher(Watcher);
    }

    KeReleaseGuardedMutex(&PopSettingLock);
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
PopReadPowerSetting(
    _In_ LPCGUID Setting,
    _Out_writes_bytes_(Length) PVOID Value,
    _In_ ULONG Length)
{
    PPOP_CACHED_SETTING Cached;
    PPOP_SETTING_VALUE Current;
    BOOLEAN Found = FALSE;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopSettingLock);

    Cached = PopFindCachedSetting(Setting);
    Current = (Cached != NULL) ? Cached->Value[PopPowerSource] : NULL;
    if (Current != NULL && Current->Length == Length)
    {
        RtlCopyMemory(Value, Current->Data, Length);
        Found = TRUE;
    }

    KeReleaseGuardedMutex(&PopSettingLock);
    return Found;
}

ULONG
NTAPI
PopGetVideoTimeout(VOID)
{
    ULONG Timeout;

    PAGED_CODE();

    if (!PopReadPowerSetting(&GUID_VIDEO_POWERDOWN_TIMEOUT, &Timeout, sizeof(Timeout))) Timeout = 0;

    return Timeout;
}

BOOLEAN
NTAPI
PopLockConsoleOnWake(VOID)
{
    ULONG Lock;

    PAGED_CODE();

    if (!PopReadPowerSetting(&GUID_LOCK_CONSOLE_ON_WAKE, &Lock, sizeof(Lock))) Lock = TRUE;

    return Lock != 0;
}

BOOLEAN
NTAPI
PopInitializeEventSupport(VOID)
{
    ULONG Preference = 50;
    ULONG LockConsole = 1;
    ULONG Condition;

    PAGED_CODE();

    InitializeListHead(&PopSettingWatchers);
    InitializeListHead(&PopPendingWatchers);
    InitializeListHead(&PopSettingWaiters);
    KeInitializeGuardedMutex(&PopSettingLock);
    ExInitializeWorkItem(&PopSettingWork, PopSettingWorker, NULL);

    /* Made once, so a change of the power source never fails for want of memory */
    for (Condition = PoAc; Condition <= PoDc; Condition++)
    {
        PopSourceValues[Condition] = PopCreateSettingValue(&Condition, sizeof(Condition));
        if (PopSourceValues[Condition] == NULL) return FALSE;
    }
    PopSetPowerSource(PopPowerSource);

    /* FIXME: the energy preference of the power plan in use is not sourced from Windows 11; the middle of the range stands in */
    for (Condition = PoAc; Condition <= PoDc; Condition++)
    {
        PopSetPowerSettingValue(&GUID_PROCESSOR_PERF_ENERGY_PERFORMANCE_PREFERENCE,
                                (SYSTEM_POWER_CONDITION)Condition,
                                &Preference,
                                sizeof(Preference));
        PopSetPowerSettingValue(&GUID_LOCK_CONSOLE_ON_WAKE,
                                (SYSTEM_POWER_CONDITION)Condition,
                                &LockConsole,
                                sizeof(LockConsole));
    }

    return TRUE;
}

/* What a processor does when it has nothing to do */
VOID
FASTCALL
PopIdle0(
    _In_ PPROCESSOR_POWER_STATE PowerState)
{
    UNREFERENCED_PARAMETER(PowerState);

    /* TODO: no deeper idle state is entered than the one the hal gives */
    HalProcessorIdle();
}

CODE_SEG("INIT")
VOID
NTAPI
PoInitializePrcb(
    _In_ PKPRCB Prcb)
{
    RtlZeroMemory(&Prcb->PowerState, sizeof(Prcb->PowerState));

    Prcb->PowerState.IdleFunction = PopIdle0;
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
PoInitSystem(
    _In_ ULONG BootPhase)
{
    PAGED_CODE();

    if (BootPhase == 0)
    {
        RtlZeroMemory(&PopCapabilities, sizeof(PopCapabilities));
        RtlZeroMemory(&PopAction, sizeof(PopAction));

        /* Every machine can be stopped, whatever else it can do */
        PopCapabilities.SystemS5 = TRUE;
        PopCapabilities.ThermalControl = FALSE;
        PopCapabilities.SystemBatteriesPresent = FALSE;

        PopInitializeDevicePower();
        PopInitializeVolumes();
        if (!PopInitializeEventSupport()) return FALSE;
        PopInitializeThermalRequests();
        PopInitializeEffectivePowerMode();
        if (!PopInitializePowerRequests()) return FALSE;
        PopInitShutdownList();

        return TRUE;
    }

    if (BootPhase == 1)
    {
        PopReadShutdownPolicy();
        PopInitializeStandby();
        PopHiberInitialize();
        PopInitializeSleepSupport();
        PopPpmInitialize();

        return TRUE;
    }

    if (BootPhase == 2)
    {
        /* The hibernation file goes on the boot volume, which the I/O system has only now brought up */
        if (KeLoaderBlock != NULL)
            PopHiberCaptureLoaderBlock(KeLoaderBlock);

        /* The boot drivers have registered their sleep states by now; without S4 this deletes an old file */
        PopHiberStart();

        PopInitializeButtons();
        PopInitializePowerSource();
        PopInitializeWakeAlarm();
        PopInitializeThermalZones();
        return TRUE;
    }

    return TRUE;
}

typedef struct _POP_POWER_ACTION_WORK
{
    WORK_QUEUE_ITEM WorkItem;
    POWER_ACTION SystemAction;
    SYSTEM_POWER_STATE MinSystemState;
    ULONG Flags;
} POP_POWER_ACTION_WORK, *PPOP_POWER_ACTION_WORK;

static
NTSTATUS
PopCheckSystemPowerAction(
    _In_ POWER_ACTION SystemAction,
    _In_ SYSTEM_POWER_STATE MinSystemState,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    if (SystemAction < PowerActionReserved ||
        SystemAction > PowerActionDisplayOff)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (MinSystemState < PowerSystemSleeping1 ||
        MinSystemState > PowerSystemShutdown)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (!SeSinglePrivilegeCheck(SeShutdownPrivilege, PreviousMode))
        return STATUS_PRIVILEGE_NOT_HELD;

    return STATUS_SUCCESS;
}

static
VOID
NTAPI
PopPowerActionWorker(
    _In_ PVOID Context)
{
    PPOP_POWER_ACTION_WORK Work = Context;
    NTSTATUS Status;

    PAGED_CODE();

    Status = NtSetSystemPowerState(Work->SystemAction, Work->MinSystemState, Work->Flags);
    if (!NT_SUCCESS(Status))
        DPRINT1("Power action %d failed: 0x%08lx\n", Work->SystemAction, Status);

    ExFreePoolWithTag(Work, 'aPoP');
}

/* The value the power source in use has for a setting, after a header: record size, a field left 0, data length */
/* FIXME: Windows returns a 36-byte record for a 4-byte value; only the data length (offset 8) and the data (offset 12) match */
static
NTSTATUS
PopQueryPowerSettingValue(
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    PPOP_SETTING_VALUE Value;
    NTSTATUS Status = STATUS_BUFFER_TOO_SMALL;
    GUID Setting;

    PAGED_CODE();

    if (Output == NULL || OutputLength == 0)
        return STATUS_INVALID_PARAMETER;
    if (Input == NULL || InputLength < sizeof(GUID))
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(&Setting, Input, sizeof(Setting));

    KeAcquireGuardedMutex(&PopSettingLock);
    Value = PopReferenceCurrentValue(&Setting);
    KeReleaseGuardedMutex(&PopSettingLock);
    if (Value == NULL)
        return STATUS_INVALID_PARAMETER;

    /* The output buffer is the caller's and may fault */
    _SEH2_TRY
    {
        if (OutputLength >= 3 * sizeof(ULONG) && OutputLength - 3 * sizeof(ULONG) >= Value->Length)
        {
            ((PULONG)Output)[0] = 3 * sizeof(ULONG) + Value->Length;
            ((PULONG)Output)[1] = 0;
            ((PULONG)Output)[2] = Value->Length;
            RtlCopyMemory((PUCHAR)Output + 3 * sizeof(ULONG), Value->Data, Value->Length);
            Status = STATUS_SUCCESS;
        }
    }
    _SEH2_FINALLY
    {
        PopReleaseSettingValue(Value);
    }
    _SEH2_END;

    return Status;
}

/* SYSTEM CALLS ***************************************************************/

/*
 * Takes the machine to the state the caller named, which it may do only if
 * it is trusted to stop the machine at all.
 */
NTSTATUS
NTAPI
NtSetSystemPowerState(
    _In_ POWER_ACTION SystemAction,
    _In_ SYSTEM_POWER_STATE MinSystemState,
    _In_ ULONG Flags)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = PopCheckSystemPowerAction(SystemAction, MinSystemState, ExGetPreviousMode());
    if (!NT_SUCCESS(Status)) return Status;

    if (SystemAction == PowerActionShutdown ||
        SystemAction == PowerActionShutdownReset ||
        SystemAction == PowerActionShutdownOff)
    {
        return PopShutdownSystem(SystemAction);
    }

    return PopSleepSystem(SystemAction, MinSystemState, Flags);
}

NTSTATUS
NTAPI
NtInitiatePowerAction(
    _In_ POWER_ACTION SystemAction,
    _In_ SYSTEM_POWER_STATE MinSystemState,
    _In_ ULONG Flags,
    _In_ BOOLEAN Asynchronous)
{
    PPOP_POWER_ACTION_WORK Work;
    NTSTATUS Status;

    PAGED_CODE();

    Status = PopCheckSystemPowerAction(SystemAction, MinSystemState, ExGetPreviousMode());
    if (!NT_SUCCESS(Status)) return Status;

    /* A shutdown that may ask first goes through the console session, so that its applications are asked */
    if ((SystemAction == PowerActionShutdown ||
         SystemAction == PowerActionShutdownReset ||
         SystemAction == PowerActionShutdownOff) &&
        (Flags & POWER_ACTION_QUERY_ALLOWED) &&
        PopTellConsoleSession(W32_POWER_EVENT,
                              (SystemAction == PowerActionShutdownReset ? W32_POWER_SHUTDOWN_RESTART : 0) |
                              ((Flags & POWER_ACTION_OVERRIDE_APPS) ? W32_POWER_SHUTDOWN_FORCE : 0),
                              W32_POWER_EVENT_SHUTDOWN))
    {
        return STATUS_SUCCESS;
    }

    if (!Asynchronous)
        return NtSetSystemPowerState(SystemAction, MinSystemState, Flags);

    Work = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Work), 'aPoP');
    if (Work == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Work->SystemAction = SystemAction;
    Work->MinSystemState = MinSystemState;
    Work->Flags = Flags;
    ExInitializeWorkItem(&Work->WorkItem, PopPowerActionWorker, Work);
    ExQueueWorkItem(&Work->WorkItem, DelayedWorkQueue);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtGetDevicePowerState(
    _In_ HANDLE Device,
    _In_ PDEVICE_POWER_STATE PowerState)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PDEVICE_OBJECT_POWER_EXTENSION Dope;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    DEVICE_POWER_STATE State;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(Device,
                                       0,
                                       IoFileObjectType,
                                       PreviousMode,
                                       (PVOID *)&FileObject,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    /* Only a device Plug and Play knows has a power state */
    Status = IoGetRelatedTargetDevice(FileObject, &DeviceObject);
    ObDereferenceObject(FileObject);
    if (!NT_SUCCESS(Status)) return STATUS_INVALID_DEVICE_REQUEST;

    Dope = DeviceObject->DeviceObjectExtension->Dope;
    State = (Dope != NULL) ? Dope->State : PowerDeviceD0;
    ObDereferenceObject(DeviceObject);

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForWrite(PowerState, sizeof(*PowerState), sizeof(ULONG));

        *PowerState = State;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

BOOLEAN
NTAPI
NtIsSystemResumeAutomatic(VOID)
{
    PAGED_CODE();

    /* TODO: how the machine last came back is not remembered */
    return FALSE;
}

NTSTATUS
NTAPI
NtRequestWakeupLatency(
    _In_ LATENCY_TIME Latency)
{
    PAGED_CODE();

    if (Latency != LT_DONT_CARE && Latency != LT_LOWEST_LATENCY)
        return STATUS_INVALID_PARAMETER;

    /* TODO: what a caller can wait for does not change how the machine idles */
    return STATUS_SUCCESS;
}

/*
 * What a thread asks the machine to keep on while it runs. The asking is
 * remembered on the thread, so that it goes when the thread does.
 */
NTSTATUS
NTAPI
NtSetThreadExecutionState(
    _In_ EXECUTION_STATE NewFlags,
    _Out_ PEXECUTION_STATE PreviousFlags)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PETHREAD Thread = PsGetCurrentThread();
    PVOID Asked = Thread->LegacyPowerObject;
    EXECUTION_STATE Was;
    EXECUTION_STATE Keep;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if ((NewFlags & ~(ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED |
                      ES_AWAYMODE_REQUIRED | ES_CONTINUOUS)) ||
        ((NewFlags & ES_AWAYMODE_REQUIRED) && !(NewFlags & ES_CONTINUOUS)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Was = PopQuerySystemState(Asked) | ES_CONTINUOUS;

    if (NewFlags & ES_CONTINUOUS)
    {
        Keep = NewFlags & ~ES_CONTINUOUS;
        if (Asked != NULL)
        {
            PoRegisterSystemState(Asked, Keep);
        }
        else if (Keep != 0)
        {
            Asked = PoRegisterSystemState(NULL, Keep);
            if (Asked == NULL) return STATUS_INSUFFICIENT_RESOURCES;
            Thread->LegacyPowerObject = Asked;
        }
    }
    else
    {
        /* An asking that is not to stand is counted once and forgotten */
        PoSetSystemState(NewFlags);
    }

    if (NewFlags & ES_DISPLAY_REQUIRED)
        PopNoteDisplayActivity(ES_DISPLAY_REQUIRED, !(NewFlags & ES_CONTINUOUS));

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForWrite(PreviousFlags, sizeof(*PreviousFlags), sizeof(ULONG));

        *PreviousFlags = Was;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/*
 * Answers what the machine can do about power, and takes what it is told to
 * do differently. Only what is asked for is answered.
 */
/*
 * Takes a setting a caller hands in. The value is copied out of the caller's
 * buffer before it is looked at.
 */
static
NTSTATUS
PopSetPowerSettingValueFromCaller(
    _In_reads_bytes_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PSET_POWER_SETTING_VALUE Setting = InputBuffer;
    SET_POWER_SETTING_VALUE Header;
    NTSTATUS Status;
    PVOID Value;

    if (InputBuffer == NULL ||
        InputBufferLength < FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data))
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlCopyMemory(&Header,
                  Setting,
                  FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data));

    if (Header.Version != POWER_SETTING_VALUE_VERSION)
    {
        return STATUS_UNKNOWN_REVISION;
    }

    if (Header.DataLength > MAXULONG - FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data))
    {
        return STATUS_INTEGER_OVERFLOW;
    }

    if (Header.DataLength == 0 ||
        Header.DataLength >
        InputBufferLength - FIELD_OFFSET(SET_POWER_SETTING_VALUE, Data))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Header.PowerCondition >= PoConditionMaximum)
    {
        return STATUS_INVALID_PARAMETER;
    }

    /* FIXME: Windows 11 refuses every value of a program, an administrator's too; powrprof still applies the plans in the calling program, so only large values and the power source are refused */
    if (PreviousMode != KernelMode &&
        (Header.DataLength > POP_MAX_PROGRAM_SETTING_LENGTH || IsEqualGUID(&Header.Guid, &GUID_ACDC_POWER_SOURCE)))
    {
        return STATUS_ACCESS_DENIED;
    }

    Value = ExAllocatePoolWithTag(PagedPool, Header.DataLength, 'vPoP');
    if (Value == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        RtlCopyMemory(Value, Setting->Data, Header.DataLength);

        Status = PopSetPowerSettingValue(&Header.Guid,
                                         Header.PowerCondition,
                                         Value,
                                         Header.DataLength);
    }
    _SEH2_FINALLY
    {
        ExFreePoolWithTag(Value, 'vPoP');
    }
    _SEH2_END;

    return Status;
}

static
ULONG
PopQueryIdleness(VOID)
{
    ULONG64 Now;
    ULONG64 Elapsed;
    ULONG64 Idle;
    ULONG64 IdleTicks = 0;
    ULONG Index;
    ULONG Idleness;

    KeEnterCriticalRegion();
    ExAcquirePushLockExclusive(&PopIdlenessLock);

    Now = KeQueryInterruptTime();
    /* A sample of a few clock ticks would only measure the tick: a caller that comes back sooner gets the previous figure */
    if (Now - PopIdlenessTime >= 10ULL * KeMaximumIncrement)
    {
        for (Index = 0; Index < KeProcessorCount; Index++)
        {
            KiRefreshProcessorRunTime(KiProcessorBlock[Index]);
            IdleTicks += KiProcessorBlock[Index]->IdleThread->KernelTime;
        }

        Elapsed = (Now - PopIdlenessTime) * KeProcessorCount;
        Idle = (IdleTicks - PopIdlenessIdleTicks) * KeMaximumIncrement;
        PopIdleness = (ULONG)(min(Idle, Elapsed) * 100 / Elapsed);
        PopIdlenessTime = Now;
        PopIdlenessIdleTicks = IdleTicks;
    }
    Idleness = PopIdleness;

    ExReleasePushLockExclusive(&PopIdlenessLock);
    KeLeaveCriticalRegion();

    return Idleness;
}

static
NTSTATUS
PopQuerySystemPowerInformation(
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    SYSTEM_POWER_INFORMATION Information;

    if (InputBufferLength != 0) return STATUS_INVALID_PARAMETER;
    if (OutputBufferLength < sizeof(Information)) return STATUS_BUFFER_TOO_SMALL;

    /* No system idle timer is armed, so there is no threshold and no time left on it */
    RtlZeroMemory(&Information, sizeof(Information));
    Information.Idleness = PopQueryIdleness();
    Information.CoolingMode = PopQuerySystemCoolingMode();

    RtlCopyMemory(OutputBuffer, &Information, sizeof(Information));
    return STATUS_SUCCESS;
}

static
NTSTATUS
PopQueryProcessorInformation(
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    PPROCESSOR_POWER_INFORMATION Output = OutputBuffer;
    PROCESSOR_POWER_INFORMATION Processor;
    ULONG Count = (ULONG)KeNumberProcessors;
    ULONG LimitPercent;
    ULONG Index;

    if (InputBufferLength != 0) return STATUS_INVALID_PARAMETER;
    if (OutputBufferLength / sizeof(Processor) < Count) return STATUS_BUFFER_TOO_SMALL;

    for (Index = 0; Index < Count; Index++)
    {
        PKPRCB Prcb = KiProcessorBlock[Index];
        KAFFINITY OldAffinity;

        OldAffinity = KeSetSystemAffinityThreadEx((KAFFINITY)1 << Index);
        Processor.CurrentMhz = KiQueryEffectiveProcessorMhz(Index);
        KeRevertToUserAffinityThreadEx(OldAffinity);

        PopPpmQueryProcessorInformation(Index, &Processor.MaxIdleState, &Processor.CurrentIdleState, &LimitPercent);
        Processor.Number = Prcb->Number;
        Processor.MaxMhz = Prcb->MHz;
        Processor.MhzLimit = (ULONG)(((ULONGLONG)Prcb->MHz * LimitPercent) / 100);

        RtlCopyMemory(&Output[Index], &Processor, sizeof(Processor));
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
PopBatteryIoControl(
    _In_ HANDLE Battery,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ZwDeviceIoControlFile(Battery, NULL, NULL, NULL, &IoStatus, IoControlCode,
                                   Input, InputLength, Output, OutputLength);
    ASSERT(Status != STATUS_PENDING);
    if (NT_SUCCESS(Status) && IoStatus.Information < OutputLength)
        Status = STATUS_INFO_LENGTH_MISMATCH;
    return Status;
}

typedef struct _POP_BATTERY_SAMPLE
{
    BATTERY_INFORMATION Information;
    BATTERY_STATUS Status;
    ULONG EstimatedTime;
} POP_BATTERY_SAMPLE, *PPOP_BATTERY_SAMPLE;

static
BOOLEAN
PopReadBattery(
    _In_ PUNICODE_STRING Name,
    _Out_ PPOP_BATTERY_SAMPLE Sample)
{
    OBJECT_ATTRIBUTES Attributes;
    BATTERY_QUERY_INFORMATION Query;
    BATTERY_WAIT_STATUS Wait;
    IO_STATUS_BLOCK IoStatus;
    ULONG Timeout = 0, Tag = BATTERY_TAG_INVALID;
    BOOLEAN Read = FALSE;
    HANDLE Battery;

    PAGED_CODE();

    RtlZeroMemory(Sample, sizeof(*Sample));
    InitializeObjectAttributes(&Attributes, Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenFile(&Battery, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &IoStatus,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT)))
    {
        return FALSE;
    }

    if (NT_SUCCESS(PopBatteryIoControl(Battery, IOCTL_BATTERY_QUERY_TAG, &Timeout, sizeof(Timeout),
                                       &Tag, sizeof(Tag))) &&
        Tag != BATTERY_TAG_INVALID)
    {
        Query.BatteryTag = Tag;
        Query.InformationLevel = BatteryInformation;
        Query.AtRate = 0;
        RtlZeroMemory(&Wait, sizeof(Wait));
        Wait.BatteryTag = Tag;
        if (NT_SUCCESS(PopBatteryIoControl(Battery, IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query),
                                           &Sample->Information, sizeof(Sample->Information))) &&
            NT_SUCCESS(PopBatteryIoControl(Battery, IOCTL_BATTERY_QUERY_STATUS, &Wait, sizeof(Wait),
                                           &Sample->Status, sizeof(Sample->Status))))
        {
            Query.InformationLevel = BatteryEstimatedTime;
            if (!NT_SUCCESS(PopBatteryIoControl(Battery, IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query),
                                                &Sample->EstimatedTime, sizeof(Sample->EstimatedTime))))
            {
                Sample->EstimatedTime = BATTERY_UNKNOWN_TIME;
            }
            Read = TRUE;
        }
    }

    ZwClose(Battery);
    return Read;
}

VOID
PopQueryBatteryState(
    _Inout_ PSYSTEM_BATTERY_STATE State)
{
    POP_BATTERY_SAMPLE Sample;
    UNICODE_STRING Name;
    PWSTR Links = NULL;
    PWSTR Link;
    ULONG Batteries = 0;
    ULONG EstimatedTime = BATTERY_UNKNOWN_TIME;
    LONG Rate = 0;
    BOOLEAN RateKnown = TRUE;
    BOOLEAN AcOnLine = FALSE;

    PAGED_CODE();

    if (!NT_SUCCESS(IoGetDeviceInterfaces(&GUID_DEVICE_BATTERY, NULL, 0, &Links)))
        return;

    for (Link = Links; *Link != UNICODE_NULL; Link += wcslen(Link) + 1)
    {
        RtlInitUnicodeString(&Name, Link);
        if (!PopReadBattery(&Name, &Sample) ||
            !(Sample.Information.Capabilities & BATTERY_SYSTEM_BATTERY))
        {
            continue;
        }

        Batteries++;
        AcOnLine |= (Sample.Status.PowerState & BATTERY_POWER_ON_LINE) != 0;
        State->Charging |= (Sample.Status.PowerState & BATTERY_CHARGING) != 0;
        State->Discharging |= (Sample.Status.PowerState & BATTERY_DISCHARGING) != 0;
        if (Sample.Information.FullChargedCapacity != BATTERY_UNKNOWN_CAPACITY)
            State->MaxCapacity += Sample.Information.FullChargedCapacity;
        if (Sample.Status.Capacity != BATTERY_UNKNOWN_CAPACITY)
            State->RemainingCapacity += Sample.Status.Capacity;
        if ((ULONG)Sample.Status.Rate == BATTERY_UNKNOWN_RATE)
            RateKnown = FALSE;
        else
            Rate += Sample.Status.Rate;
        State->DefaultAlert1 += Sample.Information.DefaultAlert1;
        State->DefaultAlert2 += Sample.Information.DefaultAlert2;
        EstimatedTime = Sample.EstimatedTime;
    }

    ExFreePool(Links);
    if (Batteries == 0)
        return;

    State->BatteryPresent = TRUE;
    State->AcOnLine = AcOnLine;
    State->Rate = RateKnown ? (ULONG)Rate : BATTERY_UNKNOWN_RATE;
    if (Batteries > 1)
    {
        EstimatedTime = (State->Discharging && RateKnown && Rate < 0)
                            ? (ULONG)min((ULONGLONG)State->RemainingCapacity * 3600 / (ULONG)-Rate, (ULONGLONG)MAXULONG - 1)
                            : BATTERY_UNKNOWN_TIME;
    }
    State->EstimatedTime = EstimatedTime;
}

static
NTSTATUS
PopInitializeSessionPower(
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_opt_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    PPOP_SESSION_POWER_INIT Reply = OutputBuffer;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
        return STATUS_ACCESS_DENIED;

    if ((InputBuffer != NULL) || (InputBufferLength != 0) ||
        (Reply == NULL) || (OutputBufferLength != sizeof(*Reply)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Reply->NoMoreInput = &PopNoMoreInput;
    Reply->HiberBootForceMonitorOff = &PopHiberBootForceMonitorOff;
    /* FIXME: the session's power state is handed over as it stands at boot; nothing keeps it current */
    RtlCopyMemory(Reply->State, PopSessionPowerBootState, sizeof(Reply->State));
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtPowerInformation(
    _In_ POWER_INFORMATION_LEVEL PowerInformationLevel,
    _In_reads_bytes_opt_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_opt_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    SYSTEM_POWER_CAPABILITIES Capabilities;
    SYSTEM_BATTERY_STATE BatteryState;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (((PowerInformationLevel == SystemPowerInformation) &&
         ((OutputBuffer == NULL) || (OutputBufferLength == 0))) ||
        ((PowerInformationLevel == ProcessorInformation) && (OutputBuffer == NULL)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            if (InputBufferLength != 0)
                ProbeForRead(InputBuffer,
                             InputBufferLength,
                             (PowerInformationLevel == SystemReserveHiberFile) ?
                                 TYPE_ALIGNMENT(BOOLEAN) : sizeof(ULONG));
            if (OutputBufferLength != 0)
                ProbeForWrite(OutputBuffer,
                              OutputBufferLength,
                              (PowerInformationLevel == PlatformInformation) ?
                                  TYPE_ALIGNMENT(POWER_PLATFORM_INFORMATION) : sizeof(ULONG));
        }

        switch (PowerInformationLevel)
        {
            case SystemPowerCapabilities:
                if (OutputBufferLength < sizeof(Capabilities))
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                    break;
                }

                RtlCopyMemory(OutputBuffer,
                              &PopCapabilities,
                              sizeof(PopCapabilities));
                break;

            case SystemBatteryState:
                if (OutputBufferLength < sizeof(BatteryState))
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                    break;
                }

                RtlZeroMemory(&BatteryState, sizeof(BatteryState));
                BatteryState.AcOnLine = (BOOLEAN)(PopPowerSource == PoAc);
                PopQueryBatteryState(&BatteryState);
                RtlCopyMemory(OutputBuffer, &BatteryState, sizeof(BatteryState));
                break;

            case SetPowerSettingValue:
                Status = PopSetPowerSettingValueFromCaller(InputBuffer,
                                                          InputBufferLength,
                                                          PreviousMode);
                break;

            case SystemPowerInformation:
                Status = PopQuerySystemPowerInformation(InputBufferLength,
                                                        OutputBuffer,
                                                        OutputBufferLength);
                break;

            case ProcessorInformation:
                Status = PopQueryProcessorInformation(InputBufferLength,
                                                      OutputBuffer,
                                                      OutputBufferLength);
                break;

            case PowerRequestCreate:
                Status = PopCreatePowerRequest(InputBuffer,
                                               InputBufferLength,
                                               OutputBuffer,
                                               OutputBufferLength);
                break;

            case PowerRequestAction:
                if (OutputBuffer != NULL || OutputBufferLength != 0)
                    Status = STATUS_INVALID_PARAMETER;
                else
                    Status = PopActOnPowerRequest(InputBuffer, InputBufferLength);
                break;

            case SystemExecutionState:
                if (OutputBufferLength < sizeof(EXECUTION_STATE))
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                    break;
                }

                *(PEXECUTION_STATE)OutputBuffer = PopQueryKeptOnState();
                break;

            case SystemVideoState:
                if ((InputBuffer != NULL) || (InputBufferLength != 0) || (OutputBuffer == NULL))
                {
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }

                if (OutputBufferLength < sizeof(ULONG))
                {
                    Status = STATUS_BUFFER_TOO_SMALL;
                    break;
                }

                /* FIXME: the video is reported as on, whatever the console display does */
                *(PULONG)OutputBuffer = 1;
                break;

            case SessionPowerInit:
                Status = PopInitializeSessionPower(PreviousMode,
                                                   InputBuffer,
                                                   InputBufferLength,
                                                   OutputBuffer,
                                                   OutputBufferLength);
                break;

            case SessionDisplayState:
                Status = PopSetSessionDisplayState(PreviousMode,
                                                   InputBuffer,
                                                   InputBufferLength);
                break;

            case PlatformInformation:
                Status = PopQueryPlatformInformation(InputBuffer,
                                                     InputBufferLength,
                                                     OutputBuffer,
                                                     OutputBufferLength);
                break;

            case ProcessorStateHandler2:
                /* TODO: what a kernel caller registers through this level is not sourced */
                Status = (PreviousMode != KernelMode) ? STATUS_ACCESS_DENIED : STATUS_NOT_IMPLEMENTED;
                break;

            case PowerInformationInternal:
                /* TODO: the requests Windows 11 serves through this level are not sourced; the processor driver registers through it */
                if (PreviousMode != KernelMode)
                    Status = STATUS_NOT_IMPLEMENTED;
                else if ((InputBuffer == NULL) || (OutputBuffer != NULL) || (OutputBufferLength != 0))
                    Status = STATUS_INVALID_PARAMETER;
                else
                    Status = PopPpmProcessorRequest(InputBuffer, InputBufferLength);
                break;

            case SystemPowerStateHandler:
                Status = PopSetPowerStateHandler(PreviousMode,
                                                 InputBuffer,
                                                 InputBufferLength,
                                                 OutputBuffer,
                                                 OutputBufferLength);
                break;

            case SystemPowerStateLogging:
                Status = PopQuerySleepLogging(InputBuffer,
                                              OutputBuffer,
                                              OutputBufferLength);
                break;

            case SystemPowerLoggingEntry:
                /* TODO: what a kernel caller writes through this level is not sourced */
                Status = (PreviousMode != KernelMode) ? STATUS_ACCESS_DENIED : STATUS_NOT_IMPLEMENTED;
                break;

            case SystemReserveHiberFile:
                Status = PopReserveHiberFileFromCaller(PreviousMode,
                                                       InputBuffer,
                                                       InputBufferLength,
                                                       OutputBuffer,
                                                       OutputBufferLength);
                break;

            case GetPowerSettingValue:
                Status = PopQueryPowerSettingValue(InputBuffer, InputBufferLength, OutputBuffer, OutputBufferLength);
                break;

            case LastSleepTime:
            case LastWakeTime:
                Status = PopQuerySleepTime(PowerInformationLevel,
                                           InputBuffer,
                                           OutputBuffer,
                                           OutputBufferLength);
                break;

            default:
                /* TODO: the remaining levels are not answered for */
                Status = STATUS_NOT_IMPLEMENTED;
                break;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}
