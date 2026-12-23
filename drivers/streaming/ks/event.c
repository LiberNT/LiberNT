/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Event sets and event notification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_EVENT_TAG 'vEsK'

#define KSP_KERNEL_NOTIFICATIONS \
    (KSEVENTF_EVENT_OBJECT | KSEVENTF_SEMAPHORE_OBJECT | KSEVENTF_DPC | KSEVENTF_WORKITEM | KSEVENTF_KSWORKITEM)

/* Follows the entry and the extra data its event item asked for */
typedef struct _KSP_EVENT
{
    KSBUFFER_ITEM Buffer;
    KSEVENTDATA Data;
    PKSEVENT_ENTRY Entry;
    PVOID Target;
    volatile LONG Pending;
    KDPC Release;
} KSP_EVENT, *PKSP_EVENT;

typedef struct _KSP_EVENT_DATA
{
    LIST_ENTRY ListEntry;
    ULONG Length;
    DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) UCHAR Data[ANYSIZE_ARRAY];
} KSP_EVENT_DATA, *PKSP_EVENT_DATA;

typedef struct _KSP_EVENT_LIST
{
    PLIST_ENTRY Head;
    KSEVENTS_LOCKTYPE LockType;
    PVOID Lock;
} KSP_EVENT_LIST, *PKSP_EVENT_LIST;

static KDEFERRED_ROUTINE KspEventDpc;

static
PKSP_EVENT
KspEventFromEntry(
    _In_ PKSEVENT_ENTRY Entry)
{
    PKSP_EVENT Event = CONTAINING_RECORD(Entry->BufferItem, KSP_EVENT, Buffer);

    ASSERT(Event->Entry == Entry);
    return Event;
}

KIRQL
KspAcquireEventsLock(
    _In_ KSEVENTS_LOCKTYPE LockType,
    _In_opt_ PVOID Lock)
{
    KIRQL OldIrql = KeGetCurrentIrql();

    ASSERT(LockType == KSEVENTS_NONE || Lock != NULL);
    switch (LockType)
    {
        case KSEVENTS_NONE:
            break;
        case KSEVENTS_SPINLOCK:
            KeAcquireSpinLock((PKSPIN_LOCK)Lock, &OldIrql);
            break;
        case KSEVENTS_MUTEX:
            KeWaitForSingleObject(Lock, Executive, KernelMode, FALSE, NULL);
            break;
        case KSEVENTS_FMUTEX:
            ExAcquireFastMutex((PFAST_MUTEX)Lock);
            break;
        case KSEVENTS_FMUTEXUNSAFE:
            KeEnterCriticalRegion();
            ExAcquireFastMutexUnsafe((PFAST_MUTEX)Lock);
            break;
        case KSEVENTS_INTERRUPT:
            OldIrql = KeAcquireInterruptSpinLock((PKINTERRUPT)Lock);
            break;
        case KSEVENTS_ERESOURCE:
            KeEnterCriticalRegion();
            ExAcquireResourceExclusiveLite((PERESOURCE)Lock, TRUE);
            break;
        default:
            ASSERT(FALSE);
            break;
    }
    return OldIrql;
}

VOID
KspReleaseEventsLock(
    _In_ KSEVENTS_LOCKTYPE LockType,
    _In_opt_ PVOID Lock,
    _In_ KIRQL OldIrql)
{
    switch (LockType)
    {
        case KSEVENTS_NONE:
            break;
        case KSEVENTS_SPINLOCK:
            KeReleaseSpinLock((PKSPIN_LOCK)Lock, OldIrql);
            break;
        case KSEVENTS_MUTEX:
            KeReleaseMutex((PKMUTEX)Lock, FALSE);
            break;
        case KSEVENTS_FMUTEX:
            ExReleaseFastMutex((PFAST_MUTEX)Lock);
            break;
        case KSEVENTS_FMUTEXUNSAFE:
            ExReleaseFastMutexUnsafe((PFAST_MUTEX)Lock);
            KeLeaveCriticalRegion();
            break;
        case KSEVENTS_INTERRUPT:
            KeReleaseInterruptSpinLock((PKINTERRUPT)Lock, OldIrql);
            break;
        case KSEVENTS_ERESOURCE:
            ExReleaseResourceLite((PERESOURCE)Lock);
            KeLeaveCriticalRegion();
            break;
        default:
            ASSERT(FALSE);
            break;
    }
}

