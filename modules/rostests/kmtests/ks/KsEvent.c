/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the event functions of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ks.h>

#define EXTRA_DATA 24

static const GUID EventSetId = { 0x7b1e5d3c, 0x9f64, 0x403b, { 0x9c, 0x82, 0x3e, 0x4f, 0x50, 0x61, 0x72, 0x83 } };
static const GUID OtherSetId = { 0x7b1e5d3d, 0x9f64, 0x403b, { 0x9c, 0x82, 0x3e, 0x4f, 0x50, 0x61, 0x72, 0x83 } };

static LIST_ENTRY EventList;
static KSPIN_LOCK EventLock;
static PFILE_OBJECT EventFiles[2];
static PKSEVENT_ENTRY AddedEntry;
static PFILE_OBJECT RemovedFile;
static ULONG RemoveCalls;
static KIRQL RemoveIrql;
static ULONG DpcCalls;

static
NTSTATUS
NTAPI
EventAdd(
    _In_ PIRP Irp,
    _In_ PKSEVENTDATA EventData,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    UNREFERENCED_PARAMETER(EventData);

    AddedEntry = EventEntry;
    ok_eq_pointer(KSEVENT_ITEM_IRP_STORAGE(Irp), NULL);
    RtlFillMemory(EventEntry + 1, EXTRA_DATA, 0x5A);
    ExInterlockedInsertTailList(&EventList, &EventEntry->ListEntry, &EventLock);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
EventRefuse(
    _In_ PIRP Irp,
    _In_ PKSEVENTDATA EventData,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(EventEntry);

    return STATUS_DEVICE_BUSY;
}

static
VOID
NTAPI
EventRemove(
    _In_ PFILE_OBJECT FileObject,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    RemoveCalls++;
    RemoveIrql = KeGetCurrentIrql();
    RemovedFile = FileObject;
    RemoveEntryList(&EventEntry->ListEntry);
}

static
VOID
NTAPI
EventDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    DpcCalls++;
}

static const KSEVENT_ITEM EventItems[] =
{
    { 1, sizeof(KSEVENTDATA), 0, NULL, NULL, NULL },
    { 2, sizeof(KSEVENTDATA), EXTRA_DATA, EventAdd, EventRemove, NULL },
    { 3, sizeof(KSEVENTDATA), 0, EventRefuse, NULL, NULL },
    { 4, sizeof(KSEVENT_TIME_MARK), 0, NULL, NULL, NULL },
};

static const KSEVENT_SET EventSets[] =
{
    { &EventSetId, RTL_NUMBER_OF(EventItems), EventItems },
};

static
PIRP
EventIrp(
    _In_ ULONG ControlCode,
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _In_opt_ PVOID Output,
    _In_ ULONG OutputLength)
{
    PIO_STACK_LOCATION IoStack;
    PIRP Irp;

    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
        return NULL;
    IoSetNextIrpStackLocation(Irp);
    IoStack = IoGetCurrentIrpStackLocation(Irp);
    IoStack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    IoStack->FileObject = FileObject;
    IoStack->Parameters.DeviceIoControl.IoControlCode = ControlCode;
    IoStack->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    IoStack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    IoStack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = Output;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = MAXULONG_PTR;
    return Irp;
}

static
VOID
EventFreeIrp(
    _In_ PIRP Irp)
{
    ok_eq_hex(Irp->IoStatus.Status, STATUS_NOT_SUPPORTED);
    if (Irp->AssociatedIrp.SystemBuffer != NULL)
        ExFreePool(Irp->AssociatedIrp.SystemBuffer);
    IoFreeIrp(Irp);
}

