/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify longest match, route ownership and flow affinity
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "routes.h"

static UINT Pick(ULONG Destination)
{
    IP_ADDRESS Address = {0};
    PNEIGHBOR_CACHE_ENTRY Neighbor;

    AddrInitIPv4(&Address, DH2N(Destination));
    Neighbor = RouterGetRoute(&Address);
    HOST_CHECK(Neighbor);
    NBDereferenceNeighbor(Neighbor);
    return (UINT)(Neighbor - Hops);
}

static VOID CheckLocal(void)
{
    IP_INTERFACE Local = {0}, Adapter = {0};
    IP_NTE Addresses[2] = {0};
    IP_ADDRESS Source = {0};
    PNEIGHBOR_CACHE_ENTRY Hop;

    Loopback = &Local;
    Local.Registered = Adapter.Registered = TRUE;
    AddrInitIPv4(&Local.Unicast, DH2N(0x7f000001));
    AddrInitIPv4(&Adapter.Unicast, DH2N(0xc0000201));
    Addresses[0].Interface = &Local;
    Addresses[1].Interface = &Adapter;
    for (UINT i = 0; i < 2; i++)
    {
        Addresses[i].Unicast = Addresses[i].Interface->Unicast;
        Addresses[i].DadState = IpDadStatePreferred;
        InsertTailList(&NetTableListHead, &Addresses[i].ListEntry);
    }
    Hops[0].Interface = &Local;
    Hops[0].Address = Local.Unicast;
    Hops[0].RefCount = 1;
    Hop = RouteIPv4(&Adapter.Unicast, NULL, 0);
    HOST_CHECK(Hop == Hops && !References);
    GetInterfaceSourceAddress(Hop->Interface, &Adapter.Unicast, &Hop->Address, &Source);
    HOST_CHECK(AddrIsEqual(&Source, &Adapter.Unicast));
    NBDereferenceNeighbor(Hop);
    IP_INTERFACE Other = {0};
    Other.Registered = TRUE;
    Hop = RouteIPv4(&Adapter.Unicast, &Other, 0);
    HOST_CHECK(!Hop && !References);
    Hop = RouteIPv4(&Adapter.Unicast, &Adapter, 0);
    HOST_CHECK(Hop == Hops && !References);
    NBDereferenceNeighbor(Hop);
    IP_ADDRESS Alias = {0};
    AddrInitIPv4(&Alias, DH2N(0x7f000002));
    Hop = RouteIPv4(&Alias, NULL, 0);
    HOST_CHECK(Hop == Hops && !References);
    NBDereferenceNeighbor(Hop);
    Local.Registered = FALSE;
    Hop = RouteIPv4(&Adapter.Unicast, NULL, 0);
    HOST_CHECK(!Hop && !References);
    Loopback = NULL;
    InitializeListHead(&NetTableListHead);
}

static VOID CheckDelete(void)
{
    IP_INTERFACE Links[2] = {0};
    IP_ADDRESS Zero = {0}, Mask = {0};
    ULONG Previous;

    AddrInitIPv4(&Zero, 0);
    AddrInitIPv4(&Mask, DH2N(0xff000000));
    for (UINT i = 0; i < 2; i++)
    {
        Links[i].Registered = TRUE;
        Links[i].Index = i + 1;
        Hops[i].Interface = &Links[i];
        Hops[i].RefCount = 1;
        AddrInitIPv4(&Hops[i].Address, 123);
        HOST_CHECK(RouterAddRoute(&Zero, &Zero, &Hops[i], 1));
    }
    HOST_CHECK(RouterAddRoute(&Zero, &Mask, &Hops[1], 1));
    Previous = Changes;
    HOST_CHECK(RouterRemoveRoute(&Links[1], &Zero, &Zero, &Hops[1].Address) == STATUS_SUCCESS);
    HOST_CHECK(Changes == Previous + 1);
    HOST_CHECK(RouterRemoveRoute(&Links[1], &Zero, &Zero, &Hops[1].Address) == STATUS_NOT_FOUND);
    HOST_CHECK(Changes == Previous + 1);
    HOST_CHECK(CountFIBs(&Links[0]) == 1 && CountFIBs(&Links[1]) == 1);
    HOST_CHECK(Pick(0x00000001) == 1 && Pick(0x01000001) == 0);
    RouterShutdown();
    HOST_CHECK(Hops[0].RefCount == 1 && Hops[1].RefCount == 1);
    HOST_CHECK(!Allocations);
}

