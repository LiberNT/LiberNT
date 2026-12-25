/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 prefix table, next-hop selection and route management
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <nldef.h>
#include <tcpip_undoc.h>

#define IP4_BUCKETS 256

static LIST_ENTRY Routes[IP4_BUCKETS];
static UINT PrefixCount[33];
static KSPIN_LOCK RouteLock;

UINT
IPAutomaticMetric(
    _In_ PIP_INTERFACE Interface)
{
    static const struct { ULONG64 Speed; UINT Metric; } Wired[] =
    {
        {100000000000ULL, 5}, {40000000000ULL, 10}, {10000000000ULL, 15}, {2000000000ULL, 20},
        {200000000, 25}, {80000000, 35}, {20000000, 45}, {4000000, 55}, {500000, 65}
    }, Wireless[] =
    {
        {2000000000ULL, 25}, {500000000, 30}, {200000000, 35}, {150000000, 40}, {80000000, 45}, {50000000, 50},
        {20000000, 55}, {10000000, 60}, {4000000, 65}, {2000000, 70}, {500000, 75}, {200000, 80}
    };
    ULONG64 Speed = Interface->TransmitLinkSpeed;
    UINT i;

    if (Interface == Loopback)
        return 75;
    if (Interface->Wireless || Interface->HalfDuplex)
        Speed /= 2;
    if (Interface->Wireless)
    {
        for (i = 0; i < RTL_NUMBER_OF(Wireless); i++)
        {
            if (Speed >= Wireless[i].Speed)
                return Wireless[i].Metric;
        }
        return 85;
    }
    for (i = 0; i < RTL_NUMBER_OF(Wired); i++)
    {
        if (Speed >= Wired[i].Speed)
            return Wired[i].Metric;
    }
    return 75;
}

UINT
IPInterfaceMetric(
    _In_ PIP_INTERFACE Interface)
{
    return Interface->ManualMetric ? Interface->InterfaceMetric : IPAutomaticMetric(Interface);
}

static ULONG
Mix(ULONG Value)
{
    Value ^= Value >> 16;
    Value *= 0x7feb352dU;
    Value ^= Value >> 15;
    Value *= 0x846ca68bU;
    return Value ^ (Value >> 16);
}

static PLIST_ENTRY
Bucket(ULONG Network, ULONG Mask)
{
    return &Routes[Mix(Network ^ Mask) % IP4_BUCKETS];
}

static UINT
PrefixLength(ULONG Mask)
{
    ULONG Bits = DN2H(Mask);
    UINT Length = 0;

    while (Bits & 0x80000000U)
    {
        Bits <<= 1;
        Length++;
    }
    return Bits ? 33 : Length;
}

static PFIB_ENTRY
FindLocked(ULONG Index, ULONG Network, ULONG Mask, ULONG Gateway, BOOLEAN AllowLocal)
{
    PLIST_ENTRY Head = Bucket(Network, Mask), Link;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PFIB_ENTRY Route = CONTAINING_RECORD(Link, FIB_ENTRY, ListEntry);
        PNEIGHBOR_CACHE_ENTRY Hop = Route->Router;
        ULONG Address = Hop->Address.Address.IPv4Address;

        if (Route->NetworkAddress.Address.IPv4Address != Network ||
            Route->Netmask.Address.IPv4Address != Mask || Hop->Interface->Index != Index)
            continue;
        if (Gateway == Address)
            return Route;
        if (AllowLocal && (!Gateway || !Address))
        {
            IP_ADDRESS Local = {0};

            AddrInitIPv4(&Local, Gateway ? Gateway : Address);
            if (IsInterfaceAddress(Hop->Interface, &Local))
                return Route;
        }
    }
    return NULL;
}

