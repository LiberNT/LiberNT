/*
 * PROJECT:         ReactOS Kernel
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            drivers/battery/battc/battc.c
 * PURPOSE:         Battery Class Driver
 * PROGRAMMERS:     Cameron Gutman (cameron.gutman@reactos.org)
 *                  Ahmed ARIF (arif.ing@outlook.com)
 */

#include <battc.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
NTAPI
DriverEntry(PDRIVER_OBJECT DriverObject,
            PUNICODE_STRING RegistryPath)
{
    DPRINT("Battery class driver initialized\n");

    return STATUS_SUCCESS;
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
BattcWaitCode(
    _In_ PIRP Irp)
{
    return IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode;
}

static IO_CSQ_INSERT_IRP_EX BattcCsqInsertIrp;
static IO_CSQ_REMOVE_IRP BattcCsqRemoveIrp;
static IO_CSQ_PEEK_NEXT_IRP BattcCsqPeekNextIrp;
static IO_CSQ_ACQUIRE_LOCK BattcCsqAcquireLock;
static IO_CSQ_RELEASE_LOCK BattcCsqReleaseLock;
static IO_CSQ_COMPLETE_CANCELED_IRP BattcCsqCompleteCanceledIrp;

static
NTSTATUS
NTAPI
BattcCsqInsertIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp,
    _In_ PVOID InsertContext)
{
    PBATTERY_CLASS_DATA BattClass = CONTAINING_RECORD(Csq, BATTERY_CLASS_DATA, WaitQueue);

    UNREFERENCED_PARAMETER(InsertContext);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(BattcWaitCode(Irp) == IOCTL_BATTERY_QUERY_TAG || BattcWaitCode(Irp) == IOCTL_BATTERY_QUERY_STATUS);

    if (BattClass->QueueClosed)
        return STATUS_DEVICE_REMOVED;

    InsertTailList(&BattClass->WaitList, &Irp->Tail.Overlay.ListEntry);
    return STATUS_SUCCESS;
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
    PBATTERY_CLASS_DATA BattClass = CONTAINING_RECORD(Csq, BATTERY_CLASS_DATA, WaitQueue);
    PLIST_ENTRY Entry;

    UNREFERENCED_PARAMETER(PeekContext);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    Entry = Irp != NULL ? Irp->Tail.Overlay.ListEntry.Flink : BattClass->WaitList.Flink;
    if (Entry == &BattClass->WaitList)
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
    PBATTERY_CLASS_DATA BattClass = CONTAINING_RECORD(Csq, BATTERY_CLASS_DATA, WaitQueue);

    KeAcquireSpinLock(&BattClass->QueueLock, Irql);
}

_IRQL_requires_(DISPATCH_LEVEL)
static
VOID
NTAPI
BattcCsqReleaseLock(
    _In_ PIO_CSQ Csq,
    _In_ _IRQL_restores_ KIRQL Irql)
{
    PBATTERY_CLASS_DATA BattClass = CONTAINING_RECORD(Csq, BATTERY_CLASS_DATA, WaitQueue);

    KeReleaseSpinLock(&BattClass->QueueLock, Irql);
}

static
VOID
NTAPI
BattcCsqCompleteCanceledIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Csq);

    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* Decides a tag or status wait; on TRUE the IRP holds the status and data to complete it with */
/* A status read within the interval answers the class, unless a notification or a poll asks for a new one */
static
NTSTATUS
BattcReadStatus(
    _In_ PBATTERY_CLASS_DATA BattClass,
    _In_ ULONG Tag,
    _In_ ULONGLONG Now,
    _In_ BOOLEAN Force,
    _Out_ PBATTERY_STATUS BattStatus)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (BattClass->StatusValid &&
        BattClass->StatusTag == Tag &&
        Now < BattClass->StatusTime + BATTERY_NOTIFY_INTERVAL &&
        (!Force || BattClass->StatusPass == BattClass->PassNumber))
    {
        ASSERT(BattClass->StatusTime <= Now);
        *BattStatus = BattClass->LastStatus;
        return STATUS_SUCCESS;
    }

    RtlZeroMemory(BattStatus, sizeof(*BattStatus));
    Status = BattClass->MiniportInfo.QueryStatus(BattClass->MiniportInfo.Context, Tag, BattStatus);
    BattClass->StatusValid = NT_SUCCESS(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    BattClass->LastStatus = *BattStatus;
    BattClass->StatusTag = Tag;
    BattClass->StatusTime = Now;
    BattClass->StatusPass = BattClass->PassNumber;
    return STATUS_SUCCESS;
}

