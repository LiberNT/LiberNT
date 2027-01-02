/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A 127.x.y.z destination is accepted on the loopback interface only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/ipv4/destination.c"
#include <hostrt.h>

#define IP4(a, b, c, d) DH2N(((ULONG)(a) << 24) | ((b) << 16) | ((c) << 8) | (d))

static IP_INTERFACE LoopbackInterface;
static int References;
PIP_INTERFACE Loopback = &LoopbackInterface;

BOOLEAN AddrIsUnspecified(PIP_ADDRESS Address) { return !Address->Address.IPv4Address; }

BOOLEAN IsInterfaceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    return Interface->Unicast.Address.IPv4Address == Address->Address.IPv4Address;
}

BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE Interface, PIP_ADDRESS Address) { return FALSE; }

PIP_INTERFACE AddrLocateInterface(PIP_ADDRESS Address)
{
    if (Address->Address.IPv4Address != IP4(127, 0, 0, 1))
        return NULL;
    References++;
    return Loopback;
}

VOID IPDereferenceInterface(PIP_INTERFACE Interface)
{
    HOST_CHECK(Interface == Loopback && References > 0);
    References--;
}

static IP_INTERFACE Card = { .Unicast = { IP_ADDRESS_V4 } };
static IP_INTERFACE WeakHost = { .Unicast = { IP_ADDRESS_V4 }, .WeakHostReceive = TRUE };
static IP_INTERFACE NoAddress = { .Unicast = { IP_ADDRESS_V4 } };
static IP_INTERFACE Router = { .Unicast = { IP_ADDRESS_V4 }, .Forwarding = TRUE };

static void Check(const char *Name, PIP_INTERFACE Interface, ULONG Destination, BOOLEAN Expected)
{
    IP_ADDRESS Address = { IP_ADDRESS_V4, { Destination } };
    BOOLEAN Forward = TRUE, Accepted;

    Accepted = IPv4AcceptDestination(Interface, &Address, &Forward);
    HOST_CHECK_MSG(Accepted == Expected, "%s, %08x: accepted %u", Name, DN2H(Destination), Accepted);
    HOST_CHECK_MSG(!Forward, "%s, %08x: forwarded", Name, DN2H(Destination));
}

int main(void)
{
    ULONG Destinations[] = { IP4(127, 0, 0, 1), IP4(127, 0, 0, 5), IP4(127, 255, 255, 255) };
    size_t i;

    Card.Unicast.Address.IPv4Address = IP4(192, 0, 2, 1);
    WeakHost.Unicast.Address.IPv4Address = IP4(192, 0, 2, 2);
    Router.Unicast.Address.IPv4Address = IP4(192, 0, 2, 3);
    for (i = 0; i < sizeof(Destinations) / sizeof(Destinations[0]); i++)
    {
        Check("loopback", Loopback, Destinations[i], TRUE);
        Check("card", &Card, Destinations[i], FALSE);
        Check("weak host card", &WeakHost, Destinations[i], FALSE);
        Check("card without address", &NoAddress, Destinations[i], FALSE);
        Check("forwarding card", &Router, Destinations[i], FALSE);
    }
    Check("card, own address", &Card, IP4(192, 0, 2, 1), TRUE);
    Check("card without address", &NoAddress, IP4(192, 0, 2, 9), TRUE);
    HOST_CHECK_MSG(References == 0, "%d references left", References);
    return HOST_CHECK_DONE();
}
