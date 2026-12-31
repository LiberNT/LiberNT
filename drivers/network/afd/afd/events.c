/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Set the event of a program when something happens that it has selected, and tell what it was
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"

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

/* A call that fails leaves the present selection as it is */
NTSTATUS NTAPI
AfdEventSelect(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    const ULONG Size = AfdIs32bitIoctl(Irp) ? sizeof(AFD_EVENT_SELECT_INFO32) : sizeof(AFD_EVENT_SELECT_INFO);
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PAFD_EVENT_SELECT_INFO Request;
    PKEVENT Event, OldEvent;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < Size)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);
    Request = LockRequest(Irp, IrpSp, FALSE, NULL);
    if (!Request)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);
    if (!Request->EventObject && Request->Events)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);

    Status = AfdReferenceEvent(Request->EventObject, Irp->RequestorMode, &Event);
    if (NT_SUCCESS(Status))
    {
        OldEvent = FCB->EventSelect;
        FCB->EventSelect = Event;
        FCB->EventSelectTriggers = Request->Events;
        if (OldEvent)
            ObDereferenceObject(OldEvent);
        AfdSignalSelectedEvents(FCB);
    }
    return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
}

NTSTATUS NTAPI
AfdEnumEvents(PDEVICE_OBJECT DeviceObject, PIRP Irp, PIO_STACK_LOCATION IrpSp)
{
    const ULONG Size = AfdIs32bitIoctl(Irp) ? sizeof(AFD_ENUM_NETWORK_EVENTS_INFO32) : sizeof(AFD_ENUM_NETWORK_EVENTS_INFO);
    PAFD_FCB FCB = IrpSp->FileObject->FsContext;
    PAFD_ENUM_NETWORK_EVENTS_INFO Request;
    NTSTATUS Status;
    PKEVENT Event;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (!SocketAcquireStateLock(FCB))
        return LostSocket(Irp);
    if (IrpSp->Parameters.DeviceIoControl.InputBufferLength < Size)
        return UnlockAndMaybeComplete(FCB, STATUS_INVALID_PARAMETER, Irp, 0);
    Request = LockRequest(Irp, IrpSp, TRUE, NULL);
    if (!Request)
        return UnlockAndMaybeComplete(FCB, STATUS_NO_MEMORY, Irp, 0);
    Status = AfdReferenceEvent(Request->Event, Irp->RequestorMode, &Event);
    if (!NT_SUCCESS(Status))
        return UnlockAndMaybeComplete(FCB, Status, Irp, 0);
    if (Event)
    {
        KeClearEvent(Event);
        ObDereferenceObject(Event);
    }

    /* Only a connect that failed has a reason to tell. A connection that was reset or given up is known by its event */
    Request->PollEvents = AfdSelectedEvents(FCB);
    RtlZeroMemory(Request->EventStatus, sizeof(Request->EventStatus));
    if (Request->PollEvents & AFD_EVENT_CONNECT_FAIL)
        Request->EventStatus[FD_CONNECT_BIT] = FCB->PollStatus[FD_CONNECT_BIT];
    FCB->EventSelectDisabled |= Request->PollEvents;
    return UnlockAndMaybeComplete(FCB, STATUS_SUCCESS, Irp, 0);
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