static
BOOLEAN
BattcWaitDone(
    _In_ PBATTERY_CLASS_DATA BattClass,
    _Inout_ PIRP Irp,
    _In_ ULONGLONG Now,
    _In_ BOOLEAN Refresh,
    _In_ BOOLEAN Recheck)
{
    BATTERY_WAIT_STATUS Wait;
    BATTERY_STATUS BattStatus;
    BOOLEAN Expired;
    NTSTATUS Status;
    ULONG Tag;

    PAGED_CODE();

    Expired = Now >= BattcGetDeadline(Irp);
    Irp->IoStatus.Information = 0;

    if (BattcWaitCode(Irp) == IOCTL_BATTERY_QUERY_TAG)
    {
        /* With no battery the miniport is asked again only once it notifies */
        if (BattClass->TagState != BATTERY_TAG_NONE)
        {
            Tag = BATTERY_TAG_INVALID;
            Status = BattClass->MiniportInfo.QueryTag(BattClass->MiniportInfo.Context, &Tag);
            if (NT_SUCCESS(Status) && Tag != BATTERY_TAG_INVALID)
            {
                BattClass->CachedTag = Tag;
                BattClass->TagState = BATTERY_TAG_CACHED;
                *(PULONG)Irp->AssociatedIrp.SystemBuffer = Tag;
                Irp->IoStatus.Information = sizeof(ULONG);
                Irp->IoStatus.Status = Status;
                return TRUE;
            }

            BattClass->TagState = BATTERY_TAG_NONE;
            BattClass->StatusValid = FALSE;
        }

        if (!Expired)
            return FALSE;

        *(PULONG)Irp->AssociatedIrp.SystemBuffer = BATTERY_TAG_INVALID;
        Irp->IoStatus.Information = sizeof(ULONG);
        Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
        return TRUE;
    }

    ASSERT(BattcWaitCode(Irp) == IOCTL_BATTERY_QUERY_STATUS);

    /* The input and the output share the system buffer, so the criteria are read before any status is written */
    Wait = *(PBATTERY_WAIT_STATUS)Irp->AssociatedIrp.SystemBuffer;

    /* A status request names the tag the class last read from the miniport */
    if (BattClass->TagState != BATTERY_TAG_CACHED || Wait.BatteryTag != BattClass->CachedTag)
    {
        Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
        return TRUE;
    }

    /* A waiting request is looked at again only on a notification, a poll, an update or its deadline */
    if (!BattcTakeFirstLook(Irp) && !Recheck && !Expired)
        return FALSE;

    Status = BattcReadStatus(BattClass, Wait.BatteryTag, Now, Refresh, &BattStatus);

    /* A failed query means the tag died: only the waiter can tell its owner to ask for the new one */
    if (NT_SUCCESS(Status) &&
        !Expired &&
        BattStatus.PowerState == Wait.PowerState &&
        BattStatus.Capacity >= Wait.LowCapacity &&
        BattStatus.Capacity <= Wait.HighCapacity)
    {
        return FALSE;
    }

    Irp->IoStatus.Status = Status;
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &BattStatus, sizeof(BattStatus));
        Irp->IoStatus.Information = sizeof(BattStatus);
    }

    return TRUE;
}

static
VOID
BattcQueueWaitPass(
    _In_ PBATTERY_CLASS_DATA BattClass)
{
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(&BattClass->PassLock, &Irql);
    if (BattClass->Unloading)
    {
        ASSERT(BattClass->QueueClosed);
    }
    else if (BattClass->PassQueued)
    {
        BattClass->PassAgain = TRUE;
    }
    else
    {
        BattClass->PassQueued = TRUE;
        KeClearEvent(&BattClass->PassIdle);
        ExQueueWorkItem(&BattClass->PassWorkItem, DelayedWorkQueue);
    }
    KeReleaseSpinLock(&BattClass->PassLock, Irql);
}

static KDEFERRED_ROUTINE BattcWaitTimerDpc;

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
    _In_ PBATTERY_CLASS_DATA BattClass,
    _In_ PBATTERY_WAIT_STATUS Wait)
{
    BATTERY_NOTIFY Notify;
    NTSTATUS Status;

    PAGED_CODE();

    if (BattClass->NotifySet &&
        BattClass->ArmedArrivals == BattClass->StatusArrivals &&
        BattClass->NotifyWait.BatteryTag == Wait->BatteryTag &&
        BattClass->NotifyWait.PowerState == Wait->PowerState &&
        BattClass->NotifyWait.LowCapacity == Wait->LowCapacity &&
        BattClass->NotifyWait.HighCapacity == Wait->HighCapacity)
    {
        return;
    }

    Notify.PowerState = Wait->PowerState;
    Notify.LowCapacity = Wait->LowCapacity;
    Notify.HighCapacity = Wait->HighCapacity;
    BattClass->ArmedArrivals = BattClass->StatusArrivals;
    Status = STATUS_NOT_SUPPORTED;
    if (BattClass->MiniportInfo.SetStatusNotify != NULL)
        Status = BattClass->MiniportInfo.SetStatusNotify(BattClass->MiniportInfo.Context, Wait->BatteryTag, &Notify);
    BattClass->NotifySet = NT_SUCCESS(Status);
    BattClass->NotifyWait = *Wait;
    if (!BattClass->NotifySet)
        DPRINT("SetStatusNotify failed (0x%x), polling instead\n", Status);
}

