/*
 * PROJECT:     LiberNT Winsock helper for TCP/IP
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The IPv4 interfaces of this machine as Winsock describes and selects them
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include "interfaces.h"

/* Smaller selectors are the index of an interface, the others one of its addresses */
#define FIRST_ADDRESS 0x01000000

/* An address that is still being checked, or that another machine has, is not there for a socket */
static BOOLEAN
IsUsable(
    _In_ const MIB_UNICASTIPADDRESS_ROW *Row)
{
    return Row->DadState == IpDadStatePreferred || Row->DadState == IpDadStateDeprecated;
}

static int
__cdecl
CompareRows(
    const void *First,
    const void *Second)
{
    const MIB_UNICASTIPADDRESS_ROW *Left = First, *Right = Second;
    ULONG LeftAddress = ntohl(Left->Address.Ipv4.sin_addr.s_addr), RightAddress = ntohl(Right->Address.Ipv4.sin_addr.s_addr);

    if (Left->InterfaceIndex != Right->InterfaceIndex)
        return Left->InterfaceIndex < Right->InterfaceIndex ? -1 : 1;
    return LeftAddress < RightAddress ? -1 : LeftAddress > RightAddress;
}

/* TODO: IFF_POINTTOPOINT for a link that has one neighbour only */
static VOID
DescribeInterface(
    _In_ const MIB_UNICASTIPADDRESS_ROW *Row,
    _Out_ LPINTERFACE_INFO Info)
{
    MIB_IF_ROW2 Interface = { .InterfaceIndex = Row->InterfaceIndex };
    ULONG Mask = 0;

    RtlZeroMemory(Info, sizeof(*Info));
    Info->iiFlags = IFF_MULTICAST;
    Info->iiAddress.AddressIn.sin_family = AF_INET;
    Info->iiAddress.AddressIn.sin_addr = Row->Address.Ipv4.sin_addr;
    ConvertLengthToIpv4Mask(Row->OnLinkPrefixLength, &Mask);
    Info->iiNetmask.AddressIn.sin_family = AF_INET;
    Info->iiNetmask.AddressIn.sin_addr.s_addr = Mask;

    if (GetIfEntry2(&Interface) == NO_ERROR && Interface.OperStatus == IfOperStatusUp)
        Info->iiFlags |= IFF_UP;
    if (Interface.Type == IF_TYPE_SOFTWARE_LOOPBACK)
    {
        Info->iiFlags |= IFF_LOOPBACK;
        return;
    }
    Info->iiFlags |= IFF_BROADCAST;
    Info->iiBroadcastAddress.AddressIn.sin_family = AF_INET;
    Info->iiBroadcastAddress.AddressIn.sin_addr.s_addr = INADDR_BROADCAST;
}

INT
ListInterfaces(
    _Out_writes_bytes_to_opt_(Room, *Written) PVOID Output,
    _In_ DWORD Room,
    _Out_ PDWORD Written)
{
    LPINTERFACE_INFO Infos = Output;
    PMIB_UNICASTIPADDRESS_TABLE Table;
    ULONG Usable = 0, i;
    INT Error = NO_ERROR;

    *Written = 0;
    if (GetUnicastIpAddressTable(AF_INET, &Table) != NO_ERROR)
        return WSAENETDOWN;
    for (i = 0; i < Table->NumEntries; i++)
    {
        if (IsUsable(&Table->Table[i]))
            Table->Table[Usable++] = Table->Table[i];
    }

    if (!Infos || Room / sizeof(*Infos) < Usable)
    {
        Error = WSAEFAULT;
    }
    else
    {
        qsort(Table->Table, Usable, sizeof(Table->Table[0]), CompareRows);
        for (i = 0; i < Usable; i++)
            DescribeInterface(&Table->Table[i], &Infos[i]);
        *Written = Usable * sizeof(*Infos);
    }
    FreeMibTable(Table);
    return Error;
}

/* The selector is in network order, also when it is an index. Zero leaves the choice to the transport */
INT
SelectInterface(
    _In_ ULONG Choice,
    _Out_ PULONG Index)
{
    MIB_IPINTERFACE_ROW Interface = { .Family = AF_INET, .InterfaceIndex = ntohl(Choice) };
    PMIB_UNICASTIPADDRESS_TABLE Table;
    ULONG i;

    *Index = 0;
    if (!Choice)
        return NO_ERROR;
    /* DHCP selects an interface that has no address yet */
    if (Interface.InterfaceIndex < FIRST_ADDRESS)
    {
        if (GetIpInterfaceEntry(&Interface) != NO_ERROR)
            return WSAEINVAL;
        *Index = Interface.InterfaceIndex;
        return NO_ERROR;
    }
    if (GetUnicastIpAddressTable(AF_INET, &Table) != NO_ERROR)
        return WSAENETDOWN;
    for (i = 0; i < Table->NumEntries && !*Index; i++)
    {
        const MIB_UNICASTIPADDRESS_ROW *Row = &Table->Table[i];

        if (IsUsable(Row) && Row->Address.Ipv4.sin_addr.s_addr == Choice)
            *Index = Row->InterfaceIndex;
    }
    FreeMibTable(Table);
    return *Index ? NO_ERROR : WSAEADDRNOTAVAIL;
}
