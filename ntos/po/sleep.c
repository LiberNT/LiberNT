/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     System sleep states
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/kdlink.h>
#include <initguid.h>
#include <libernt/drivers/acpitime.h>
#define NDEBUG
#include <debug.h>

typedef struct _POP_ALARM
{
    ULONGLONG Deadline;
    LONG Generation;
    BOOLEAN Check, Rtc;
    PDEVICE_OBJECT Device;
    PFILE_OBJECT File;
    PIRP Wait;
    KEVENT Done;
    ULONG Count, Programmed;
} POP_ALARM, *PPOP_ALARM;

typedef struct _POP_SLEEP_CALL
{
    POWER_STATE_HANDLER Handler;
    PENTER_STATE_SYSTEM_HANDLER SystemHandler;
    PVOID SystemContext;
    POP_ALARM Alarm;
    volatile LONG Ready;
    LONG NumberProcessors;
    volatile LONG Number;
    NTSTATUS Status;
} POP_SLEEP_CALL, *PPOP_SLEEP_CALL;

typedef struct _POP_SLEEP_TRAVERSE
{
    SYSTEM_POWER_STATE SystemState;
    POWER_ACTION PowerAction;
    SYSTEM_POWER_STATE_CONTEXT StateContext;
    PDEVICE_OBJECT PowerDevice;
    PLIST_ENTRY Devices;
    struct _POP_SLEEP_IRP_CONTEXT *PowerOff;
    ULONG Skip;
    ULONG Level;
    UCHAR MinorFunction;
    NTSTATUS Status;
    volatile LONG Pending;
    KEVENT Event;
} POP_SLEEP_TRAVERSE, *PPOP_SLEEP_TRAVERSE;

typedef struct _POP_SLEEP_IRP_CONTEXT
{
    LIST_ENTRY Link;
    struct _POP_SLEEP_IRP_CONTEXT *Parent;
    PPOP_SLEEP_TRAVERSE Traverse;
    PIRP Irp;
    ULONG Level;
    BOOLEAN Pageable;
    PDEVICE_NODE DeviceNode;
    PDEVICE_OBJECT PhysicalDeviceObject;
    PDEVICE_OBJECT TopDeviceObject;
} POP_SLEEP_IRP_CONTEXT, *PPOP_SLEEP_IRP_CONTEXT;

typedef struct _POP_SLEEP_DISABLE
{
    LIST_ENTRY Link;
    SYSTEM_POWER_STATE_DISABLE_REASON Reason;
    ULONG Information[2];
} POP_SLEEP_DISABLE, *PPOP_SLEEP_DISABLE;

#define POP_SLEEP_TAG 'lSoP'

static POWER_STATE_HANDLER PopStateHandlers[PowerStateMaximum];
static KGUARDED_MUTEX PopStateHandlerLock;
static LIST_ENTRY PopSleepDisableList;
static POP_SLEEP_DISABLE PopAoAcDisable;
volatile LONG64 PopLastSleepTime;
volatile LONG64 PopLastWakeTime;
PKWIN32_POWERSTATE_CALLOUT PopStateCallout;

static PVOID PopAlarmNotification;

BOOLEAN
NTAPI
PopWakeTimerSupported(VOID)
{
    BOOLEAN Supported;

    PAGED_CODE();
    KeAcquireGuardedMutex(&PopStateHandlerLock);
    Supported = PopCapabilities.WakeAlarmPresent || PopCapabilities.RtcWake != PowerSystemUnspecified;
    KeReleaseGuardedMutex(&PopStateHandlerLock);
    return Supported;
}

static NTSTATUS
PopAlarmControl(PPOP_ALARM Alarm, ULONG Code, PVOID Input, ULONG InLength, PVOID Output, ULONG OutLength)
{
    KEVENT Done;
    IO_STATUS_BLOCK Result = {0};
    PIRP Irp;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Alarm->File != NULL);
    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(Code, Alarm->Device, Input, InLength, Output, OutLength, FALSE, &Done, &Result);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->FileObject = Alarm->File;
    Status = IoCallDriver(Alarm->Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        Status = Result.Status;
    }
    if (NT_SUCCESS(Status) && Result.Information < OutLength)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    return Status;
}

static NTSTATUS
PopOpenAlarm(PPOP_ALARM Alarm, SYSTEM_POWER_STATE State)
{
    ACPITIME_DEVICE_INFORMATION Info;
    UNICODE_STRING Name;
    PWSTR Links, Link;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = IoGetDeviceInterfaces(&GUID_DEVINTERFACE_REACTOS_ACPITIME, NULL, 0, &Links);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = STATUS_NOT_SUPPORTED;
    for (Link = Links; *Link; Link += Name.Length / sizeof(WCHAR) + 1)
    {
        RtlInitUnicodeString(&Name, Link);
        Status = IoGetDeviceObjectPointer(&Name, FILE_READ_DATA | FILE_WRITE_DATA, &Alarm->File, &Alarm->Device);
        if (!NT_SUCCESS(Status))
            continue;
        Status = PopAlarmControl(Alarm, IOCTL_ACPITIME_QUERY_INFORMATION, NULL, 0, &Info, sizeof(Info));
        if (NT_SUCCESS(Status))
        {
            if (Info.Version == ACPITIME_DRIVER_INTERFACE_VERSION && (Info.Capabilities & ACPITIME_CAP_AC_WAKE) &&
                (State != PowerSystemHibernate || ((Info.Capabilities & ACPITIME_CAP_S4_AC_WAKE) &&
                 (!(Info.Capabilities & ACPITIME_CAP_DC_WAKE) || (Info.Capabilities & ACPITIME_CAP_S4_DC_WAKE)))))
            {
                Alarm->Count = (Info.Capabilities & ACPITIME_CAP_DC_WAKE) ? 2 : 1;
                break;
            }
            Status = STATUS_NOT_SUPPORTED;
        }
        ObDereferenceObject(Alarm->File);
        Alarm->File = NULL;
    }
    ExFreePool(Links);
    return Status;
}

static NTSTATUS NTAPI
PopAlarmChange(PVOID Notification, PVOID Context)
{
    POP_ALARM Alarm = {0};
    BOOLEAN Present;

    PAGED_CODE();
    Present = NT_SUCCESS(PopOpenAlarm(&Alarm, PowerSystemSleeping3));
    if (Present)
        ObDereferenceObject(Alarm.File);
    KeAcquireGuardedMutex(&PopStateHandlerLock);
    PopCapabilities.WakeAlarmPresent = Present;
    KeReleaseGuardedMutex(&PopStateHandlerLock);
    return STATUS_SUCCESS;
}

VOID
NTAPI
PopInitializeWakeAlarm(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&GUID_DEVINTERFACE_REACTOS_ACPITIME,
                                            IopRootDriverObject, PopAlarmChange, NULL, &PopAlarmNotification);
    if (!NT_SUCCESS(Status))
        DPRINT1("Cannot watch wake alarms: 0x%08lx\n", Status);
}

