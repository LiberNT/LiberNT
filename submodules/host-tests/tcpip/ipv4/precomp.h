/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel bindings for the IPv4 data path tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "%s(%d) %s\n", __FILE__, __LINE__, #x); abort(); } } while (0)
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define VOID void
#define MAXULONG UINT32_MAX
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - __builtin_offsetof(t,m)))
#define DN2H __builtin_bswap32
#define DH2N __builtin_bswap32
#define WN2H __builtin_bswap16
#define WH2N __builtin_bswap16
#define STATUS_SUCCESS 0
#define STATUS_NOT_FOUND (-1)
#define STATUS_INVALID_PARAMETER (-2)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_DUPLICATE_OBJECTID ((NTSTATUS)0xC000022AL)
#define STATUS_NETWORK_UNREACHABLE (-5)
#define STATUS_INVALID_BUFFER_SIZE (-6)
#define NT_SUCCESS(s) ((s) >= 0)
#define NlroManual 0
#define NlroRouterAdvertisement 4
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() DISPATCH_LEVEL
#define ReadBooleanAcquire(p) (*(p))
#define min(a,b) ((a) < (b) ? (a) : (b))
#define max(a,b) ((a) > (b) ? (a) : (b))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlFillMemory(p,n,v) memset(p,v,n)
#define C_ASSERT(c) _Static_assert(c,#c)
#define ExAllocatePoolWithTag(pool,n,tag) TestAllocate(n)
#define ExAllocatePoolZero(pool,n,tag) TestAllocate(n)
#define ExFreePoolWithTag(p,tag) TestFree(p)
#define KeInitializeSpinLock(p) (*(p) = 0)
#define TcpipAcquireSpinLock(p,k) do { ASSERT(!*(p)); *(k) = 0; *(p) = 1; } while (0)
#define TcpipReleaseSpinLock(p,k) do { ASSERT(*(p) && !k); *(p) = 0; } while (0)
#define AddrInitIPv4(p,n) do { (p)->Type = 4; (p)->Address.IPv4Address = (n); (p)->ScopeId = 0; } while (0)
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define IsListEmpty(h) ((h)->Flink == (h))
#define InsertTailList(h,e) do { (e)->Flink = (h); (e)->Blink = (h)->Blink; (h)->Blink->Flink = (e); (h)->Blink = (e); } while (0)
#define RemoveEntryList(e) do { (e)->Flink->Blink = (e)->Blink; (e)->Blink->Flink = (e)->Flink; } while (0)
#define UNREFERENCED_PARAMETER(x) (void)(x)

typedef unsigned int UINT, *PUINT;
typedef int INT, NTSTATUS, KIRQL, KSPIN_LOCK, FAST_MUTEX, EX_RUNDOWN_REF, NDIS_STATUS, WFP_SHIM_TAG;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG;
typedef uintptr_t ULONG_PTR;
typedef KSPIN_LOCK *PKSPIN_LOCK;
#define MAXUSHORT UINT16_MAX
#define RtlFindLeastSignificantBit(n) __builtin_ctzll(n)
VOID KeAcquireSpinLock(PKSPIN_LOCK, KIRQL *);
VOID KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK);
VOID KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK);
VOID KeReleaseSpinLock(PKSPIN_LOCK, KIRQL);
typedef int64_t LONG64;
typedef uint64_t ULONG64, *PULONG64, ULONGLONG, LARGE_INTEGER;
typedef uint16_t USHORT, *PUSHORT;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef char CHAR, *PCHAR;
typedef void *PVOID, *PKDPC, *PUNICODE_STRING, *UNICODE_STRING;
typedef PVOID PDEVICE_OBJECT;
typedef struct _IRP *PIRP;
typedef VOID (*PDRIVER_CANCEL)(PDEVICE_OBJECT, PIRP);
typedef struct _IRP
{
    BOOLEAN Cancel, Pending, Completed;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    struct { struct { PVOID DriverContext[4]; } Overlay; } Tail;
    struct { PVOID SystemBuffer; } AssociatedIrp;
    struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus;
    struct { struct { ULONG OutputBufferLength; } DeviceIoControl; } Parameters;
} IRP;

