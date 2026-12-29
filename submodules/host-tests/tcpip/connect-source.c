/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed TCP connect leaves no source address behind for the next one
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <lwip/priv/tcp_priv.h>

#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)
#define CHECK(x) do { Checks++; if (!(x)) { Failures++; printf("%s, line %d: %s\n", Case, Line, #x); } } while (0)
#define VOID void
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define MAXULONG UINT32_MAX
#define STATUS_SUCCESS 0
#define STATUS_PENDING 259
/* Values from the Windows SDK ntstatus.h */
#define STATUS_ACCESS_DENIED            ((NTSTATUS)0xC0000022L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_INVALID_CONNECTION       ((NTSTATUS)0xC0000140L)
#define STATUS_INVALID_ADDRESS          ((NTSTATUS)0xC0000141L)
#define STATUS_INVALID_DEVICE_STATE     ((NTSTATUS)0xC0000184L)
#define STATUS_ADDRESS_ALREADY_EXISTS   ((NTSTATUS)0xC000020AL)
#define STATUS_NETWORK_UNREACHABLE      ((NTSTATUS)0xC000023CL)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define WH2N(n) ((USHORT)__builtin_bswap16(n))
#define WN2H(n) ((USHORT)__builtin_bswap16(n))
#define IP_ADDRESS_V4 4
#define IP_ADDRESS_V6 6
#define ReadBooleanAcquire(p) (*(p))
#define LibTCPCoreHeld() 1
#define ASSERT_TCPIP_OBJECT_LOCKED(o) ASSERT((o)->Locked)
#define LockObject(o) do { ASSERT(!(o)->Locked); (o)->Locked = 1; } while (0)
#define UnlockObject(o) do { ASSERT((o)->Locked); (o)->Locked = 0; } while (0)
#define IsListEmpty(p) (!*(p))
#define TCPTranslateError(e) ((e) == ERR_RTE ? STATUS_NETWORK_UNREACHABLE : STATUS_INVALID_CONNECTION)
#define RouteFlowKey(s, p, l, r) 0
#define NBDereferenceNeighbor(n) ((void)(n))
#define TCPUnmapFromDualStack(a) FALSE
#define TCPAddressFileAcceptsMapped(f) FALSE
#define TCPAllocatePortForAddress(a, p) (p)
#define TCPAuthorizeConnect(c, l, r, p, q) (!Denied)
#define MpTcpConnect(p, pinned) TRUE
#define MpTcpSetPolicy(p, policy, u) ((void)(policy), (void)(u))
#define MpTcpAddress(p, r) ((r) ? &(p)->remote_ip : &(p)->local_ip)

typedef void *PVOID;
typedef int NTSTATUS, BOOLEAN;
typedef uint32_t ULONG, UINT;
typedef uint16_t USHORT;
typedef struct tcp_pcb *PTCP_PCB;
typedef int MP_POLICY;
typedef struct { int Type; union { ULONG IPv4Address; } Address; } IP_ADDRESS, *PIP_ADDRESS;
typedef struct { ULONG Source; } IP_INTERFACE, *PIP_INTERFACE;
typedef struct { PIP_INTERFACE Interface; IP_ADDRESS Address; } NEIGHBOR_CACHE_ENTRY, *PNEIGHBOR_CACHE_ENTRY;
typedef struct { IP_ADDRESS Address; USHORT Port; BOOLEAN DualStack, MptcpUserspace; MP_POLICY *MptcpPolicy; int Locked; } ADDRESS_FILE, *PADDRESS_FILE;
typedef struct { NTSTATUS Status; } STREAM_REQUEST, *PSTREAM_REQUEST;
typedef struct { PTCP_PCB SocketContext; PADDRESS_FILE AddressFile; PSTREAM_REQUEST ConnectRequest; BOOLEAN Closing, Multipath; int Locked; } CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;

