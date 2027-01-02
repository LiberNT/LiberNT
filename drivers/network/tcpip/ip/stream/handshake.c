/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Active opens, passive opens and pending TCP acceptance
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"
#include "../../../inet/mptcp_tcp.h"

static BOOLEAN TCPAuthorizeConnect
( PCONNECTION_ENDPOINT Connection,
  PIP_ADDRESS LocalAddress,
  PIP_ADDRESS RemoteAddress,
  USHORT RemotePort,
  USHORT LocalPort )
{
    WFP_SHIM_FLOW Flow;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.EndpointId = Connection->WfpEndpointId;
    Flow.Outbound = TRUE;
    Flow.Protocol = IPPROTO_TCP;
    Flow.LocalAddress = DN2H(LocalAddress->Address.IPv4Address);
    Flow.RemoteAddress = DN2H(RemoteAddress->Address.IPv4Address);
    Flow.LocalPort = LocalPort;
    Flow.RemotePort = WN2H(RemotePort);
    Flow.Loopback = (Flow.RemoteAddress >> 24) == 127 || Flow.RemoteAddress == Flow.LocalAddress;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    Flow.ProcessId = Connection->AddressFile->ProcessId;

    return WfpShimAuthorizeConnection(&Flow);
}

void
MpTcpReleasePort(PTCP_PCB Child, u16_t Port)
{
    IP_ADDRESS Local;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Port);
    LibIPAddressFromLwip(&Child->local_ip, &Local);
    TCPFreePortForAddress(&Local, WH2N(Port));
}

int
MpTcpAllowPath(PTCP_PCB Owner, PTCP_PCB Child)
{
    PCONNECTION_ENDPOINT Connection = Owner->callback_arg;
    IP_ADDRESS Local, Remote;
    BOOLEAN Allow;

    ASSERT(LibTCPCoreHeld());
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Connection || Owner->errf != StreamError)
        return FALSE;
    LibIPAddressFromLwip(&Child->local_ip, &Local);
    LibIPAddressFromLwip(&Child->remote_ip, &Remote);
    LockObject(Connection);
    Allow = Connection->SocketContext == Owner && !Connection->Closing && Connection->AddressFile &&
            (Local.Type == IP_ADDRESS_V6 || TCPAuthorizeConnect(Connection, &Local, &Remote, WH2N(Child->remote_port), Child->local_port));
    UnlockObject(Connection);
    return Allow && TCPAllocatePortForAddress(&Local, WH2N(Child->local_port)) != (UINT)-1;
}

static BOOLEAN TCPAuthorizeListenForProcess(PADDRESS_FILE AddrFile, ULONG64 EndpointId, HANDLE ProcessId)
{
    WFP_SHIM_ENDPOINT Endpoint;

    if (AddrFile->Address.Type == IP_ADDRESS_V6)
        return TRUE;

    RtlZeroMemory(&Endpoint, sizeof(Endpoint));
    Endpoint.EndpointId = EndpointId;
    Endpoint.WildcardAddress = AddrIsUnspecified(&AddrFile->Address);
    Endpoint.Protocol = IPPROTO_TCP;
    Endpoint.LocalAddress = DN2H(AddrFile->Address.Address.IPv4Address);
    Endpoint.LocalPort = WN2H(AddrFile->Port);
    Endpoint.InterfaceType = (Endpoint.LocalAddress >> 24) == 127 ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    Endpoint.ProcessId = ProcessId;

    return WfpShimAuthorizeListen(&Endpoint);
}

static BOOLEAN TCPAuthorizeListen(PCONNECTION_ENDPOINT Connection)
{
    return TCPAuthorizeListenForProcess(Connection->AddressFile, Connection->WfpEndpointId, Connection->AddressFile->ProcessId);
}

