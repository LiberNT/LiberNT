/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power source, as the system batteries report it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <batclass.h>
#define NDEBUG
#include <debug.h>

#define POP_SOURCE_TAG              'sSoP'
#define POP_SOURCE_WAIT_FOREVER     MAXULONG

typedef enum _POP_SOURCE_WAIT
{
    PopSourceWaitTag,
    PopSourceWaitStatus
} POP_SOURCE_WAIT;

typedef struct _POP_SOURCE_BATTERY
{
    LIST_ENTRY Link;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    WORK_QUEUE_ITEM WorkItem;
    POP_SOURCE_WAIT Wait;
    NTSTATUS Status;
    ULONG_PTR Information;
    ULONG Tag;
    ULONG PowerState;
    ULONG Capacity;
    BOOLEAN Known;
    union
    {
        ULONG Timeout;
        ULONG Tag;
        BATTERY_WAIT_STATUS WaitStatus;
        BATTERY_STATUS Status;
    } Buffer;
} POP_SOURCE_BATTERY, *PPOP_SOURCE_BATTERY;

static LIST_ENTRY PopSourceBatteries;
static KGUARDED_MUTEX PopSourceLock;
static PVOID PopSourceNotification;
static ULONG PopSourceCurrent = PoAc;

/* The batteries are queried while it is held, so their requests must still be able to complete */
static KMUTEX PopSourceSaverLock;
static ULONG PopSourceSaverStatus = MAXULONG;
static PVOID PopSourceThresholdWatch;

static
VOID
PopSourceListen(
    _Inout_ PPOP_SOURCE_BATTERY Battery);

