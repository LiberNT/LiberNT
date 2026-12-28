/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream filtering, send and receive callbacks, and orderly shutdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"
#include <lwip/sys.h>
#include "../lwip_glue/wfpreceive.h"
#include "../lwip_glue/wfpsend.h"

VOID
StreamDetach(PTCP_PCB Pcb)
{
    ASSERT(LibTCPCoreHeld());
    tcp_arg(Pcb, NULL);
    if (Pcb->state == LISTEN)
        tcp_accept(Pcb, NULL);
    else
    {
        tcp_recv(Pcb, NULL);
        tcp_sent(Pcb, NULL);
        tcp_err(Pcb, NULL);
        tcp_poll(Pcb, NULL, 0);
    }
}

VOID
StreamError(PVOID Context, err_t Error)
{
    PCONNECTION_ENDPOINT Connection = Context;

    ASSERT(LibTCPCoreHeld());
    if (Connection)
    {
        Connection->SocketContext = NULL;
        LibTCPWfpEndConnection(Connection, Error);
    }
}

static VOID
AbortStream(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb, NTSTATUS Status, err_t Error)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == Pcb);
    ASSERT(Pcb || Connection->WfpReceiveFinHeld);

    Connection->SocketContext = NULL;
    Connection->SendShutdown = TRUE;
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = Status;
    if (Pcb)
    {
        StreamDetach(Pcb);
        tcp_abort(Pcb);
    }
    LibTCPWfpEndConnection(Connection, Error);
}

VOID
StreamAbort(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb, NTSTATUS Status)
{
    AbortStream(Connection, Pcb, Status, ERR_ABRT);
}

static NTSTATUS
LibTCPWfpReceive(PCONNECTION_ENDPOINT Connection, struct pbuf *p)
{
    ULONG Flags = (p->flags & PBUF_FLAG_PUSH) ? WFP_SHIM_STREAM_PUSH : 0;
    WFP_SHIM_STREAM_ACTION Action;
    PVOID Buffer;

    if (!WfpShimStreamActive())
        return STATUS_SUCCESS;
    if (!p->next)
        Action = WfpShimClassifyStream(Connection->WfpEndpointId, Flags, p->payload, p->len);
    else
    {
        Buffer = ExAllocatePoolWithTag(NonPagedPool, p->tot_len, PACKET_BUFFER_TAG);
        if (!Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;
        pbuf_copy_partial(p, Buffer, p->tot_len, 0);
        Action = WfpShimClassifyStream(Connection->WfpEndpointId, Flags, Buffer, p->tot_len);
        ExFreePoolWithTag(Buffer, PACKET_BUFFER_TAG);
    }
    if (Action == WfpShimStreamDrop)
        return STATUS_CONNECTION_ABORTED;
    return Action == WfpShimStreamBlock ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
}

static
void
LibTCPWfpInjectReceive(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, PTCP_WFP_INJECTION Injection)
{
    NTSTATUS Status;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == pcb);
    ASSERT(pcb || Connection->WfpReceiveFinHeld);
    ASSERT(!(Injection->Flags & WFP_SHIM_STREAM_SEND));

    Status = LibTCPWfpQueueReceive(Connection, Injection->Data, Injection->Length);
    if (!NT_SUCCESS(Status))
    {
        LibTCPWfpCompleteInjection(Injection, Status);
        return;
    }

    if (Injection->Flags & WFP_SHIM_STREAM_ABORT)
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
        /* FIXME: an injected receive abort also resets the peer */
        StreamAbort(Connection, pcb, STATUS_CONNECTION_RESET);
        return;
    }

    if ((Injection->Flags & WFP_SHIM_STREAM_DISCONNECT) && !Connection->ReceiveShutdown)
        StreamPeerFin(Connection, pcb);
    else
        TCPRecvEventHandler(Connection);

    LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
}

