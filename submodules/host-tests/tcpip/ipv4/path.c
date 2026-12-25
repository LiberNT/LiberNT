/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise IPv4 path lifetime and per-interface TCP MTU changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <stddef.h>
#include "../../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

#define ARRAYSIZE RTL_NUMBER_OF
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define STATUS_BUFFER_TOO_SMALL (-10)
#define STATUS_BUFFER_OVERFLOW (-11)
#define IGMPIsJoined(i, a) FALSE
#define LibTCPPathMtuExceeded(...) abort()
#define BuildRawIpPacket(...) STATUS_INVALID_PARAMETER
#define IPSendDatagram(...) abort()
#undef IPv4Checksum
#define IPv4Checksum(...) 0
#define ICMP_CODE_DU_FRAG_DF_SET 4
#define ICMP_TYPE_DEST_UNREACH 3
#define ICMP_TYPE_TIME_EXCEEDED 11
#define ICMP_CODE_TE_TTL 0
typedef struct { UCHAR Type, Code; USHORT Checksum; } *PICMP_HEADER;
typedef struct { UCHAR Protocol, TTL; } ADDRESS_FILE;

typedef struct
{
    ULONG Index;
    UCHAR Source[16], Destination[16], NextHop[16];
    ULONG PathMtu, LastReachable;
    BOOLEAN IsReachable;
    UCHAR Reserved[3];
    ULONGLONG LinkSpeed;
} IP_PATH_ROW, *PIP_PATH_ROW;

typedef struct
{
    ULONG NumEntries, Reserved;
    IP_PATH_ROW Rows[1];
} IP_PATH_TABLE, *PIP_PATH_TABLE;

static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    ASSERT(Entry != Head);
    RemoveEntryList(Entry);
    return Entry;
}

static BOOLEAN Removing;
VOID PmtuFlushInterface(PIP_INTERFACE Interface);

static VOID ReleaseOwner(PIP_INTERFACE Interface)
{
    IPDereferenceInterface(Interface);
    if (Removing && !References)
    {
        Interface->Registered = FALSE;
        PmtuFlushInterface(Interface);
    }
}

static VOID (*BeforeLock)(VOID);

static VOID AcquirePathLock(PKSPIN_LOCK Lock, KIRQL *Previous)
{
    VOID (*Callback)(VOID) = BeforeLock;

    if (Callback)
    {
        BeforeLock = NULL;
        Callback();
    }
    TcpipAcquireSpinLock(Lock, Previous);
}

#undef TcpipAcquireSpinLock
#define TcpipAcquireSpinLock AcquirePathLock
#define IPDereferenceInterface ReleaseOwner
#include "pmtu.c"
#undef IPDereferenceInterface

static IP_INTERFACE TimedLink = {.Registered = TRUE, .MTU = 1500, .PathMtuDiscoveryTimeout = 600000};

static ULONGLONG TimedId;
static NEIGHBOR_CACHE_ENTRY TimedHop = {.Interface = &TimedLink};

static VOID LowerBeforeLock(VOID)
{
    TestClock++;
    BOOLEAN Changed = PmtuLower(&TimedHop, DH2N(0xcb007109), 1120, TimedId);

    HOST_CHECK(Changed);
}

static VOID ConfirmBeforeLock(VOID)
{
    TestClock++;
    PathConfirmV4(DH2N(0xcb007109), TimedId);
}

static void CheckClock(void)
{
    IP_PATH_TABLE Table;
    ULONG Length, Mtu;
    NTSTATUS Status;

    AddrInitIPv4(&TimedHop.Address, DH2N(0xc0000201));
    TimedId = PathTouch(&TimedLink, DH2N(0xc000020b), DH2N(0xcb007109), TimedHop.Address.Address.IPv4Address);
    BeforeLock = LowerBeforeLock;
    Mtu = PmtuQuery(&TimedHop, DH2N(0xcb007109));
    HOST_CHECK(!BeforeLock && Mtu == 1120);
    BeforeLock = ConfirmBeforeLock;
    Status = PathQuery(&Table, sizeof(Table), &Length);
    HOST_CHECK(!BeforeLock && NT_SUCCESS(Status) && Table.NumEntries == 1);
    HOST_CHECK(Table.Rows[0].LastReachable == 0);
    PathFlush();
    HOST_CHECK(!Allocations);
}