static NTSTATUS
BindEndpoint(PCONNECTION_ENDPOINT Connection, PIP_ADDRESS Local, BOOLEAN AnyFamily)
{
    PTCP_PCB Pcb = Connection->SocketContext;
    PADDRESS_FILE File = Connection->AddressFile;
    ip_addr_t Address;
    err_t Error;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    ASSERT(File);
    if (!Pcb || Pcb->state != CLOSED)
        return STATUS_INVALID_CONNECTION;
    if (Pcb->local_port)
        return STATUS_SUCCESS;
    if (AnyFamily)
        ip_addr_copy(Address, *IP_ANY_TYPE);
    else
        LibIPAddressToLwip(Local, &Address);
    Error = tcp_bind(Pcb, &Address, WN2H(File->Port));
    if (Error != ERR_OK)
        return TCPTranslateError(Error);
    if (!File->Port)
    {
        UINT Port = TCPAllocatePortForAddress(&File->Address, WH2N(Pcb->local_port));

        if (Port == MAXULONG)
            return STATUS_ADDRESS_ALREADY_EXISTS;
        File->Port = (USHORT)Port;
    }
    return STATUS_SUCCESS;
}

int
MpTcpCoreHeld(void)
{
    return LibTCPCoreHeld();
}

int
MpTcpCanHash(void)
{
    ASSERT(LibTCPCoreHeld());
    return KeGetCurrentIrql() == PASSIVE_LEVEL;
}

static NTSTATUS
StartConnect(PCONNECTION_ENDPOINT Connection, PIP_ADDRESS Remote, USHORT Port, PSTREAM_REQUEST Request)
{
    PADDRESS_FILE File = Connection->AddressFile;
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    IP_ADDRESS Local;
    ip_addr_t Destination;
    MP_POLICY *Policy;
    BOOLEAN Userspace, Pinned;
    NTSTATUS Status;
    err_t Error;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    if (!File || Connection->Closing || !IsListEmpty(&Connection->ConnectRequest))
        return STATUS_INVALID_CONNECTION;
    if (TCPUnmapFromDualStack(Remote) && !TCPAddressFileAcceptsMapped(File))
        return STATUS_INVALID_ADDRESS;
    if (!Port || AddrIsUnspecified(Remote) ||
        (File->Address.Type != Remote->Type && !(File->DualStack && Remote->Type == IP_ADDRESS_V4)))
        return STATUS_INVALID_ADDRESS;
    Local = File->Address;
    Pinned = !AddrIsUnspecified(&Local);
    if (Remote->Type == IP_ADDRESS_V4 && AddrIsUnspecified(&Local))
    {
        ULONG Flow = RouteFlowKey(0, IPPROTO_TCP, File->Port, Port);
        BOOLEAN Selected;

        Neighbor = RouteIPv4(Remote, NULL, Flow);
        if (!Neighbor)
            return STATUS_NETWORK_UNREACHABLE;
        Selected = GetInterfaceSourceAddress(Neighbor->Interface, Remote, &Neighbor->Address, &Local);
        NBDereferenceNeighbor(Neighbor);
        if (!Selected)
            return STATUS_INVALID_ADDRESS;
    }
    LockObject(File);
    Policy = File->MptcpPolicy;
    Userspace = File->MptcpUserspace;
    Status = BindEndpoint(Connection, &Local, FALSE);
    if (NT_SUCCESS(Status) && !File->DualStack)
        File->Address = Local;
    UnlockObject(File);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Remote->Type == IP_ADDRESS_V4 && !TCPAuthorizeConnect(Connection, &Local, Remote, Port, WN2H(File->Port)))
        return STATUS_ACCESS_DENIED;
    LibIPAddressToLwip(Remote, &Destination);
    if (ReadBooleanAcquire(&Connection->Multipath))
    {
        if (KeGetCurrentIrql() != PASSIVE_LEVEL)
            return STATUS_INVALID_DEVICE_STATE;
        if (!MpTcpConnect(Connection->SocketContext, Pinned))
            return STATUS_INSUFFICIENT_RESOURCES;
        MpTcpSetPolicy(Connection->SocketContext, Policy, Userspace);
    }
    Status = StreamQueue(Connection, &Connection->ConnectRequest, Request);
    if (Status != STATUS_PENDING)
        return Status;
    Error = tcp_connect(Connection->SocketContext, &Destination, WN2H(Port), StreamConnected);
    if (Error != ERR_OK)
        StreamFlush(&Connection->ConnectRequest, TCPTranslateError(Error));
    return STATUS_PENDING;
}

