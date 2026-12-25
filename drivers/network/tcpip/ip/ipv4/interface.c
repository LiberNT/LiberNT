/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 interface selection, address lifetimes and duplicate address detection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <icmp.h>
#include <nldef.h>
#include <tcpip_undoc.h>

#define NTE_DAD_INTERVAL    1000
#define NTE_DAD_ANNOUNCE_INTERVAL 2000
#define NTE_DAD_ANNOUNCE_COUNT    2
#define NTE_DAD_BATCH       16

static PIP_NTE NteFindPrefix(
    PIP_NTE Nte)
{
    IPv4_RAW_ADDRESS Mask = Nte->Netmask.Address.IPv4Address;
    PLIST_ENTRY Entry;

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Other = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Other != Nte && Other->Interface == Nte->Interface &&
            Other->Netmask.Address.IPv4Address == Mask &&
            !((Other->Unicast.Address.IPv4Address ^ Nte->Unicast.Address.IPv4Address) & Mask))
            return Other;
    }

    return NULL;
}

static BOOLEAN NteIsSubnetBroadcast(
    IPv4_RAW_ADDRESS Address)
{
    PLIST_ENTRY Entry;

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Broadcast.Address.IPv4Address == Address)
            return TRUE;
    }

    return FALSE;
}

static VOID NteRefreshInterface(
    PIP_INTERFACE Interface)
{
    PLIST_ENTRY Entry;

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface == Interface && Nte->DadState == IpDadStatePreferred)
        {
            Interface->Netmask = Nte->Netmask;
            Interface->Broadcast = Nte->Broadcast;
            Interface->Unicast = Nte->Unicast;
            return;
        }
    }

    AddrInitIPv4(&Interface->Unicast, 0);
    AddrInitIPv4(&Interface->Netmask, 0);
    AddrInitIPv4(&Interface->Broadcast, 0xFFFFFFFF);
}

NTSTATUS
GetInterfaceIPv4Address(PIP_INTERFACE Interface, ULONG Kind, PULONG Value)
{
    PIP_ADDRESS Address;
    KIRQL Irql;

    switch (Kind)
    {
        case ADE_UNICAST: Address = &Interface->Unicast; break;
        case ADE_ADDRMASK: Address = &Interface->Netmask; break;
        case ADE_BROADCAST: Address = &Interface->Broadcast; break;
        case ADE_POINTOPOINT: Address = &Interface->PointToPoint; break;
        default: return STATUS_INVALID_PARAMETER;
    }
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    *Value = Address->Address.IPv4Address;
    KeReleaseSpinLock(&NetTableListLock, Irql);
    return STATUS_SUCCESS;
}

UINT
CountInterfaces(VOID)
{
    PLIST_ENTRY Entry;
    KIRQL Irql;
    UINT Count = 0;

    KeAcquireSpinLock(&InterfaceListLock, &Irql);
    for (Entry = InterfaceListHead.Flink; Entry != &InterfaceListHead; Entry = Entry->Flink)
        ++Count;
    KeReleaseSpinLock(&InterfaceListLock, Irql);
    return Count;
}

NTSTATUS
GetInterfaceSpeed(PIP_INTERFACE Interface, PUINT Speed)
{
    *Speed = Interface->Speed;
    return STATUS_SUCCESS;
}

NTSTATUS
GetInterfaceName(PIP_INTERFACE Interface, PCHAR Buffer, UINT Capacity)
{
    PCUNICODE_STRING Name = Interface->Description.Length ? &Interface->Description : &Interface->Name;
    ANSI_STRING Output;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Capacity)
        return STATUS_BUFFER_TOO_SMALL;
    Buffer[0] = 0;
    if (!Name->Length)
        return STATUS_SUCCESS;
    Output.Buffer = Buffer;
    Output.Length = 0;
    Output.MaximumLength = (USHORT)min(Capacity, MAXUSHORT);
    return RtlUnicodeStringToAnsiString(&Output, Name, FALSE);
}