static NTSTATUS NTAPI
PopAlarmComplete(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS
PopDisarmAlarm(PPOP_ALARM Alarm)
{
    ACPITIME_TIMER_SET Set = {0, ACPITIME_TIMER_DISABLED, ACPITIME_TIMER_DISABLED};
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Alarm->Rtc)
    {
        ASSERT(!Alarm->File);
        HalSetWakeEnable(FALSE);
        Alarm->Rtc = FALSE;
    }
    ASSERT(Alarm->Programmed <= Alarm->Count);
    if (!Alarm->File)
        return STATUS_SUCCESS;
    while (Alarm->Programmed)
    {
        Set.Timer = --Alarm->Programmed;
        if (!NT_SUCCESS(PopAlarmControl(Alarm, IOCTL_ACPITIME_SET_TIMER, &Set, sizeof(Set), NULL, 0)))
        {
            DPRINT1("Cannot disable ACPI alarm %lu\n", Set.Timer);
            Status = STATUS_IO_DEVICE_ERROR;
        }
        if (!NT_SUCCESS(PopAlarmControl(Alarm, IOCTL_ACPITIME_CLEAR_STATUS, &Set.Timer, sizeof(Set.Timer), NULL, 0)))
        {
            DPRINT1("Cannot clear ACPI alarm %lu\n", Set.Timer);
            Status = STATUS_IO_DEVICE_ERROR;
        }
    }
    if (Alarm->Wait)
    {
        if (!KeReadStateEvent(&Alarm->Done))
            IoCancelIrp(Alarm->Wait);
        KeWaitForSingleObject(&Alarm->Done, Executive, KernelMode, FALSE, NULL);
        IoFreeIrp(Alarm->Wait);
        Alarm->Wait = NULL;
    }
    ObDereferenceObject(Alarm->File);
    Alarm->File = NULL;
    return Status;
}

static NTSTATUS
PopArmDeviceAlarm(PPOP_ALARM Alarm, SYSTEM_POWER_STATE State)
{
    ACPITIME_TIMER_SET Set = {0};
    ACPITIME_TIMER_INFORMATION Read;
    PIO_STACK_LOCATION Stack;
    ULONGLONG Now, Seconds;
    NTSTATUS Status;

    ASSERT(Alarm->Deadline != 0);
    ASSERT(!Alarm->Wait);
    Status = PopOpenAlarm(Alarm, State);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Alarm->Device != NULL);
    Alarm->Wait = IoAllocateIrp(Alarm->Device->StackSize, FALSE);
    if (!Alarm->Wait)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&Alarm->Done, NotificationEvent, FALSE);
    Alarm->Wait->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Alarm->Wait);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_WAIT_WAKE;
    Stack->Parameters.WaitWake.PowerState = State;
    IoSetCompletionRoutine(Alarm->Wait, PopAlarmComplete, &Alarm->Done, TRUE, TRUE, TRUE);
    Status = PoCallDriver(Alarm->Device, Alarm->Wait);
    if (Status != STATUS_PENDING)
        return NT_SUCCESS(Status) ? STATUS_CANCELLED : Status;

    ASSERT(Alarm->Count == 1 || Alarm->Count == 2);
    for (Set.Timer = 0; Set.Timer < Alarm->Count; ++Set.Timer)
    {
        Status = PopAlarmControl(Alarm, IOCTL_ACPITIME_CLEAR_STATUS, &Set.Timer, sizeof(Set.Timer), NULL, 0);
        if (!NT_SUCCESS(Status))
            return Status;
        Now = KeQueryInterruptTime();
        if (Alarm->Deadline <= Now)
            return STATUS_CANCELLED;
        Seconds = (Alarm->Deadline - Now - 1) / 10000000 + 1;
        if (Seconds >= ACPITIME_TIMER_DISABLED)
            return STATUS_INTEGER_OVERFLOW;
        Set.Value = (ULONG)Seconds;
        ++Alarm->Programmed;
        Status = PopAlarmControl(Alarm, IOCTL_ACPITIME_SET_TIMER, &Set, sizeof(Set), NULL, 0);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = PopAlarmControl(Alarm, IOCTL_ACPITIME_GET_TIMER, &Set.Timer, sizeof(Set.Timer), &Read, sizeof(Read));
        if (!NT_SUCCESS(Status))
            return Status;
        if (Read.Timer != Set.Timer || !Read.Value || Read.Value > Set.Value || Read.Policy != Set.Policy || (Read.Status & 1))
            return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    return STATUS_SUCCESS;
}

static BOOLEAN
PopAlarmValid(PPOP_ALARM Alarm)
{
    ULONG64 Counter;

    return !Alarm->Check ||
           (!ExWakeTimersChanged(Alarm->Generation) &&
            (!Alarm->Deadline || Alarm->Deadline > KeQueryInterruptTimePrecise(&Counter)) &&
            (!Alarm->Wait || !KeReadStateEvent(&Alarm->Done)));
}

static BOOLEAN
PopSnapshotAlarm(PPOP_ALARM Alarm)
{
    ULONG Policy;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (PopReadPowerSetting(&GUID_ALLOW_RTC_WAKE, &Policy, sizeof(Policy)) && Policy != 1)
        return TRUE;
    Alarm->Check = TRUE;
    return !ExQueryWakeTimer(&Alarm->Deadline, &Alarm->Generation) || Alarm->Deadline > KeQueryInterruptTime();
}

static BOOLEAN
PopCheckAlarm(PPOP_ALARM Alarm)
{
    ULONGLONG Deadline;
    LONG Generation;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Alarm->Check)
        return TRUE;
    ExQueryWakeTimer(&Deadline, &Generation);
    return Deadline == Alarm->Deadline && Generation == Alarm->Generation && PopAlarmValid(Alarm);
}

static NTSTATUS
PopArmAlarm(PPOP_ALARM Alarm, SYSTEM_POWER_STATE State, BOOLEAN Rtc)
{
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    BOOLEAN Present;

    if (!PopCheckAlarm(Alarm))
        return STATUS_CANCELLED;
    if (!Alarm->Deadline)
        return STATUS_SUCCESS;
    KeAcquireGuardedMutex(&PopStateHandlerLock);
    Present = PopCapabilities.WakeAlarmPresent;
    KeReleaseGuardedMutex(&PopStateHandlerLock);
    if (Present)
    {
        Status = PopArmDeviceAlarm(Alarm, State);
        if (NT_SUCCESS(Status))
            return STATUS_SUCCESS;
        DPRINT1("ACPI wake alarm refused S%u: 0x%08lx\n", State - PowerSystemWorking, Status);
        if (!NT_SUCCESS(PopDisarmAlarm(Alarm)))
            return STATUS_IO_DEVICE_ERROR;
        if (!PopAlarmValid(Alarm) || Status == STATUS_CANCELLED)
            return STATUS_CANCELLED;
    }
    if (!Rtc)
        return Status;

    Alarm->Rtc = TRUE;
    HalSetWakeAlarm(Alarm->Deadline, Alarm->Deadline);
    HalSetWakeEnable(TRUE);
    return STATUS_SUCCESS;
}

static
VOID
PopSetAffectedStates(
    _Out_ PSYSTEM_POWER_STATE_DISABLE_REASON Reason,
    _In_ ULONG SleepMask)
{
    Reason->AffectedState[PoDisabledStateSleeping1] = (SleepMask & PO_REASON_STATE_S1) != 0;
    Reason->AffectedState[PoDisabledStateSleeping2] = (SleepMask & PO_REASON_STATE_S2) != 0;
    Reason->AffectedState[PoDisabledStateSleeping3] = (SleepMask & PO_REASON_STATE_S3) != 0;
    Reason->AffectedState[PoDisabledStateSleeping4] = (SleepMask & PO_REASON_STATE_S4) != 0;
    Reason->AffectedState[PoDisabledStateSleeping0Idle] = (SleepMask & PO_REASON_STATE_S0IDLE) != 0;
    Reason->AffectedState[PoDisabledStateSleeping4Firmware] = (SleepMask & PO_REASON_STATE_S4FIRM) != 0;
}

