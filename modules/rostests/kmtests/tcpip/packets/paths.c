/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exchange MPTCP packets through the TCP core and the kernel CNG provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <lwip/priv/tcp_priv.h>
#include <lwip/inet_chksum.h>
#include "path_hooks.h"

struct ip_globals ip_data;
const ip_addr_t ip_addr_any = {0};

typedef struct
{
    struct pbuf *Packet;
    ip_addr_t Source;
    ip_addr_t Destination;
} FRAME;

static struct netif Link;
static FRAME Wire[16];
static int RefuseOutput;
static unsigned FailRoutes, RouteErrors, Refuse, FailAllocation;
static unsigned Count, Allocations, Ports, Accepted, Received, Closed;
static struct tcp_pcb *Server, *Client;
static volatile LONG Busy;
static char Bytes[512];

void *MpTestAllocate(size_t Size)
{
    void *Buffer;

    if (FailAllocation && Size == LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf)) + LWIP_MEM_ALIGN_SIZE(7))
    {
        FailAllocation = 0;
        return NULL;
    }
    Buffer = ExAllocatePoolWithTag(NonPagedPool, Size, 'tPMK');

    if (Buffer)
        ++Allocations;
    return Buffer;
}

void *MpTestCalloc(size_t Items, size_t Size)
{
    void *Buffer;

    if (!Items || !Size || Items > MAXSIZE_T / Size)
        return NULL;
    Buffer = MpTestAllocate(Items * Size);
    if (Buffer)
        RtlZeroMemory(Buffer, Items * Size);
    return Buffer;
}

void MpTestFree(void *Buffer)
{
    if (Buffer)
    {
        ASSERT(Allocations);
        --Allocations;
        ExFreePoolWithTag(Buffer, 'tPMK');
    }
}

struct netif *ip4_route(const ip4_addr_t *Address)
{
    if (FailRoutes && ip4_addr4(Address) == 12)
    {
        --FailRoutes;
        ++RouteErrors;
        return NULL;
    }
    return &Link;
}

struct netif *netif_get_by_index(u8_t Index)
{
    return &Link;
}

u8_t ip4_addr_isbroadcast_u32(u32_t Address, const struct netif *Interface)
{
    return 0;
}

void tcp_timer_needed(void)
{
}

static u32_t Clock = 1;

u32_t sys_now(void)
{
    return Clock;
}

int MpTcpCoreHeld(void)
{
    return Busy && KeGetCurrentIrql() == PASSIVE_LEVEL;
}

int MpTcpCanHash(void)
{
    return MpTcpCoreHeld();
}

static unsigned Alternatives;

int MpTcpAlternate(struct tcp_pcb *Owner, unsigned Position, ip_addr_t *Local, u32_t Interface)
{
    if (Alternatives == 3 && Owner == Client && Interface == 42 && Position < 2)
    {
        IP_ADDR4(Local, 192, 0, 2, 11 + Position * 10);
        return 1;
    }
    if (Alternatives == 2 && Owner == Client && Interface == 42 && !Position)
    {
        IP_ADDR4(Local, 192, 0, 2, 11);
        return 1;
    }
    if (!Alternatives || Owner != Server || Position >= 2)
        return 0;
    IP_ADDR4(Local, 192, 0, 2, 12 + Position * 10);
    return 1;
}

int MpTcpSource(struct tcp_pcb *Owner, const ip_addr_t *Remote, ip_addr_t *Local)
{
    if (!Alternatives || Owner != Client)
        return 0;
    IP_ADDR4(Local, 192, 0, 2, ip4_addr4(Remote) - 1);
    return 1;
}

int MpTcpAllowPath(struct tcp_pcb *Owner, struct tcp_pcb *Child)
{
    if (Owner != Client || Owner->local_port == Child->local_port)
        return 0;
    ++Ports;
    return 1;
}

void MpTcpReleasePort(struct tcp_pcb *Child, u16_t Port)
{
    ok(Ports > 0 && Ports <= 3 && Port, "unexpected subflow port release\n");
    --Ports;
}

int MpTcpPromote(struct tcp_pcb *Owner, struct tcp_pcb *Child)
{
    if (Owner == Client)
        Client = Child;
    else if (Owner == Server)
        Server = Child;
    else
        return 0;
    tcp_recv(Child, Owner->recv);
    return 1;
}

err_t ip4_output_if(struct pbuf *Packet, const ip4_addr_t *Source, const ip4_addr_t *Destination,
                    u8_t Ttl, u8_t Tos, u8_t Protocol, struct netif *Interface)
{
    FRAME *Frame;

    if (RefuseOutput || Count >= RTL_NUMBER_OF(Wire))
        return ERR_MEM;
    ok(Interface == &Link && Protocol == IP_PROTO_TCP, "wrong protocol or link\n");
    ok(inet_chksum_pseudo(Packet, IP_PROTO_TCP, Packet->tot_len, Source, Destination) == 0, "bad checksum\n");
    Frame = &Wire[Count];
    Frame->Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Packet);
    if (!Frame->Packet)
        return ERR_MEM;
    Frame->Source = *Source;
    Frame->Destination = *Destination;
    ++Count;
    return ERR_OK;
}

static void
Deliver(unsigned Index)
{
    FRAME Frame = Wire[Index];

    ASSERT(Index < Count);
    --Count;
    RtlMoveMemory(Wire + Index, Wire + Index + 1, (Count - Index) * sizeof(FRAME));
    *ip_current_src_addr() = Frame.Source;
    *ip_current_dest_addr() = Frame.Destination;
    tcp_input(Frame.Packet, &Link);
}

static u8_t *
OptionBytes(unsigned Index, u8_t Subtype, u8_t Size)
{
    struct tcp_hdr *Header;
    MP_OPTION Result;
    u16_t Length;

    u8_t *Options;

    if (Index >= Count)
        return NULL;
    Header = Wire[Index].Packet->payload;
    Length = TCPH_HDRLEN_BYTES(Header) - TCP_HLEN;
    Options = (u8_t *)(Header + 1);
    if (!MpFindOption(Options, Length, NULL, Length, Subtype, &Result) || Result.Size != Size)
        return NULL;
    for (unsigned Offset = 0; Offset + Size <= Length; ++Offset)
        if (RtlEqualMemory(Options + Offset, Result.Bytes, Size))
            return Options + Offset;
    return NULL;
}

static int
Option(unsigned Index, u8_t Subtype, u8_t Size)
{
    return OptionBytes(Index, Subtype, Size) != NULL;
}

static err_t
Receive(void *Context, struct tcp_pcb *Pcb, struct pbuf *Packet, err_t Error)
{
    ok(Pcb == Server && Error == ERR_OK, "wrong endpoint or status\n");
    if (Packet && Refuse)
    {
        --Refuse;
        return ERR_MEM;
    }
    if (!Packet)
        ++Closed;
    else
    {
        Received += pbuf_copy_partial(Packet, Bytes + Received, (u16_t)min(sizeof(Bytes) - Received, Packet->tot_len), 0);
        if (Received == 1)
        {
            MP_SOCKET_INFO Snapshot;

            MpTcpSnapshot(Pcb, &Snapshot);
            ok(Snapshot.Received == 1, "First byte before ACK: %I64u\n", Snapshot.Received);
        }
        tcp_recved(Pcb, Packet->tot_len);
        pbuf_free(Packet);
    }
    return ERR_OK;
}