VOID
GetInterfaceConnectionStatus(PIP_INTERFACE Interface, PULONG Status)
{
    PLAN_ADAPTER Adapter = Interface->Context;

    if (!Adapter || ReadUCharAcquire(&Adapter->State) == LAN_STATE_STARTED)
        *Status = MIB_IF_OPER_STATUS_OPERATIONAL;
    else
        *Status = MIB_IF_OPER_STATUS_DISCONNECTED;
}

BOOLEAN
HasPrefix(PIP_ADDRESS Address, PIP_ADDRESS Prefix, UINT Bits)
{
    const UCHAR *A = (const UCHAR *)&Address->Address;
    const UCHAR *B = (const UCHAR *)&Prefix->Address;
    UINT Bytes = Bits / 8;

    if (Address->Type != Prefix->Type || Bits > (Address->Type == IP_ADDRESS_V4 ? 32U : 128U))
        return FALSE;
    if (!RtlEqualMemory(A, B, Bytes))
        return FALSE;
    if (Bits % 8 == 0)
        return TRUE;
    return !((A[Bytes] ^ B[Bytes]) & (0xff << (8 - Bits % 8)));
}

static BOOLEAN
IsLocalSubnet(PIP_ADDRESS Address)
{
    return Address->Type == IP_ADDRESS_V4 && (DN2H(Address->Address.IPv4Address) >> 24) == 127;
}

PIP_INTERFACE
AddrLocateInterface(PIP_ADDRESS Address)
{
    PLIST_ENTRY Link;
    PIP_INTERFACE Result = NULL;
    KIRQL Irql;

    if (Address->Type != IP_ADDRESS_V4)
        return NULL;
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    for (Link = NetTableListHead.Flink; Link != &NetTableListHead; Link = Link->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Link, IP_NTE, ListEntry);

        if (Nte->DadState != IpDadStatePreferred)
            continue;
        if ((AddrIsEqual(Address, &Nte->Unicast) || AddrIsEqual(Address, &Nte->Broadcast) ||
            (Nte->Interface == Loopback && IsLocalSubnet(Address))) && IPReferenceInterface(Nte->Interface))
        {
            Result = Nte->Interface;
            break;
        }
    }
    KeReleaseSpinLock(&NetTableListLock, Irql);
    return Result;
}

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

PIP_INTERFACE
FindOnLinkInterface(PIP_ADDRESS Address)
{
    PLIST_ENTRY Link;
    PIP_INTERFACE Best = NULL;
    UINT Longest = 0;
    KIRQL Irql;

    if (Address->Type != IP_ADDRESS_V4)
        return NULL;
    KeAcquireSpinLock(&NetTableListLock, &Irql);
    for (Link = NetTableListHead.Flink; Link != &NetTableListHead; Link = Link->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Link, IP_NTE, ListEntry);
        UINT Bits;

        if (Nte->DadState != IpDadStatePreferred || !IsInterfaceOperational(Nte->Interface))
            continue;
        Bits = AddrCountPrefixBits(&Nte->Netmask);
        if (Best && Bits <= Longest)
            continue;
        if (HasPrefix(Address, &Nte->Unicast, Bits))
        {
            Best = Nte->Interface;
            Longest = Bits;
        }
    }
    if (Best && !IPReferenceInterface(Best))
        Best = NULL;
    KeReleaseSpinLock(&NetTableListLock, Irql);
    return Best;
}

