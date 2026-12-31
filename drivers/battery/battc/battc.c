/*
 * PROJECT:         ReactOS Kernel
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            drivers/battery/battc/battc.c
 * PURPOSE:         Battery Class Driver
 * PROGRAMMERS:     Cameron Gutman (cameron.gutman@reactos.org)
 *                  Ahmed ARIF (arif.ing@outlook.com)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <battc.h>

#define NDEBUG
#include <debug.h>

static IO_CSQ_INSERT_IRP BattcCsqInsertIrp;
static IO_CSQ_REMOVE_IRP BattcCsqRemoveIrp;
static IO_CSQ_PEEK_NEXT_IRP BattcCsqPeekNextIrp;
static IO_CSQ_ACQUIRE_LOCK BattcCsqAcquireLock;
static IO_CSQ_RELEASE_LOCK BattcCsqReleaseLock;
static IO_CSQ_COMPLETE_CANCELED_IRP BattcCsqCompleteCanceledIrp;
static KDEFERRED_ROUTINE BattcWaitTimerDpc;
static WORKER_THREAD_ROUTINE BattcWaitWorker;

static const GUID *BattcWmiGuids[] =
{
    &BATTERY_STATUS_WMI_GUID,
    &BATTERY_RUNTIME_WMI_GUID,
    &BATTERY_TEMPERATURE_WMI_GUID,
    &BATTERY_FULL_CHARGED_CAPACITY_WMI_GUID,
    &BATTERY_CYCLE_COUNT_WMI_GUID,
    &BATTERY_STATIC_DATA_WMI_GUID
};

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);

    return STATUS_SUCCESS;
}

static
VOID
BattcRelease(
    _Inout_ PBATTC_DEVICE Device)
{
    LONG References;

    References = InterlockedDecrement(&Device->References);
    ASSERT(References >= 0);
    if (References == 0)
        KeSetEvent(&Device->Released, IO_NO_INCREMENT, FALSE);
}

static
BOOLEAN
BattcAcquire(
    _Inout_ PBATTC_DEVICE Device)
{
    InterlockedIncrement(&Device->References);
    if (!Device->Removing)
        return TRUE;

    BattcRelease(Device);
    return FALSE;
}

static
VOID
BattcCompleteIrp(
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
VOID
BattcCompleteWait(
    _Inout_ PBATTC_DEVICE Device,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    BattcCompleteIrp(Irp, Status, Information);
    BattcRelease(Device);
}

static
VOID
BattcSetDeadline(
    _Inout_ PIRP Irp,
    _In_ ULONGLONG Deadline)
{
    Irp->Tail.Overlay.DriverContext[0] = (PVOID)(ULONG_PTR)(ULONG)Deadline;
    Irp->Tail.Overlay.DriverContext[1] = (PVOID)(ULONG_PTR)(ULONG)(Deadline >> 32);
}

static
ULONGLONG
BattcGetDeadline(
    _In_ PIRP Irp)
{
    return ((ULONGLONG)(ULONG)(ULONG_PTR)Irp->Tail.Overlay.DriverContext[1] << 32) |
           (ULONG)(ULONG_PTR)Irp->Tail.Overlay.DriverContext[0];
}

static
BOOLEAN
BattcTakeFirstLook(
    _Inout_ PIRP Irp)
{
    BOOLEAN First;

    First = Irp->Tail.Overlay.DriverContext[2] == NULL;
    Irp->Tail.Overlay.DriverContext[2] = (PVOID)(ULONG_PTR)1;
    return First;
}

static
ULONG
BattcRequestCode(
    _In_ PIRP Irp)
{
    return IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode;
}

static
VOID
NTAPI
BattcCsqInsertIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    PBATTC_DEVICE Device = CONTAINING_RECORD(Csq, BATTC_DEVICE, WaitQueue);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(BattcRequestCode(Irp) == IOCTL_BATTERY_QUERY_TAG || BattcRequestCode(Irp) == IOCTL_BATTERY_QUERY_STATUS);

    InsertTailList(&Device->WaitList, &Irp->Tail.Overlay.ListEntry);
}

static
VOID
NTAPI
BattcCsqRemoveIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Csq);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
}

static
PIRP
NTAPI
BattcCsqPeekNextIrp(
    _In_ PIO_CSQ Csq,
    _In_opt_ PIRP Irp,
    _In_opt_ PVOID PeekContext)
{
    PBATTC_DEVICE Device = CONTAINING_RECORD(Csq, BATTC_DEVICE, WaitQueue);
    PLIST_ENTRY Entry;

    UNREFERENCED_PARAMETER(PeekContext);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    Entry = Irp != NULL ? Irp->Tail.Overlay.ListEntry.Flink : Device->WaitList.Flink;
    if (Entry == &Device->WaitList)
        return NULL;

    return CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
}

_IRQL_raises_(DISPATCH_LEVEL)
static
VOID
NTAPI
BattcCsqAcquireLock(
    _In_ PIO_CSQ Csq,
    _Out_ _At_(*Irql, _IRQL_saves_) PKIRQL Irql)
{
    KeAcquireSpinLock(&CONTAINING_RECORD(Csq, BATTC_DEVICE, WaitQueue)->QueueLock, Irql);
}

_IRQL_requires_(DISPATCH_LEVEL)
static
VOID
NTAPI
BattcCsqReleaseLock(
    _In_ PIO_CSQ Csq,
    _In_ _IRQL_restores_ KIRQL Irql)
{
    KeReleaseSpinLock(&CONTAINING_RECORD(Csq, BATTC_DEVICE, WaitQueue)->QueueLock, Irql);
}

static
VOID
NTAPI
BattcCsqCompleteCanceledIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    BattcCompleteWait(CONTAINING_RECORD(Csq, BATTC_DEVICE, WaitQueue), Irp, STATUS_CANCELLED, 0);
}

static
NTSTATUS
BattcReadStatus(
    _Inout_ PBATTC_DEVICE Device,
    _In_ ULONG Tag,
    _In_ ULONGLONG Now,
    _In_ BOOLEAN Force,
    _Out_ PBATTERY_STATUS BatteryStatus)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (Device->StatusValid &&
        Device->StatusTag == Tag &&
        Now < Device->StatusTime + BATTC_NOTIFY_INTERVAL &&
        (!Force || Device->StatusPass == Device->PassNumber))
    {
        ASSERT(Device->StatusTime <= Now);
        *BatteryStatus = Device->LastStatus;
        return STATUS_SUCCESS;
    }

    RtlZeroMemory(BatteryStatus, sizeof(*BatteryStatus));
    Status = Device->MiniportInfo.QueryStatus(Device->MiniportInfo.Context, Tag, BatteryStatus);
    Device->StatusValid = NT_SUCCESS(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Device->LastStatus = *BatteryStatus;
    Device->StatusTag = Tag;
    Device->StatusTime = Now;
    Device->StatusPass = Device->PassNumber;
    return STATUS_SUCCESS;
}

static
NTSTATUS
BattcDecideTagWait(
    _Inout_ PBATTC_DEVICE Device,
    _Out_ PULONG BatteryTag,
    _In_ BOOLEAN Expired)
{
    ULONG Tag = BATTERY_TAG_INVALID;
    NTSTATUS Status;

    PAGED_CODE();

    if (Device->TagState != BattcTagNone)
    {
        Status = Device->MiniportInfo.QueryTag(Device->MiniportInfo.Context, &Tag);
        if (NT_SUCCESS(Status) && Tag != BATTERY_TAG_INVALID)
        {
            Device->CachedTag = Tag;
            Device->TagState = BattcTagCached;
            *BatteryTag = Tag;
            return STATUS_SUCCESS;
        }

        Device->TagState = BattcTagNone;
        Device->StatusValid = FALSE;
    }

    if (!Expired)
        return STATUS_PENDING;

    *BatteryTag = BATTERY_TAG_INVALID;
    return STATUS_NO_SUCH_DEVICE;
}

static
NTSTATUS
BattcDecideStatusWait(
    _Inout_ PBATTC_DEVICE Device,
    _Inout_ PIRP Irp,
    _In_ ULONGLONG Now,
    _In_ BOOLEAN Expired,
    _In_ BOOLEAN Refresh,
    _In_ BOOLEAN Recheck)
{
    BATTERY_WAIT_STATUS Wait = *(PBATTERY_WAIT_STATUS)Irp->AssociatedIrp.SystemBuffer;
    BATTERY_STATUS BatteryStatus;
    NTSTATUS Status;

    PAGED_CODE();

    if (Device->TagState != BattcTagCached || Wait.BatteryTag != Device->CachedTag)
        return STATUS_NO_SUCH_DEVICE;

    if (!BattcTakeFirstLook(Irp) && !Recheck && !Expired)
        return STATUS_PENDING;

    Status = BattcReadStatus(Device, Wait.BatteryTag, Now, Refresh, &BatteryStatus);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Expired &&
        BatteryStatus.PowerState == Wait.PowerState &&
        BatteryStatus.Capacity >= Wait.LowCapacity &&
        BatteryStatus.Capacity <= Wait.HighCapacity)
    {
        return STATUS_PENDING;
    }

    *(PBATTERY_STATUS)Irp->AssociatedIrp.SystemBuffer = BatteryStatus;
    return STATUS_SUCCESS;
}

static
VOID
BattcQueueWaitPass(
    _Inout_ PBATTC_DEVICE Device)
{
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(&Device->PassLock, &Irql);
    if (Device->PassQueued)
    {
        Device->PassAgain = TRUE;
    }
    else if (!Device->PassClosed)
    {
        Device->PassQueued = TRUE;
        KeClearEvent(&Device->PassIdle);
        ExQueueWorkItem(&Device->PassWorkItem, DelayedWorkQueue);
    }
    KeReleaseSpinLock(&Device->PassLock, Irql);
}

static
VOID
NTAPI
BattcWaitTimerDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    ASSERT(DeferredContext != NULL);

    BattcQueueWaitPass(DeferredContext);
}

static
VOID
BattcArmStatusNotify(
    _Inout_ PBATTC_DEVICE Device,
    _In_ PBATTERY_WAIT_STATUS Wait)
{
    BATTERY_NOTIFY Notify;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    PAGED_CODE();

    if (Device->NotifySet &&
        Device->ArmedArrivals == Device->StatusArrivals &&
        Device->NotifyWait.BatteryTag == Wait->BatteryTag &&
        Device->NotifyWait.PowerState == Wait->PowerState &&
        Device->NotifyWait.LowCapacity == Wait->LowCapacity &&
        Device->NotifyWait.HighCapacity == Wait->HighCapacity)
    {
        return;
    }

    Notify.PowerState = Wait->PowerState;
    Notify.LowCapacity = Wait->LowCapacity;
    Notify.HighCapacity = Wait->HighCapacity;
    Device->ArmedArrivals = Device->StatusArrivals;
    if (Device->MiniportInfo.SetStatusNotify != NULL)
        Status = Device->MiniportInfo.SetStatusNotify(Device->MiniportInfo.Context, Wait->BatteryTag, &Notify);
    Device->NotifySet = NT_SUCCESS(Status);
    Device->NotifyWait = *Wait;
}

static
VOID
BattcAbortWaits(
    _Inout_ PBATTC_DEVICE Device)
{
    PIRP Irp;

    while ((Irp = IoCsqRemoveNextIrp(&Device->WaitQueue, NULL)) != NULL)
        BattcCompleteWait(Device, Irp, STATUS_DEVICE_REMOVED, 0);
}

static
VOID
BattcRunWaitPass(
    _Inout_ PBATTC_DEVICE Device)
{
    BATTERY_WAIT_STATUS Armed;
    PBATTERY_WAIT_STATUS Wait;
    LARGE_INTEGER DueTime;
    LIST_ENTRY Pending;
    ULONGLONG Now, Next = BATTC_WAIT_FOREVER;
    ULONG StatusWaits = 0, Length;
    BOOLEAN IsStatus, Expired, Refresh, Updated;
    BOOLEAN Mixed = FALSE, Notified = FALSE, StatusDone = FALSE;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    if (Device->Removing)
    {
        BattcAbortWaits(Device);
        return;
    }

    Device->PassNumber++;
    Now = KeQueryInterruptTime();
    if (Device->TagNotified)
    {
        if (Device->LastNotify == 0 || Now >= Device->LastNotify + BATTC_NOTIFY_INTERVAL)
        {
            Notified = InterlockedExchange(&Device->TagNotified, FALSE) != FALSE;
            Device->LastNotify = Now;
        }
        else
        {
            Next = Device->LastNotify + BATTC_NOTIFY_INTERVAL;
        }
    }

    if (Notified && Device->TagState == BattcTagNone)
        Device->TagState = BattcTagUnknown;
    Updated = InterlockedExchange(&Device->UpdateRequested, FALSE) != FALSE;
    if (Notified || Updated)
        Device->NotifySet = FALSE;

    Refresh = Notified || (Device->NextPoll != 0 && Now >= Device->NextPoll);

    InitializeListHead(&Pending);
    while ((Irp = IoCsqRemoveNextIrp(&Device->WaitQueue, NULL)) != NULL)
        InsertTailList(&Pending, &Irp->Tail.Overlay.ListEntry);

    RtlZeroMemory(&Armed, sizeof(Armed));
    while (!IsListEmpty(&Pending))
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&Pending), IRP, Tail.Overlay.ListEntry);
        IsStatus = BattcRequestCode(Irp) == IOCTL_BATTERY_QUERY_STATUS;
        Expired = Now >= BattcGetDeadline(Irp);
        if (IsStatus)
        {
            Status = BattcDecideStatusWait(Device, Irp, Now, Expired, Refresh, Refresh || Updated);
            Length = NT_SUCCESS(Status) ? sizeof(BATTERY_STATUS) : 0;
        }
        else
        {
            Status = BattcDecideTagWait(Device, Irp->AssociatedIrp.SystemBuffer, Expired);
            Length = sizeof(ULONG);
        }

        if (Status != STATUS_PENDING)
        {
            if (IsStatus && NT_SUCCESS(Status))
                StatusDone = TRUE;
            BattcCompleteWait(Device, Irp, Status, Length);
            continue;
        }

        Next = min(Next, BattcGetDeadline(Irp));
        if (IsStatus)
        {
            Wait = Irp->AssociatedIrp.SystemBuffer;
            if (StatusWaits++ == 0)
            {
                Armed = *Wait;
            }
            else if (Wait->BatteryTag != Armed.BatteryTag || Wait->PowerState != Armed.PowerState)
            {
                Mixed = TRUE;
            }
            else
            {
                Armed.LowCapacity = max(Armed.LowCapacity, Wait->LowCapacity);
                Armed.HighCapacity = min(Armed.HighCapacity, Wait->HighCapacity);
            }
        }

        IoCsqInsertIrp(&Device->WaitQueue, Irp, NULL);
    }

    if (StatusWaits != 0)
    {
        ASSERT(Armed.LowCapacity <= Armed.HighCapacity || Mixed);
        BattcArmStatusNotify(Device, &Armed);
        if (!Device->NotifySet || Mixed)
        {
            if (Device->NextPoll == 0 || Refresh)
                Device->NextPoll = Now + BATTC_POLL_INTERVAL;
            Next = min(Next, Device->NextPoll);
        }
        else
        {
            Device->NextPoll = 0;
        }
    }
    else
    {
        Device->NextPoll = 0;
        if (StatusDone || Notified)
        {
            Device->NotifySet = FALSE;
            if (Device->MiniportInfo.DisableStatusNotify != NULL)
            {
                Status = Device->MiniportInfo.DisableStatusNotify(Device->MiniportInfo.Context);
                if (!NT_SUCCESS(Status))
                    DPRINT1("DisableStatusNotify failed with 0x%08lx\n", Status);
            }
        }
    }

    if (Next == BATTC_WAIT_FOREVER)
    {
        KeCancelTimer(&Device->WaitTimer);
        return;
    }

    DueTime.QuadPart = Next > Now ? -(LONGLONG)(Next - Now) : -1;
    KeSetTimer(&Device->WaitTimer, DueTime, &Device->WaitDpc);
}

static
VOID
NTAPI
BattcWaitWorker(
    _In_ PVOID Parameter)
{
    PBATTC_DEVICE Device = Parameter;
    BOOLEAN Again;
    KIRQL Irql;

    PAGED_CODE();

    do
    {
        KeAcquireSpinLock(&Device->PassLock, &Irql);
        ASSERT(Device->PassQueued);
        Device->PassAgain = FALSE;
        KeReleaseSpinLock(&Device->PassLock, Irql);

        BattcRunWaitPass(Device);

        KeAcquireSpinLock(&Device->PassLock, &Irql);
        Again = Device->PassAgain;
        if (!Again)
        {
            Device->PassQueued = FALSE;
            KeSetEvent(&Device->PassIdle, IO_NO_INCREMENT, FALSE);
        }
        KeReleaseSpinLock(&Device->PassLock, Irql);
    }
    while (Again);
}

static
VOID
BattcStartWait(
    _Inout_ PBATTC_DEVICE Device,
    _Inout_ PIRP Irp,
    _In_ ULONG Milliseconds)
{
    ULONGLONG Deadline = BATTC_WAIT_FOREVER;

    PAGED_CODE();

    if (Milliseconds != MAXULONG)
        Deadline = KeQueryInterruptTime() + Milliseconds * 10000ULL;
    BattcSetDeadline(Irp, Deadline);
    Irp->Tail.Overlay.DriverContext[2] = NULL;

    if (BattcRequestCode(Irp) == IOCTL_BATTERY_QUERY_STATUS)
        InterlockedIncrement(&Device->StatusArrivals);

    InterlockedIncrement(&Device->References);
    IoCsqInsertIrp(&Device->WaitQueue, Irp, NULL);
    BattcQueueWaitPass(Device);
}

static
NTSTATUS
BattcQueryInformation(
    _In_ PBATTC_DEVICE Device,
    _In_ ULONG Tag,
    _In_ BATTERY_QUERY_INFORMATION_LEVEL Level,
    _In_ LONG AtRate,
    _Out_writes_bytes_to_(BufferLength, *ReturnedLength) PVOID Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG ReturnedLength)
{
    PAGED_CODE();

    /* TODO: End the status waits when the miniport answers that the battery is gone */
    *ReturnedLength = 0;
    return Device->MiniportInfo.QueryInformation(Device->MiniportInfo.Context, Tag, Level, AtRate,
                                                 Buffer, BufferLength, ReturnedLength);
}

