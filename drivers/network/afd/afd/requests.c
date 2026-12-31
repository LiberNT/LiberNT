/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End the requests that wait in the lists of a socket
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "receive.h"
#include "send.h"

static BOOLEAN
AfdIsControl(PIO_STACK_LOCATION IrpSp, ULONG Code)
{
    return IrpSp->MajorFunction == IRP_MJ_DEVICE_CONTROL && IrpSp->Parameters.DeviceIoControl.IoControlCode == Code;
}

static BOOLEAN
AfdIsSend(PIO_STACK_LOCATION IrpSp)
{
    return IrpSp->MajorFunction == IRP_MJ_WRITE || AfdIsControl(IrpSp, IOCTL_AFD_SEND);
}

/* Only a receive with a place for the address has buffers behind those of the data */
BOOLEAN
CheckUnlockExtraBuffers(PAFD_FCB FCB, PIO_STACK_LOCATION IrpSp)
{
    return (FCB->Flags & AFD_ENDPOINT_CONNECTIONLESS) && AfdIsControl(IrpSp, IOCTL_AFD_RECV_DATAGRAM);
}

/* For a request that was taken out of its list. Receives and accepts that wait for data have ends of their own */
VOID
AfdEndRequest(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);

    if (AfdIsSend(IrpSp))
    {
        AfdFinishSend(Irp, Status, 0);
        return;
    }
    if (AfdIsControl(IrpSp, IOCTL_AFD_SUPER_ACCEPT))
        AfdSuperAcceptRelease(Irp);
    if (Irp->MdlAddress)
        UnlockRequest(Irp, IrpSp);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

VOID
AfdEndWaiting(PAFD_FCB FCB, UINT Function, NTSTATUS Status)
{
    PIRP Irp;

    while ((Irp = AfdTakeWaiting(FCB, Function)) != NULL)
        AfdEndRequest(FCB, Irp, Status);
}

/* Each kind of request has its own cancel routine, which takes it out of the list. One that has begun to run elsewhere waits
   for the lock of the socket */
VOID
AfdCancelWaiting(PAFD_FCB FCB, UINT Function)
{
    PLIST_ENTRY List = &FCB->PendingIrpList[Function], Entry = List->Flink;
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

static BOOLEAN
AfdRemoveWaiting(PAFD_FCB FCB, PIRP Irp)
{
    PLIST_ENTRY List, Entry;
    UINT Function;

    for (Function = 0; Function < MAX_FUNCTIONS; Function++)
    {
        List = &FCB->PendingIrpList[Function];
        for (Entry = List->Flink; Entry != List; Entry = Entry->Flink)
        {
            if (CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry) == Irp)
            {
                RemoveEntryList(Entry);
                return TRUE;
            }
        }
    }
    return FALSE;
}

/* A request that is in no list any more was completed meanwhile and must not be touched */
VOID NTAPI
AfdCancelHandler(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    PAFD_FCB FCB = FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    ObReferenceObject(FileObject);
    IoReleaseCancelSpinLock(Irp->CancelIrql);

    if (SocketAcquireStateLock(FCB))
    {
        if (AfdRemoveWaiting(FCB, Irp))
        {
            if (AfdIsSend(IoGetCurrentIrpStackLocation(Irp)))
                AfdCancelSend(FCB, Irp);
            else
                AfdEndRequest(FCB, Irp, STATUS_CANCELLED);
        }
        SocketStateUnlock(FCB);
    }
    ObDereferenceObject(FileObject);
}
