/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed TCP connect leaves no source address behind for the next one
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "drivers/network/tcpip/ip/stream/handshake.c"
#include <hostrt.h>

#define CHECK(x) HOST_CHECK_MSG(x, "%s: %s", Case, #x)

#define NETWORK(n) PP_HTONL(LWIP_MAKEU32(192, 0, 2, 16 * (n)))
#define SOURCE(n) (NETWORK(n) | PP_HTONL(1))
#define PEER(n) (NETWORK(n) | PP_HTONL(2))
#define ELSEWHERE PP_HTONL(LWIP_MAKEU32(198, 51, 100, 1))
#define ANY 0

const ip_addr_t ip_addr_any_type = IPADDR_ANY_TYPE_INIT;
static const char *Case;
static BOOLEAN Denied;
static err_t ConnectError;
static NTSTATUS Completed;
static tcp_connected_fn Connected;
static IP_INTERFACE Interfaces[2];
static NEIGHBOR_CACHE_ENTRY Neighbors[2] = {{.Interface = &Interfaces[0]}, {.Interface = &Interfaces[1]}};

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }
BOOLEAN TCPUnmapFromDualStack(PIP_ADDRESS Address) { return FALSE; }
BOOLEAN AddrIsUnspecified(PIP_ADDRESS Address) { return Address->Address.IPv4Address == ANY; }
ULONG RouteFlowKey(ULONG Source, UCHAR Protocol, USHORT SourcePort, USHORT DestinationPort) { return 0; }
VOID NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY Neighbor) { }
BOOLEAN WfpShimAuthorizeConnection(const WFP_SHIM_FLOW *Flow) { return !Denied; }
NTSTATUS TCPTranslateError(const INT8 Error) { return Error == ERR_RTE ? STATUS_NETWORK_UNREACHABLE : STATUS_SUCCESS; }
const ip_addr_t *MpTcpAddress(const struct tcp_pcb *Pcb, int Remote) { return Remote ? &Pcb->remote_ip : &Pcb->local_ip; }

PNEIGHBOR_CACHE_ENTRY RouteIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Interface, ULONG Flow)
{
    for (unsigned i = 0; i < RTL_NUMBER_OF(Neighbors); i++)
        if (Destination->Address.IPv4Address == PEER(i))
            return &Neighbors[i];
    return NULL;
}

BOOLEAN GetInterfaceSourceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Destination, PIP_ADDRESS NextHop, PIP_ADDRESS Source)
{
    Source->Type = IP_ADDRESS_V4;
    Source->Address.IPv4Address = Interface == &Interfaces[0] ? SOURCE(0) : SOURCE(1);
    return TRUE;
}

void LibIPAddressToLwip(const IP_ADDRESS *Address, ip_addr_t *Result)
{
    if (Address->Type == IP_ADDRESS_V6)
        ip_addr_set_any(1, Result);
    else
        ip_addr_set_ip4_u32_val(*Result, Address->Address.IPv4Address);
}

void LibIPAddressFromLwip(const ip_addr_t *Address, PIP_ADDRESS Result)
{
    HOST_CHECK(IP_IS_V4(Address));
    Result->Type = IP_ADDRESS_V4;
    Result->Address.IPv4Address = ip4_addr_get_u32(ip_2_ip4(Address));
}

NTSTATUS StreamQueue(PCONNECTION_ENDPOINT Owner, PLIST_ENTRY Queue, PSTREAM_REQUEST Request)
{
    InsertTailList(Queue, &Request->Link);
    return STATUS_PENDING;
}

VOID StreamFlush(PLIST_ENTRY Queue, NTSTATUS Status)
{
    while (!IsListEmpty(Queue))
    {
        RemoveHeadList(Queue);
        Completed = Status;
    }
}

VOID LibTCPWfpEstablish(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb, BOOLEAN Outbound)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Connection->Resource) && Outbound);
}

err_t tcp_bind(struct tcp_pcb *Pcb, const ip_addr_t *Address, u16_t Port)
{
    HOST_CHECK(Pcb->state == CLOSED && !Pcb->local_port);
    ip_addr_copy(Pcb->local_ip, *Address);
    Pcb->local_port = Port;
    return ERR_OK;
}

err_t tcp_connect(struct tcp_pcb *Pcb, const ip_addr_t *Address, u16_t Port, tcp_connected_fn Routine)
{
    HOST_CHECK(Pcb->state == CLOSED && Pcb->local_port);
    ip_addr_copy(Pcb->remote_ip, *Address);
    if (ConnectError != ERR_OK)
        return ConnectError;
    Connected = Routine;
    Pcb->state = SYN_SENT;
    return ERR_OK;
}

