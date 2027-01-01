/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UDP ancillary data validation and route selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/datagram/options.c"
#include <hostrt.h>

PIP_INTERFACE Loopback;
static IP_INTERFACE Selected, Other;
static NEIGHBOR_CACHE_ENTRY Paths[2];
static ULONG Required;
static UINT Visits, Released;
static BOOLEAN Pin;

NTSTATUS UDPLocatePktInfoInterface(const UDP_SEND_CONTROL *Control, PIP_INTERFACE *Interface)
{
    *Interface = Pin ? &Selected : NULL;
    return STATUS_SUCCESS;
}

PIP_INTERFACE IPLocateUnicastInterface(PIP_ADDRESS Address) { return NULL; }
PIP_INTERFACE GetMulticastInterface(ULONG Selector) { return NULL; }
VOID IPDereferenceInterface(PIP_INTERFACE Interface) { HOST_CHECK(Interface == &Selected); }
VOID NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY N) { HOST_CHECK(N == Paths); Released++; }
PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRoute(PIP_ADDRESS Address, ULONG Selector) { return NULL; }
PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRouteOnInterface(PIP_ADDRESS Address, PIP_INTERFACE Interface) { return NULL; }

PNEIGHBOR_CACHE_ENTRY RouteIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Interface, ULONG Flow)
{
    HOST_CHECK(Flow == Required);
    HOST_CHECK(Interface == (Visits ? &Selected : NULL));
    HOST_CHECK(Visits < 2);
    return &Paths[Visits++];
}

static void CheckRoute(void)
{
    UDP_SEND_CONTROL Control = {0};
    IP_ADDRESS Local = {0}, Destination = {0};
    PNEIGHBOR_CACHE_ENTRY Hop = NULL;
    NTSTATUS Status;

    Control.PktInfo = TRUE;
    AddrInitIPv4(&Control.Source, 0);
    AddrInitIPv4(&Destination, DH2N(0xc0000201));
    Paths[0].Interface = &Other;
    Paths[1].Interface = &Selected;
    for (unsigned i = 0; i < 2; i++)
    {
        Pin = i;
        Required = 0x12131415 + i;
        Visits = Released = 0;
        Status = UDPRoutePktInfo(&Control, 0, Required, &Destination, FALSE, FALSE, &Local, &Hop);
        HOST_CHECK(NT_SUCCESS(Status) && Hop == &Paths[i]);
        HOST_CHECK(Visits == i + 1 && Released == i);
    }
}

static void Check(LONG Type, BOOLEAN V6)
{
    struct
    {
        TDI_CMSGHDR First;
        ULONG_PTR Value;
        TDI_CMSGHDR Short;
    } Data = {0};
    TDI_CONNECTION_INFORMATION Info = {.Options = &Data, .OptionsLength = sizeof(Data)};
    UDP_SEND_CONTROL Control;
    NTSTATUS Status;

    Data.First.cmsg_level = Data.Short.cmsg_level = V6 ? WS_IPPROTO_IPV6 : WS_IPPROTO_IP;
    Data.First.cmsg_type = Type == WS_IP_HOPLIMIT ? WS_IP_ECN : WS_IP_HOPLIMIT;
    Data.First.cmsg_len = TDI_CMSG_LEN(sizeof(LONG));
    Data.Value = 2;
    Data.Short.cmsg_type = Type;
    Data.Short.cmsg_len = TDI_CMSG_LEN(0);
    Status = UDPParseSendControl(&Info, FALSE, V6, &Control);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!Control.DontFragmentSet && !Control.DontFragment);
    if (Type == WS_IP_HOPLIMIT)
        HOST_CHECK(!Control.HopLimit && !Control.Ttl);
    else
        HOST_CHECK(!Control.Ecn);
    Info.OptionsLength = sizeof(Data) - sizeof(Data.Short);
    Status = UDPParseSendControl(&Info, FALSE, V6, &Control);
    HOST_CHECK(NT_SUCCESS(Status));
    if (Type == WS_IP_HOPLIMIT)
        HOST_CHECK(Control.Ecn == 2);
    else
        HOST_CHECK(Control.HopLimit && Control.Ttl == 2);
}

int main(void)
{
    for (unsigned i = 0; i < 2; i++)
    {
        Check(WS_IP_DONTFRAGMENT, i);
        Check(WS_IP_HOPLIMIT, i);
        Check(WS_IP_ECN, i);
    }
    CheckRoute();
    return HOST_CHECK_DONE();
}
