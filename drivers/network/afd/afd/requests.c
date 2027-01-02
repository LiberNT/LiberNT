/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End the requests that wait in the lists of a socket
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "accept.h"
#include "endpoint.h"
#include "receive.h"
#include "send.h"

NTSTATUS
AfdComplete(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    return Status;
}

NTSTATUS
AfdUnlockAndComplete(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    AfdUnlock(FCB);
    return AfdComplete(Irp, Status, Information);
}

static BOOLEAN
AfdIsControl(PIO_STACK_LOCATION IrpSp, ULONG Code)
{
    return IrpSp->MajorFunction == IRP_MJ_DEVICE_CONTROL && IrpSp->Parameters.DeviceIoControl.IoControlCode == Code;
}

/* A connect with data has them captured like a send, and becomes one when the transport has connected */
static BOOLEAN
AfdIsSend(PIO_STACK_LOCATION IrpSp)
{
    return IrpSp->MajorFunction == IRP_MJ_WRITE || AfdIsControl(IrpSp, IOCTL_AFD_SEND) || AfdIsControl(IrpSp, IOCTL_AFD_SUPER_CONNECT);
}

/* For a request that was taken out of its list. Receives and accepts that wait for data have ends of their own */
VOID
AfdEndRequest(PIRP Irp, NTSTATUS Status)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);

    if (AfdIsSend(IrpSp))
    {
        AfdFinishSend(Irp, Status, 0);
        return;
    }
    if (AfdIsControl(IrpSp, IOCTL_AFD_SUPER_ACCEPT))
        AfdSuperAcceptRelease(Irp);
    (void)AfdComplete(Irp, Status, 0);
}

VOID
AfdEndWaiting(PAFD_FCB FCB, AFD_LIST Kind, NTSTATUS Status)
{
    PIRP Irp;

    while ((Irp = AfdTakeWaiting(FCB, Kind)) != NULL)
        AfdEndRequest(Irp, Status);
}

/* Each kind of request has its own cancel routine, which takes it out of the list. One that has begun to run elsewhere waits
   for the lock of the socket */
VOID
AfdCancelWaiting(PAFD_FCB FCB, AFD_LIST Kind)
{
    PLIST_ENTRY List = &FCB->PendingIrpList[Kind], Entry = List->Flink;
    PIRP Irp;

    while (Entry != List)
    {
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        if (Irp->Cancel)
        {
            Entry = Entry->Flink;
            continue;
        }
        IoCancelIrp(Irp);
        Entry = List->Flink;
    }
}

/* A request that is in no list any more was completed meanwhile and must not be touched, AfdListCount stands for that */
static AFD_LIST
AfdWaitsFor(PAFD_FCB FCB, PIRP Irp)
{
    PLIST_ENTRY List, Entry;
    AFD_LIST Kind;

    for (Kind = 0; Kind < AfdListCount; Kind++)
    {
        List = &FCB->PendingIrpList[Kind];
        for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
        {
            if (CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry) == Irp)
                return Kind;
        }
    }
    return AfdListCount;
}

static VOID
AfdCancelRequest(PAFD_FCB FCB, PIRP Irp, AFD_LIST Kind)
{
    /* It ends with the answer of the transport */
    if (Kind == AfdConnects && AfdStopConnecting(FCB))
        return;

    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    if (Kind == AfdSends)
        AfdCancelSend(FCB, Irp);
    else
        AfdEndRequest(Irp, STATUS_CANCELLED);
}

static DRIVER_CANCEL AfdCancelWaitingRequest;
static VOID NTAPI
AfdCancelWaitingRequest(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;
    AFD_LIST Kind;

    UNREFERENCED_PARAMETER(DeviceObject);

    ObReferenceObject(FileObject);
    IoReleaseCancelSpinLock(Irp->CancelIrql);

    AfdLock(FCB);
    Kind = AfdWaitsFor(FCB, Irp);
    if (Kind != AfdListCount)
        AfdCancelRequest(FCB, Irp, Kind);
    AfdUnlock(FCB);
    ObDereferenceObject(FileObject);
}

/* The request has ended already unless this returns STATUS_PENDING */
NTSTATUS
AfdWaitInList(PAFD_FCB FCB, PIRP Irp, AFD_LIST Kind)
{
    InsertTailList(&FCB->PendingIrpList[Kind], &Irp->Tail.Overlay.ListEntry);
    (void)IoSetCancelRoutine(Irp, AfdCancelWaitingRequest);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        AfdCancelRequest(FCB, Irp, Kind);
        return STATUS_CANCELLED;
    }
    IoMarkIrpPending(Irp);
    return STATUS_PENDING;
}
