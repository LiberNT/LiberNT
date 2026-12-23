/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adding an IPv4 route the interface already has fails with STATUS_DUPLICATE_OBJECTID
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "../hostwdk/include/hostcheck.h"

typedef int32_t NTSTATUS, TDI_STATUS;
typedef uint32_t ULONG, UINT;
typedef int KIRQL;
typedef void *PVOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { ULONG Address; } IP_ADDRESS, *PIP_ADDRESS;
typedef struct { int Index; } IP_INTERFACE, *PIP_INTERFACE;
typedef struct { PIP_INTERFACE Interface; IP_ADDRESS Address; int References; } NEIGHBOR_CACHE_ENTRY, *PNEIGHBOR_CACHE_ENTRY;
typedef struct
{
    LIST_ENTRY ListEntry;
    IP_ADDRESS NetworkAddress;
    IP_ADDRESS Netmask;
    PNEIGHBOR_CACHE_ENTRY Router;
} FIB_ENTRY, *PFIB_ENTRY;
typedef struct
{
    ULONG Dest, Index, Metric1, Metric2, Metric3, Metric4, Gw, Type, Proto, Age, Mask, Metric5, Info;
} IPROUTE_ENTRY, *PIPROUTE_ENTRY;

/* Values from the Windows SDK ntstatus.h and the WDK tdistat.h */
#define STATUS_SUCCESS                ((NTSTATUS)0x00000000L)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_DUPLICATE_OBJECTID     ((NTSTATUS)0xC000022AL)
#define TDI_SUCCESS                   STATUS_SUCCESS
#define TDI_NO_RESOURCES              STATUS_INSUFFICIENT_RESOURCES
#define TDI_INVALID_PARAMETER         ((NTSTATUS)0xC000000DL)
#define TDI_INVALID_REQUEST           ((NTSTATUS)0xC0000010L)
#define IP_ROUTE_TYPE_ADD 3
#define IP_ROUTE_TYPE_DEL 2

#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define TI_DbgPrint(l, x) ((void)0)
#define DbgPrint(...) ((void)0)
#define A2S(a) ""
#define AddrIsEqual(a, b) ((a)->Address == (b)->Address)
#define AddrInitIPv4(a, v) ((a)->Address = (v))
#define TRUE 1

unsigned int HostChecks, HostCheckFailures;
static LIST_ENTRY FIBListHead = { &FIBListHead, &FIBListHead };
static int FIBLock;
static PIP_INTERFACE Loopback;
static int Routes, NeighborFails, AddFails;
static NEIGHBOR_CACHE_ENTRY Neighbors[8];
static int NeighborCount;

static void TcpipAcquireSpinLock(int *Lock, KIRQL *Irql)
{
    HOST_CHECK(!*Lock);
    *Lock = 1;
    *Irql = 0;
}

static void TcpipReleaseSpinLock(int *Lock, KIRQL Irql)
{
    HOST_CHECK(*Lock);
    *Lock = 0;
}

static PNEIGHBOR_CACHE_ENTRY NBFindOrCreateNeighbor(PIP_INTERFACE Interface, PIP_ADDRESS Address, int NoTimeout)
{
    PNEIGHBOR_CACHE_ENTRY Neighbor;

    if (NeighborFails)
        return NULL;
    HOST_CHECK(NeighborCount < 8);
    Neighbor = &Neighbors[NeighborCount++];
    Neighbor->Interface = Interface;
    Neighbor->Address = *Address;
    Neighbor->References = 1;
    return Neighbor;
}

static void NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY Neighbor)
{
    HOST_CHECK(Neighbor->References > 0);
    Neighbor->References--;
}

static PFIB_ENTRY RouterAddRoute(PIP_ADDRESS NetworkAddress, PIP_ADDRESS Netmask, PNEIGHBOR_CACHE_ENTRY Router, UINT Metric)
{
    PFIB_ENTRY Entry;

    if (AddFails)
        return NULL;
    Entry = calloc(1, sizeof(*Entry));
    Entry->NetworkAddress = *NetworkAddress;
    Entry->Netmask = *Netmask;
    Entry->Router = Router;
    Router->References++;
    Entry->ListEntry.Flink = &FIBListHead;
    Entry->ListEntry.Blink = FIBListHead.Blink;
    FIBListHead.Blink->Flink = &Entry->ListEntry;
    FIBListHead.Blink = &Entry->ListEntry;
    Routes++;
    return Entry;
}

static NTSTATUS RouterRemoveRoute(PIP_INTERFACE Interface, PIP_ADDRESS Target, PIP_ADDRESS Mask, PIP_ADDRESS Router)
{
    HOST_CHECK(0);
    return STATUS_SUCCESS;
}

#include "route-create.h"

static TDI_STATUS Add(PIP_INTERFACE Interface, ULONG Dest, ULONG Mask, ULONG Gateway)
{
    IPROUTE_ENTRY Route = {0};

    Route.Dest = Dest;
    Route.Mask = Mask;
    Route.Gw = Gateway;
    Route.Type = IP_ROUTE_TYPE_ADD;
    return InfoTdiSetRoute(Interface, &Route, sizeof(Route));
}

int main(void)
{
    IP_INTERFACE Wired = {1}, Wireless = {2};
    TDI_STATUS Status;

    Status = Add(&Wired, 0x0071CB00, 0x00FFFFFF, 0x0100A8C0);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Routes == 1);

    /* The same network on the same interface: CreateIpForwardEntry2 documents ERROR_OBJECT_ALREADY_EXISTS */
    Status = Add(&Wired, 0x0071CB00, 0x00FFFFFF, 0x0100A8C0);
    HOST_CHECK_MSG(Status == STATUS_DUPLICATE_OBJECTID, "the duplicate route returned 0x%08x", (unsigned)Status);
    HOST_CHECK(Routes == 1);
    HOST_CHECK(FIBLock == 0);

    /* The same network on another interface is a route of its own */
    Status = Add(&Wireless, 0x0071CB00, 0x00FFFFFF, 0x0101A8C0);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Routes == 2);

    NeighborFails = 1;
    Status = Add(&Wired, 0x0064A8C0, 0x00FFFFFF, 0x0100A8C0);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    NeighborFails = 0;

    AddFails = 1;
    Status = Add(&Wired, 0x0064A8C0, 0x00FFFFFF, 0x0100A8C0);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Neighbors[NeighborCount - 1].References == 0);
    AddFails = 0;
    HOST_CHECK(Routes == 2);
    HOST_CHECK(FIBLock == 0);
    return HOST_CHECK_DONE();
}
