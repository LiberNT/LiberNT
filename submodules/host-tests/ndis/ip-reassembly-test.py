# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Receive and forward IPv4 datagrams that arrive in fragments, up to the TCP connection of lwIP
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# Stands in for arch/cc.h of the driver
ARCH = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int KEVENT, KSPIN_LOCK, KSEMAPHORE;
typedef void *PVOID;
typedef struct { void *Flink, *Blink; } LIST_ENTRY;
#define BYTE_ORDER LITTLE_ENDIAN
#define LWIP_PLATFORM_DIAG(x) ((void)0)
#define LWIP_PLATFORM_ASSERT(x) (printf("  assertion: %s\n", x), fflush(stdout), abort())
#define PACK_STRUCT_STRUCT
#define PACK_STRUCT_BEGIN _Pragma("pack(push, 1)")
#define PACK_STRUCT_END _Pragma("pack(pop)")
#define SYS_ARCH_DECL_PROTECT(l) int l = 0
#define SYS_ARCH_PROTECT(l) ((void)(l))
#define SYS_ARCH_UNPROTECT(l) ((void)(l))
'''

# Stands in for precomp.h of the driver: an NDIS packet is a buffer in one or two pieces
PRECOMP = r'''
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NTAPI
#define TRUE 1
#define FALSE 0
#define MAXUINT 0xFFFFFFFFu
#define ANYSIZE_ARRAY 1
#define ASSERT(x) ((x) ? (void)0 : (printf("  assertion: %s\n", #x), fflush(stdout), abort()))
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define PAGED_CODE() ((void)0)
#define TI_DbgPrint(...) ((void)0)
#define DISPLAY_IP_PACKET(p) ((void)0)
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define WH2N(w) ((((w) & 0xFF00) >> 8) | (((w) & 0x00FF) << 8))
#define WN2H WH2N
#define DH2N(d) __builtin_bswap32(d)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define NDIS_STATUS_SUCCESS 0
#define NDIS_STATUS_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_BUFFER_SIZE ((NTSTATUS)0xC0000206)
enum { NonPagedPool, PACKET_BUFFER_TAG, DATAGRAM_FRAGMENT_TAG, NotificationEvent, Executive, KernelMode };
typedef void VOID, *PVOID, *PKDPC, *HANDLE;
typedef char *PCHAR;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN, KIRQL, *PKIRQL;
typedef unsigned short USHORT;
typedef unsigned int UINT, *PUINT, ULONG;
typedef int INT, LONG, NTSTATUS, NDIS_STATUS, KSPIN_LOCK, *PKSPIN_LOCK, FAST_MUTEX, EX_RUNDOWN_REF, KEVENT, WFP_SHIM_TAG, NPAGED_LOOKASIDE_LIST, NDIS_BUFFER, *PNDIS_BUFFER;
typedef unsigned long long ULONGLONG, ULONG64;
typedef long long LONG64;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef union { long long QuadPart; } LARGE_INTEGER;
typedef struct { PCHAR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { PVOID ProtocolReserved[8]; PUCHAR Data, Rest; UINT Size, First; } NDIS_PACKET, *PNDIS_PACKET;
typedef struct NEIGHBOR_CACHE_ENTRY *PNEIGHBOR_CACHE_ENTRY;
#include <ip.h>
struct NEIGHBOR_CACHE_ENTRY { PIP_INTERFACE Interface; IP_ADDRESS Address; int State; };
#include <checksum.h>
#include <receive.h>
#include <transmit.h>

/* All memory is counted */
extern int Blocks;
static inline PVOID ExAllocatePoolWithTag(int Pool, SIZE_T Size, int Tag) { Blocks++; return malloc(Size); }
static inline void ExFreePoolWithTag(PVOID p, int Tag) { Blocks--; free(p); }
#define ExAllocateFromNPagedLookasideList(l) ExAllocatePoolWithTag(0, 4096, 0)
#define ExFreeToNPagedLookasideList(l, p) ExFreePoolWithTag(p, 0)
static inline void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static inline BOOLEAN IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static inline void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static inline PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
static inline void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
static inline LONG64 InterlockedExchangeAdd64(volatile LONG64 *p, LONG64 n) { LONG64 o = *p; *p += n; return o; }
static inline LONG64 InterlockedCompareExchange64(volatile LONG64 *p, LONG64 n, LONG64 c) { LONG64 o = *p; if (o == c) *p = n; return o; }
#define TcpipInitializeSpinLock(l) (*(l) = 0)
#define TcpipAcquireSpinLock(l, i) (*(i) = 0)
#define TcpipReleaseSpinLock(l, i) ((void)(i))
#define TcpipAcquireSpinLockAtDpcLevel(l) ((void)(l))
#define TcpipReleaseSpinLockFromDpcLevel(l) ((void)(l))
#define KeInitializeEvent(e, t, s) (*(e) = 0)
#define KeSetEvent(e, i, w) (*(e) = 1)
#define KeWaitForSingleObject(e, a, b, c, d) ASSERT(*(e))
static inline void AddrInitIPv4(PIP_ADDRESS a, ULONG v) { memset(a, 0, sizeof(*a)); a->Type = IP_ADDRESS_V4; a->Address.IPv4Address = v; }
static inline BOOLEAN AddrIsEqual(PIP_ADDRESS a, PIP_ADDRESS b) { return a->Address.IPv4Address == b->Address.IPv4Address; }
static inline void GetDataPtr(PNDIS_PACKET p, UINT Offset, PCHAR *Data, PUINT Size)
{
    *Data = (PCHAR)(Offset < p->First ? p->Data + Offset : p->Rest + Offset - p->First);
    *Size = (Offset < p->First ? p->First : p->Size) - Offset;
}
UINT CopyPacketToBuffer(PCHAR Data, PNDIS_PACKET Packet, UINT Offset, UINT Length);
NTSTATUS AllocatePacketWithBuffer(PNDIS_PACKET *Packet, PCHAR Data, UINT Size);
void FreeNdisPacket(PNDIS_PACKET Packet);
PNEIGHBOR_CACHE_ENTRY RouteGetRouteToDestination(PIP_ADDRESS Destination);
void NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY n);
BOOLEAN NBQueuePacket(PNEIGHBOR_CACHE_ENTRY n, PNDIS_PACKET Packet, PACKET_COMPLETION_ROUTINE Complete, PVOID Context);
void ICMPSendFragmentationNeeded(PIP_INTERFACE IF, PIP_PACKET IPPacket, ULONG Mtu);
void LibIPInsertPacket(void *Interface, const void *const Data, const UINT Size);
#define PathTouch(i, s, d, g) ((void)0)
#define NBResetNeighborTimeout(a) ((void)0)
'''

# The TCP side: one connection that collects what it receives
LWIP = r'''
#include "lwip/opt.h"
#include "lwip/init.h"
#include "lwip/ip.h"
#include "lwip/nd6.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/tcp.h"
#include "lwip/tcpip.h"
#include "netif/ethernet.h"
#include "lwip/priv/tcp_priv.h"
#define ASSERT(x) LWIP_ASSERT(#x, x)
#define RtlCopyMemory memcpy
typedef struct netif *PNETIF;
unsigned char Received[70000], Answer[2000];
unsigned ReceivedSize, Answers;
static struct netif Net;
unsigned Random(void) { return 1234; }
u32_t sys_now(void) { return 0; }
void sys_init(void) { }
u16_t LibIP4PathMtu(const ip4_addr_t *d, struct netif *n) { return n->mtu; }
err_t LibTCPWfpInPacket(struct tcp_pcb *p, struct tcp_hdr *h) { return ERR_OK; }
/* There is no IPv6 and no Ethernet here, and nothing is put off */
err_t ethernet_input(struct pbuf *p, struct netif *n) { return ERR_IF; }
err_t ethernet_output(struct netif *n, struct pbuf *p, const struct eth_addr *s, const struct eth_addr *d, u16_t t) { return ERR_IF; }
err_t tcpip_try_callback(tcpip_callback_fn f, void *c) { return ERR_MEM; }
struct netif *LibIP6RouteHook(const ip6_addr_t *s, const ip6_addr_t *d) { return NULL; }
const ip6_addr_t *LibIP6GatewayHook(struct netif *n, const ip6_addr_t *d) { return NULL; }
u32_t LibIP6ReachableTime(struct netif *n, u32_t d) { return d; }
u16_t LibIP6DadTransmits(struct netif *n, u16_t d) { return d; }
u32_t LibIP6RetransTime(struct netif *n, u32_t d) { return d; }
u8_t LibIP6RouterAllowed(struct netif *n) { return 0; }
u32_t LibIP6PmtuTimeout(const ip6_addr_t *n) { return 0; }
u8_t LibIP6ForwardAllowed(struct netif *n) { return 0; }
u8_t LibIP6WeakReceive(struct netif *i, struct netif *o) { return 0; }
u8_t LibIP6WeakSend(const ip6_addr_t *s) { return 0; }
u8_t LibIP6AddressIsManaged(struct netif *n, s8_t i) { return 0; }
void LibIP6StableAddress(struct netif *n, const ip6_addr_t *p, ip6_addr_t *a) { }
s8_t LibIP6SourceRank(struct netif *n, s8_t i) { return 0; }
void LibIP6PathOutput(struct netif *n, const ip6_addr_t *s, const ip6_addr_t *d, u8_t h, struct pbuf *p) { }
void TiSignalChange(void) { }
static err_t Receive(void *x, struct tcp_pcb *pcb, struct pbuf *p, err_t e)
{
    if (!p) return ERR_OK;
    ReceivedSize += pbuf_copy_partial(p, Received + ReceivedSize, p->tot_len, 0);
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);
    return ERR_OK;
}
static err_t Accept(void *x, struct tcp_pcb *pcb, err_t e) { tcp_recv(pcb, Receive); tcp_nagle_disable(pcb); return ERR_OK; }
static err_t Output(struct netif *n, struct pbuf *p, const ip4_addr_t *d) { Answers++; pbuf_copy_partial(p, Answer, sizeof(Answer), 0); return ERR_OK; }
static err_t Start(struct netif *n) { n->output = Output; n->mtu = 1500; n->flags = NETIF_FLAG_UP | NETIF_FLAG_LINK_UP; return ERR_OK; }
void *StartTcp(unsigned Address)
{
    ip4_addr_t a = {Address}, m = {0x00FFFFFF}, g = {0};
    struct tcp_pcb *p;
    lwip_init();
    netif_add(&Net, &a, &m, &g, NULL, Start, ip_input);
    netif_set_default(&Net);
    p = tcp_new();
    tcp_bind(p, IP_ADDR_ANY, 80);
    tcp_accept(tcp_listen(p), Accept);
    return &Net;
}
'''

MAIN = r'''
#include "precomp.h"
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#define THIS_HOST DH2N(0x0A000001)
#define CLIENT DH2N(0x0A000002)
#define FAR_HOST DH2N(0x0B000001)
#define DF IPv4_DF_MASK
#define MF IPv4_MF_MASK
#define RESERVED 0x8000
int Blocks;
extern unsigned char Received[], Answer[];
extern unsigned ReceivedSize, Answers;
void *StartTcp(unsigned Address);
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static UCHAR Byte(UINT i) { return i * 7 + i / 251; }

