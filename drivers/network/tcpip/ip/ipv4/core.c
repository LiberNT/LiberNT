/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IP packet ownership, interface lifetime and protocol dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

IPSNMPInfo IPSnmpStats;
MIB_ICMP_EX IcmpSnmpStats;

#include <icmp.h>
#include <lwip/netif.h>

LIST_ENTRY InterfaceListHead;
KSPIN_LOCK InterfaceListLock;
LIST_ENTRY NetTableListHead;
KSPIN_LOCK NetTableListLock;
FAST_MUTEX NetTableMutex;

static BOOLEAN Started;
static ULONG Seconds;
static IP_PROTOCOL_HANDLER Handlers[IP_PROTOCOL_TABLE_SIZE];

VOID TCPRegisterInterface(PIP_INTERFACE Interface);
VOID TCPUnregisterInterface(PIP_INTERFACE Interface);

static VOID
ReleasePacket(PVOID Object)
{
    PIP_PACKET Packet = Object;

    ASSERT(Packet->Free == ReleasePacket);
    Packet->Free = NULL;
    if (Packet->Header && !Packet->MappedHeader)
        ExFreePoolWithTag(Packet->Header, PACKET_BUFFER_TAG);
    if (Packet->NdisPacket)
        FreeNdisPacket(Packet->NdisPacket);
    Packet->Header = NULL;
    Packet->NdisPacket = NULL;
    Packet->Data = NULL;
}

PIP_PACKET
IPInitializePacket(PIP_PACKET Packet, ULONG Type)
{
    ASSERT(Packet);
    ASSERT(!Type || Type == IP_ADDRESS_V4 || Type == IP_ADDRESS_V6);
    RtlZeroMemory(Packet, sizeof(*Packet));
    Packet->Type = (UCHAR)Type;
    Packet->Free = ReleasePacket;
    return Packet;
}

VOID
IPRegisterProtocol(UINT Number, IP_PROTOCOL_HANDLER Handler)
{
    ASSERT(Number < RTL_NUMBER_OF(Handlers));
    if (Number < RTL_NUMBER_OF(Handlers))
        InterlockedExchangePointer((PVOID volatile *)&Handlers[Number], (PVOID)Handler);
}

BOOLEAN
IPDispatchProtocol(PIP_INTERFACE Interface, PIP_PACKET Packet, UCHAR Protocol)
{
    IP_PROTOCOL_HANDLER Handler;

    ASSERT(Packet->Type == IP_ADDRESS_V4);
    ASSERT(Packet->TotalSize >= Packet->HeaderSize);
    ASSERT(Packet->Position == Packet->HeaderSize);
    Handler = (IP_PROTOCOL_HANDLER)ReadPointerAcquire((PVOID volatile *)&Handlers[Protocol]);
    /* Raw sockets and ICMP require an owned packet on the worker. */
    if (!Handler && !Packet->NdisPacket)
        return FALSE;
    NBResetNeighborTimeout(Interface, &Packet->SrcAddr);
    if (Handler)
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_indelivers);
        Handler(Interface, Packet);
        return TRUE;
    }
    if (RawIpReceive(Interface, Packet))
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_indelivers);
        return TRUE;
    }
    TCPIP_STATS_INC(IPSnmpStats.ipsi_inunknownprotos);
    if (!IsInterfaceBroadcast(Interface, &Packet->DstAddr) &&
        (DN2H(Packet->DstAddr.Address.IPv4Address) >> 28) < 14)
        ICMPSendDestinationUnreachable(Interface, Packet, Packet->Data, ICMP_CODE_DU_PROTOCOL_UNREACH, 0);
    return TRUE;
}

BOOLEAN
IPReferenceInterface(PIP_INTERFACE Interface)
{
    ASSERT(Interface);
    return ExAcquireRundownProtection(&Interface->Rundown);
}

VOID
IPDereferenceInterface(PIP_INTERFACE Interface)
{
    ASSERT(Interface);
    ExReleaseRundownProtection(&Interface->Rundown);
}