#define NETWORK(n) PP_HTONL(LWIP_MAKEU32(192, 0, 2, 16 * (n)))
#define SOURCE(n) (NETWORK(n) | PP_HTONL(1))
#define PEER(n) (NETWORK(n) | PP_HTONL(2))
#define ANY 0

const ip_addr_t ip_addr_any_type = IPADDR_ANY_TYPE_INIT;
static unsigned Checks, Failures;
static const char *Case;
static BOOLEAN Denied;
static err_t ConnectError;
static tcp_connected_fn Connected;
static IP_INTERFACE Interfaces[2] = {{SOURCE(0)}, {SOURCE(1)}};
static NEIGHBOR_CACHE_ENTRY Neighbors[2] = {{&Interfaces[0], {0}}, {&Interfaces[1], {0}}};

static BOOLEAN AddrIsUnspecified(PIP_ADDRESS Address)
{
    return Address->Address.IPv4Address == ANY;
}

static PNEIGHBOR_CACHE_ENTRY RouteIPv4(PIP_ADDRESS Remote, PIP_INTERFACE Interface, ULONG Flow)
{
    for (unsigned i = 0; i < LWIP_ARRAYSIZE(Interfaces); i++)
        if (Remote->Address.IPv4Address == PEER(i))
            return &Neighbors[i];
    return NULL;
}

static BOOLEAN GetInterfaceSourceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Remote, PIP_ADDRESS Hop, PIP_ADDRESS Source)
{
    *Source = (IP_ADDRESS){IP_ADDRESS_V4, {Interface->Source}};
    return TRUE;
}

static VOID LibIPAddressToLwip(PIP_ADDRESS Address, ip_addr_t *Result)
{
    if (Address->Type == IP_ADDRESS_V6)
        ip_addr_set_any(1, Result);
    else
        ip_addr_set_ip4_u32_val(*Result, Address->Address.IPv4Address);
}

static VOID LibIPAddressFromLwip(const ip_addr_t *Address, PIP_ADDRESS Result)
{
    ASSERT(IP_IS_V4(Address));
    *Result = (IP_ADDRESS){IP_ADDRESS_V4, {ip4_addr_get_u32(ip_2_ip4(Address))}};
}

static NTSTATUS StreamQueue(PCONNECTION_ENDPOINT Connection, PSTREAM_REQUEST *Queue, PSTREAM_REQUEST Request)
{
    *Queue = Request;
    return STATUS_PENDING;
}

static VOID StreamFlush(PSTREAM_REQUEST *Queue, NTSTATUS Status)
{
    if (*Queue)
        (*Queue)->Status = Status;
    *Queue = NULL;
}

static VOID LibTCPWfpEstablish(PCONNECTION_ENDPOINT Connection, PTCP_PCB Pcb, BOOLEAN Outbound)
{
    ASSERT(Connection->Locked && Outbound);
}

err_t tcp_bind(struct tcp_pcb *Pcb, const ip_addr_t *Address, u16_t Port)
{
    ASSERT(Pcb->state == CLOSED && !Pcb->local_port);
    ip_addr_copy(Pcb->local_ip, *Address);
    Pcb->local_port = Port;
    return ERR_OK;
}

err_t tcp_connect(struct tcp_pcb *Pcb, const ip_addr_t *Address, u16_t Port, tcp_connected_fn Routine)
{
    ASSERT(Pcb->state == CLOSED && Pcb->local_port);
    ip_addr_copy(Pcb->remote_ip, *Address);
    if (ConnectError != ERR_OK)
        return ConnectError;
    Connected = Routine;
    Pcb->state = SYN_SENT;
    return ERR_OK;
}

static err_t StreamConnected(PVOID Context, PTCP_PCB Pcb, err_t Error);
#include "connect-source.h"