static NTSTATUS
Install(PIP_ADDRESS Network, PIP_ADDRESS Mask, PNEIGHBOR_CACHE_ENTRY Hop, UINT Metric, ULONG Origin, ULONG Lifetime)
{
    UINT Length = PrefixLength(Mask->Address.IPv4Address);
    ULONG Address = Network->Address.IPv4Address;
    ULONG Bits = Mask->Address.IPv4Address;
    PFIB_ENTRY Route, Existing;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL Irql;

    ASSERT(Hop && Hop->Interface);
    if (Length > 32 || (Address & ~Bits) || Network->Type != IP_ADDRESS_V4 ||
        Mask->Type != IP_ADDRESS_V4 || Hop->Address.Type != IP_ADDRESS_V4)
        return STATUS_INVALID_PARAMETER;
    Route = ExAllocatePoolZero(NonPagedPool, sizeof(*Route), FIB_TAG);
    if (!Route)
        return STATUS_INSUFFICIENT_RESOURCES;
    AddrInitIPv4(&Route->NetworkAddress, Address);
    AddrInitIPv4(&Route->Netmask, Bits);
    Route->Router = Hop;
    Route->Metric = Metric;
    Route->Origin = Origin;
    Route->Lifetime = Lifetime;

    TcpipAcquireSpinLock(&RouteLock, &Irql);
    Existing = FindLocked(Hop->Interface->Index, Address, Bits, Hop->Address.Address.IPv4Address, FALSE);
    if (!ReadBooleanAcquire(&Hop->Interface->Registered))
        Status = STATUS_NETWORK_UNREACHABLE;
    else if (!Existing)
    {
        NBReferenceNeighbor(Hop);
        Route->Updated = KeQueryInterruptTime();
        InsertTailList(Bucket(Address, Bits), &Route->ListEntry);
        PrefixCount[Length]++;
        Route = NULL;
    }
    else if (Existing->Origin == NlroRouterAdvertisement && Origin == Existing->Origin)
    {
        Existing->Updated = KeQueryInterruptTime();
        Existing->Lifetime = Lifetime;
        Existing->Metric = Metric;
    }
    else
        Status = STATUS_DUPLICATE_OBJECTID;
    TcpipReleaseSpinLock(&RouteLock, Irql);
    if (Route)
        ExFreePoolWithTag(Route, FIB_TAG);
    if (NT_SUCCESS(Status))
        TiSignalChange();
    return Status;
}

BOOLEAN
RouterAddRoute(PIP_ADDRESS Network, PIP_ADDRESS Mask, PNEIGHBOR_CACHE_ENTRY Hop, UINT Metric)
{
    return NT_SUCCESS(Install(Network, Mask, Hop, Metric, NlroManual, 0));
}

NTSTATUS
RouterCreateRoute(PIP_ADDRESS Network, PIP_ADDRESS Mask, PIP_ADDRESS Gateway, PIP_INTERFACE Interface, UINT Metric)
{
    PNEIGHBOR_CACHE_ENTRY Hop;
    NTSTATUS Status;

    if (Gateway->Type != IP_ADDRESS_V4 || PrefixLength(Mask->Address.IPv4Address) > 32 ||
        (Network->Address.IPv4Address & ~Mask->Address.IPv4Address))
        return STATUS_INVALID_PARAMETER;
    Hop = NBFindOrCreateNeighbor(Interface, Gateway);
    if (!Hop)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = Install(Network, Mask, Hop, Metric, NlroManual, 0);
    NBDereferenceNeighbor(Hop);
    return Status;
}

BOOLEAN
RouterSetAdvertisedRoute(PIP_INTERFACE Interface, PIP_ADDRESS Gateway, UINT Metric, ULONG Lifetime)
{
    IP_ADDRESS Zero = {0};
    PNEIGHBOR_CACHE_ENTRY Hop;
    NTSTATUS Status;

    if (!Lifetime)
    {
        RouterRemoveAdvertisedRoutes(Interface, Gateway);
        return TRUE;
    }
    Hop = NBFindOrCreateNeighbor(Interface, Gateway);
    if (!Hop)
        return FALSE;
    AddrInitIPv4(&Zero, 0);
    Status = Install(&Zero, &Zero, Hop, Metric, NlroRouterAdvertisement, Lifetime);
    NBDereferenceNeighbor(Hop);
    return NT_SUCCESS(Status);
}

static VOID
UnlinkLocked(PFIB_ENTRY Route)
{
    UINT Length = PrefixLength(Route->Netmask.Address.IPv4Address);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Length <= 32);
    ASSERT(PrefixCount[Length] != 0);
    PrefixCount[Length]--;
    RemoveEntryList(&Route->ListEntry);
}

static VOID
ReleaseRoute(PFIB_ENTRY Route)
{
    NBDereferenceNeighbor(Route->Router);
    ExFreePoolWithTag(Route, FIB_TAG);
}

