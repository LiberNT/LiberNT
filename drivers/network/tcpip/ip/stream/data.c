/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream transfer, receive windows, callbacks and shutdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"
#include <lwip/stats.h>

static
void
LibTCPConfirmPath(PTCP_PCB pcb)
{
    if (IP_IS_V4(&pcb->remote_ip))
        PathConfirmV4(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)));
    else
        LibIP6ConfirmPath(ip_2_ip6(&pcb->remote_ip));
}

void
LibTCPWfpEstablish(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, BOOLEAN Outbound)
{
    WFP_SHIM_FLOW Flow;

    if (!WfpShimStreamActive())
        return;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.EndpointId = Connection->WfpEndpointId;
    Flow.Outbound = Outbound;
    Flow.Protocol = IPPROTO_TCP;
    Flow.LocalAddress = lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(&pcb->local_ip)));
    Flow.RemoteAddress = lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)));
    Flow.LocalPort = pcb->local_port;
    Flow.RemotePort = pcb->remote_port;
    Flow.Loopback = (Flow.RemoteAddress >> 24) == IP_LOOPBACKNET || Flow.RemoteAddress == Flow.LocalAddress;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    if (Connection->AddressFile)
        Flow.ProcessId = Connection->AddressFile->ProcessId;

    WfpShimEstablishFlow(&Flow);
}

err_t
LibTCPWfpInPacket(PTCP_PCB pcb, struct tcp_hdr *hdr)
{
    PCONNECTION_ENDPOINT Connection = pcb->callback_arg;
    struct netif *netif = ip_current_input_netif();
    PIP_INTERFACE Interface;
    WFP_SHIM_FLOW Flow;

    if (pcb->state != LISTEN || (TCPH_FLAGS(hdr) & (TCP_SYN | TCP_ACK)) != TCP_SYN ||
        ip_current_is_v6() || !Connection)
        return ERR_OK;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.EndpointId = Connection->WfpEndpointId;
    Flow.Protocol = IPPROTO_TCP;
    Flow.LocalAddress = lwip_ntohl(ip4_addr_get_u32(ip4_current_dest_addr()));
    Flow.RemoteAddress = lwip_ntohl(ip4_addr_get_u32(ip4_current_src_addr()));
    Flow.LocalPort = hdr->dest;
    Flow.RemotePort = hdr->src;
    Flow.Loopback = (Flow.RemoteAddress >> 24) == IP_LOOPBACKNET || Flow.RemoteAddress == Flow.LocalAddress;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    if (netif && (Interface = netif->state))
        Flow.InterfaceIndex = Interface->Index;
    if (Connection->AddressFile)
        Flow.ProcessId = Connection->AddressFile->ProcessId;

    return WfpShimAuthorizeConnection(&Flow) ? ERR_OK : ERR_ABRT;
}

static
BOOLEAN
LibTCPWfpReceive(PCONNECTION_ENDPOINT Connection, struct pbuf *p)
{
    ULONG Flags = (p->flags & PBUF_FLAG_PUSH) ? WFP_SHIM_STREAM_PUSH : 0;
    BOOLEAN Permit;
    PVOID Buffer;

    if (!WfpShimStreamActive())
        return TRUE;

    if (p->next == NULL)
        return WfpShimClassifyStream(Connection->WfpEndpointId, Flags, p->payload, p->len);

    Buffer = ExAllocatePoolWithTag(NonPagedPool, p->tot_len, PACKET_BUFFER_TAG);
    if (!Buffer)
        return TRUE;

    pbuf_copy_partial(p, Buffer, p->tot_len, 0);
    Permit = WfpShimClassifyStream(Connection->WfpEndpointId, Flags, Buffer, p->tot_len);
    ExFreePoolWithTag(Buffer, PACKET_BUFFER_TAG);
    return Permit;
}