PIP_INTERFACE
IPCreateInterface(PLLIP_BIND_INFO Bind)
{
    PIP_INTERFACE Interface;
    PVOID Netif;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Bind && Bind->Transmit);
    Interface = ExAllocatePoolZero(NonPagedPool, sizeof(*Interface), IP_INTERFACE_TAG);
    if (!Interface)
        return NULL;
    Netif = ExAllocatePoolZero(NonPagedPool, sizeof(struct netif), IP_INTERFACE_TAG);
    if (!Netif)
    {
        ExFreePoolWithTag(Interface, IP_INTERFACE_TAG);
        return NULL;
    }
    KeInitializeSpinLock(&Interface->Lock);
    ExInitializeRundownProtection(&Interface->Rundown);
    Interface->Context = Bind->Context;
    Interface->Address = Bind->Address;
    Interface->AddressLength = Bind->AddressLength;
    Interface->HeaderSize = Bind->HeaderSize;
    Interface->MinFrameSize = Bind->MinFrameSize;
    Interface->Transmit = Bind->Transmit;
    Interface->MTU = Interface->LinkMTU = Bind->MTU;
    Interface->RetransmitTime = 1000;
    Interface->BaseReachableTime = 30000;
    Interface->ReachableTime = Interface->BaseReachableTime / 2 + Random() % Interface->BaseReachableTime;
    Interface->DadTransmits = 3;
    Interface->RouterDiscoveryBehavior = 2;
    Interface->PathMtuDiscoveryTimeout = 600000;
    Interface->LinkLocalAddressTimeout = 6500;
    Interface->SitePrefixLength = 64;
    AddrInitIPv4(&Interface->Unicast, 0);
    AddrInitIPv4(&Interface->PointToPoint, 0);
    AddrInitIPv4(&Interface->Netmask, 0);
    AddrInitIPv4(&Interface->Broadcast, MAXULONG);
    Interface->TCPContext = Netif;
    TCPRegisterInterface(Interface);
    if (!Interface->TCPContext)
    {
        ExFreePoolWithTag(Netif, IP_INTERFACE_TAG);
        ExFreePoolWithTag(Interface, IP_INTERFACE_TAG);
        return NULL;
    }
    InsertTDIInterfaceEntity(Interface);
    Interface->EntityRegistered = TRUE;
    return Interface;
}

BOOLEAN
IPRegisterInterface(PIP_INTERFACE Interface)
{
    PLIST_ENTRY Link;
    KIRQL Irql;
    UINT Index = 1;

    TcpipAcquireSpinLock(&InterfaceListLock, &Irql);
    ASSERT(!Interface->Registered);
    for (Link = InterfaceListHead.Flink; Link != &InterfaceListHead; Link = Link->Flink)
    {
        PIP_INTERFACE Other = CONTAINING_RECORD(Link, IP_INTERFACE, ListEntry);

        ASSERT(Other->Registered);
        if (Other->Index > Index)
            break;
        Index++;
    }
    Interface->Index = Index;
    InsertTailList(Link, &Interface->ListEntry);
    WriteBooleanRelease(&Interface->Registered, TRUE);
    TcpipReleaseSpinLock(&InterfaceListLock, Irql);
    return TRUE;
}

static VOID
DrainInterface(PIP_INTERFACE Interface)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Interface->Registered);
    ASSERT(!Interface->RundownStarted);
    if (Interface->EntityRegistered)
    {
        RemoveTDIInterfaceEntity(Interface);
        Interface->EntityRegistered = FALSE;
    }
    Interface->RundownStarted = TRUE;
    RdiscStop(Interface);
    RouterRemoveRoutesForInterface(Interface);
    NBDestroyNeighborsForInterface(Interface);
    ExWaitForRundownProtectionRelease(&Interface->Rundown);
    Ip4FlushReassembly(Interface);
    PmtuFlushInterface(Interface);
}

VOID
IPUnregisterInterface(PIP_INTERFACE Interface)
{
    KIRQL Irql;

    TcpipAcquireSpinLock(&InterfaceListLock, &Irql);
    ASSERT(Interface->Registered);
    WriteBooleanRelease(&Interface->Registered, FALSE);
    IGMPRemoveInterface(Interface);
    RemoveEntryList(&Interface->ListEntry);
    TcpipReleaseSpinLock(&InterfaceListLock, Irql);
    DrainInterface(Interface);
    IPDeleteInterfaceAddresses(Interface);
}

VOID
IPDestroyInterface(PIP_INTERFACE Interface)
{
    ASSERT(!Interface->Registered);
    if (!Interface->RundownStarted)
        DrainInterface(Interface);
    TCPUnregisterInterface(Interface);
    ExFreePoolWithTag(Interface->TCPContext, IP_INTERFACE_TAG);
    ExFreePoolWithTag(Interface, IP_INTERFACE_TAG);
}

VOID NTAPI
NeighborTimeoutDpcFn(PKDPC Dpc, PVOID Context, PVOID Arg1, PVOID Arg2)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    NBFastTimeout();
    NteDadTimeout();
    RdiscTimeout();
}

VOID NTAPI
IPTimeoutDpcFn(PKDPC Dpc, PVOID Context, PVOID Arg1, PVOID Arg2)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (++Seconds % 10 == 0)
    {
        LogActiveObjects();
        PathTimeout();
    }
    IPDatagramReassemblyTimeout();
    RouterAgeAdvertisedRoutes();
    IGMPTimeout();
}

NTSTATUS
IPStartup(PUNICODE_STRING RegistryPath)
{
    ASSERT(!Started);
    UNREFERENCED_PARAMETER(RegistryPath);
    InitializeListHead(&NetTableListHead);
    KeInitializeSpinLock(&NetTableListLock);
    ExInitializeFastMutex(&NetTableMutex);
    Ip4StartReassembly(TiPhysicalMemorySize() / 128);
    RouterStartup();
    NBStartup();
    Started = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
IPShutdown(VOID)
{
    if (Started)
    {
        ASSERT(IsListEmpty(&InterfaceListHead));
        RouterShutdown();
        NBShutdown();
        Ip4FlushReassembly(NULL);
        Started = FALSE;
    }
    return STATUS_SUCCESS;
}