PIP_INTERFACE GetMulticastInterface(ULONG Selector)
{
    ULONG HostSelector = DN2H(Selector);
    PIP_INTERFACE Interface = NULL;
    KIRQL OldIrql;
    PIP_NTE Nte;
    IF_LIST_ITER(CurrentIF);

    if (!Selector) return GetDefaultInterface();
    if (HostSelector >= 0x01000000) {
        TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
        Nte = NteFindAddress(NULL, Selector, TRUE);
        if (Nte && IPReferenceInterface(Nte->Interface)) Interface = Nte->Interface;
        TcpipReleaseSpinLock(&NetTableListLock, OldIrql);
        return Interface;
    }
    TcpipAcquireSpinLock(&InterfaceListLock, &OldIrql);
    ForEachInterface(CurrentIF) {
        if (CurrentIF->Index == HostSelector) {
            if (IPReferenceInterface(CurrentIF)) Interface = CurrentIF;
            break;
        }
    } EndFor(CurrentIF);
    TcpipReleaseSpinLock(&InterfaceListLock, OldIrql);
    return Interface;
}

BOOLEAN IsInterfaceOperational(PIP_INTERFACE Interface)
{
    ULONG OperStatus;

    GetInterfaceConnectionStatus(Interface, &OperStatus);
    return OperStatus == MIB_IF_OPER_STATUS_OPERATIONAL;
}

UINT CountInterfaceAddresses(PIP_INTERFACE Interface)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    UINT Count = 0;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, IP_NTE, ListEntry)->Interface == Interface)
            Count++;
    }

    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Count;
}

UINT CopyInterfaceAddresses(PIP_INTERFACE Interface, PIPADDR_ENTRY Entries, UINT Count)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    UINT Total = 0;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface != Interface)
            continue;

        if (Total < Count)
        {
            UINT i = Total;

            while (i > 0 && DN2H(Entries[i - 1].Addr) > DN2H(Nte->Unicast.Address.IPv4Address))
            {
                Entries[i] = Entries[i - 1];
                i--;
            }

            RtlZeroMemory(&Entries[i], sizeof(Entries[i]));
            Entries[i].Addr = Nte->Unicast.Address.IPv4Address;
            Entries[i].Index = Interface->Index;
            Entries[i].Mask = Nte->Netmask.Address.IPv4Address;
            Entries[i].BcastAddr = Nte->Broadcast.Address.IPv4Address;
        }
        Total++;
    }

    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Total;
}

BOOLEAN IsInterfaceAddress(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    KIRQL OldIrql;
    BOOLEAN Found;

    if (Address->Type != IP_ADDRESS_V4)
        return FALSE;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
    Found = NteFindAddress(Interface, Address->Address.IPv4Address, TRUE) != NULL;
    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Found;
}

BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    if (Address->Type != IP_ADDRESS_V4)
        return FALSE;

    if (Address->Address.IPv4Address == 0xFFFFFFFF)
        return TRUE;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface == Interface && AddrIsEqual(&Nte->Broadcast, Address))
        {
            Found = TRUE;
            break;
        }
    }

    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Found;
}

BOOLEAN IsInterfaceOnLink(PIP_INTERFACE Interface, PIP_ADDRESS Address)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    if (Address->Type != IP_ADDRESS_V4)
        return FALSE;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface == Interface &&
            HasPrefix(Address, &Nte->Unicast, AddrCountPrefixBits(&Nte->Netmask)))
        {
            Found = TRUE;
            break;
        }
    }

    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Found;
}

static NTSTATUS NteValidate(PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Address, IPv4_RAW_ADDRESS Netmask)
{
    ULONG HostAddress = DN2H(Address);
    ULONG HostMask = DN2H(Netmask);

    if (~HostMask & (~HostMask + 1))
        return STATUS_INVALID_PARAMETER;

    if (HostAddress == 0 || HostAddress >= 0xE0000000)
        return STATUS_INVALID_PARAMETER;

    if ((HostAddress >> 24) == 127 && Interface != Loopback)
        return STATUS_INVALID_PARAMETER;

    return STATUS_SUCCESS;
}