static
void
LibTCPWfpInjectReceive(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, PTCP_WFP_INJECTION Injection)
{
    PQUEUE_ENTRY qp;
    struct pbuf *p;
    ULONG Offset;
    u16_t Chunk;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == pcb);
    ASSERT(!(Injection->Flags & WFP_SHIM_STREAM_SEND));

    for (Offset = 0; Offset < Injection->Length; Offset += Chunk)
    {
        Chunk = (u16_t)min(Injection->Length - Offset, 0xFFFF);
        p = pbuf_alloc(PBUF_RAW, Chunk, PBUF_RAM);
        qp = (p != NULL) ? ExAllocateFromNPagedLookasideList(&QueueEntryLookasideList) : NULL;
        if (qp == NULL)
        {
            if (p != NULL)
                pbuf_free(p);
            TCPRecvEventHandler(Connection);
            LibTCPWfpCompleteInjection(Injection, STATUS_INSUFFICIENT_RESOURCES);
            return;
        }

        pbuf_take(p, Injection->Data + Offset, Chunk);
        qp->p = p;
        qp->Offset = 0;
        qp->Urgent = FALSE;
        qp->UrgentOffset = 0;
        qp->Injected = TRUE;

        LockObject(Connection);
        InsertTailList(&Connection->PacketQueue, &qp->ListEntry);
        UnlockObject(Connection);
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
    if (pcb == NULL)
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

void
LibTCPGetStatistics(
    BOOLEAN Ip6,
    PLIBTCP_STATISTICS Statistics)
{
    struct tcp_pcb_listen *Listener;
    struct tcp_pcb *pcb;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    RtlZeroMemory(Statistics, sizeof(*Statistics));

    LOCK_TCPIP_CORE();
    /* FIXME: lwIP keeps one set of MIB-II counters for both address families */
    Statistics->ActiveOpens = lwip_stats.mib2.tcpactiveopens;
    Statistics->PassiveOpens = lwip_stats.mib2.tcppassiveopens;
    Statistics->AttemptFails = lwip_stats.mib2.tcpattemptfails;
    Statistics->EstablishedResets = lwip_stats.mib2.tcpestabresets;
    Statistics->InSegments = lwip_stats.mib2.tcpinsegs;
    Statistics->OutSegments = lwip_stats.mib2.tcpoutsegs;
    Statistics->RetransmittedSegments = lwip_stats.mib2.tcpretranssegs;
    Statistics->InErrors = lwip_stats.mib2.tcpinerrs;
    Statistics->OutResets = lwip_stats.mib2.tcpoutrsts;

    for (pcb = tcp_active_pcbs; pcb; pcb = pcb->next)
    {
        if (IP_IS_V6(&pcb->local_ip) != Ip6)
            continue;
        Statistics->Connections++;
        if (pcb->state == ESTABLISHED || pcb->state == CLOSE_WAIT)
            Statistics->CurrentEstablished++;
    }
    for (pcb = tcp_tw_pcbs; pcb; pcb = pcb->next)
    {
        if (IP_IS_V6(&pcb->local_ip) == Ip6)
            Statistics->Connections++;
    }
    for (Listener = tcp_listen_pcbs.listen_pcbs; Listener; Listener = Listener->next)
    {
        if (IP_IS_V6(&Listener->local_ip) == Ip6)
            Statistics->Connections++;
    }
    UNLOCK_TCPIP_CORE();

    ASSERT(Statistics->CurrentEstablished <= Statistics->Connections);
}

struct lib_tcp_pmtu_msg
{
    PIP_INTERFACE Interface;
    ip4_addr_t Source;
    ip4_addr_t Destination;
    u16_t SourcePort;
    u16_t DestinationPort;
    u32_t Sequence;
    u32_t Mtu;
};

static
void
LibTCPResegment(PTCP_PCB pcb)
{
    struct tcp_seg *head, *seg;

    tcp_rexmit_rto_prepare(pcb);
    head = pcb->unsent;
    for (seg = head; seg; seg = seg->next)
    {
        u16_t split = (u16_t)(pcb->mss - (LWIP_TCP_OPT_LENGTH(seg->flags)));

        while (seg->len > split)
        {
            pcb->unsent = seg;
            if (tcp_split_unsent_seg(pcb, split) != ERR_OK)
                break;
        }
    }
    pcb->unsent = head;
    tcp_output(pcb);
}

static
void
LibTCPApplyPathMtu(PIP_INTERFACE Interface, const ip4_addr_t *Destination)
{
    struct tcp_pcb *pcb;
    u16_t mss;

    mss = (u16_t)(PmtuQuery(Interface, ip4_addr_get_u32(Destination), NULL) - IP_HLEN - TCP_HLEN);
    for (pcb = tcp_active_pcbs; pcb; pcb = pcb->next)
    {
        if (!IP_IS_V4(&pcb->remote_ip) || !ip4_addr_eq(ip_2_ip4(&pcb->remote_ip), Destination))
            continue;
        if (pcb->mss <= mss)
            continue;
        if (!pcb->base_mss)
            pcb->base_mss = pcb->mss;
        pcb->mss = mss;
        pcb->persist_backoff = 0;
        pcb->persist_cnt = 0;
        pcb->persist_probe = 0;
#if TCP_OVERSIZE
        pcb->unsent_oversize = 0;
#if TCP_OVERSIZE_DBGCHECK
        {
            struct tcp_seg *seg;

            for (seg = pcb->unsent; seg; seg = seg->next)
                seg->oversize_left = 0;
        }
#endif
#endif
        LibTCPResegment(pcb);
    }
}

static
void
LibTCPPathMtuCallback(void *arg)
{
    struct lib_tcp_pmtu_msg *msg = arg;
    struct tcp_pcb *pcb;

    for (pcb = tcp_active_pcbs; pcb; pcb = pcb->next)
    {
        if (IP_IS_V4(&pcb->local_ip) && ip4_addr_eq(ip_2_ip4(&pcb->local_ip), &msg->Source) &&
            ip4_addr_eq(ip_2_ip4(&pcb->remote_ip), &msg->Destination) &&
            pcb->local_port == msg->SourcePort && pcb->remote_port == msg->DestinationPort &&
            TCP_SEQ_GEQ(msg->Sequence, pcb->lastack) && TCP_SEQ_LT(msg->Sequence, pcb->snd_nxt))
            break;
    }
    if (pcb && PmtuLower(msg->Interface, ip4_addr_get_u32(&msg->Destination), msg->Mtu))
        LibTCPApplyPathMtu(msg->Interface, &msg->Destination);
}

VOID
LibTCPPathMtuExceeded(PIP_INTERFACE Interface, ULONG Source, ULONG Destination, USHORT SourcePort,
                      USHORT DestinationPort, ULONG Sequence, ULONG Mtu)
{
    struct lib_tcp_pmtu_msg msg;

    msg.Interface = Interface;
    ip4_addr_set_u32(&msg.Source, Source);
    ip4_addr_set_u32(&msg.Destination, Destination);
    msg.SourcePort = SourcePort;
    msg.DestinationPort = DestinationPort;
    msg.Sequence = Sequence;
    msg.Mtu = Mtu;
    (void)tcpip_callback_wait(LibTCPPathMtuCallback, &msg);
}

VOID
StreamSyncMtu(PTCP_PCB pcb)
{
    ULONG Mtu;
    u16_t mss;

    if (!pcb->base_mss || !IP_IS_V4(&pcb->remote_ip))
        return;
    Mtu = PmtuForDestination(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)), 0);
    if (Mtu <= IP_HLEN + TCP_HLEN)
        return;
    mss = (u16_t)LWIP_MIN(pcb->base_mss, Mtu - IP_HLEN - TCP_HLEN);
    if (mss > pcb->mss)
        pcb->mss = mss;
}

