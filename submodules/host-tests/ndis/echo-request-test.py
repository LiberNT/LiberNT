# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check which options of an ICMP echo request reach the wire, and what the caller gets if it cannot be sent
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define TRUE 1
#define FALSE 0
#define NTAPI
#define VOID void
#define _In_
#define _In_reads_bytes_(n)
#define TI_DbgPrint(...) ((void)0)
#define DISPLAY_IP_PACKET(p) ((void)0)
#define ASSERT(x) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_INVALID_BUFFER_SIZE ((NTSTATUS)0xC0000206)
#define STATUS_NETWORK_UNREACHABLE ((NTSTATUS)0xC000023C)
#define STATUS_INVALID_ADDRESS ((NTSTATUS)0xC0000141)
#define STATUS_INVALID_ADDRESS_COMPONENT ((NTSTATUS)0xC0000207)
#define NDIS_STATUS_SUCCESS 0
#undef UINT16_MAX
#define UINT16_MAX 65535
#undef IPPROTO_ICMP
#define IPPROTO_ICMP 1
#define NonPagedPool 0
#define OUT_DATA_TAG 0
#define IO_NETWORK_INCREMENT 2
#define IO_NO_INCREMENT 0
#define DelayedWorkQueue 0
#define Executive 0
#define KernelMode 0
#define NotificationEvent 0
#define SynchronizationTimer 0
#define TDI_ADDRESS_LENGTH_IP 14
#define TDI_ADDRESS_TYPE_IP 2
#define IP_ADDRESS_V4 4
#define IP_ADDRESS_V6 6
#define IP_PACKET_FLAG_RAW 1
#define RtlCopyMemory memcpy
#define RtlFillMemory(p, n, v) memset(p, v, n)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define ALIGN_UP_BY(n, a) (((n) + (a) - 1) & ~((size_t)(a) - 1))
typedef void *PVOID;
typedef char *PCHAR;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, UINT8;
typedef unsigned short USHORT, UINT16;
typedef unsigned int ULONG, *PULONG, UINT, UINT32, IPv4_RAW_ADDRESS, KIRQL;
typedef int LONG, NTSTATUS, NDIS_STATUS, KSPIN_LOCK, KTIMER, KDPC, KEVENT, EX_RUNDOWN_REF;
typedef long long INT64;
typedef uintptr_t ULONG_PTR, UINT_PTR;
typedef union { INT64 QuadPart; } LARGE_INTEGER;
typedef struct { union { PVOID SystemBuffer; } AssociatedIrp; PVOID UserBuffer; struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; int Pending, Completed; } IRP, *PIRP;
typedef struct { struct { struct { ULONG OutputBufferLength, InputBufferLength; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef int DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { struct { PVOID AddressHandle; } Handle; PVOID RequestContext; } TDI_REQUEST;
typedef struct { LONG RemoteAddressLength; PVOID RemoteAddress; } TDI_CONNECTION_INFORMATION, *PTDI_CONNECTION_INFORMATION;
typedef struct { LONG TAAddressCount; struct { USHORT AddressLength, AddressType; struct { USHORT sin_port; ULONG in_addr; UCHAR sin_zero[8]; } Address[1]; } Address[1]; } TA_IP_ADDRESS, *PTA_IP_ADDRESS;
typedef struct { UCHAR Type; union { IPv4_RAW_ADDRESS IPv4Address; } Address; } IP_ADDRESS, *PIP_ADDRESS;
typedef struct { int WfpTag; } PACKET_CONTEXT, *PPACKET_CONTEXT;
typedef struct { PCHAR Data; UINT Size; PACKET_CONTEXT Context; } NDIS_PACKET, *PNDIS_PACKET;
#define PC(p) (&(p)->Context)
typedef struct _IP_PACKET { void (*Free)(struct _IP_PACKET *); UCHAR Type, Flags; BOOLEAN MappedHeader; PVOID Header; UINT HeaderSize; PVOID Data; UINT TotalSize, Position; PNDIS_PACKET NdisPacket; int WfpTag; } IP_PACKET, *PIP_PACKET;
typedef struct { UINT MTU; IP_ADDRESS Unicast; } IP_INTERFACE, *PIP_INTERFACE;
typedef struct { PIP_INTERFACE Interface; IP_ADDRESS Address; } NEIGHBOR_CACHE_ENTRY, *PNEIGHBOR_CACHE_ENTRY;
typedef struct _ADDRESS_FILE { IP_ADDRESS Address; USHORT Port, Protocol; UCHAR TTL, MulticastTTL; UINT DF, HeaderIncl; UCHAR IpOptionsSize, IpOptions[40]; ULONG MulticastInterface, UnicastInterface; NTSTATUS (*Send)(struct _ADDRESS_FILE *, PTDI_CONNECTION_INFORMATION, PCHAR, ULONG, PULONG); PVOID ReceiveDatagramHandler, ReceiveDatagramHandlerContext; BOOLEAN RegisteredReceiveDatagramHandler; EX_RUNDOWN_REF ReceiveDatagramRundown; int Locked; } ADDRESS_FILE, *PADDRESS_FILE;
typedef struct { PVOID Header, DatagramData, Data; PNDIS_PACKET Datagram, NdisPacket; UINT HeaderSize, PathMTU, Position, BytesLeft; USHORT FlagsFragOfs; PNEIGHBOR_CACHE_ENTRY NCE; KEVENT Event; NDIS_STATUS Status; BOOLEAN Detached; } IPFRAGMENT_CONTEXT, *PIPFRAGMENT_CONTEXT;
'''

MIDDLE = r'''
typedef struct { TDI_REQUEST TdiRequest; KDPC TimeoutDpc; KEVENT InitializationFinishedEvent; BOOLEAN SendFailed; KSPIN_LOCK ReplyLock; IPAddr DestinationAddress; USHORT Identifier, Sequence; LARGE_INTEGER TimerResolution; INT64 StartTicks; PIRP Irp; PUCHAR CurrentReply; UINT32 RemainingSize; LONG nReplies; PVOID FinishWorker; KTIMER TimeoutTimer; } ICMP_PACKET_CONTEXT, *PICMP_PACKET_CONTEXT;
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static volatile short IcmpSequence;
/* How much of what a request needs is still there */
static int Files, Contexts, WorkItems, Neighbors, Packets, Timers, NoRoute;
static ADDRESS_FILE File;
static IP_INTERFACE Interface = {1500, {IP_ADDRESS_V4, {0x0200000a}}};
static NEIGHBOR_CACHE_ENTRY Neighbor = {&Interface};
static void LockObject(PADDRESS_FILE f) { if (f->Locked++) Fail("waits for a lock it holds"); }
static void UnlockObject(PADDRESS_FILE f) { if (f->Locked-- != 1) Fail("releases a lock it does not hold"); }
static PVOID ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag) { Contexts++; return malloc(Size); }
static void ExFreePoolWithTag(PVOID p, ULONG Tag) { Contexts--; free(p); }
static ULONG Random(void) { return 7; }
static void PacketFree(PIP_PACKET p) { Packets--; free(p->NdisPacket->Data); free(p->NdisPacket); }
static void IPInitializePacket(PIP_PACKET p, ULONG Type) { memset(p, 0, sizeof(*p)); p->Type = Type; p->Free = PacketFree; }
static NTSTATUS AllocatePacketWithBuffer(PNDIS_PACKET *p, PCHAR Data, UINT Size) { *p = calloc(1, sizeof(**p)); (*p)->Data = malloc(Size); (*p)->Size = Size; if (Data) memcpy((*p)->Data, Data, Size); else memset((*p)->Data, 0xcc, Size); Packets++; return STATUS_SUCCESS; }
static void FreeNdisPacket(PNDIS_PACKET p) { Packets--; free(p->Data); free(p); }
static void GetDataPtr(PNDIS_PACKET p, UINT Offset, PCHAR *Data, UINT *Size) { *Data = p->Data + Offset; *Size = p->Size - Offset; }
static PVOID ExAllocateFromNPagedLookasideList(int *l) { return calloc(1, sizeof(IPFRAGMENT_CONTEXT)); }
static void ExFreeToNPagedLookasideList(int *l, PVOID p) { free(p); }
static int IPFragmentContextList;
static USHORT IPv4Checksum(PVOID Data, UINT Count, UINT Seed) { PUCHAR p = Data; UINT s = Seed; for (; Count > 1; Count -= 2, p += 2) s += p[0] | p[1] << 8; if (Count) s += *p; while (s >> 16) s = (s & 0xffff) + (s >> 16); return (USHORT)~s; }
static int AddrIsUnspecified(PIP_ADDRESS a) { return !a->Address.IPv4Address; }
static PNEIGHBOR_CACHE_ENTRY Route(void) { if (NoRoute) return NULL; Neighbors++; return &Neighbor; }
#define RouteGetRouteToDestination(d) Route()
#define RouteGetRouteOnInterface(d, i) Route()
#define RouteGetRouteFromSource(d, i) Route()
#define RouteGetMulticastRoute(d, s) Route()
static PIP_INTERFACE GetMulticastInterface(ULONG Selector) { return &Interface; }
static PIP_INTERFACE AddrLocateInterface(PIP_ADDRESS a) { return &Interface; }
#define IPDereferenceInterface(i) ((void)0)
#define PathTouch(i, s, d, n) ((void)0)
static void NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY n) { Neighbors--; }
static void GetInterfaceSourceAddress(PIP_INTERFACE i, PIP_ADDRESS d, PIP_ADDRESS n, PIP_ADDRESS s) { *s = i->Unicast; }

/* What was put on the wire */
static struct { UCHAR Bytes[2000]; UINT Size; } Wire[60];
static int Sent;
static NTSTATUS IPSendFragment(PNDIS_PACKET p, PNEIGHBOR_CACHE_ENTRY n, PIPFRAGMENT_CONTEXT c)
{
    UINT Size = ((PUCHAR)p->Data)[2] << 8 | ((PUCHAR)p->Data)[3];
    if (Size > p->Size || Size > Interface.MTU) Fail("sends more than fits");
    memcpy(Wire[Sent].Bytes, p->Data, Size); Wire[Sent++].Size = Size;
    if (c->Detached) { FreeNdisPacket(p); free(c); } else { c->Status = 0; c->Event = 1; }
    return NDIS_STATUS_SUCCESS;
}
static void KeInitializeEvent(KEVENT *e, int Type, BOOLEAN State) { *e = State; }
static void KeSetEvent(KEVENT *e, int Increment, BOOLEAN Wait) { *e = 1; }
static void KeWaitForSingleObject(KEVENT *e, int r, int m, BOOLEAN a, PVOID t) { if (!*e) Fail("waits for ever"); }
static LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *f) { LARGE_INTEGER n = {1000}; if (f) *f = n; return n; }
#define KeInitializeSpinLock(l) (*(l) = 0)
#define KeAcquireSpinLock(l, i) (*(i) = 0, (*(l))++)
#define KeReleaseSpinLock(l, i) ((*(l))--)
#define KeInitializeDpc(d, r, c) ((void)0)
#define KeInitializeTimerEx(t, y) ((void)0)
#define KeSetTimer(t, d, p) (Timers++)
#define PsGetCurrentProcessId() ((PVOID)(uintptr_t)0x1234)
#define InterlockedIncrement16(p) (++*(p))
#define IoAllocateWorkItem(d) (WorkItems++, (PVOID)&WorkItems)
#define IoFreeWorkItem(w) (WorkItems--)
#define IoQueueWorkItem(w, r, q, c) ((void)0)
#define ExWaitForRundownProtectionRelease(r) ((void)0)
#define ClearReceiveHandler(f) ((f)->RegisteredReceiveDatagramHandler = FALSE)
static void IoMarkIrpPending(PIRP i) { i->Pending = 1; }
static void IoCompleteRequest(PIRP i, int b) { if (i->Completed++) Fail("completes the request twice"); }
static NTSTATUS RawIPSendDatagram(PADDRESS_FILE, PTDI_CONNECTION_INFORMATION, PCHAR, ULONG, PULONG);
/* What FileOpenAddress leaves in a new address file */
static NTSTATUS FileOpenAddress(TDI_REQUEST *r, PTA_IP_ADDRESS a, USHORT Protocol, BOOLEAN s, BOOLEAN x, BOOLEAN w, PVOID o)
{
    memset(&File, 0, sizeof(File)); File.Address.Type = IP_ADDRESS_V4; File.Protocol = Protocol; File.TTL = 128; File.MulticastTTL = 1; File.Send = RawIPSendDatagram;
    r->Handle.AddressHandle = &File; Files++; return STATUS_SUCCESS;
}
static NTSTATUS FileCloseAddress(TDI_REQUEST *r) { Files--; return STATUS_SUCCESS; }
static void ReceiveDatagram(void) { }
static void TimeoutHandler(void) { }
static void EndRequestHandler(void) { }
'''

MAIN = r'''
#define HOST 0x0100000a
static union { unsigned long long Align; UCHAR Bytes[70000]; } System;
static UCHAR Data[65535];
static IRP Irp = {{&System}};
static NTSTATUS Returned;
/* What IcmpSendEcho does with its arguments */
static void Echo(ULONG DataSize, PIP_OPTION_INFORMATION Options)
{
    ICMP_ECHO_REQUEST *r = (ICMP_ECHO_REQUEST *)&System;
    IO_STACK_LOCATION Stack = {{{sizeof(System), sizeof(System)}}};
    ULONG i;
    for (i = 0; i < sizeof(Data); i++) Data[i] = (UCHAR)(i * 7 + 1);
    r->Address = HOST; r->Timeout = 1000; r->OptionsOffset = r->DataOffset = sizeof(*r);
    if (Options)
    {
        r->HasOptions = TRUE; r->Ttl = Options->Ttl; r->Tos = Options->Tos; r->Flags = Options->Flags; r->OptionsSize = Options->OptionsSize; r->DataOffset += Options->OptionsSize;
        if (Options->OptionsSize) memcpy(System.Bytes + sizeof(*r), Options->OptionsData, Options->OptionsSize);
    }
    r->DataSize = DataSize;
    memcpy(System.Bytes + r->DataOffset, Data, DataSize);
    Returned = DispEchoRequest(NULL, &Irp, &Stack);
}
/* The request waits for its reply, and what is on the wire is a correct datagram with this data */
static const UCHAR *Later;
static int OnWire(ULONG DataSize, UCHAR Ttl, int Flag, const UCHAR *Options, ULONG OptionsSize)
{
    static UCHAR Whole[65535];
    ULONG Header = 20 + OptionsSize, At = 0;
    int i;
    if (Returned != STATUS_PENDING || !Irp.Pending || Irp.Completed || Timers != 1 || Files != 1 || WorkItems != 1 || Neighbors || Packets || Contexts != 1) Fail("the request does not wait for its reply");
    for (i = 0; i < Sent; i++)
    {
        PUCHAR p = Wire[i].Bytes;
        USHORT Flags = p[6] << 8 | p[7];
        if (p[0] != (0x40 | Header / 4) || p[1] || p[8] != Ttl || p[9] != IPPROTO_ICMP || memcmp(p + 12, &Interface.Unicast.Address, 4)) Fail("wrong header");
        if (IPv4Checksum(p, Header, 0)) Fail("wrong header checksum");
        if (OptionsSize && memcmp(p + 20, i && Later ? Later : Options, OptionsSize)) Fail("wrong options");
        if ((Flags & 0x1fff) * 8 != At || !(Flags & 0x2000) != (i == Sent - 1)) Fail("wrong fragment");
        if (!(Flags & 0x4000) != !Flag || Flags & 0x8000) Fail("wrong flags");
        memcpy(Whole + At, p + Header, Wire[i].Size - Header); At += Wire[i].Size - Header;
    }
    return At == DataSize + 8 && Whole[0] == ICMP_TYPE_ECHO_REQUEST && !IPv4Checksum(Whole, At, 0) && !memcmp(Whole + 8, Data, DataSize);
}
/* Like after a timeout the caller gets 0 replies, and the reason from GetLastError */
static int Refused(UINT32 Status)
{
    PICMP_ECHO_REPLY r = (PICMP_ECHO_REPLY)&System;
    return Returned == STATUS_PENDING && Irp.Pending && Irp.Completed == 1 && Irp.IoStatus.Status == STATUS_SUCCESS && Irp.IoStatus.Information == sizeof(*r) &&
           r->Status == Status && !r->Reserved && !r->Data && !r->Options.OptionsData && !Sent && !Timers && !Files && !WorkItems && !Neighbors && !Packets && !Contexts;
}
static int Failed(NTSTATUS Status) { return Returned == Status && !Irp.Pending && !Irp.Completed && !Sent && !Timers && !Files && !WorkItems && !Neighbors && !Packets && !Contexts; }
static void EchoOptions(ULONG DataSize, UCHAR Flags, const UCHAR *Options, ULONG Size) { IP_OPTION_INFORMATION o = {64, 0, Flags, Size, (PUCHAR)Options}; Echo(DataSize, &o); }