void
LibTCPWfpInjectCallback(void *arg)
{
    PTCP_WFP_INJECTION Injection = arg;
    PCONNECTION_ENDPOINT Connection;
    PTCP_PCB pcb;

    ASSERT(LibTCPCoreHeld());

    Connection = TCPReferenceWfpConnection(Injection->EndpointId);
    if (Connection == NULL)
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_CONNECTION_ABORTED);
        return;
    }

    pcb = Connection->SocketContext;
    if (!pcb && ((Injection->Flags & WFP_SHIM_STREAM_SEND) || !Connection->WfpReceiveFinHeld))
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_CONNECTION_ABORTED);
    }
    else if (Injection->Flags & WFP_SHIM_STREAM_SEND)
    {
        InsertTailList(&Connection->WfpInjectQueue, &Injection->Link);
        StreamPoll(Connection, pcb);
    }
    else
    {
        LibTCPWfpInjectReceive(Connection, pcb, Injection);
    }

    DereferenceObject(Connection);
}

err_t
StreamSent(PVOID Context, PTCP_PCB Pcb, u16_t Acknowledged)
{
    UNREFERENCED_PARAMETER(Acknowledged);
    LibTCPConfirmPath(Pcb);
    return StreamPoll(Context, Pcb);
}

err_t
StreamReceive(PVOID Context, PTCP_PCB Pcb, struct pbuf *Buffer, err_t Error)
{
    PCONNECTION_ENDPOINT Connection = Context;
    PQUEUE_ENTRY Record;
    NTSTATUS Status;

    ASSERT(LibTCPCoreHeld());
    if (!Connection)
    {
        if (Buffer)
            pbuf_free(Buffer);
        return ERR_OK;
    }
    if (Error != ERR_OK)
        return Error;
    if (!Buffer)
    {
        WFP_SHIM_STREAM_ACTION Action;

        Action = WfpShimClassifyStream(Connection->WfpEndpointId, WFP_SHIM_STREAM_DISCONNECT, NULL, 0);
        if (Action == WfpShimStreamDrop)
        {
            AbortStream(Connection, Pcb, STATUS_CONNECTION_RESET, ERR_RST);
            return ERR_ABRT;
        }
        if (Action == WfpShimStreamBlock)
            LibTCPWfpHoldReceiveFin(Connection, Pcb);
        else
            StreamPeerFin(Connection, Pcb);
        return ERR_OK;
    }
    LibTCPConfirmPath(Pcb);
    Record = ExAllocateFromNPagedLookasideList(&QueueEntryLookasideList);
    if (!Record)
        return ERR_MEM;
    Status = Buffer->tot_len ? LibTCPWfpReceive(Connection, Buffer) : STATUS_ACCESS_DENIED;
    if (!NT_SUCCESS(Status))
    {
        ExFreeToNPagedLookasideList(&QueueEntryLookasideList, Record);
        if (Status == STATUS_INSUFFICIENT_RESOURCES)
            return ERR_MEM;
        Pcb->urg_in_data = 0;
        if (Status == STATUS_CONNECTION_ABORTED)
        {
            pbuf_free(Buffer);
            AbortStream(Connection, Pcb, STATUS_CONNECTION_RESET, ERR_RST);
            return ERR_ABRT;
        }
        tcp_recved(Pcb, Buffer->tot_len);
        pbuf_free(Buffer);
        return ERR_OK;
    }
    Record->p = Buffer;
    Record->Offset = 0;
    Record->Injected = FALSE;
    Record->Urgent = Pcb->urg_in_data;
    Record->UrgentOffset = Pcb->urg_offset;
    Pcb->urg_in_data = 0;
    LockObject(Connection);
    InsertTailList(&Connection->PacketQueue, &Record->ListEntry);
    StreamDrainReadsLocked(Connection);
    UnlockObject(Connection);
    return ERR_OK;
}

/* Only join two quiescent TCP endpoints. A pending segment, retransmit,
 * half-close or protocol extension must continue through tcp_output. */
static BOOLEAN
StreamLocalReady(PTCP_PCB Pcb)
{
    if (Pcb->state != ESTABLISHED || Pcb->recv != StreamReceive || !Pcb->callback_arg ||
        Pcb->unsent || Pcb->unacked || Pcb->snd_queuelen || Pcb->refused_data ||
        Pcb->snd_lbb != Pcb->snd_nxt || Pcb->lastack != Pcb->snd_nxt ||
        Pcb->urg_in_data || Pcb->persist_backoff ||
        (Pcb->flags & (TF_RXCLOSED | TF_CLOSEPEND | TF_FIN | TF_RTO | TF_INFR)))
        return FALSE;
#if TCP_QUEUE_OOSEQ
    if (Pcb->ooseq)
        return FALSE;
#endif
#if LWIP_TCP_PCB_NUM_EXT_ARGS
    for (unsigned i = 0; i < LWIP_TCP_PCB_NUM_EXT_ARGS; ++i)
        if (Pcb->ext_args[i].data || Pcb->ext_args[i].callbacks)
            return FALSE;
#endif
    return TRUE;
}