/* Takes every queued wait out, completes the decided ones and queues the others again */
static
VOID
BattcRunWaitPass(
    _In_ PBATTERY_CLASS_DATA BattClass)
{
    BATTERY_WAIT_STATUS Armed;
    PBATTERY_WAIT_STATUS Wait;
    LARGE_INTEGER DueTime;
    LIST_ENTRY Pending;
    PLIST_ENTRY Entry;
    ULONGLONG Now, Next;
    ULONG StatusWaits = 0;
    BOOLEAN Mixed = FALSE, Notified, Refresh, StatusDone = FALSE, Updated;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    /* Notifications are acted on at most once per interval; a later one waits for the timer */
    BattClass->PassNumber++;
    Now = KeQueryInterruptTime();
    Next = BATTERY_WAIT_FOREVER;
    Notified = FALSE;
    if (BattClass->TagNotified)
    {
        if (BattClass->LastNotify == 0 || Now >= BattClass->LastNotify + BATTERY_NOTIFY_INTERVAL)
        {
            Notified = InterlockedExchange(&BattClass->TagNotified, FALSE) != FALSE;
            BattClass->LastNotify = Now;
        }
        else
        {
            Next = BattClass->LastNotify + BATTERY_NOTIFY_INTERVAL;
        }
    }

    /* A notification lets the miniport be asked for a battery again; a cached tag stays until a status query fails */
    if (Notified && BattClass->TagState == BATTERY_TAG_NONE)
        BattClass->TagState = BATTERY_TAG_UNKNOWN;
    Updated = InterlockedExchange(&BattClass->UpdateRequested, FALSE) != FALSE;
    if (Notified || Updated)
        BattClass->NotifySet = FALSE;

    Refresh = Notified || (BattClass->NextPoll != 0 && Now >= BattClass->NextPoll);

    InitializeListHead(&Pending);
    while ((Irp = IoCsqRemoveNextIrp(&BattClass->WaitQueue, NULL)) != NULL)
        InsertTailList(&Pending, &Irp->Tail.Overlay.ListEntry);

    RtlZeroMemory(&Armed, sizeof(Armed));
    while (!IsListEmpty(&Pending))
    {
        Entry = RemoveHeadList(&Pending);
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        if (BattcWaitDone(BattClass, Irp, Now, Refresh, Refresh || Updated))
        {
            if (BattcWaitCode(Irp) == IOCTL_BATTERY_QUERY_STATUS && NT_SUCCESS(Irp->IoStatus.Status))
                StatusDone = TRUE;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            continue;
        }

        Next = min(Next, BattcGetDeadline(Irp));

        /* A wait still queued matched the current tag and power state, so one notification covers all of them */
        if (BattcWaitCode(Irp) == IOCTL_BATTERY_QUERY_STATUS)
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

        Status = IoCsqInsertIrpEx(&BattClass->WaitQueue, Irp, NULL, NULL);
        if (!NT_SUCCESS(Status))
        {
            Irp->IoStatus.Status = Status;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
        }
    }

    if (StatusWaits != 0)
    {
        ASSERT(Armed.LowCapacity <= Armed.HighCapacity || Mixed);
        BattcArmStatusNotify(BattClass, &Armed);
        if (!BattClass->NotifySet || Mixed)
        {
            if (BattClass->NextPoll == 0 || Refresh)
                BattClass->NextPoll = Now + BATTERY_POLL_INTERVAL;
            Next = min(Next, BattClass->NextPoll);
        }
        else
        {
            BattClass->NextPoll = 0;
        }
    }
    else
    {
        BattClass->NextPoll = 0;

        /* The class disables notification once a status request is answered, or on a notification nobody waits for */
        if (StatusDone || Notified)
        {
            BattClass->NotifySet = FALSE;
            if (BattClass->MiniportInfo.DisableStatusNotify != NULL)
            {
                Status = BattClass->MiniportInfo.DisableStatusNotify(BattClass->MiniportInfo.Context);
                if (!NT_SUCCESS(Status))
                    DPRINT("DisableStatusNotify failed (0x%x)\n", Status);
            }
        }
    }

    if (Next == BATTERY_WAIT_FOREVER)
    {
        KeCancelTimer(&BattClass->WaitTimer);
        return;
    }

    DueTime.QuadPart = Next > Now ? -(LONGLONG)(Next - Now) : -1;
    KeSetTimer(&BattClass->WaitTimer, DueTime, &BattClass->WaitDpc);
}

static WORKER_THREAD_ROUTINE BattcWaitWorker;