/* A request built for the current thread: the guarded mutex is not held, so its completion can be delivered */
static
NTSTATUS
PopSourceQuery(
    _In_ PPOP_SOURCE_BATTERY Battery,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Done;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Done, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControlCode,
                                        Battery->DeviceObject,
                                        Input,
                                        InputLength,
                                        Output,
                                        OutputLength,
                                        FALSE,
                                        &Done,
                                        &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->FileObject = Battery->FileObject;

    Status = IoCallDriver(Battery->DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    if (NT_SUCCESS(Status) && (IoStatus.Information < OutputLength))
        Status = STATUS_INVALID_DEVICE_REQUEST;

    return Status;
}

/* No system battery means the machine runs from the mains; one that reports AC power means the same */
static
VOID
PopSourceDecide(VOID)
{
    PPOP_SOURCE_BATTERY Battery;
    PLIST_ENTRY Entry;
    BOOLEAN AnyBattery = FALSE;
    BOOLEAN AcOnLine = FALSE;
    ULONG Source, Told;

    PAGED_CODE();

    KeAcquireGuardedMutex(&PopSourceLock);
    for (Entry = PopSourceBatteries.Flink; Entry != &PopSourceBatteries; Entry = Entry->Flink)
    {
        Battery = CONTAINING_RECORD(Entry, POP_SOURCE_BATTERY, Link);
        if (!Battery->Known)
            continue;

        AnyBattery = TRUE;
        AcOnLine |= ((Battery->PowerState & BATTERY_POWER_ON_LINE) != 0);
    }

    Source = (!AnyBattery || AcOnLine) ? PoAc : PoDc;
    if (Source == PopSourceCurrent)
    {
        KeReleaseGuardedMutex(&PopSourceLock);
        return;
    }

    PopSourceCurrent = Source;
    KeReleaseGuardedMutex(&PopSourceLock);

    /* Another thread can decide again before this one has told its own decision, so the last one tells what holds */
    do
    {
        Told = Source;
        DPRINT1("The machine now runs on %s power\n", (Told == PoAc) ? "AC" : "battery");
        PopSetPowerSource((SYSTEM_POWER_CONDITION)Told);

        KeAcquireGuardedMutex(&PopSourceLock);
        Source = PopSourceCurrent;
        KeReleaseGuardedMutex(&PopSourceLock);
    } while (Source != Told);
}

/* Energy saver is on while the machine runs on battery power and the charge is at or below the threshold; 0 never engages it */
/* TODO: Windows decides energy saver in the Power service, which has no counterpart here */
/* FIXME: the threshold for mains power is not followed; energy saver engages on battery power only */
static
VOID
PopSourceUpdateEnergySaver(VOID)
{
    SYSTEM_BATTERY_STATE State;
    ULONG Threshold = 0, Percent = MAXULONG, Status, Legacy, Source;

    PAGED_CODE();

    KeWaitForSingleObject(&PopSourceSaverLock, Executive, KernelMode, FALSE, NULL);

    RtlZeroMemory(&State, sizeof(State));
    PopQueryBatteryState(&State);
    if (State.BatteryPresent && State.MaxCapacity != 0)
    {
        Percent = (ULONG)((100ULL * min(State.RemainingCapacity, State.MaxCapacity) + State.MaxCapacity / 2) /
                          State.MaxCapacity);
    }
    (VOID)PopReadPowerSetting(&GUID_ENERGY_SAVER_BATTERY_THRESHOLD, &Threshold, sizeof(Threshold));

    KeAcquireGuardedMutex(&PopSourceLock);
    Source = PopSourceCurrent;
    KeReleaseGuardedMutex(&PopSourceLock);

    Status = (Source == PoDc && Threshold != 0 && Percent <= Threshold) ? ENERGY_SAVER_HIGH_SAVINGS : ENERGY_SAVER_OFF;
    if (Status != PopSourceSaverStatus)
    {
        if (PopSourceSaverStatus != MAXULONG)
            DPRINT1("Energy saver %s: battery at %lu%%, threshold %lu%%\n", Status ? "on" : "off", Percent, Threshold);
        PopSourceSaverStatus = Status;
        Legacy = (Status != ENERGY_SAVER_OFF);
        PopSetPowerSettingValue(&GUID_ENERGY_SAVER_STATUS, PoAc, &Status, sizeof(Status));
        PopSetPowerSettingValue(&GUID_ENERGY_SAVER_STATUS, PoDc, &Status, sizeof(Status));
        PopSetPowerSettingValue(&GUID_POWER_SAVING_STATUS, PoAc, &Legacy, sizeof(Legacy));
        PopSetPowerSettingValue(&GUID_POWER_SAVING_STATUS, PoDc, &Legacy, sizeof(Legacy));
    }

    KeReleaseMutex(&PopSourceSaverLock, FALSE);
}

static
NTSTATUS
NTAPI
PopSourceThresholdChanged(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(SettingGuid);
    UNREFERENCED_PARAMETER(Value);
    UNREFERENCED_PARAMETER(ValueLength);
    UNREFERENCED_PARAMETER(Context);

    PAGED_CODE();

    PopSourceUpdateEnergySaver();
    return STATUS_SUCCESS;
}

static
VOID
PopSourceForget(
    _In_ _Post_invalid_ PPOP_SOURCE_BATTERY Battery)
{
    PAGED_CODE();

    KeAcquireGuardedMutex(&PopSourceLock);
    ASSERT(PopCapabilities.SystemBatteriesPresent);
    RemoveEntryList(&Battery->Link);
    if (IsListEmpty(&PopSourceBatteries))
        PopCapabilities.SystemBatteriesPresent = FALSE;
    KeReleaseGuardedMutex(&PopSourceLock);

    ObDereferenceObject(Battery->FileObject);
    ExFreePoolWithTag(Battery, POP_SOURCE_TAG);
    PopSourceDecide();
    PopSourceUpdateEnergySaver();
}

/* A battery with a new tag is asked again what it is and what it reports before its changes are awaited */
static
BOOLEAN
PopSourceIdentify(
    _Inout_ PPOP_SOURCE_BATTERY Battery)
{
    BATTERY_QUERY_INFORMATION Query;
    BATTERY_INFORMATION Information;
    BATTERY_WAIT_STATUS Wait;
    BATTERY_STATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&Query, sizeof(Query));
    Query.BatteryTag = Battery->Tag;
    Query.InformationLevel = BatteryInformation;
    if (!NT_SUCCESS(PopSourceQuery(Battery, IOCTL_BATTERY_QUERY_INFORMATION, &Query, sizeof(Query),
                                   &Information, sizeof(Information))) ||
        !(Information.Capabilities & BATTERY_SYSTEM_BATTERY))
    {
        return FALSE;
    }

    RtlZeroMemory(&Wait, sizeof(Wait));
    Wait.BatteryTag = Battery->Tag;
    if (!NT_SUCCESS(PopSourceQuery(Battery, IOCTL_BATTERY_QUERY_STATUS, &Wait, sizeof(Wait),
                                   &Status, sizeof(Status))))
    {
        return FALSE;
    }

    KeAcquireGuardedMutex(&PopSourceLock);
    Battery->PowerState = Status.PowerState;
    Battery->Capacity = Status.Capacity;
    Battery->Known = TRUE;
    KeReleaseGuardedMutex(&PopSourceLock);
    return TRUE;
}