u16_t
LibIP4PathMtu(const ip4_addr_t *Destination, struct netif *Netif)
{
    return (u16_t)PmtuForDestination(ip4_addr_get_u32(Destination), Netif->mtu);
}

static VOID
FreeInput(PQUEUE_ENTRY Record)
{
    ASSERT(LibTCPCoreHeld());
    pbuf_free(Record->p);
    ExFreeToNPagedLookasideList(&QueueEntryLookasideList, Record);
}

VOID
StreamClearInput(PCONNECTION_ENDPOINT Connection)
{
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    while (!IsListEmpty(&Connection->PacketQueue))
    {
        PLIST_ENTRY Link = RemoveHeadList(&Connection->PacketQueue);

        FreeInput(CONTAINING_RECORD(Link, QUEUE_ENTRY, ListEntry));
    }
}

static NTSTATUS
ReadStream(PCONNECTION_ENDPOINT Connection, PMDL Mdl, ULONG Length, ULONG Flags, PULONG Count)
{
    PLIST_ENTRY Head = &Connection->PacketQueue, Link;
    PTCP_PCB Pcb = Connection->SocketContext;
    PUCHAR Output;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    *Count = 0;
    if (IsListEmpty(Head))
    {
        if (Connection->ReceiveShutdown)
            return Connection->ReceiveShutdownStatus;
        if (!Pcb || Connection->Closing || Pcb->state == LISTEN)
            return STATUS_INVALID_CONNECTION;
        return STATUS_PENDING;
    }
    if (!Length)
        return STATUS_SUCCESS;
    if (!Mdl || Length > MmGetMdlByteCount(Mdl))
        return STATUS_INVALID_BUFFER_SIZE;
    Output = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority);
    if (!Output)
        return STATUS_INSUFFICIENT_RESOURCES;
    Link = Head->Flink;
    while (*Count < Length && Link != Head)
    {
        PQUEUE_ENTRY Record = CONTAINING_RECORD(Link, QUEUE_ENTRY, ListEntry);
        ULONG Offset = Record->Offset;
        ULONG Part;
        BOOLEAN Mark;

        ASSERT(Offset < Record->p->tot_len);
        Part = min(Length - *Count, Record->p->tot_len - Offset);
        Mark = Record->Urgent && Record->UrgentOffset >= Offset && Record->UrgentOffset - Offset < Part;
        if (Mark)
        {
            if (Record->UrgentOffset != Offset)
                Part = Record->UrgentOffset - Offset;
            else
            {
                if (*Count)
                    break;
                Part = 1;
                Status = STATUS_RECEIVE_EXPEDITED;
            }
        }
        ASSERT(Part > 0);
        ASSERT(Part <= MAXUSHORT);
        if (pbuf_copy_partial(Record->p, Output + *Count, (u16_t)Part, (u16_t)Offset) != Part)
            return *Count ? STATUS_SUCCESS : STATUS_DATA_ERROR;
        *Count += Part;
        Link = Link->Flink;
        if (!(Flags & TDI_RECEIVE_PEEK))
        {
            Record->Offset += Part;
            if (Pcb && !Record->Injected)
                tcp_recved(Pcb, (u16_t)Part);
            if (Record->Offset == Record->p->tot_len)
            {
                RemoveEntryList(&Record->ListEntry);
                FreeInput(Record);
            }
        }
        if (Mark)
            break;
    }
    return Status;
}

