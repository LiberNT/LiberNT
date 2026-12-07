/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Thermal zone policy: cooling, hibernation and critical shutdown at the zones' trip points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <ntoskrnl.h>
#include <poclass.h>
#include <libernt/drivers/acpi/acpithermal.h>
#define NDEBUG
#include <debug.h>

#define POP_THERMAL_TAG                 'zThP'
#define POP_THERMAL_NO_TRIP             MAXULONG
#define POP_THERMAL_MIN_VALID_TRIP      2732
#define POP_THERMAL_NO_ACTIVE_POINT     0xFF
#define POP_THERMAL_FULL_PERFORMANCE    100
#define POP_THERMAL_DEFAULT_SAMPLING    10

typedef enum _POP_THERMAL_ACTION
{
    PopThermalNoAction,
    PopThermalHibernateAction,
    PopThermalShutdownAction
} POP_THERMAL_ACTION;

typedef struct _POP_THERMAL_ZONE
{
    LIST_ENTRY Link;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    WORK_QUEUE_ITEM WorkItem;
    WORK_QUEUE_ITEM SampleItem;
    KTIMER Timer;
    KDPC Dpc;
    EX_RUNDOWN_REF SampleRundown;
    volatile LONG SampleQueued;
    BOOLEAN Removing;
    NTSTATUS Status;
    ULONG_PTR Information;
    union
    {
        ULONG Stamp;
        ACPI_THERMAL_INFORMATION_EX Info;
    } Buffer;
    ACPI_THERMAL_INFORMATION_EX Info;
    UCHAR Mode;
    UCHAR ActivePoint;
    BOOLEAN Hibernate;
    BOOLEAN Passive;
    LONG Throttle;
    ULONG LastTemperature;
} POP_THERMAL_ZONE, *PPOP_THERMAL_ZONE;

/* The zone list and every request that changes a zone's cooling are serialized; requests complete through APCs */
static KMUTEX PopThermalLock;
static LIST_ENTRY PopThermalZones;
static PVOID PopThermalZoneNotification;
static PVOID PopThermalCoolingWatch;
static UCHAR PopThermalCoolingMode = ACTIVE_COOLING;

static
BOOLEAN
PopThermalTripPointValid(
    _In_ ULONG TripPoint)
{
    return (TripPoint > POP_THERMAL_MIN_VALID_TRIP && TripPoint != POP_THERMAL_NO_TRIP);
}
static volatile LONG PopThermalShutdownStarted;

C_ASSERT(FIELD_OFFSET(ACPI_THERMAL_INFORMATION_EX, CurrentTemperature) == 16);
C_ASSERT(FIELD_OFFSET(ACPI_THERMAL_INFORMATION_EX, ThermalStandbyTripPoint) == 24);
C_ASSERT(FIELD_OFFSET(ACPI_THERMAL_INFORMATION_EX, ActiveTripPointCount) == 32);
C_ASSERT(FIELD_OFFSET(ACPI_THERMAL_INFORMATION_EX, ActiveTripPoint) == 36);
C_ASSERT(FIELD_OFFSET(ACPI_THERMAL_INFORMATION_EX, S4TransitionTripPoint) == 76);
C_ASSERT(FIELD_OFFSET(ACPI_THERMAL_INFORMATION_EX, PollingPeriod) == 88);

static
VOID
PopThermalListen(
    _Inout_ PPOP_THERMAL_ZONE Zone);

static
VOID
PopThermalAcquire(VOID)
{
    KeWaitForSingleObject(&PopThermalLock, Executive, KernelMode, FALSE, NULL);
}

static
VOID
PopThermalRelease(VOID)
{
    KeReleaseMutex(&PopThermalLock, FALSE);
}

#if DBG
static
BOOLEAN
PopThermalLockHeld(VOID)
{
    return PopThermalLock.OwnerThread == KeGetCurrentThread();
}
#endif

