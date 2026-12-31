/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream transfer, receive windows, callbacks and shutdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"
#include "../../../inet/mptcp_tcp.h"
#include <lwip/stats.h>

void
LibTCPConfirmPath(PTCP_PCB pcb)
{
    if (IP_IS_V6(&pcb->remote_ip))
        LibIP6ConfirmPath(ip_2_ip6(&pcb->remote_ip));
}

void
LibTCPWfpEstablish(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, BOOLEAN Outbound)
{
    WFP_SHIM_FLOW Flow;

    if (Connection->AddressFile)
        pcb->wfp_process = Connection->AddressFile->ProcessId;
    pcb->wfp_endpoint = Connection->WfpEndpointId;
    pcb->wfp_outbound = Outbound;
    if (!Outbound)
        pcb->wfp_generation = WfpShimPolicyGeneration();

    /* TODO: the flow established and stream layers of IPv6 */
    if (!WfpShimStreamActive() || IP_IS_V6(&pcb->remote_ip))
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

/* TODO: reauthorize the extra subflows of a multipath connection */
int
LibTCPWfpPermitted(const struct tcp_pcb *Pcb)
{
    PTCP_PCB pcb = (PTCP_PCB)Pcb;
    PIP_INTERFACE Interface;
    struct netif *netif;
    WFP_SHIM_FLOW Flow;

    if (!pcb || pcb->state < ESTABLISHED || !pcb->wfp_process)
        return TRUE;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.Outbound = pcb->wfp_outbound;
    Flow.Protocol = IPPROTO_TCP;
    if (IP_IS_V6(&pcb->remote_ip))
    {
        Flow.Ipv6 = TRUE;
        RtlCopyMemory(Flow.LocalAddressV6, ip_2_ip6(&pcb->local_ip)->addr, sizeof(Flow.LocalAddressV6));
        RtlCopyMemory(Flow.RemoteAddressV6, ip_2_ip6(&pcb->remote_ip)->addr, sizeof(Flow.RemoteAddressV6));
        Flow.Loopback = ip6_addr_isloopback(ip_2_ip6(&pcb->remote_ip)) ||
                        RtlEqualMemory(Flow.LocalAddressV6, Flow.RemoteAddressV6, sizeof(Flow.LocalAddressV6));
    }
    else
    {
        Flow.LocalAddress = lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(&pcb->local_ip)));
        Flow.RemoteAddress = lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(&pcb->remote_ip)));
        Flow.Loopback = (Flow.RemoteAddress >> 24) == IP_LOOPBACKNET || Flow.RemoteAddress == Flow.LocalAddress;
    }
    Flow.LocalPort = pcb->local_port;
    Flow.RemotePort = pcb->remote_port;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    Flow.ProcessId = pcb->wfp_process;
    netif = ip_route(&pcb->local_ip, &pcb->remote_ip);
    if (netif && (Interface = netif->state))
        Flow.InterfaceIndex = Interface->Index;
    Flow.EndpointId = pcb->wfp_endpoint;

    return WfpShimReauthorizeConnection(&Flow, (PULONG)&pcb->wfp_generation);
}

err_t
LibTCPWfpInPacket(PTCP_PCB pcb, struct tcp_hdr *hdr)
{
    PCONNECTION_ENDPOINT Connection = pcb->callback_arg;
    struct netif *netif = ip_current_input_netif();
    PIP_INTERFACE Interface;
    WFP_SHIM_FLOW Flow;

    if (pcb->state != LISTEN)
        return LibTCPWfpPermitted(pcb) ? ERR_OK : ERR_ABRT;
    if ((TCPH_FLAGS(hdr) & (TCP_SYN | TCP_ACK)) != TCP_SYN || !Connection)
        return ERR_OK;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.EndpointId = Connection->WfpEndpointId;
    Flow.Protocol = IPPROTO_TCP;
    if (ip_current_is_v6())
    {
        C_ASSERT(sizeof(Flow.LocalAddressV6) == sizeof(ip6_current_dest_addr()->addr));
        Flow.Ipv6 = TRUE;
        RtlCopyMemory(Flow.LocalAddressV6, ip6_current_dest_addr()->addr, sizeof(Flow.LocalAddressV6));
        RtlCopyMemory(Flow.RemoteAddressV6, ip6_current_src_addr()->addr, sizeof(Flow.RemoteAddressV6));
        Flow.Loopback = ip6_addr_isloopback(ip6_current_src_addr()) ||
                        RtlEqualMemory(Flow.LocalAddressV6, Flow.RemoteAddressV6, sizeof(Flow.LocalAddressV6));
    }
    else
    {
        Flow.LocalAddress = lwip_ntohl(ip4_addr_get_u32(ip4_current_dest_addr()));
        Flow.RemoteAddress = lwip_ntohl(ip4_addr_get_u32(ip4_current_src_addr()));
        Flow.Loopback = (Flow.RemoteAddress >> 24) == IP_LOOPBACKNET || Flow.RemoteAddress == Flow.LocalAddress;
    }
    Flow.LocalPort = hdr->dest;
    Flow.RemotePort = hdr->src;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    if (netif && (Interface = netif->state))
        Flow.InterfaceIndex = Interface->Index;
    if (Connection->AddressFile)
        Flow.ProcessId = Connection->AddressFile->ProcessId;

    return WfpShimAuthorizeConnection(&Flow) ? ERR_OK : ERR_ABRT;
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
    ULONG Credit = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    *Count = 0;
    if (IsListEmpty(Head))
    {
        if (Connection->ReceiveShutdown)
            return Connection->ReceiveShutdownStatus;
        if (Connection->WfpReceiveFinHeld)
            return STATUS_PENDING;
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
        {
            Status = *Count ? STATUS_SUCCESS : STATUS_DATA_ERROR;
            break;
        }
        *Count += Part;
        Link = Link->Flink;
        if (!(Flags & TDI_RECEIVE_PEEK))
        {
            Record->Offset += Part;
            if (Pcb && !Record->Injected)
                Credit += Part;
            if (Record->Offset == Record->p->tot_len)
            {
                RemoveEntryList(&Record->ListEntry);
                FreeInput(Record);
            }
        }
        if (Mark)
            break;
    }
    /* Return only consumed transport bytes. A single TDI read can cover
     * many packets, while tcp_recved takes a 16-bit credit. */
    ASSERT(Credit <= *Count);
    if (Credit && StreamReturnLocalCredit(Pcb, Credit))
        return Status;
    while (Credit)
    {
        u16_t Chunk = (u16_t)min(Credit, MAXUSHORT);

        ASSERT(Pcb != NULL);
        tcp_recved(Pcb, Chunk);
        Credit -= Chunk;
    }
    return Status;
}