UINT CopyPacketToBuffer(PCHAR Data, PNDIS_PACKET Packet, UINT Offset, UINT Length)
{
    UINT n = 0, Size;
    PCHAR From;
    for (; n < Length && Offset + n < Packet->Size; n += Size)
    {
        GetDataPtr(Packet, Offset + n, &From, &Size);
        Size = min(Size, Length - n);
        memcpy(Data + n, From, Size);
    }
    return n;
}
/* The first piece has First bytes; each piece has a block of its own */
static PNDIS_PACKET NewPacket(const UCHAR *Data, UINT Size, UINT First)
{
    PNDIS_PACKET p = ExAllocatePoolWithTag(0, sizeof(*p), 0);
    memset(p, 0, sizeof(*p));
    p->Size = Size; p->First = First;
    p->Data = ExAllocatePoolWithTag(0, First, 0);
    p->Rest = ExAllocatePoolWithTag(0, Size - First + 1, 0);
    if (Data) { memcpy(p->Data, Data, First); memcpy(p->Rest, Data + First, Size - First); }
    return p;
}
NTSTATUS AllocatePacketWithBuffer(PNDIS_PACKET *Packet, PCHAR Data, UINT Size) { *Packet = NewPacket((PUCHAR)Data, Size, Size); return 0; }
void FreeNdisPacket(PNDIS_PACKET p) { ExFreePoolWithTag(p->Data, 0); ExFreePoolWithTag(p->Rest, 0); ExFreePoolWithTag(p, 0); }