static err_t
Accept(void *Context, struct tcp_pcb *Pcb, err_t Error)
{
    ++Accepted;
    Server = Pcb;
    tcp_recv(Pcb, Receive);
    return ERR_OK;
}

#define REQUIRE(expr) do { int Passed = !!(expr); ok(Passed, "%s failed\n", #expr); if (!Passed) goto Cleanup; } while (0)

enum
{
    LimitPaths = 9,
    ManagedPaths,
    SignalPaths,
    MappingBurst,
    ReopenWindow,
    ResidualWindow,
    SmallerPath,
    CumulativeFin,
    DaemonPaths,
    DaemonPromote,
    SplitPrimary,
    SplitJoined,
    CorruptJoined,
    CorruptPrimary,
    RetryPrimary,
    RetryJoined,
    CloseJoined,
    CorruptPrefix,
    LostInfinite
};

static void
RecheckFrame(unsigned Index)
{
    FRAME *Frame = &Wire[Index];
    struct tcp_hdr *Header = Frame->Packet->payload;

    Header->chksum = 0;
    Header->chksum = inet_chksum_pseudo(Frame->Packet, IP_PROTO_TCP, Frame->Packet->tot_len, &Frame->Source, &Frame->Destination);
}

static void
CheckSegments(struct tcp_pcb *Target, unsigned Scenario)
{
    static const unsigned Boundaries[] = {0, 3, 5, 7};
    u32_t Start = Target->rcv_nxt;
    u8_t Sequence[8];
    unsigned i;

    REQUIRE(tcp_write(Client, "bcdefgh", 7, TCP_WRITE_FLAG_COPY) == ERR_OK);
    REQUIRE(tcp_output(Client) == ERR_OK && Count == 1 && Option(0, 2, 28));
    REQUIRE(ip_addr_cmp(&Wire[0].Destination, &Target->local_ip));
    REQUIRE(((struct tcp_hdr *)Wire[0].Packet->payload)->dest == lwip_htons(Target->local_port));
    RtlCopyMemory(Sequence, OptionBytes(0, 2, 28) + 12, sizeof(Sequence));
    for (i = 1; i < 3; ++i)
    {
        Wire[i] = Wire[0];
        Wire[i].Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Wire[0].Packet);
        REQUIRE(Wire[i].Packet);
        ++Count;
    }
    for (i = 0; i < 3; ++i)
    {
        struct tcp_hdr *Header = Wire[i].Packet->payload;
        if ((Scenario == RetryPrimary || Scenario == RetryJoined) && i == 2)
            continue;
        unsigned Length = TCPH_HDRLEN_BYTES(Header);
        u8_t *Payload = (u8_t *)Header + Length;
        unsigned Size = Boundaries[i + 1] - Boundaries[i];

        RtlMoveMemory(Payload, Payload + Boundaries[i], Size);
        Header->seqno = lwip_htonl(Start + Boundaries[i]);
        if (i == 1)
            RtlFillMemory(OptionBytes(i, 2, 28), 28, 1);
        if (Scenario == CloseJoined && i == 2)
            TCPH_SET_FLAG(Header, TCP_FIN);
        if (((Scenario == CorruptJoined || Scenario == CorruptPrimary || Scenario == LostInfinite) && i == 2) ||
            (Scenario == CorruptPrefix && !i))
            Payload[1] ^= 1;
        pbuf_realloc(Wire[i].Packet, (u16_t)(Length + Size));
        RecheckFrame(i);
    }
    if (Scenario == SplitPrimary || Scenario == SplitJoined)
    {
        Wire[3] = Wire[0];
        Wire[3].Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Wire[0].Packet);
        REQUIRE(Wire[3].Packet);
        ++Count;
        FailAllocation = 1;
        Deliver(3);
        REQUIRE(!FailAllocation && Received == 1 && Target->rcv_nxt == Start);
        REQUIRE(Count == 4 && Option(3, 2, 12));
        REQUIRE(RtlEqualMemory(OptionBytes(3, 2, 12) + 4, Sequence, sizeof(Sequence)));
        pbuf_free(Wire[--Count].Packet);
    }
    Wire[3] = Wire[1];
    Wire[3].Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Wire[1].Packet);
    REQUIRE(Wire[3].Packet);
    ++Count;
    Deliver(3);
    REQUIRE(Received == 1 && Target->rcv_nxt == Start);
    while (Count > 3)
        pbuf_free(Wire[--Count].Packet);
    for (i = 0; i < 2; ++i)
    {
        unsigned Ack = 2 - i;

        Deliver(0);
        REQUIRE(Received == 1 && Target->rcv_nxt == Start + Boundaries[i + 1]);
        REQUIRE(Count == Ack + 1 && Option(Ack, 2, 12));
        REQUIRE(RtlEqualMemory(OptionBytes(Ack, 2, 12) + 4, Sequence, sizeof(Sequence)));
        pbuf_free(Wire[--Count].Packet);
    }
    if (Scenario == SplitPrimary || Scenario == SplitJoined)
    {
        /* A conflicting repeat must not overwrite the staged mapping. */
        Wire[1] = Wire[0];
        Wire[1].Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Wire[0].Packet);
        REQUIRE(Wire[1].Packet);
        ++Count;
        OptionBytes(1, 2, 28)[26] ^= 1;
        RecheckFrame(1);
        Deliver(1);
        REQUIRE(Received == 1 && Target->rcv_nxt == Start + 5);
        REQUIRE(Count == 2 && Option(1, 2, 12));
        REQUIRE(RtlEqualMemory(OptionBytes(1, 2, 12) + 4, Sequence, sizeof(Sequence)));
        pbuf_free(Wire[--Count].Packet);
    }
    if (Scenario == CorruptPrimary || Scenario == CorruptPrefix || Scenario == LostInfinite)
    {
        struct tcp_hdr *Header;

        Wire[1] = Wire[0];
        Wire[1].Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Wire[0].Packet);
        REQUIRE(Wire[1].Packet);
        ++Count;
        Header = Wire[1].Packet->payload;
        if (Scenario != CorruptPrefix)
            ((u8_t *)Header)[TCPH_HDRLEN_BYTES(Header) + 1] ^= 1;
        RecheckFrame(1);
        Deliver(0);
        REQUIRE(Received == 1 && Target->rcv_nxt == Start + 5);
        REQUIRE(Count >= 2 && Option(1, 6, 12));
        REQUIRE(RtlEqualMemory(OptionBytes(1, 6, 12) + 4, Sequence, sizeof(Sequence)));
        while (Count > 2)
            pbuf_free(Wire[--Count].Packet);
        Deliver(1);
        REQUIRE(!MpTcpEstablished(Client) && Count == 3 && Option(1, 6, 12) && Option(2, 2, 20));
        if (Scenario == LostInfinite)
        {
            /* Drop both fallback signals and retransmit the original segment. */
            while (Count)
                pbuf_free(Wire[--Count].Packet);
            REQUIRE(tcp_rexmit(Client) == ERR_OK && tcp_output(Client) == ERR_OK);
            REQUIRE(Count == 1 && Option(0, 2, 20));
        }
        else
        {
            Deliver(2);
            REQUIRE(!MpTcpEstablished(Server) && Received == 1);
        }
        Deliver(0);
        if (Scenario == CorruptPrefix)
        {
            REQUIRE(Received == 1 && Count == 2);
            REQUIRE(TCPH_FLAGS((struct tcp_hdr *)Wire[1].Packet->payload) & TCP_RST);
            goto Cleanup;
        }
        REQUIRE(Received == 8 && RtlEqualMemory(Bytes, "abcdefgh", 8));
        REQUIRE(Target->rcv_nxt == Start + 7 && Target->rcv_wnd == TCP_WND_MAX(Target));
        /* Flush a delayed ACK, leaving a quick ACK untouched. */
        tcp_fasttmr();
        REQUIRE(Count == (Scenario == LostInfinite ? 1 : 2) && !Option(Count - 1, 2, 12));
        REQUIRE(lwip_ntohl(((struct tcp_hdr *)Wire[Count - 1].Packet->payload)->ackno) == Start + 7);
        Deliver(Count - 1);
        REQUIRE(!Client->unacked);
        goto Cleanup;
    }
    Deliver(0);
    if (Scenario == CorruptJoined)
    {
        REQUIRE(Received == 1 && !Closed && Count == 1 && Option(0, 6, 12));
        REQUIRE(TCPH_FLAGS((struct tcp_hdr *)Wire[0].Packet->payload) & TCP_RST);
        REQUIRE(RtlEqualMemory(OptionBytes(0, 6, 12) + 4, Sequence, sizeof(Sequence)));
        REQUIRE(MpTcpEstablished(Server) && Accepted == 1);
        Client->snd_wnd = TCP_WND_MAX(Client);
        Deliver(0);
        tcp_fasttmr();
        REQUIRE(Count == 1 && Option(0, 2, 28));
        REQUIRE(RtlEqualMemory(OptionBytes(0, 2, 28) + 12, Sequence, sizeof(Sequence)));
        Deliver(0);
        REQUIRE(Received == 8 && RtlEqualMemory(Bytes, "abcdefgh", 8));
        REQUIRE(Count == 1 && Option(0, 2, 12));
        Deliver(0);
        REQUIRE(!MpTcpDeferFin(Client));
    }
    else if (Scenario == CloseJoined)
    {
        REQUIRE(Received == 8 && RtlEqualMemory(Bytes, "abcdefgh", 8));
        REQUIRE(!Closed && MpTcpEstablished(Server) && Accepted == 1);
    }
    else
    {
        REQUIRE(Received == 8 && RtlEqualMemory(Bytes, "abcdefgh", 8));
        REQUIRE(Target->rcv_nxt == Start + 7 && Target->rcv_wnd == TCP_WND_MAX(Target));
        REQUIRE(Count == 1 && Option(0, 2, 12));
        REQUIRE(lwip_ntohl(((struct tcp_hdr *)Wire[0].Packet->payload)->ackno) == Start + 7);
        unsigned Carry = 7;
        for (i = sizeof(Sequence); i && Carry; --i)
        {
            Carry += Sequence[i - 1];
            Sequence[i - 1] = (u8_t)Carry;
            Carry >>= 8;
        }
        REQUIRE(RtlEqualMemory(OptionBytes(0, 2, 12) + 4, Sequence, sizeof(Sequence)));
        Deliver(0);
        REQUIRE(!Client->unacked && !MpTcpDeferFin(Client));
    }