static VOID NteRelease(PIP_NTE Nte, PIP_NTE Successor)
{
    PIP_INTERFACE Interface = Nte->Interface;
    PNEIGHBOR_CACHE_ENTRY NCE;
    IP_ADDRESS Network;

    TCPRemoveInterfaceAddress(Nte);

    AddrWidenAddress(&Network, &Nte->Unicast, &Nte->Netmask);

    NCE = NBLocateNeighbor(&Nte->Unicast, Interface);
    if (NCE)
    {
        if (Nte->RouteOwner)
            RouterRemoveRoute(Interface, &Network, &Nte->Netmask, &Nte->Unicast);
        NBRemoveNeighbor(NCE);
        NBDereferenceNeighbor(NCE);
    }

    if (Successor)
    {
        NCE = NBLocateNeighbor(&Successor->Unicast, Interface);
        if (NCE)
        {
            RouterAddRoute(&Network, &Successor->Netmask, NCE, 1);
            NBDereferenceNeighbor(NCE);
        }
    }

    ExFreePoolWithTag(Nte, NTE_TAG);
}

NTSTATUS IPAddInterfaceAddress(PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Address,
                               IPv4_RAW_ADDRESS Netmask, PULONG Context, PULONG Instance)
{
    PNEIGHBOR_CACHE_ENTRY NCE;
    IP_ADDRESS Network;
    NTSTATUS Status;
    KIRQL OldIrql;
    PIP_NTE Nte;

    PAGED_CODE();

    Status = NteValidate(Interface, Address, Netmask);
    if (!NT_SUCCESS(Status))
        return Status;

    Nte = ExAllocatePoolZero(NonPagedPool, sizeof(IP_NTE), NTE_TAG);
    if (!Nte)
        return STATUS_INSUFFICIENT_RESOURCES;

    Nte->Interface = Interface;
    Nte->Context = Address;
    KeQuerySystemTime(&Nte->Created);
    if (Interface != Loopback && Interface->DadTransmits)
    {
        Nte->DadState = IpDadStateTentative;
        Nte->DadActive = TRUE;
        Nte->DadNext = KeQueryInterruptTime();
    }
    else
    {
        Nte->DadState = IpDadStatePreferred;
    }
    AddrInitIPv4(&Nte->Unicast, Address);
    AddrInitIPv4(&Nte->Netmask, Netmask);
    AddrInitIPv4(&Nte->Broadcast, DN2H(Netmask) >= 0xFFFFFFFE ? 0xFFFFFFFF : (Address | ~Netmask));

    ExAcquireFastMutex(&NetTableMutex);

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
    if (NteFindAddress(NULL, Address, FALSE) || NteIsSubnetBroadcast(Address))
    {
        Status = STATUS_DUPLICATE_OBJECTID;
    }
    else if (Netmask != 0xFFFFFFFF && (Address & ~Netmask) == ~Netmask)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else
    {
        Nte->RouteOwner = !NteFindPrefix(Nte);
        InsertTailList(&NetTableListHead, &Nte->ListEntry);
        NteRefreshInterface(Interface);
    }
    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&NetTableMutex);
        ExFreePoolWithTag(Nte, NTE_TAG);
        return Status;
    }

    NCE = NBAddNeighbor(Interface, &Nte->Unicast, Interface->Address,
                        Interface->AddressLength, NUD_PERMANENT);
    if (NCE)
    {
        if (Nte->RouteOwner)
        {
            AddrWidenAddress(&Network, &Nte->Unicast, &Nte->Netmask);
            if (!RouterAddRoute(&Network, &Nte->Netmask, NCE, 1))
                TI_DbgPrint(MIN_TRACE, ("Could not add route due to insufficient resources.\n"));
        }
        NBDereferenceNeighbor(NCE);
    }
    else
    {
        TI_DbgPrint(MIN_TRACE, ("Could not create NCE.\n"));
    }

    TCPAddInterfaceAddress(Nte);

    if (Nte->DadState == IpDadStatePreferred && Interface != Loopback)
        RdiscStart(Interface);

    if (Context)
        *Context = Nte->Context;
    if (Instance)
        *Instance = Nte->Instance;

    ExReleaseFastMutex(&NetTableMutex);

    TiSignalChange();
    return STATUS_SUCCESS;
}