static
NTSTATUS
BattcSetInformation(
    _In_ PBATTC_DEVICE Device,
    _In_reads_bytes_(Length) PBATTERY_SET_INFORMATION Request,
    _In_ ULONG Length)
{
    BATTERY_INFORMATION Information;
    ULONG DataLength = 0, Returned;
    NTSTATUS Status;

    PAGED_CODE();

    if (Length < FIELD_OFFSET(BATTERY_SET_INFORMATION, Buffer))
        return STATUS_INVALID_BUFFER_SIZE;
    Length -= FIELD_OFFSET(BATTERY_SET_INFORMATION, Buffer);

    switch (Request->InformationLevel)
    {
        case BatteryCriticalBias:
            DataLength = sizeof(ULONG);
            break;

        case BatteryCharge:
        case BatteryDischarge:
            break;

        case BatteryChargingSource:
            Status = BattcQueryInformation(Device, Request->BatteryTag, BatteryInformation, 0,
                                           &Information, sizeof(Information), &Returned);
            if (!NT_SUCCESS(Status))
                return Status;

            DataLength = FIELD_OFFSET(BATTERY_CHARGING_SOURCE, MaxCurrent);
            if (Information.Capabilities & BATTERY_SET_CHARGINGSOURCE_SUPPORTED)
                DataLength = sizeof(BATTERY_CHARGING_SOURCE);
            break;

        case BatteryChargerId:
            DataLength = sizeof(BATTERY_CHARGER_ID);
            break;

        case BatteryChargerStatus:
            if (Length < sizeof(BATTERY_CHARGER_STATUS))
                return STATUS_INVALID_BUFFER_SIZE;
            if (((PBATTERY_CHARGER_STATUS)Request->Buffer)->Type != BatteryChargingSourceType_USB)
                return STATUS_INVALID_PARAMETER;

            DataLength = sizeof(BATTERY_USB_CHARGER_STATUS);
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }

    if (Length < DataLength)
        return STATUS_INVALID_BUFFER_SIZE;
    if (Device->MiniportInfo.SetInformation == NULL)
        return STATUS_NOT_SUPPORTED;

    return Device->MiniportInfo.SetInformation(Device->MiniportInfo.Context, Request->BatteryTag,
                                               Request->InformationLevel, Request->Buffer);
}