/* This host has one link to the sender, and one to the destination */
static IP_INTERFACE Near, Far;
static struct NEIGHBOR_CACHE_ENTRY Router = {&Far};
static ULONG Me = THIS_HOST;
BOOLEAN IPv4AcceptDestination(PIP_INTERFACE IF, PIP_ADDRESS d, PBOOLEAN Forward) { *Forward = d->Address.IPv4Address != Me; return !*Forward; }
PNEIGHBOR_CACHE_ENTRY RouteGetRouteToDestination(PIP_ADDRESS d) { Router.State++; return &Router; }
void NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY n) { n->State--; }
static int TooBig;
void ICMPSendFragmentationNeeded(PIP_INTERFACE IF, PIP_PACKET IPPacket, ULONG Mtu) { if (Mtu != Far.MTU) Fail("reports a wrong MTU"); TooBig++; }
static struct { UINT Size; UCHAR Data[65536]; } Sent[300];
static UINT SentCount;
BOOLEAN NBQueuePacket(PNEIGHBOR_CACHE_ENTRY n, PNDIS_PACKET Packet, PACKET_COMPLETION_ROUTINE Complete, PVOID Context)
{
    PIPv4_HEADER h = (PIPv4_HEADER)Sent[SentCount].Data;
    if (SentCount == 300) Fail("sends too many packets");
    CopyPacketToBuffer((PCHAR)h, Packet, 0, Packet->Size);
    Sent[SentCount].Size = WN2H(h->TotalLength);
    if (Sent[SentCount].Size > n->Interface->MTU) Fail("sends more than the MTU");
    if (!IPv4CorrectChecksum(h, (h->VerIHL & 15) * 4)) Fail("sends a wrong checksum");
    SentCount++;
    Complete(Context, Packet, 0);
    return TRUE;
}