static
VOID
PopUpdateSleepCapabilities(VOID)
{
    BOOLEAN Disabled[POWER_STATE_DISABLED_TYPE_MAX] = {FALSE};
    PPOP_SLEEP_DISABLE Disable;
    PLIST_ENTRY Entry;
    ULONG i;

    for (Entry = PopSleepDisableList.Flink; Entry != &PopSleepDisableList; Entry = Entry->Flink)
    {
        Disable = CONTAINING_RECORD(Entry, POP_SLEEP_DISABLE, Link);
        for (i = 0; i < POWER_STATE_DISABLED_TYPE_MAX; i++)
            Disabled[i] |= Disable->Reason.AffectedState[i];
    }

    PopCapabilities.SystemS1 = PopStateHandlers[PowerStateSleeping1].Handler != NULL &&
                               !Disabled[PoDisabledStateSleeping1];
    PopCapabilities.SystemS2 = PopStateHandlers[PowerStateSleeping2].Handler != NULL &&
                               !Disabled[PoDisabledStateSleeping2];
    PopCapabilities.SystemS3 = PopStateHandlers[PowerStateSleeping3].Handler != NULL &&
                               !Disabled[PoDisabledStateSleeping3];
}

static
BOOLEAN
PopIsSleepStateEnabled(
    _In_ SYSTEM_POWER_STATE SystemState)
{
    switch (SystemState)
    {
        case PowerSystemSleeping1:
            return PopCapabilities.SystemS1;
        case PowerSystemSleeping2:
            return PopCapabilities.SystemS2;
        case PowerSystemSleeping3:
            return PopCapabilities.SystemS3;
        default:
            return FALSE;
    }
}

VOID
NTAPI
PopInitializeSleepSupport(VOID)
{
    KeInitializeGuardedMutex(&PopStateHandlerLock);
    InitializeListHead(&PopSleepDisableList);

    PopAoAc = PopDetectAoAc();
    PopCapabilities.AoAc = PopAoAc;
    if (PopAoAc)
    {
        DPRINT1("The platform supports modern standby\n");
        return;
    }

    PopAoAcDisable.Reason.PowerReasonCode = SPSD_REASON_AOAC_NOBIOSSUPPORT;
    PopSetAffectedStates(&PopAoAcDisable.Reason, PO_REASON_STATE_S0IDLE);
    InsertTailList(&PopSleepDisableList, &PopAoAcDisable.Link);
}