NTSTATUS
RouterRemoveRoute(PIP_INTERFACE Interface, PIP_ADDRESS Network, PIP_ADDRESS Mask, PIP_ADDRESS Gateway)
{
    KIRQL Irql;
    PFIB_ENTRY Route;

    TcpipAcquireSpinLock(&RouteLock, &Irql);
    Route = FindLocked(Interface->Index, Network->Address.IPv4Address, Mask->Address.IPv4Address, Gateway->Address.IPv4Address, FALSE);
    if (Route && Route->Router->Interface == Interface)
        UnlinkLocked(Route);
    else
        Route = NULL;
    TcpipReleaseSpinLock(&RouteLock, Irql);
    if (!Route)
        return STATUS_NOT_FOUND;
    ReleaseRoute(Route);
    TiSignalChange();
    return STATUS_SUCCESS;
}

static BOOLEAN
Expired(PFIB_ENTRY Route, ULONGLONG Now)
{
    return Route->Origin == NlroRouterAdvertisement && Now >= Route->Updated &&
           Now - Route->Updated >= (ULONGLONG)Route->Lifetime * 10000000;
}

static VOID
Purge(PIP_INTERFACE Interface, PIP_ADDRESS Gateway, BOOLEAN AdvertisedOnly, BOOLEAN Age)
{
    UINT i;
    KIRQL Irql;
    LIST_ENTRY Retired;
    PLIST_ENTRY Link, Next;
    ULONGLONG Now = KeQueryInterruptTime();

    InitializeListHead(&Retired);
    TcpipAcquireSpinLock(&RouteLock, &Irql);
    for (i = 0; i < IP4_BUCKETS; i++)
    {
        for (Link = Routes[i].Flink; Link != &Routes[i]; Link = Next)
        {
            PFIB_ENTRY Route = CONTAINING_RECORD(Link, FIB_ENTRY, ListEntry);

            Next = Link->Flink;
            if ((Interface && Route->Router->Interface != Interface) ||
                (Gateway && !AddrIsEqual(&Route->Router->Address, Gateway)) ||
                (AdvertisedOnly && Route->Origin != NlroRouterAdvertisement) ||
                (Age && !Expired(Route, Now)))
                continue;
            UnlinkLocked(Route);
            InsertTailList(&Retired, Link);
        }
    }
    TcpipReleaseSpinLock(&RouteLock, Irql);
    if (!IsListEmpty(&Retired))
        TiSignalChange();
    while (!IsListEmpty(&Retired))
    {
        Link = Retired.Flink;
        RemoveEntryList(Link);
        ReleaseRoute(CONTAINING_RECORD(Link, FIB_ENTRY, ListEntry));
    }
}

VOID RouterAgeAdvertisedRoutes(VOID)
{
    Purge(NULL, NULL, TRUE, TRUE);
}

VOID RouterRemoveAdvertisedRoutes(PIP_INTERFACE Interface, PIP_ADDRESS Gateway)
{
    Purge(Interface, Gateway, TRUE, FALSE);
}

VOID RouterRemoveRoutesForInterface(PIP_INTERFACE Interface)
{
    Purge(Interface, NULL, FALSE, FALSE);
}

UINT
CopyFIBs(PIP_INTERFACE Interface, PFIB_ENTRY Target, UINT Capacity)
{
    UINT i, Count = 0;
    KIRQL Irql;
    PLIST_ENTRY Link;

    ASSERT(!Capacity || Target);
    TcpipAcquireSpinLock(&RouteLock, &Irql);
    for (i = 0; i < IP4_BUCKETS; i++)
    {
        for (Link = Routes[i].Flink; Link != &Routes[i]; Link = Link->Flink)
        {
            PFIB_ENTRY Route = CONTAINING_RECORD(Link, FIB_ENTRY, ListEntry);

            if (Interface && Route->Router->Interface != Interface)
                continue;
            if (Count < Capacity)
            {
                Target[Count] = *Route;
                InitializeListHead(&Target[Count].ListEntry);
                NBReferenceNeighbor(Route->Router);
            }
            Count++;
        }
    }
    TcpipReleaseSpinLock(&RouteLock, Irql);
    return Count;
}

