/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receives that wait for data, and the buffers of receives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "receive.h"

BOOLEAN
AfdMayWait(PAFD_FCB FCB, PAFD_RECV_INFO Request)
{
    return (Request->AfdFlags & AFD_OVERLAPPED) || !((Request->AfdFlags & AFD_IMMEDIATE) || FCB->NonBlocking);
}

VOID
AfdFinishReceive(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PAFD_RECV_INFO Request = GetLockedData(Irp, IrpSp);

    UnlockBuffers(Request->BufferArray, Request->BufferCount, CheckUnlockExtraBuffers(FCB, IrpSp));
    if (Irp->MdlAddress)
        UnlockRequest(Irp, IrpSp);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

/* The bytes that a receive for a whole amount has already got stay received */
VOID
AfdFailReceive(PAFD_FCB FCB, PIRP Irp, NTSTATUS Status)
{
    ULONG_PTR Information = Irp->IoStatus.Information;

    AfdFinishReceive(FCB, Irp, Information ? STATUS_SUCCESS : Status, Information);
}

/* The part is lost for a caller that waits for the receive, only an overlapped one reports it */
static VOID
AfdEndCancelled(PAFD_FCB FCB, PIRP Irp)
{
    PAFD_RECV_INFO Request = GetLockedData(Irp, IoGetCurrentIrpStackLocation(Irp));
    ULONG_PTR Information = Irp->IoStatus.Information;

    AfdFinishReceive(FCB, Irp, Information ? STATUS_SUCCESS : STATUS_CANCELLED,
                     (Request->AfdFlags & AFD_OVERLAPPED) ? Information : 0);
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
            AfdEndCancelled(FCB, Irp);
        }
        SocketStateUnlock(FCB);
    }
    ObDereferenceObject(FileObject);
}

static VOID
AfdAllowCancel(PAFD_FCB FCB, PIRP Irp)
{
    (void)IoSetCancelRoutine(Irp, AfdCancelReceive);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
    {
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
        AfdEndCancelled(FCB, Irp);
    }
}

/* The request may be complete on return, its caller gets STATUS_PENDING in any case */
VOID
AfdQueueReceive(PAFD_FCB FCB, PIRP Irp, UINT Function)
{
    IoMarkIrpPending(Irp);
    InsertTailList(&FCB->PendingIrpList[Function], &Irp->Tail.Overlay.ListEntry);
    AfdAllowCancel(FCB, Irp);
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
    AfdAllowCancel(FCB, Irp);
}

VOID
AfdFailWaiting(PAFD_FCB FCB, UINT Function, NTSTATUS Status)
{
    PIRP Irp;

    while ((Irp = AfdTakeWaiting(FCB, Function)) != NULL)
        AfdFailReceive(FCB, Irp, Status);
}

/* Done before the first byte is copied, so that a receive that fails has taken nothing */
BOOLEAN
AfdMapBuffers(PAFD_MAPBUF Map, UINT Count)
{
    UINT i;

    for (i = 0; i < Count; i++)
    {
        if (!Map[i].Mdl)
            continue;
        Map[i].BufferAddress = MmGetSystemAddressForMdlSafe(Map[i].Mdl, NormalPagePriority | MdlMappingNoExecute);
        if (!Map[i].BufferAddress)
            return FALSE;
    }
    return TRUE;
}

/* Copies behind the bytes that the buffers already have, and returns how many found room */
UINT
AfdCopyToBuffers(PAFD_WSABUF Buffers, PAFD_MAPBUF Map, UINT Count, ULONG_PTR Skip, const VOID *Data, UINT Length)
{
    UINT i, Part, Copied = 0;

    for (i = 0; i < Count && Copied < Length; i++)
    {
        if (!Map[i].Mdl)
            continue;
        if (Skip >= Buffers[i].len)
        {
            Skip -= Buffers[i].len;
            continue;
        }
        Part = min(Buffers[i].len - (UINT)Skip, Length - Copied);
        RtlCopyMemory((PUCHAR)Map[i].BufferAddress + Skip, (const UCHAR *)Data + Copied, Part);
        Copied += Part;
        Skip = 0;
    }
    return Copied;
}
