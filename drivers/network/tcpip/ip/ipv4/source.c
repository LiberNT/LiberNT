/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 address lookup and source selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <nldef.h>

PIP_NTE NteFindAddress(
    PIP_INTERFACE Interface,
    IPv4_RAW_ADDRESS Address,
    BOOLEAN UsableOnly)
{
    PLIST_ENTRY Entry;

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if ((!Interface || Nte->Interface == Interface) &&
            Nte->Unicast.Address.IPv4Address == Address &&
            (!UsableOnly || Nte->DadState == IpDadStatePreferred))
            return Nte;
    }

    return NULL;
}

PIP_INTERFACE IPLocateUnicastInterface(PIP_ADDRESS Address)
{
    PIP_INTERFACE Interface = NULL;
    KIRQL OldIrql;
    PIP_NTE Nte;

    if (Address->Type != IP_ADDRESS_V4)
        return NULL;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
    Nte = NteFindAddress(NULL, Address->Address.IPv4Address, TRUE);
    if (Nte && IPReferenceInterface(Nte->Interface))
        Interface = Nte->Interface;
    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Interface;
}

static UINT NteMatchLength(IPv4_RAW_ADDRESS Address1, IPv4_RAW_ADDRESS Address2)
{
    ULONG Difference = DN2H(Address1) ^ DN2H(Address2);
    UINT Length = 0;

    while (Length < 32 && !(Difference & (0x80000000 >> Length)))
        Length++;

    return Length;
}

BOOLEAN GetInterfaceSourceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Destination,
                                  PIP_ADDRESS NextHop, PIP_ADDRESS Source)
{
    BOOLEAN OffLink, OnLink, BestOnLink = FALSE;
    UINT Match, BestMatch = 0;
    PIP_NTE Best = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    OffLink = NextHop && NextHop->Type == IP_ADDRESS_V4 &&
              !AddrIsUnspecified(NextHop) && !AddrIsEqual(NextHop, Destination);

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->DadState != IpDadStatePreferred)
            continue;
        if ((Nte->Interface == Interface || Interface == Loopback) && AddrIsEqual(&Nte->Unicast, Destination))
        {
            Best = Nte;
            break;
        }
        if (Nte->Interface != Interface)
            continue;

        OnLink = HasPrefix(Destination, &Nte->Unicast, AddrCountPrefixBits(&Nte->Netmask));
        Match = OffLink ? NteMatchLength(Nte->Unicast.Address.IPv4Address, NextHop->Address.IPv4Address) : 0;

        if (!Best || (OnLink && !BestOnLink) || (OnLink == BestOnLink && Match > BestMatch))
        {
            Best = Nte;
            BestOnLink = OnLink;
            BestMatch = Match;
        }
    }

    if (Best)
        *Source = Best->Unicast;
    else
        *Source = Interface->Unicast;

    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Best != NULL;
}
