/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream endpoint lifetime, transport startup and socket queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Original file: drivers/network/tcpip/ip/transport/tcp/tcp.c
 * COPYRIGHT:   See COPYING in the top level directory
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Art Yerkes (arty@users.sf.net)
 */

#include "precomp.h"
#include "stream.h"
#include "../../../inet/mptcp_tcp.h"

static PORT_SET TCPPorts, TCPPorts6;

static VOID
ReceiveStream(PIP_INTERFACE Interface, PIP_PACKET Packet)
{
    ASSERT(Packet->Type == IP_ADDRESS_V4);
    ASSERT(Packet->TotalSize >= Packet->HeaderSize);
    if (Interface->TCPContext)
        LibIPInsertPacket(Interface->TCPContext, Packet->Header, Packet->TotalSize);
}

NTSTATUS
TCPStartup(VOID)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = PortsStartup(&TCPPorts, 1, MAXUSHORT);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = PortsStartup(&TCPPorts6, 1, MAXUSHORT);
    if (!NT_SUCCESS(Status))
    {
        PortsShutdown(&TCPPorts);
        return Status;
    }
    Status = LibIPInitialize();
    if (!NT_SUCCESS(Status))
    {
        LibIPShutdown();
        PortsShutdown(&TCPPorts6);
        PortsShutdown(&TCPPorts);
        return Status;
    }
    IPRegisterProtocol(IPPROTO_TCP, ReceiveStream);
    return STATUS_SUCCESS;
}

NTSTATUS
TCPShutdown(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    IPRegisterProtocol(IPPROTO_TCP, NULL);
    LibIPShutdown();
    PortsShutdown(&TCPPorts6);
    PortsShutdown(&TCPPorts);
    return STATUS_SUCCESS;
}

UINT
TCPAllocatePort(UINT Hint)
{
    if (Hint)
        return AllocatePort(&TCPPorts, Hint) ? Hint : MAXULONG;
    return AllocatePortFromRangeExcluding(&TCPPorts, DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &TCPPorts6);
}

VOID
TCPFreePort(UINT Port)
{
    DeallocatePort(&TCPPorts, Port);
}

UINT TCPAllocatePortForAddress(const IP_ADDRESS *Address, const UINT HintPort)
{
    if (Address->Type != IP_ADDRESS_V6)
        return TCPAllocatePort(HintPort);

    if (HintPort)
        return AllocatePort(&TCPPorts6, HintPort) ? HintPort : (UINT)-1;

    return AllocatePortFromRangeExcluding(&TCPPorts6, DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &TCPPorts);
}

VOID TCPFreePortForAddress(const IP_ADDRESS *Address, const UINT Port)
{
    if (Address->Type == IP_ADDRESS_V6)
        DeallocatePort(&TCPPorts6, Port);
    else
        DeallocatePort(&TCPPorts, Port);
}

VOID TCPMapToDualStack(
    PIP_ADDRESS Address)
{
    ULONG IPv4Address;

    if (Address->Type == IP_ADDRESS_V6)
        return;

    IPv4Address = Address->Address.IPv4Address;
    RtlZeroMemory(Address->Address.IPv6Address, sizeof(Address->Address.IPv6Address));
    Address->Address.IPv6Address[5] = 0xFFFF;
    RtlCopyMemory(&Address->Address.IPv6Address[6], &IPv4Address, sizeof(IPv4Address));
    Address->Type = IP_ADDRESS_V6;
    Address->ScopeId = 0;
}

BOOLEAN TCPUnmapFromDualStack(
    PIP_ADDRESS Address)
{
    ULONG IPv4Address;

    if (Address->Type != IP_ADDRESS_V6 ||
        Address->Address.IPv6Address[0] || Address->Address.IPv6Address[1] ||
        Address->Address.IPv6Address[2] || Address->Address.IPv6Address[3] ||
        Address->Address.IPv6Address[4] || Address->Address.IPv6Address[5] != 0xFFFF)
    {
        return FALSE;
    }

    RtlCopyMemory(&IPv4Address, &Address->Address.IPv6Address[6], sizeof(IPv4Address));
    AddrInitIPv4(Address, IPv4Address);
    return TRUE;
}