static void CheckRundown(void)
{
    IP_INTERFACE Local = {0}, Adapter = {0};
    IP_NTE Nte = {0};
    ULONG Address = DH2N(0xc0000201);
    IP_PATH_TABLE Table;
    NTSTATUS Status;
    ULONG Length;

    Loopback = &Local;
    Adapter.Registered = TRUE;
    Adapter.Index = 2;
    Adapter.MTU = 1500;
    AddrInitIPv4(&Adapter.Unicast, Address);
    Nte.Interface = &Adapter;
    Nte.Unicast = Adapter.Unicast;
    Nte.DadState = IpDadStatePreferred;
    InitializeListHead(&NetTableListHead);
    InsertTailList(&NetTableListHead, &Nte.ListEntry);
    Fail = TRUE;
    PathTouch(Loopback, Address, Address, Address);
    HOST_CHECK(!References && !Allocations);
    Fail = FALSE;
    PathTouch(Loopback, Address, Address, Address);
    PathTouch(Loopback, Address, Address, Address);
    Status = PathQuery(&Table, sizeof(Table), &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Table.NumEntries == 1);
    HOST_CHECK(Table.Rows[0].Index == Adapter.Index && Table.Rows[0].PathMtu == Adapter.MTU);
    HOST_CHECK(!References && Allocations == 1);
    PmtuFlushInterface(&Adapter);
    Removing = TRUE;
    PathTouch(Loopback, Address, Address, Address);
    HOST_CHECK(!Adapter.Registered && !References);
    HOST_CHECK(!Allocations);
    Status = PathQuery(&Table, sizeof(Table), &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && !Table.NumEntries);
    PathFlush();
    Removing = FALSE;
    Loopback = NULL;
    InitializeListHead(&NetTableListHead);
}


#include <lwip/priv/tcp_priv.h>
typedef struct tcp_pcb *PTCP_PCB;
struct tcp_pcb *tcp_active_pcbs;
static unsigned Retransmits;
#define tcp_rexmit_rto_prepare(p) ((void)0)
static u16_t SplitSize;
#define tcp_split_unsent_seg(p, n) (SplitSize = (n), ERR_MEM)
#define tcp_output(p) (++Retransmits)
#define tcpip_callback_wait(f, m) (f(m), 0)
#define LibTCPCoreHeld() 1
#undef LibTCPPathMtuExceeded
#include "path-mtu.c"