static VOID CheckDistinctPaths(void)
{
    IP_INTERFACE Links[2] = {0};
    IP_ADDRESS Zero = {0}, Destination = {0};
    UINT Count[2] = {0};
    NTSTATUS Status = RouterStartup();

    HOST_CHECK(NT_SUCCESS(Status));
    AddrInitIPv4(&Zero, 0);
    AddrInitIPv4(&Destination, DH2N(0xcb007109));
    for (UINT i = 0; i < 2; i++)
    {
        BOOLEAN Added;

        Links[i].Registered = TRUE;
        Links[i].Index = i ? 106 : 2;
        Hops[i].Interface = &Links[i];
        Hops[i].RefCount = 1;
        AddrInitIPv4(&Hops[i].Address, DH2N(i ? 0x0ad51c27 : 0x0a000001));
        Added = RouterAddRoute(&Zero, &Zero, &Hops[i], 1);
        HOST_CHECK(Added);
    }
    Links[0].Forwarding = Links[1].Forwarding = TRUE;
    for (UINT i = 0; i < 4096; ++i)
    {
        ULONG Flow = RouteFlowKey(0, IPPROTO_TCP, (USHORT)(i + 1), 443);
        PNEIGHBOR_CACHE_ENTRY Hop = RouteIPv4(&Destination, NULL, Flow);

        HOST_CHECK(Hop == Hops || Hop == Hops + 1);
        ++Count[Hop - Hops];
        NBDereferenceNeighbor(Hop);
    }
    for (UINT i = 0; i < 2; ++i)
    {
        IP_INTERFACE Input = {0};
        IP_INTERFACE *Ingress = i ? &Input : &Links[0];

        Ingress->Forwarding = TRUE;
        Links[0].Forwarding = !i;
        for (UINT j = 0; j < 256; ++j)
        {
            ULONG Flow = RouteFlowKey(1, IPPROTO_UDP, (USHORT)j, 53);
            PNEIGHBOR_CACHE_ENTRY Hop = RouteForwardIPv4(&Destination, Ingress, Flow);

            HOST_CHECK(Hop == Hops + 1);
            NBDereferenceNeighbor(Hop);
        }
    }
    printf("distinct interface and gateway pairs %u %u\n", Count[0], Count[1]);
    RouterShutdown();
    HOST_CHECK(!Allocations);
    HOST_CHECK(Hops[0].RefCount == 1);
    HOST_CHECK(Hops[1].RefCount == 1);
    HOST_CHECK(Count[0] > 1700 && Count[1] > 1700);
}

