/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Project link counters, interface attributes and IPv4 neighbors for transport queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ipifcons.h>

TDI_STATUS
InfoTdiQueryGetInterfaceMIB(TDIEntityID Id, PIP_INTERFACE Interface, PNDIS_BUFFER Output, PUINT Length)
{
    union
    {
        IFEntry Row;
        UCHAR Bytes[FIELD_OFFSET(IFEntry, if_descr) + MAX_IFDESCR_LEN];
    } Result;
    PSEND_RECV_STATS Stats;
    IFEntry *Row = &Result.Row;
    NTSTATUS Status;
    UINT Speed;
    PCHAR Name = (PCHAR)Result.Bytes + FIELD_OFFSET(IFEntry, if_descr);

    UNREFERENCED_PARAMETER(Id);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Interface || Interface->AddressLength > sizeof(Row->if_physaddr))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Result, sizeof(Result));
    Stats = &Interface->Stats;
    Row->if_index = Interface->Index;
    Row->if_type = Interface == Loopback ? IF_TYPE_SOFTWARE_LOOPBACK :
                   Interface->Wireless ? IF_TYPE_IEEE80211 : IF_TYPE_ETHERNET_CSMACD;
    Row->if_mtu = ReadULongAcquire((const volatile ULONG *)&Interface->MTU);
    Row->if_physaddrlen = Interface->AddressLength;
    if (Row->if_physaddrlen)
        RtlCopyMemory(Row->if_physaddr, Interface->Address, Row->if_physaddrlen);
    GetInterfaceSpeed(Interface, &Speed);
    Row->if_speed = Speed;
    GetInterfaceConnectionStatus(Interface, &Row->if_operstatus);
    Row->if_adminstatus = ReadBooleanAcquire(&Interface->Registered) ? 1 : 2;
    Row->if_inoctets = (ULONG)InterlockedCompareExchange64(&Stats->InBytes, 0, 0);
    Row->if_outoctets = (ULONG)InterlockedCompareExchange64(&Stats->OutBytes, 0, 0);
    Row->if_inucastpkts = ReadULongAcquire((const volatile ULONG *)&Stats->InUnicast);
    Row->if_innucastpkts = ReadULongAcquire((const volatile ULONG *)&Stats->InNUnicast);
    Row->if_indiscards = ReadULongAcquire((const volatile ULONG *)&Stats->InDiscarded);
    Row->if_inerrors = ReadULongAcquire((const volatile ULONG *)&Stats->InErrors);
    Row->if_inunknownprotos = ReadULongAcquire((const volatile ULONG *)&Stats->InDiscardedUnknownProto);
    Row->if_outucastpkts = ReadULongAcquire((const volatile ULONG *)&Stats->OutUnicast);
    Row->if_outnucastpkts = ReadULongAcquire((const volatile ULONG *)&Stats->OutNUnicast);
    Row->if_outdiscards = ReadULongAcquire((const volatile ULONG *)&Stats->OutDiscarded);
    Row->if_outerrors = ReadULongAcquire((const volatile ULONG *)&Stats->OutErrors);
    Status = GetInterfaceName(Interface, Name, MAX_IFDESCR_LEN);
    if (!NT_SUCCESS(Status))
        return Status;
    Row->if_descrlen = (ULONG)strlen(Name);
    ASSERT(Row->if_descrlen < MAX_IFDESCR_LEN);
    return InfoCopyOut((PCHAR)Result.Bytes, FIELD_OFFSET(IFEntry, if_descr) + Row->if_descrlen, Output, Length);
}

TDI_STATUS
InfoTdiQueryGetIFInfo(PVOID Context, PNDIS_BUFFER Output, PUINT Length)
{
    union
    {
        IPInterfaceInfo Row;
        UCHAR Bytes[FIELD_OFFSET(IPInterfaceInfo, iii_addr) + MAX_PHYSADDR_SIZE];
    } Result;
    PIP_INTERFACE Interface;
    IP_ADDRESS Local;
    UINT Size, Speed;

    if (!Context)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Result, sizeof(Result));
    AddrInitIPv4(&Local, *(UNALIGNED ULONG *)Context);
    Interface = AddrLocateInterface(&Local);
    if (!Interface)
        return STATUS_INVALID_ADDRESS;
    Size = Interface->AddressLength;
    Result.Row.iii_mtu = ReadULongAcquire((const volatile ULONG *)&Interface->MTU);
    GetInterfaceSpeed(Interface, &Speed);
    Result.Row.iii_speed = Speed;
    Result.Row.iii_addrlength = Size;
    if (Size && Size <= MAX_PHYSADDR_SIZE)
        RtlCopyMemory(Result.Bytes + FIELD_OFFSET(IPInterfaceInfo, iii_addr), Interface->Address, Size);
    IPDereferenceInterface(Interface);
    if (Size > MAX_PHYSADDR_SIZE)
        return STATUS_INVALID_PARAMETER;
    return InfoCopyOut((PCHAR)Result.Bytes, FIELD_OFFSET(IPInterfaceInfo, iii_addr) + Size, Output, Length);
}
