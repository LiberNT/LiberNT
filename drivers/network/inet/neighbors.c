/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query and configure IPv4 neighbor entries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

TDI_STATUS
InfoTdiQueryGetArptableMIB(TDIEntityID Id, PIP_INTERFACE Interface, PNDIS_BUFFER Output, PUINT Length)
{
    PIPARP_ENTRY Rows = NULL;
    ULONG Count, Capacity;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Id);
    if (!Interface)
        return STATUS_INVALID_PARAMETER;
    Capacity = NBCopyNeighbors(Interface, NULL, 0);
    if (Capacity > MAXUINT / sizeof(*Rows))
        return STATUS_INTEGER_OVERFLOW;
    if (Capacity && Output && *Length >= Capacity * sizeof(*Rows))
    {
        Rows = ExAllocatePoolWithTag(NonPagedPool, Capacity * sizeof(*Rows), TDI_ENTITY_TAG);
        if (!Rows)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    Count = Rows ? NBCopyNeighbors(Interface, Rows, Capacity) : Capacity;
    if (Count > MAXUINT / sizeof(*Rows))
        Status = STATUS_INTEGER_OVERFLOW;
    else if (Count > Capacity || (Count && !Rows))
    {
        *Length = Count * sizeof(*Rows);
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
        Status = InfoCopyOut((PCHAR)Rows, Count * sizeof(*Rows), Output, Length);
    if (Rows)
        ExFreePoolWithTag(Rows, TDI_ENTITY_TAG);
    return Status;
}

TDI_STATUS
InfoTdiSetArptableMIB(PIP_INTERFACE Interface, PVOID Input, UINT Length)
{
    IPARP_ENTRY Row;
    IP_ADDRESS Address;
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    UCHAR State;

    if (!Interface || !Input || Length < sizeof(Row) || Interface == Loopback)
        return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(&Row, Input, sizeof(Row));
    if (Row.Index != Interface->Index)
        return STATUS_INVALID_PARAMETER;
    AddrInitIPv4(&Address, Row.LogAddr);
    if (Row.Type == ARP_ENTRY_INVALID)
    {
        Neighbor = NBLocateNeighbor(&Address, Interface);
        if (!Neighbor)
            return STATUS_NOT_FOUND;
        NBRemoveNeighbor(Neighbor);
    }
    else
    {
        if ((Row.Type != ARP_ENTRY_STATIC && Row.Type != ARP_ENTRY_DYNAMIC) ||
            !Row.AddrSize || Row.AddrSize > sizeof(Row.PhysAddr) || Row.AddrSize != Interface->AddressLength)
            return STATUS_INVALID_PARAMETER;
        State = Row.Type == ARP_ENTRY_STATIC ? NUD_PERMANENT : 0;
        Neighbor = NBAddNeighbor(Interface, &Address, Row.PhysAddr, Row.AddrSize, State);
        if (!Neighbor)
            return STATUS_INSUFFICIENT_RESOURCES;
        if (!NBConfigureNeighbor(Neighbor, Row.PhysAddr, State))
        {
            NBDereferenceNeighbor(Neighbor);
            return STATUS_NOT_FOUND;
        }
    }
    NBDereferenceNeighbor(Neighbor);
    return STATUS_SUCCESS;
}