static void CheckFlows(void)
{
    IP_INTERFACE Links[2] = {0};
    IP_NTE Addresses[2] = {0};
    struct tcp_pcb Sockets[2] = {0};
    struct tcp_seg Segment = {0};
    struct tcp_hdr Header = {0};
    IP_ADDRESS Zero = {0};
    ULONG Remote = DH2N(0xcb007109);
    NTSTATUS Status = RouterStartup();

    HOST_CHECK(NT_SUCCESS(Status));
    AddrInitIPv4(&Zero, 0);
    for (UINT i = 0; i < 2; i++)
    {
        PTCP_PCB Pcb = &Sockets[i];
        BOOLEAN Added;

        Links[i].Registered = TRUE;
        Links[i].Index = i + 1;
        Links[i].MTU = i ? 1500 : 1280;
        Links[i].PathMtuDiscoveryTimeout = 600000;
        AddrInitIPv4(&Links[i].Unicast, DH2N(0xc000020b + i));
        Addresses[i].Unicast = Links[i].Unicast;
        Addresses[i].Interface = &Links[i];
        Addresses[i].DadState = IpDadStatePreferred;
        InsertTailList(&NetTableListHead, &Addresses[i].ListEntry);
        Hops[i].Interface = &Links[i];
        Hops[i].RefCount = 1;
        AddrInitIPv4(&Hops[i].Address, DH2N(0xc0000201 + i));
        Added = RouterAddRoute(&Zero, &Zero, &Hops[i], 1);
        HOST_CHECK(Added);
        ip4_addr_set_u32(ip_2_ip4(&Pcb->local_ip), Links[i].Unicast.Address.IPv4Address);
        ip4_addr_set_u32(ip_2_ip4(&Pcb->remote_ip), Remote);
        Pcb->local_port = 49152 + i;
        Pcb->remote_port = 443;
        Pcb->lastack = 10;
        Pcb->snd_nxt = 100;
        Pcb->base_mss = 1460;
        Pcb->mss = 536;
        Pcb->next = tcp_active_pcbs;
        tcp_active_pcbs = Pcb;
    }
    union { IP_PATH_TABLE Table; UCHAR Bytes[sizeof(IP_PATH_TABLE) + sizeof(IP_PATH_ROW)]; } Result;
    IP_PATH_ROW Rows[2] = {0};
    ULONG Length;

    ULONGLONG Paths[2];
    for (UINT i = 0; i < 2; i++)
        Paths[i] = PathTouch(&Links[i], Links[i].Unicast.Address.IPv4Address, Remote, Hops[i].Address.Address.IPv4Address);
    TestClock = 10000000;
    struct pbuf Packet = {.path_id = Paths[0]};
    LibTCPConfirmV4(&Sockets[0], &Packet);
    Status = PathQuery(&Result.Table, sizeof(Result), &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Result.Table.NumEntries == 2);
    memcpy(Rows, Result.Bytes + FIELD_OFFSET(IP_PATH_TABLE, Rows), sizeof(Rows));
    HOST_CHECK(Rows[0].Index != Rows[1].Index);
    for (unsigned i = 0; i < 2; ++i)
        HOST_CHECK((Rows[i].Index == 1 && !Rows[i].LastReachable) || (Rows[i].Index == 2 && Rows[i].LastReachable == 1000));
    PmtuFlushInterface(&Links[0]);
    ULONGLONG Replacement = PathTouch(&Links[0], Links[0].Unicast.Address.IPv4Address, Remote, Hops[0].Address.Address.IPv4Address);
    TestClock += 10000000;
    LibTCPConfirmV4(&Sockets[0], &Packet);
    Status = PathQuery(&Result.Table, sizeof(Result), &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Result.Table.NumEntries == 2);
    memcpy(Rows, Result.Bytes + FIELD_OFFSET(IP_PATH_TABLE, Rows), sizeof(Rows));
    HOST_CHECK(Rows[0].LastReachable == 2000 && Rows[1].LastReachable == 2000);
    HOST_CHECK(Replacement && Replacement != Packet.path_id);
    Packet.path_id = Replacement;
    StreamSyncMtu(&Sockets[0]);
    StreamSyncMtu(&Sockets[1]);
    struct netif Netif = {0};

    Netif.mtu = 9000;
    HOST_CHECK(LibIP4PathMtu(&Sockets[0], &Netif) == 1280);
    HOST_CHECK(LibIP4PathMtu(&Sockets[1], &Netif) == 1500);
    HOST_CHECK(Sockets[0].mss == 1240);
    HOST_CHECK(Sockets[1].mss == 1460);
    LibTCPPathMtuExceeded(&Links[0], Links[0].Unicast.Address.IPv4Address, Remote, 49152, 443, 100, 800);
    HOST_CHECK(Retransmits == 0);
    Segment.p = &Packet;
    Header.seqno = lwip_htonl(10);
    Segment.tcphdr = &Header;
    Segment.len = 1070;
    TCPH_HDRLEN_SET(&Header, 15);
    Sockets[0].unsent = &Segment;
    LibTCPPathMtuExceeded(&Links[0], Links[0].Unicast.Address.IPv4Address, Remote, 49152, 443, 10, 1120);
    HOST_CHECK(Retransmits == 1);
    HOST_CHECK(SplitSize == 1040);
    HOST_CHECK(Sockets[0].unsent == &Segment);
    HOST_CHECK(Sockets[0].mss == 1080);
    HOST_CHECK(Sockets[1].mss == 1460);
    StreamSyncMtu(&Sockets[0]);
    HOST_CHECK(Sockets[0].mss == 1080);
    Links[0].WeakHostSend = TRUE;
    RemoveEntryList(&Addresses[0].ListEntry);
    HOST_CHECK(!StreamRoute(&Sockets[0]));
    HOST_CHECK(LibIP4PathMtu(&Sockets[1], &Netif) == 1500);
    HOST_CHECK(!References);
    PathFlush();
    RouterShutdown();
    HOST_CHECK(!Allocations);
    tcp_active_pcbs = NULL;
    InitializeListHead(&NetTableListHead);
}