static
VOID
NTAPI
BattcWaitWorker(
    _In_ PVOID Parameter)
{
    PBATTERY_CLASS_DATA BattClass = Parameter;
    BOOLEAN Again;
    KIRQL Irql;

    PAGED_CODE();

    do
    {
        KeAcquireSpinLock(&BattClass->PassLock, &Irql);
        ASSERT(BattClass->PassQueued);
        BattClass->PassAgain = FALSE;
        KeReleaseSpinLock(&BattClass->PassLock, Irql);

        BattcRunWaitPass(BattClass);

        KeAcquireSpinLock(&BattClass->PassLock, &Irql);
        ASSERT(BattClass->PassQueued);
        Again = BattClass->PassAgain;
        if (!Again)
        {
            BattClass->PassQueued = FALSE;
            KeSetEvent(&BattClass->PassIdle, IO_NO_INCREMENT, FALSE);
        }
        KeReleaseSpinLock(&BattClass->PassLock, Irql);
    }
    while (Again);
}

/* Every tag and status request pends, even with no timeout, and the worker completes it */
static
NTSTATUS
BattcStartWait(
    _In_ PBATTERY_CLASS_DATA BattClass,
    _Inout_ PIRP Irp,
    _In_ ULONG Milliseconds)
{
    ULONGLONG Now;
    NTSTATUS Status;

    PAGED_CODE();

    Now = KeQueryInterruptTime();
    BattcSetDeadline(Irp, Milliseconds == (ULONG)-1 ? BATTERY_WAIT_FOREVER : Now + Milliseconds * 10000ULL);
    Irp->Tail.Overlay.DriverContext[2] = NULL;

    if (BattcWaitCode(Irp) == IOCTL_BATTERY_QUERY_STATUS)
        InterlockedIncrement(&BattClass->StatusArrivals);

    /* The queue marks the IRP pending even when it refuses it */
    Status = IoCsqInsertIrpEx(&BattClass->WaitQueue, Irp, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_PENDING;
    }

    BattcQueueWaitPass(BattClass);
    return STATUS_PENDING;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassUnload(PVOID ClassData)
{
    PBATTERY_CLASS_DATA BattClass;
    KIRQL Irql;
    PIRP Irp;

    DPRINT("Battery %p is being unloaded\n", ClassData);

    PAGED_CODE();

    BattClass = ClassData;

    KeAcquireSpinLock(&BattClass->PassLock, &Irql);
    BattClass->Unloading = TRUE;
    KeReleaseSpinLock(&BattClass->PassLock, Irql);
    KeAcquireSpinLock(&BattClass->QueueLock, &Irql);
    BattClass->QueueClosed = TRUE;
    KeReleaseSpinLock(&BattClass->QueueLock, Irql);

    /* A running pass may still arm the timer, so the timer is cancelled once no pass is left */
    KeWaitForSingleObject(&BattClass->PassIdle, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&BattClass->PassLock, &Irql);
    ASSERT(!BattClass->PassQueued);
    KeReleaseSpinLock(&BattClass->PassLock, Irql);
    KeCancelTimer(&BattClass->WaitTimer);
    KeFlushQueuedDpcs();

    while ((Irp = IoCsqRemoveNextIrp(&BattClass->WaitQueue, NULL)) != NULL)
    {
        Irp->IoStatus.Status = STATUS_DEVICE_REMOVED;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
    ASSERT(IsListEmpty(&BattClass->WaitList));
    if (BattClass->InterfaceName.Length != 0)
    {
        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&BattClass->InterfaceName, FALSE)))
            DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &BattClass->InterfaceName);
        RtlFreeUnicodeString(&BattClass->InterfaceName);
    }

    if (BattClass->WmiGuidList != NULL)
        ExFreePoolWithTag(BattClass->WmiGuidList, BATTERY_CLASS_DATA_TAG);

    ExFreePoolWithTag(BattClass,
                      BATTERY_CLASS_DATA_TAG);

    return STATUS_SUCCESS;
}

