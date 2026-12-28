/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Default and explicit IPv4 multicast interface selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <nldef.h>

PIP_INTERFACE
GetDefaultInterface(VOID)
{
    PLIST_ENTRY Link;
    PIP_INTERFACE Best = NULL;
    ULONG Metric = MAXULONG;
    KIRQL Irql;

    KeAcquireSpinLock(&InterfaceListLock, &Irql);
    for (Link = InterfaceListHead.Flink; Link != &InterfaceListHead; Link = Link->Flink)
    {
        PIP_INTERFACE Candidate = CONTAINING_RECORD(Link, IP_INTERFACE, ListEntry);
        ULONG Cost;

        if (!IsInterfaceOperational(Candidate))
            continue;
        Cost = Candidate == Loopback ? MAXULONG : IPInterfaceMetric(Candidate);
        if (!Best || Cost < Metric)
        {
            Best = Candidate;
            Metric = Cost;
        }
    }
    if (Best && !IPReferenceInterface(Best))
        Best = NULL;
    KeReleaseSpinLock(&InterfaceListLock, Irql);
    return Best;
}

static PIP_INTERFACE
DefaultMulticastInterface(VOID)
{
    PIP_INTERFACE Best = NULL;
    ULONG Metric = MAXULONG;
    PLIST_ENTRY Link;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    for (Link = NetTableListHead.Flink; Link != &NetTableListHead; Link = Link->Flink)
    {
        PIP_NTE Address = CONTAINING_RECORD(Link, IP_NTE, ListEntry);
        PIP_INTERFACE Candidate = Address->Interface;
        ULONG Cost;

        ASSERT(Candidate != NULL);
        if (Address->DadState != IpDadStatePreferred || AddrIsUnspecified(&Address->Unicast) ||
            !ReadBooleanAcquire(&Candidate->Registered) || !IsInterfaceOperational(Candidate))
            continue;
        Cost = Candidate == Loopback ? MAXULONG : IPInterfaceMetric(Candidate);
        if (!Best || Cost < Metric || (Cost == Metric && Candidate->Index < Best->Index))
        {
            Best = Candidate;
            Metric = Cost;
        }
    }
    if (Best && !IPReferenceInterface(Best))
        Best = NULL;
    KeReleaseSpinLock(&NetTableListLock, Irql);
    return Best;
}

PIP_INTERFACE
GetMulticastInterface(ULONG Selector)
{
    IP_ADDRESS Address;
    ULONG Index = DN2H(Selector);

    if (!Selector)
        return DefaultMulticastInterface();
    if (Index < 0x01000000)
        return IPLocateInterfaceByIndex(Index);
    AddrInitIPv4(&Address, Selector);
    return IPLocateUnicastInterface(&Address);
}