/* tcp_active_pcbs and the callback associations are stable under the TCP
 * core lock. Never retain a peer across disconnect, accept or port reuse. */
static PTCP_PCB
StreamLocalPeer(PTCP_PCB Sender)
{
    PTCP_PCB Peer;

    ASSERT(LibTCPCoreHeld());
    if (tcp_input_pcb || !IP_IS_V4(&Sender->remote_ip) ||
        !ip4_addr_isloopback(ip_2_ip4(&Sender->remote_ip)) ||
        !ip4_addr_isloopback(ip_2_ip4(&Sender->local_ip)) ||
        !StreamLocalReady(Sender) || WfpShimStreamActive())
        return NULL;

    for (Peer = tcp_active_pcbs; Peer; Peer = Peer->next)
        if (Peer != Sender && Peer->local_port == Sender->remote_port &&
            Peer->remote_port == Sender->local_port &&
            ip_addr_eq(&Peer->remote_ip, &Sender->local_ip) &&
            ip_addr_eq(&Peer->local_ip, &Sender->remote_ip))
            break;
    if (!Peer || !StreamLocalReady(Peer) || Peer->callback_arg == Sender->callback_arg ||
        Peer->rcv_nxt != Sender->snd_nxt || Sender->rcv_nxt != Peer->snd_nxt)
        return NULL;
    return Peer;
}

static VOID
StreamAdvertiseLocalWindow(PTCP_PCB Receiver, PTCP_PCB Sender)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(Receiver->rcv_nxt == Sender->snd_nxt);
    ASSERT(Receiver->rcv_wnd <= TCP_WND_MAX(Receiver));
    Receiver->rcv_ann_wnd = Receiver->rcv_wnd;
    Receiver->rcv_ann_right_edge = Receiver->rcv_nxt + Receiver->rcv_wnd;
    Sender->snd_wl1 = Receiver->snd_nxt;
    Sender->snd_wl2 = Receiver->rcv_nxt;
    Sender->snd_wnd = Receiver->rcv_wnd;
    if (Sender->snd_wnd > Sender->snd_wnd_max)
        Sender->snd_wnd_max = Sender->snd_wnd;
}

/* Return credit without queuing an ACK to the same core. Outstanding
 * packets still require the regular tcp_recved and ACK processing. */
BOOLEAN
StreamReturnLocalCredit(PTCP_PCB Receiver, ULONG Credit)
{
    PTCP_PCB Sender = StreamLocalPeer(Receiver);

    if (!Sender || Credit > TCP_WND_MAX(Receiver) - Receiver->rcv_wnd)
        return FALSE;
    Receiver->rcv_wnd += Credit;
    StreamAdvertiseLocalWindow(Receiver, Sender);
    return TRUE;
}

VOID
StreamResumeLocalSend(PTCP_PCB Receiver)
{
    PTCP_PCB Sender = StreamLocalPeer(Receiver);

    if (Sender && Sender->snd_wnd)
        TCPSendEventHandler(Sender->callback_arg, tcp_sndbuf(Sender));
}