NTSTATUS IPDeleteInterfaceAddress(ULONG Context)
{
    PIP_NTE Nte = NULL, Successor = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    PAGED_CODE();

    ExAcquireFastMutex(&NetTableMutex);

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Current = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Current->Context == Context)
        {
            Nte = Current;
            break;
        }
    }
    if (Nte)
    {
        RemoveEntryList(&Nte->ListEntry);
        NteRefreshInterface(Nte->Interface);
        if (Nte->RouteOwner && (Successor = NteFindPrefix(Nte)))
            Successor->RouteOwner = TRUE;
    }
    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    if (Nte)
        NteRelease(Nte, Successor);

    ExReleaseFastMutex(&NetTableMutex);

    if (!Nte)
        return STATUS_NOT_FOUND;
    TiSignalChange();
    return STATUS_SUCCESS;
}

VOID IPDeleteInterfaceAddresses(PIP_INTERFACE Interface)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    PIP_NTE Nte;

    PAGED_CODE();

    ExAcquireFastMutex(&NetTableMutex);

    for (;;)
    {
        Nte = NULL;

        TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
        for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
        {
            PIP_NTE Current = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

            if (Current->Interface == Interface)
            {
                Nte = Current;
                RemoveEntryList(&Nte->ListEntry);
                break;
            }
        }
        NteRefreshInterface(Interface);
        TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

        if (!Nte)
            break;

        NteRelease(Nte, NULL);
    }

    ExReleaseFastMutex(&NetTableMutex);
    TiSignalChange();
}

PIP_INTERFACE
IPLocateInterfaceByIndex(ULONG Index)
{
    PIP_INTERFACE Interface = NULL;
    KIRQL OldIrql;
    IF_LIST_ITER(IF);

    TcpipAcquireSpinLock(&InterfaceListLock, &OldIrql);
    ForEachInterface(IF) {
        if (IF->Index == Index) {
            if (IPReferenceInterface(IF))
                Interface = IF;
            break;
        }
    } EndFor(IF);
    TcpipReleaseSpinLock(&InterfaceListLock, OldIrql);
    return Interface;
}

NTSTATUS
IPQueryInterfaceV4(PIP4_INTERFACE_INFO Info)
{
    PIP_INTERFACE Interface = IPLocateInterfaceByIndex(Info->Index);

    if (!Interface)
        return STATUS_NOT_FOUND;
    Info->Metric = IPInterfaceMetric(Interface);
    Info->UseAutomaticMetric = !Interface->ManualMetric;
    Info->PhysicalMedium = Interface->PhysicalMedium;
    Info->Mtu = Interface->MTU;
    Info->RetransmitTime = Interface->RetransmitTime;
    Info->BaseReachableTime = Interface->BaseReachableTime;
    Info->ReachableTime = Interface->ReachableTime;
    Info->DadTransmits = Interface->DadTransmits;
    Info->RouterDiscoveryBehavior = Interface->RouterDiscoveryBehavior;
    Info->PathMtuDiscoveryTimeout = Interface->PathMtuDiscoveryTimeout;
    Info->LinkLocalAddressTimeout = Interface->LinkLocalAddressTimeout;
    Info->SitePrefixLength = Interface->SitePrefixLength;
    RtlCopyMemory(Info->ZoneIndices, Interface->ZoneIndices, sizeof(Info->ZoneIndices));
    Info->Forwarding = ReadBooleanAcquire(&Interface->Forwarding);
    Info->WeakHostSend = Interface->WeakHostSend;
    Info->WeakHostReceive = Interface->WeakHostReceive;
    Info->DisableDefaultRoutes = Interface->DisableDefaultRoutes;
    Info->AdvertiseDefaultRoute = Interface->AdvertiseDefaultRoute;
    Info->DhcpRouterDiscovery = Interface->DhcpRouterDiscovery;
    IPDereferenceInterface(Interface);
    return STATUS_SUCCESS;
}