#define STATUS_BUFFER_TOO_SMALL (-10)
#define STATUS_PENDING 259
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120L)
#define STATUS_HOST_UNREACHABLE ((NTSTATUS)0xC000023DL)
#define IO_NO_INCREMENT 0
#define IO_NETWORK_INCREMENT 2
#define IoGetCurrentIrpStackLocation(Irp) (Irp)
#define IoMarkIrpPending(Irp) ((Irp)->Pending = TRUE)
VOID IoAcquireCancelSpinLock(KIRQL *Irql);
VOID IoReleaseCancelSpinLock(KIRQL Irql);
PDRIVER_CANCEL IoSetCancelRoutine(PIRP Irp, PDRIVER_CANCEL Routine);
VOID IoCompleteRequest(PIRP Irp, int Boost);

typedef struct { ULONG Index, AddrSize; UCHAR PhysAddr[8]; ULONG LogAddr, Type; } IPARP_ENTRY, *PIPARP_ENTRY;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { unsigned char ProtocolReserved[128]; UINT Size; UCHAR Data[]; } *PNDIS_PACKET;

static inline PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    ASSERT(Entry != Head);
    RemoveEntryList(Entry);
    return Entry;
}

#include <ip.h>
#include <router.h>
enum { IpDadStateTentative = 1, IpDadStatePreferred = 4 };
UINT AddrCountPrefixBits(PIP_ADDRESS Mask);
BOOLEAN HasPrefix(PIP_ADDRESS Address, PIP_ADDRESS Prefix, UINT Bits);

typedef struct _IP4_ROUTE_INFO
{
    ULONG Index, Destination, Mask, NextHop, Origin, ValidLifetime, Age, Reserved;
} IP4_ROUTE_INFO, *PIP4_ROUTE_INFO;

extern NEIGHBOR_CACHE_ENTRY Hops[4];
extern ULONG References;
extern PIP_INTERFACE Loopback;
extern ULONG Changes, Allocations;
extern BOOLEAN Fail;
extern ULONGLONG TestClock;
#define KeQueryInterruptTime() TestClock
#define TiSignalChange() (++Changes)
PVOID TestAllocate(UINT Size);
VOID TestFree(PVOID Pointer);
BOOLEAN IsInterfaceOperational(PIP_INTERFACE Interface);
BOOLEAN IsInterfaceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Address);
BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE Interface, PIP_ADDRESS Address);
BOOLEAN IsInterfaceOnLink(PIP_INTERFACE Interface, PIP_ADDRESS Address);
PIP_INTERFACE IPLocateUnicastInterface(PIP_ADDRESS Address);
PIP_INTERFACE AddrLocateInterface(PIP_ADDRESS Address);
PIP_INTERFACE GetMulticastInterface(ULONG Selector);
PIP_INTERFACE FindOnLinkInterface(PIP_ADDRESS Address);
PIP_INTERFACE GetDefaultInterface(VOID);
BOOLEAN AddrIsEqual(PIP_ADDRESS A, PIP_ADDRESS B);
BOOLEAN AddrIsUnspecified(PIP_ADDRESS A);
PNEIGHBOR_CACHE_ENTRY RouteGetRouteToDestination(PIP_ADDRESS Destination);
PNEIGHBOR_CACHE_ENTRY RouteGetRouteFromSource(PIP_ADDRESS Destination, PIP_INTERFACE Source);