NTSTATUS
TCPConnect(PCONNECTION_ENDPOINT Connection, PTDI_CONNECTION_INFORMATION Info,
           PTDI_CONNECTION_INFORMATION ReturnInfo, PTCP_COMPLETION_ROUTINE Complete, PVOID Context)
{
    PSTREAM_REQUEST Request;
    IP_ADDRESS Remote;
    USHORT Port;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    UNREFERENCED_PARAMETER(ReturnInfo);
    if (!Info || !Info->RemoteAddress || Info->RemoteAddressLength < (LONG)sizeof(TA_IP_ADDRESS))
        return STATUS_INVALID_ADDRESS;
    if (((PTRANSPORT_ADDRESS)Info->RemoteAddress)->Address[0].AddressType == TDI_ADDRESS_TYPE_IP6 &&
        Info->RemoteAddressLength < (LONG)sizeof(TA_IP6_ADDRESS))
        return STATUS_INVALID_ADDRESS;
    Status = AddrBuildAddress(Info->RemoteAddress, &Remote, &Port);
    if (!NT_SUCCESS(Status))
        return Status;
    Request = StreamRequest(Connection, Complete, Context);
    if (!Request)
        return STATUS_INSUFFICIENT_RESOURCES;
    LOCK_TCPIP_CORE();
    LockObject(Connection);
    Status = ((PIRP)Context)->Cancel ? STATUS_CANCELLED : StartConnect(Connection, &Remote, Port, Request);
    UnlockObject(Connection);
    UNLOCK_TCPIP_CORE();
    if (Status != STATUS_PENDING)
        StreamDiscard(Request);
    return Status;
}

err_t
StreamConnected(PVOID Context, PTCP_PCB Pcb, err_t Error)
{
    PCONNECTION_ENDPOINT Connection = Context;

    ASSERT(LibTCPCoreHeld());
    LockObject(Connection);
    ASSERT(Connection->SocketContext == Pcb);
    if (Error == ERR_OK)
        LibTCPWfpEstablish(Connection, Pcb, TRUE);
    StreamFlush(&Connection->ConnectRequest, TCPTranslateError(Error));
    UnlockObject(Connection);
    return ERR_OK;
}

err_t
LibTCPJoinOnly(void *Context, PTCP_PCB Child, err_t Error)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Error);
    ASSERT(LibTCPCoreHeld());
    if (Child)
        tcp_abort(Child);
    return ERR_ABRT;
}