UINT CountFIBs(PIP_INTERFACE Interface)
{
    return CopyFIBs(Interface, NULL, 0);
}

NTSTATUS
RouterSetRouteMetricV4(PIP_INTERFACE Interface, ULONG Network, ULONG Mask, ULONG Gateway, ULONG Metric)
{
    KIRQL Irql;
    PFIB_ENTRY Route;
    BOOLEAN Changed = FALSE;
    NTSTATUS Status = STATUS_NOT_FOUND;

    TcpipAcquireSpinLock(&RouteLock, &Irql);
    Route = FindLocked(Interface->Index, Network, Mask, Gateway, TRUE);
    if (Route && Route->Router->Interface == Interface)
    {
        Changed = Route->Metric != Metric;
        Route->Metric = Metric;
        Status = STATUS_SUCCESS;
    }
    TcpipReleaseSpinLock(&RouteLock, Irql);
    if (Changed)
        TiSignalChange();
    return Status;
}

static NTSTATUS
RouteInformation(PIP4_ROUTE_INFO Info, BOOLEAN Set)
{
    KIRQL Irql;
    PFIB_ENTRY Route;
    NTSTATUS Status = STATUS_NOT_FOUND;

    TcpipAcquireSpinLock(&RouteLock, &Irql);
    Route = FindLocked(Info->Index, Info->Destination, Info->Mask, Info->NextHop, FALSE);
    if (Route && !Set)
    {
        ULONGLONG Age = (KeQueryInterruptTime() - Route->Updated) / 10000000;

        Info->Origin = Route->Origin;
        Info->Age = (ULONG)min(Age, MAXULONG);
        Info->ValidLifetime = Route->Lifetime ? Route->Lifetime : MAXULONG;
        if (Route->Origin == NlroRouterAdvertisement)
            Info->ValidLifetime = Age >= Route->Lifetime ? 0 : Route->Lifetime - (ULONG)Age;
        Status = STATUS_SUCCESS;
    }
    else if (Route && Route->Origin != NlroRouterAdvertisement)
    {
        Route->Lifetime = Info->ValidLifetime == MAXULONG ? 0 : Info->ValidLifetime;
        Status = STATUS_SUCCESS;
    }
    TcpipReleaseSpinLock(&RouteLock, Irql);
    return Status;
}

NTSTATUS RouterQueryRouteV4(PIP4_ROUTE_INFO Info)
{
    return RouteInformation(Info, FALSE);
}

NTSTATUS RouterSetRouteV4(PIP4_ROUTE_INFO Info)
{
    return RouteInformation(Info, TRUE);
}

static PNEIGHBOR_CACHE_ENTRY
SelectHop(PIP_ADDRESS Destination, PIP_INTERFACE Interface, PIP_INTERFACE Ingress, ULONG Flow)
{
    ULONG Address = Destination->Address.IPv4Address;
    ULONG Mask = MAXULONG, Score = 0, Key = Mix(Address ^ Flow);
    BOOLEAN Eligible = FALSE;
    ULONGLONG Cost = 0, Now = KeQueryInterruptTime();
    PNEIGHBOR_CACHE_ENTRY Best = NULL;
    KIRQL Irql;
    INT Length;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    TcpipAcquireSpinLock(&RouteLock, &Irql);
    for (Length = 32; Length >= 0 && !Best; Length--, Mask <<= 1)
    {
        ULONG Bits = DH2N(Mask);
        ULONG Network = Address & Bits;
        PLIST_ENTRY Head, Link;

        if (!PrefixCount[Length])
            continue;
        Head = Bucket(Network, Bits);
        for (Link = Head->Flink; Link != Head; Link = Link->Flink)
        {
            PFIB_ENTRY Route = CONTAINING_RECORD(Link, FIB_ENTRY, ListEntry);
            PNEIGHBOR_CACHE_ENTRY Hop = Route->Router;
            PIP_INTERFACE If = Hop->Interface;
            ULONGLONG Total;
            ULONG Rank;
            BOOLEAN Usable;

            if (Network != Route->NetworkAddress.Address.IPv4Address || Bits != Route->Netmask.Address.IPv4Address ||
                (Interface && If != Interface) || (!Length && If->DisableDefaultRoutes) ||
                !ReadBooleanAcquire(&If->Registered) || !IsInterfaceOperational(If) || Expired(Route, Now))
                continue;
            Total = (ULONGLONG)Route->Metric + IPInterfaceMetric(If);
            Usable = !Ingress || (If != Ingress && ReadBooleanAcquire(&If->Forwarding));
            if (Best && (Total > Cost || (Total == Cost && Eligible && !Usable)))
                continue;
            Rank = Mix(Mix(Key ^ If->Index) ^ Hop->Address.Address.IPv4Address);
            if (!Best || Total < Cost || (Usable && !Eligible) || Rank > Score ||
                (Rank == Score && (If->Index < Best->Interface->Index ||
                 (If->Index == Best->Interface->Index && Hop->Address.Address.IPv4Address < Best->Address.Address.IPv4Address))))
            {
                Best = Hop;
                Cost = Total;
                Score = Rank;
                Eligible = Usable;
            }
        }
    }
    if (Best)
        NBReferenceNeighbor(Best);
    TcpipReleaseSpinLock(&RouteLock, Irql);
    return Best;
}