static void CheckGateways(void)
{
    IP_INTERFACE Link = {.Index = 3, .MTU = 1500, .Registered = TRUE, .PathMtuDiscoveryTimeout = 600000};
    IP_NTE Address = {.Interface = &Link, .DadState = IpDadStatePreferred};
    IP_ADDRESS Zero = {0};
    struct tcp_pcb Sockets[2] = {0};
    struct netif Netif = {0};
    PNEIGHBOR_CACHE_ENTRY Paths[2] = {0};
    ULONG Remote = DH2N(0xcb007109), Source = DH2N(0xc000020b);
    union { IP_PATH_TABLE Table; UCHAR Bytes[sizeof(IP_PATH_TABLE) + sizeof(IP_PATH_ROW)]; } Result;
    ULONG Length;
    NTSTATUS Status = RouterStartup();

    HOST_CHECK(NT_SUCCESS(Status));
    AddrInitIPv4(&Zero, 0);
    AddrInitIPv4(&Link.Unicast, Source);
    Address.Unicast = Link.Unicast;
    InsertTailList(&NetTableListHead, &Address.ListEntry);
    Netif.mtu = Link.MTU;
    for (UINT i = 0; i < 2; i++)
    {
        PTCP_PCB Pcb = &Sockets[i];
        BOOLEAN Added;

        Hops[i].Interface = &Link;
        Hops[i].RefCount = 1;
        AddrInitIPv4(&Hops[i].Address, DH2N(0xc0000201 + i));
        Added = RouterAddRoute(&Zero, &Zero, &Hops[i], 1);
        HOST_CHECK(Added);
        ip4_addr_set_u32(ip_2_ip4(&Pcb->local_ip), Source);
        ip4_addr_set_u32(ip_2_ip4(&Pcb->remote_ip), Remote);
        Pcb->remote_port = 443;
        Pcb->mss = 1460;
        Pcb->lastack = 10;
        Pcb->snd_nxt = 100;
        Pcb->next = tcp_active_pcbs;
        tcp_active_pcbs = Pcb;
    }
    for (unsigned Port = 49152; Port < 49216 && !Paths[1]; ++Port)
    {
        unsigned i = Paths[0] != NULL;
        PNEIGHBOR_CACHE_ENTRY Hop;

        Sockets[i].local_port = (USHORT)Port;
        Hop = StreamRoute(&Sockets[i]);
        if (!Hop)
            break;
        if (Hop == Paths[0])
            NBDereferenceNeighbor(Hop);
        else
            Paths[i] = Hop;
    }
    HOST_CHECK(Paths[0] && Paths[1] && Paths[0] != Paths[1]);
    if (Paths[0] && Paths[1])
    {
        ULONG First = Paths[0]->Address.Address.IPv4Address;
        ULONG Second = Paths[1]->Address.Address.IPv4Address;

        struct pbuf Packets[2] = {0};
        struct tcp_hdr Headers[2] = {0};
        struct tcp_seg Segments[2] = {0};

        for (unsigned i = 0; i < 2; ++i)
        {
            Packets[i].path_id = PathTouch(&Link, Source, Remote, Paths[i]->Address.Address.IPv4Address);
            Headers[i].seqno = lwip_htonl(10);
            TCPH_HDRLEN_SET(&Headers[i], 5);
            Segments[i].tcphdr = &Headers[i];
            Segments[i].len = 90;
            Segments[i].p = &Packets[i];
            Sockets[i].unacked = &Segments[i];
        }
        HOST_CHECK(Packets[0].path_id && Packets[1].path_id && Packets[0].path_id != Packets[1].path_id);
        HOST_CHECK(PathTouch(&Link, Source, Remote, Second) == Packets[1].path_id);
        Retransmits = 0;
        LibTCPPathMtuExceeded(&Link, Source, Remote, Sockets[0].local_port, 443, 10, 1120);
        HOST_CHECK(Retransmits == 1);
        HOST_CHECK(Sockets[0].mss == 1080);
        HOST_CHECK(Sockets[1].mss == 1460);
        HOST_CHECK(LibIP4PathMtu(&Sockets[0], &Netif) == 1120);
        HOST_CHECK(LibIP4PathMtu(&Sockets[1], &Netif) == 1500);
        LibTCPPathMtuExceeded(&Link, Source, Remote, Sockets[1].local_port, 443, 20, 1360);
        HOST_CHECK(Sockets[0].mss == 1080 && Sockets[1].mss == 1320);
        HOST_CHECK(LibIP4PathMtu(&Sockets[1], &Netif) == 1360);
        Status = PathQuery(&Result.Table, sizeof(Result), &Length);
        HOST_CHECK(Status == STATUS_SUCCESS && Result.Table.NumEntries == 2);
        PathUnreachable(&Link, First);
        Status = PathQuery(&Result.Table, sizeof(Result), &Length);
        HOST_CHECK(Status == STATUS_SUCCESS && Result.Table.NumEntries == 1);
        HOST_CHECK(LibIP4PathMtu(&Sockets[0], &Netif) == 1500);
        HOST_CHECK(LibIP4PathMtu(&Sockets[1], &Netif) == 1360);
        StreamSyncMtu(&Sockets[0]);
        HOST_CHECK(Sockets[0].mss == 1460 && Sockets[1].mss == 1320);
        Status = RouterRemoveRoute(&Link, &Zero, &Zero, &Paths[0]->Address);
        HOST_CHECK(NT_SUCCESS(Status));
        LibTCPPathMtuExceeded(&Link, Source, Remote, Sockets[0].local_port, 443, 10, 800);
        HOST_CHECK(LibIP4PathMtu(&Sockets[0], &Netif) == 1360);
        HOST_CHECK(LibIP4PathMtu(&Sockets[1], &Netif) == 1360);
        HOST_CHECK(Retransmits == 2);
        Sockets[0].unacked = NULL;
        Sockets[0].unsent = &Segments[0];
        Sockets[0].persist_backoff = 2;
        Segments[0].len = 1400;
        SplitSize = 0;
        StreamSyncMtu(&Sockets[0]);
        HOST_CHECK(Sockets[0].mss == 1320 && Sockets[0].base_mss == 1460);
        HOST_CHECK(SplitSize == 1320 && !Sockets[0].persist_backoff);
        HOST_CHECK(Retransmits == 3 && Sockets[0].unsent == &Segments[0]);
        HOST_CHECK(Sockets[1].mss == 1320 && Sockets[1].unacked == &Segments[1]);
    }
    for (unsigned i = 0; i < 2; ++i)
        if (Paths[i])
            NBDereferenceNeighbor(Paths[i]);
    PathFlush();
    RouterShutdown();
    HOST_CHECK(!References && !Allocations);
    tcp_active_pcbs = NULL;
    InitializeListHead(&NetTableListHead);
}

int main(void)
{
    PmtuStartup();
    CheckClock();
    CheckRundown();
    CheckFlows();
    CheckGateways();
    return HOST_CHECK_DONE();
}