static NTSTATUS
CreateListener(PADDRESS_FILE File, BOOLEAN Multipath)
{
    PCONNECTION_ENDPOINT Listener;
    PTCP_PCB Pcb;
    err_t Error;
    NTSTATUS Status;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(File);
    Listener = TCPAllocateConnectionEndpoint(NULL);
    if (!Listener)
        return STATUS_INSUFFICIENT_RESOURCES;
    Pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (!Pcb)
    {
        DereferenceObject(Listener);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    LockObject(Listener);
    WriteULongRelease(&Listener->InitialRto, File->InitialRto);
    Listener->AddressFile = File;
    Listener->SocketContext = Pcb;
    ip_set_option(Pcb, SOF_REUSEADDR);
    Status = BindEndpoint(Listener, &File->Address, File->DualStack);
    if (NT_SUCCESS(Status) && !TCPAuthorizeListen(Listener))
        Status = STATUS_ACCESS_DENIED;
    if (NT_SUCCESS(Status))
    {
        PTCP_PCB Listening;

        /* lwIP rechecks duplicate listeners only for SOF_REUSEADDR, after our bind policy has allowed sharing. */
        if (File->Reuse && !Multipath)
            ip_reset_option(Pcb, SOF_REUSEADDR);
        Listening = tcp_listen_with_backlog_and_err(Pcb, MAXUCHAR, &Error);
        if (Listening)
        {
            ip_set_option(Listening, SOF_REUSEADDR);
            Listener->SocketContext = Listening;
            if (Multipath)
            {
                MpTcpListen(Listening);
                MpTcpSetPolicy(Listening, File->MptcpPolicy, File->MptcpUserspace);
            }
            tcp_arg(Listening, Listener);
            tcp_accept(Listening, File->MptcpJoinOnly ? LibTCPJoinOnly : StreamAccepted);
            ReferenceObject(File);
            ReferenceObject(Listener);
            File->Listener = Listener;
            UnlockObject(Listener);
            return STATUS_SUCCESS;
        }
        Status = TCPTranslateError(Error);
    }
    Listener->SocketContext = NULL;
    Listener->AddressFile = NULL;
    tcp_close(Pcb);
    UnlockObject(Listener);
    DereferenceObject(Listener);
    return Status;
}

static NTSTATUS
AssignChild(PCONNECTION_ENDPOINT Connection, PTCP_PCB Child, PTDI_CONNECTION_INFORMATION Info)
{
    PTCP_PCB Original = Connection->SocketContext;
    IP_ADDRESS Remote;
    NTSTATUS Status;

    ASSERT_TCPIP_OBJECT_LOCKED(Connection);
    ASSERT(LibTCPCoreHeld());
    if (!Original || Original->state != CLOSED || Connection->Closing || !Connection->AddressFile)
        return STATUS_INVALID_CONNECTION;
    if (Info && Info->RemoteAddress && Info->RemoteAddressLength > 0)
    {
        LibIPAddressFromLwip(&Child->remote_ip, &Remote);
        if (Connection->AddressFile->Family == TDI_ADDRESS_TYPE_IP6)
            TCPMapToDualStack(&Remote);
        Status = AddrBuildTransportAddress(&Remote, WH2N(Child->remote_port), Info->RemoteAddress, Info->RemoteAddressLength);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    StreamDetach(Original);
    tcp_close(Original);
    StreamAttach(Connection, Child);
    LibTCPWfpEstablish(Connection, Child, FALSE);
    return STATUS_SUCCESS;
}

static
err_t
InternalPendingAcceptRecvEventHandler(void *arg,
                                      PTCP_PCB pcb,
                                      struct pbuf *p,
                                      const err_t err)
{
    PTCP_PENDING_ACCEPT Pending = arg;

    UNREFERENCED_PARAMETER(pcb);

    if (p)
        return ERR_MEM;

    if (Pending && err == ERR_OK)
        Pending->FinReceived = TRUE;

    return err;
}

static
void
InternalPendingAcceptErrorEventHandler(void *arg, const err_t err)
{
    PTCP_PENDING_ACCEPT Pending = arg;
    PCONNECTION_ENDPOINT Listener;

    UNREFERENCED_PARAMETER(err);

    if (!Pending)
        return;

    Listener = Pending->Listener;
    LockObject(Listener);
    RemoveEntryList(&Pending->Entry);
    UnlockObject(Listener);

    DereferenceObject(Listener);
    ExFreePoolWithTag(Pending, TCP_ACCEPT_TAG);
}

NTSTATUS
LibTCPDeferAcceptLocked(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb)
{
    PTCP_PENDING_ACCEPT Pending;

    ASSERT_TCPIP_OBJECT_LOCKED(Connection);

    Pending = ExAllocatePoolWithTag(NonPagedPool,
                                    sizeof(*Pending),
                                    TCP_ACCEPT_TAG);
    if (!Pending)
        return STATUS_NO_MEMORY;

    Pending->Listener = Connection;
    Pending->SocketContext = pcb;
    Pending->FinReceived = FALSE;
    ReferenceObject(Connection);
    InsertTailList(&Connection->PendingAccepts, &Pending->Entry);

    tcp_arg(pcb, Pending);
    tcp_recv(pcb, InternalPendingAcceptRecvEventHandler);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, InternalPendingAcceptErrorEventHandler);
    tcp_backlog_delayed(pcb);

    return STATUS_PENDING;
}

VOID
StreamRejectPending(PCONNECTION_ENDPOINT Connection)
{
    PTCP_PENDING_ACCEPT Pending;
    PTCP_PCB pcb;
    PLIST_ENTRY Entry;

    while (TRUE)
    {
        LockObject(Connection);
        if (IsListEmpty(&Connection->PendingAccepts))
        {
            UnlockObject(Connection);
            break;
        }

        Entry = RemoveHeadList(&Connection->PendingAccepts);
        Pending = CONTAINING_RECORD(Entry, TCP_PENDING_ACCEPT, Entry);
        pcb = Pending->SocketContext;
        UnlockObject(Connection);

        tcp_arg(pcb, NULL);
        tcp_recv(pcb, NULL);
        tcp_sent(pcb, NULL);
        tcp_err(pcb, NULL);
        tcp_abort(pcb);

        DereferenceObject(Pending->Listener);
        ExFreePoolWithTag(Pending, TCP_ACCEPT_TAG);
    }
}

VOID
StreamDrainAccepts(PCONNECTION_ENDPOINT Listener)
{
    ASSERT(LibTCPCoreHeld());
    LockObject(Listener);
    while (!IsListEmpty(&Listener->ListenRequest) && !IsListEmpty(&Listener->PendingAccepts))
    {
        PLIST_ENTRY Link = RemoveHeadList(&Listener->ListenRequest);
        PSTREAM_REQUEST Request = CONTAINING_RECORD(Link, STREAM_REQUEST, Link);
        PCONNECTION_ENDPOINT Target = Request->Owner;
        PTCP_PENDING_ACCEPT Pending = CONTAINING_RECORD(Listener->PendingAccepts.Flink, TCP_PENDING_ACCEPT, Entry);
        PTCP_PCB Child = Pending->SocketContext;
        NTSTATUS Status;

        LockObject(Target);
        Status = AssignChild(Target, Child, Request->Buffer);
        if (NT_SUCCESS(Status))
        {
            RemoveEntryList(&Pending->Entry);
            tcp_backlog_accepted(Child);
            if (Pending->FinReceived)
                StreamPeerFin(Target, Child);
            DereferenceObject(Pending->Listener);
            ExFreePoolWithTag(Pending, TCP_ACCEPT_TAG);
        }
        UnlockObject(Target);
        StreamFinish(Request, Status, 0);
    }
    UnlockObject(Listener);
}

err_t
StreamAccepted(PVOID Context, PTCP_PCB Child, err_t Error)
{
    PCONNECTION_ENDPOINT Listener = Context;
    NTSTATUS Status;

    ASSERT(LibTCPCoreHeld());
    if (!Listener || !Child || Error != ERR_OK)
        return ERR_VAL;
    LockObject(Listener);
    Status = LibTCPDeferAcceptLocked(Listener, Child);
    UnlockObject(Listener);
    if (Status != STATUS_PENDING)
        return ERR_MEM;
    StreamDrainAccepts(Listener);
    return ERR_OK;
}

/* Acquire the transport listener of an address file, creating it when needed.
 * TcpListenerForAccept reuses whatever listener exists; the bind-time requests
 * enforce the sharing contract the binder asked for. The caller holds the
 * tcpip core lock and the address file lock. */
NTSTATUS
TCPGetListener(PADDRESS_FILE AddressFile, TCP_LISTENER_REQUEST Request, PCONNECTION_ENDPOINT *Result)
{
    PCONNECTION_ENDPOINT Listener;
    NTSTATUS Status;

    ASSERT(LibTCPCoreHeld());
    ASSERT_TCPIP_OBJECT_LOCKED(AddressFile);

    *Result = NULL;
    Listener = AddressFile->Listener;
    if (Listener != NULL)
    {
        if (Request != TcpListenerForAccept &&
            (Request != TcpListenerForSharedBind || !AddressFile->ListenerAllowsReuse))
            return STATUS_SHARING_VIOLATION;
        if (Request != TcpListenerForAccept &&
            !TCPAuthorizeListenForProcess(AddressFile, Listener->WfpEndpointId, PsGetCurrentProcessId()))
            return STATUS_ACCESS_DENIED;
        ReferenceObject(Listener);
        *Result = Listener;
        return STATUS_SUCCESS;
    }

    AddressFile->ListenerAllowsReuse = (Request == TcpListenerForSharedBind);
    Status = CreateListener(AddressFile, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Listener = AddressFile->Listener;
    ASSERT(Listener != NULL);
    ReferenceObject(Listener);
    *Result = Listener;
    return STATUS_SUCCESS;
}

/* AO_OPTION_TCP_START_LISTENER: a kernel client (the WSK subsystem) asks for
 * the listener to exist and be authorized as soon as the address is bound, so
 * bind-time redirection sees the real listener. */
NTSTATUS
TCPStartListenerAtBind(PADDRESS_FILE AddressFile, ULONG Reuse)
{
    PCONNECTION_ENDPOINT Listener;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    LOCK_TCPIP_CORE();
    LockObject(AddressFile);
    Status = TCPGetListener(AddressFile, Reuse ? TcpListenerForSharedBind : TcpListenerForBind, &Listener);
    UnlockObject(AddressFile);
    UNLOCK_TCPIP_CORE();
    if (NT_SUCCESS(Status))
        DereferenceObject(Listener);
    return Status;
}

NTSTATUS
TCPPostListen(PCONNECTION_ENDPOINT Connection, PTDI_REQUEST_KERNEL Parameters,
              PTCP_COMPLETION_ROUTINE Complete, PIRP Irp)
{
    PSTREAM_REQUEST Request;
    PCONNECTION_ENDPOINT Listener = NULL;
    PADDRESS_FILE File;
    NTSTATUS Status = STATUS_INVALID_CONNECTION;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    Request = StreamRequest(Connection, Complete, Irp);
    if (!Request)
        return STATUS_INSUFFICIENT_RESOURCES;
    Request->Buffer = Parameters->ReturnConnectionInformation;
    LOCK_TCPIP_CORE();
    LockObject(Connection);
    File = Connection->AddressFile;
    if (File && !Connection->Closing)
    {
        BOOLEAN Multipath = ReadBooleanAcquire(&Connection->Multipath);

        LockObject(File);
        if (!File->Sharers)
            Status = STATUS_INVALID_CONNECTION;
        else if (!File->Listener)
            Status = CreateListener(File, Multipath);
        else if (MpTcpListenerMatches(File->Listener->SocketContext, Multipath))
            Status = STATUS_SUCCESS;
        if (NT_SUCCESS(Status))
            Listener = File->Listener;
        UnlockObject(File);
    }
    UnlockObject(Connection);
    if (Listener)
    {
        LockObject(Listener);
        Status = StreamQueue(Listener, &Listener->ListenRequest, Request);
        UnlockObject(Listener);
        StreamDrainAccepts(Listener);
    }
    UNLOCK_TCPIP_CORE();
    if (Status != STATUS_PENDING)
        StreamDiscard(Request);
    return Status;
}