VOID
StreamDrainReadsLocked(PCONNECTION_ENDPOINT Connection)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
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
}

VOID
TCPRecvEventHandler(PVOID Context)
{
    PCONNECTION_ENDPOINT Connection = Context;

    ASSERT(LibTCPCoreHeld());
    LockObject(Connection);
    StreamDrainReadsLocked(Connection);
    UnlockObject(Connection);
}

static VOID
CompleteSend(PSTREAM_REQUEST Request, NTSTATUS Status, ULONG Count)
{
    Request->Defer = NT_SUCCESS(Status) && (Request->Flags & TDI_SEND_EXPEDITED);
    StreamFinish(Request, Status, Count);
}

err_t
TCPSendEventHandler(PVOID Context, u16_t Space)
{
    PCONNECTION_ENDPOINT Connection = Context;

    err_t Result = ERR_OK;

    ASSERT(LibTCPCoreHeld());
    LockObject(Connection);
    while (Space && !IsListEmpty(&Connection->SendRequest))
    {
        PSTREAM_REQUEST Request = CONTAINING_RECORD(Connection->SendRequest.Flink, STREAM_REQUEST, Link);
        ULONG Count;
        NTSTATUS Status;

        /* A drop completes every request still on the endpoint. */
        RemoveEntryList(&Request->Link);
        Status = WriteStream(Connection, Request->Buffer, Request->Length, Request->Flags, &Count);
        if (Status == STATUS_PENDING)
        {
            InsertHeadList(&Connection->SendRequest, &Request->Link);
            break;
        }
        if (Status == STATUS_CONNECTION_ABORTED)
            Result = ERR_ABRT;
        CompleteSend(Request, Status, Count);
        if (Result == ERR_ABRT)
            break;
        Space -= (u16_t)min(Space, Count);
    }
    if (Result == ERR_OK && IsListEmpty(&Connection->SendRequest) && !IsListEmpty(&Connection->ShutdownRequest))
    {
        if (StreamRelease(Connection) == STATUS_ACCESS_DENIED)
            Result = ERR_ABRT;
    }
    UnlockObject(Connection);
    return Result;
}

static NTSTATUS
Transfer(PCONNECTION_ENDPOINT Connection, PVOID Buffer, ULONG Length, PULONG Count, ULONG Flags,
         PTCP_COMPLETION_ROUTINE Complete, PIRP Irp, BOOLEAN Send)
{
    PLIST_ENTRY Queue = Send ? &Connection->SendRequest : &Connection->ReceiveRequest;
    PTCP_PCB Resume = NULL;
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
                IoMarkIrpPending(Irp);
                CompleteSend(Request, Status, *Count);
                Status = STATUS_PENDING;
            }
        }
        else if (Status == STATUS_PENDING)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!Send && *Count && !(Flags & TDI_RECEIVE_PEEK))
        Resume = Connection->SocketContext;
    UnlockObject(Connection);
    /* A resumed sender may immediately deliver to us. Release the receive
     * resource first, retaining the core lock for PCB lifetime. */
    if (Resume)
        StreamResumeLocalSend(Resume);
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
StreamAttach(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    ASSERT(Pcb->state != LISTEN);
    Connection->SocketContext = Pcb;
    tcp_arg(Pcb, Connection);
    tcp_recv(Pcb, StreamReceive);
    tcp_sent(Pcb, StreamSent);
    tcp_err(Pcb, StreamError);
    tcp_poll(Pcb, StreamPoll, 2);
}

int
MpTcpPromote(PTCP_PCB Owner, PTCP_PCB Child)
{
    PCONNECTION_ENDPOINT Connection = Owner->callback_arg;
    BOOLEAN Live;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Child->state == ESTABLISHED);
    if (!Connection || Owner->recv != StreamReceive)
        return FALSE;
    LockObject(Connection);
    Live = Connection->SocketContext == Owner && !Connection->Closing &&
           (!Connection->SendShutdown || !Connection->ReceiveShutdown);
    if (Live)
        StreamAttach(Connection, Child);
    UnlockObject(Connection);
    return Live;
}

NTSTATUS
StreamRelease(PCONNECTION_ENDPOINT Connection)
{
    NTSTATUS Status = HalfClose(Connection);

    StreamFlush(&Connection->ShutdownRequest, Status);
    return Status;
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
    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    if (Context && ((PIRP)Context)->Cancel)
        Status = STATUS_CANCELLED;
    else if (Connection->Closing)
        Status = STATUS_INVALID_CONNECTION;
    else if (!Connection->SocketContext)
        Status = Flags == TDI_DISCONNECT_RELEASE && Connection->SendShutdown ? STATUS_SUCCESS : STATUS_INVALID_CONNECTION;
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
