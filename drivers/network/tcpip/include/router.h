/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS TCP/IP protocol driver
 * FILE:        include/router.h
 * PURPOSE:     IP routing definitions
 */

#pragma once

#include <neighbor.h>


/* Forward Information Base Entry */
typedef struct _FIB_ENTRY {
    LIST_ENTRY ListEntry;         /* Entry on list */
    OBJECT_FREE_ROUTINE Free;     /* Routine used to free resources for the object */
    IP_ADDRESS NetworkAddress;    /* Address of network */
    IP_ADDRESS Netmask;           /* Netmask of network */
    PNEIGHBOR_CACHE_ENTRY Router; /* Pointer to NCE of router to use */
    UINT Metric;                  /* Cost of this route */
    ULONG Origin;
    ULONG Lifetime;
    ULONGLONG Updated;
} FIB_ENTRY, *PFIB_ENTRY;

PNEIGHBOR_CACHE_ENTRY RouteTransportIPv4(PIP_ADDRESS Destination, ULONG Source, UCHAR Protocol, USHORT SourcePort, USHORT DestinationPort);
ULONG RouteFlowKey(ULONG Source, UCHAR Protocol, USHORT SourcePort, USHORT DestinationPort);
PNEIGHBOR_CACHE_ENTRY RouteForwardIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Ingress, ULONG Flow);
PNEIGHBOR_CACHE_ENTRY RouteIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Interface, ULONG Flow);

BOOLEAN RouterAddRoute(
    PIP_ADDRESS NetworkAddress,
    PIP_ADDRESS Netmask,
    PNEIGHBOR_CACHE_ENTRY Router,
    UINT Metric);

PNEIGHBOR_CACHE_ENTRY RouterGetRoute(PIP_ADDRESS Destination);

BOOLEAN RouterSetAdvertisedRoute(PIP_INTERFACE Interface, PIP_ADDRESS RouterAddress, UINT Metric, ULONG Lifetime);
VOID RouterRemoveAdvertisedRoutes(PIP_INTERFACE Interface, PIP_ADDRESS RouterAddress);
VOID RouterAgeAdvertisedRoutes(VOID);
struct _IP4_ROUTE_INFO;
NTSTATUS RouterQueryRouteV4(struct _IP4_ROUTE_INFO *Info);
NTSTATUS RouterSetRouteMetricV4(PIP_INTERFACE Interface, ULONG Destination, ULONG Mask,
                                ULONG NextHop, ULONG Metric);
NTSTATUS RouterSetRouteV4(struct _IP4_ROUTE_INFO *Info);
PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRoute(PIP_ADDRESS Destination, ULONG Selector);
PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRouteOnInterface(PIP_ADDRESS Destination, PIP_INTERFACE Interface);
PNEIGHBOR_CACHE_ENTRY RouteGetRouteOnInterface(PIP_ADDRESS Destination, PIP_INTERFACE Interface);

NTSTATUS RouterRemoveRoute(PIP_INTERFACE Interface, PIP_ADDRESS Target, PIP_ADDRESS Mask, PIP_ADDRESS Router);

NTSTATUS RouterCreateRoute(
    PIP_ADDRESS NetworkAddress,
    PIP_ADDRESS Netmask,
    PIP_ADDRESS RouterAddress,
    PIP_INTERFACE Interface,
    UINT Metric);

NTSTATUS RouterStartup(
    VOID);

NTSTATUS RouterShutdown(
    VOID);

VOID RouterRemoveRoutesForInterface(PIP_INTERFACE Interface);

UINT CountFIBs(PIP_INTERFACE IF);

UINT CopyFIBs( PIP_INTERFACE IF, PFIB_ENTRY Target, UINT Capacity );


/* EOF */