static BOOLEAN
StreamDeliverLocal(PTCP_PCB Sender, const UCHAR *Data, ULONG Length, PULONG Count)
{
    PTCP_PCB Peer = StreamLocalPeer(Sender);
    PCONNECTION_ENDPOINT Destination;
    BOOLEAN Handled = FALSE;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Length > 0);
    ASSERT(!*Count);
    if (!Peer)
        return FALSE;

    Destination = Peer->callback_arg;
    /* The sender already has its resource with normal APCs disabled.
     * Avoid waiting for a second endpoint while holding the first. */
    if (!ExAcquireResourceExclusiveLite(&Destination->Resource, FALSE))
        return FALSE;
    if (Destination->SocketContext != Peer || Destination->Closing ||
        Destination->ReceiveShutdown || Destination->WfpReceiveFinHeld ||
        Destination->WfpLingering || WfpShimStreamActive())
        goto Done;
    if (!Peer->rcv_wnd)
    {
        /* Leave the send queued until a non-peeking read returns credit. */
        Handled = !IsListEmpty(&Destination->PacketQueue);
        goto Done;
    }

    Length = min(Length, Peer->rcv_wnd);
    if (!NT_SUCCESS(StreamQueueBytesLocked(Destination, Data, Length, FALSE)))
        goto Done;

    /* Delivery and acknowledgement are one operation. Commit both
     * sequence spaces before a pending read can return TCP credit. */
    Peer->rcv_nxt += Length;
    Peer->rcv_wnd -= Length;
    Sender->snd_nxt = Sender->snd_lbb = Sender->lastack = Peer->rcv_nxt;
    StreamAdvertiseLocalWindow(Peer, Sender);
    Sender->dupacks = 0;
    Sender->tmr = Peer->tmr = tcp_ticks;
    Sender->keep_cnt_sent = Peer->keep_cnt_sent = 0;
#if LWIP_TCP_TIMESTAMPS
    if (Peer->flags & TF_TIMESTAMP)
    {
        Peer->ts_recent = Sender->ts_recent = sys_now();
        Peer->ts_lastacksent = Peer->rcv_nxt;
    }
#endif
    StreamDrainReadsLocked(Destination);
    *Count = Length;
    Handled = TRUE;
Done:
    ExReleaseResourceLite(&Destination->Resource);
    return Handled;
}

NTSTATUS
WriteStream(PCONNECTION_ENDPOINT Connection, PVOID Buffer, ULONG Length, ULONG Flags, PULONG Count)
{
    PTCP_PCB Pcb = Connection->SocketContext;
    ULONG Part;
    err_t Error;
    u8_t Options = TCP_WRITE_FLAG_COPY;
    BOOLEAN Urgent, Restore;
    WFP_SHIM_STREAM_ACTION Action;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    *Count = 0;
    if (!Pcb || Connection->SendShutdown || Connection->Closing ||
        (Pcb->state != ESTABLISHED && Pcb->state != CLOSE_WAIT))
        return Connection->ResetStatus != STATUS_SUCCESS ? Connection->ResetStatus : STATUS_INVALID_CONNECTION;
    if (!Length)
        return STATUS_SUCCESS;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    Part = min(Length, tcp_sndbuf(Pcb));
    if (!Part || !IsListEmpty(&Connection->WfpInjectQueue))
        return STATUS_PENDING;
    /* A TDI send can span several 16-bit lwIP writes. Keep the existing
     * indication and urgent-data boundaries for filtered or expedited sends. */
    if (Part < Length && Part < Pcb->snd_buf && !(Flags & TDI_SEND_EXPEDITED) &&
        IP_IS_V4(&Pcb->remote_ip) && ip4_addr_isloopback(ip_2_ip4(&Pcb->remote_ip)) &&
        !WfpShimStreamActive())
        Part = min(Length, Pcb->snd_buf);
    Action = WfpShimClassifyStream(Connection->WfpEndpointId, WFP_SHIM_STREAM_SEND, Buffer, Part);
    if (Action == WfpShimStreamDrop)
    {
        StreamAbort(Connection, Pcb, STATUS_CONNECTION_ABORTED);
        return STATUS_CONNECTION_ABORTED;
    }
    if (Action == WfpShimStreamBlock)
    {
        *Count = Part;
        return STATUS_SUCCESS;
    }
    if (!Flags && Part > Pcb->mss && !Connection->WfpSendFinHeld &&
        !Connection->WfpSendFinQueued && StreamDeliverLocal(Pcb, Buffer, Part, Count))
        return *Count ? STATUS_SUCCESS : STATUS_PENDING;
    StreamSyncMtu(Pcb);
    Urgent = (Flags & TDI_SEND_EXPEDITED) && Part == Length;
    Restore = Urgent && !tcp_nagle_disabled(Pcb);
    if (Urgent)
    {
        Options |= TCP_WRITE_FLAG_URG;
        tcp_nagle_disable(Pcb);
        tcp_output(Pcb);
    }
    do
    {
        u16_t Chunk = TCPWND16(Part - *Count);

        ASSERT(Chunk != 0);
        Error = tcp_write(Pcb, (UCHAR *)Buffer + *Count, Chunk, Options);
        if (Error != ERR_OK)
            break;
        *Count += Chunk;
        ASSERT(*Count <= Part);
    }
    while (*Count < Part);
    if (*Count)
        tcp_output(Pcb);
    if (Restore)
        tcp_nagle_enable(Pcb);
    /* Earlier writes are committed even if a later allocation failed. */
    if (*Count)
        return STATUS_SUCCESS;
    if (Error == ERR_MEM)
    {
        LibTCPRetrySend(Pcb);
        return STATUS_PENDING;
    }
    return TCPTranslateError(Error);
}