static
NTSTATUS
EventEnable(
    _In_ const GUID *Set,
    _In_ ULONG Id,
    _In_ ULONG Flags,
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PKSEVENTDATA Data,
    _In_ ULONG DataLength)
{
    NTSTATUS Status;
    KSEVENT Event;
    PIRP Irp;

    RtlZeroMemory(&Event, sizeof(Event));
    Event.Set = *Set;
    Event.Id = Id;
    Event.Flags = Flags;
    Irp = EventIrp(IOCTL_KS_ENABLE_EVENT, FileObject, &Event, sizeof(Event), Data, DataLength);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KsEnableEvent(Irp, RTL_NUMBER_OF(EventSets), EventSets, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_ulongptr(Irp->IoStatus.Information, MAXULONG_PTR);
    EventFreeIrp(Irp);
    return Status;
}

static
NTSTATUS
EventDisable(
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PKSEVENTDATA Data,
    _In_ ULONG DataLength)
{
    NTSTATUS Status;
    PIRP Irp;

    Irp = EventIrp(IOCTL_KS_DISABLE_EVENT, FileObject, Data, DataLength, NULL, 0);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KsDisableEvent(Irp, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_ulongptr(Irp->IoStatus.Information, MAXULONG_PTR);
    EventFreeIrp(Irp);
    return Status;
}

static
NTSTATUS
EventQuery(
    _In_ PKSEVENTDATA Data,
    _Out_opt_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG_PTR Information)
{
    KSQUERYBUFFER Query;
    NTSTATUS Status;
    PIRP Irp;

    *Information = MAXULONG_PTR;
    RtlZeroMemory(&Query, sizeof(Query));
    Query.Event.Set = EventSetId;
    Query.Event.Id = 1;
    Query.Event.Flags = KSEVENT_TYPE_QUERYBUFFER;
    Query.EventData = Data;
    Irp = EventIrp(IOCTL_KS_ENABLE_EVENT, EventFiles[0], &Query, sizeof(Query), Buffer, Length);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KsEnableEvent(Irp, RTL_NUMBER_OF(EventSets), EventSets, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    *Information = Irp->IoStatus.Information;
    if (Status == STATUS_SUCCESS && Irp->AssociatedIrp.SystemBuffer != NULL && *Information <= Length)
        RtlCopyMemory(Buffer, Irp->AssociatedIrp.SystemBuffer, *Information);
    EventFreeIrp(Irp);
    return Status;
}

static
VOID
TestEnableDisable(VOID)
{
    KSEVENTDATA Data[3];
    KSEVENT_TIME_MARK Mark;
    PKSEVENT_ENTRY Entry;
    KEVENT Target;
    ULONG i;

    KeInitializeEvent(&Target, SynchronizationEvent, FALSE);
    RtlZeroMemory(Data, sizeof(Data));
    for (i = 0; i < RTL_NUMBER_OF(Data); i++)
    {
        Data[i].NotificationType = KSEVENTF_EVENT_OBJECT;
        Data[i].EventObject.Event = &Target;
    }

    ok_eq_hex(EventEnable(&OtherSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_PROPSET_NOT_FOUND);
    ok_eq_hex(EventEnable(&EventSetId, 9, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_NOT_FOUND);
    ok_eq_hex(EventEnable(&EventSetId, 3, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_DEVICE_BUSY);
    ok_eq_hex(EventEnable(&EventSetId, 4, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_BUFFER_TOO_SMALL);
    ok_bool_true(IsListEmpty(&EventList), "Nothing enabled");
    ok_eq_hex(EventEnable(&EventSetId, 0, KSEVENT_TYPE_SETSUPPORT, EventFiles[0], NULL, 0), STATUS_SUCCESS);
    ok_eq_hex(EventEnable(&OtherSetId, 0, KSEVENT_TYPE_SETSUPPORT, EventFiles[0], NULL, 0), STATUS_PROPSET_NOT_FOUND);
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_BASICSUPPORT, EventFiles[0], NULL, 0), STATUS_SUCCESS);

    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_SUCCESS);
    ok_bool_false(IsListEmpty(&EventList), "Nothing on the list");
    if (IsListEmpty(&EventList))
        return;
    Entry = CONTAINING_RECORD(EventList.Flink, KSEVENT_ENTRY, ListEntry);
    ok_eq_pointer(Entry->EventData, &Data[0]);
    ok_eq_pointer(Entry->FileObject, EventFiles[0]);
    ok_eq_pointer(Entry->EventSet, &EventSets[0]);
    ok_eq_pointer(Entry->EventItem, &EventItems[0]);
    ok_eq_pointer(Entry->Object, NULL);
    ok_eq_ulong(Entry->NotificationType, (ULONG)KSEVENTF_EVENT_OBJECT);
    ok_eq_ulong(Entry->Flags, 0UL);

    /* A recurring event stays, and a set or an identifier that differs does not match */
    KsGenerateEventList((GUID *)&EventSetId, 1, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_long(KeResetEvent(&Target), 1L);
    KsGenerateEventList(NULL, 1, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_long(KeResetEvent(&Target), 1L);
    KsGenerateEventList((GUID *)&OtherSetId, 1, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    KsGenerateEventList((GUID *)&EventSetId, 2, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_long(KeResetEvent(&Target), 0L);

    /* The pointer and the file object identify the event */
    ok_eq_hex(EventDisable(EventFiles[0], &Data[1], sizeof(Data[1])), STATUS_UNSUCCESSFUL);
    ok_eq_hex(EventDisable(EventFiles[1], &Data[0], sizeof(Data[0])), STATUS_INVALID_PARAMETER);
    ok_eq_hex(EventDisable(EventFiles[0], &Data[0], sizeof(Data[0]) - 1), STATUS_INVALID_BUFFER_SIZE);
    ok_eq_hex(EventDisable(EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_SUCCESS);
    ok_bool_true(IsListEmpty(&EventList), "Disabled");
    ok_eq_hex(EventDisable(EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_UNSUCCESSFUL);

    /* An empty request disables every event of its file object, and only these */
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data[0], sizeof(Data[0])), STATUS_SUCCESS);
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data[1], sizeof(Data[1])), STATUS_SUCCESS);
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[1], &Data[2], sizeof(Data[2])), STATUS_SUCCESS);
    ok_eq_hex(EventDisable(EventFiles[0], NULL, 0), STATUS_SUCCESS);
    Entry = CONTAINING_RECORD(EventList.Flink, KSEVENT_ENTRY, ListEntry);
    ok_eq_pointer(EventList.Flink, EventList.Blink);
    ok_eq_pointer(Entry->FileObject, EventFiles[1]);
    KsFreeEventList(EventFiles[1], &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_bool_true(IsListEmpty(&EventList), "Freed");

    RtlZeroMemory(&Mark, sizeof(Mark));
    Mark.EventData = Data[0];
    ok_eq_hex(EventEnable(&EventSetId, 4, KSEVENT_TYPE_ENABLE, EventFiles[0], &Mark.EventData, sizeof(Mark)), STATUS_SUCCESS);
    ok_eq_hex(EventDisable(EventFiles[0], &Mark.EventData, sizeof(KSEVENTDATA)), STATUS_SUCCESS);
}

static
VOID
TestHandlers(VOID)
{
    KSEVENTDATA Data;
    KEVENT Target;

    KeInitializeEvent(&Target, SynchronizationEvent, FALSE);
    RtlZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_EVENT_OBJECT;
    Data.EventObject.Event = &Target;

    AddedEntry = NULL;
    RemoveCalls = 0;
    ok_eq_hex(EventEnable(&EventSetId, 2, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    ok_eq_pointer(EventList.Flink, &AddedEntry->ListEntry);
    KsGenerateEventList(NULL, 2, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_long(KeResetEvent(&Target), 1L);
    ok_eq_hex(EventDisable(EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    ok_eq_ulong(RemoveCalls, 1UL);
    ok_eq_pointer(RemovedFile, EventFiles[0]);
    ok_eq_uint(RemoveIrql, DISPATCH_LEVEL);
    ok_bool_true(IsListEmpty(&EventList), "Removed");

    /* A one-shot event removes itself */
    RemoveCalls = 0;
    ok_eq_hex(EventEnable(&EventSetId, 2, KSEVENT_TYPE_ONESHOT, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    ok_eq_ulong(AddedEntry->Flags, (ULONG)KSEVENT_ENTRY_ONESHOT);
    KsGenerateEventList(NULL, 2, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_long(KeResetEvent(&Target), 1L);
    ok_eq_ulong(RemoveCalls, 1UL);
    ok_bool_true(IsListEmpty(&EventList), "One shot");
    KsGenerateEventList(NULL, 2, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_long(KeResetEvent(&Target), 0L);
}

static
VOID
TestNotifications(VOID)
{
    KSEMAPHORE Semaphore;
    KSEVENTDATA Data;
    KIRQL OldIrql;
    KEVENT Target;
    HANDLE Handle;
    NTSTATUS Status;
    PKEVENT Event;
    KDPC Dpc;

    KeInitializeSemaphore(&Semaphore, 0, 10);
    RtlZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_SEMAPHORE_OBJECT;
    Data.SemaphoreObject.Semaphore = &Semaphore;
    Data.SemaphoreObject.Adjustment = 3;
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    KsGenerateEventList(NULL, 1, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    ok_eq_long(KeReadStateSemaphore(&Semaphore), 3L);
    ok_eq_hex(EventDisable(EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);

    DpcCalls = 0;
    KeInitializeDpc(&Dpc, EventDpc, NULL);
    RtlZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_DPC;
    Data.Dpc.Dpc = &Dpc;
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ONESHOT, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    KsGenerateEventList(NULL, 1, &EventList, KSEVENTS_SPINLOCK, &EventLock);
    KeFlushQueuedDpcs();
    ok_eq_ulong(DpcCalls, 1UL);
    ok_bool_true(IsListEmpty(&EventList), "One shot DPC");

    Status = ZwCreateEvent(&Handle, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&Data, sizeof(Data));
        Data.NotificationType = KSEVENTF_EVENT_HANDLE;
        Data.EventHandle.Event = Handle;
        ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
        Status = ObReferenceObjectByHandle(Handle, EVENT_ALL_ACCESS, *ExEventObjectType, KernelMode, (PVOID *)&Event, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ZwClose(Handle);
        KsGenerateEventList(NULL, 1, &EventList, KSEVENTS_SPINLOCK, &EventLock);
        if (NT_SUCCESS(Status))
        {
            ok_eq_long(KeReadStateEvent(Event), 1L);
            ObDereferenceObject(Event);
        }
        ok_eq_hex(EventDisable(EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    }

    RtlZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_EVENT_HANDLE;
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data, sizeof(Data)), STATUS_INVALID_HANDLE);
    ok_bool_true(IsListEmpty(&EventList), "Bad handle");

    /* Above DISPATCH_LEVEL the event is signaled from a DPC, and a one-shot entry is off the list all the same */
    KeInitializeEvent(&Target, NotificationEvent, FALSE);
    RtlZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_EVENT_OBJECT;
    Data.EventObject.Event = &Target;
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ONESHOT, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    if (!IsListEmpty(&EventList))
    {
        KeRaiseIrql(HIGH_LEVEL, &OldIrql);
        Status = KsGenerateEvent(CONTAINING_RECORD(EventList.Flink, KSEVENT_ENTRY, ListEntry));
        KeLowerIrql(OldIrql);
        ok_eq_hex(Status, STATUS_SUCCESS);
        KeFlushQueuedDpcs();
        ok_eq_long(KeReadStateEvent(&Target), 1L);
        ok_bool_true(IsListEmpty(&EventList), "One shot above DISPATCH_LEVEL");
    }
}

static
VOID
TestBuffered(VOID)
{
    static CHAR First[] = "first", Second[] = "second one";
    ULONG_PTR Information;
    KSEVENTDATA Data;
    PKSEVENT_ENTRY Entry;
    CHAR Buffer[32];
    KIRQL OldIrql;
    KEVENT Target;

    KeInitializeEvent(&Target, SynchronizationEvent, FALSE);
    RtlZeroMemory(&Data, sizeof(Data));
    Data.NotificationType = KSEVENTF_EVENT_OBJECT;
    Data.EventObject.Event = &Target;

    ok_eq_hex(EventQuery(&Data, Buffer, sizeof(Buffer), &Information), STATUS_NOT_FOUND);
    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLE, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    ok_eq_hex(EventQuery(&Data, Buffer, sizeof(Buffer), &Information), STATUS_INVALID_PARAMETER);
    ok_eq_hex(EventDisable(EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);

    ok_eq_hex(EventEnable(&EventSetId, 1, KSEVENT_TYPE_ENABLEBUFFERED, EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    if (IsListEmpty(&EventList))
        return;
    Entry = CONTAINING_RECORD(EventList.Flink, KSEVENT_ENTRY, ListEntry);
    ok_eq_ulong(Entry->Flags, (ULONG)KSEVENT_ENTRY_BUFFERED);
    ok_eq_hex(EventQuery(&Data, Buffer, sizeof(Buffer), &Information), STATUS_NO_MORE_ENTRIES);

    KeAcquireSpinLock(&EventLock, &OldIrql);
    ok_eq_hex(KsGenerateDataEvent(Entry, sizeof(First), First), STATUS_SUCCESS);
    ok_eq_hex(KsGenerateDataEvent(Entry, sizeof(Second), Second), STATUS_SUCCESS);
    KeReleaseSpinLock(&EventLock, OldIrql);
    ok_eq_long(KeResetEvent(&Target), 1L);

    ok_eq_hex(EventQuery(&Data, NULL, 0, &Information), STATUS_BUFFER_OVERFLOW);
    ok_eq_ulongptr(Information, sizeof(First));
    ok_eq_hex(EventQuery(&Data, Buffer, sizeof(First) - 1, &Information), STATUS_BUFFER_TOO_SMALL);
    ok_eq_hex(EventQuery(&Data, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(First));
    ok_eq_str(Buffer, First);
    ok_eq_hex(EventQuery(&Data, Buffer, sizeof(Buffer), &Information), STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(Second));
    ok_eq_str(Buffer, Second);
    ok_eq_hex(EventQuery(&Data, Buffer, sizeof(Buffer), &Information), STATUS_NO_MORE_ENTRIES);

    KeAcquireSpinLock(&EventLock, &OldIrql);
    ok_eq_hex(KsGenerateDataEvent(Entry, sizeof(First), First), STATUS_SUCCESS);
    KeReleaseSpinLock(&EventLock, OldIrql);
    ok_eq_hex(EventDisable(EventFiles[0], &Data, sizeof(Data)), STATUS_SUCCESS);
    ok_bool_true(IsListEmpty(&EventList), "Buffered event disabled");
}

START_TEST(KsEvent)
{
    UNICODE_STRING Null = RTL_CONSTANT_STRING(L"\\Device\\Null");
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    InitializeListHead(&EventList);
    KeInitializeSpinLock(&EventLock);
    Status = IoGetDeviceObjectPointer(&Null, FILE_READ_DATA, &EventFiles[0], &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = IoGetDeviceObjectPointer(&Null, FILE_READ_DATA, &EventFiles[1], &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        TestEnableDisable();
        TestHandlers();
        TestNotifications();
        TestBuffered();
        ObDereferenceObject(EventFiles[1]);
    }
    ObDereferenceObject(EventFiles[0]);
}
