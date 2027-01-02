/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Take over the data of the sends that still wait when a socket is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "endpoint.h"
#include "receive.h"
#include "send.h"

/* What a closed socket may still owe its peer */
#define AFD_MAX_OWED_DATA (8UL * 1024 * 1024)

/* The window that the transport still reads from, and behind it what the sends that wait have not put into it yet */
static PCHAR
AfdGatherSends(PAFD_FCB FCB, PLIST_ENTRY Sends, PUINT Used, PUINT UrgentEnd)
{
    const ULONG Rest = FCB->SendRestLength - FCB->SendRestTaken;
    ULONG64 Length = (ULONG64)FCB->Send.BytesUsed + Rest;
    PLIST_ENTRY Entry;
    PAFD_OUTGOING Send;
    PCHAR Window;

    for (Entry = Sends->Flink; Entry != Sends; Entry = Entry->Flink)
    {
        Send = AfdSendOf(CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry));
        Length += Send->Length - Send->Taken;
    }

    /* FIXME: more than this is not sent any more, and the connection is aborted */
    if (!Length || Length > AFD_MAX_OWED_DATA)
        return NULL;
    Window = AfdNewWindow((ULONG)Length);
    if (!Window)
        return NULL;

    *Used = FCB->Send.BytesUsed;
    *UrgentEnd = FCB->SendUrgentEnd;
    RtlCopyMemory(Window, FCB->Send.Window, *Used);
    if (Rest)
    {
        RtlCopyMemory(Window + *Used, FCB->SendRest + FCB->SendRestTaken, Rest);
        *Used += Rest;
    }
    for (Entry = Sends->Flink; Entry != Sends; Entry = Entry->Flink)
    {
        Send = AfdSendOf(CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry));
        AfdCopySend(Send, Send->Taken, Window + *Used, Send->Length - Send->Taken);
        *Used += Send->Length - Send->Taken;
        if (Send->TdiFlags & TDI_SEND_EXPEDITED)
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
    while ((Irp = AfdTakeWaiting(FCB, AfdSends)) != NULL)
        InsertTailList(&Sends, &Irp->Tail.Overlay.ListEntry);
    if (IsListEmpty(&Sends))
        return TRUE;

    /* The transport still reads from the window that it was given */
    if (FCB->SendRequest.Irp)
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
        AfdFreeSendRest(FCB);
    }
    while (!IsListEmpty(&Sends))
        AfdEndRequest(CONTAINING_RECORD(RemoveHeadList(&Sends), IRP, Tail.Overlay.ListEntry),
                      Window ? STATUS_CANCELLED : STATUS_LOCAL_DISCONNECT);
    return Window != NULL;
}