VOID
TCPRecvEventHandler(PVOID Context)
{
    PCONNECTION_ENDPOINT Connection = Context;

    ASSERT(LibTCPCoreHeld());
    LockObject(Connection);
    while (!IsListEmpty(&Connection->ReceiveRequest))
    {
        PSTREAM_REQUEST Request = CONTAINING_RECORD(Connection->ReceiveRequest.Flink, STREAM_REQUEST, Link);
        ULONG Count;
        NTSTATUS Status = ReadStream(Connection, Request->Buffer, Request->Length, Request->Flags, &Count);

        if (Status == STATUS_PENDING)
            break;
        RemoveEntryList(&Request->Link);
        StreamFinish(Request, Status, Count);
    }
    UnlockObject(Connection);
}

static err_t
Receive(PVOID Context, PTCP_PCB Pcb, struct pbuf *Buffer, err_t Error)
{
    PCONNECTION_ENDPOINT Connection = Context;
    PQUEUE_ENTRY Record;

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
        if (WfpShimClassifyStream(Connection->WfpEndpointId, WFP_SHIM_STREAM_DISCONNECT, NULL, 0))
            StreamPeerFin(Connection, Pcb);
        return ERR_OK;
    }
    LibTCPConfirmPath(Pcb);
    Record = ExAllocateFromNPagedLookasideList(&QueueEntryLookasideList);
    if (!Record)
        return ERR_MEM;
    if (!Buffer->tot_len || !LibTCPWfpReceive(Connection, Buffer))
    {
        tcp_recved(Pcb, Buffer->tot_len);
        pbuf_free(Buffer);
        ExFreeToNPagedLookasideList(&QueueEntryLookasideList, Record);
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
    UnlockObject(Connection);
    TCPRecvEventHandler(Connection);
    return ERR_OK;
}