static VOID Open(PCONNECTION_ENDPOINT Connection, PADDRESS_FILE File, PTCP_PCB Pcb)
{
    RtlZeroMemory(Connection, sizeof(*Connection));
    Connection->RefCount = 1;
    Connection->SocketContext = Pcb;
    Connection->AddressFile = File;
    ExInitializeResourceLite(&Connection->Resource);
    InitializeListHead(&Connection->ConnectRequest);
}

static NTSTATUS Start(PCONNECTION_ENDPOINT Connection, ULONG Peer)
{
    static STREAM_REQUEST Request;
    IP_ADDRESS Remote = {.Type = IP_ADDRESS_V4, .Address.IPv4Address = Peer};
    NTSTATUS Status;

    Completed = STATUS_PENDING;
    LockObject(Connection);
    Status = StartConnect(Connection, &Remote, WH2N(80), &Request);
    UnlockObject(Connection);
    HOST_CHECK(!Connection->AddressFile->Resource.ActiveCount && Connection->AddressFile->RefCount == 1);
    return Status == STATUS_PENDING ? Completed : Status;
}

static BOOLEAN Sends(PCONNECTION_ENDPOINT Connection, ULONG Source)
{
    PTCP_PCB Pcb = Connection->SocketContext;

    return Pcb->state == SYN_SENT && IP_IS_V4(&Pcb->local_ip) &&
           ip4_addr_get_u32(ip_2_ip4(&Pcb->local_ip)) == Source && Pcb->local_port == 5000;
}

enum { Refused, Unroutable, Blocked, LocalError };

static VOID Run(const char *Name, UCHAR Type, ULONG Bound, BOOLEAN DualStack, int Failure)
{
    static const NTSTATUS Expected[] = {STATUS_PENDING, STATUS_NETWORK_UNREACHABLE, STATUS_ACCESS_DENIED, STATUS_NETWORK_UNREACHABLE};
    ADDRESS_FILE File = {.RefCount = 1, .Address.Type = Type, .Address.Address.IPv4Address = Bound, .Port = WH2N(5000), .DualStack = DualStack};
    struct tcp_pcb Pcbs[2] = {{0}};
    CONNECTION_ENDPOINT Connection;

    Case = Name;
    ExInitializeResourceLite(&File.Resource);
    Open(&Connection, &File, &Pcbs[0]);
    Denied = Failure == Blocked;
    ConnectError = Failure == LocalError ? ERR_RTE : ERR_OK;
    CHECK(Start(&Connection, Failure == Unroutable ? ELSEWHERE : PEER(0)) == Expected[Failure]);
    if (Failure == Refused)
    {
        CHECK(Sends(&Connection, Bound ? Bound : SOURCE(0)));
        StreamFlush(&Connection.ConnectRequest, STATUS_CONNECTION_REFUSED);
    }
    CHECK(File.Address.Type == Type && File.Address.Address.IPv4Address == Bound);

    /* AFD opens a new connection for every attempt; the peer's refusal has freed the old control block */
    Open(&Connection, &File, &Pcbs[1]);
    Denied = FALSE;
    ConnectError = ERR_OK;
    Connected = NULL;
    CHECK(Start(&Connection, PEER(1)) == STATUS_PENDING);
    CHECK(Sends(&Connection, Bound ? Bound : SOURCE(1)));
    CHECK(File.Address.Type == Type && File.Address.Address.IPv4Address == Bound);

    /* The address stays known after the connection has ended */
    CHECK(Connected && Connected(&Connection, Connection.SocketContext, ERR_OK) == ERR_OK);
    CHECK(Completed == STATUS_SUCCESS && IsListEmpty(&Connection.ConnectRequest));
    CHECK(!Connection.Resource.ActiveCount && !File.Resource.ActiveCount);
    CHECK(File.Address.Type == Type);
    CHECK(File.Address.Address.IPv4Address == (Type == IP_ADDRESS_V6 ? ANY : Bound ? Bound : SOURCE(1)));
}

int main(void)
{
    Run("refused", IP_ADDRESS_V4, ANY, FALSE, Refused);
    Run("no route", IP_ADDRESS_V4, ANY, FALSE, Unroutable);
    Run("blocked by the filter", IP_ADDRESS_V4, ANY, FALSE, Blocked);
    Run("failed in lwIP", IP_ADDRESS_V4, ANY, FALSE, LocalError);
    Run("bound address", IP_ADDRESS_V4, SOURCE(0), FALSE, Refused);
    Run("dual stack bound to the mapped wildcard address", IP_ADDRESS_V4, ANY, TRUE, Refused);
    Run("dual stack", IP_ADDRESS_V6, ANY, TRUE, Refused);
    return HOST_CHECK_DONE();
}
