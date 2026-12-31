/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Take over the data of the sends that still wait when a socket is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "receive.h"

/* What a closed socket may still owe its peer */
#define AFD_MAX_OWED_DATA (8UL * 1024 * 1024)

static PAFD_SEND_INFO
AfdSendRequest(PIRP Irp)
{
    return GetLockedData(Irp, IoGetCurrentIrpStackLocation(Irp));
}

/* The part of a send that is not in the window yet */
static ULONG64
AfdSendRest(PIRP Irp)
{
    PAFD_SEND_INFO Request = AfdSendRequest(Irp);
    PAFD_MAPBUF Map = (PAFD_MAPBUF)(Request->BufferArray + Request->BufferCount);
    ULONG64 Length = 0;
    UINT i;

    for (i = 0; i < Request->BufferCount; i++)
        Length += Map[i].Mdl ? Request->BufferArray[i].len : 0;
    return Length > Irp->IoStatus.Information ? Length - Irp->IoStatus.Information : 0;
}

static VOID
AfdAppendSend(PIRP Irp, PCHAR Window, PUINT Used)
{
    PAFD_SEND_INFO Request = AfdSendRequest(Irp);
    PAFD_MAPBUF Map = (PAFD_MAPBUF)(Request->BufferArray + Request->BufferCount);
    ULONG_PTR Skip = Irp->IoStatus.Information, Part;
    UINT i;

    for (i = 0; i < Request->BufferCount; i++)
    {
        if (!Map[i].Mdl)
            continue;
        Part = min(Skip, Request->BufferArray[i].len);
        RtlCopyMemory(Window + *Used, (PUCHAR)Map[i].BufferAddress + Part, Request->BufferArray[i].len - Part);
        *Used += (UINT)(Request->BufferArray[i].len - Part);
        Skip -= Part;
    }
}

static PCHAR
AfdGatherSends(PAFD_FCB FCB, PLIST_ENTRY Sends, PUINT Used, PUINT UrgentEnd)
{
    ULONG64 Length = FCB->Send.BytesUsed;
    BOOLEAN Mapped = TRUE;
    PAFD_SEND_INFO Request;
    PLIST_ENTRY Entry;
    PCHAR Window;
    PIRP Irp;

    for (Entry = Sends->Flink; Entry != Sends; Entry = Entry->Flink)
    {
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        Request = AfdSendRequest(Irp);
        Length += AfdSendRest(Irp);
        Mapped = Mapped && AfdMapBuffers((PAFD_MAPBUF)(Request->BufferArray + Request->BufferCount), Request->BufferCount);
    }

    /* FIXME: more than this is not sent any more, and the connection is aborted */
    if (!Mapped || !Length || Length > AFD_MAX_OWED_DATA)
        return NULL;
    Window = AfdNewWindow((ULONG)Length);
    if (!Window)
        return NULL;

    *Used = FCB->Send.BytesUsed;
    *UrgentEnd = FCB->SendUrgentEnd;
    RtlCopyMemory(Window, FCB->Send.Window, *Used);
    for (Entry = Sends->Flink; Entry != Sends; Entry = Entry->Flink)
    {
        Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
        AfdAppendSend(Irp, Window, Used);
        if (AfdSendRequest(Irp)->TdiFlags & TDI_SEND_EXPEDITED)
            *UrgentEnd = *Used;
    }
    ASSERT(*Used == Length);
    return Window;
}

/* The sends that wait end with the last handle, but the peer still gets their data. FALSE if that is not possible */
BOOLEAN
AfdKeepWaitingSends(PAFD_FCB FCB)
{
    PCHAR Window = NULL;
    UINT Used = 0, UrgentEnd = 0;
    LIST_ENTRY Sends;
    PIRP Irp;

    InitializeListHead(&Sends);
    while ((Irp = AfdTakeWaiting(FCB, FUNCTION_SEND)) != NULL)
        InsertTailList(&Sends, &Irp->Tail.Overlay.ListEntry);
    if (IsListEmpty(&Sends))
        return TRUE;

    /* The transport still reads from the window that it was given */
    if (FCB->SendIrp.InFlightRequest)
        Window = AfdGatherSends(FCB, &Sends, &Used, &UrgentEnd);
    if (Window)
    {
        if (FCB->PendingSendWindow)
            AfdFreeWindow(FCB->PendingSendWindow);
        FCB->PendingSendWindow = FCB->Send.Window;
        FCB->PendingSendWindowSize = 0;
        FCB->Send.Window = Window;
        FCB->Send.BytesUsed = Used;
        FCB->SendUrgentEnd = UrgentEnd;
    }
    while (!IsListEmpty(&Sends))
        AfdEndRequest(FCB, CONTAINING_RECORD(RemoveHeadList(&Sends), IRP, Tail.Overlay.ListEntry),
                      Window ? STATUS_CANCELLED : STATUS_LOCAL_DISCONNECT);
    return Window != NULL;
}