Cleanup:
    return;
}

static void
ExercisePaths(unsigned Scenario)
{
    struct tcp_pcb *Listener = NULL, *Bound = NULL, *Sibling = NULL, *Other = NULL, *Pcb;
    ip_addr_t Local, Remote;
    char Data[256] = {0};
    MP_POLICY *Policy = NULL;
    u16_t Port;

    ASSERT(Busy);
    Accepted = Received = Closed = 0;
    Link.mtu = 1500;
    ip_data.current_input_netif = ip_data.current_netif = &Link;
    IP_ADDR4(&Local, 192, 0, 2, 1);
    IP_ADDR4(&Remote, 192, 0, 2, 2);
    Bound = tcp_new();
    REQUIRE(Bound && tcp_bind(Bound, Scenario >= 3 ? IP_ADDR_ANY : &Remote, 443) == ERR_OK);
    Listener = tcp_listen(Bound);
    REQUIRE(Listener);
    Bound = NULL;
    MpTcpListen(Listener);
    tcp_accept(Listener, Accept);
    Client = tcp_new();
    REQUIRE(Client && MpTcpConnect(Client, Scenario == 8));
    if (Scenario == LimitPaths || Scenario == ManagedPaths || Scenario == SignalPaths || Scenario == DaemonPaths || Scenario == DaemonPromote)
    {
        int Userspace = Scenario == DaemonPaths || Scenario == DaemonPromote;

        Policy = ExAllocatePoolZero(NonPagedPool, sizeof(*Policy), 'lPtM');
        REQUIRE(Policy != NULL);
        KeInitializeSpinLock(&Policy->Lock);
        Policy->References = 1;
        MpInitializeManagers(Policy);
        MpTcpSetPolicy(Listener, Policy, Userspace);
        MpTcpSetPolicy(Client, Policy, Userspace);
    }
    REQUIRE(tcp_bind(Client, &Local, 0) == ERR_OK);
    Port = Client->local_port;
    REQUIRE(tcp_connect(Client, &Remote, 443, NULL) == ERR_OK && Option(0, 0, 4));
    if (Scenario >= SplitPrimary)
    {
        OptionBytes(0, 0, 4)[3] |= 0x80;
        RecheckFrame(0);
    }
    Deliver(0);
    REQUIRE(Option(0, 0, 12));
    Deliver(0);
    REQUIRE(Option(0, 0, 20));
    Deliver(0);
    REQUIRE(Server && Accepted == 1 && MpTcpEstablished(Client) && MpTcpEstablished(Server));
    tcp_nagle_disable(Client);
    REQUIRE(tcp_write(Client, "a", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
    if (Scenario == CumulativeFin)
    {
        MP_SOCKET_INFO Snapshot;
        struct tcp_hdr *Header;
        u32_t Next;

        REQUIRE(tcp_output(Client) == ERR_OK && Count == 1);
        REQUIRE(tcp_shutdown(Client, 0, 1) == ERR_OK && Count == 2);
        Next = Client->snd_nxt;
        Deliver(0);
        Deliver(0);
        REQUIRE(Received == 1 && Closed && Count >= 1);
        Header = Wire[Count - 1].Packet->payload;
        REQUIRE(lwip_ntohl(Header->ackno) == Next);
        Clock += 12;
        Deliver(Count - 1);
        REQUIRE(Client->state == FIN_WAIT_2);
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(Snapshot.Count == 1);
        ok(Snapshot.Paths[0].Rtt == 12000, "RTT with cumulative FIN ACK %lu us\n", (ULONG)Snapshot.Paths[0].Rtt);
        goto Cleanup;
    }
    if (Scenario == LimitPaths)
    {
        MP_SOCKET_INFO Snapshot;
        err_t Result;

        RefuseOutput = 1;
        Result = tcp_output(Client);
        RefuseOutput = 0;
        REQUIRE(Result == ERR_MEM && !Count);
        MpTcpSnapshot(Client, &Snapshot);
        ok(!Snapshot.Paths[0].Traffic.Sent, "failed output counted as sent\n");
    }
    REQUIRE(tcp_output(Client) == ERR_OK && Count == 1);
    Deliver(0);
    REQUIRE(Received == 1);
    {
        MP_SOCKET_INFO Snapshot;

        MpTcpSnapshot(Server, &Snapshot);
        REQUIRE(Snapshot.Established && Snapshot.Count == 1 && Snapshot.Received == 1);
    }
    if (!Count)
        REQUIRE(tcp_send_empty_ack(Server) == ERR_OK);
    REQUIRE(Option(0, 2, 12));
    Clock += 10;
    Deliver(0);
    if (Scenario == LimitPaths)
    {
        MP_SOCKET_INFO Snapshot;

        MpTcpSnapshot(Client, &Snapshot);
        ok(Snapshot.Paths[0].Rtt == 10000, "first RTT %lu us\n", (ULONG)Snapshot.Paths[0].Rtt);
        ok(Snapshot.Paths[0].RttVariance == 5000, "first RTT deviation %lu us\n", (ULONG)Snapshot.Paths[0].RttVariance);
    }
    REQUIRE(tcp_send_empty_ack(Client) == ERR_OK && Option(0, 2, 12));
    Deliver(0);
    if (Scenario == SplitPrimary || Scenario == CorruptPrimary || Scenario == RetryPrimary ||
        Scenario == CorruptPrefix || Scenario == LostInfinite)
    {
        CheckSegments(Server, Scenario);
        goto Cleanup;
    }
    if (Scenario == DaemonPaths || Scenario == DaemonPromote)
    {
        MP_SOCKET_INFO Snapshot;
        MP_COMMAND Request = {0};
        MP_POLICY Foreign = {0};
        unsigned Steps;

        Alternatives = 2;
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(Snapshot.Count == 1);
        Request.Token = Snapshot.Token;
        Request.Policy = &Foreign;
        Request.Command = MpPmAnnounce;
        Request.Local.Id = 47;
        Request.Local.Interface = Request.Local.NtIndex = 42;
        Request.Local.Flags = MP_ENDPOINT_SIGNAL;
        RtlCopyMemory(Request.Local.Address, "\xc0\x00\x02\x0b", 4);
        REQUIRE(!MpTcpManage(&Request) && !Count);
        Request.Policy = Policy;
        REQUIRE(MpTcpManage(&Request) && Count == 1 && Option(0, 3, 16));
        REQUIRE(MpTcpManage(&Request) && Count == 1);
        Deliver(0);
        REQUIRE(Count == 1 && Option(0, 3, 8));
        Deliver(0);
        MpTcpTimer(Server);
        REQUIRE(!Count);
        Request.Command = MpPmRemove;
        REQUIRE(MpTcpManage(&Request) && Count == 1 && Option(0, 4, 4));
        REQUIRE(!MpTcpManage(&Request));
        Deliver(0);
        REQUIRE(!Count);
        Request.Command = MpPmCreate;
        Request.Local.Flags = MP_ENDPOINT_BACKUP;
        RtlCopyMemory(Request.Remote.Address, "\xc0\x00\x02\x02", 4);
        Request.Remote.Port = 443;
        REQUIRE(MpTcpManage(&Request));
        REQUIRE(Count == 1 && Option(0, 1, 12) && (OptionBytes(0, 1, 12)[2] & 1));
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(!Count && Snapshot.Count == 2 && Ports == 1);
        Request.Command = MpPmDestroy;
        Request.Local.Port = Port;
        if (Scenario == DaemonPromote)
        {
            RtlCopyMemory(Request.Local.Address, "\xc0\x00\x02\x01", 4);
            REQUIRE(MpTcpManage(&Request));
            MpTcpSnapshot(Client, &Snapshot);
            REQUIRE(Snapshot.Count == 1 && Snapshot.Paths[0].Id != 1);
            Request.Command = MpPmRemove;
            ok(!MpTcpManage(&Request), "removed the last usable owner\n");
            MpTcpSnapshot(Client, &Snapshot);
            ok(Snapshot.Count == 1, "owner was retired\n");
            goto Cleanup;
        }
        REQUIRE(!MpTcpManage(&Request));
        Request.Local.Port = lwip_ntohs(Snapshot.Paths[1].LocalPort);
        REQUIRE(MpTcpManage(&Request) && !Ports);
        REQUIRE(!MpTcpManage(&Request));
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(!Count && Snapshot.Count == 1);
        Request.Command = MpPmCreate;
        Request.Local.Id = 0;
        Request.Local.Port = 0;
        Request.Local.Interface = Request.Local.NtIndex = 0;
        RtlCopyMemory(Request.Local.Address, "\xc0\x00\x02\x01", 4);
        REQUIRE(MpTcpManage(&Request));
        REQUIRE(Count == 1 && Option(0, 1, 12));
        ok(OptionBytes(0, 1, 12)[2] & 1, "primary address lost backup flag\n");
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        REQUIRE(!Count);
        Request.Local.Interface = Request.Local.NtIndex = 42;
        ok(!MpTcpManage(&Request), "primary address accepted on wrong interface\n");
        goto Cleanup;
    }
    if (Scenario == SignalPaths)
    {
        MP_ENDPOINTS *Table = &Policy->Endpoints;
        MP_SOCKET_INFO Snapshot;

        unsigned Signals = 0, Echoes = 0;

        Alternatives = 3;
        WriteULongRelease(&Policy->Value, 3 | (3 << 8));
        Table->Count = 2;
        for (unsigned i = 0; i < Table->Count; ++i)
        {
            MP_ENDPOINT *Endpoint = &Table->Items[i];

            Endpoint->Id = (u8_t)(51 + i);
            Endpoint->Flags = MP_ENDPOINT_SIGNAL;
            Endpoint->NtIndex = Endpoint->Interface = 42;
            Endpoint->Port = (u16_t)(43111 + i);
            RtlCopyMemory(Endpoint->Address, "\xc0\x00\x02\x0b", 4);
            Endpoint->Address[3] += (u8_t)(i * 10);
        }
        /* The client has a clean DSS boundary now, but need never have one at a timer tick. */
        REQUIRE(tcp_write(Client, "b", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Option(0, 3, 18));
        for (unsigned Step = 0; Count && Step < 16; ++Step)
        {
            u8_t *Signal = OptionBytes(0, 3, 18);

            if (Signal)
            {
                REQUIRE(Signal[3] == 51 + Signals);
                REQUIRE(((Signal[8] << 8) | Signal[9]) == (int)(43111 + Signals));
                ++Signals;
            }
            if (Option(0, 3, 10))
                ++Echoes;
            Deliver(0);
        }
        REQUIRE(!Count && Signals == 2 && Echoes == 2);
        REQUIRE(Received == 2 && Bytes[1] == 'b');
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(Snapshot.Announced == 2);
        MpTcpSnapshot(Server, &Snapshot);
        REQUIRE(Snapshot.Accepted == 2);
        goto Cleanup;
    }
    if (Scenario == ManagedPaths)
    {
        MP_SOCKET_INFO Snapshot;
        ip_addr_t Source;
        unsigned Steps;
        MP_ENDPOINTS *Table = &Policy->Endpoints;

        Alternatives = 2;
        WriteULongRelease(&Policy->Value, 3 | (3 << 8));
        Table->Count = 2;
        Table->Items[0].Id = 37;
        Table->Items[0].Flags = MP_ENDPOINT_SIGNAL;
        RtlCopyMemory(Table->Items[0].Address, "\xc0\x00\x02\x0c", 4);
        Table->Items[1].Id = 73;
        Table->Items[1].Flags = MP_ENDPOINT_SUBFLOW | MP_ENDPOINT_BACKUP | MP_ENDPOINT_FULLMESH;
        Table->Items[1].NtIndex = 42;
        Table->Items[1].Interface = 42;
        RtlCopyMemory(Table->Items[1].Address, "\xc0\x00\x02\x0b", 4);
        MpTcpTimer(Server);
        REQUIRE(Count == 1 && Option(0, 3, 16));
        Deliver(0);
        REQUIRE(Count == 1 && Option(0, 3, 8));
        Deliver(0);
        /* A write can race the first path-manager timer after ADD_ADDR. */
        REQUIRE(tcp_write(Client, "b", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Count >= 2);
        for (Steps = 0; Steps < 2; ++Steps)
        {
            u8_t *Join = OptionBytes(Steps, 1, 12);

            REQUIRE(Join && Join[3] == 73 && (Join[2] & 1));
        }
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(Snapshot.Count == 3 && Accepted == 1 && Ports == 2);
        ok(Snapshot.LocalUsed == 1, "fullmesh counted the same local endpoint twice\n");
        Table->Items[1].Flags &= ~MP_ENDPOINT_BACKUP;
        MpTcpTimer(Client);
        REQUIRE(Count == 2 && Option(0, 5, 3) && Option(1, 5, 3));
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        REQUIRE(!Count);
        Table->Items[1].Flags = MP_ENDPOINT_SUBFLOW;
        MpTcpTimer(Client);
        ok(!Count, "clearing fullmesh started a duplicate pair\n");
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        Table->Count = 1;
        MpTcpTimer(Client);
        IP_ADDR4(&Source, 192, 0, 2, 11);
        MpTcpLinkState(&Source, 0);
        MpTcpLinkState(&Source, 1);
        MpTcpSnapshot(Client, &Snapshot);
        ok(Snapshot.Count == 1, "link up revived a retired endpoint\n");
        Table->Count = 0;
        MpTcpTimer(Server);
        ok(Count == 1 && Option(0, 4, 4), "REMOVE_ADDR got %u packets\n", Count);
        REQUIRE(Count && Option(0, 4, 4));
        REQUIRE(OptionBytes(0, 4, 4)[3] == 37);
        Deliver(0);
        MpTcpSnapshot(Client, &Snapshot);
        ok(!Snapshot.Accepted, "remote endpoint survived REMOVE_ADDR\n");
        goto Cleanup;
    }
    if (Scenario == LimitPaths)
    {
        MP_SOCKET_INFO Snapshot;
        unsigned Steps;

        MpTcpSnapshot(Client, &Snapshot);
        ok(Snapshot.Paths[0].Traffic.Sent == 1 && !Snapshot.Paths[0].Traffic.Retransmits, "first send counted as retransmission\n");
        REQUIRE(ReadAcquire(&Policy->References) == 4);
        Alternatives = 1;
        Policy->Endpoints.Count = 2;
        /* Even a configured address that is offline reserves its endpoint ID. */
        Policy->Endpoints.Items[1].Id = 1;
        Policy->Endpoints.Items[1].Flags = MP_ENDPOINT_SUBFLOW;
        RtlCopyMemory(Policy->Endpoints.Items[1].Address, "\xc0\x00\x02\x63", 4);
        Policy->Endpoints.Items[0].Id = 37;
        Policy->Endpoints.Items[0].Flags = MP_ENDPOINT_SIGNAL;
        RtlCopyMemory(Policy->Endpoints.Items[0].Address, "\xc0\x00\x02\x0c", 4);
        MpTcpTimer(Server);
        MpTcpTimer(Client);
        REQUIRE(!Count && !Ports);
        WriteULongRelease(&Policy->Value, 1 | (1 << 8));
        MpTcpTimer(Server);
        REQUIRE(Count == 1 && Option(0, 3, 16));
        ok(OptionBytes(0, 3, 16)[3] == 37, "endpoint id missing on wire\n");
        Deliver(0);
        REQUIRE(Count == 1 && Option(0, 3, 8));
        Deliver(0);
        MpTcpTimer(Client);
        REQUIRE(Count == 1 && Option(0, 1, 12));
        ok(OptionBytes(0, 1, 12)[3] != 1, "implicit join reused an offline endpoint id\n");
        {
            struct tcp_pcb_listen Native = {0};
            struct tcp_hdr *Header = Wire[0].Packet->payload;
            u16_t Length = TCPH_HDRLEN_BYTES(Header) - TCP_HLEN;
            struct tcp_pcb *Joined;

            Native.state = LISTEN;
            Native.local_port = Listener->local_port;
            MpTcpListen((struct tcp_pcb *)&Native);
            *ip_current_src_addr() = Wire[0].Source;
            *ip_current_dest_addr() = Wire[0].Destination;
            Header->dest = lwip_ntohs(Header->dest);
            Joined = MpTcpJoin(&Native, Header, Length, NULL, Length);
            Header->dest = lwip_htons(Header->dest);
            ok(!Joined, "join crossed a path manager namespace\n");
            if (!Joined)
            {
                Policy->Endpoints.Items[0].Id = 38;
                Header->dest = lwip_ntohs(Header->dest);
                Joined = MpTcpJoin((struct tcp_pcb_listen *)Listener, Header, Length, NULL, Length);
                Header->dest = lwip_htons(Header->dest);
                Policy->Endpoints.Items[0].Id = 37;
                ok(!Joined, "join accepted after endpoint id replacement before timer\n");
            }
            if (Joined)
            {
                tcp_abandon(Joined, 0);
                goto Cleanup;
            }
        }
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        REQUIRE(!Count && Ports == 1 && Accepted == 1);
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(Snapshot.Count == 2 && Snapshot.Accepted == 1);
        MpTcpTimer(Server);
        MpTcpTimer(Client);
        REQUIRE(!Count && Ports == 1);
        WriteULongRelease(&Policy->Value, 0);
        MpTcpSnapshot(Client, &Snapshot);
        REQUIRE(Snapshot.Count == 2);
        goto Cleanup;
    }
    if (Scenario == 8)
    {
        Alternatives = 1;
        MpTcpTimer(Server);
        REQUIRE(Count == 1 && Option(0, 3, 16));
        Deliver(0);
        REQUIRE(Count == 1 && Option(0, 3, 8));
        Deliver(0);
        MpTcpTimer(Client);
        REQUIRE(Count == 1 && Option(0, 1, 12) && Ports == 1);
        REQUIRE(ip_addr_cmp(&Wire[0].Source, &Local) && ip_addr_cmp(&Wire[0].Destination, &Remote));
        goto Cleanup;
    }
    if (Scenario == 7)
    {
        Alternatives = 1;
        MpTcpTimer(Server);
        REQUIRE(Count == 1 && Option(0, 3, 16));
        /* Keep a primary mapping unacknowledged throughout the join. */
        REQUIRE(tcp_write(Server, "z", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(tcp_output(Server) == ERR_OK && Count == 2 && Option(1, 2, 26));
        Deliver(0);
        REQUIRE(Count == 2 && Option(1, 3, 8));
        Deliver(1);
        MpTcpTimer(Client);
        REQUIRE(Count == 2 && Option(1, 1, 12));
        Deliver(1);
        REQUIRE(Count == 2 && Option(1, 1, 16));
        Deliver(1);
        REQUIRE(Count == 2 && Option(1, 1, 24));
        Deliver(1);
        REQUIRE(Count == 2 && Accepted == 1);
        Deliver(1);
        REQUIRE(Count == 1 && Server->unacked && MpTcpPaired(Server));
        goto Cleanup;
    }
    if (Scenario == 5 || Scenario == 6)
    {
        struct tcp_hdr *Header;
        u8_t *Dss;
        u32_t Next = Server->rcv_nxt;

        REQUIRE(tcp_write(Client, "b", 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(tcp_output(Client) == ERR_OK && Count == 1 && Option(0, 2, 26));
        Header = Wire[0].Packet->payload;
        Dss = OptionBytes(0, 2, 26);
        REQUIRE(Dss && Dss[25] == 1);
        /* The last data byte and DATA_FIN share a mapping, without TCP FIN. */
        Dss[3] |= 0x10;
        Dss[25] = 2;
        Header->chksum = 0;
        Header->chksum = inet_chksum_pseudo(Wire[0].Packet, IP_PROTO_TCP, Wire[0].Packet->tot_len, &Local, &Remote);
        Refuse = Scenario == 6;
        Deliver(0);
        if (Scenario == 6)
        {
            REQUIRE(Server->refused_data && !Closed && Received == 1);
            REQUIRE(tcp_process_refused_data(Server) == ERR_OK && !Server->refused_data);
        }
        REQUIRE(Received == 2 && RtlEqualMemory(Bytes, "ab", 2));
        REQUIRE(Closed == 1 && Server->rcv_nxt == Next + 1 && Server->state == ESTABLISHED);
        REQUIRE(Server->rcv_wnd == TCP_WND_MAX(Server));
        REQUIRE(Count && Option(Count - 1, 2, 12));
        goto Cleanup;
    }
    if (Scenario == 2)
    {
        struct tcp_hdr *Header;
        u32_t Next = Server->rcv_nxt;

        REQUIRE(tcp_shutdown(Client, 0, 1) == ERR_OK);
        REQUIRE(Count == 1 && Option(0, 2, 26));
        Header = Wire[0].Packet->payload;
        TCPH_UNSET_FLAG(Header, TCP_FIN);
        Header->chksum = 0;
        Header->chksum = inet_chksum_pseudo(Wire[0].Packet, IP_PROTO_TCP, Wire[0].Packet->tot_len, &Local, &Remote);
        Wire[1] = Wire[0];
        Wire[1].Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Wire[0].Packet);
        REQUIRE(Wire[1].Packet);
        ++Count;
        Deliver(0);
        REQUIRE(Closed == 1 && Received == 1 && Server->rcv_nxt == Next);
        REQUIRE(Count == 2 && Option(1, 2, 12));
        Deliver(0);
        REQUIRE(Closed == 1 && Count == 2 && Option(1, 2, 12));
        while (Count)
            pbuf_free(Wire[--Count].Packet);
        REQUIRE(tcp_send_empty_ack(Client) == ERR_OK && Count == 1 && Option(0, 2, 12));
        Header = Wire[0].Packet->payload;
        TCPH_SET_FLAG(Header, TCP_FIN);
        Header->seqno = lwip_htonl(Next);
        Header->chksum = 0;
        Header->chksum = inet_chksum_pseudo(Wire[0].Packet, IP_PROTO_TCP, Wire[0].Packet->tot_len, &Local, &Remote);
        Deliver(0);
        REQUIRE(Closed == 1 && Server->rcv_nxt == Next + 1 && Server->state == CLOSE_WAIT);
        REQUIRE(Server->rcv_wnd == TCP_WND_MAX(Server));
        while (Count)
            pbuf_free(Wire[--Count].Packet);
        REQUIRE(tcp_close(Server) == ERR_OK);
        REQUIRE(Count == 1 && (TCPH_FLAGS((struct tcp_hdr *)Wire[0].Packet->payload) & (TCP_FIN | TCP_RST)) == TCP_FIN);
        goto Cleanup;
    }
    tcp_fasttmr();
    REQUIRE(Count == 1 && Option(0, 1, 12));
    Deliver(0);
    REQUIRE(Count == 1 && Option(0, 1, 16));
    Deliver(0);
    REQUIRE(Count == 1 && Option(0, 1, 24));
    Deliver(0);
    REQUIRE(Count == 1 && Accepted == 1);
    Deliver(0);
    for (Pcb = tcp_active_pcbs; Pcb; Pcb = Pcb->next)
    {
        if (Pcb != Client && Pcb->remote_port == 443)
            Sibling = Pcb;
        if (Pcb != Server && Pcb->local_port == 443)
            Other = Pcb;
    }
    REQUIRE(Sibling && Other && Sibling->local_port != Port && Sibling->local_port == Other->remote_port);
    if (Scenario == SplitJoined || Scenario == CorruptJoined || Scenario == RetryJoined || Scenario == CloseJoined)
    {
        Client->snd_wnd = 0;
        CheckSegments(Other, Scenario);
        goto Cleanup;
    }
    if (Scenario == MappingBurst)
    {
        tcp_nagle_enable(Client);
        tcp_nagle_enable(Sibling);
        for (unsigned i = 0; i < 4; ++i)
            REQUIRE(tcp_write(Client, &"bcde"[i], 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
        ok(Count == 4 && !Client->unsent && !Sibling->unsent, "only %u mappings left before ACK\n", Count);
        ok(!tcp_nagle_disabled(Client) && !tcp_nagle_disabled(Sibling), "socket Nagle setting changed\n");
        goto Cleanup;
    }
    if (Scenario == SmallerPath)
    {
        Client->snd_wnd = sizeof(Data);
        Sibling->cwnd = 0;
        REQUIRE(tcp_write(Client, Data, 128, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Count == 1);
        Sibling->cwnd = 128;
        Sibling->mss = 128;
        REQUIRE(tcp_write(Client, Data, sizeof(Data), TCP_WRITE_FLAG_COPY) == ERR_OK);
        Deliver(0);
        REQUIRE(Count && Option(Count - 1, 2, 12));
        Client->cwnd = 0;
        Deliver(Count - 1);
        ok(Count && Sibling->unacked, "pending mapping stuck on smaller path\n");
        goto Cleanup;
    }
    if (Scenario == ResidualWindow)
    {
        Client->snd_wnd = sizeof(Data);
        Sibling->cwnd = 0;
        REQUIRE(tcp_write(Client, Data, 240, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Count == 1);
        REQUIRE(tcp_write(Client, Data, sizeof(Data), TCP_WRITE_FLAG_COPY) == ERR_OK);
        Deliver(0);
        REQUIRE(Count && Option(Count - 1, 2, 12));
        Deliver(Count - 1);
        ok(Count == 1 && Option(0, 2, 26), "split one write into %u mappings for residual window\n", Count);
        goto Cleanup;
    }
    if (Scenario == ReopenWindow)
    {
        Client->snd_wnd = 1;
        Sibling->cwnd = 0;
        for (unsigned i = 0; i < 4; ++i)
            REQUIRE(tcp_write(Client, &"bcde"[i], 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Count == 1 && Option(0, 2, 26));
        Deliver(0);
        REQUIRE(Count == 1 && Option(0, 2, 12));
        Deliver(0);
        REQUIRE(Client->snd_wnd >= 3 && Client->cwnd >= 3);
        ok(Count == 3 && !Client->unsent, "only %u mappings sent after window update\n", Count);
        goto Cleanup;
    }
    if (Scenario == 4)
    {
        unsigned Steps;

        Alternatives = 1;
        FailRoutes = 3;
        for (Steps = 0; Steps < 64; ++Steps)
        {
            unsigned Packets;

            tcp_fasttmr();
            for (Packets = 0; Count && Packets < 16; ++Packets)
                Deliver(0);
            REQUIRE(!Count && !tcp_bound_pcbs);
            if (Ports == 3)
                break;
        }
        REQUIRE(RouteErrors == 3);
        REQUIRE(Ports == 3 && Accepted == 1 && MpTcpEstablished(Client));
        goto Cleanup;
    }
    if (Scenario == 3)
    {
        struct tcp_pcb *InitialClient = Client, *InitialServer = Server;
        ip_addr_t LiveLocal, LiveRemote;
        unsigned Steps, Pairs = 0;
        u32_t Mask = 0;

        Alternatives = 1;
        tcp_fasttmr();
        REQUIRE(Count == 1 && Option(0, 3, 16));
        {
            struct tcp_hdr *Header;

            Wire[1] = Wire[0];
            Wire[1].Packet = pbuf_clone(PBUF_RAW, PBUF_RAM, Wire[0].Packet);
            REQUIRE(Wire[1].Packet);
            ++Count;
            Header = Wire[1].Packet->payload;
            REQUIRE(Option(1, 3, 16));
            OptionBytes(1, 3, 16)[15] ^= 1;
            Header->chksum = 0;
            Header->chksum = inet_chksum_pseudo(Wire[1].Packet, IP_PROTO_TCP, Wire[1].Packet->tot_len, &Remote, &Local);
            Deliver(1);
            tcp_fasttmr();
            REQUIRE(Count == 1 && Ports == 1);
        }
        for (Steps = 0; Steps < 3; ++Steps)
        {
            unsigned Packets;
            for (Packets = 0; Count && Packets < 16; ++Packets)
                Deliver(0);
            REQUIRE(!Count);
            tcp_fasttmr();
        }
        REQUIRE(!Count && Ports == 3 && Accepted == 1);
        for (Pcb = tcp_active_pcbs; Pcb; Pcb = Pcb->next)
        {
            REQUIRE(Pcb->state == ESTABLISHED && MpTcpEstablished(Pcb));
            if (Pcb->remote_port == 443)
            {
                REQUIRE(ip4_addr4(&Pcb->local_ip) + 1 == ip4_addr4(&Pcb->remote_ip));
                ++Pairs;
            }
        }
        REQUIRE(Pairs == 4);
        for (Steps = 0; Steps < 4; ++Steps)
            REQUIRE(tcp_write(Client, &"bcde"[Steps], 1, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Count == 4);
        for (Steps = 0; Steps < 4; ++Steps)
        {
            REQUIRE(Option(Steps, 2, 26));
            Mask |= 1U << (ip4_addr4(&Wire[Steps].Source) / 10);
        }
        REQUIRE(Mask == 7);
        /* Lose the two packets on the disconnected NIC, retaining both live paths. */
        for (Steps = Count; Steps; --Steps)
        {
            unsigned Index = Steps - 1;

            if (ip_addr_cmp(&Wire[Index].Source, &Local))
            {
                pbuf_free(Wire[Index].Packet);
                --Count;
                RtlMoveMemory(Wire + Index, Wire + Index + 1, (Count - Index) * sizeof(FRAME));
            }
        }
        REQUIRE(Count == 2);
        MpTcpLinkState(&Local, 0);
        MpTcpLinkState(&Remote, 0);
        tcp_netif_ip_addr_changed(&Local, NULL);
        tcp_netif_ip_addr_changed(&Remote, NULL);
        REQUIRE(Client != InitialClient && Server != InitialServer);
        tcp_fasttmr();
        tcp_fasttmr();
        REQUIRE(Ports == 2 && Accepted == 1);
        REQUIRE(!ip_addr_cmp(&Client->local_ip, &Local) && !ip_addr_cmp(&Server->local_ip, &Remote));
        REQUIRE(ip_addr_cmp(MpTcpAddress(Client, 0), &Local) && ip_addr_cmp(MpTcpAddress(Client, 1), &Remote));
        REQUIRE(MpTcpPort(Client, 0) == Port && MpTcpPort(Server, 1) == Port);
        for (Steps = 0; Count && Steps < 32; ++Steps)
            Deliver(0);
        REQUIRE(!Count && Received == 5 && RtlEqualMemory(Bytes, "abcde", 5));
        REQUIRE(!MpTcpDeferFin(Client));
        LiveLocal = Client->local_ip;
        LiveRemote = Client->remote_ip;
        MpTcpLinkState(&LiveLocal, 0);
        MpTcpLinkState(&LiveRemote, 0);
        tcp_fasttmr();
        tcp_fasttmr();
        REQUIRE(Ports == 1 && !ip_addr_cmp(&Client->local_ip, &LiveLocal));
        REQUIRE(ip_addr_cmp(MpTcpAddress(Server, 0), &Remote) && ip_addr_cmp(MpTcpAddress(Server, 1), &Local));
        REQUIRE(MpTcpEstablished(Client) && MpTcpEstablished(Server) && Accepted == 1);
        REQUIRE(tcp_write(Client, "fg", 2, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Count == 1 && ip_addr_cmp(&Wire[0].Source, &Client->local_ip));
        for (Steps = 0; Count && Steps < 16; ++Steps)
            Deliver(0);
        REQUIRE(!Count && Received == 7 && RtlEqualMemory(Bytes, "abcdefg", 7));
        REQUIRE(!MpTcpDeferFin(Client));
        goto Cleanup;
    }
    REQUIRE(tcp_write(Client, "bcdef", 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    REQUIRE(tcp_write(Client, "ghijk", 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
    REQUIRE(Count == 2 && Option(0, 2, 26) && Option(1, 2, 26));
    REQUIRE(((struct tcp_hdr *)Wire[0].Packet->payload)->src != ((struct tcp_hdr *)Wire[1].Packet->payload)->src);
    Deliver(1);
    REQUIRE(Received == 1 && Count == 2);
    Deliver(1);
    Client->nrtx = 1;
    tcp_fasttmr();
    REQUIRE(Count == 2 && Option(1, 2, 26));
    {
        MP_SOCKET_INFO Snapshot;

        MpTcpSnapshot(Client, &Snapshot);
        ok(Snapshot.Retransmitted == 5 && Snapshot.Retransmits == 1, "wrong MPTCP reinjection totals\n");
        ok(!Snapshot.Paths[1].Traffic.Retransmitted, "reinjection repeated a TCP sequence\n");
    }
    Deliver(1);
    REQUIRE(Received == 11 && RtlEqualMemory(Bytes, "abcdefghijk", 11));
    Deliver(0);
    REQUIRE(Received == 11 && Count == 2);
    ok(Other->rcv_wnd == TCP_WND_MAX(Other), "joined window %u\n", (unsigned)Other->rcv_wnd);
    ok(Server->rcv_wnd == TCP_WND_MAX(Server), "original window %u\n", (unsigned)Server->rcv_wnd);
    Deliver(0);
    Deliver(0);
    REQUIRE(!Count && !Client->unacked && !Sibling->unacked);
    if (!Scenario)
        Sibling->snd_wnd = 32;
    else
    {
        tcpwnd_size_t Window = Sibling->snd_wnd;

        Sibling->snd_wnd = 0;
        REQUIRE(tcp_write(Client, "lmnop", 5, TCP_WRITE_FLAG_COPY) == ERR_OK);
        REQUIRE(Count == 1 && Option(0, 2, 26));
        REQUIRE(((struct tcp_hdr *)Wire[0].Packet->payload)->src == lwip_htons(Port));
        pbuf_free(Wire[--Count].Packet);
        Sibling->snd_wnd = Window;
        Client->nrtx = Server->nrtx = TCP_MAXRTX;
        tcp_slowtmr();
        REQUIRE(Client == Sibling && Server == Other && Accepted == 1);
        REQUIRE(MpTcpPort(Client, 0) == Port && MpTcpPort(Server, 1) == Port);
        REQUIRE(MpTcpPort(Client, 1) == 443 && MpTcpPort(Server, 0) == 443);
        REQUIRE(MpTcpEstablished(Client) && MpTcpEstablished(Server) && Ports == 1);
        tcp_fasttmr();
        REQUIRE(Count == 1 && Option(0, 2, 26));
        REQUIRE(((struct tcp_hdr *)Wire[0].Packet->payload)->src == lwip_htons(Sibling->local_port));
        Deliver(0);
        REQUIRE(Received == 16 && RtlEqualMemory(Bytes, "abcdefghijklmnop", 16));
        if (!Count)
            REQUIRE(tcp_send_empty_ack(Server) == ERR_OK);
        REQUIRE(Count == 1 && Option(0, 2, 12));
        Deliver(0);
        REQUIRE(!Count && !Client->unacked && !MpTcpDeferFin(Client));
        REQUIRE(Server->rcv_wnd == TCP_WND_MAX(Server));
    }
    Client->snd_wnd = 32;
    REQUIRE(tcp_write(Client, Data, sizeof(Data), TCP_WRITE_FLAG_COPY) == ERR_OK);
    ok(Count != 0, "no progress with a short receive window\n");
Cleanup:
    if (Bound)
        tcp_abandon(Bound, 0);
    if (!Sibling && Client && Client->state == CLOSED)
        tcp_abandon(Client, 0);
    while (tcp_active_pcbs)
        tcp_abandon(tcp_active_pcbs, 0);
    while (tcp_tw_pcbs)
        tcp_abandon(tcp_tw_pcbs, 0);
    if (Listener)
        tcp_close(Listener);
    /* PCB removal can flush a delayed ACK. */
    while (Count)
        pbuf_free(Wire[--Count].Packet);
    Alternatives = FailRoutes = RouteErrors = Refuse = FailAllocation = 0;
    Client = Server = NULL;
    ok(!tcp_bound_pcbs && !tcp_listen_pcbs.pcbs && !Ports, "leaked PCB or port\n");
    if (Policy)
    {
        ok(ReadAcquire(&Policy->References) == 1, "path policy still held after close\n");
        MpPolicyRelease(Policy);
    }
    ok(!Allocations, "%u live allocations\n", Allocations);
}

void
TestMptcpPackets(void)
{
    if (InterlockedCompareExchange(&Busy, 1, 0))
    {
        ok(FALSE, "packet fixture is in use\n");
        return;
    }
    ExercisePaths(0);
    ExercisePaths(1);
    ExercisePaths(2);
    ExercisePaths(3);
    ExercisePaths(4);
    ExercisePaths(5);
    ExercisePaths(6);
    ExercisePaths(7);
    ExercisePaths(8);
    ExercisePaths(LimitPaths);
    ExercisePaths(ManagedPaths);
    ExercisePaths(SignalPaths);
    ExercisePaths(SplitPrimary);
    ExercisePaths(SplitJoined);
    ExercisePaths(CorruptJoined);
    ExercisePaths(CorruptPrimary);
    ExercisePaths(RetryPrimary);
    ExercisePaths(RetryJoined);
    ExercisePaths(CloseJoined);
    ExercisePaths(CorruptPrefix);
    ExercisePaths(MappingBurst);
    ExercisePaths(ReopenWindow);
    ExercisePaths(ResidualWindow);
    ExercisePaths(SmallerPath);
    ExercisePaths(LostInfinite);
    ExercisePaths(CumulativeFin);
    ExercisePaths(DaemonPaths);
    ExercisePaths(DaemonPromote);
    InterlockedExchange(&Busy, 0);
}