BOOLEAN TCPAddressFileAcceptsMapped(
    PADDRESS_FILE AddrFile)
{
    return AddrFile->DualStack ||
           (AddrFile->Family == TDI_ADDRESS_TYPE_IP6 &&
            AddrFile->Address.Type == IP_ADDRESS_V4);
}

static VOID
DeleteEndpoint(PVOID Object)
{
    PCONNECTION_ENDPOINT Connection = Object;
    KIRQL Irql;

    ASSERT(!Connection->SocketContext);
    ASSERT(!Connection->AddressFile);
    ASSERT(IsListEmpty(&Connection->PacketQueue));
    ASSERT(IsListEmpty(&Connection->WfpInjectQueue));
    ASSERT(IsListEmpty(&Connection->PendingAccepts));
    ASSERT(IsListEmpty(&Connection->ListenRequest));
    ASSERT(IsListEmpty(&Connection->ConnectRequest));
    ASSERT(IsListEmpty(&Connection->SendRequest));
    ASSERT(IsListEmpty(&Connection->ReceiveRequest));
    ASSERT(IsListEmpty(&Connection->ShutdownRequest));
    KeAcquireSpinLock(&ConnectionEndpointListLock, &Irql);
    RemoveEntryList(&Connection->ListEntry);
    KeReleaseSpinLock(&ConnectionEndpointListLock, Irql);
    WfpShimEndpointClosed(Connection->WfpEndpointId);
    ExDeleteResourceLite(&Connection->Resource);
    ExFreePoolWithTag(Connection, CONN_ENDPT_TAG);
}

PCONNECTION_ENDPOINT
TCPAllocateConnectionEndpoint(PVOID ClientContext)
{
    PCONNECTION_ENDPOINT Connection;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    Connection = ExAllocatePoolZero(NonPagedPool, sizeof(*Connection), CONN_ENDPT_TAG);
    if (!Connection)
        return NULL;
    if (!NT_SUCCESS(ExInitializeResourceLite(&Connection->Resource)))
    {
        ExFreePoolWithTag(Connection, CONN_ENDPT_TAG);
        return NULL;
    }
    Connection->Free = DeleteEndpoint;
    Connection->RefCount = 1;
    Connection->ClientContext = ClientContext;
    Connection->WfpEndpointId = InterlockedIncrement64(&NextWfpEndpointId);
    InitializeListHead(&Connection->ConnectRequest);
    InitializeListHead(&Connection->ListenRequest);
    InitializeListHead(&Connection->PendingAccepts);
    InitializeListHead(&Connection->ReceiveRequest);
    InitializeListHead(&Connection->SendRequest);
    InitializeListHead(&Connection->ShutdownRequest);
    InitializeListHead(&Connection->PacketQueue);
    InitializeListHead(&Connection->WfpInjectQueue);
    ExInterlockedInsertTailList(&ConnectionEndpointListHead, &Connection->ListEntry, &ConnectionEndpointListLock);
    return Connection;
}

PCONNECTION_ENDPOINT
TCPReferenceWfpConnection(
    ULONG64 EndpointId)
{
    PCONNECTION_ENDPOINT Connection, Found = NULL;
    PLIST_ENTRY Entry;
    LONG Current, Previous;
    KIRQL OldIrql;

    TcpipAcquireSpinLock(&ConnectionEndpointListLock, &OldIrql);
    for (Entry = ConnectionEndpointListHead.Flink; Entry != &ConnectionEndpointListHead; Entry = Entry->Flink)
    {
        Connection = CONTAINING_RECORD(Entry, CONNECTION_ENDPOINT, ListEntry);
        if (Connection->WfpEndpointId != EndpointId)
            continue;

        Current = ReadAcquire(&Connection->RefCount);
        while (Current != 0)
        {
            Previous = InterlockedCompareExchange(&Connection->RefCount, Current + 1, Current);
            if (Previous == Current)
            {
                Found = Connection;
                break;
            }
            Current = Previous;
        }
        break;
    }
    TcpipReleaseSpinLock(&ConnectionEndpointListLock, OldIrql);

    return Found;
}