NTSTATUS
IPSetInterfaceV4(PIP4_INTERFACE_INFO Info)
{
    PIP_INTERFACE Interface;
    BOOLEAN Discovery;

    if ((Info->Mtu && Info->Mtu < 576) || !Info->BaseReachableTime || !Info->RetransmitTime ||
        Info->RouterDiscoveryBehavior > 2)
        return STATUS_INVALID_PARAMETER;
    Interface = IPLocateInterfaceByIndex(Info->Index);
    if (!Interface)
        return STATUS_NOT_FOUND;

    Interface->ManualMetric = !Info->UseAutomaticMetric;
    Interface->InterfaceMetric = Info->UseAutomaticMetric ? 0 : Info->Metric;
    if (Info->Mtu)
        Interface->MTU = min(Info->Mtu, Interface->LinkMTU);
    Interface->RetransmitTime = max(Info->RetransmitTime, 500);
    if (Info->BaseReachableTime != Interface->BaseReachableTime)
    {
        Interface->BaseReachableTime = Info->BaseReachableTime;
        Interface->ReachableTime = Info->BaseReachableTime / 2 + (ULONG)(Random() % Info->BaseReachableTime);
    }
    Interface->DadTransmits = Info->DadTransmits;
    Discovery = RdiscEnabled(Interface);
    Interface->RouterDiscoveryBehavior = Info->RouterDiscoveryBehavior;
    Interface->DhcpRouterDiscovery = Info->DhcpRouterDiscovery;
    if (!Discovery && RdiscEnabled(Interface))
        RdiscStart(Interface);
    else if (Discovery && !RdiscEnabled(Interface))
        RdiscStop(Interface);
    Interface->PathMtuDiscoveryTimeout = Info->PathMtuDiscoveryTimeout;
    Interface->LinkLocalAddressTimeout = Info->LinkLocalAddressTimeout;
    Interface->SitePrefixLength = Info->SitePrefixLength;
    RtlCopyMemory(Interface->ZoneIndices, Info->ZoneIndices, sizeof(Interface->ZoneIndices));
    WriteBooleanRelease(&Interface->Forwarding, Info->Forwarding);
    Interface->WeakHostSend = Info->WeakHostSend;
    Interface->WeakHostReceive = Info->WeakHostReceive;
    Interface->DisableDefaultRoutes = Info->DisableDefaultRoutes;
    Interface->AdvertiseDefaultRoute = Info->AdvertiseDefaultRoute;
    IPDereferenceInterface(Interface);
    return STATUS_SUCCESS;
}