PNEIGHBOR_CACHE_ENTRY RouterGetRoute(PIP_ADDRESS Destination)
{
    return Destination->Type == IP_ADDRESS_V4 ? SelectHop(Destination, NULL, NULL, 0) : NULL;
}

PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRouteOnInterface(PIP_ADDRESS Destination, PIP_INTERFACE Interface)
{
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    ULONG Address = DN2H(Destination->Address.IPv4Address);
    UCHAR LinkAddress[6] = {0x01, 0x00, 0x5e, (Address >> 16) & 0x7f,
                           (Address >> 8) & 0xff, Address & 0xff};

    ASSERT(Destination->Type == IP_ADDRESS_V4);
    ASSERT((Address & 0xf0000000) == 0xe0000000);
    Neighbor = NBLocateNeighbor(Destination, Interface);
    if (!Neighbor && (Interface->AddressLength == sizeof(LinkAddress) || Interface == Loopback))
        Neighbor = NBAddNeighbor(Interface, Destination, Interface == Loopback ? NULL : LinkAddress,
                                 Interface->AddressLength, NUD_PERMANENT);
    return Neighbor;
}

PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRoute(PIP_ADDRESS Destination, ULONG Selector)
{
    PIP_INTERFACE Interface = GetMulticastInterface(Selector);
    PNEIGHBOR_CACHE_ENTRY Neighbor;

    if (!Interface) return NULL;
    Neighbor = RouteGetMulticastRouteOnInterface(Destination, Interface);
    IPDereferenceInterface(Interface);
    return Neighbor;
}

ULONG
RouteFlowKey(ULONG Source, UCHAR Protocol, USHORT SourcePort, USHORT DestinationPort)
{
    return Mix(Source ^ Mix(((ULONG)SourcePort << 16) | DestinationPort) ^ Protocol);
}

PNEIGHBOR_CACHE_ENTRY
RouteTransportIPv4(PIP_ADDRESS Destination, ULONG Source, UCHAR Protocol, USHORT SourcePort, USHORT DestinationPort)
{
    PIP_INTERFACE Owner, Constraint;
    PNEIGHBOR_CACHE_ENTRY Hop;
    IP_ADDRESS Local;
    ULONG Flow = RouteFlowKey(Source, Protocol, SourcePort, DestinationPort);

    if (!Source || (DN2H(Source) >> 24) == 127)
        return RouteIPv4(Destination, NULL, Flow);
    AddrInitIPv4(&Local, Source);
    Owner = AddrLocateInterface(&Local);
    if (!Owner)
        return NULL;
    Constraint = Owner->WeakHostSend || Owner == Loopback ? NULL : Owner;
    Hop = RouteIPv4(Destination, Constraint, Flow);
    IPDereferenceInterface(Owner);
    return Hop;
}

static PNEIGHBOR_CACHE_ENTRY
LocalHop(VOID)
{
    IP_ADDRESS Local = {0};
    PIP_INTERFACE Interface;
    PNEIGHBOR_CACHE_ENTRY Hop = NULL;

    AddrInitIPv4(&Local, LOOPBACK_ADDRESS_IPv4);
    Interface = IPLocateUnicastInterface(&Local);
    if (Interface)
    {
        if (Interface == Loopback && ReadBooleanAcquire(&Interface->Registered))
            Hop = NBLocateNeighbor(&Local, Interface);
        IPDereferenceInterface(Interface);
    }
    return Hop;
}