static NTSTATUS
WriteStream(PCONNECTION_ENDPOINT Connection, PVOID Buffer, ULONG Length, ULONG Flags, PULONG Count)
{
    PTCP_PCB Pcb = Connection->SocketContext;
    ULONG Part;
    err_t Error;
    u8_t Options = TCP_WRITE_FLAG_COPY;
    BOOLEAN Urgent, Restore;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    *Count = 0;
    if (!Pcb || Connection->SendShutdown || Connection->Closing ||
        (Pcb->state != ESTABLISHED && Pcb->state != CLOSE_WAIT))
        return STATUS_INVALID_CONNECTION;
    if (!Length)
        return STATUS_SUCCESS;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;
    Part = min(Length, tcp_sndbuf(Pcb));
    if (!Part || !IsListEmpty(&Connection->WfpInjectQueue))
        return STATUS_PENDING;
    if (!WfpShimClassifyStream(Connection->WfpEndpointId, WFP_SHIM_STREAM_SEND, Buffer, Part))
    {
        *Count = Part;
        return STATUS_SUCCESS;
    }
    StreamSyncMtu(Pcb);
    Urgent = (Flags & TDI_SEND_EXPEDITED) && Part == Length;
    Restore = Urgent && !tcp_nagle_disabled(Pcb);
    if (Urgent)
    {
        Options |= TCP_WRITE_FLAG_URG;
        tcp_nagle_disable(Pcb);
        tcp_output(Pcb);
    }
    Error = tcp_write(Pcb, Buffer, (u16_t)Part, Options);
    if (Error == ERR_OK)
    {
        *Count = Part;
        tcp_output(Pcb);
    }
    if (Restore)
        tcp_nagle_enable(Pcb);
    return Error == ERR_MEM ? STATUS_PENDING : TCPTranslateError(Error);
}

static VOID
CompleteSend(PSTREAM_REQUEST Request, NTSTATUS Status, ULONG Count)
{
    Request->Defer = NT_SUCCESS(Status) && (Request->Flags & TDI_SEND_EXPEDITED);
    StreamFinish(Request, Status, Count);
}

VOID
TCPSendEventHandler(PVOID Context, u16_t Space)
{
    PCONNECTION_ENDPOINT Connection = Context;

    ASSERT(LibTCPCoreHeld());
    LockObject(Connection);
    while (Space && !IsListEmpty(&Connection->SendRequest))
    {
        PSTREAM_REQUEST Request = CONTAINING_RECORD(Connection->SendRequest.Flink, STREAM_REQUEST, Link);
        ULONG Count;
        NTSTATUS Status = WriteStream(Connection, Request->Buffer, Request->Length, Request->Flags, &Count);

        if (Status == STATUS_PENDING)
            break;
        RemoveEntryList(&Request->Link);
        CompleteSend(Request, Status, Count);
        Space -= (u16_t)min(Space, Count);
    }
    if (IsListEmpty(&Connection->SendRequest) && !IsListEmpty(&Connection->ShutdownRequest))
        StreamRelease(Connection);
    UnlockObject(Connection);
}

static err_t
Sent(PVOID Context, PTCP_PCB Pcb, u16_t Acknowledged)
{
    UNREFERENCED_PARAMETER(Acknowledged);
    LibTCPConfirmPath(Pcb);
    return StreamPoll(Context, Pcb);
}

static NTSTATUS
Transfer(PCONNECTION_ENDPOINT Connection, PVOID Buffer, ULONG Length, PULONG Count, ULONG Flags,
         PTCP_COMPLETION_ROUTINE Complete, PIRP Irp, BOOLEAN Send)
{
    PLIST_ENTRY Queue = Send ? &Connection->SendRequest : &Connection->ReceiveRequest;
    NTSTATUS Status;
    PSTREAM_REQUEST Request;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    *Count = 0;
    LOCK_TCPIP_CORE();
    LockObject(Connection);
    if (Irp->Cancel)
        Status = STATUS_CANCELLED;
    else if (!IsListEmpty(Queue))
        Status = STATUS_PENDING;
    else if (Send)
        Status = WriteStream(Connection, Buffer, Length, Flags, Count);
    else
        Status = ReadStream(Connection, Buffer, Length, Flags, Count);
    if (Status == STATUS_PENDING || (Send && Status == STATUS_SUCCESS && (Flags & TDI_SEND_EXPEDITED)))
    {
        Request = StreamRequest(Connection, Complete, Irp);
        if (Request)
        {
            Request->Buffer = Buffer;
            Request->Length = Length;
            Request->Flags = Flags;
            if (Status == STATUS_PENDING)
            {
                Status = StreamQueue(Connection, Queue, Request);
                if (Status != STATUS_PENDING)
                    StreamDiscard(Request);
            }
            else
            {
                CompleteSend(Request, Status, *Count);
                Status = STATUS_PENDING;
            }
        }
        else if (Status == STATUS_PENDING)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Status;
}

NTSTATUS
TCPReceiveData(PCONNECTION_ENDPOINT Connection, PNDIS_BUFFER Buffer, ULONG Length, PULONG Received,
               ULONG Flags, PTCP_COMPLETION_ROUTINE Complete, PVOID Context)
{
    return Transfer(Connection, Buffer, Length, Received, Flags, Complete, Context, FALSE);
}

NTSTATUS
TCPSendData(PCONNECTION_ENDPOINT Connection, PCHAR Buffer, ULONG Length, PULONG SentBytes,
            ULONG Flags, PTCP_COMPLETION_ROUTINE Complete, PVOID Context)
{
    return Transfer(Connection, Buffer, Length, SentBytes, Flags, Complete, Context, TRUE);
}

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
StreamAttach(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    ASSERT(Pcb->state != LISTEN);
    Connection->SocketContext = Pcb;
    tcp_arg(Pcb, Connection);
    tcp_recv(Pcb, Receive);
    tcp_sent(Pcb, Sent);
    tcp_err(Pcb, TCPFinEventHandler);
    tcp_poll(Pcb, StreamPoll, 2);
}

VOID
StreamAbort(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb, NTSTATUS Status)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == Pcb);
    StreamDetach(Pcb);
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = Status;
    tcp_abort(Pcb);
    TCPFinEventHandler(Connection, ERR_ABRT);
}

