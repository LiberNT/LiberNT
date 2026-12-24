/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A 127.x.y.z destination is accepted on the loopback interface only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

typedef uint32_t ULONG;
typedef uint8_t BOOLEAN, *PBOOLEAN;
typedef struct { union { ULONG IPv4Address; } Address; } IP_ADDRESS, *PIP_ADDRESS;
typedef struct { IP_ADDRESS Unicast; BOOLEAN WeakHostReceive, Forwarding; int References; } IP_INTERFACE, *PIP_INTERFACE;

#define TRUE 1
#define FALSE 0
#define DN2H(x) __builtin_bswap32(x)
#define IP4(a, b, c, d) __builtin_bswap32(((ULONG)(a) << 24) | ((b) << 16) | ((c) << 8) | (d))
#define AddrIsUnspecified(a) ((a)->Address.IPv4Address == 0)

unsigned int HostChecks, HostCheckFailures;
static IP_INTERFACE LoopbackInterface;
static PIP_INTERFACE Loopback = &LoopbackInterface;

static BOOLEAN IsInterfaceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    return Interface->Unicast.Address.IPv4Address == Address->Address.IPv4Address;
}

static BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    (void)Interface;
    (void)Address;
    return FALSE;
}

static PIP_INTERFACE AddrLocateInterface(PIP_ADDRESS Address)
{
    if (Address->Address.IPv4Address != IP4(127, 0, 0, 1))
        return NULL;
    Loopback->References++;
    return Loopback;
}

static void IPDereferenceInterface(PIP_INTERFACE Interface)
{
    Interface->References--;
}

#include "loopback-destination.h"

static void Check(const char *Name, PIP_INTERFACE Interface, ULONG Destination, BOOLEAN Expected)
{
    IP_ADDRESS Address = { { Destination } };
    BOOLEAN Forward = TRUE, Accepted;

    Accepted = IPv4AcceptDestination(Interface, &Address, &Forward);
    HOST_CHECK_MSG(Accepted == Expected, "%s, %08x: accepted %u", Name, DN2H(Destination), Accepted);
    HOST_CHECK_MSG(!Forward, "%s, %08x: forwarded", Name, DN2H(Destination));
}

int main(void)
{
    IP_INTERFACE Card = { { { IP4(192, 0, 2, 1) } }, FALSE, FALSE, 0 };
    IP_INTERFACE WeakHost = { { { IP4(192, 0, 2, 2) } }, TRUE, FALSE, 0 };
    IP_INTERFACE NoAddress = { { { 0 } }, FALSE, FALSE, 0 };
    IP_INTERFACE Router = { { { IP4(192, 0, 2, 3) } }, FALSE, TRUE, 0 };
    ULONG Destinations[] = { IP4(127, 0, 0, 1), IP4(127, 0, 0, 5), IP4(127, 255, 255, 255) };
    size_t i;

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
    HOST_CHECK_MSG(Loopback->References == 0, "%d references left", Loopback->References);
    return HOST_CHECK_DONE();
}