static
NTSTATUS
PopThermalRequest(
    _In_ PPOP_THERMAL_ZONE Zone,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Done;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControlCode, Zone->DeviceObject, Input, InputLength, Output, OutputLength,
                                        FALSE, &Done, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->FileObject = Zone->FileObject;

    Status = IoCallDriver(Zone->DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status) && (IoStatus.Information < OutputLength))
        Status = STATUS_INVALID_DEVICE_REQUEST;
    return Status;
}

static
VOID
PopThermalSetCoolingMode(
    _Inout_ PPOP_THERMAL_ZONE Zone,
    _In_ UCHAR Mode)
{
    NTSTATUS Status;

    ASSERT(PopThermalLockHeld());
    ASSERT(Mode == ACTIVE_COOLING || Mode == PASSIVE_COOLING);

    Status = PopThermalRequest(Zone, IOCTL_THERMAL_SET_COOLING_POLICY, &Mode, sizeof(Mode), NULL, 0);
    if (NT_SUCCESS(Status))
        Zone->Mode = Mode;
    else
        DPRINT1("Thermal zone %p refused cooling policy %u: 0x%08lx\n", Zone, Mode, Status);
}

/* A critical trip point stops the machine at once; only the first zone to reach one starts the shutdown */
static
VOID
PopThermalCriticalShutdown(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!PopThermalLockHeld());

    if (InterlockedCompareExchange(&PopThermalShutdownStarted, TRUE, FALSE) != FALSE)
        return;

    /* TODO: the critical shutdown is not recorded for the next boot to report */
    Status = ZwInitiatePowerAction(PowerActionShutdownOff, PowerSystemShutdown, POWER_ACTION_CRITICAL, TRUE);
    if (!NT_SUCCESS(Status))
        DPRINT1("The critical thermal shutdown could not start: 0x%08lx\n", Status);
}

/* Above the hibernate trip point the machine hibernates, and shuts down when it cannot */
static
VOID
PopThermalAct(
    _In_ POP_THERMAL_ACTION Action)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!PopThermalLockHeld());

    if (Action == PopThermalHibernateAction)
    {
        Status = ZwInitiatePowerAction(PowerActionHibernate, PowerSystemHibernate, POWER_ACTION_CRITICAL, FALSE);
        if (NT_SUCCESS(Status))
            return;
        DPRINT1("The thermal hibernation failed: 0x%08lx\n", Status);
        Action = PopThermalShutdownAction;
    }
    if (Action == PopThermalShutdownAction)
        PopThermalCriticalShutdown();
}

static
VOID
PopThermalArmTimer(
    _Inout_ PPOP_THERMAL_ZONE Zone,
    _In_ ULONG Milliseconds)
{
    LARGE_INTEGER DueTime;

    ASSERT(PopThermalLockHeld());
    ASSERT(Milliseconds != 0);

    if (Zone->Removing)
        return;
    DueTime.QuadPart = -(LONGLONG)Milliseconds * 10000;
    KeSetTimer(&Zone->Timer, DueTime, &Zone->Dpc);
}