static
VOID
NTAPI
PopSourceWorker(
    _In_ PVOID Context)
{
    PPOP_SOURCE_BATTERY Battery = Context;

    PAGED_CODE();

    if (Battery->Wait == PopSourceWaitTag)
    {
        if (!NT_SUCCESS(Battery->Status) || (Battery->Information < sizeof(ULONG)) ||
            (Battery->Buffer.Tag == BATTERY_TAG_INVALID))
        {
            DPRINT1("A battery stopped answering: 0x%08lx\n", Battery->Status);
            PopSourceForget(Battery);
            return;
        }

        Battery->Tag = Battery->Buffer.Tag;
        if (!PopSourceIdentify(Battery))
        {
            PopSourceForget(Battery);
            return;
        }

        Battery->Wait = PopSourceWaitStatus;
    }
    else if (NT_SUCCESS(Battery->Status) && (Battery->Information >= sizeof(BATTERY_STATUS)))
    {
        KeAcquireGuardedMutex(&PopSourceLock);
        Battery->PowerState = Battery->Buffer.Status.PowerState;
        Battery->Capacity = Battery->Buffer.Status.Capacity;
        KeReleaseGuardedMutex(&PopSourceLock);
    }
    else if (Battery->Status == STATUS_NO_SUCH_DEVICE)
    {
        /* The tag changed: the battery left its bay, or another took its place */
        KeAcquireGuardedMutex(&PopSourceLock);
        Battery->Known = FALSE;
        KeReleaseGuardedMutex(&PopSourceLock);
        Battery->Wait = PopSourceWaitTag;
    }
    else
    {
        DPRINT1("A battery stopped reporting its status: 0x%08lx\n", Battery->Status);
        PopSourceForget(Battery);
        return;
    }

    PopSourceDecide();
    PopSourceUpdateEnergySaver();
    PopSourceListen(Battery);
}

static IO_COMPLETION_ROUTINE PopSourceComplete;

static
NTSTATUS
NTAPI
PopSourceComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PPOP_SOURCE_BATTERY Battery = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Battery != NULL);

    Battery->Status = Irp->IoStatus.Status;
    Battery->Information = Irp->IoStatus.Information;
    IoFreeIrp(Irp);
    ExQueueWorkItem(&Battery->WorkItem, DelayedWorkQueue);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The battery class completes a wait once the tag exists, or once the power state differs from the one given */