static PNEIGHBOR_CACHE_ENTRY
ResolveIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Interface, PIP_INTERFACE Ingress, ULONG Flow)
{
    PNEIGHBOR_CACHE_ENTRY Hop;
    PIP_INTERFACE Owner;
    ULONG Address;

    if (Destination->Type != IP_ADDRESS_V4)
        return NULL;
    Address = DN2H(Destination->Address.IPv4Address);
    if ((Address & 0xf0000000) == 0xe0000000)
        return Interface ? RouteGetMulticastRouteOnInterface(Destination, Interface) : RouteGetMulticastRoute(Destination, 0);

    if (Address >> 24 == 127)
        return LocalHop();
    Owner = AddrLocateInterface(Destination);
    if (Owner && (!Interface || Owner == Interface) && IsInterfaceAddress(Owner, Destination))
    {
        IPDereferenceInterface(Owner);
        return LocalHop();
    }
    if (!Interface && !Owner && (Address == MAXULONG || !Address))
        Owner = GetDefaultInterface();
    if (Interface || Owner)
    {
        PIP_INTERFACE If = Interface ? Interface : Owner;

        if (IsInterfaceBroadcast(If, Destination))
        {
            Hop = NBLocateNeighbor(Destination, If);
            if (!Hop)
                Hop = NBAddNeighbor(If, Destination, NULL, If->AddressLength, NUD_PERMANENT);
            if (Owner)
                IPDereferenceInterface(Owner);
            return Hop;
        }
    }
    if (Owner)
        IPDereferenceInterface(Owner);

    Hop = SelectHop(Destination, Interface, Ingress, Flow);
    if (Hop)
    {
        PIP_ADDRESS Next = &Hop->Address;
        PNEIGHBOR_CACHE_ENTRY Resolved;

        if (AddrIsUnspecified(Next) || IsInterfaceAddress(Hop->Interface, Next))
            Next = Destination;
        Resolved = NBFindOrCreateNeighbor(Hop->Interface, Next);
        NBDereferenceNeighbor(Hop);
        return Resolved;
    }
    Owner = Interface ? NULL : FindOnLinkInterface(Destination);
    if (!Owner && (!Interface || !IsInterfaceOperational(Interface) || !IsInterfaceOnLink(Interface, Destination)))
        return NULL;
    Hop = NBFindOrCreateNeighbor(Interface ? Interface : Owner, Destination);
    if (Owner)
        IPDereferenceInterface(Owner);
    return Hop;
}

PNEIGHBOR_CACHE_ENTRY
RouteIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Interface, ULONG Flow)
{
    return ResolveIPv4(Destination, Interface, NULL, Flow);
}

PNEIGHBOR_CACHE_ENTRY
RouteForwardIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Ingress, ULONG Flow)
{
    ASSERT(Ingress);
    return ResolveIPv4(Destination, NULL, Ingress, Flow);
}

PNEIGHBOR_CACHE_ENTRY RouteGetRouteOnInterface(PIP_ADDRESS Destination, PIP_INTERFACE Interface)
{
    return RouteIPv4(Destination, Interface, 0);
}

PNEIGHBOR_CACHE_ENTRY RouteGetRouteFromSource(PIP_ADDRESS Destination, PIP_INTERFACE Source)
{
    return RouteIPv4(Destination, Source->WeakHostSend || Source == Loopback ? NULL : Source, 0);
}

PNEIGHBOR_CACHE_ENTRY RouteGetRouteToDestination(PIP_ADDRESS Destination)
{
    return RouteIPv4(Destination, NULL, 0);
}

NTSTATUS RouterStartup(VOID)
{
    UINT i;

    KeInitializeSpinLock(&RouteLock);
    for (i = 0; i < IP4_BUCKETS; i++)
        InitializeListHead(&Routes[i]);
    RtlZeroMemory(PrefixCount, sizeof(PrefixCount));
    return STATUS_SUCCESS;
}

NTSTATUS RouterShutdown(VOID)
{
    Purge(NULL, NULL, FALSE, FALSE);
    return STATUS_SUCCESS;
}