static
VOID
BattcStartRequest(
    _Inout_ PBATTC_DEVICE Device,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
    NTSTATUS Status = STATUS_INVALID_BUFFER_SIZE;
    PBATTERY_QUERY_INFORMATION Query;
    ULONG ReturnedLength = 0;

    PAGED_CODE();

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_BATTERY_QUERY_TAG:
            if ((InputLength == 0 || InputLength == sizeof(ULONG)) && OutputLength == sizeof(ULONG))
            {
                BattcStartWait(Device, Irp, InputLength != 0 ? *(PULONG)Buffer : 0);
                return;
            }
            break;

        case IOCTL_BATTERY_QUERY_STATUS:
            if (InputLength == sizeof(BATTERY_WAIT_STATUS) && OutputLength == sizeof(BATTERY_STATUS))
            {
                BattcStartWait(Device, Irp, ((PBATTERY_WAIT_STATUS)Buffer)->Timeout);
                return;
            }
            break;

        case IOCTL_BATTERY_QUERY_INFORMATION:
            if (InputLength == sizeof(BATTERY_QUERY_INFORMATION))
            {
                Query = Buffer;
                Status = BattcQueryInformation(Device, Query->BatteryTag, Query->InformationLevel, Query->AtRate,
                                               Buffer, OutputLength, &ReturnedLength);
            }
            break;

        case IOCTL_BATTERY_SET_INFORMATION:
            if (OutputLength == 0)
                Status = BattcSetInformation(Device, Buffer, InputLength);
            break;
    }

    BattcCompleteIrp(Irp, Status, ReturnedLength);
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassIoctl(
    _In_ PVOID ClassData,
    _Inout_ PIRP Irp)
{
    PBATTC_DEVICE Device = ClassData;

    PAGED_CODE();
    ASSERT(Device != NULL);

    switch (BattcRequestCode(Irp))
    {
        case IOCTL_BATTERY_QUERY_TAG:
        case IOCTL_BATTERY_QUERY_STATUS:
        case IOCTL_BATTERY_QUERY_INFORMATION:
        case IOCTL_BATTERY_SET_INFORMATION:
            break;

        default:
            /* TODO: Answer IOCTL_BATTERY_QUERY_STATUS_EX and the power meter requests */
            return STATUS_NOT_SUPPORTED;
    }

    if (!BattcAcquire(Device))
    {
        BattcCompleteIrp(Irp, STATUS_DEVICE_REMOVED, 0);
        return STATUS_DEVICE_REMOVED;
    }

    IoMarkIrpPending(Irp);
    BattcStartRequest(Device, Irp);
    BattcRelease(Device);
    return STATUS_PENDING;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassStatusNotify(
    _In_ PVOID ClassData)
{
    PBATTC_DEVICE Device = ClassData;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Device != NULL);

    InterlockedExchange(&Device->TagNotified, TRUE);
    BattcQueueWaitPass(Device);
    return STATUS_SUCCESS;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassUpdateData(
    _In_ PVOID ClassData,
    _In_ PBATTERY_MINIPORT_UPDATE_DATA UpdateData)
{
    PBATTC_DEVICE Device = ClassData;

    UNREFERENCED_PARAMETER(UpdateData);
    PAGED_CODE();
    ASSERT(Device != NULL);
    ASSERT(UpdateData != NULL);

    /* TODO: Report the charge limit and the charging state of the update */
    InterlockedExchange(&Device->UpdateRequested, TRUE);
    BattcQueueWaitPass(Device);
    return STATUS_SUCCESS;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassSystemControl(
    _In_ PVOID ClassData,
    _In_ PVOID WmiLibContext,
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _Out_ PVOID Disposition)
{
    PBATTC_DEVICE Device = ClassData;
    PWMILIB_CONTEXT WmiLib = WmiLibContext;
    PWMIGUIDREGINFO GuidList;
    ULONG Count, Index;

    PAGED_CODE();

    ExAcquireFastMutex(&Device->WmiMutex);
    if (WmiLib->GuidList != Device->WmiGuidList)
    {
        Count = WmiLib->GuidCount + RTL_NUMBER_OF(BattcWmiGuids);
        GuidList = ExAllocatePoolWithTag(PagedPool, Count * sizeof(*GuidList), BATTC_TAG);
        if (GuidList != NULL)
        {
            if (WmiLib->GuidCount != 0)
                RtlCopyMemory(GuidList, WmiLib->GuidList, WmiLib->GuidCount * sizeof(*GuidList));

            for (Index = 0; Index < RTL_NUMBER_OF(BattcWmiGuids); Index++)
            {
                GuidList[WmiLib->GuidCount + Index].Guid = BattcWmiGuids[Index];
                GuidList[WmiLib->GuidCount + Index].InstanceCount = 1;
                GuidList[WmiLib->GuidCount + Index].Flags = 0;
            }

            if (Device->WmiGuidList != NULL)
                ExFreePoolWithTag(Device->WmiGuidList, BATTC_TAG);

            Device->WmiGuidList = GuidList;
            Device->WmiMiniportGuidCount = WmiLib->GuidCount;
            WmiLib->GuidList = GuidList;
            WmiLib->GuidCount = Count;
        }
    }
    ExReleaseFastMutex(&Device->WmiMutex);

    return WmiSystemControl(WmiLib, DeviceObject, Irp, Disposition);
}

static
NTSTATUS
BattcCopyWmiData(
    _In_reads_bytes_(DataSize) const VOID *Data,
    _In_ ULONG DataSize,
    _Out_writes_bytes_opt_(BufferSize) PUCHAR Buffer,
    _In_ ULONG BufferSize,
    _Out_ PULONG Size)
{
    *Size = DataSize;
    if (BufferSize < DataSize)
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(Buffer, Data, DataSize);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BattcReadInformation(
    _In_ PBATTC_DEVICE Device,
    _In_ ULONG Tag,
    _In_ BATTERY_QUERY_INFORMATION_LEVEL Level,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    ULONG Returned;

    return BattcQueryInformation(Device, Tag, Level, 0, Buffer, Length, &Returned);
}

static
ULONG
BattcAppendWmiString(
    _In_ PBATTC_DEVICE Device,
    _In_ ULONG Tag,
    _In_ BATTERY_QUERY_INFORMATION_LEVEL Level,
    _Inout_updates_bytes_opt_(BufferSize) PUCHAR Buffer,
    _In_ ULONG BufferSize,
    _In_ ULONG Offset)
{
    WCHAR String[MAX_BATTERY_STRING_SIZE];
    ULONG Returned;
    USHORT Length = 0;

    if (NT_SUCCESS(BattcQueryInformation(Device, Tag, Level, 0, String, sizeof(String), &Returned)))
    {
        Returned = min(Returned, sizeof(String)) / sizeof(WCHAR);
        while (Length / sizeof(WCHAR) < Returned && String[Length / sizeof(WCHAR)] != UNICODE_NULL)
            Length += sizeof(WCHAR);
    }

    if (Offset + sizeof(USHORT) + Length <= BufferSize)
    {
        RtlCopyMemory(Buffer + Offset, &Length, sizeof(USHORT));
        RtlCopyMemory(Buffer + Offset + sizeof(USHORT), String, Length);
    }

    return Offset + sizeof(USHORT) + Length;
}

static
NTSTATUS
BattcQueryWmiStatus(
    _In_ PBATTC_DEVICE Device,
    _In_ ULONG Tag,
    _Out_ PBATTERY_WMI_STATUS WmiStatus)
{
    BATTERY_STATUS BatteryStatus;
    NTSTATUS Status;

    RtlZeroMemory(WmiStatus, sizeof(*WmiStatus));
    Status = Device->MiniportInfo.QueryStatus(Device->MiniportInfo.Context, Tag, &BatteryStatus);
    if (!NT_SUCCESS(Status))
        return Status;

    WmiStatus->Tag = Tag;
    WmiStatus->RemainingCapacity = BatteryStatus.Capacity;
    WmiStatus->Voltage = BatteryStatus.Voltage;
    WmiStatus->PowerOnline = (BatteryStatus.PowerState & BATTERY_POWER_ON_LINE) != 0;
    WmiStatus->Charging = (BatteryStatus.PowerState & BATTERY_CHARGING) != 0;
    WmiStatus->Discharging = (BatteryStatus.PowerState & BATTERY_DISCHARGING) != 0;
    WmiStatus->Critical = (BatteryStatus.PowerState & BATTERY_CRITICAL) != 0;
    if ((ULONG)BatteryStatus.Rate != BATTERY_UNKNOWN_RATE)
    {
        if (BatteryStatus.Rate > 0)
            WmiStatus->ChargeRate = BatteryStatus.Rate;
        else
            WmiStatus->DischargeRate = -BatteryStatus.Rate;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
BattcQueryWmiStaticData(
    _In_ PBATTC_DEVICE Device,
    _In_ ULONG Tag,
    _Out_writes_bytes_opt_(BufferSize) PUCHAR Buffer,
    _In_ ULONG BufferSize,
    _Out_ PULONG Size)
{
    BATTERY_WMI_STATIC_DATA WmiStatic;
    BATTERY_INFORMATION Information;
    BATTERY_MANUFACTURE_DATE Date;
    WCHAR DateText[RTL_NUMBER_OF(WmiStatic.ManufactureDate) + 1];
    NTSTATUS Status;
    ULONG Offset = FIELD_OFFSET(BATTERY_WMI_STATIC_DATA, Strings);

    Status = BattcReadInformation(Device, Tag, BatteryInformation, &Information, sizeof(Information));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&WmiStatic, sizeof(WmiStatic));
    WmiStatic.Tag = Tag;
    if (NT_SUCCESS(BattcReadInformation(Device, Tag, BatteryManufactureDate, &Date, sizeof(Date))) &&
        NT_SUCCESS(RtlStringCchPrintfW(DateText, RTL_NUMBER_OF(DateText), L"%04u%02u%02u000000.000000+000",
                                       Date.Year, Date.Month, Date.Day)))
    {
        RtlCopyMemory(WmiStatic.ManufactureDate, DateText, sizeof(WmiStatic.ManufactureDate));
    }
    if (!NT_SUCCESS(BattcReadInformation(Device, Tag, BatteryGranularityInformation,
                                         WmiStatic.Granularity, sizeof(WmiStatic.Granularity))))
    {
        RtlZeroMemory(WmiStatic.Granularity, sizeof(WmiStatic.Granularity));
    }
    WmiStatic.Capabilities = Information.Capabilities;
    WmiStatic.Technology = Information.Technology;
    RtlCopyMemory(&WmiStatic.Chemistry, Information.Chemistry, sizeof(WmiStatic.Chemistry));
    WmiStatic.DesignedCapacity = Information.DesignedCapacity;
    WmiStatic.DefaultAlert1 = Information.DefaultAlert1;
    WmiStatic.DefaultAlert2 = Information.DefaultAlert2;
    WmiStatic.CriticalBias = Information.CriticalBias;

    if (Offset <= BufferSize)
        RtlCopyMemory(Buffer, &WmiStatic, Offset);
    Offset = BattcAppendWmiString(Device, Tag, BatteryDeviceName, Buffer, BufferSize, Offset);
    Offset = BattcAppendWmiString(Device, Tag, BatteryManufactureName, Buffer, BufferSize, Offset);
    Offset = BattcAppendWmiString(Device, Tag, BatterySerialNumber, Buffer, BufferSize, Offset);
    Offset = BattcAppendWmiString(Device, Tag, BatteryUniqueID, Buffer, BufferSize, Offset);

    *Size = Offset;
    return Offset <= BufferSize ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}

static
NTSTATUS
BattcQueryWmiData(
    _In_ PBATTC_DEVICE Device,
    _In_ ULONG Tag,
    _In_ const GUID *Guid,
    _Out_writes_bytes_opt_(BufferSize) PUCHAR Buffer,
    _In_ ULONG BufferSize,
    _Out_ PULONG Size)
{
    BATTERY_INFORMATION Information;
    BATTERY_WMI_STATUS WmiStatus;
    ULONG Values[2] = { Tag, 0 };
    NTSTATUS Status;

    C_ASSERT(sizeof(BATTERY_WMI_RUNTIME) == sizeof(Values));
    C_ASSERT(sizeof(BATTERY_WMI_TEMPERATURE) == sizeof(Values));
    C_ASSERT(sizeof(BATTERY_WMI_FULL_CHARGED_CAPACITY) == sizeof(Values));
    C_ASSERT(sizeof(BATTERY_WMI_CYCLE_COUNT) == sizeof(Values));

    if (Guid == &BATTERY_STATIC_DATA_WMI_GUID)
        return BattcQueryWmiStaticData(Device, Tag, Buffer, BufferSize, Size);

    if (Guid == &BATTERY_STATUS_WMI_GUID)
    {
        Status = BattcQueryWmiStatus(Device, Tag, &WmiStatus);
        if (!NT_SUCCESS(Status))
            return Status;

        return BattcCopyWmiData(&WmiStatus, sizeof(WmiStatus), Buffer, BufferSize, Size);
    }

    if (Guid == &BATTERY_RUNTIME_WMI_GUID)
    {
        Status = BattcReadInformation(Device, Tag, BatteryEstimatedTime, &Values[1], sizeof(Values[1]));
    }
    else if (Guid == &BATTERY_TEMPERATURE_WMI_GUID)
    {
        Status = BattcReadInformation(Device, Tag, BatteryTemperature, &Values[1], sizeof(Values[1]));
    }
    else
    {
        Status = BattcReadInformation(Device, Tag, BatteryInformation, &Information, sizeof(Information));
        if (NT_SUCCESS(Status))
        {
            Values[1] = Guid == &BATTERY_CYCLE_COUNT_WMI_GUID ? Information.CycleCount
                                                              : Information.FullChargedCapacity;
        }
    }
    if (!NT_SUCCESS(Status))
        return Status;

    return BattcCopyWmiData(Values, sizeof(Values), Buffer, BufferSize, Size);
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassQueryWmiDataBlock(
    _In_ PVOID ClassData,
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ ULONG GuidIndex,
    _Out_writes_(1) PULONG InstanceLengthArray,
    _In_ ULONG OutBufferSize,
    _Out_writes_bytes_opt_(OutBufferSize) PUCHAR Buffer)
{
    PBATTC_DEVICE Device = ClassData;
    ULONG Tag, Size = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (GuidIndex < Device->WmiMiniportGuidCount ||
        GuidIndex - Device->WmiMiniportGuidCount >= RTL_NUMBER_OF(BattcWmiGuids))
    {
        return STATUS_WMI_GUID_NOT_FOUND;
    }

    Status = Device->MiniportInfo.QueryTag(Device->MiniportInfo.Context, &Tag);
    if (NT_SUCCESS(Status))
    {
        Status = BattcQueryWmiData(Device, Tag, BattcWmiGuids[GuidIndex - Device->WmiMiniportGuidCount], Buffer,
                                   InstanceLengthArray != NULL ? OutBufferSize : 0, &Size);
    }

    if (NT_SUCCESS(Status))
        InstanceLengthArray[0] = Size;

    return WmiCompleteRequest(DeviceObject, Irp, Status, Size, IO_NO_INCREMENT);
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassInitializeDevice(
    _In_ PBATTERY_MINIPORT_INFO MiniportInfo,
    _Out_ PVOID *ClassData)
{
    PBATTC_DEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();

    if (MiniportInfo->MajorVersion != BATTERY_CLASS_MAJOR_VERSION)
        return STATUS_REVISION_MISMATCH;
    if (MiniportInfo->Pdo == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;

    Device = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Device), BATTC_TAG);
    if (Device == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Device, sizeof(*Device));
    Device->MiniportInfo = *MiniportInfo;
    Device->References = 1;
    KeInitializeEvent(&Device->Released, NotificationEvent, FALSE);
    ExInitializeFastMutex(&Device->WmiMutex);

    KeInitializeSpinLock(&Device->QueueLock);
    InitializeListHead(&Device->WaitList);
    Status = IoCsqInitialize(&Device->WaitQueue,
                             BattcCsqInsertIrp,
                             BattcCsqRemoveIrp,
                             BattcCsqPeekNextIrp,
                             BattcCsqAcquireLock,
                             BattcCsqReleaseLock,
                             BattcCsqCompleteCanceledIrp);
    ASSERT(NT_SUCCESS(Status));

    KeInitializeSpinLock(&Device->PassLock);
    KeInitializeEvent(&Device->PassIdle, NotificationEvent, TRUE);
    ExInitializeWorkItem(&Device->PassWorkItem, BattcWaitWorker, Device);
    KeInitializeTimer(&Device->WaitTimer);
    KeInitializeDpc(&Device->WaitDpc, BattcWaitTimerDpc, Device);

    Status = IoRegisterDeviceInterface(MiniportInfo->Pdo, &GUID_DEVICE_BATTERY, NULL, &Device->InterfaceName);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Device, BATTC_TAG);
        return Status;
    }
    Status = IoSetDeviceInterfaceState(&Device->InterfaceName, TRUE);
    if (!NT_SUCCESS(Status))
        DPRINT1("IoSetDeviceInterfaceState failed with 0x%08lx\n", Status);

    *ClassData = Device;
    return STATUS_SUCCESS;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassUnload(
    _In_ PVOID ClassData)
{
    PBATTC_DEVICE Device = ClassData;
    NTSTATUS Status;
    KIRQL Irql;

    PAGED_CODE();
    ASSERT(Device != NULL);

    Status = IoSetDeviceInterfaceState(&Device->InterfaceName, FALSE);
    if (!NT_SUCCESS(Status))
        DPRINT1("IoSetDeviceInterfaceState failed with 0x%08lx\n", Status);

    InterlockedExchange(&Device->Removing, TRUE);
    BattcQueueWaitPass(Device);
    BattcRelease(Device);
    KeWaitForSingleObject(&Device->Released, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&Device->PassLock, &Irql);
    Device->PassClosed = TRUE;
    KeReleaseSpinLock(&Device->PassLock, Irql);
    KeWaitForSingleObject(&Device->PassIdle, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&Device->PassLock, &Irql);
    ASSERT(!Device->PassQueued);
    KeReleaseSpinLock(&Device->PassLock, Irql);

    KeCancelTimer(&Device->WaitTimer);
    KeFlushQueuedDpcs();
    ASSERT(IsListEmpty(&Device->WaitList));

    RtlFreeUnicodeString(&Device->InterfaceName);
    if (Device->WmiGuidList != NULL)
        ExFreePoolWithTag(Device->WmiGuidList, BATTC_TAG);
    ExFreePoolWithTag(Device, BATTC_TAG);
    return STATUS_SUCCESS;
}