/* Any other protocol gets the packet with its header, as a raw socket does */
static UINT Datagrams, DatagramSize;
static UCHAR Datagram[65536];
static void Recorder(PIP_INTERFACE IF, PIP_PACKET p)
{
    if ((PCHAR)p->Data != (PCHAR)p->Header + p->HeaderSize) Fail("the data is not behind the header");
    Datagrams++;
    memcpy(Datagram, p->Header, DatagramSize = p->TotalSize);
}

/* A datagram on its way: the header has room for the options */
static UCHAR Packet[65600];
static PIPv4_HEADER Head = (PIPv4_HEADER)Packet;
static UINT HeadSize, DataSize;
static void Seal(PIPv4_HEADER h) { h->Checksum = 0; h->Checksum = (USHORT)IPv4Checksum(h, (h->VerIHL & 15) * 4, 0); }
static void Make(ULONG To, UCHAR Protocol, UINT Size, UINT Options, USHORT Flags)
{
    static USHORT Id = 100;
    memset(Packet, 0, 60);
    HeadSize = 20 + Options; DataSize = Size;
    Head->VerIHL = 0x40 | HeadSize / 4; Head->Tos = 0x28; Head->Id = WH2N(++Id); Head->FlagsFragOfs = WH2N(Flags);
    Head->Ttl = 64; Head->Protocol = Protocol; Head->SrcAddr = CLIENT; Head->DstAddr = To; Head->TotalLength = WH2N(HeadSize + Size);
    /* A record of the route, which only the first fragment has */
    if (Options) { Packet[20] = 7; Packet[21] = Options; Packet[22] = 4; }
    for (UINT i = 0; i < Size; i++) Packet[HeadSize + i] = Byte(i);
    Seal(Head);
}
static void Arrive(const UCHAR *Data, UINT Size, UINT First)
{
    IP_PACKET p;
    IPInitializePacket(&p, 0);
    p.NdisPacket = NewPacket(Data, Size, First);
    p.TotalSize = Size;
    IPReceive(&Near, &p);
}
static void Whole(void) { Arrive(Packet, HeadSize + DataSize, HeadSize + DataSize); }
static void InPieces(void) { Arrive(Packet, HeadSize + DataSize, HeadSize + 10); }
static void Fragment(UINT Offset, UINT Size)
{
    static UCHAR f[65600];
    PIPv4_HEADER h = (PIPv4_HEADER)f;
    UINT Length = Offset ? 20 : HeadSize;
    if (Offset + Size > DataSize) Size = DataSize - Offset;
    memcpy(f, Packet, Length);
    memcpy(f + Length, Packet + HeadSize + Offset, Size);
    h->VerIHL = 0x40 | Length / 4; h->TotalLength = WH2N(Length + Size);
    h->FlagsFragOfs = WH2N(WN2H(Head->FlagsFragOfs) | Offset / 8 | (Offset + Size < DataSize ? MF : 0));
    Seal(h);
    Arrive(f, Length + Size, Length + Size);
}
static void InOrder(UINT Step) { for (UINT o = 0; o < DataSize; o += Step) Fragment(o, Step); }
static void Backwards(UINT Step) { for (UINT o = (DataSize - 1) / Step * Step + Step; o; o -= Step) Fragment(o - Step, Step); }