VOID
StreamPeerFin(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == Pcb);
    ASSERT(Pcb || Connection->WfpReceiveFinHeld);
    if (Connection->ReceiveShutdown)
        return;

    Connection->WfpReceiveFinHeld = FALSE;
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = STATUS_SUCCESS;
    TCPRecvEventHandler(Connection);
    if (Connection->SendShutdown && !Connection->WfpSendFinHeld)
    {
        if (Pcb)
            StreamDetach(Pcb);
        StreamError(Connection, ERR_CLSD);
    }
}

static WFP_SHIM_STREAM_ACTION
ClassifyEnd(PCONNECTION_ENDPOINT Connection)
{
    return WfpShimClassifyStream(Connection->WfpEndpointId,
                                 WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT,
                                 NULL,
                                 0);
}

NTSTATUS
HalfClose(PCONNECTION_ENDPOINT Connection)
{
    PTCP_PCB Pcb = Connection->SocketContext;
    WFP_SHIM_STREAM_ACTION Action;
    err_t Error;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    if (Connection->SendShutdown)
        return STATUS_SUCCESS;
    if (!Pcb)
        return STATUS_INVALID_CONNECTION;
    Action = ClassifyEnd(Connection);
    if (Action == WfpShimStreamDrop)
    {
        StreamAbort(Connection, Pcb, STATUS_CONNECTION_ABORTED);
        return STATUS_ACCESS_DENIED;
    }
    if (LibTCPWfpEndSend(Connection, Pcb, Action == WfpShimStreamBlock, FALSE))
        return STATUS_SUCCESS;

    Error = tcp_shutdown(Pcb, FALSE, TRUE);
    if (Error != ERR_OK)
        return TCPTranslateError(Error);
    Connection->SendShutdown = TRUE;
    if (!LibTCPWfpDetachEnded(Connection, Pcb) && Connection->ReceiveShutdown)
    {
        StreamDetach(Pcb);
        StreamError(Connection, ERR_CLSD);
    }
    return STATUS_SUCCESS;
}

VOID
StreamCloseSocket(PCONNECTION_ENDPOINT Connection)
{
    PTCP_PCB Pcb = Connection->SocketContext;
    WFP_SHIM_STREAM_ACTION Action = WfpShimStreamPermit;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    if (!Pcb)
    {
        if (Connection->WfpReceiveFinHeld)
            LibTCPWfpEndConnection(Connection, ERR_CLSD);
        return;
    }

    if (!Connection->SendShutdown && (Pcb->state == ESTABLISHED || Pcb->state == CLOSE_WAIT))
    {
        Action = ClassifyEnd(Connection);
        if (Action == WfpShimStreamDrop)
        {
            StreamAbort(Connection, Pcb, STATUS_FILE_CLOSED);
            return;
        }
    }

    if (LibTCPWfpEndSend(Connection, Pcb, Action == WfpShimStreamBlock, TRUE))
    {
        LibTCPWfpLinger(Connection, Pcb);
        return;
    }
    StreamDetach(Pcb);
    Connection->SocketContext = NULL;
    if (tcp_close(Pcb) != ERR_OK)
        tcp_abort(Pcb);
    LibTCPWfpEndConnection(Connection, ERR_CLSD);
}