static const GUID *BatteryWmiGuids[] =
{
    &BATTERY_STATUS_WMI_GUID,
    &BATTERY_RUNTIME_WMI_GUID,
    &BATTERY_TEMPERATURE_WMI_GUID,
    &BATTERY_FULL_CHARGED_CAPACITY_WMI_GUID,
    &BATTERY_CYCLE_COUNT_WMI_GUID,
    &BATTERY_STATIC_DATA_WMI_GUID
};

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassSystemControl(PVOID ClassData,
                          PVOID WmiLibContext,
                          PDEVICE_OBJECT DeviceObject,
                          PIRP Irp,
                          PVOID Disposition)
{
    PBATTERY_CLASS_DATA BattClass;
    PWMILIB_CONTEXT WmiLib;
    PWMIGUIDREGINFO GuidList;
    ULONG Count, i;

    BattClass = ClassData;
    WmiLib = WmiLibContext;

    ExAcquireFastMutex(&BattClass->Mutex);
    if (WmiLib->GuidList != BattClass->WmiGuidList)
    {
        Count = WmiLib->GuidCount + RTL_NUMBER_OF(BatteryWmiGuids);
        GuidList = ExAllocatePoolWithTag(PagedPool,
                                         Count * sizeof(WMIGUIDREGINFO),
                                         BATTERY_CLASS_DATA_TAG);
        if (GuidList != NULL)
        {
            if (WmiLib->GuidCount != 0)
                RtlCopyMemory(GuidList, WmiLib->GuidList, WmiLib->GuidCount * sizeof(WMIGUIDREGINFO));

            for (i = 0; i < RTL_NUMBER_OF(BatteryWmiGuids); i++)
            {
                GuidList[WmiLib->GuidCount + i].Guid = BatteryWmiGuids[i];
                GuidList[WmiLib->GuidCount + i].InstanceCount = 1;
                GuidList[WmiLib->GuidCount + i].Flags = 0;
            }

            if (BattClass->WmiGuidList != NULL)
                ExFreePoolWithTag(BattClass->WmiGuidList, BATTERY_CLASS_DATA_TAG);

            BattClass->WmiGuidList = GuidList;
            BattClass->WmiMiniportGuidCount = WmiLib->GuidCount;
            WmiLib->GuidList = GuidList;
            WmiLib->GuidCount = Count;
        }
    }
    ExReleaseFastMutex(&BattClass->Mutex);

    return WmiSystemControl(WmiLib,
                            DeviceObject,
                            Irp,
                            (PSYSCTL_IRP_DISPOSITION)Disposition);
}

static
NTSTATUS
BatteryClassCopyWmiData(PVOID Data,
                        ULONG DataSize,
                        PUCHAR Buffer,
                        ULONG BufferSize,
                        PULONG Size)
{
    *Size = DataSize;
    if (BufferSize < DataSize)
        return STATUS_BUFFER_TOO_SMALL;

    RtlCopyMemory(Buffer, Data, DataSize);
    return STATUS_SUCCESS;
}

static
NTSTATUS
BatteryClassQueryInfo(PBATTERY_CLASS_DATA BattClass,
                      ULONG Tag,
                      BATTERY_QUERY_INFORMATION_LEVEL Level,
                      PVOID Buffer,
                      ULONG BufferLength,
                      PULONG ReturnedLength)
{
    ULONG Length = 0;
    NTSTATUS Status;

    Status = BattClass->MiniportInfo.QueryInformation(BattClass->MiniportInfo.Context,
                                                      Tag,
                                                      Level,
                                                      0,
                                                      Buffer,
                                                      BufferLength,
                                                      &Length);
    if (ReturnedLength != NULL)
        *ReturnedLength = Length;
    return Status;
}