/* The client's end of the connection */
static ULONG Sequence = 5000, Acknowledge;
static void Segment(UCHAR Flags, UINT Size, UINT Options, USHORT IpFlags)
{
    PUCHAR t;
    ULONG Sum, v;
    Make(THIS_HOST, IPPROTO_TCP, 20 + Size, Options, IpFlags);
    t = Packet + HeadSize;
    memset(t, 0, 20);
    t[0] = 0x30; t[3] = 80; v = DH2N(Sequence); memcpy(t + 4, &v, 4); v = DH2N(Acknowledge); memcpy(t + 8, &v, 4);
    t[12] = 0x50; t[13] = Flags; t[14] = 0x40;
    for (UINT i = 0; i < Size; i++) t[20 + i] = Byte(i);
    v = IPPROTO_TCP * 256 + ((20 + Size) >> 8 | ((20 + Size) & 255) << 8) * 65536u;
    Sum = ChecksumFold(ChecksumCompute(&Head->SrcAddr, 8, 0)) + ChecksumFold(v) + ChecksumFold(ChecksumCompute(t, 20 + Size, 0));
    v = ~ChecksumFold(Sum); memcpy(t + 16, &v, 2);
}
static ULONG AnswerWord(UINT Offset) { ULONG v; memcpy(&v, Answer + 20 + Offset, 4); return DH2N(v); }
static void Connect(void)
{
    Segment(2, 0, 0, DF); Whole();
    if (Answers != 1 || Answer[33] != 0x12) Fail("no connection");
    Sequence++; Acknowledge = AnswerWord(4) + 1;
    Segment(16, 0, 0, DF); Whole();
}
static int Got(UINT Size)
{
    if (ReceivedSize != Size) { printf("  the connection got %u of %u bytes\n", ReceivedSize, Size); return 0; }
    for (UINT i = 0; i < Size; i++) if (Received[i] != Byte(i)) return 0;
    return 1;
}
static int Clean(void) { IPFreeReassemblyList(); if (Blocks || Router.State) printf("  %d blocks and %d routes are lost\n", Blocks, Router.State); return !Blocks && !Router.State; }

