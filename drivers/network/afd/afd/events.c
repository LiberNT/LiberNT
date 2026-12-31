/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Set the event of a program when something happens that it has selected, and tell what it was
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "usermemory.h"

/* An event that was told is off until the call that arms it again */
static ULONG
AfdSelectedEvents(PAFD_FCB FCB)
{
    return FCB->PollState & FCB->EventSelectTriggers & ~FCB->EventSelectDisabled;
}

static VOID
AfdSignalSelectedEvents(PAFD_FCB FCB)
{
    if (FCB->EventSelect && AfdSelectedEvents(FCB))
        KeSetEvent(FCB->EventSelect, IO_NETWORK_INCREMENT, FALSE);
}

static NTSTATUS
AfdReferenceEvent(HANDLE Handle, KPROCESSOR_MODE Mode, PKEVENT *Event)
{
    *Event = NULL;
    if (!Handle)
        return STATUS_SUCCESS;
    return ObReferenceObjectByHandle(Handle, EVENT_MODIFY_STATE, *ExEventObjectType, Mode, (PVOID *)Event, NULL);
}

static NTSTATUS
AfdReadSelection(PIRP Irp, PIO_STACK_LOCATION IrpSp, PAFD_EVENT_SELECT_INFO Request)
{
    AFD_EVENT_SELECT_INFO32 Request32 = { 0 };
    NTSTATUS Status;

    if (!AfdIs32bitIoctl(Irp))
        return AfdReadRequest(Irp, IrpSp, Request, sizeof(*Request));
    Status = AfdReadRequest(Irp, IrpSp, &Request32, sizeof(Request32));
    Request->EventObject = UlongToHandle(Request32.EventObject);
    Request->Events = Request32.Events;
    return Status;
}

/* A call that fails leaves the present selection as it is */
NTSTATUS NTAPI
AfdEventSelect(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    AFD_EVENT_SELECT_INFO Request;
    PKEVENT Event, OldEvent;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    Status = AfdReadSelection(Irp, IrpSp, &Request);
    if (NT_SUCCESS(Status) && !Request.EventObject && Request.Events)
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status))
        Status = AfdReferenceEvent(Request.EventObject, Irp->RequestorMode, &Event);
    if (NT_SUCCESS(Status))
    {
        OldEvent = FCB->EventSelect;
        FCB->EventSelect = Event;
        FCB->EventSelectTriggers = Request.Events;
        if (OldEvent)
            ObDereferenceObject(OldEvent);
        AfdSignalSelectedEvents(FCB);
    }
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

/* The answer goes behind the handle in the request, where it begins with the events and has the same form for every program */
typedef struct _AFD_EVENT_REPORT
{
    ULONG Events;
    NTSTATUS Status[AFD_MAX_EVENTS];
} AFD_EVENT_REPORT;

C_ASSERT(sizeof(AFD_EVENT_REPORT) == sizeof(AFD_ENUM_NETWORK_EVENTS_INFO32) - FIELD_OFFSET(AFD_ENUM_NETWORK_EVENTS_INFO32, PollEvents));
C_ASSERT(FIELD_OFFSET(AFD_ENUM_NETWORK_EVENTS_INFO, EventStatus) == FIELD_OFFSET(AFD_ENUM_NETWORK_EVENTS_INFO, PollEvents) + sizeof(ULONG));

static NTSTATUS
AfdReadEnumeration(PIRP Irp, PIO_STACK_LOCATION IrpSp, PHANDLE Event, PVOID *Answer)
{
    PUCHAR Request = IrpSp->Parameters.DeviceIoControl.Type3InputBuffer;
    AFD_ENUM_NETWORK_EVENTS_INFO32 Request32 = { 0 };
    AFD_ENUM_NETWORK_EVENTS_INFO Native = { 0 };
    NTSTATUS Status;

    if (AfdIs32bitIoctl(Irp))
    {
        Status = AfdReadRequest(Irp, IrpSp, &Request32, sizeof(Request32));
        *Event = UlongToHandle(Request32.Event);
        *Answer = Request + FIELD_OFFSET(AFD_ENUM_NETWORK_EVENTS_INFO32, PollEvents);
        return Status;
    }
    Status = AfdReadRequest(Irp, IrpSp, &Native, sizeof(Native));
    *Event = Native.Event;
    *Answer = Request + FIELD_OFFSET(AFD_ENUM_NETWORK_EVENTS_INFO, PollEvents);
    return Status;
}

/* Events count as told, and the event of the program is reset, once the program has the answer */
NTSTATUS NTAPI
AfdEnumEvents(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    AFD_EVENT_REPORT Report = { 0 };
    HANDLE Handle;
    PKEVENT Event;
    NTSTATUS Status;
    PVOID Answer;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    Status = AfdReadEnumeration(Irp, IrpSp, &Handle, &Answer);
    if (NT_SUCCESS(Status))
        Status = AfdReferenceEvent(Handle, Irp->RequestorMode, &Event);
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);

    /* Only a connect that failed has a reason to tell. A connection that was reset or given up is known by its event */
    Report.Events = AfdSelectedEvents(FCB);
    if (Report.Events & AFD_EVENT_CONNECT_FAIL)
        Report.Status[FD_CONNECT_BIT] = FCB->PollStatus[FD_CONNECT_BIT];
    Status = AfdWriteMemory(Answer, &Report, sizeof(Report), Irp->RequestorMode);
    if (NT_SUCCESS(Status))
    {
        FCB->EventSelectDisabled |= Report.Events;
        if (Event)
            KeClearEvent(Event);
    }
    if (Event)
        ObDereferenceObject(Event);
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

/* The socket is locked and something has been added to its PollState */
VOID
PollReeval(PAFD_DEVICE_EXTENSION DeviceExt, PFILE_OBJECT FileObject)
{
    PAFD_FCB FCB = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceExt);

    if (!FCB)
        return;
    AfdAnswerPolls(FCB);
    AfdSignalSelectedEvents(FCB);
}