NTSTATUS
TCPSocket(PCONNECTION_ENDPOINT Connection, UINT Family, UINT Type, UINT Protocol)
{
    PTCP_PCB Pcb;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (Type != SOCK_STREAM || Protocol != IPPROTO_TCP)
        return STATUS_INVALID_PARAMETER;
    LOCK_TCPIP_CORE();
    LockObject(Connection);
    if (Connection->Closing || Connection->SocketContext)
        Status = STATUS_INVALID_CONNECTION;
    else if ((Pcb = tcp_new_ip_type(IPADDR_TYPE_ANY)) != NULL)
    {
        ip_set_option(Pcb, SOF_REUSEADDR);
        StreamAttach(Connection, Pcb);
        Status = STATUS_SUCCESS;
    }
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Status;
}

static VOID
UnlinkAddress(PCONNECTION_ENDPOINT Connection)
{
    PADDRESS_FILE File = Connection->AddressFile;
    PCONNECTION_ENDPOINT *Slot;

    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    if (!File)
        return;
    LockObject(File);
    Slot = &File->Connection;
    if (File->Listener == Connection)
        Slot = &File->Listener;
    else
        while (*Slot && *Slot != Connection)
            Slot = &(*Slot)->Next;
    if (*Slot)
    {
        *Slot = Connection->Next;
        Connection->Next = NULL;
        DereferenceObject(Connection);
    }
    Connection->AddressFile = NULL;
    UnlockObject(File);
    DereferenceObject(File);
}

static VOID
CancelListens(PCONNECTION_ENDPOINT Connection)
{
    ASSERT(LibTCPCoreHeld());
    if (Connection->AddressFile)
    {
        PADDRESS_FILE File = Connection->AddressFile;
        PCONNECTION_ENDPOINT Listener;

        LockObject(File);
        Listener = File->Listener;
        UnlockObject(File);
        if (Listener && Listener != Connection)
            StreamCancelListens(Listener, Connection);
    }
}

NTSTATUS
TCPDisassociate(PCONNECTION_ENDPOINT Connection)
{
    NTSTATUS Status = STATUS_INVALID_CONNECTION;
    PTCP_PCB Pcb;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    LOCK_TCPIP_CORE();
    CancelListens(Connection);
    LockObject(Connection);
    Pcb = Connection->SocketContext;
    if (Connection->AddressFile && (!Pcb || Pcb->state == CLOSED))
    {
        UnlinkAddress(Connection);
        Status = STATUS_SUCCESS;
    }
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Status;
}

VOID
TCPCleanup(PCONNECTION_ENDPOINT Connection)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    LOCK_TCPIP_CORE();
    CancelListens(Connection);
    LockObject(Connection);
    StreamFlush(&Connection->ReceiveRequest, STATUS_CANCELLED);
    StreamFlush(&Connection->SendRequest, STATUS_CANCELLED);
    StreamFlush(&Connection->ConnectRequest, STATUS_CANCELLED);
    StreamFlush(&Connection->ShutdownRequest, STATUS_CANCELLED);
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
}

NTSTATUS
TCPClose(PCONNECTION_ENDPOINT Connection)
{
    PTCP_PCB Pcb;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    LOCK_TCPIP_CORE();
    CancelListens(Connection);
    LockObject(Connection);
    if (!Connection->Closing)
    {
        Connection->Closing = TRUE;
        StreamRejectPending(Connection);
        Pcb = Connection->SocketContext;
        Connection->SocketContext = NULL;
        if (Pcb)
        {
            StreamDetach(Pcb);
            if (tcp_close(Pcb) != ERR_OK)
                tcp_abort(Pcb);
        }
        StreamClearInput(Connection);
        StreamFlush(&Connection->ListenRequest, STATUS_CANCELLED);
        StreamFlush(&Connection->ConnectRequest, STATUS_CANCELLED);
        StreamFlush(&Connection->SendRequest, STATUS_CANCELLED);
        StreamFlush(&Connection->ReceiveRequest, STATUS_CANCELLED);
        StreamFlush(&Connection->ShutdownRequest, STATUS_CANCELLED);
        LibTCPWfpFlushInjections(Connection, STATUS_CONNECTION_ABORTED);
        UnlinkAddress(Connection);
        DereferenceObject(Connection);
    }
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return STATUS_SUCCESS;
}