static int TcpWhole(void) { Connect(); Segment(24, 1400, 0, DF); Whole(); return Got(1400) && Clean(); }
static int TcpInPieces(void) { Connect(); Segment(24, 1400, 0, DF); InPieces(); return Got(1400) && Clean(); }
static int TcpInOrder(void) { Connect(); Segment(24, 1400, 0, 0); InOrder(576); return Got(1400) && Clean(); }
static int TcpBackwards(void) { Connect(); Segment(24, 1400, 0, 0); Backwards(576); return Got(1400) && Clean(); }
static int TcpSmall(void) { Connect(); Segment(24, 200, 0, 0); for (UINT i = 0; i < 28; i++) Fragment(i * 11 % 28 * 8, 8); return Got(200) && Clean(); }
static int TcpTwice(void) { Connect(); Segment(24, 1400, 0, 0); Fragment(576, 576); Fragment(576, 576); Fragment(0, 576); Fragment(0, 576); Fragment(1152, 576); return Got(1400) && Clean(); }
static int TcpOptions(void) { Connect(); Segment(24, 1400, 40, 0); Backwards(576); return Got(1400) && Clean(); }
static int TcpDf(void) { Connect(); Segment(24, 1400, 0, DF); InOrder(576); return Got(1400) && Clean(); }
static int TcpLargest(void) { Connect(); Segment(24, 65535 - 40, 0, 0); InOrder(1480); return Got(65535 - 40) && Clean(); }
static int TcpHandshake(void)
{
    Segment(2, 0, 0, 0); Backwards(8);
    if (Answers != 1 || Answer[33] != 0x12) return 0;
    Sequence++; Acknowledge = AnswerWord(4) + 1;
    Segment(24, 100, 0, 0); InOrder(16);
    return Got(100) && Clean();
}
/* Two segments whose fragments arrive in turns */
static int TcpTwoSegments(void)
{
    static UCHAR First[65600];
    Connect();
    Segment(24, 1000, 0, 0); memcpy(First, Packet, sizeof(First)); Fragment(0, 512);
    Sequence += 1000; Segment(24, 1000, 0, 0); Backwards(512);
    memcpy(Packet, First, sizeof(First)); Fragment(512, 512);
    for (UINT i = 0; i < 2000; i++) if (ReceivedSize != 2000 || Received[i] != Byte(i % 1000)) return 0;
    return Clean();
}

/* The header is the one of the first fragment, but for the length, the offset and the checksum */
static int Described(USHORT Flags)
{
    PIPv4_HEADER h = (PIPv4_HEADER)Datagram;
    if (Datagrams != 1) Fail("no datagram");
    if (DatagramSize != HeadSize + DataSize || WN2H(h->TotalLength) != DatagramSize) Fail("the header has a wrong length");
    if (WN2H(h->FlagsFragOfs) != Flags) Fail("the header has wrong flags or a fragment offset");
    if (!IPv4CorrectChecksum(h, HeadSize)) Fail("the header has a wrong checksum");
    h->Checksum = Head->Checksum; h->Ttl = Head->Ttl; h->FlagsFragOfs = Head->FlagsFragOfs;
    return !memcmp(Datagram, Packet, DatagramSize);
}
static int Header(UINT Options, USHORT Flags) { Make(THIS_HOST, IPPROTO_UDP, 3000, Options, Flags); Backwards(1480); return Described(Flags) && Clean(); }
static int HeaderPlain(void) { return Header(0, 0); }
static int HeaderDf(void) { return Header(0, DF); }
static int HeaderReserved(void) { return Header(0, RESERVED); }
static int HeaderOptions(void) { return Header(40, 0); }
static int HeaderLargest(void) { Make(THIS_HOST, IPPROTO_UDP, 65475, 40, 0); InOrder(1480); return Described(0) && Clean(); }
static int HeaderWhole(void) { Make(THIS_HOST, IPPROTO_UDP, 1000, 0, DF); Whole(); return Described(DF) && Clean(); }
static int HeaderInPieces(void) { Make(THIS_HOST, IPPROTO_UDP, 1000, 8, DF); InPieces(); return Described(DF) && Clean(); }