static UCHAR RecordRoute[40] = {7, 39, 4};
static const UCHAR Timestamp[12] = {0x44, 12, 5};
static int NoOptions(void) { Echo(32, NULL); return Sent == 1 && OnWire(32, 128, 0, NULL, 0); }
static int NoData(void) { Echo(0, NULL); return Sent == 1 && OnWire(0, 128, 0, NULL, 0); }
static int Ttl(void) { IP_OPTION_INFORMATION o = {5}; Echo(32, &o); return Sent == 1 && OnWire(32, 5, 0, NULL, 0); }
static int TosIsIgnored(void) { IP_OPTION_INFORMATION o = {64, 0xb8}; Echo(32, &o); return Sent == 1 && OnWire(32, 64, 0, NULL, 0); }
static int DontFragment(void) { EchoOptions(32, IP_FLAG_DF, NULL, 0); return Sent == 1 && OnWire(32, 64, 1, NULL, 0); }
static int OtherFlags(void) { EchoOptions(32, (UCHAR)~IP_FLAG_DF, NULL, 0); return Sent == 1 && OnWire(32, 64, 0, NULL, 0); }
/* Nine addresses, as ping -r 9 asks for. The header gets one byte more, which ends the options. */
static int Route9(void) { EchoOptions(32, 0, RecordRoute, 39); return Sent == 1 && OnWire(32, 64, 0, RecordRoute, 40); }
static int Times(void) { EchoOptions(33, IP_FLAG_DF, Timestamp, 12); return Sent == 1 && OnWire(33, 64, 1, Timestamp, 12); }
static int Padding(void) { static const UCHAR o[8] = {1, 1, 7, 3, 4}; EchoOptions(32, 0, o, 5); return Sent == 1 && OnWire(32, 64, 0, o, 8); }
static int AfterTheEnd(void) { static const UCHAR o[4] = {1, 0, 0x83, 1}; EchoOptions(32, 0, o, 4); return Sent == 1 && OnWire(32, 64, 0, o, 4); }
static int InFragments(void) { Echo(4000, NULL); return Sent == 3 && OnWire(4000, 128, 0, NULL, 0); }
static const UCHAR *RouteIsBlank(void) { static UCHAR Blank[40]; memset(Blank, 1, 39); return Blank; }
/* Only options with the top bit of their type are in every fragment */
static int InFragmentsWithOptions(void) { Later = RouteIsBlank(); EchoOptions(4000, 0, RecordRoute, 39); return Sent == 3 && OnWire(4000, 64, 0, RecordRoute, 40); }
static int InFragmentsWithBoth(void) { static const UCHAR o[12] = {1, 0x82, 4, 7, 8, 7, 3, 4, 0x88, 3, 9}, Rest[12] = {1, 0x82, 4, 7, 8, 1, 1, 1, 0x88, 3, 9}; Later = Rest; EchoOptions(4000, 0, o, 11); return Sent == 3 && OnWire(4000, 64, 0, o, 12); }
static int JustFits(void) { EchoOptions(1472, IP_FLAG_DF, NULL, 0); return Sent == 1 && OnWire(1472, 64, 1, NULL, 0); }
static int TooBig(void) { EchoOptions(1473, IP_FLAG_DF, NULL, 0); return Refused(IP_PACKET_TOO_BIG); }
static int JustFitsWithOptions(void) { EchoOptions(1432, IP_FLAG_DF, RecordRoute, 39); return Sent == 1 && OnWire(1432, 64, 1, RecordRoute, 40); }
static int TooBigWithOptions(void) { EchoOptions(1433, IP_FLAG_DF, RecordRoute, 39); return Refused(IP_PACKET_TOO_BIG); }
static int MostOptions(void) { UCHAR o[40] = {1}; memcpy(o + 1, RecordRoute, 39); EchoOptions(32, 0, o, 40); return Sent == 1 && OnWire(32, 64, 0, o, 40); }
static int OptionsTooBig(void) { static const UCHAR o[255] = {1}; EchoOptions(32, 0, o, 41); return Refused(IP_GENERAL_FAILURE); }
static int Bad(UCHAR a, UCHAR b, UCHAR c, UCHAR d, ULONG Size) { UCHAR o[4] = {a, b, c, d}; EchoOptions(32, 0, o, Size); return Refused(IP_GENERAL_FAILURE); }
static int LengthTooBig(void) { return Bad(7, 5, 4, 0, 4); }
static int SecondLengthTooBig(void) { return Bad(1, 7, 4, 4, 4); }
static int LengthZero(void) { return Bad(7, 0, 4, 0, 4); }
static int LengthOne(void) { return Bad(7, 1, 1, 1, 4); }
static int NoLength(void) { return Bad(1, 1, 1, 7, 4); }
static int SourceRoute(UCHAR Type) { UCHAR o[12] = {1, Type, 11, 4, 10, 0, 0, 9, 10, 0, 0, 1}; EchoOptions(32, 0, o, 12); return Refused(IP_BAD_OPTION); }
static int LooseRoute(void) { return SourceRoute(IP_OPT_LSRR); }
static int StrictRoute(void) { return SourceRoute(IP_OPT_SSRR); }
static int Largest(void) { Later = RouteIsBlank(); EchoOptions(65507 - 40, 0, RecordRoute, 39); return OnWire(65507 - 40, 64, 0, RecordRoute, 40); }
static int MoreThanADatagram(void) { EchoOptions(65507 - 39, 0, RecordRoute, 39); return Failed(STATUS_INVALID_PARAMETER); }
static int Unreachable(void) { NoRoute = 1; EchoOptions(32, IP_FLAG_DF, NULL, 0); return Failed(STATUS_NETWORK_UNREACHABLE); }