static
ULONG
BatteryClassAppendWmiString(PBATTERY_CLASS_DATA BattClass,
                            ULONG Tag,
                            BATTERY_QUERY_INFORMATION_LEVEL Level,
                            PUCHAR Buffer,
                            ULONG BufferSize,
                            ULONG Offset)
{
    WCHAR String[MAX_BATTERY_STRING_SIZE];
    ULONG Returned;
    USHORT Length = 0;

    if (NT_SUCCESS(BatteryClassQueryInfo(BattClass, Tag, Level, String, sizeof(String), &Returned)))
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
BatteryClassQueryWmiData(PBATTERY_CLASS_DATA BattClass,
                         ULONG Tag,
                         ULONG Index,
                         PUCHAR Buffer,
                         ULONG BufferSize,
                         PULONG Size)
{
    BATTERY_INFORMATION BattInfo;
    BATTERY_STATUS BattStatus;
    NTSTATUS Status;
    ULONG Value;

    switch (Index)
    {
        case 0:
        {
            BATTERY_WMI_STATUS WmiStatus;

            Status = BattClass->MiniportInfo.QueryStatus(BattClass->MiniportInfo.Context,
                                                         Tag,
                                                         &BattStatus);
            if (!NT_SUCCESS(Status))
                return Status;

            RtlZeroMemory(&WmiStatus, sizeof(WmiStatus));
            WmiStatus.Tag = Tag;
            WmiStatus.RemainingCapacity = BattStatus.Capacity;
            WmiStatus.Voltage = BattStatus.Voltage;
            WmiStatus.PowerOnline = (BattStatus.PowerState & BATTERY_POWER_ON_LINE) != 0;
            WmiStatus.Charging = (BattStatus.PowerState & BATTERY_CHARGING) != 0;
            WmiStatus.Discharging = (BattStatus.PowerState & BATTERY_DISCHARGING) != 0;
            WmiStatus.Critical = (BattStatus.PowerState & BATTERY_CRITICAL) != 0;
            if ((ULONG)BattStatus.Rate != BATTERY_UNKNOWN_RATE)
            {
                if (BattStatus.Rate > 0)
                    WmiStatus.ChargeRate = BattStatus.Rate;
                else
                    WmiStatus.DischargeRate = -BattStatus.Rate;
            }
            return BatteryClassCopyWmiData(&WmiStatus, sizeof(WmiStatus), Buffer, BufferSize, Size);
        }

        case 1:
        {
            BATTERY_WMI_RUNTIME WmiRuntime;

            Status = BatteryClassQueryInfo(BattClass, Tag, BatteryEstimatedTime, &Value, sizeof(Value), NULL);
            if (!NT_SUCCESS(Status))
                return Status;

            WmiRuntime.Tag = Tag;
            WmiRuntime.EstimatedRuntime = Value;
            return BatteryClassCopyWmiData(&WmiRuntime, sizeof(WmiRuntime), Buffer, BufferSize, Size);
        }

        case 2:
        {
            BATTERY_WMI_TEMPERATURE WmiTemperature;

            Status = BatteryClassQueryInfo(BattClass, Tag, BatteryTemperature, &Value, sizeof(Value), NULL);
            if (!NT_SUCCESS(Status))
                return Status;

            WmiTemperature.Tag = Tag;
            WmiTemperature.Temperature = Value;
            return BatteryClassCopyWmiData(&WmiTemperature, sizeof(WmiTemperature), Buffer, BufferSize, Size);
        }

        case 3:
        {
            BATTERY_WMI_FULL_CHARGED_CAPACITY WmiCapacity;

            Status = BatteryClassQueryInfo(BattClass, Tag, BatteryInformation, &BattInfo, sizeof(BattInfo), NULL);
            if (!NT_SUCCESS(Status))
                return Status;

            WmiCapacity.Tag = Tag;
            WmiCapacity.FullChargedCapacity = BattInfo.FullChargedCapacity;
            return BatteryClassCopyWmiData(&WmiCapacity, sizeof(WmiCapacity), Buffer, BufferSize, Size);
        }

        case 4:
        {
            BATTERY_WMI_CYCLE_COUNT WmiCycleCount;

            Status = BatteryClassQueryInfo(BattClass, Tag, BatteryInformation, &BattInfo, sizeof(BattInfo), NULL);
            if (!NT_SUCCESS(Status))
                return Status;

            WmiCycleCount.Tag = Tag;
            WmiCycleCount.CycleCount = BattInfo.CycleCount;
            return BatteryClassCopyWmiData(&WmiCycleCount, sizeof(WmiCycleCount), Buffer, BufferSize, Size);
        }

        case 5:
        {
            BATTERY_WMI_STATIC_DATA WmiStatic;
            BATTERY_MANUFACTURE_DATE Date;
            WCHAR DateText[RTL_NUMBER_OF(WmiStatic.ManufactureDate) + 1];
            ULONG Offset;

            Status = BatteryClassQueryInfo(BattClass, Tag, BatteryInformation, &BattInfo, sizeof(BattInfo), NULL);
            if (!NT_SUCCESS(Status))
                return Status;

            RtlZeroMemory(&WmiStatic, sizeof(WmiStatic));
            WmiStatic.Tag = Tag;
            if (NT_SUCCESS(BatteryClassQueryInfo(BattClass, Tag, BatteryManufactureDate, &Date, sizeof(Date), NULL)) &&
                NT_SUCCESS(RtlStringCchPrintfW(DateText, RTL_NUMBER_OF(DateText), L"%04u%02u%02u000000.000000+000",
                                               Date.Year, Date.Month, Date.Day)))
            {
                RtlCopyMemory(WmiStatic.ManufactureDate, DateText, sizeof(WmiStatic.ManufactureDate));
            }
            if (!NT_SUCCESS(BatteryClassQueryInfo(BattClass, Tag, BatteryGranularityInformation,
                                                  WmiStatic.Granularity, sizeof(WmiStatic.Granularity), NULL)))
            {
                RtlZeroMemory(WmiStatic.Granularity, sizeof(WmiStatic.Granularity));
            }
            WmiStatic.Capabilities = BattInfo.Capabilities;
            WmiStatic.Technology = BattInfo.Technology;
            RtlCopyMemory(&WmiStatic.Chemistry, BattInfo.Chemistry, sizeof(WmiStatic.Chemistry));
            WmiStatic.DesignedCapacity = BattInfo.DesignedCapacity;
            WmiStatic.DefaultAlert1 = BattInfo.DefaultAlert1;
            WmiStatic.DefaultAlert2 = BattInfo.DefaultAlert2;
            WmiStatic.CriticalBias = BattInfo.CriticalBias;

            Offset = FIELD_OFFSET(BATTERY_WMI_STATIC_DATA, Strings);
            if (Offset <= BufferSize)
                RtlCopyMemory(Buffer, &WmiStatic, Offset);
            Offset = BatteryClassAppendWmiString(BattClass, Tag, BatteryDeviceName, Buffer, BufferSize, Offset);
            Offset = BatteryClassAppendWmiString(BattClass, Tag, BatteryManufactureName, Buffer, BufferSize, Offset);
            Offset = BatteryClassAppendWmiString(BattClass, Tag, BatterySerialNumber, Buffer, BufferSize, Offset);
            Offset = BatteryClassAppendWmiString(BattClass, Tag, BatteryUniqueID, Buffer, BufferSize, Offset);

            *Size = Offset;
            return Offset <= BufferSize ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
        }

        default:
            return STATUS_WMI_GUID_NOT_FOUND;
    }
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassQueryWmiDataBlock(PVOID ClassData,
                              PDEVICE_OBJECT DeviceObject,
                              PIRP Irp,
                              ULONG GuidIndex,
                              PULONG InstanceLengthArray,
                              ULONG OutBufferSize,
                              PUCHAR Buffer)
{
    PBATTERY_CLASS_DATA BattClass;
    ULONG Tag, Size = 0;
    NTSTATUS Status;

    BattClass = ClassData;

    if (GuidIndex < BattClass->WmiMiniportGuidCount ||
        GuidIndex - BattClass->WmiMiniportGuidCount >= RTL_NUMBER_OF(BatteryWmiGuids))
    {
        return STATUS_WMI_GUID_NOT_FOUND;
    }

    Status = BattClass->MiniportInfo.QueryTag(BattClass->MiniportInfo.Context, &Tag);
    if (NT_SUCCESS(Status))
    {
        Status = BatteryClassQueryWmiData(BattClass,
                                          Tag,
                                          GuidIndex - BattClass->WmiMiniportGuidCount,
                                          Buffer,
                                          InstanceLengthArray != NULL ? OutBufferSize : 0,
                                          &Size);
    }

    if (NT_SUCCESS(Status))
        InstanceLengthArray[0] = Size;

    return WmiCompleteRequest(DeviceObject, Irp, Status, Size, IO_NO_INCREMENT);
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassStatusNotify(
    _In_ PVOID ClassData)
{
    DPRINT("Received battery status notification from %p\n", ClassData);

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(ClassData != NULL);

    /* The miniport may notify up to DISPATCH_LEVEL, and it is asked again for the waits at PASSIVE_LEVEL */
    InterlockedExchange(&((PBATTERY_CLASS_DATA)ClassData)->TagNotified, TRUE);
    BattcQueueWaitPass(ClassData);
    return STATUS_SUCCESS;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassUpdateData(
    _In_ PVOID ClassData,
    _In_ PBATTERY_MINIPORT_UPDATE_DATA UpdateData)
{
    PAGED_CODE();
    ASSERT(ClassData != NULL);
    ASSERT(UpdateData != NULL);

    DPRINT("Battery %p update version %lu, charge limit %lu, charging state %lu\n",
           ClassData, UpdateData->Version, UpdateData->NotifyEvent.BatteryChargeLimitState,
           UpdateData->NotifyEvent.BatteryChargingState);

    /* The class arms its notification again and looks at the waits with a status no older than the interval */
    InterlockedExchange(&((PBATTERY_CLASS_DATA)ClassData)->UpdateRequested, TRUE);
    BattcQueueWaitPass(ClassData);
    return STATUS_SUCCESS;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassInitializeDevice(PBATTERY_MINIPORT_INFO MiniportInfo,
                             PVOID *ClassData)
{
    NTSTATUS Status;
    PBATTERY_CLASS_DATA BattClass;

    PAGED_CODE();

    /* The battery interface is registered on the PDO */
    if (MiniportInfo->Pdo == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;

    BattClass = ExAllocatePoolWithTag(NonPagedPoolNx,
                                      sizeof(BATTERY_CLASS_DATA),
                                      BATTERY_CLASS_DATA_TAG);
    if (BattClass == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(BattClass, sizeof(BATTERY_CLASS_DATA));

    RtlCopyMemory(&BattClass->MiniportInfo,
                  MiniportInfo,
                  sizeof(BattClass->MiniportInfo));

    ExInitializeFastMutex(&BattClass->Mutex);
    KeInitializeSpinLock(&BattClass->QueueLock);
    InitializeListHead(&BattClass->WaitList);
    Status = IoCsqInitializeEx(&BattClass->WaitQueue,
                               BattcCsqInsertIrp,
                               BattcCsqRemoveIrp,
                               BattcCsqPeekNextIrp,
                               BattcCsqAcquireLock,
                               BattcCsqReleaseLock,
                               BattcCsqCompleteCanceledIrp);
    ASSERT(NT_SUCCESS(Status));
    KeInitializeSpinLock(&BattClass->PassLock);
    KeInitializeEvent(&BattClass->PassIdle, NotificationEvent, TRUE);
    ExInitializeWorkItem(&BattClass->PassWorkItem, BattcWaitWorker, BattClass);
    KeInitializeTimer(&BattClass->WaitTimer);
    KeInitializeDpc(&BattClass->WaitDpc, BattcWaitTimerDpc, BattClass);

    if (MiniportInfo->Pdo != NULL)
    {
        Status = IoRegisterDeviceInterface(MiniportInfo->Pdo,
                                           &GUID_DEVICE_BATTERY,
                                           NULL,
                                           &BattClass->InterfaceName);
        if (NT_SUCCESS(Status))
        {
            DPRINT("Initialized battery interface: %wZ\n", &BattClass->InterfaceName);
            Status = IoSetDeviceInterfaceState(&BattClass->InterfaceName, TRUE);
            if (Status == STATUS_OBJECT_NAME_EXISTS)
            {
                DPRINT1("Got STATUS_OBJECT_NAME_EXISTS for SetDeviceInterfaceState\n");
                Status = STATUS_SUCCESS;
            }
        }
        else
        {
            DPRINT1("IoRegisterDeviceInterface failed (0x%x)\n", Status);
        }

        if (!NT_SUCCESS(Status))
        {
            if (BattClass->InterfaceName.Length != 0)
                RtlFreeUnicodeString(&BattClass->InterfaceName);

            ExFreePoolWithTag(BattClass, BATTERY_CLASS_DATA_TAG);
            return Status;
        }
    }

    *ClassData = BattClass;

    return STATUS_SUCCESS;
}

BCLASSAPI
NTSTATUS
NTAPI
BatteryClassIoctl(PVOID ClassData,
                  PIRP Irp)
{
    PBATTERY_CLASS_DATA BattClass;
    PIO_STACK_LOCATION IrpSp;
    NTSTATUS Status;
    ULONG WaitTime;
    PBATTERY_QUERY_INFORMATION BattQueryInfo;
    PBATTERY_SET_INFORMATION BattSetInfo;
    ULONG ReturnedLength = 0;

    DPRINT("BatteryClassIoctl(%p %p)\n", ClassData, Irp);

    PAGED_CODE();
    ASSERT(ClassData != NULL);

    BattClass = ClassData;

    IrpSp = IoGetCurrentIrpStackLocation(Irp);
    Irp->IoStatus.Information = 0;

    DPRINT("Received IOCTL %x for %p\n", IrpSp->Parameters.DeviceIoControl.IoControlCode,
           ClassData);

    switch (IrpSp->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_BATTERY_QUERY_TAG:
            if ((IrpSp->Parameters.DeviceIoControl.InputBufferLength != sizeof(ULONG) && IrpSp->Parameters.DeviceIoControl.InputBufferLength != 0) ||
                IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(ULONG))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            WaitTime = IrpSp->Parameters.DeviceIoControl.InputBufferLength == sizeof(ULONG) ? *(PULONG)Irp->AssociatedIrp.SystemBuffer : 0;
            return BattcStartWait(BattClass, Irp, WaitTime);

        case IOCTL_BATTERY_QUERY_STATUS:
            if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(BATTERY_WAIT_STATUS) ||
                IrpSp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(BATTERY_STATUS))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            WaitTime = ((PBATTERY_WAIT_STATUS)Irp->AssociatedIrp.SystemBuffer)->Timeout;
            return BattcStartWait(BattClass, Irp, WaitTime);

        case IOCTL_BATTERY_QUERY_INFORMATION:
            if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(*BattQueryInfo))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            BattQueryInfo = Irp->AssociatedIrp.SystemBuffer;

            Status = BattClass->MiniportInfo.QueryInformation(BattClass->MiniportInfo.Context,
                                                              BattQueryInfo->BatteryTag,
                                                              BattQueryInfo->InformationLevel,
                                                              BattQueryInfo->AtRate,
                                                              Irp->AssociatedIrp.SystemBuffer,
                                                              IrpSp->Parameters.DeviceIoControl.OutputBufferLength,
                                                              &ReturnedLength);
            Irp->IoStatus.Information = ReturnedLength;
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("QueryInformation failed (0x%x)\n", Status);
            }
            break;

        case IOCTL_BATTERY_SET_INFORMATION:
            if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < sizeof(*BattSetInfo))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            BattSetInfo = Irp->AssociatedIrp.SystemBuffer;

            if (BattClass->MiniportInfo.SetInformation == NULL)
            {
                Status = STATUS_NOT_SUPPORTED;
                break;
            }

            Status = BattClass->MiniportInfo.SetInformation(BattClass->MiniportInfo.Context,
                                                            BattSetInfo->BatteryTag,
                                                            BattSetInfo->InformationLevel,
                                                            BattSetInfo->Buffer);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("SetInformation failed (0x%x)\n", Status);
            }
            break;

        default:
            DPRINT1("Received unsupported IRP %x\n", IrpSp->Parameters.DeviceIoControl.IoControlCode);
            /* Do NOT complete the irp */
            return STATUS_NOT_SUPPORTED;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}