NTSTATUS
NTAPI
PoDisableSleepStates(
    _In_ PO_SLEEP_DISABLE_REASON Reason,
    _In_ ULONG SleepMask,
    _Outptr_ PVOID *Token)
{
    PPOP_SLEEP_DISABLE Disable;

    PAGED_CODE();

    if ((ULONG)Reason >= PoSleepDisableReasonMax ||
        SleepMask == 0 ||
        (SleepMask & ~(PO_REASON_STATE_ALL | PO_REASON_STATE_S0IDLE)) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Disable = ExAllocatePoolZero(PagedPool, sizeof(*Disable), POP_SLEEP_TAG);
    if (Disable == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Disable->Reason.PowerReasonCode = SPSD_REASON_INTERNALLYDISABLED;
    Disable->Reason.PowerReasonLength = sizeof(Disable->Information);
    Disable->Information[0] = Reason;
    Disable->Information[1] = SleepMask;
    PopSetAffectedStates(&Disable->Reason, SleepMask);

    KeAcquireGuardedMutex(&PopStateHandlerLock);
    InsertTailList(&PopSleepDisableList, &Disable->Link);
    PopUpdateSleepCapabilities();
    KeReleaseGuardedMutex(&PopStateHandlerLock);

    DPRINT("Sleep states 0x%lx disabled, reason %u\n", SleepMask, Reason);
    *Token = Disable;
    return STATUS_SUCCESS;
}

VOID
NTAPI
PoReenableSleepStates(
    _In_ PVOID Token)
{
    PPOP_SLEEP_DISABLE Disable = Token;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopStateHandlerLock);
    RemoveEntryList(&Disable->Link);
    PopUpdateSleepCapabilities();
    KeReleaseGuardedMutex(&PopStateHandlerLock);

    DPRINT("Sleep states 0x%lx reenabled, reason %lu\n",
            Disable->Information[1], Disable->Information[0]);
    ExFreePoolWithTag(Disable, POP_SLEEP_TAG);
}

NTSTATUS
NTAPI
PopQuerySleepDisableReasons(
    _Out_writes_bytes_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    PPOP_SLEEP_DISABLE Disable;
    PLIST_ENTRY Entry;
    PUCHAR Snapshot;
    ULONG RecordLength;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopStateHandlerLock);

    Length = sizeof(ULONG);
    for (Entry = PopSleepDisableList.Flink; Entry != &PopSleepDisableList; Entry = Entry->Flink)
    {
        Disable = CONTAINING_RECORD(Entry, POP_SLEEP_DISABLE, Link);
        Length += sizeof(Disable->Reason) + Disable->Reason.PowerReasonLength;
    }

    if (OutputBufferLength < Length)
    {
        KeReleaseGuardedMutex(&PopStateHandlerLock);
        return STATUS_BUFFER_TOO_SMALL;
    }

    Snapshot = ExAllocatePoolWithTag(PagedPool, Length, POP_SLEEP_TAG);
    if (Snapshot == NULL)
    {
        KeReleaseGuardedMutex(&PopStateHandlerLock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    *(PULONG)Snapshot = Length;
    RecordLength = sizeof(ULONG);
    for (Entry = PopSleepDisableList.Flink; Entry != &PopSleepDisableList; Entry = Entry->Flink)
    {
        Disable = CONTAINING_RECORD(Entry, POP_SLEEP_DISABLE, Link);
        RtlCopyMemory(Snapshot + RecordLength, &Disable->Reason, sizeof(Disable->Reason));
        RecordLength += sizeof(Disable->Reason);
        RtlCopyMemory(Snapshot + RecordLength, Disable->Information, Disable->Reason.PowerReasonLength);
        RecordLength += Disable->Reason.PowerReasonLength;
    }

    KeReleaseGuardedMutex(&PopStateHandlerLock);

    _SEH2_TRY
    {
        RtlCopyMemory(OutputBuffer, Snapshot, Length);
        Status = STATUS_SUCCESS;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ExFreePoolWithTag(Snapshot, POP_SLEEP_TAG);
    return Status;
}

NTSTATUS
NTAPI
PopQuerySleepLogging(
    _In_opt_ PVOID InputBuffer,
    _Out_writes_bytes_opt_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    PAGED_CODE();

    if (InputBuffer != NULL || OutputBuffer == NULL || OutputBufferLength == 0)
        return STATUS_INVALID_PARAMETER;

    return PopQuerySleepDisableReasons(OutputBuffer, OutputBufferLength);
}

NTSTATUS
NTAPI
PopQuerySleepTime(
    _In_ POWER_INFORMATION_LEVEL Level,
    _In_opt_ PVOID InputBuffer,
    _Out_writes_bytes_opt_(OutputBufferLength) PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    ULONGLONG Time;

    if (InputBuffer != NULL)
        return STATUS_INVALID_PARAMETER;

    if (OutputBuffer == NULL || OutputBufferLength < sizeof(Time))
        return STATUS_BUFFER_TOO_SMALL;

    Time = (ULONGLONG)InterlockedCompareExchange64((Level == LastSleepTime) ? &PopLastSleepTime : &PopLastWakeTime,
                                                   0,
                                                   0);
    RtlCopyMemory(OutputBuffer, &Time, sizeof(Time));
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PopSetPowerStateHandler(
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_reads_bytes_opt_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _In_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength)
{
    POWER_STATE_HANDLER Handler;

    if (PreviousMode != KernelMode)
        return STATUS_ACCESS_DENIED;

    if (InputBuffer == NULL || InputBufferLength != sizeof(Handler) ||
        OutputBuffer != NULL || OutputBufferLength != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlCopyMemory(&Handler, InputBuffer, sizeof(Handler));
    return PopRegisterPowerStateHandler(&Handler);
}

NTSTATUS
NTAPI
PopRegisterPowerStateHandler(
    _In_ PPOWER_STATE_HANDLER PowerStateHandler)
{
    SYSTEM_POWER_STATE SystemState = PowerSystemUnspecified;

    if ((ULONG)PowerStateHandler->Type >= PowerStateMaximum ||
        PowerStateHandler->Handler == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    KeAcquireGuardedMutex(&PopStateHandlerLock);

    PopStateHandlers[PowerStateHandler->Type] = *PowerStateHandler;

    switch (PowerStateHandler->Type)
    {
        case PowerStateSleeping1:
            SystemState = PowerSystemSleeping1;
            break;
        case PowerStateSleeping2:
            SystemState = PowerSystemSleeping2;
            break;
        case PowerStateSleeping3:
            SystemState = PowerSystemSleeping3;
            break;
        case PowerStateSleeping4:
            SystemState = PowerSystemHibernate;
            /* TODO: report S4 once hibernate and resume are ready; until then no system offers it */
            break;
        case PowerStateShutdownOff:
            PopCapabilities.SystemS5 = TRUE;
            break;
        default:
            break;
    }

    if (SystemState != PowerSystemUnspecified)
    {
        PopCapabilities.RtcWake = PowerSystemUnspecified;
        for (SystemState = PowerSystemSleeping1; SystemState <= PowerSystemHibernate; ++SystemState)
        {
            if (PopStateHandlers[PowerStateSleeping1 + SystemState - PowerSystemSleeping1].RtcWake)
                PopCapabilities.RtcWake = SystemState;
        }
    }

    PopUpdateSleepCapabilities();
    KeReleaseGuardedMutex(&PopStateHandlerLock);

    DPRINT1("Power state handler %u registered\n", PowerStateHandler->Type);
    return STATUS_SUCCESS;
}

static
BOOLEAN
PopGetHibernateHandler(
    _Out_ PPOWER_STATE_HANDLER Handler)
{
    BOOLEAN Found;

    KeAcquireGuardedMutex(&PopStateHandlerLock);
    Found = PopStateHandlers[PowerStateSleeping4].Handler != NULL && PopHiberIsReady();
    if (Found)
        *Handler = PopStateHandlers[PowerStateSleeping4];
    KeReleaseGuardedMutex(&PopStateHandlerLock);
    return Found;
}

BOOLEAN
NTAPI
PopGetPowerOffHandler(
    _Out_ PPOWER_STATE_HANDLER Handler)
{
    PAGED_CODE();

    KeAcquireGuardedMutex(&PopStateHandlerLock);
    *Handler = PopStateHandlers[PowerStateShutdownOff];
    KeReleaseGuardedMutex(&PopStateHandlerLock);
    return Handler->Handler != NULL;
}

static
SYSTEM_POWER_STATE
PopChooseSleepState(
    _In_ SYSTEM_POWER_STATE LightestSystemState,
    _In_ ULONG Flags,
    _Out_ PPOWER_STATE_HANDLER Handler)
{
    SYSTEM_POWER_STATE State;
    SYSTEM_POWER_STATE Chosen = PowerSystemUnspecified;
    POWER_STATE_HANDLER_TYPE Type;

    if (LightestSystemState < PowerSystemSleeping1)
        LightestSystemState = PowerSystemSleeping1;
    if (LightestSystemState > PowerSystemSleeping3)
        return PowerSystemUnspecified;

    KeAcquireGuardedMutex(&PopStateHandlerLock);

    for (State = LightestSystemState; State <= PowerSystemSleeping3; State++)
    {
        Type = PowerStateSleeping1 + (State - PowerSystemSleeping1);
        if (!PopIsSleepStateEnabled(State))
            continue;

        Chosen = State;
        *Handler = PopStateHandlers[Type];
        if (Flags & POWER_ACTION_LIGHTEST_FIRST)
            break;
    }

    KeReleaseGuardedMutex(&PopStateHandlerLock);
    return Chosen;
}

static
BOOLEAN
PopSleepIsActiveNode(
    _In_ PDEVICE_NODE DeviceNode)
{
    if (DeviceNode == IopRootDeviceNode || (DeviceNode->Flags & DNF_LEGACY_DRIVER))
        return FALSE;

    switch (DeviceNode->State)
    {
        case DeviceNodeStartPostWork:
        case DeviceNodeStarted:
        case DeviceNodeQueryStopped:
        case DeviceNodeEnumeratePending:
        case DeviceNodeEnumerateCompletion:
            return TRUE;
        default:
            return FALSE;
    }
}

static
NTSTATUS
PopSleepDeepestLevelTraverse(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PVOID Context)
{
    PULONG DeepestLevel = Context;

    if (DeviceNode->Level > *DeepestLevel)
        *DeepestLevel = DeviceNode->Level;

    return STATUS_SUCCESS;
}

static
VOID
PopSleepRecordStatus(
    _Inout_ PPOP_SLEEP_IRP_CONTEXT Request,
    _In_ NTSTATUS Status)
{
    PPOP_SLEEP_TRAVERSE Traverse = Request->Traverse;

    if (Status == STATUS_NOT_SUPPORTED || NT_SUCCESS(Status))
        return;

    DPRINT1("%wZ failed the S%u %s request: 0x%08lx\n",
            &Request->DeviceNode->InstancePath,
            Traverse->SystemState - PowerSystemWorking,
            Traverse->MinorFunction == IRP_MN_QUERY_POWER ? "query" : "set",
            Status);
    InterlockedCompareExchange(&Traverse->Status, Status, STATUS_SUCCESS);
}

static IO_COMPLETION_ROUTINE PopSleepIrpCompletion;

static
NTSTATUS
NTAPI
PopSleepIrpCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PPOP_SLEEP_IRP_CONTEXT IrpContext = Context;
    PPOP_SLEEP_TRAVERSE Traverse = IrpContext->Traverse;
    LONG Pending;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(IrpContext->Irp == Irp);
    ASSERT(IrpContext->Level == Traverse->Level);

    PopSleepRecordStatus(IrpContext, Irp->IoStatus.Status);
    Pending = InterlockedDecrement(&Traverse->Pending);
    ASSERT(Pending >= 0);
    if (Pending == 0)
        KeSetEvent(&Traverse->Event, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
PopFreeDevicePowerIrps(
    _Inout_ PLIST_ENTRY Devices)
{
    PPOP_SLEEP_IRP_CONTEXT Request;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    while (!IsListEmpty(Devices))
    {
        Request = CONTAINING_RECORD(RemoveTailList(Devices), POP_SLEEP_IRP_CONTEXT, Link);
        IoFreeIrp(Request->Irp);
        ObDereferenceObject(Request->PhysicalDeviceObject);
        if (Request->TopDeviceObject)
            ObDereferenceObject(Request->TopDeviceObject);
        ExFreePoolWithTag(Request, POP_SLEEP_TAG);
    }
}

static
NTSTATUS
PopSleepDeviceTraverse(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PVOID Context)
{
    PLIST_ENTRY Devices = Context;
    PPOP_SLEEP_IRP_CONTEXT Request, Parent = NULL;
    PDEVICE_OBJECT Top;
    PDEVICE_NODE Node;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!PopSleepIsActiveNode(DeviceNode))
        return STATUS_SUCCESS;

    ASSERT(DeviceNode->PhysicalDeviceObject != NULL);
    ASSERT(DeviceNode->Level > 0);
    Top = IoGetAttachedDeviceReference(DeviceNode->PhysicalDeviceObject);
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), POP_SLEEP_TAG);
    Irp = Request ? IoAllocateIrp(Top->StackSize, FALSE) : NULL;
    if (!Irp)
    {
        if (Request)
            ExFreePoolWithTag(Request, POP_SLEEP_TAG);
        ObDereferenceObject(Top);
        DPRINT1("Cannot allocate the power request for %wZ\n", &DeviceNode->InstancePath);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* Preorder puts the nearest active ancestor on the previous stack's parent chain. */
    if (!IsListEmpty(Devices))
    {
        Parent = CONTAINING_RECORD(Devices->Blink, POP_SLEEP_IRP_CONTEXT, Link);
        Node = DeviceNode->Parent;
        while (Parent && Parent->DeviceNode != Node)
        {
            if (Node && Node->Level > Parent->Level)
                Node = Node->Parent;
            else
                Parent = Parent->Parent;
        }
    }

    ASSERT(!Parent || Parent->Level < DeviceNode->Level);
    Request->Parent = Parent;
    Request->Level = DeviceNode->Level;
    Request->DeviceNode = DeviceNode;
    Request->PhysicalDeviceObject = DeviceNode->PhysicalDeviceObject;
    Request->TopDeviceObject = Top;
    Request->Irp = Irp;
    ObReferenceObject(Request->PhysicalDeviceObject);
    InsertTailList(Devices, &Request->Link);
    return STATUS_SUCCESS;
}

static
NTSTATUS
PopPrepareDevicePowerIrps(
    _Out_ PLIST_ENTRY Devices)
{
    DEVICETREE_TRAVERSE_CONTEXT Context;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    InitializeListHead(Devices);
    IopInitDeviceTreeTraverseContext(&Context, IopRootDeviceNode, PopSleepDeviceTraverse, Devices);
    Status = IopTraverseDeviceTree(&Context);
    if (!NT_SUCCESS(Status))
        PopFreeDevicePowerIrps(Devices);
    return Status;
}

static
PDEVICE_OBJECT
PopSleepRefreshStack(
    _Inout_ PPOP_SLEEP_IRP_CONTEXT Request,
    _Inout_opt_ PPOP_SLEEP_IRP_CONTEXT PowerOff)
{
    static const UNICODE_STRING AcpiService = RTL_CONSTANT_STRING(L"acpi");
    PDEVICE_OBJECT Top = NULL;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&IopDeviceTreeResource, TRUE);
    if (Request->DeviceNode->PhysicalDeviceObject == Request->PhysicalDeviceObject &&
        (Request->DeviceNode == IopRootDeviceNode || PopSleepIsActiveNode(Request->DeviceNode)))
    {
        /* The ACPI bus can enter S5 in dispatch. Pin its PDO and refresh the stack again after the root. */
        if (PowerOff && !PowerOff->PhysicalDeviceObject && Request->Level &&
            Request->PhysicalDeviceObject->DeviceType == FILE_DEVICE_BUS_EXTENDER &&
            RtlEqualUnicodeString(&Request->DeviceNode->ServiceName, &AcpiService, TRUE))
        {
            ASSERT(PowerOff != Request);
            PowerOff->Level = Request->Level;
            PowerOff->DeviceNode = Request->DeviceNode;
            PowerOff->PhysicalDeviceObject = Request->PhysicalDeviceObject;
            ObReferenceObject(PowerOff->PhysicalDeviceObject);
        }
        else
        {
            Top = IoGetAttachedDeviceReference(Request->PhysicalDeviceObject);
        }
    }
    ExReleaseResourceLite(&IopDeviceTreeResource);
    KeLeaveCriticalRegion();

    if (Request->TopDeviceObject)
        ObDereferenceObject(Request->TopDeviceObject);
    Request->TopDeviceObject = Top;
    return Top;
}

static
ULONG
PopSleepClassifyDevices(
    _Inout_ PPOP_SLEEP_TRAVERSE Traverse)
{
    PPOP_SLEEP_IRP_CONTEXT Request, Parent;
    PLIST_ENTRY Link;
    ULONG Deepest = 0;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    for (Link = Traverse->Devices->Flink; Link != Traverse->Devices; Link = Link->Flink)
    {
        Request = CONTAINING_RECORD(Link, POP_SLEEP_IRP_CONTEXT, Link);
        if (Request->Level > Deepest)
            Deepest = Request->Level;
        Request->Pageable = Traverse->MinorFunction == IRP_MN_QUERY_POWER ||
                            !PopSleepRefreshStack(Request, NULL) ||
                            (ReadULongAcquire(&Request->TopDeviceObject->Flags) & DO_POWER_PAGABLE) != 0;
        if (!Request->Pageable)
        {
            for (Parent = Request->Parent; Parent && Parent->Pageable; Parent = Parent->Parent)
                Parent->Pageable = FALSE;
        }
    }
    return Deepest;
}

static
VOID
PopSleepWaitLevel(
    _Inout_ PPOP_SLEEP_TRAVERSE Traverse)
{
    LONG Pending;

    Pending = InterlockedDecrement(&Traverse->Pending);
    ASSERT(Pending >= 0);
    if (Pending != 0)
        KeWaitForSingleObject(&Traverse->Event, Executive, KernelMode, FALSE, NULL);
    ASSERT(ReadAcquire(&Traverse->Pending) == 0);
}

static
VOID
PopSleepDispatch(
    _Inout_ PPOP_SLEEP_TRAVERSE Traverse,
    _Inout_ PPOP_SLEEP_IRP_CONTEXT Request)
{
    static union { IRP Irp; UCHAR Storage[IoSizeOfIrp(MAXCHAR - 1)]; } Emergency;
    PDEVICE_OBJECT Top = PopSleepRefreshStack(Request, Traverse->PowerOff);
    PIRP Original = Request->Irp;
    PIRP Irp = Original;
    PIO_STACK_LOCATION Stack;
    LONG Pending;

    C_ASSERT(sizeof(IRP) + (MAXCHAR - 1) * sizeof(IO_STACK_LOCATION) <= MAXUSHORT);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Traverse->Level == Request->Level);
    if (!Top || (Request->Level && Top == Traverse->PowerDevice))
        return;
    if (Top->StackSize <= 0 || Top->StackSize == MAXCHAR)
    {
        DPRINT1("Invalid power stack size %d for %wZ\n", Top->StackSize, &Request->DeviceNode->InstancePath);
        return;
    }

    /* Only the transition owner uses the reserve, including a filter added mid-level. */
    if (!Irp || Irp->StackCount < Top->StackSize)
    {
        Irp = &Emergency.Irp;
        IoInitializeIrp(Irp, sizeof(Emergency.Storage), MAXCHAR - 1);
        Request->Irp = Irp;
    }
    ASSERT(Irp->StackCount >= Top->StackSize);
    Request->Traverse = Traverse;
    IoReuseIrp(Irp, STATUS_NOT_SUPPORTED);
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = Traverse->MinorFunction;
    Stack->Parameters.Power.SystemPowerStateContext = Traverse->StateContext;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = Traverse->SystemState;
    Stack->Parameters.Power.ShutdownType = Traverse->PowerAction;
    IoSetCompletionRoutine(Irp, PopSleepIrpCompletion, Request, TRUE, TRUE, TRUE);

    DPRINT1("Sending the S%u %s request to %wZ\n",
            Traverse->SystemState - PowerSystemWorking,
            Traverse->MinorFunction == IRP_MN_QUERY_POWER ? "query" : "set",
            &Request->DeviceNode->InstancePath);

    Pending = InterlockedIncrement(&Traverse->Pending);
    ASSERT(Pending > 1);
    UNREFERENCED_PARAMETER(Pending);
    PoCallDriver(Top, Irp);
    if (Irp != Original)
    {
        PopSleepWaitLevel(Traverse);
        IoCleanupIrp(Irp);
        Request->Irp = Original;
        Traverse->Pending = 1;
        KeClearEvent(&Traverse->Event);
    }
}

static
NTSTATUS
PopFindShutdownStack(
    _In_ PDEVICE_NODE Node,
    _In_ PVOID Context)
{
    PPOP_SLEEP_IRP_CONTEXT Request = Context;

    if (Node->Level != Request->Level || !Node->PhysicalDeviceObject)
        return STATUS_SUCCESS;
    if (Request->Traverse->Skip)
    {
        --Request->Traverse->Skip;
        return STATUS_SUCCESS;
    }
    Request->DeviceNode = Node;
    Request->PhysicalDeviceObject = Node->PhysicalDeviceObject;
    ObReferenceObject(Request->PhysicalDeviceObject);
    return STATUS_UNSUCCESSFUL;
}

static
VOID
PopShutdownSerial(
    _Inout_ PPOP_SLEEP_TRAVERSE Traverse)
{
    DEVICETREE_TRAVERSE_CONTEXT Context;
    PPOP_SLEEP_IRP_CONTEXT PowerOff = Traverse->PowerOff;
    ULONG Level = 0, Index;

    ASSERT(Traverse->SystemState == PowerSystemShutdown);
    if (!Traverse->Devices)
    {
        IopInitDeviceTreeTraverseContext(&Context, IopRootDeviceNode, PopSleepDeepestLevelTraverse, &Level);
        IopTraverseDeviceTree(&Context);
    }
    Traverse->Pending = 1;
    KeClearEvent(&Traverse->Event);
    while (Level || Traverse->PowerDevice)
    {
        Traverse->Level = Level;
        for (Index = 0; ; ++Index)
        {
            POP_SLEEP_IRP_CONTEXT Request = {.Traverse = Traverse, .Level = Level};

            Traverse->Skip = Index;
            IopInitDeviceTreeTraverseContext(&Context, IopRootDeviceNode, PopFindShutdownStack, &Request);
            IopTraverseDeviceTree(&Context);
            if (!Request.DeviceNode)
                break;
            PopSleepDispatch(Traverse, &Request);
            if (Request.TopDeviceObject)
                ObDereferenceObject(Request.TopDeviceObject);
            ObDereferenceObject(Request.PhysicalDeviceObject);
        }
        if (!Level)
            break;
        --Level;
    }

    /* Use the reserved IRP even if preparing the device list failed. Its dispatch waits for completion. */
    if (PowerOff && PowerOff->PhysicalDeviceObject)
    {
        ASSERT(Traverse->PowerAction != PowerActionShutdownReset);
        ASSERT(Traverse->MinorFunction == IRP_MN_SET_POWER);
        ASSERT(!ExIsResourceAcquiredSharedLite(&IopDeviceTreeResource));
        ASSERT(ReadAcquire(&Traverse->Pending) == 1);
        ASSERT(PowerOff->Irp == NULL);
        Traverse->PowerOff = NULL;
        Traverse->Level = PowerOff->Level;
        PopSleepDispatch(Traverse, PowerOff);
        if (PowerOff->TopDeviceObject)
            ObDereferenceObject(PowerOff->TopDeviceObject);
        ObDereferenceObject(PowerOff->PhysicalDeviceObject);
    }
    PopSleepWaitLevel(Traverse);
}

static
VOID
PopSleepSendToLevel(
    _Inout_ PPOP_SLEEP_TRAVERSE Traverse,
    _In_ ULONG Level,
    _In_ BOOLEAN Pageable)
{
    PLIST_ENTRY Link;
    PPOP_SLEEP_IRP_CONTEXT Request;
    PDEVICE_OBJECT Top;
    PIRP Irp;

    Traverse->Level = Level;
    Traverse->Pending = 1;
    KeClearEvent(&Traverse->Event);
    for (Link = Traverse->Devices->Flink; Link != Traverse->Devices; Link = Link->Flink)
    {
        Request = CONTAINING_RECORD(Link, POP_SLEEP_IRP_CONTEXT, Link);
        if (Request->Level != Level || Request->Pageable != Pageable)
            continue;
        Top = PopSleepRefreshStack(Request, NULL);
        if (Top && Top->StackSize > Request->Irp->StackCount)
        {
            Irp = IoAllocateIrp(Top->StackSize, FALSE);
            if (Irp)
            {
                IoFreeIrp(Request->Irp);
                Request->Irp = Irp;
            }
            else
                DPRINT1("Cannot grow the power request for %wZ, using the emergency IRP\n", &Request->DeviceNode->InstancePath);
        }
    }

    for (Link = Traverse->Devices->Flink; Link != Traverse->Devices; Link = Link->Flink)
    {
        Request = CONTAINING_RECORD(Link, POP_SLEEP_IRP_CONTEXT, Link);
        if (Request->Level == Level && Request->Pageable == Pageable)
            PopSleepDispatch(Traverse, Request);
    }
    PopSleepWaitLevel(Traverse);
}

static
NTSTATUS
PopSleepSendToPowerDevice(
    _In_ PPOP_SLEEP_TRAVERSE Traverse)
{
    NTSTATUS Status;

    if (Traverse->PowerDevice == NULL)
        return STATUS_SUCCESS;

    if (Traverse->MinorFunction == IRP_MN_QUERY_POWER)
        Status = PopSendQuerySystemPowerState(Traverse->PowerDevice, Traverse->SystemState, Traverse->PowerAction, Traverse->StateContext.ContextAsUlong);
    else
        Status = PopSendSetSystemPowerState(Traverse->PowerDevice, Traverse->SystemState, Traverse->PowerAction, Traverse->StateContext.ContextAsUlong);

    if (Status == STATUS_NOT_SUPPORTED)
        Status = STATUS_SUCCESS;

    if (!NT_SUCCESS(Status))
        DPRINT1("The system power device failed the S%u request: 0x%08lx\n",
                Traverse->SystemState - PowerSystemWorking, Status);

    return Status;
}

static
NTSTATUS
PopSleepSendDevices(
    _Inout_opt_ PLIST_ENTRY Devices,
    _In_opt_ PDEVICE_OBJECT PowerDevice,
    _In_ UCHAR MinorFunction,
    _In_ SYSTEM_POWER_STATE SystemState,
    _In_ POWER_ACTION PowerAction,
    _In_ SYSTEM_POWER_STATE CurrentState)
{
    POP_SLEEP_TRAVERSE Traverse;
    POP_SLEEP_IRP_CONTEXT PowerOff = {0};
    ULONG DeepestLevel;
    ULONG Level;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MinorFunction == IRP_MN_QUERY_POWER || MinorFunction == IRP_MN_SET_POWER);
    ASSERT(SystemState >= PowerSystemWorking && SystemState <= PowerSystemShutdown);
    ASSERT(CurrentState >= PowerSystemWorking && CurrentState <= PowerSystemHibernate);
    ASSERT(CurrentState == PowerSystemWorking || SystemState == PowerSystemWorking);
    ASSERT(PowerAction != PowerActionNone);
    ASSERT(Devices || SystemState == PowerSystemShutdown);

    Traverse.SystemState = SystemState;
    Traverse.PowerAction = PowerAction;
    Traverse.StateContext.ContextAsUlong = 0;
    Traverse.StateContext.CurrentSystemState = CurrentState;
    Traverse.StateContext.TargetSystemState = SystemState;
    Traverse.StateContext.EffectiveSystemState = SystemState;
    Traverse.PowerDevice = PowerDevice;
    Traverse.MinorFunction = MinorFunction;
    Traverse.Status = STATUS_SUCCESS;
    KeInitializeEvent(&Traverse.Event, NotificationEvent, FALSE);

    Traverse.PowerOff = NULL;
    if (SystemState == PowerSystemShutdown && MinorFunction == IRP_MN_SET_POWER &&
        PowerAction != PowerActionShutdownReset)
    {
        Traverse.PowerOff = &PowerOff;
    }
    Traverse.Devices = Devices;
    DeepestLevel = Devices ? PopSleepClassifyDevices(&Traverse) : 0;

    KeAcquireSpinLock(&PopDopeGlobalLock, &OldIrql);
    ASSERT(PopAction.IrpMinor == 0);
    PopAction.Action = PowerAction;
    PopAction.SystemState = SystemState;
    PopAction.IrpMinor = MinorFunction;
    KeReleaseSpinLock(&PopDopeGlobalLock, OldIrql);

    if (SystemState == PowerSystemWorking)
    {
        Status = PopSleepSendToPowerDevice(&Traverse);
        if (!NT_SUCCESS(Status) && NT_SUCCESS(Traverse.Status))
            Traverse.Status = Status;

        for (Level = 1; Level <= DeepestLevel; Level++)
            PopSleepSendToLevel(&Traverse, Level, FALSE);
        for (Level = 1; Level <= DeepestLevel; Level++)
            PopSleepSendToLevel(&Traverse, Level, TRUE);
    }
    else
    {
        for (Level = DeepestLevel; Level > 0; Level--)
            PopSleepSendToLevel(&Traverse, Level, TRUE);
        if (MinorFunction == IRP_MN_SET_POWER)
        {
            for (Level = DeepestLevel; Level > 0; Level--)
                PopSleepSendToLevel(&Traverse, Level, FALSE);
        }

        if (SystemState == PowerSystemShutdown)
            PopShutdownSerial(&Traverse);
        else if (MinorFunction == IRP_MN_SET_POWER || NT_SUCCESS(Traverse.Status))
        {
            Status = PopSleepSendToPowerDevice(&Traverse);
            if (NT_SUCCESS(Traverse.Status))
                Traverse.Status = Status;
        }
    }

    KeAcquireSpinLock(&PopDopeGlobalLock, &OldIrql);
    ASSERT(PopAction.IrpMinor == MinorFunction);
    ASSERT(PopAction.Action == PowerAction);
    ASSERT(PopAction.SystemState == SystemState);
    PopAction.IrpMinor = 0;
    PopAction.Action = PowerActionNone;
    PopAction.SystemState = PowerSystemWorking;
    KeReleaseSpinLock(&PopDopeGlobalLock, OldIrql);
    return Traverse.Status;
}

/* Win32k lives in session space, which a thread outside the console session reaches only through a process of that session */
BOOLEAN
NTAPI
PopEnterConsoleSession(
    _Out_ PVOID *Session,
    _Out_ PKAPC_STATE ApcState)
{
    ULONG ConsoleId = RtlGetActiveConsoleId();

    *Session = NULL;
    if (ConsoleId == MAXULONG)
        return FALSE;
    if (PsGetProcessSessionIdEx(PsGetCurrentProcess()) == ConsoleId)
        return TRUE;

    *Session = MmGetSessionById(ConsoleId);
    if (*Session == NULL)
        return FALSE;

    if (!NT_SUCCESS(MmAttachSession(*Session, ApcState)))
    {
        MmQuitNextSession(*Session);
        *Session = NULL;
        return FALSE;
    }

    return TRUE;
}

VOID
NTAPI
PopLeaveConsoleSession(
    _In_opt_ PVOID Session,
    _In_ PKAPC_STATE ApcState)
{
    if (Session == NULL)
        return;

    MmDetachSession(Session, ApcState);
    MmQuitNextSession(Session);
}

VOID
PopSleepCallWin32(
    _In_ POWERSTATETASK Task,
    _In_ POWER_ACTION SystemAction,
    _In_ SYSTEM_POWER_STATE SystemState,
    _In_ ULONG Flags)
{
    WIN32_POWERSTATE_PARAMETERS Parameters;
    KAPC_STATE ApcState;
    PVOID Session;
    NTSTATUS Status;

    if (PopStateCallout == NULL)
        return;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.SystemAction = SystemAction;
    Parameters.MinSystemState = SystemState;
    Parameters.Flags = Flags;
    Parameters.PowerStateTask = Task;

    if (!PopEnterConsoleSession(&Session, &ApcState))
    {
        DPRINT1("Win32 power state task %u skipped: no console session\n", Task);
        return;
    }

    Status = PopStateCallout(&Parameters);
    PopLeaveConsoleSession(Session, &ApcState);

    if (!NT_SUCCESS(Status))
        DPRINT1("Win32 power state task %u failed: 0x%08lx\n", Task, Status);
}

static
VOID
PopReadRealTimeClock(
    _Out_ PLARGE_INTEGER Time)
{
    TIME_FIELDS TimeFields;

    Time->QuadPart = 0;
    if (HalQueryRealTimeClock(&TimeFields))
        RtlTimeFieldsToTime(&TimeFields, Time);
}

/* PowerSystemUnspecified: no device is on its way to sleep. PowerSystemMaximum: a wake signal came on the way. */
static volatile LONG PopSleepTarget;

VOID
NTAPI
PopReportWake(
    _In_ SYSTEM_POWER_STATE State)
{
    LONG Target = ReadAcquire(&PopSleepTarget);

    ASSERT(State >= PowerSystemUnspecified);
    ASSERT(State < PowerSystemMaximum);
    if (Target > PowerSystemWorking && (LONG)State >= Target)
        InterlockedCompareExchange(&PopSleepTarget, PowerSystemMaximum, Target);
}

static
BOOLEAN
PopWakeReported(VOID)
{
    return ReadAcquire(&PopSleepTarget) == PowerSystemMaximum;
}

static
ULONG_PTR
NTAPI
PopSleepIpiWorker(
    _In_ ULONG_PTR Argument)
{
    PPOP_SLEEP_CALL Call = (PPOP_SLEEP_CALL)Argument;
    LARGE_INTEGER SleepStart = { { 0 } };
    LARGE_INTEGER SleepEnd;
    NTSTATUS Status;

    if (KeGetCurrentPrcb()->Number == 0)
    {
        if (!PopAlarmValid(&Call->Alarm) || PopWakeReported())
        {
            Call->Status = STATUS_CANCELLED;
            WriteRelease(&Call->Ready, -1);
            return (ULONG_PTR)STATUS_CANCELLED;
        }
        PopReadRealTimeClock(&SleepStart);
        KiSuspendClockTime();
        WriteRelease(&Call->Ready, 1);
    }
    else
    {
        LONG Ready;

        while (!(Ready = ReadAcquire(&Call->Ready)))
            YieldProcessor();
        if (Ready < 0)
            return (ULONG_PTR)STATUS_CANCELLED;
    }

    Status = Call->Handler.Handler(Call->Handler.Context,
                                   Call->SystemHandler,
                                   Call->SystemContext,
                                   Call->NumberProcessors,
                                   &Call->Number);
    if (KeGetCurrentPrcb()->Number == 0)
    {
        PopReadRealTimeClock(&SleepEnd);
        KiResumeClockTime((SleepEnd.QuadPart > SleepStart.QuadPart) ? SleepEnd.QuadPart - SleepStart.QuadPart : 0);
        Call->Status = Status;
    }

    return (ULONG_PTR)Status;
}

NTSTATUS
NTAPI
PopShutdownSendDevices(
    _In_ POWER_ACTION SystemAction)
{
    LIST_ENTRY Devices;
    PDEVICE_OBJECT PowerPdo;
    PDEVICE_OBJECT PowerDevice = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (SystemAction != PowerActionShutdownReset &&
        NT_SUCCESS(IopGetSystemPowerDeviceObject(&PowerPdo)))
    {
        PowerDevice = IoGetAttachedDeviceReference(PowerPdo);
    }

    Status = PopPrepareDevicePowerIrps(&Devices);
    if (!NT_SUCCESS(Status))
        DPRINT1("Shutdown: cannot prepare the power requests (0x%08lx), using the emergency IRP\n", Status);
    Status = PopSleepSendDevices(NT_SUCCESS(Status) ? &Devices : NULL, PowerDevice, IRP_MN_SET_POWER, PowerSystemShutdown, SystemAction, PowerSystemWorking);
    PopFreeDevicePowerIrps(&Devices);

    if (PowerDevice != NULL)
        ObDereferenceObject(PowerDevice);

    return Status;
}

NTSTATUS
NTAPI
PopSleepSystem(
    _In_ POWER_ACTION SystemAction,
    _In_ SYSTEM_POWER_STATE LightestSystemState,
    _In_ ULONG Flags)
{
    POP_SLEEP_CALL Call;
    LIST_ENTRY Devices;
    BOOLEAN Prepared = FALSE;
    NTSTATUS QueryStatus;
    LONG Target;
    SYSTEM_POWER_STATE SystemState;
    PDEVICE_OBJECT PowerPdo;
    PDEVICE_OBJECT PowerDevice = NULL;
    NTSTATUS Status;

    if (SystemAction != PowerActionSleep && SystemAction != PowerActionHibernate)
        return STATUS_NOT_SUPPORTED;

    if (!PopBeginSleep())
        return STATUS_DEVICE_BUSY;

    RtlZeroMemory(&Call, sizeof(Call));
    SystemState = PowerSystemUnspecified;
    if (SystemAction == PowerActionSleep)
        SystemState = PopChooseSleepState(LightestSystemState, Flags, &Call.Handler);

    if (SystemState == PowerSystemUnspecified)
    {
        if ((SystemAction == PowerActionSleep && PopAoAc) || !PopGetHibernateHandler(&Call.Handler))
        {
            DPRINT1("No sleep state at or below S%u is available\n",
                    LightestSystemState - PowerSystemWorking);
            PopEndSleep();
            return STATUS_NOT_SUPPORTED;
        }

        SystemAction = PowerActionHibernate;
        SystemState = PowerSystemHibernate;
    }

    if (!PopSnapshotAlarm(&Call.Alarm))
    {
        PopEndSleep();
        return STATUS_CANCELLED;
    }

    if (SystemState == PowerSystemHibernate)
    {
        Status = PopHiberPrepare(&Call.SystemContext);
        if (!NT_SUCCESS(Status))
        {
            PopEndSleep();
            return Status;
        }
        Call.SystemHandler = PopHiberSystemHandler;
    }

    DPRINT1("Entering sleep state S%u\n", SystemState - PowerSystemWorking);

    if (PopLockConsoleOnWake())
        Flags |= POWER_ACTION_LOCK_CONSOLE;

    PopSleepCallWin32(PowerState_NotifyWL, SystemAction, SystemState, Flags);
    PopSleepCallWin32(PowerState_SuspendApps, SystemAction, SystemState, Flags);
    PopSleepCallWin32(PowerState_SuspendServices, SystemAction, SystemState, Flags);

    if (NT_SUCCESS(IopGetSystemPowerDeviceObject(&PowerPdo)))
    {
        PowerDevice = IoGetAttachedDeviceReference(PowerPdo);
        if (PowerDevice == PowerPdo)
        {
            ObDereferenceObject(PowerDevice);
            PowerDevice = NULL;
        }
    }

    ExNotifyCallback(PowerStateCallback, (PVOID)PO_CB_SYSTEM_STATE_LOCK, (PVOID)0);
    PopFlushVolumes(TRUE);
    if (SystemState == PowerSystemHibernate)
        MmPrepareHibernation();

    Status = PopPrepareDevicePowerIrps(&Devices);
    if (NT_SUCCESS(Status))
    {
        QueryStatus = PopSleepSendDevices(&Devices, PowerDevice, IRP_MN_QUERY_POWER, SystemState, SystemAction, PowerSystemWorking);
        if (!NT_SUCCESS(QueryStatus))
            DPRINT1("A device refused the sleep: 0x%08lx\n", QueryStatus);
        PopFreeDevicePowerIrps(&Devices);
        Status = PopPrepareDevicePowerIrps(&Devices);
        Prepared = NT_SUCCESS(Status);
        if (Prepared)
        {
            /* Windows 11 reaffirms S0 after a refusal and sleeps all the same. */
            if (!NT_SUCCESS(QueryStatus))
                PopSleepSendDevices(&Devices, PowerDevice, IRP_MN_SET_POWER, PowerSystemWorking, PowerActionSleep, PowerSystemWorking);

            Target = InterlockedExchange(&PopSleepTarget, SystemState);
            ASSERT(Target == PowerSystemUnspecified);
            Status = PopArmAlarm(&Call.Alarm, SystemState, Call.Handler.RtcWake);
            if (NT_SUCCESS(Status))
                PopSleepSendDevices(&Devices, PowerDevice, IRP_MN_SET_POWER, SystemState, SystemAction, PowerSystemWorking);
        }
    }
    if (NT_SUCCESS(Status) && (!PopCheckAlarm(&Call.Alarm) || PopWakeReported()))
        Status = STATUS_CANCELLED;
    if (NT_SUCCESS(Status))
    {
        Call.NumberProcessors = KeProcessorCount;
        Call.Number = 0;
        Call.Status = STATUS_UNSUCCESSFUL;
        InterlockedExchange64(&PopLastSleepTime, (LONG64)KeQueryInterruptTime());
        IopSleepIommu();
        KdpPortLock();
        KdpDebugLink->Save(TRUE);
        KdpPortUnlock();
        KeIpiGenericCall(PopSleepIpiWorker, (ULONG_PTR)&Call);
        KdpPortLock();
        KdpDebugLink->Restore(TRUE);
        KdpPortUnlock();
        IopWakeIommu();
        Status = Call.Status;
        if (NT_SUCCESS(Status))
        {
            InterlockedExchange64(&PopLastWakeTime, (LONG64)KeQueryInterruptTime());
            PopPpmResumeFromSystemState(SystemState);
            DPRINT1("Resumed from sleep state S%u\n", SystemState - PowerSystemWorking);
        }
        else
            DPRINT1("The platform did not enter S%u: 0x%08lx\n",
                    SystemState - PowerSystemWorking, Status);
    }

    Target = InterlockedExchange(&PopSleepTarget, PowerSystemUnspecified);
    ASSERT(Target == PowerSystemUnspecified || Target == PowerSystemMaximum || Target == (LONG)SystemState);
    if (Call.Alarm.Rtc)
        PopDisarmAlarm(&Call.Alarm);
    if (Prepared)
        PopSleepSendDevices(&Devices, PowerDevice, IRP_MN_SET_POWER, PowerSystemWorking, PowerActionSleep, NT_SUCCESS(Status) ? SystemState : PowerSystemWorking);
    PopFreeDevicePowerIrps(&Devices);

    if (Call.Alarm.File && !NT_SUCCESS(PopDisarmAlarm(&Call.Alarm)) && NT_SUCCESS(Status))
        Status = STATUS_IO_DEVICE_ERROR;

    if (ExAcquireTimeRefreshLock(TRUE))
    {
        ExUpdateSystemTimeFromCmos(FALSE, 1);
        ExReleaseTimeRefreshLock();
    }

    ExNotifyCallback(PowerStateCallback, (PVOID)PO_CB_SYSTEM_STATE_LOCK, (PVOID)1);

    if (SystemState == PowerSystemHibernate)
    {
        MmCompleteHibernation();
        PopHiberInvalidate();
        PopHiberRelease();
    }

    PopSleepCallWin32(PowerState_ResumeApps, SystemAction, SystemState, Flags);
    PopSleepCallWin32(PowerState_ResumeServices, SystemAction, SystemState, Flags);

    if (PowerDevice)
        ObDereferenceObject(PowerDevice);

    PopEndSleep();
    return Status;
}