NTSTATUS
TCPGetSockAddress(PCONNECTION_ENDPOINT Connection, PTRANSPORT_ADDRESS Address, ULONG Size, BOOLEAN Remote)
{
    IP_ADDRESS Result;
    PTCP_PCB Pcb;
    USHORT Port;

    LOCK_TCPIP_CORE();
    LockObject(Connection);
    Pcb = Connection->SocketContext;
    if (!Pcb || (Remote && (Pcb->state == LISTEN || !Pcb->remote_port)))
    {
        UnlockObject(Connection);
        UNLOCK_TCPIP_CORE();
        return STATUS_INVALID_CONNECTION;
    }
    if (!Remote && !Pcb->local_port && Connection->AddressFile)
    {
        PADDRESS_FILE File = Connection->AddressFile;

        LockObject(File);
        Result = File->Address;
        Port = WN2H(File->Port);
        UnlockObject(File);
    }
    else
    {
        LibIPAddressFromLwip(Remote ? &Pcb->remote_ip : &Pcb->local_ip, &Result);
        Port = MpTcpPort(Pcb, Remote);
    }
    if (Connection->AddressFile && Connection->AddressFile->Family == TDI_ADDRESS_TYPE_IP6)
        TCPMapToDualStack(&Result);
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return AddrBuildTransportAddress(&Result, WH2N(Port), Address, Size);
}

NTSTATUS
TCPGetSockPort(PCONNECTION_ENDPOINT Connection, PUSHORT Port)
{
    PTCP_PCB Pcb;

    LOCK_TCPIP_CORE();
    LockObject(Connection);
    Pcb = Connection->SocketContext;
    if (Pcb)
        *Port = WH2N(MpTcpPort(Pcb, FALSE));
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Pcb ? STATUS_SUCCESS : STATUS_INVALID_CONNECTION;
}

ULONG
StreamMibState(PTCP_PCB Pcb)
{
    static const ULONG States[] = {
        MIB_TCP_STATE_CLOSED, MIB_TCP_STATE_LISTEN, MIB_TCP_STATE_SYN_SENT, MIB_TCP_STATE_SYN_RCVD,
        MIB_TCP_STATE_ESTAB, MIB_TCP_STATE_FIN_WAIT1, MIB_TCP_STATE_FIN_WAIT2, MIB_TCP_STATE_CLOSE_WAIT,
        MIB_TCP_STATE_CLOSING, MIB_TCP_STATE_LAST_ACK, MIB_TCP_STATE_TIME_WAIT
    };

    C_ASSERT(RTL_NUMBER_OF(States) == TIME_WAIT + 1);
    ASSERT(LibTCPCoreHeld());
    ASSERT((UINT)Pcb->state < RTL_NUMBER_OF(States));
    return States[Pcb->state];
}

NTSTATUS
TCPGetSocketStatus(PCONNECTION_ENDPOINT Connection, PULONG State)
{
    PTCP_PCB Pcb;

    LOCK_TCPIP_CORE();
    LockObject(Connection);
    Pcb = Connection->SocketContext;
    if (Pcb)
        *State = StreamMibState(Pcb);
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    return Pcb ? STATUS_SUCCESS : STATUS_INVALID_CONNECTION;
}

NTSTATUS
TCPSetNoDelay(PCONNECTION_ENDPOINT Connection, BOOLEAN Enable)
{
    PTCP_PCB Pcb;

    ASSERT(LibTCPCoreHeld());
    if (!Connection)
        return STATUS_INVALID_CONNECTION;
    Pcb = Connection->SocketContext;
    if (Pcb && Pcb->state != LISTEN)
    {
        if (Enable)
            tcp_nagle_disable(Pcb);
        else
            tcp_nagle_enable(Pcb);
    }
    return Pcb ? STATUS_SUCCESS : STATUS_INVALID_CONNECTION;
}

void
LibTCPSetQosTos(
    PTCP_PCB pcb,
    UCHAR QosTos)
{
    pcb->tos = (u8_t)((pcb->tos & 3) | QosTos);
}