/* The destination takes what was sent on, in fragments or not */
static int Delivered(UINT Packets, USHORT Flags)
{
    UINT n = SentCount;
    if (TooBig) Fail("the sender is told that the datagram is too big");
    if (n != Packets) { printf("  %u packets were sent on, not %u\n", n, Packets); return 0; }
    for (UINT i = 0; i < n; i++) if (((PIPv4_HEADER)Sent[i].Data)->Ttl != 63) Fail("the time to live is wrong");
    Me = FAR_HOST;
    for (UINT i = 0; i < n; i++) Arrive(Sent[i].Data, Sent[i].Size, Sent[i].Size);
    return Described(Flags) && Clean();
}
static int Refused(void) { return TooBig == 1 && !SentCount && Clean(); }
static void ToFar(UINT Mtu, UINT Size, USHORT Flags) { Far.MTU = Mtu; Make(FAR_HOST, IPPROTO_UDP, Size, 0, Flags); }
static int ForwardSameMtu(void) { ToFar(1500, 3000, 0); InOrder(1480); return Delivered(3, 0); }
static int ForwardBackwards(void) { ToFar(1500, 3000, 0); Backwards(1480); return Delivered(3, 0); }
static int ForwardSmaller(void) { ToFar(576, 3000, 0); InOrder(1480); return Delivered(6, 0); }
static int ForwardLarger(void) { ToFar(9000, 3000, 0); InOrder(1480); return Delivered(1, 0); }
static int ForwardDf(void) { ToFar(1500, 3000, DF); InOrder(1480); return Delivered(3, 0); }
static int ForwardDfLarger(void) { ToFar(9000, 3000, DF); InOrder(1480); return Delivered(1, DF); }
static int ForwardDfTooBig(void) { ToFar(1499, 3000, DF); InOrder(1480); return Refused(); }
static int ForwardDfTooBigBackwards(void) { ToFar(1499, 3000, DF); Backwards(1480); return Refused(); }
static int ForwardWhole(void) { ToFar(1500, 1480, DF); Whole(); return Delivered(1, DF); }
static int ForwardWholeSmaller(void) { ToFar(576, 1480, 0); Whole(); return Delivered(3, 0); }
static int ForwardWholeTooBig(void) { ToFar(1499, 1480, DF); Whole(); return Refused(); }
static int ForwardPieces(void) { ToFar(1500, 1480, DF); InPieces(); return Delivered(1, DF); }
static int ForwardPiecesTooBig(void) { ToFar(1499, 1480, DF); InPieces(); return Refused(); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        alarm(20);
        InitializeListHead(&ReassemblyListHead);
        ReassemblyLimit = 1 << 20;
        Far.Forwarding = TRUE;
        Near.MTU = Far.MTU = 1500;
        Near.TCPContext = StartTcp(THIS_HOST);
        for (int i = 0; i < IP_PROTOCOL_TABLE_SIZE; i++) ProtocolTable[i] = Recorder;
        ProtocolTable[IPPROTO_TCP] = TCPReceive;
        Result = Test() ? 0 : 1;
        fflush(stdout);
        _exit(Result);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    Case("TCP, never fragmented", TcpWhole);
    Case("TCP, never fragmented, in a buffer of two pieces", TcpInPieces);
    Case("TCP, fragments in order", TcpInOrder);
    Case("TCP, last fragment first", TcpBackwards);
    Case("TCP, 8 byte fragments in any order", TcpSmall);
    Case("TCP, fragments that arrive twice", TcpTwice);
    Case("TCP, first fragment with IP options", TcpOptions);
    Case("TCP, fragments with the don't fragment flag", TcpDf);
    Case("TCP, datagram of 65535 bytes", TcpLargest);
    Case("TCP, connection request in fragments", TcpHandshake);
    Case("TCP, fragments of two segments in turns", TcpTwoSegments);
    Case("header of a reassembled datagram", HeaderPlain);
    Case("header, don't fragment flag", HeaderDf);
    Case("header, reserved flag", HeaderReserved);
    Case("header, IP options", HeaderOptions);
    Case("header, datagram of 65535 bytes", HeaderLargest);
    Case("header, never fragmented", HeaderWhole);
    Case("header, never fragmented, in a buffer of two pieces", HeaderInPieces);
    Case("forwarded, same MTU", ForwardSameMtu);
    Case("forwarded, last fragment first", ForwardBackwards);
    Case("forwarded, smaller MTU", ForwardSmaller);
    Case("forwarded, larger MTU", ForwardLarger);
    Case("forwarded, don't fragment, the fragments fit", ForwardDf);
    Case("forwarded, don't fragment, all of it fits", ForwardDfLarger);
    Case("forwarded, don't fragment, a fragment is too big", ForwardDfTooBig);
    Case("forwarded, don't fragment, too big, last fragment first", ForwardDfTooBigBackwards);
    Case("forwarded, never fragmented", ForwardWhole);
    Case("forwarded, never fragmented, smaller MTU", ForwardWholeSmaller);
    Case("forwarded, never fragmented, too big", ForwardWholeTooBig);
    Case("forwarded, never fragmented, in a buffer of two pieces", ForwardPieces);
    Case("forwarded, never fragmented, in two pieces, too big", ForwardPiecesTooBig);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
tcpip = options.root.resolve() / 'drivers/network/tcpip'
core = tcpip / 'lwip/src/core'


def function(path, name):
    source = (tcpip / path).read_text(errors='replace').replace('\r\n', '\n')
    return re.search(r'(?m)^(?:static )?\w+ ?\n?' + name + r'\([^;{]*?\)\s*(?:/\*.*?\*/\s*)?\{.*?^\}\n', source, re.S).group(0)


with tempfile.TemporaryDirectory() as name:
    temp = Path(name)
    (temp / 'arch').mkdir()
    (temp / 'arch/cc.h').write_text(ARCH)
    (temp / 'precomp.h').write_text(PRECOMP)
    (temp / 'icmp.h').write_text('')
    (temp / 'lwip.c').write_text(LWIP + function('ip/lwip_glue/ip.c', 'LibIPInsertPacket'))
    driver = ['static IP_PROTOCOL_HANDLER ProtocolTable[IP_PROTOCOL_TABLE_SIZE];\n', 'static VOID DeinitializePacket(PVOID Object);\n',
              function('ip/network/ip.c', 'DeinitializePacket'), function('ip/network/ip.c', 'IPDispatchProtocol'),
              re.search(r'(?ms)^PIP_PACKET IPInitializePacket\(.*?^\}\n', (tcpip / 'ip/network/ip.c').read_text(errors='replace').replace('\r\n', '\n')).group(0),
              function('ip/transport/tcp/tcp.c', 'TCPReceive')]
    (temp / 'test.c').write_text(MAIN.replace('int Blocks;\n', 'int Blocks;\n' + ''.join(driver), 1))
    sources = [temp / 'test.c', temp / 'lwip.c', *(tcpip / n for n in ('ip/network/receive.c', 'ip/network/transmit.c', 'ip/network/checksum.c', 'tcpip/chksum.c')),
               *(n for n in sorted(core.rglob('*.c')) if n.name != 'sys.c')]
    include = [temp, tcpip / 'lwip/src/include', tcpip / 'include/lwip', tcpip / 'include']
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing',
                    *(f'-I{i}' for i in include), '-o', str(temp / 'test'), *map(str, sources)], check=True)
    raise SystemExit(subprocess.run([str(temp / 'test')]).returncode)
