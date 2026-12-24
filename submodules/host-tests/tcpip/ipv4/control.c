/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check UDP ancillary data validation and route selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */


#include "precomp.h"
#include <ticonsts.h>

typedef uintptr_t ULONG_PTR;
typedef LONG *PLONG;
typedef struct { PVOID Options; LONG OptionsLength; } TDI_CONNECTION_INFORMATION, *PTDI_CONNECTION_INFORMATION;
typedef struct { size_t cmsg_len; LONG cmsg_level, cmsg_type; } TDI_CMSGHDR;
typedef PVOID PDATAGRAM_SEND_REQUEST, PADDRESS_FILE, PDEVICE_OBJECT, PIRP, PIO_STACK_LOCATION;

#define MAXUCHAR UINT8_MAX
#define MINLONG INT32_MIN
#define MAXLONG INT32_MAX
#define TYPE_ALIGNMENT(t) _Alignof(t)
#define TDI_CMSGHDR_ALIGN(n) (((n) + _Alignof(TDI_CMSGHDR) - 1) & ~(_Alignof(TDI_CMSGHDR) - 1))
#define TDI_CMSG_DATA(h) ((PUCHAR)((h) + 1))
#define TDI_CMSG_LEN(n) (sizeof(TDI_CMSGHDR) + (n))

#include <udp.h>
#define UDP_MAX_SEND_MSG_SIZE (65535 - sizeof(IPv4_HEADER) - sizeof(UDP_HEADER))
#define UDP_MAX_SEND_MSG_SIZE6 (65535 - sizeof(UDP_HEADER))
#define STATUS_INVALID_ADDRESS (-7)

PIP_INTERFACE Loopback;
static IP_INTERFACE Selected, Other;
static NEIGHBOR_CACHE_ENTRY Paths[2];
static ULONG Required;
static UINT Visits, Released;
static BOOLEAN Pin;

static NTSTATUS UDPLocatePktInfoInterface(const UDP_SEND_CONTROL *Control, PIP_INTERFACE *Interface)
{
    *Interface = Pin ? &Selected : NULL;
    return STATUS_SUCCESS;
}

PIP_INTERFACE IPLocateUnicastInterface(PIP_ADDRESS Address) { return NULL; }
PIP_INTERFACE GetMulticastInterface(ULONG Selector) { return NULL; }
VOID IPDereferenceInterface(PIP_INTERFACE Interface) { ASSERT(Interface == &Selected); }
VOID NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY N) { ASSERT(N == Paths); Released++; }
PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRoute(PIP_ADDRESS Address, ULONG Selector) { return NULL; }
PNEIGHBOR_CACHE_ENTRY RouteGetMulticastRouteOnInterface(PIP_ADDRESS Address, PIP_INTERFACE Interface) { return NULL; }

PNEIGHBOR_CACHE_ENTRY RouteIPv4(PIP_ADDRESS Destination, PIP_INTERFACE Interface, ULONG Flow)
{
    ASSERT(Flow == Required);
    ASSERT(Interface == (Visits ? &Selected : NULL));
    ASSERT(Visits < 2);
    return &Paths[Visits++];
}

#include "udp-control.h"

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
        ASSERT(NT_SUCCESS(Status) && Hop == &Paths[i]);
        ASSERT(Visits == i + 1 && Released == i);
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
    TDI_CONNECTION_INFORMATION Info = {&Data, sizeof(Data)};
    UDP_SEND_CONTROL Control;
    NTSTATUS Status;

    Data.First.cmsg_level = Data.Short.cmsg_level = V6 ? WS_IPPROTO_IPV6 : WS_IPPROTO_IP;
    Data.First.cmsg_type = Type == WS_IP_HOPLIMIT ? WS_IP_ECN : WS_IP_HOPLIMIT;
    Data.First.cmsg_len = TDI_CMSG_LEN(sizeof(LONG));
    Data.Value = 2;
    Data.Short.cmsg_type = Type;
    Data.Short.cmsg_len = TDI_CMSG_LEN(0);
    Status = UDPParseSendControl(&Info, FALSE, V6, &Control);
    ASSERT(Status == STATUS_INVALID_PARAMETER);
    ASSERT(!Control.DontFragmentSet && !Control.DontFragment);
    if (Type == WS_IP_HOPLIMIT)
        ASSERT(!Control.HopLimit && !Control.Ttl);
    else
        ASSERT(!Control.Ecn);
    Info.OptionsLength = sizeof(Data) - sizeof(Data.Short);
    Status = UDPParseSendControl(&Info, FALSE, V6, &Control);
    ASSERT(NT_SUCCESS(Status));
    if (Type == WS_IP_HOPLIMIT)
        ASSERT(Control.Ecn == 2);
    else
        ASSERT(Control.HopLimit && Control.Ttl == 2);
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
    puts("UDP control validation and packet information routing passed");
    return 0;
}