/* ACPI passive cooling: the performance drops by _TC1 * (Tn - Tn-1) + _TC2 * (Tn - _PSV) every _TSP */
static
VOID
PopThermalPassive(
    _Inout_ PPOP_THERMAL_ZONE Zone)
{
    PACPI_THERMAL_INFORMATION_EX Info = &Zone->Info;
    LONG Temperature = (LONG)Info->CurrentTemperature;
    LONG Trip = (LONG)Info->PassiveTripPoint;
    LONG Delta, Throttle, Minimum;
    UCHAR Limit;
    NTSTATUS Status;

    ASSERT(PopThermalLockHeld());
    ASSERT(Zone->Throttle >= 0 && Zone->Throttle <= POP_THERMAL_FULL_PERFORMANCE);

    if (!PopThermalTripPointValid(Info->PassiveTripPoint) || !Info->PassiveCoolingDevicesPresent)
        return;
    if (!Zone->Passive && Temperature < Trip)
        return;

    if (!Zone->Passive)
    {
        Zone->Passive = TRUE;
        Zone->LastTemperature = Info->CurrentTemperature;
        DPRINT1("Thermal zone %p reached its passive trip point %lu\n", Zone, Info->PassiveTripPoint);
    }

    /* FIXME: the step uses whole kelvins of the tenths the zone reports; the scaling Windows applies is unverified */
    Delta = ((LONG)Info->ThermalConstant1 * (Temperature - (LONG)Zone->LastTemperature) +
             (LONG)Info->ThermalConstant2 * (Temperature - Trip)) / 10;
    Minimum = (LONG)min(Info->MinimumThrottle, POP_THERMAL_FULL_PERFORMANCE);
    Throttle = Zone->Throttle - Delta;
    Throttle = max(Throttle, Minimum);
    Throttle = min(Throttle, POP_THERMAL_FULL_PERFORMANCE);
    Zone->LastTemperature = Info->CurrentTemperature;
    ASSERT(Throttle >= Minimum && Throttle <= POP_THERMAL_FULL_PERFORMANCE);

    if (Throttle != Zone->Throttle)
    {
        Limit = (UCHAR)Throttle;
        Status = PopThermalRequest(Zone, IOCTL_THERMAL_SET_PASSIVE_LIMIT, &Limit, sizeof(Limit), NULL, 0);
        if (!NT_SUCCESS(Status))
            DPRINT1("Thermal zone %p refused passive limit %ld: 0x%08lx\n", Zone, Throttle, Status);
        Zone->Throttle = Throttle;
    }

    if (Temperature < Trip && Zone->Throttle == POP_THERMAL_FULL_PERFORMANCE)
    {
        Zone->Passive = FALSE;
        DPRINT1("Thermal zone %p left its passive trip point\n", Zone);
        return;
    }
    PopThermalArmTimer(Zone, (Info->SamplingPeriod ? Info->SamplingPeriod : POP_THERMAL_DEFAULT_SAMPLING) * 100);
}

static
POP_THERMAL_ACTION
PopThermalApply(
    _Inout_ PPOP_THERMAL_ZONE Zone)
{
    POP_THERMAL_ACTION Action = PopThermalNoAction;
    PACPI_THERMAL_INFORMATION_EX Info = &Zone->Info;
    ULONG Temperature = Info->CurrentTemperature;
    UCHAR Level, Count;
    NTSTATUS Status;

    ASSERT(PopThermalLockHeld());
    ASSERT(!Zone->Removing);

    if (PopThermalTripPointValid(Info->CriticalTripPoint) && Temperature >= Info->CriticalTripPoint)
    {
        DPRINT1("Thermal zone %p is at %lu, its critical trip point is %lu (tenths of a kelvin): shutting down\n",
                Zone, Temperature, Info->CriticalTripPoint);
        return PopThermalShutdownAction;
    }

    if (!PopThermalTripPointValid(Info->S4TransitionTripPoint) || Temperature < Info->S4TransitionTripPoint)
    {
        Zone->Hibernate = FALSE;
    }
    else if (!Zone->Hibernate)
    {
        DPRINT1("Thermal zone %p is at %lu, its hibernate trip point is %lu (tenths of a kelvin): hibernating\n",
                Zone, Temperature, Info->S4TransitionTripPoint);
        Zone->Hibernate = TRUE;
        Action = PopThermalHibernateAction;
    }
    /* TODO: the thermal standby trip point (_CR3) does not put a modern standby system to sleep */

    /* _AC0 is the hottest point: the first one reached names the coolers to run, _ALx and above */
    Count = min(Info->ActiveTripPointCount, MAX_ACTIVE_COOLING_LEVELS);
    for (Level = 0; Level < Count; Level++)
    {
        if (PopThermalTripPointValid(Info->ActiveTripPoint[Level]) && Temperature >= Info->ActiveTripPoint[Level])
            break;
    }
    if (Count != 0 && Level != Zone->ActivePoint)
    {
        Status = PopThermalRequest(Zone, IOCTL_RUN_ACTIVE_COOLING_METHOD, &Level, sizeof(Level), NULL, 0);
        if (NT_SUCCESS(Status))
            Zone->ActivePoint = Level;
        else
            DPRINT1("Thermal zone %p refused active cooling level %u: 0x%08lx\n", Zone, Level, Status);
    }

    PopThermalPassive(Zone);

    if (!Zone->Passive && Info->PollingPeriod != 0)
        PopThermalArmTimer(Zone, Info->PollingPeriod);
    return Action;
}