/* Raw sockets use the same send routine */
static NTSTATUS Raw(USHORT Protocol, UINT DF, UINT HeaderIncl, PCHAR Bytes, ULONG Size) { TDI_REQUEST r; TA_IP_ADDRESS a = {1, {{14, TDI_ADDRESS_TYPE_IP, {{0, HOST}}}}}; TDI_CONNECTION_INFORMATION c = {sizeof(a), &a}; ULONG Used; FileOpenAddress(&r, NULL, Protocol, 0, 0, 0, NULL); File.DF = DF; File.HeaderIncl = HeaderIncl; Returned = RawIPSendDatagram(&File, &c, Bytes, Size, &Used); if (File.Locked || Neighbors || Packets) Fail("keeps something"); return Returned; }
static int RawPlain(void) { return Raw(200, 0, 0, (PCHAR)Data, 100) == STATUS_SUCCESS && Sent == 1 && Wire[0].Size == 120 && Wire[0].Bytes[0] == 0x45 && !Wire[0].Bytes[6] && !IPv4Checksum(Wire[0].Bytes, 20, 0); }
static int RawDontFragment(void) { return Raw(IPPROTO_ICMP, 1, 0, (PCHAR)Data, 1480) == STATUS_SUCCESS && Sent == 1 && Wire[0].Bytes[6] == 0x40 && !IPv4Checksum(Wire[0].Bytes, 20, 0); }
static int RawTooBig(void) { return Raw(IPPROTO_ICMP, 1, 0, (PCHAR)Data, 1481) == STATUS_BUFFER_OVERFLOW && !Sent; }
/* IP_DONTFRAGMENT is only documented for UDP and ICMP */
static int RawOtherProtocol(void) { return Raw(200, 1, 0, (PCHAR)Data, 1480) == STATUS_SUCCESS && Sent == 1 && !Wire[0].Bytes[6] && Wire[0].Bytes[9] == 200; }
static int RawOtherProtocolBig(void) { return Raw(200, 1, 0, (PCHAR)Data, 1481) == STATUS_SUCCESS && Sent == 2 && Wire[0].Bytes[6] == 0x20 && !Wire[1].Bytes[6]; }
static int RawOwnHeader(void) { static UCHAR p[2000] = {0x45}; p[8] = 9; return Raw(IPPROTO_ICMP, 1, 1, (PCHAR)p, 2000) == STATUS_SUCCESS && Sent == 2 && Wire[0].Bytes[6] == 0x20 && Wire[0].Bytes[8] == 9; }
/* Nobody checks the options in the header of a raw socket */
static int RawBroken(UCHAR a, UCHAR b, UCHAR c, UCHAR d) { static UCHAR p[2000] = {0x46}; UCHAR o[4] = {a, b, c, d}; p[8] = 9; memcpy(p + 20, o, 4); return Raw(IPPROTO_ICMP, 0, 1, (PCHAR)p, 2000) == STATUS_SUCCESS && Sent == 2 && !memcmp(Wire[0].Bytes + 20, o, 4) && !memcmp(Wire[1].Bytes + 20, o, 4) && !IPv4Checksum(Wire[1].Bytes, 24, 0); }
static int RawBrokenOptions(void) { return RawBroken(7, 0, 4, 0) && (Sent = 0, RawBroken(7, 5, 4, 0)) && (Sent = 0, RawBroken(1, 1, 1, 7)) && (Sent = 0, RawBroken(0, 2, 9, 9)); }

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
    pid_t Child;
    fflush(stdout);
    Child = fork();
    /* A case that never ends is a failure too */
    if (!Child) { int Result; alarm(20); Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    Cases++;
    if (!WaitForCase(Child)) return;
    Failures++;
    printf("FAIL %s\n", What);
}
int main(void)
{
    Case("no options", NoOptions);
    Case("no data", NoData);
    Case("time to live", Ttl);
    Case("type of service is ignored", TosIsIgnored);
    Case("don't fragment", DontFragment);
    Case("other flags are ignored", OtherFlags);
    Case("record route", Route9);
    Case("timestamps and don't fragment", Times);
    Case("options that need padding", Padding);
    Case("bytes after the end of the options", AfterTheEnd);
    Case("sent in fragments", InFragments);
    Case("sent in fragments with options", InFragmentsWithOptions);
    Case("sent in fragments with options that are copied and others", InFragmentsWithBoth);
    Case("don't fragment and it just fits", JustFits);
    Case("don't fragment and one byte too big", TooBig);
    Case("don't fragment and it just fits with options", JustFitsWithOptions);
    Case("don't fragment and one byte too big with options", TooBigWithOptions);
    Case("40 bytes of options", MostOptions);
    Case("more than 40 bytes of options", OptionsTooBig);
    Case("an option is longer than the options", LengthTooBig);
    Case("a second option is longer than the rest", SecondLengthTooBig);
    Case("an option of length 0", LengthZero);
    Case("an option of length 1", LengthOne);
    Case("an option without a length", NoLength);
    Case("loose source route", LooseRoute);
    Case("strict source route", StrictRoute);
    Case("the largest datagram with options", Largest);
    Case("larger than a datagram with options", MoreThanADatagram);
    Case("no route", Unreachable);
    Case("raw socket", RawPlain);
    Case("raw ICMP socket, don't fragment", RawDontFragment);
    Case("raw ICMP socket, don't fragment and one byte too big", RawTooBig);
    Case("raw socket of another protocol, don't fragment", RawOtherProtocol);
    Case("raw socket of another protocol, don't fragment and one byte too big", RawOtherProtocolBig);
    Case("raw socket with its own header", RawOwnHeader);
    Case("raw socket with broken options in its own header", RawBrokenOptions);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
driver = 'drivers/network/tcpip/'
icmp, rawip, transmit, ip, header, tcpip, export = ((options.root / p).read_text(errors='replace').replace('\r\n', '\n') for p in (
    driver + 'tcpip/icmp.c', driver + 'ip/transport/rawip/rawip.c', driver + 'ip/network/transmit.c', driver + 'include/ip.h', driver + 'include/icmp.h', driver + 'include/tcpip.h', 'sdk/include/psdk/ipexport.h'))


def part(source, pattern):
    return re.search(pattern, source, re.S | re.M).group(0)


def function(source, name):
    return part(source, r'^(?:static\n)?(?:NTSTATUS|BOOLEAN|UINT32|VOID)\s' + name + r'\([^;{]*?\)\s*(?:/\*.*?\*/\s*)?\{.*?^\}\n')


code = [PREFIX, part(export, r'^typedef ULONG IPAddr;$')]
code += [part(export, r'^typedef struct ' + n + r'\n.*?^\} \w+, \*\w+;$') for n in ('ip_option_information', 'icmp_echo_request', 'icmp_echo_reply')]
code += re.findall(r'(?m)^#define (?:IP_[A-Z_]+|MAX_OPT_SIZE) .*$', export) + re.findall(r'(?m)^#define ICMP_TYPE_.*$', header) + re.findall(r'(?m)^#define IPv4_\w+_MASK .*$', ip)
code += [part(ip, r'^typedef struct IPv4_HEADER \{.*?^\} IPv4_HEADER.*?;$'), part(header, r'^typedef struct ICMP_HEADER \{.*?^\} ICMP_HEADER.*?;$')]
code += [part(tcpip, r'^#define ' + n + r'\(\w+\) .*?[^\\]$') for n in ('DN2H', 'WN2H', 'WH2N')] + [MIDDLE]
code += [function(transmit, n) for n in ('BlankUncopiedOptions', 'PrepareNextFragment', 'SendFragments', 'IPSendDatagram') if n + '(' in transmit] + [function(rawip, n) for n in ('AddGenericHeaderIPv4', 'BuildRawIpPacket', 'RawIPSendDatagram')]
code += [function(icmp, n) for n in ('IcmpCheckOptions', 'IcmpRefuseRequest', 'DispEchoRequest') if '\n' + n + '(' in icmp] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