VOID
StreamPeerFin(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == Pcb);
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = STATUS_SUCCESS;
    TCPRecvEventHandler(Connection);
    if (Connection->SendShutdown && !Connection->WfpSendFinHeld)
    {
        StreamDetach(Pcb);
        TCPFinEventHandler(Connection, ERR_CLSD);
    }
}

static NTSTATUS
HalfClose(PCONNECTION_ENDPOINT Connection)
{
    PTCP_PCB Pcb = Connection->SocketContext;
    err_t Error;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    if (Connection->SendShutdown)
        return STATUS_SUCCESS;
    if (!Pcb)
        return STATUS_INVALID_CONNECTION;
    if (!WfpShimClassifyStream(Connection->WfpEndpointId, WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT, NULL, 0))
        Connection->WfpSendFinHeld = TRUE;
    else
    {
        Error = tcp_shutdown(Pcb, 0, 1);
        if (Error != ERR_OK)
            return TCPTranslateError(Error);
    }
    Connection->SendShutdown = TRUE;
    if (Connection->ReceiveShutdown && !Connection->WfpSendFinHeld)
    {
        StreamDetach(Pcb);
        TCPFinEventHandler(Connection, ERR_CLSD);
    }
    return STATUS_SUCCESS;
}

VOID
StreamRelease(PCONNECTION_ENDPOINT Connection)
{
    NTSTATUS Status = HalfClose(Connection);

    StreamFlush(&Connection->ShutdownRequest, Status);
}

NTSTATUS
TCPDisconnect(PCONNECTION_ENDPOINT Connection, UINT Flags, PLARGE_INTEGER Timeout,
              PTDI_CONNECTION_INFORMATION Info, PTDI_CONNECTION_INFORMATION ReturnInfo,
              PTCP_COMPLETION_ROUTINE Complete, PVOID Context)
{
    NTSTATUS Status;
    PSTREAM_REQUEST Request;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    UNREFERENCED_PARAMETER(Info);
    UNREFERENCED_PARAMETER(ReturnInfo);
    LOCK_TCPIP_CORE();
    LockObject(Connection);
    if (Context && ((PIRP)Context)->Cancel)
        Status = STATUS_CANCELLED;
    else if (!Connection->SocketContext || Connection->Closing)
        Status = STATUS_INVALID_CONNECTION;
    else if (Flags & TDI_DISCONNECT_ABORT)
    {
        StreamAbort(Connection, Connection->SocketContext, STATUS_CONNECTION_RESET);
        Status = STATUS_SUCCESS;
    }
    else if (IsListEmpty(&Connection->SendRequest))
        Status = HalfClose(Connection);
    else if (Timeout && !Timeout->QuadPart)
        Status = STATUS_IO_TIMEOUT;
    else if ((Request = StreamRequest(Connection, Complete, Context)) != NULL)
    {
        Status = StreamQueue(Connection, &Connection->ShutdownRequest, Request);
        if (Status != STATUS_PENDING)
            StreamDiscard(Request);
    }
    else
        Status = STATUS_INSUFFICIENT_RESOURCES;
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Status;
}

VOID
LibTCPDumpPcb(PVOID SocketContext)
{
    PTCP_PCB Pcb = SocketContext;

    if (Pcb)
        DbgPrint("TCP local port %u state %u\n", Pcb->local_port, Pcb->state);
}
