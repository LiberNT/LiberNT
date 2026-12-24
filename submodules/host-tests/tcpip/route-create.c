/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adding an IPv4 route the interface already has fails with STATUS_DUPLICATE_OBJECTID
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "../hostwdk/include/hostcheck.h"

typedef NTSTATUS TDI_STATUS;
typedef struct
{
    ULONG Dest, Index, Metric1, Metric2, Metric3, Metric4, Gw, Type, Proto, Age, Mask, Metric5, Info;
} IPROUTE_ENTRY, *PIPROUTE_ENTRY;

/* Values from the Windows SDK ntstatus.h and the WDK tdistat.h */
#define TDI_SUCCESS                   STATUS_SUCCESS
#define TDI_NO_RESOURCES              STATUS_INSUFFICIENT_RESOURCES
#define TDI_INVALID_PARAMETER         ((NTSTATUS)0xC000000DL)
#define TDI_INVALID_REQUEST           ((NTSTATUS)0xC0000010L)
#define IP_ROUTE_TYPE_ADD 3
#define IP_ROUTE_TYPE_DEL 2

#define TI_DbgPrint(l, x) ((void)0)
#define DbgPrint(...) ((void)0)

unsigned int HostChecks, HostCheckFailures;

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
    IP_INTERFACE Wired = {0}, Wireless = {0};
    TDI_STATUS Status;

    Wired.Index = 1;
    Wireless.Index = 2;
    Wired.Registered = Wireless.Registered = TRUE;
    Hops[0].Interface = &Wired;
    Hops[1].Interface = &Wireless;
    Hops[0].RefCount = Hops[1].RefCount = 1;
    AddrInitIPv4(&Hops[0].Address, 0x0100A8C0);
    AddrInitIPv4(&Hops[1].Address, 0x0101A8C0);
    Status = RouterStartup();
    HOST_CHECK(Status == STATUS_SUCCESS);

    Status = Add(&Wired, 0x0071CB00, 0x00FFFFFF, 0x0100A8C0);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(CountFIBs(NULL) == 1);

    /* The same network on the same interface: CreateIpForwardEntry2 documents ERROR_OBJECT_ALREADY_EXISTS */
    Status = Add(&Wired, 0x0071CB00, 0x00FFFFFF, 0x0100A8C0);
    HOST_CHECK_MSG(Status == STATUS_DUPLICATE_OBJECTID, "the duplicate route returned 0x%08x", (unsigned)Status);
    HOST_CHECK(CountFIBs(NULL) == 1);

    /* The same network on another interface is a route of its own */
    Status = Add(&Wireless, 0x0071CB00, 0x00FFFFFF, 0x0101A8C0);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(CountFIBs(NULL) == 2);

    Status = Add(&Wired, 0x0064A8C0, 0x00FFFFFF, 0x0200A8C0);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);

    Fail = TRUE;
    Status = Add(&Wired, 0x0064A8C0, 0x00FFFFFF, 0x0100A8C0);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Hops[0].RefCount == 2);
    Fail = FALSE;
    HOST_CHECK(CountFIBs(NULL) == 2);
    RouterShutdown();
    HOST_CHECK(!Allocations && Hops[0].RefCount == 1 && Hops[1].RefCount == 1);
    return HOST_CHECK_DONE();
}