static
VOID
PopSourceListen(
    _Inout_ PPOP_SOURCE_BATTERY Battery)
{
    PIO_STACK_LOCATION Stack;
    ULONG InputLength, OutputLength, IoControlCode;
    PIRP Irp;

    Irp = IoAllocateIrp(Battery->DeviceObject->StackSize, FALSE);
    if (Irp == NULL)
    {
        Battery->Status = STATUS_INSUFFICIENT_RESOURCES;
        Battery->Wait = PopSourceWaitStatus;
        ExQueueWorkItem(&Battery->WorkItem, DelayedWorkQueue);
        return;
    }

    RtlZeroMemory(&Battery->Buffer, sizeof(Battery->Buffer));
    if (Battery->Wait == PopSourceWaitTag)
    {
        IoControlCode = IOCTL_BATTERY_QUERY_TAG;
        Battery->Buffer.Timeout = POP_SOURCE_WAIT_FOREVER;
        InputLength = sizeof(ULONG);
        OutputLength = sizeof(ULONG);
    }
    else
    {
        IoControlCode = IOCTL_BATTERY_QUERY_STATUS;
        Battery->Buffer.WaitStatus.BatteryTag = Battery->Tag;
        Battery->Buffer.WaitStatus.Timeout = POP_SOURCE_WAIT_FOREVER;
        Battery->Buffer.WaitStatus.PowerState = Battery->PowerState;
        Battery->Buffer.WaitStatus.LowCapacity = 0;
        Battery->Buffer.WaitStatus.HighCapacity = BATTERY_UNKNOWN_CAPACITY;
        /* A known charge is awaited too, for energy saver to follow it */
        if (Battery->Capacity != BATTERY_UNKNOWN_CAPACITY)
        {
            Battery->Buffer.WaitStatus.LowCapacity = Battery->Capacity;
            Battery->Buffer.WaitStatus.HighCapacity = Battery->Capacity;
        }
        InputLength = sizeof(BATTERY_WAIT_STATUS);
        OutputLength = sizeof(BATTERY_STATUS);
    }

    Irp->RequestorMode = KernelMode;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0;
    Irp->AssociatedIrp.SystemBuffer = &Battery->Buffer;

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = Battery->FileObject;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;

    IoSetCompletionRoutine(Irp, PopSourceComplete, Battery, TRUE, TRUE, TRUE);
    IoCallDriver(Battery->DeviceObject, Irp);
}

static
VOID
PopSourceWatch(
    _In_ PUNICODE_STRING SymbolicLinkName)
{
    PPOP_SOURCE_BATTERY Battery;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoGetDeviceObjectPointer(SymbolicLinkName, FILE_READ_DATA, &FileObject, &DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("%wZ not opened: 0x%08lx\n", SymbolicLinkName, Status);
        return;
    }

    Battery = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Battery), POP_SOURCE_TAG);
    if (Battery == NULL)
    {
        ObDereferenceObject(FileObject);
        return;
    }

    Battery->DeviceObject = DeviceObject;
    Battery->FileObject = FileObject;
    Battery->Wait = PopSourceWaitTag;
    ExInitializeWorkItem(&Battery->WorkItem, PopSourceWorker, Battery);

    /* A battery device counts as a system battery while its bay is empty */
    KeAcquireGuardedMutex(&PopSourceLock);
    InsertTailList(&PopSourceBatteries, &Battery->Link);
    PopCapabilities.SystemBatteriesPresent = TRUE;
    KeReleaseGuardedMutex(&PopSourceLock);

    DPRINT1("Battery watched on %wZ\n", SymbolicLinkName);
    PopSourceListen(Battery);
}

static
NTSTATUS
NTAPI
PopSourceInterfaceChange(
    _In_ PVOID NotificationStructure,
    _In_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;

    UNREFERENCED_PARAMETER(Context);

    PAGED_CODE();

    /* A battery that goes away fails its pending request, which ends its watch */
    /* TODO: a query to remove a watched battery is not answered by letting its file object go */
    if (IsEqualGUIDAligned(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
        PopSourceWatch(Notification->SymbolicLinkName);

    return STATUS_SUCCESS;
}

VOID
NTAPI
PopInitializePowerSource(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();

    InitializeListHead(&PopSourceBatteries);
    KeInitializeGuardedMutex(&PopSourceLock);
    KeInitializeMutex(&PopSourceSaverLock, 0);
    PopSourceUpdateEnergySaver();
    (VOID)PoRegisterPowerSettingCallback(NULL, &GUID_ENERGY_SAVER_BATTERY_THRESHOLD, PopSourceThresholdChanged, NULL,
                                         &PopSourceThresholdWatch);

    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&GUID_DEVICE_BATTERY,
                                            IopRootDriverObject,
                                            PopSourceInterfaceChange,
                                            NULL,
                                            &PopSourceNotification);
    if (!NT_SUCCESS(Status))
        DPRINT1("Batteries are not watched: 0x%08lx\n", Status);
}