static
KIRQL
KspLockList(
    _In_ const KSP_EVENT_LIST *List)
{
    return KspAcquireEventsLock(List->LockType, List->Lock);
}

static
VOID
KspUnlockList(
    _In_ const KSP_EVENT_LIST *List,
    _In_ KIRQL OldIrql)
{
    KspReleaseEventsLock(List->LockType, List->Lock, OldIrql);
}

static
VOID
KspDereferenceEvent(
    _In_ PKSP_EVENT Event)
{
    PKSP_EVENT_DATA Data;
    LONG References;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    References = InterlockedDecrement((volatile LONG *)&Event->Buffer.DpcItem.ReferenceCount);
    ASSERT(References >= 0);
    if (References != 0)
        return;

    while (!IsListEmpty(&Event->Buffer.BufferList))
    {
        Data = CONTAINING_RECORD(RemoveHeadList(&Event->Buffer.BufferList), KSP_EVENT_DATA, ListEntry);
        ExFreePoolWithTag(Data, KSP_EVENT_TAG);
    }
    if (Event->Entry->Object != NULL)
        ObDereferenceObject(Event->Entry->Object);
    ExFreePoolWithTag(Event->Entry, KSP_EVENT_TAG);
}

static
NTSTATUS
KspReleaseSemaphore(
    _In_ PKSP_EVENT Event,
    _In_ KPRIORITY Increment)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        KeReleaseSemaphore(Event->Target, Increment, (LONG)Event->Entry->SemaphoreAdjustment, FALSE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static
NTSTATUS
KspNotify(
    _In_ PKSP_EVENT Event)
{
    PKSEVENT_ENTRY Entry = Event->Entry;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    switch (Entry->NotificationType)
    {
        case KSEVENTF_EVENT_HANDLE:
            KeSetEvent(Event->Target, IO_NO_INCREMENT, FALSE);
            return STATUS_SUCCESS;
        case KSEVENTF_EVENT_OBJECT:
            KeSetEvent(Event->Target, Event->Data.EventObject.Increment, FALSE);
            return STATUS_SUCCESS;
        case KSEVENTF_SEMAPHORE_HANDLE:
            return KspReleaseSemaphore(Event, IO_NO_INCREMENT);
        case KSEVENTF_SEMAPHORE_OBJECT:
            return KspReleaseSemaphore(Event, Event->Data.SemaphoreObject.Increment);
        case KSEVENTF_WORKITEM:
            ExQueueWorkItem(Event->Target, Event->Data.WorkItem.WorkQueueType);
            return STATUS_SUCCESS;
        case KSEVENTF_KSWORKITEM:
            return KsQueueWorkItem(Event->Data.KsWorkItem.KsWorkerObject, Event->Target);
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static
VOID
NTAPI
KspEventDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKSP_EVENT Event = DeferredContext;
    LONG Pending;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    for (Pending = InterlockedExchange(&Event->Pending, 0); Pending > 0; Pending--)
        KspNotify(Event);
    KspDereferenceEvent(Event);
}

static
VOID
NTAPI
KspReleaseDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KspDereferenceEvent(DeferredContext);
}

static
VOID
KspQueueNotification(
    _In_ PKSP_EVENT Event)
{
    LONG References;

    References = InterlockedIncrement((volatile LONG *)&Event->Buffer.DpcItem.ReferenceCount);
    ASSERT(References > 1);
    InterlockedIncrement(&Event->Pending);
    if (KeInsertQueueDpc(&Event->Buffer.DpcItem.Dpc, NULL, NULL))
        return;

    /* The queued DPC holds its own reference and takes this notification too */
    References = InterlockedDecrement((volatile LONG *)&Event->Buffer.DpcItem.ReferenceCount);
    ASSERT(References > 0);
}

/* Called with the lock of the list held: the caller sees the entry either on the list and usable, or gone */
static
VOID
KspUnlinkEntry(
    _In_ PKSEVENT_ENTRY Entry)
{
    ASSERT((Entry->Flags & KSEVENT_ENTRY_DELETED) == 0);
    Entry->Flags |= KSEVENT_ENTRY_DELETED;
    if (Entry->EventItem->RemoveHandler != NULL)
        Entry->EventItem->RemoveHandler(Entry->FileObject, Entry);
    else
        RemoveEntryList(&Entry->ListEntry);
}

static
NTSTATUS
KspBufferEventData(
    _In_ PKSP_EVENT Event,
    _In_ ULONG DataSize,
    _In_reads_bytes_(DataSize) const VOID *Data)
{
    PKSP_EVENT_DATA Buffered;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (DataSize > MAXULONG - FIELD_OFFSET(KSP_EVENT_DATA, Data))
        return STATUS_INVALID_PARAMETER;
    Buffered = ExAllocatePoolWithTag(NonPagedPoolNx, FIELD_OFFSET(KSP_EVENT_DATA, Data) + DataSize, KSP_EVENT_TAG);
    if (Buffered == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Buffered->Length = DataSize;
    RtlCopyMemory(Buffered->Data, Data, DataSize);
    InsertTailList(&Event->Buffer.BufferList, &Buffered->ListEntry);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsGenerateDataEvent(
    _In_ PKSEVENT_ENTRY EventEntry,
    _In_ ULONG DataSize,
    _In_reads_bytes_opt_(DataSize) PVOID Data)
{
    BOOLEAN OneShot = (EventEntry->Flags & KSEVENT_ENTRY_ONESHOT) != 0;
    PKSP_EVENT Event = KspEventFromEntry(EventEntry);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT((EventEntry->Flags & KSEVENT_ENTRY_DELETED) == 0);
    ASSERT(Data != NULL || DataSize == 0);

    if ((EventEntry->Flags & KSEVENT_ENTRY_BUFFERED) != 0 && Data != NULL)
    {
        Status = KspBufferEventData(Event, DataSize, Data);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (OneShot)
        KspUnlinkEntry(EventEntry);

    if (EventEntry->NotificationType == KSEVENTF_DPC)
        KeInsertQueueDpc(Event->Target, ULongToPtr(DataSize), Data);
    else if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        KspQueueNotification(Event);
    else
        Status = KspNotify(Event);

    if (!OneShot)
        return Status;
    if (KeGetCurrentIrql() <= DISPATCH_LEVEL)
    {
        KspDereferenceEvent(Event);
        return Status;
    }

    KeInsertQueueDpc(&Event->Release, NULL, NULL);
    return Status;
}

NTSTATUS
NTAPI
KsGenerateEvent(
    _In_ PKSEVENT_ENTRY EventEntry)
{
    return KsGenerateDataEvent(EventEntry, 0, NULL);
}

VOID
NTAPI
KsGenerateEventList(
    _In_opt_ GUID *Set,
    _In_ ULONG EventId,
    _In_ PLIST_ENTRY EventsList,
    _In_ KSEVENTS_LOCKTYPE EventsFlags,
    _In_ PVOID EventsLock)
{
    PLIST_ENTRY Current, Next;
    PKSEVENT_ENTRY Entry;
    KIRQL OldIrql;

    OldIrql = KspAcquireEventsLock(EventsFlags, EventsLock);
    for (Current = EventsList->Flink; Current != EventsList; Current = Next)
    {
        Next = Current->Flink;
        Entry = CONTAINING_RECORD(Current, KSEVENT_ENTRY, ListEntry);
        if ((Entry->Flags & KSEVENT_ENTRY_DELETED) != 0 || Entry->EventItem->EventId != EventId)
            continue;
        if (Set != NULL && !IsEqualGUID(Entry->EventSet->Set, Set))
            continue;
        KsGenerateEvent(Entry);
    }
    KspReleaseEventsLock(EventsFlags, EventsLock, OldIrql);
}

VOID
NTAPI
KsDiscardEvent(
    _In_ PKSEVENT_ENTRY EventEntry)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KspDereferenceEvent(KspEventFromEntry(EventEntry));
}

static
PKSEVENT_ENTRY
KspFindEntry(
    _In_ const KSP_EVENT_LIST *List,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ const KSEVENTDATA *EventData)
{
    PKSEVENT_ENTRY Entry;
    PLIST_ENTRY Current;

    for (Current = List->Head->Flink; Current != List->Head; Current = Current->Flink)
    {
        Entry = CONTAINING_RECORD(Current, KSEVENT_ENTRY, ListEntry);
        if ((Entry->Flags & KSEVENT_ENTRY_DELETED) != 0 || (FileObject != NULL && Entry->FileObject != FileObject))
            continue;
        if (EventData == NULL || Entry->EventData == EventData)
            return Entry;
    }
    return NULL;
}

static
NTSTATUS
KspRemoveEntry(
    _In_ const KSP_EVENT_LIST *List,
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ const KSEVENTDATA *EventData)
{
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    PKSEVENT_ENTRY Entry;
    KIRQL OldIrql;

    OldIrql = KspLockList(List);
    Entry = KspFindEntry(List, FileObject, EventData);
    if (Entry != NULL)
        KspUnlinkEntry(Entry);
    else if (EventData != NULL && KspFindEntry(List, NULL, EventData) != NULL)
        Status = STATUS_INVALID_PARAMETER;
    KspUnlockList(List, OldIrql);

    if (Entry == NULL)
        return Status;
    KsDiscardEvent(Entry);
    return STATUS_SUCCESS;
}

VOID
NTAPI
KsFreeEventList(
    _In_ PFILE_OBJECT FileObject,
    _Inout_ PLIST_ENTRY EventsList,
    _In_ KSEVENTS_LOCKTYPE EventsFlags,
    _In_ PVOID EventsLock)
{
    const KSP_EVENT_LIST List = { EventsList, EventsFlags, EventsLock };

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    while (KspRemoveEntry(&List, FileObject, NULL) == STATUS_SUCCESS);
}

NTSTATUS
NTAPI
KsDisableEvent(
    _In_ PIRP Irp,
    _Inout_ PLIST_ENTRY EventsList,
    _In_ KSEVENTS_LOCKTYPE EventsFlags,
    _In_ PVOID EventsLock)
{
    const KSP_EVENT_LIST List = { EventsList, EventsFlags, EventsLock };
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = IoStack->Parameters.DeviceIoControl.InputBufferLength;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Length == 0)
    {
        KsFreeEventList(IoStack->FileObject, EventsList, EventsFlags, EventsLock);
        return STATUS_SUCCESS;
    }
    if (Length < sizeof(KSEVENTDATA))
        return STATUS_INVALID_BUFFER_SIZE;
    if (IoStack->Parameters.DeviceIoControl.Type3InputBuffer == NULL)
        return STATUS_UNSUCCESSFUL;
    return KspRemoveEntry(&List, IoStack->FileObject, IoStack->Parameters.DeviceIoControl.Type3InputBuffer);
}

static
NTSTATUS
KspReferenceTarget(
    _In_ PIRP Irp,
    _In_ const KSEVENTDATA *Data,
    _Inout_ PKSEVENT_ENTRY Entry,
    _Outptr_result_maybenull_ PVOID *Target)
{
    NTSTATUS Status;

    *Target = NULL;
    if (Irp->RequestorMode != KernelMode && (Data->NotificationType & KSP_KERNEL_NOTIFICATIONS) != 0)
        return STATUS_INVALID_PARAMETER;

    Entry->NotificationType = Data->NotificationType;
    switch (Data->NotificationType)
    {
        case KSEVENTF_EVENT_HANDLE:
            Status = ObReferenceObjectByHandle(Data->EventHandle.Event, EVENT_MODIFY_STATE, *ExEventObjectType,
                                               Irp->RequestorMode, &Entry->Object, NULL);
            break;
        case KSEVENTF_SEMAPHORE_HANDLE:
            Entry->SemaphoreAdjustment = (ULONG)Data->SemaphoreHandle.Adjustment;
            Status = ObReferenceObjectByHandle(Data->SemaphoreHandle.Semaphore, SEMAPHORE_MODIFY_STATE, *ExSemaphoreObjectType,
                                               Irp->RequestorMode, &Entry->Object, NULL);
            break;
        case KSEVENTF_SEMAPHORE_OBJECT:
            Entry->SemaphoreAdjustment = (ULONG)Data->SemaphoreObject.Adjustment;
            *Target = Data->SemaphoreObject.Semaphore;
            return STATUS_SUCCESS;
        case KSEVENTF_EVENT_OBJECT:
            *Target = Data->EventObject.Event;
            return STATUS_SUCCESS;
        case KSEVENTF_DPC:
            *Target = Data->Dpc.Dpc;
            return STATUS_SUCCESS;
        case KSEVENTF_WORKITEM:
            *Target = Data->WorkItem.WorkQueueItem;
            return STATUS_SUCCESS;
        case KSEVENTF_KSWORKITEM:
            *Target = Data->KsWorkItem.WorkQueueItem;
            return STATUS_SUCCESS;
        default:
            /* A type of the driver's own, which its handlers deal with */
            return STATUS_SUCCESS;
    }

    /* Only an object that came from a handle is referenced, and only such an object is in the entry */
    if (!NT_SUCCESS(Status))
        Entry->Object = NULL;
    *Target = Entry->Object;
    return Status;
}

static
NTSTATUS
KspCreateEntry(
    _In_ PIRP Irp,
    _In_ const KSEVENT_SET *Set,
    _In_ const KSEVENT_ITEM *Item,
    _In_ const KSP_REQUEST *Request,
    _In_ ULONG Type,
    _Out_ PKSEVENT_ENTRY *NewEntry)
{
    const KSEVENTDATA *Data = Request->Data;
    PKSEVENT_ENTRY Entry;
    PKSP_EVENT Event;
    NTSTATUS Status;
    PVOID Target;
    SIZE_T Size;

    Size = ALIGN_UP_BY(sizeof(KSEVENT_ENTRY) + (SIZE_T)Item->ExtraEntryData, MEMORY_ALLOCATION_ALIGNMENT);
    Entry = ExAllocatePoolWithTag(NonPagedPoolNx, Size + sizeof(KSP_EVENT), KSP_EVENT_TAG);
    if (Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Entry, Size + sizeof(KSP_EVENT));

    Status = KspReferenceTarget(Irp, Data, Entry, &Target);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Entry, KSP_EVENT_TAG);
        return Status;
    }

    Event = (PKSP_EVENT)((PUCHAR)Entry + Size);
    Event->Entry = Entry;
    Event->Data = *Data;
    Event->Target = Target;
    Event->Buffer.DpcItem.ReferenceCount = 1;
    KeInitializeDpc(&Event->Buffer.DpcItem.Dpc, KspEventDpc, Event);
    KeInitializeDpc(&Event->Release, KspReleaseDpc, Event);
    KeInitializeSpinLock(&Event->Buffer.DpcItem.AccessLock);
    InitializeListHead(&Event->Buffer.BufferList);

    Entry->BufferItem = &Event->Buffer;
    Entry->EventData = Irp->UserBuffer;
    Entry->EventSet = Set;
    Entry->EventItem = Item;
    Entry->FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    if ((Type & KSEVENT_TYPE_ONESHOT) != 0)
        Entry->Flags |= KSEVENT_ENTRY_ONESHOT;
    if ((Type & KSEVENT_TYPE_ENABLEBUFFERED) != 0)
        Entry->Flags |= KSEVENT_ENTRY_BUFFERED;
    InitializeListHead(&Entry->ListEntry);
    *NewEntry = Entry;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspEnable(
    _In_ PIRP Irp,
    _In_ const KSEVENT_SET *Set,
    _In_ const KSEVENT_ITEM *Item,
    _In_ const KSP_REQUEST *Request,
    _In_ ULONG Type,
    _In_ const KSP_EVENT_LIST *List)
{
    PKSEVENT_ENTRY Entry;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(Item->DataInput >= sizeof(KSEVENTDATA));
    if (Request->DataLength < max(Item->DataInput, sizeof(KSEVENTDATA)))
        return STATUS_BUFFER_TOO_SMALL;
    if (Item->AddHandler == NULL && List->Head == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = KspCreateEntry(Irp, Set, Item, Request, Type, &Entry);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Item->AddHandler != NULL)
    {
        KSEVENT_ENTRY_IRP_STORAGE(Irp) = Entry;
        Status = Item->AddHandler(Irp, Request->Data, Entry);
        if (!NT_SUCCESS(Status))
            KsDiscardEvent(Entry);
        return Status;
    }

    OldIrql = KspLockList(List);
    InsertTailList(List->Head, &Entry->ListEntry);
    KspUnlockList(List, OldIrql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspQueryBufferedData(
    _In_ PIRP Irp,
    _In_ const KSP_REQUEST *Request,
    _In_ const KSP_EVENT_LIST *List)
{
    const KSQUERYBUFFER *Query = (const KSQUERYBUFFER *)Request->Identifier;
    PKSP_EVENT_DATA Buffered = NULL;
    PKSEVENT_ENTRY Entry;
    PLIST_ENTRY Buffers;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (Request->IdentifierLength < sizeof(*Query))
        return STATUS_INVALID_BUFFER_SIZE;
    if (List->Head == NULL || Query->EventData == NULL)
        return STATUS_NOT_FOUND;

    OldIrql = KspLockList(List);
    Entry = KspFindEntry(List, IoGetCurrentIrpStackLocation(Irp)->FileObject, Query->EventData);
    if (Entry == NULL)
    {
        Status = STATUS_NOT_FOUND;
    }
    else if ((Entry->Flags & KSEVENT_ENTRY_BUFFERED) == 0)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (IsListEmpty(&Entry->BufferItem->BufferList))
    {
        Status = STATUS_NO_MORE_ENTRIES;
    }
    else
    {
        Buffers = &Entry->BufferItem->BufferList;
        Buffered = CONTAINING_RECORD(Buffers->Flink, KSP_EVENT_DATA, ListEntry);
        Status = KspCheckDataLength(Irp, Request->DataLength, Buffered->Length);
        if (Status == STATUS_SUCCESS)
            RemoveEntryList(&Buffered->ListEntry);
        else
            Buffered = NULL;
    }
    KspUnlockList(List, OldIrql);

    if (Buffered == NULL)
        return Status;
    if (Buffered->Length != 0)
        RtlCopyMemory(Request->Data, Buffered->Data, Buffered->Length);
    Irp->IoStatus.Information = Buffered->Length;
    ExFreePoolWithTag(Buffered, KSP_EVENT_TAG);
    return STATUS_SUCCESS;
}

static
NTSTATUS
KspEventDirection(
    _In_ const KSIDENTIFIER *Identifier,
    _In_opt_ const VOID *Context,
    _Out_ PULONG Direction)
{
    UNREFERENCED_PARAMETER(Context);

    *Direction = KSP_DATA_TO_CALLER;
    if ((Identifier->Flags & (KSEVENT_TYPE_ENABLE | KSEVENT_TYPE_ONESHOT | KSEVENT_TYPE_ENABLEBUFFERED)) != 0)
        *Direction = KSP_DATA_FROM_CALLER;
    return STATUS_SUCCESS;
}

NTSTATUS
KspHandleEvent(
    _In_ PIRP Irp,
    _In_ ULONG EventSetsCount,
    _In_reads_(EventSetsCount) const KSEVENT_SET *EventSet,
    _Inout_opt_ PLIST_ENTRY EventsList,
    _In_ KSEVENTS_LOCKTYPE EventsFlags,
    _In_opt_ PVOID EventsLock,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_ ULONG EventItemSize,
    _In_ ULONG NodeId)
{
    const KSP_EVENT_LIST List = { EventsList, EventsFlags, EventsLock };
    const KSEVENT_ITEM *Item;
    const KSEVENT_SET *Set;
    KSP_REQUEST Request;
    NTSTATUS Status;
    KSP_SETS Sets;
    ULONG Type;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (EventItemSize % sizeof(PVOID) != 0)
        return STATUS_INVALID_PARAMETER;
    Sets.Count = EventSetsCount;
    Sets.SetSize = sizeof(KSEVENT_SET);
    Sets.ItemSize = EventItemSize != 0 ? EventItemSize : sizeof(KSEVENT_ITEM);
    Sets.Sets = EventSet;
    ASSERT(Sets.ItemSize >= sizeof(KSEVENT_ITEM));

    Status = KspCaptureRequest(Irp, KspEventDirection, NULL, Allocator, NodeId, &Request);
    if (!NT_SUCCESS(Status))
        return Status;

    Type = Request.Identifier->Flags & ~KSEVENT_TYPE_TOPOLOGY;
    if (Type == KSEVENT_TYPE_SETSUPPORT && IsEqualGUID(&Request.Identifier->Set, &GUID_NULL))
        return KspListSets(Irp, &Sets, &Request);

    Set = KspFindSet(&Sets, &Request.Identifier->Set);
    if (Set == NULL)
        return STATUS_PROPSET_NOT_FOUND;
    KSEVENT_SET_IRP_STORAGE(Irp) = Set;
    if (Type == KSEVENT_TYPE_SETSUPPORT)
        return STATUS_SUCCESS;

    Item = KspFindItem(&Sets, Set, Request.Identifier->Id);
    if (Item == NULL)
        return STATUS_NOT_FOUND;
    if (EventItemSize != 0)
        KSEVENT_ITEM_IRP_STORAGE(Irp) = Item;

    switch (Type)
    {
        case KSEVENT_TYPE_BASICSUPPORT:
            if (Item->SupportHandler == NULL)
                return STATUS_SUCCESS;
            Status = Item->SupportHandler(Irp, Request.Identifier, Request.Data);
            return Status == STATUS_SOME_NOT_MAPPED ? STATUS_SUCCESS : Status;

        case KSEVENT_TYPE_QUERYBUFFER:
            return KspQueryBufferedData(Irp, &Request, &List);

        case KSEVENT_TYPE_ENABLE:
        case KSEVENT_TYPE_ONESHOT:
        case KSEVENT_TYPE_ENABLEBUFFERED:
        case KSEVENT_TYPE_ENABLE | KSEVENT_TYPE_ONESHOT:
        case KSEVENT_TYPE_ENABLE | KSEVENT_TYPE_ENABLEBUFFERED:
            return KspEnable(Irp, Set, Item, &Request, Type, &List);

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
NTAPI
KsEnableEventWithAllocator(
    _In_ PIRP Irp,
    _In_ ULONG EventSetsCount,
    _In_reads_(EventSetsCount) const KSEVENT_SET *EventSet,
    _Inout_opt_ PLIST_ENTRY EventsList,
    _In_opt_ KSEVENTS_LOCKTYPE EventsFlags,
    _In_opt_ PVOID EventsLock,
    _In_opt_ PFNKSALLOCATOR Allocator,
    _In_opt_ ULONG EventItemSize)
{
    return KspHandleEvent(Irp, EventSetsCount, EventSet, EventsList, EventsFlags, EventsLock, Allocator, EventItemSize, KSP_ANY_NODE);
}

NTSTATUS
NTAPI
KsEnableEvent(
    _In_ PIRP Irp,
    _In_ ULONG EventSetsCount,
    _In_reads_(EventSetsCount) const KSEVENT_SET *EventSet,
    _Inout_opt_ PLIST_ENTRY EventsList,
    _In_opt_ KSEVENTS_LOCKTYPE EventsFlags,
    _In_opt_ PVOID EventsLock)
{
    return KsEnableEventWithAllocator(Irp, EventSetsCount, EventSet, EventsList, EventsFlags, EventsLock, NULL, 0);
}