#define ANYSIZE_ARRAY 1
#define InterlockedExchangeAdd64(p,n) __atomic_fetch_add(p,n,__ATOMIC_SEQ_CST)
static inline LONG64 InterlockedCompareExchange64(volatile LONG64 *p, LONG64 n, LONG64 old)
{
    __atomic_compare_exchange_n(p, &old, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return old;
}
#include <receive.h>
#include <transmit.h>
#include <checksum.h>
NDIS_STATUS AllocatePacketWithBuffer(PNDIS_PACKET *Packet, PCHAR Data, UINT Length);
VOID FreeNdisPacket(PNDIS_PACKET Packet);
VOID GetDataPtr(PNDIS_PACKET Packet, UINT Offset, PCHAR *Data, PUINT Size);
UINT CopyPacketToBuffer(PCHAR Buffer, PNDIS_PACKET Packet, UINT Offset, UINT Length);
ULONG PmtuQuery(PNEIGHBOR_CACHE_ENTRY Hop, ULONG Destination);
ULONGLONG PathTouch(PIP_INTERFACE If, ULONG Source, ULONG Destination, ULONG Next);
VOID LibIPInsertPacket(PVOID Context, const void *Data, ULONG Size);
VOID Ip4SendTimeExceeded(PIP_INTERFACE If, PIP_PACKET Packet);
VOID ICMPSendFragmentationNeeded(PIP_INTERFACE If, PIP_PACKET Packet, ULONG Mtu);
VOID ICMPSendDestinationUnreachable(PIP_INTERFACE If, PIP_PACKET Packet, PVOID Transport, UCHAR Code, ULONG Mtu);
#ifdef TCPIP_ECHO_TEST
typedef UCHAR UINT8;
typedef USHORT UINT16;
typedef PVOID PIO_STACK_LOCATION, PTDI_CONNECTION_INFORMATION;
typedef struct { USHORT Protocol; } *PADDRESS_FILE;
#define NDIS_STATUS_SUCCESS STATUS_SUCCESS
#include <icmp.h>
typedef struct
{
    UCHAR Protocol;
    BOOLEAN Loopback;
    ULONG LocalAddress, RemoteAddress;
    USHORT LocalPort, RemotePort;
    ULONG InterfaceType, InterfaceIndex;
} WFP_SHIM_FLOW;
#define IF_TYPE_ETHERNET_CSMACD 6
#define IF_TYPE_SOFTWARE_LOOPBACK 24
BOOLEAN WfpShimAuthorizeConnection(const WFP_SHIM_FLOW *Flow);
ULONG Random(VOID);
BOOLEAN RawIpReceive(PIP_INTERFACE Interface, PIP_PACKET Packet);
NTSTATUS RawIPSendDatagram(PADDRESS_FILE File, PTDI_CONNECTION_INFORMATION Info, PCHAR Data, ULONG Size, PULONG Sent);
VOID UDPReceiveUnreachable(PIP_INTERFACE Interface, PIP_PACKET Packet);
#else
#define ICMP_CODE_DU_NET_UNREACH 0
typedef struct { UCHAR Data[8]; } ICMP_HEADER;
#endif

#define ARP_ENTRY_INVALID 2
#define ARP_ENTRY_DYNAMIC 3
#define ARP_ENTRY_STATIC 4
#define NDIS_STATUS_HOST_UNREACHABLE (-7)
#define LAN_PROTO_IPv4 0
#define LAN_PROTO_ARP 2
#define InterlockedIncrement(p) __atomic_add_fetch(p,1,__ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch(p,1,__ATOMIC_SEQ_CST)
#define RtlEqualMemory(a,b,n) (memcmp(a,b,n) == 0)
#include <arp.h>
VOID PathConfirm(PIP_INTERFACE Interface, ULONG Destination);
VOID PathUnreachable(PIP_INTERFACE Interface, ULONG Address);
VOID NteDadConflict(PIP_INTERFACE Interface, ULONG Sender, ULONG Target, PVOID Mac);
BOOLEAN GetInterfaceSourceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Address, PIP_ADDRESS Hop, PIP_ADDRESS Source);