static
VOID
PopThermalForget(
    _In_ _Post_invalid_ PPOP_THERMAL_ZONE Zone)
{
    PAGED_CODE();

    PopThermalAcquire();
    ASSERT(!Zone->Removing);
    ASSERT(PopCapabilities.ThermalControl);
    Zone->Removing = TRUE;
    RemoveEntryList(&Zone->Link);
    if (IsListEmpty(&PopThermalZones))
        PopCapabilities.ThermalControl = FALSE;
    PopThermalRelease();

    KeCancelTimer(&Zone->Timer);
    KeFlushQueuedDpcs();
    ExWaitForRundownProtectionRelease(&Zone->SampleRundown);
    ASSERT(Zone->SampleQueued == FALSE);

    ObDereferenceObject(Zone->FileObject);
    ExFreePoolWithTag(Zone, POP_THERMAL_TAG);
}

/* A zone that still reports the legacy layout has no hibernate or standby trip point */
static
BOOLEAN
PopThermalTakeInformation(
    _Inout_ PPOP_THERMAL_ZONE Zone)
{
    PTHERMAL_INFORMATION Legacy;
    ULONG Index;

    ASSERT(PopThermalLockHeld());
    ASSERT(!Zone->Removing);

    if (Zone->Information >= sizeof(ACPI_THERMAL_INFORMATION_EX))
    {
        Zone->Info = Zone->Buffer.Info;
        return TRUE;
    }
    if (Zone->Information < sizeof(THERMAL_INFORMATION))
        return FALSE;

    Legacy = (PTHERMAL_INFORMATION)&Zone->Buffer;
    RtlZeroMemory(&Zone->Info, sizeof(Zone->Info));
    Zone->Info.ThermalStamp = Legacy->ThermalStamp;
    Zone->Info.ThermalConstant1 = Legacy->ThermalConstant1;
    Zone->Info.ThermalConstant2 = Legacy->ThermalConstant2;
    Zone->Info.SamplingPeriod = Legacy->SamplingPeriod;
    Zone->Info.CurrentTemperature = Legacy->CurrentTemperature;
    Zone->Info.PassiveTripPoint = Legacy->PassiveTripPoint;
    Zone->Info.CriticalTripPoint = Legacy->CriticalTripPoint;
    Zone->Info.PassiveCoolingDevicesPresent = (Legacy->PassiveTripPoint != POP_THERMAL_NO_TRIP);
    Zone->Info.ThermalStandbyTripPoint = POP_THERMAL_NO_TRIP;
    Zone->Info.S4TransitionTripPoint = POP_THERMAL_NO_TRIP;
    Zone->Info.ActiveTripPointCount = min(Legacy->ActiveTripPointCount, MAX_ACTIVE_COOLING_LEVELS);
    for (Index = 0; Index < MAX_ACTIVE_COOLING_LEVELS; Index++)
        Zone->Info.ActiveTripPoint[Index] = Legacy->ActiveTripPoint[Index];
    return TRUE;
}

static
VOID
NTAPI
PopThermalWorker(
    _In_ PVOID Context)
{
    PPOP_THERMAL_ZONE Zone = Context;
    POP_THERMAL_ACTION Action = PopThermalNoAction;
    BOOLEAN Answered;

    PAGED_CODE();

    PopThermalAcquire();
    Answered = NT_SUCCESS(Zone->Status) && PopThermalTakeInformation(Zone);
    if (Answered)
        Action = PopThermalApply(Zone);
    PopThermalRelease();

    if (!Answered)
    {
        DPRINT1("Thermal zone %p stopped answering: 0x%08lx\n", Zone, Zone->Status);
        PopThermalForget(Zone);
        return;
    }
    PopThermalAct(Action);
    PopThermalListen(Zone);
}

