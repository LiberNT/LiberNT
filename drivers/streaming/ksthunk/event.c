/*
 * PROJECT:     LiberNT Kernel Streaming Thunks
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Events of 32-bit programs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksthunk.h"

#define EVENT_ENABLE (KSEVENT_TYPE_ENABLE | KSEVENT_TYPE_ONESHOT | KSEVENT_TYPE_ENABLEBUFFERED)
#define EVENT_QUERY (KSEVENT_TYPE_SETSUPPORT | KSEVENT_TYPE_BASICSUPPORT | KSEVENT_TYPE_QUERYBUFFER)

/* What follows the data of an event, like the time of a clock event, has no pointers in it */
#define EVENT_GROWTH (sizeof(KSEVENTDATA) - sizeof(KSEVENTDATA32))

static
VOID
ThunkDeleteEvent(
    _In_ _Post_invalid_ PTHUNK_EVENT Event)
{
    KAPC_STATE ApcState;
    BOOLEAN Attached = FALSE;

    PAGED_CODE();
    if (Event->Process != PsGetCurrentProcess())
    {
        KeStackAttachProcess((PRKPROCESS)Event->Process, &ApcState);
        Attached = TRUE;
    }
    ThunkFree(Event->NativeData);
    if (Attached)
        KeUnstackDetachProcess(&ApcState);
    ObDereferenceObject(Event->Process);
    ExFreePoolWithTag(Event, THUNK_TAG);
}

static
NTSTATUS
ThunkCopyEventData(
    _Out_writes_bytes_(Length + EVENT_GROWTH) PVOID NativeData,
    _In_reads_bytes_(Length) const VOID *ClientData,
    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    KSEVENTDATA32 Client;
    KSEVENTDATA Native;

    _SEH2_TRY
    {
        ProbeForRead((PVOID)ClientData, Length, sizeof(ULONG));
        RtlCopyMemory(&Client, ClientData, sizeof(Client));
        RtlZeroMemory(&Native, sizeof(Native));
        Native.NotificationType = Client.NotificationType;
        if (Client.NotificationType == KSEVENTF_SEMAPHORE_HANDLE)
        {
            Native.SemaphoreHandle.Semaphore = ThunkHandle(Client.Handle);
            Native.SemaphoreHandle.Reserved = Client.Second;
            Native.SemaphoreHandle.Adjustment = (LONG)Client.Third;
        }
        else
        {
            Native.EventHandle.Event = ThunkHandle(Client.Handle);
            Native.EventHandle.Reserved[0] = Client.Second;
            Native.EventHandle.Reserved[1] = Client.Third;
        }
        RtlCopyMemory(NativeData, &Native, sizeof(Native));
        RtlCopyMemory((PUCHAR)NativeData + sizeof(Native), (const UCHAR *)ClientData + sizeof(Client), Length - sizeof(Client));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
ThunkEnableEvent(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PIRP Irp,
    _Out_ PBOOLEAN Handled)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = IoStack->Parameters.DeviceIoControl.OutputBufferLength, Flags = 0;
    PKSEVENT Request = IoStack->Parameters.DeviceIoControl.Type3InputBuffer;
    NTSTATUS Status = STATUS_SUCCESS;
    PTHUNK_EVENT Event;

    PAGED_CODE();
    *Handled = FALSE;
    if (IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Request) || Length < sizeof(KSEVENTDATA32) || Length > MAXUSHORT)
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        ProbeForRead(Request, sizeof(*Request), sizeof(ULONG));
        Flags = Request->Flags;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status) || (Flags & EVENT_QUERY) != 0 || (Flags & EVENT_ENABLE) == 0)
    {
        *Handled = !NT_SUCCESS(Status);
        return Status;
    }

    *Handled = TRUE;
    Event = ExAllocatePoolWithTag(PagedPool, sizeof(*Event), THUNK_TAG);
    if (Event == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ThunkAllocate(Length + EVENT_GROWTH, &Event->NativeData);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Event, THUNK_TAG);
        return Status;
    }
    Event->FileObject = IoStack->FileObject;
    Event->ClientData = Irp->UserBuffer;
    Event->Process = PsGetCurrentProcess();
    ObReferenceObject(Event->Process);

    Status = ThunkCopyEventData(Event->NativeData, Irp->UserBuffer, Length);
    if (NT_SUCCESS(Status))
    {
        Status = ThunkCallAndWait(Extension, Irp, Request, IoStack->Parameters.DeviceIoControl.InputBufferLength, Event->NativeData, Length + EVENT_GROWTH);
        Irp->Flags &= ~IRP_INPUT_OPERATION;
        Irp->IoStatus.Information = 0;
    }
    if (!NT_SUCCESS(Status))
    {
        ThunkDeleteEvent(Event);
        return Status;
    }
    ExAcquireFastMutex(&Extension->EventsMutex);
    InsertTailList(&Extension->Events, &Event->ListEntry);
    ExReleaseFastMutex(&Extension->EventsMutex);
    return Status;
}

