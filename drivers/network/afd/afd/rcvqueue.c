/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receives that wait for data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "receive.h"

BOOLEAN
AfdMayWait(PAFD_FCB FCB, const AFD_INCOMING *Receive)
{
    return (Receive->AfdFlags & AFD_OVERLAPPED) || !((Receive->AfdFlags & AFD_IMMEDIATE) || FCB->NonBlocking);
}

/* The bytes that a receive for a whole amount has already got stay received */
static VOID
AfdFailReceive(PIRP Irp, NTSTATUS Status)
{
    ULONG_PTR Information = Irp->IoStatus.Information;

    AfdFinishReceive(Irp, Information ? STATUS_SUCCESS : Status, Information);
}

/* The part is lost for a caller that waits for the receive, only an overlapped one reports it */
static VOID
AfdEndCancelled(PIRP Irp)
{
    const BOOLEAN Overlapped = (AfdReceiveOf(Irp)->AfdFlags & AFD_OVERLAPPED) != 0;
    ULONG_PTR Information = Irp->IoStatus.Information;

    AfdFinishReceive(Irp, Information ? STATUS_SUCCESS : STATUS_CANCELLED, Overlapped ? Information : 0);
}

static BOOLEAN
AfdIsWaiting(PAFD_FCB FCB, PIRP Irp, UINT Function)
{
    PLIST_ENTRY List = &FCB->PendingIrpList[Function], Entry;

    for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry) == Irp)
            return TRUE;
    }
    return FALSE;
}

static DRIVER_CANCEL AfdCancelReceive;
static VOID NTAPI
AfdCancelReceive(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    ObReferenceObject(FileObject);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    if (SocketAcquireStateLock(FCB))
    {
        /* The cleanup of the socket may have completed the request meanwhile, only one that still waits exists */
        if (AfdIsWaiting(FCB, Irp, FUNCTION_RECV) || AfdIsWaiting(FCB, Irp, FUNCTION_RECV_OOB))
        {
            RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
            AfdEndCancelled(Irp);
        }
        SocketStateUnlock(FCB);
    }
    ObDereferenceObject(FileObject);
}

static VOID
AfdAllowCancel(PIRP Irp)
{
    (void)IoSetCancelRoutine(Irp, AfdCancelReceive);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        AfdEndCancelled(Irp);
    }
}

/* The request may be complete on return, its caller gets STATUS_PENDING in any case */
VOID
AfdQueueReceive(PAFD_FCB FCB, PIRP Irp, UINT Function)
{
    IoMarkIrpPending(Irp);
    InsertTailList(&FCB->PendingIrpList[Function], &Irp->Tail.Overlay.ListEntry);
    AfdAllowCancel(Irp);
}

/* The oldest one that can still be completed. One that is being cancelled stays for its cancel routine */
PIRP
AfdTakeWaiting(PAFD_FCB FCB, UINT Function)
{
    PLIST_ENTRY List = &FCB->PendingIrpList[Function], Entry;
    PIRP Irp;

    for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
    {
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        if (IoSetCancelRoutine(Irp, NULL))
        {
            RemoveEntryList(Entry);
            InitializeListHead(Entry);
            return Irp;
        }
    }
    return NULL;
}

VOID
AfdReturnWaiting(PAFD_FCB FCB, PIRP Irp, UINT Function)
{
    InsertHeadList(&FCB->PendingIrpList[Function], &Irp->Tail.Overlay.ListEntry);
    AfdAllowCancel(Irp);
}

VOID
AfdFailWaiting(PAFD_FCB FCB, UINT Function, NTSTATUS Status)
{
    PIRP Irp;

    while ((Irp = AfdTakeWaiting(FCB, Function)) != NULL)
        AfdFailReceive(Irp, Status);
}