VOID NteDadTimeout(VOID)
{
    struct
    {
        PIP_INTERFACE Interface;
        IPv4_RAW_ADDRESS Address;
        BOOLEAN Announce;
        BOOLEAN Promoted;
    } Pending[NTE_DAD_BATCH];
    ULONGLONG Now = KeQueryInterruptTime();
    PLIST_ENTRY Entry;
    ULONG Count = 0, i;

    TcpipAcquireSpinLockAtDpcLevel(&NetTableListLock);
    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead && Count < NTE_DAD_BATCH; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (!Nte->DadActive || Now < Nte->DadNext || !IPReferenceInterface(Nte->Interface))
            continue;

        ASSERT(Nte->DadState == IpDadStateTentative || Nte->DadState == IpDadStatePreferred);
        ASSERT(Nte->DadAnnounces < NTE_DAD_ANNOUNCE_COUNT);
        Pending[Count].Interface = Nte->Interface;
        Pending[Count].Address = Nte->Unicast.Address.IPv4Address;
        Pending[Count].Announce = Nte->DadAnnounces != 0 || Nte->DadProbes >= Nte->Interface->DadTransmits;
        Pending[Count].Promoted = FALSE;
        if (Pending[Count].Announce)
        {
            if (Nte->DadState == IpDadStateTentative)
            {
                Nte->DadState = IpDadStatePreferred;
                NteRefreshInterface(Nte->Interface);
                Pending[Count].Promoted = TRUE;
            }
            if (++Nte->DadAnnounces == NTE_DAD_ANNOUNCE_COUNT)
                Nte->DadActive = FALSE;
            else
                Nte->DadNext = Now + (ULONGLONG)NTE_DAD_ANNOUNCE_INTERVAL * 10000;
        }
        else
        {
            ASSERT(Nte->DadAnnounces == 0);
            Nte->DadProbes++;
            Nte->DadNext = max(Nte->DadNext + (ULONGLONG)NTE_DAD_INTERVAL * 10000, Now);
        }
        Count++;
    }
    TcpipReleaseSpinLockFromDpcLevel(&NetTableListLock);

    for (i = 0; i < Count; i++)
    {
        ARPTransmitDad(Pending[i].Interface, Pending[i].Address, Pending[i].Announce);
        if (Pending[i].Promoted)
        {
            NBSolicitIncomplete(Pending[i].Interface);
            RdiscStart(Pending[i].Interface);
            TiSignalChange();
        }
        IPDereferenceInterface(Pending[i].Interface);
    }
}

VOID NteDadConflict(PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Sender, IPv4_RAW_ADDRESS Target, PVOID SenderLinkAddress)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN Changed = FALSE;

    if (Interface->AddressLength && RtlEqualMemory(SenderLinkAddress, Interface->Address, Interface->AddressLength))
        return;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);
        IPv4_RAW_ADDRESS Address = Nte->Unicast.Address.IPv4Address;

        if (Nte->Interface != Interface || !Nte->DadActive || Nte->DadAnnounces != 0)
            continue;
        if (Sender == Address || (Sender == 0 && Target == Address))
        {
            BOOLEAN WasPreferred = (BOOLEAN)(Nte->DadState == IpDadStatePreferred);

            Nte->DadState = IpDadStateDuplicate;
            Nte->DadActive = FALSE;
            if (WasPreferred)
                NteRefreshInterface(Interface);
            Changed = TRUE;
            TI_DbgPrint(MIN_TRACE, ("Duplicate address %lx on interface %lu\n", DN2H(Address), Interface->Index));
        }
    }
    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);
    if (Changed)
        TiSignalChange();
}

NTSTATUS IPSetAddressV4(PIP4_ADDRESS_INFO Info)
{
    NTSTATUS Status = STATUS_NOT_FOUND;
    PIP_INTERFACE Promoted = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (Info->Origin != IpPrefixOriginDhcp)
        return STATUS_INVALID_PARAMETER;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface->Index != Info->Index || Nte->Unicast.Address.IPv4Address != Info->Address)
            continue;

        if (Nte->DadState == IpDadStateTentative && IPReferenceInterface(Nte->Interface))
        {
            ASSERT(Nte->DadActive && Nte->DadAnnounces == 0);
            Nte->DadState = IpDadStatePreferred;
            NteRefreshInterface(Nte->Interface);
            Promoted = Nte->Interface;
        }
        Info->DadState = Nte->DadState;
        Status = STATUS_SUCCESS;
        break;
    }
    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    if (Promoted)
    {
        RdiscStart(Promoted);
        TiSignalChange();
        IPDereferenceInterface(Promoted);
    }

    return Status;
}

NTSTATUS IPQueryAddressV4(PIP4_ADDRESS_INFO Info)
{
    NTSTATUS Status = STATUS_NOT_FOUND;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);
    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink)
    {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface->Index == Info->Index && Nte->Unicast.Address.IPv4Address == Info->Address)
        {
            Info->DadState = Nte->DadState;
            Info->CreationTime = Nte->Created;
            Status = STATUS_SUCCESS;
            break;
        }
    }
    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return Status;
}