/* Between the zone's own reports, its temperature is read every sampling or polling period */
static
VOID
NTAPI
PopThermalSampleWorker(
    _In_ PVOID Context)
{
    PPOP_THERMAL_ZONE Zone = Context;
    POP_THERMAL_ACTION Action = PopThermalNoAction;
    THERMAL_WAIT_READ Read;
    ULONG Temperature;
    LONG Queued;
    NTSTATUS Status;

    PAGED_CODE();

    Queued = InterlockedExchange(&Zone->SampleQueued, FALSE);
    ASSERT(Queued == TRUE);
    DBG_UNREFERENCED_LOCAL_VARIABLE(Queued);

    PopThermalAcquire();
    if (!Zone->Removing)
    {
        Read.Timeout = THERMAL_WAIT_READ_TIMEOUT_IMMEDIATE;
        Read.LowTemperature = 0;
        Read.HighTemperature = MAXULONG;
        Status = PopThermalRequest(Zone, IOCTL_THERMAL_READ_TEMPERATURE, &Read, sizeof(Read),
                                   &Temperature, sizeof(Temperature));
        if (NT_SUCCESS(Status))
        {
            Zone->Info.CurrentTemperature = Temperature;
            Action = PopThermalApply(Zone);
        }
        else
        {
            DPRINT1("Thermal zone %p temperature not read: 0x%08lx\n", Zone, Status);
        }
    }
    PopThermalRelease();

    PopThermalAct(Action);
    ExReleaseRundownProtection(&Zone->SampleRundown);
}

static KDEFERRED_ROUTINE PopThermalTimerDpc;

static
VOID
NTAPI
PopThermalTimerDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PPOP_THERMAL_ZONE Zone = Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    ASSERT(Zone != NULL);

    if (!ExAcquireRundownProtection(&Zone->SampleRundown))
        return;
    if (InterlockedCompareExchange(&Zone->SampleQueued, TRUE, FALSE) != FALSE)
    {
        ExReleaseRundownProtection(&Zone->SampleRundown);
        return;
    }
    ExQueueWorkItem(&Zone->SampleItem, DelayedWorkQueue);
}

static IO_COMPLETION_ROUTINE PopThermalComplete;

static
NTSTATUS
NTAPI
PopThermalComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PPOP_THERMAL_ZONE Zone = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Zone != NULL);

    Zone->Status = Irp->IoStatus.Status;
    Zone->Information = Irp->IoStatus.Information;
    IoFreeIrp(Irp);
    ExQueueWorkItem(&Zone->WorkItem, DelayedWorkQueue);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The zone completes the query once its stamp differs from the one given: a trip point or the temperature moved */
static
VOID
PopThermalListen(
    _Inout_ PPOP_THERMAL_ZONE Zone)
{
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    ASSERT(!PopThermalLockHeld());

    Irp = IoAllocateIrp(Zone->DeviceObject->StackSize, FALSE);
    if (Irp == NULL)
    {
        Zone->Status = STATUS_INSUFFICIENT_RESOURCES;
        ExQueueWorkItem(&Zone->WorkItem, DelayedWorkQueue);
        return;
    }

    RtlZeroMemory(&Zone->Buffer, sizeof(Zone->Buffer));
    Zone->Buffer.Stamp = Zone->Info.ThermalStamp;

    Irp->RequestorMode = KernelMode;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0;
    Irp->AssociatedIrp.SystemBuffer = &Zone->Buffer;

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = Zone->FileObject;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_THERMAL_QUERY_INFORMATION;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(ULONG);
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(ACPI_THERMAL_INFORMATION_EX);

    IoSetCompletionRoutine(Irp, PopThermalComplete, Zone, TRUE, TRUE, TRUE);
    IoCallDriver(Zone->DeviceObject, Irp);
}