/* Takes the events of a file out of the list: the one with this data, or all of them */
static
VOID
ThunkTakeEvents(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PVOID ClientData,
    _Out_ PLIST_ENTRY Taken)
{
    PLIST_ENTRY Current, Next;
    PTHUNK_EVENT Event;

    InitializeListHead(Taken);
    ExAcquireFastMutex(&Extension->EventsMutex);
    for (Current = Extension->Events.Flink; Current != &Extension->Events; Current = Next)
    {
        Next = Current->Flink;
        Event = CONTAINING_RECORD(Current, THUNK_EVENT, ListEntry);
        if (Event->FileObject != FileObject || (ClientData != NULL && (Event->ClientData != ClientData || Event->Process != PsGetCurrentProcess())))
            continue;
        RemoveEntryList(Current);
        InsertTailList(Taken, Current);
        if (ClientData != NULL)
            break;
    }
    ExReleaseFastMutex(&Extension->EventsMutex);
}

VOID
ThunkForgetEvents(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PFILE_OBJECT FileObject)
{
    LIST_ENTRY Taken;

    PAGED_CODE();
    ThunkTakeEvents(Extension, FileObject, NULL, &Taken);
    while (!IsListEmpty(&Taken))
        ThunkDeleteEvent(CONTAINING_RECORD(RemoveHeadList(&Taken), THUNK_EVENT, ListEntry));
}

NTSTATUS
ThunkDisableEvent(
    _In_ PTHUNK_EXTENSION Extension,
    _In_ PIRP Irp,
    _Out_ PBOOLEAN Handled)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = IoStack->Parameters.DeviceIoControl.InputBufferLength;
    PTHUNK_EVENT Event;
    LIST_ENTRY Taken;
    NTSTATUS Status;

    PAGED_CODE();
    *Handled = TRUE;
    if (Length == 0)
    {
        /* Every event of the file goes */
        Status = ThunkCallAndWait(Extension, Irp, NULL, 0, NULL, 0);
        if (NT_SUCCESS(Status))
            ThunkForgetEvents(Extension, IoStack->FileObject);
        return Status;
    }
    if (Length < sizeof(KSEVENTDATA32))
        return STATUS_INVALID_BUFFER_SIZE;
    if (IoStack->Parameters.DeviceIoControl.Type3InputBuffer == NULL)
        return STATUS_INVALID_PARAMETER;
    ThunkTakeEvents(Extension, IoStack->FileObject, IoStack->Parameters.DeviceIoControl.Type3InputBuffer, &Taken);
    if (IsListEmpty(&Taken))
        return STATUS_UNSUCCESSFUL;
    Event = CONTAINING_RECORD(RemoveHeadList(&Taken), THUNK_EVENT, ListEntry);
    Status = ThunkCallAndWait(Extension, Irp, Event->NativeData, sizeof(KSEVENTDATA), NULL, 0);
    ThunkDeleteEvent(Event);
    return Status;
}