int main(void)
{
    IP_INTERFACE Links[3] = {0};
    IP_ADDRESS Zero = {0};
    UINT Count[3] = {0};

    UINT Original[4096];
    IP_ADDRESS Target = {0}, Mask = {0};
    FIB_ENTRY Snapshot[2];
    PNEIGHBOR_CACHE_ENTRY Hop;

    InitializeListHead(&NetTableListHead);
    HOST_CHECK(NT_SUCCESS(RouterStartup()));
    CheckLocal();
    AddrInitIPv4(&Zero, 0);
    for (UINT i = 0; i < 4; i++)
    {
        PIP_INTERFACE If = &Links[i % 3];
        If->Registered = TRUE;
        If->Index = i % 3 + 1;
        If->ManualMetric = TRUE;
        If->InterfaceMetric = 10;
        Hops[i].Interface = If;
        Hops[i].RefCount = 1;
        AddrInitIPv4(&Hops[i].Address, DH2N(0xc0000201 + i));
        if (i < 3)
            HOST_CHECK(RouterAddRoute(&Zero, &Zero, &Hops[i], 20));
    }
    for (UINT i = 0; i < 4096; i++)
    {
        UINT Hop = Pick(0xc6330000 + i);
        HOST_CHECK(Hop < 3);
        HOST_CHECK(Pick(0xc6330000 + i) == Hop);
        Original[i] = Hop;
        Count[Hop]++;
    }
    printf("ECMP %u %u %u\n", Count[0], Count[1], Count[2]);
    for (UINT i = 0; i < 3; i++)
        HOST_CHECK(Count[i] > 1100 && Count[i] < 1600);
    HOST_CHECK(CopyFIBs(NULL, Snapshot, 2) == 3);
    for (UINT i = 0; i < 2; i++)
        NBDereferenceNeighbor(Snapshot[i].Router);
    Links[1].Context = &Links[1];
    for (UINT i = 0; i < 4096; i++)
    {
        UINT Next = Pick(0xc6330000 + i);
        HOST_CHECK(Next != 1 && (Original[i] == 1 || Next == Original[i]));
    }
    Links[1].Context = NULL;
    RouterRemoveRoutesForInterface(&Links[0]);
    HOST_CHECK(RouterAddRoute(&Zero, &Zero, &Hops[0], 20));
    for (UINT i = 0; i < 4096; i++)
        HOST_CHECK(Pick(0xc6330000 + i) == Original[i]);

    AddrInitIPv4(&Target, DH2N(0xcb007109));
    AddrInitIPv4(&Mask, MAXULONG);
    HostPoolFailAfter = 0;
    HOST_CHECK(!RouterAddRoute(&Target, &Mask, &Hops[1], 1));
    HostPoolFailAfter = -1;
    HOST_CHECK(CountFIBs(NULL) == 3);
    HOST_CHECK(RouterAddRoute(&Target, &Mask, &Hops[1], MAXULONG));
    HOST_CHECK(Pick(0xcb007109) == 1);
    HOST_CHECK(RouterRemoveRoute(&Links[1], &Target, &Mask, &Hops[1].Address) == STATUS_SUCCESS);
    HOST_CHECK(RouterSetRouteMetricV4(&Links[1], 0, 0, Hops[1].Address.Address.IPv4Address, MAXULONG) == STATUS_SUCCESS);
    Links[0].DisableDefaultRoutes = TRUE;
    HOST_CHECK(Pick(0xcb007109) == 2);
    Links[0].DisableDefaultRoutes = FALSE;
    HOST_CHECK(RouterCreateRoute(&Zero, &Zero, &Hops[0].Address, &Links[0], 20) == STATUS_DUPLICATE_OBJECTID);
    HOST_CHECK(RouterCreateRoute(&Zero, &Zero, &Hops[3].Address, &Links[0], 20) == STATUS_SUCCESS);
    memset(Count, 0, sizeof(Count));
    for (UINT i = 0; i < 4096; i++)
    {
        ULONG Flow = RouteFlowKey(1, IPPROTO_TCP, (USHORT)i, 443);
        Hop = RouteIPv4(&Target, &Links[0], Flow);
        HOST_CHECK(Hop == Hops || Hop == Hops + 3);
        Count[Hop == Hops]++;
        NBDereferenceNeighbor(Hop);
    }
    HOST_CHECK(Count[0] > 1700 && Count[1] > 1700);
    printf("one destination, two gateways on one interface %u %u\n", Count[0], Count[1]);
    HOST_CHECK(RouterRemoveRoute(&Links[0], &Zero, &Zero, &Hops[3].Address) == STATUS_SUCCESS);
    HOST_CHECK(RouterSetAdvertisedRoute(&Links[0], &Hops[3].Address, 1, 10));
    HOST_CHECK(Pick(0xcb007109) == 3);
    HostSetInterruptTime(HostGetInterruptTime() + 90000000);
    HOST_CHECK(RouterSetAdvertisedRoute(&Links[0], &Hops[3].Address, 2, 2));
    HostSetInterruptTime(HostGetInterruptTime() + 10000000);
    RouterAgeAdvertisedRoutes();
    HOST_CHECK(CountFIBs(NULL) == 4);
    HostSetInterruptTime(HostGetInterruptTime() + 10000000);
    HOST_CHECK(Pick(0xcb007109) != 3);
    RouterAgeAdvertisedRoutes();
    HOST_CHECK(CountFIBs(NULL) == 3);
    AddrInitIPv4(&Mask, DH2N(0xff00ff00));
    HOST_CHECK(!RouterAddRoute(&Zero, &Mask, &Hops[1], 1));
    RouterShutdown();
    HOST_CHECK(Allocations == 0);
    for (UINT i = 0; i < 4; i++)
        HOST_CHECK(Hops[i].RefCount == 1);
    CheckDistinctPaths();
    HOST_CHECK(NT_SUCCESS(RouterStartup()));
    CheckDelete();
    return HOST_CHECK_DONE();
}
