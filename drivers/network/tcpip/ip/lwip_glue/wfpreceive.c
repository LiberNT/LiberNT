/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Received TCP data that a stream filter keeps and gives back later
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "../stream/stream.h"
#include "wfpreceive.h"

/* Queues all of the data for the program or none of it: a part would leave a hole in the stream */
NTSTATUS
StreamQueueBytesLocked(PCONNECTION_ENDPOINT Connection, const UCHAR *Data, ULONG Length, BOOLEAN Injected)
{
    LIST_ENTRY Entries;
    PQUEUE_ENTRY qp;
    struct pbuf *p;
    ULONG Offset;
    u16_t Chunk;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Data != NULL || Length == 0);

    ASSERT_TCPIP_OBJECT_LOCKED(Connection);

    InitializeListHead(&Entries);
    for (Offset = 0; Offset < Length; Offset += Chunk)
    {
        Chunk = (u16_t)min(Length - Offset, 0xFFFF);
        p = pbuf_alloc(PBUF_RAW, Chunk, PBUF_RAM);
        qp = (p != NULL) ? ExAllocateFromNPagedLookasideList(&QueueEntryLookasideList) : NULL;
        if (qp == NULL)
        {
            if (p != NULL)
                pbuf_free(p);
            while (!IsListEmpty(&Entries))
            {
                qp = CONTAINING_RECORD(RemoveHeadList(&Entries), QUEUE_ENTRY, ListEntry);
                pbuf_free(qp->p);
                ExFreeToNPagedLookasideList(&QueueEntryLookasideList, qp);
            }
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        pbuf_take(p, Data + Offset, Chunk);
        qp->p = p;
        qp->Offset = 0;
        qp->Urgent = FALSE;
        qp->UrgentOffset = 0;
        qp->Injected = Injected;
        InsertTailList(&Entries, &qp->ListEntry);
    }

    while (!IsListEmpty(&Entries))
        InsertTailList(&Connection->PacketQueue, RemoveHeadList(&Entries));
    return STATUS_SUCCESS;
}

NTSTATUS
LibTCPWfpQueueReceive(PCONNECTION_ENDPOINT Connection, const UCHAR *Data, ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(LibTCPCoreHeld());
    LockObject(Connection);
    if (!Connection->WfpLingering)
        Status = StreamQueueBytesLocked(Connection, Data, Length, TRUE);
    UnlockObject(Connection);
    return Status;
}

/* lwIP frees a PCB on its own once both FINs are out, so a connection whose end the filter keeps goes on without it */
BOOLEAN
LibTCPWfpDetachEnded(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(pcb != NULL);
    ASSERT(Connection->SocketContext == pcb);
    ASSERT(!Connection->WfpReceiveFinHeld || !Connection->ReceiveShutdown);

    if (!Connection->WfpReceiveFinHeld || !Connection->SendShutdown || Connection->WfpSendFinHeld)
        return FALSE;

    Connection->SocketContext = NULL;
    tcp_arg(pcb, NULL);
    LibTCPWfpFlushInjections(Connection, STATUS_CONNECTION_ABORTED);
    return TRUE;
}

VOID
LibTCPWfpHoldReceiveFin(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(!Connection->WfpReceiveFinHeld);

    /* Nobody reads anymore, so there is nothing to end later */
    if (Connection->ReceiveShutdown)
        return;

    /* TODO: the flow goes away with the socket, a filter cannot give data back to a connection the program has closed */
    Connection->WfpReceiveFinHeld = TRUE;
    LibTCPWfpDetachEnded(Connection, pcb);
}

/* The connection is over: nothing a filter keeps for it reaches the program anymore */
VOID
LibTCPWfpEndConnection(PCONNECTION_ENDPOINT Connection, err_t Error)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == NULL);

    Connection->WfpReceiveFinHeld = FALSE;
    Connection->WfpSendFinHeld = FALSE;
    Connection->WfpSendFinQueued = FALSE;
    LibTCPWfpFlushInjections(Connection, STATUS_CONNECTION_ABORTED);
    if (Connection->WfpLingering)
    {
        /* The endpoint ended when the program closed its socket */
        Connection->WfpLingering = FALSE;
        DereferenceObject(Connection);
        return;
    }
    TCPFinEventHandler(Connection, Error);
}