static NTSTATUS Start(PCONNECTION_ENDPOINT Connection, ULONG Peer)
{
    static STREAM_REQUEST Request;
    IP_ADDRESS Remote = {IP_ADDRESS_V4, {Peer}};
    NTSTATUS Status;

    Request.Status = STATUS_PENDING;
    LockObject(Connection);
    Status = StartConnect(Connection, &Remote, WH2N(80), &Request);
    UnlockObject(Connection);
    ASSERT(!Connection->AddressFile->Locked);
    return Status == STATUS_PENDING ? Request.Status : Status;
}

static BOOLEAN Sends(PCONNECTION_ENDPOINT Connection, ULONG Source)
{
    PTCP_PCB Pcb = Connection->SocketContext;

    return Pcb->state == SYN_SENT && IP_IS_V4(&Pcb->local_ip) &&
           ip4_addr_get_u32(ip_2_ip4(&Pcb->local_ip)) == Source && Pcb->local_port == 5000;
}

enum { Refused, Unroutable, Blocked, LocalError };

static VOID Run(const char *Name, int Line, int Type, ULONG Bound, BOOLEAN DualStack, int Failure)
{
    static const NTSTATUS Expected[] = {STATUS_PENDING, STATUS_NETWORK_UNREACHABLE, STATUS_ACCESS_DENIED, STATUS_NETWORK_UNREACHABLE};
    ADDRESS_FILE File = {.Address = {Type, {Bound}}, .Port = WH2N(5000), .DualStack = DualStack};
    struct tcp_pcb Pcbs[2] = {{0}};
    CONNECTION_ENDPOINT Connection = {.SocketContext = &Pcbs[0], .AddressFile = &File};

    Case = Name;
    Denied = Failure == Blocked;
    ConnectError = Failure == LocalError ? ERR_RTE : ERR_OK;
    CHECK(Start(&Connection, Failure == Unroutable ? PP_HTONL(LWIP_MAKEU32(198, 51, 100, 1)) : PEER(0)) == Expected[Failure]);
    if (Failure == Refused)
    {
        CHECK(Sends(&Connection, Bound ? Bound : SOURCE(0)));
        StreamFlush(&Connection.ConnectRequest, STATUS_INVALID_CONNECTION);
    }
    CHECK(File.Address.Type == Type && File.Address.Address.IPv4Address == Bound);

    /* AFD opens a new connection for every attempt; the peer's refusal has freed the old control block */
    Connection = (CONNECTION_ENDPOINT){.SocketContext = &Pcbs[1], .AddressFile = &File};
    Denied = FALSE;
    ConnectError = ERR_OK;
    CHECK(Start(&Connection, PEER(1)) == STATUS_PENDING);
    CHECK(Sends(&Connection, Bound ? Bound : SOURCE(1)));
    CHECK(File.Address.Type == Type && File.Address.Address.IPv4Address == Bound);

    /* The address stays known after the connection has ended */
    CHECK(Connected && Connected(&Connection, Connection.SocketContext, ERR_OK) == ERR_OK);
    CHECK(!Connection.ConnectRequest && !Connection.Locked && !File.Locked);
    CHECK(File.Address.Type == Type);
    CHECK(File.Address.Address.IPv4Address == (Type == IP_ADDRESS_V6 ? ANY : Bound ? Bound : SOURCE(1)));
}

int main(void)
{
    Run("refused", __LINE__, IP_ADDRESS_V4, ANY, FALSE, Refused);
    Run("no route", __LINE__, IP_ADDRESS_V4, ANY, FALSE, Unroutable);
    Run("blocked by the filter", __LINE__, IP_ADDRESS_V4, ANY, FALSE, Blocked);
    Run("failed in lwIP", __LINE__, IP_ADDRESS_V4, ANY, FALSE, LocalError);
    Run("bound address", __LINE__, IP_ADDRESS_V4, SOURCE(0), FALSE, Refused);
    Run("dual stack bound to the mapped wildcard address", __LINE__, IP_ADDRESS_V4, ANY, TRUE, Refused);
    Run("dual stack", __LINE__, IP_ADDRESS_V6, ANY, TRUE, Refused);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
