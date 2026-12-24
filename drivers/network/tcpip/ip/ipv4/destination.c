/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 local delivery and forwarding eligibility
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

BOOLEAN
IPv4AcceptDestination(PIP_INTERFACE Interface, PIP_ADDRESS Destination, PBOOLEAN Forward)
{
    PIP_INTERFACE Owner;
    ULONG Address = DN2H(Destination->Address.IPv4Address);
    BOOLEAN Accept;

    *Forward = FALSE;
    if (Interface == Loopback || Address == 0xFFFFFFFF || (Address & 0xF0000000) == 0xE0000000)
        return TRUE;
    if ((Address >> 24) == 127)
        return FALSE;
    if (AddrIsUnspecified(&Interface->Unicast) || IsInterfaceAddress(Interface, Destination) ||
        IsInterfaceBroadcast(Interface, Destination))
        return TRUE;

    Owner = AddrLocateInterface(Destination);
    if (Owner)
    {
        Accept = Owner == Interface || Interface->WeakHostReceive;
        IPDereferenceInterface(Owner);
        return Accept;
    }
    *Forward = Interface->Forwarding;
    return FALSE;
}