static
VOID
PopThermalWatch(
    _In_ PUNICODE_STRING SymbolicLinkName)
{
    PPOP_THERMAL_ZONE Zone;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoGetDeviceObjectPointer(SymbolicLinkName, FILE_READ_DATA, &FileObject, &DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("%wZ not opened: 0x%08lx\n", SymbolicLinkName, Status);
        return;
    }

    Zone = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Zone), POP_THERMAL_TAG);
    if (Zone == NULL)
    {
        ObDereferenceObject(FileObject);
        return;
    }

    Zone->DeviceObject = DeviceObject;
    Zone->FileObject = FileObject;
    Zone->ActivePoint = POP_THERMAL_NO_ACTIVE_POINT;
    Zone->Throttle = POP_THERMAL_FULL_PERFORMANCE;
    ExInitializeWorkItem(&Zone->WorkItem, PopThermalWorker, Zone);
    ExInitializeWorkItem(&Zone->SampleItem, PopThermalSampleWorker, Zone);
    ExInitializeRundownProtection(&Zone->SampleRundown);
    KeInitializeTimer(&Zone->Timer);
    KeInitializeDpc(&Zone->Dpc, PopThermalTimerDpc, Zone);

    PopThermalAcquire();
    for (Entry = PopThermalZones.Flink; Entry != &PopThermalZones; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, POP_THERMAL_ZONE, Link)->DeviceObject == DeviceObject)
            break;
    }
    if (Entry != &PopThermalZones)
    {
        PopThermalRelease();
        ObDereferenceObject(FileObject);
        ExFreePoolWithTag(Zone, POP_THERMAL_TAG);
        return;
    }
    InsertTailList(&PopThermalZones, &Zone->Link);
    PopCapabilities.ThermalControl = TRUE;
    PopThermalSetCoolingMode(Zone, PopThermalCoolingMode);
    PopThermalRelease();

    DPRINT1("Thermal zone %p watched on %wZ\n", Zone, SymbolicLinkName);
    PopThermalListen(Zone);
}

static
NTSTATUS
NTAPI
PopThermalInterfaceChange(
    _In_ PVOID NotificationStructure,
    _In_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;

    UNREFERENCED_PARAMETER(Context);

    PAGED_CODE();

    /* A zone that goes away fails its pending query, which ends its watch */
    /* TODO: a query to remove a watched zone is not answered by letting its file object go */
    if (IsEqualGUIDAligned(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
        PopThermalWatch(Notification->SymbolicLinkName);

    return STATUS_SUCCESS;
}

/* The system cooling policy setting is the _SCP mode, 0 active and 1 passive, and every change goes to every zone */
static
NTSTATUS
NTAPI
PopThermalCoolingChanged(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    PLIST_ENTRY Entry;
    ULONG Mode;

    UNREFERENCED_PARAMETER(SettingGuid);
    UNREFERENCED_PARAMETER(Context);

    PAGED_CODE();

    if (ValueLength != sizeof(ULONG) || Value == NULL)
        return STATUS_INVALID_PARAMETER;
    Mode = *(PULONG)Value;
    if (Mode != ACTIVE_COOLING && Mode != PASSIVE_COOLING)
        return STATUS_INVALID_PARAMETER;

    PopThermalAcquire();
    PopThermalCoolingMode = (UCHAR)Mode;
    for (Entry = PopThermalZones.Flink; Entry != &PopThermalZones; Entry = Entry->Flink)
        PopThermalSetCoolingMode(CONTAINING_RECORD(Entry, POP_THERMAL_ZONE, Link), (UCHAR)Mode);
    PopThermalRelease();
    return STATUS_SUCCESS;
}

VOID
NTAPI
PopInitializeThermalZones(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();

    KeInitializeMutex(&PopThermalLock, 0);
    InitializeListHead(&PopThermalZones);

    Status = PoRegisterPowerSettingCallback(NULL, &GUID_SYSTEM_COOLING_POLICY, PopThermalCoolingChanged, NULL,
                                            &PopThermalCoolingWatch);
    if (!NT_SUCCESS(Status))
        DPRINT1("Thermal zones do not follow the cooling policy: 0x%08lx\n", Status);

    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&GUID_DEVICE_THERMAL_ZONE,
                                            IopRootDriverObject,
                                            PopThermalInterfaceChange,
                                            NULL,
                                            &PopThermalZoneNotification);
    if (!NT_SUCCESS(Status))
        DPRINT1("Thermal zones are not watched: 0x%08lx\n", Status);
}