void
LibTCPSetKeepAlive(
    PTCP_PCB pcb,
    BOOLEAN Set)
{
    if (Set)
        pcb->so_options |= SOF_KEEPALIVE;
    else
        pcb->so_options &= ~SOF_KEEPALIVE;
}

void
LibTcpSetKeepAliveValues(
    PTCP_PCB pcb,
    u32_t KeepAliveTime,
    u32_t KeepAliveInterval
)
{
    pcb->keep_idle = KeepAliveTime;
    pcb->keep_intvl = KeepAliveInterval;
}

void
LibTcpSetKeepAliveCount(
    PTCP_PCB pcb,
    u32_t KeepAliveCount)
{
    pcb->keep_cnt = KeepAliveCount;
}
NTSTATUS
TCPSetKeepAlive(
    PCONNECTION_ENDPOINT Connection,
    BOOLEAN Value)
{
    ASSERT(LibTCPCoreHeld());
    if (!Connection)
        return STATUS_UNSUCCESSFUL;

    if (Connection->SocketContext == NULL)
        return STATUS_UNSUCCESSFUL;

    LibTCPSetKeepAlive(Connection->SocketContext, Value);
    return STATUS_SUCCESS;
}

NTSTATUS
TCPSetKeepAliveValues(
    PCONNECTION_ENDPOINT Connection,
    DWORD KeepAliveTime,
    DWORD KeepAliveInterval)
{
    ASSERT(LibTCPCoreHeld());
    if (!Connection)
        return STATUS_UNSUCCESSFUL;

    if (Connection->SocketContext == NULL)
        return STATUS_UNSUCCESSFUL;

    LibTcpSetKeepAliveValues(Connection->SocketContext, KeepAliveTime, KeepAliveInterval);
    return STATUS_SUCCESS;
}

NTSTATUS
TCPSetKeepAliveCount(
    PCONNECTION_ENDPOINT Connection,
    ULONG KeepAliveCount)
{
    ASSERT(LibTCPCoreHeld());
    if (!Connection)
        return STATUS_UNSUCCESSFUL;

    if (Connection->SocketContext == NULL)
        return STATUS_UNSUCCESSFUL;

    LibTcpSetKeepAliveCount(Connection->SocketContext, KeepAliveCount);
    return STATUS_SUCCESS;
}

NTSTATUS
TCPSetQosTos(
    PCONNECTION_ENDPOINT Connection,
    UCHAR QosTos)
{
    ASSERT((QosTos & 3) == 0);

    ASSERT(LibTCPCoreHeld());
    if (!Connection)
        return STATUS_UNSUCCESSFUL;

    if (Connection->SocketContext == NULL)
        return STATUS_UNSUCCESSFUL;

    LibTCPSetQosTos(Connection->SocketContext, QosTos);
    return STATUS_SUCCESS;
}

VOID
TCPGetStatistics(
    PMIB_TCPSTATS Statistics)
{
    LIBTCP_STATISTICS Counters;

    LibTCPGetStatistics(FALSE, &Counters);
    RtlZeroMemory(Statistics, sizeof(*Statistics));
    Statistics->RtoAlgorithm = MIB_TCP_RTO_VANJ;
    /* TODO: INFO_NEEDED: dwRtoMin and dwRtoMax as Windows 11 reports them */
    Statistics->dwMaxConn = (DWORD)-1;
    Statistics->dwActiveOpens = Counters.ActiveOpens;
    Statistics->dwPassiveOpens = Counters.PassiveOpens;
    Statistics->dwAttemptFails = Counters.AttemptFails;
    Statistics->dwEstabResets = Counters.EstablishedResets;
    Statistics->dwCurrEstab = Counters.CurrentEstablished;
    Statistics->dwInSegs = Counters.InSegments;
    Statistics->dwOutSegs = Counters.OutSegments;
    Statistics->dwRetransSegs = Counters.RetransmittedSegments;
    Statistics->dwInErrs = Counters.InErrors;
    Statistics->dwOutRsts = Counters.OutResets;
    Statistics->dwNumConns = Counters.Connections;
}
