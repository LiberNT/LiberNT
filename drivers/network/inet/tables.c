/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Snapshot IPv4 routes, addresses and dual-stack socket tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <nldef.h>
#include <info.h>
#include <tcpip_undoc.h>
#include "../tcpip/ip/lwip_glue/lwip_glue.h"
#include "../tcpip/ip/stream/stream.h"
#include "mptcp_tcp.h"
#include "entities.h"

TDI_STATUS
InfoTdiQueryGetIPSnmpInfo(TDIEntityID Id, PIP_INTERFACE Interface, PNDIS_BUFFER Output, PUINT Length)
{
    IPSNMPInfo Data = {0};

    UNREFERENCED_PARAMETER(Id);
    if (!Interface)
        return STATUS_INVALID_PARAMETER;
    Data.ipsi_forwarding = ReadBooleanAcquire(&Interface->Forwarding) ? 1 : 2;
    Data.ipsi_defaultttl = IP_DEFAULT_TTL;
    Data.ipsi_reasmtimeout = IP4_REASSEMBLY_SECONDS;
    Data.ipsi_numif = CountInterfaces();
    Data.ipsi_numaddr = CountInterfaceAddresses(Interface);
    if (!Data.ipsi_numaddr)
        Data.ipsi_numaddr = 1;
    Data.ipsi_numroutes = CountFIBs(Interface);
    Data.ipsi_inreceives = IPSnmpStats.ipsi_inreceives;
    Data.ipsi_inhdrerrors = IPSnmpStats.ipsi_inhdrerrors;
    Data.ipsi_inaddrerrors = IPSnmpStats.ipsi_inaddrerrors;
    Data.ipsi_forwdatagrams = IPSnmpStats.ipsi_forwdatagrams;
    Data.ipsi_indiscards = IPSnmpStats.ipsi_indiscards;
    Data.ipsi_outrequests = IPSnmpStats.ipsi_outrequests;
    Data.ipsi_outnoroutes = IPSnmpStats.ipsi_outnoroutes;
    Data.ipsi_outdiscards = IPSnmpStats.ipsi_outdiscards;
    Data.ipsi_reasmreqds = IPSnmpStats.ipsi_reasmreqds;
    Data.ipsi_reasmoks = IPSnmpStats.ipsi_reasmoks;
    Data.ipsi_reasmfails = IPSnmpStats.ipsi_reasmfails;
    Data.ipsi_fragoks = IPSnmpStats.ipsi_fragoks;
    Data.ipsi_fragfails = IPSnmpStats.ipsi_fragfails;
    Data.ipsi_fragcreates = IPSnmpStats.ipsi_fragcreates;
    return InfoCopyOut((PCHAR)&Data, sizeof(Data), Output, Length);
}

TDI_STATUS
InfoTdiQueryGetIcmpStats(PNDIS_BUFFER Output, PUINT Length)
{
    return InfoCopyOut((PCHAR)&IcmpSnmpStats, sizeof(IcmpSnmpStats), Output, Length);
}

TDI_STATUS
InfoTdiQueryGetTcpStatistics(PNDIS_BUFFER Output, PUINT Length)
{
    MIB_TCPSTATS Data;

    TCPGetStatistics(&Data);
    return InfoCopyOut((PCHAR)&Data, sizeof(Data), Output, Length);
}

TDI_STATUS
InfoTdiQueryGetUdpStatistics(PNDIS_BUFFER Output, PUINT Length)
{
    MIB_UDPSTATS Data;

    UDPGetStatistics(&Data);
    return InfoCopyOut((PCHAR)&Data, sizeof(Data), Output, Length);
}

static NTSTATUS
CopyRows(PVOID Rows, UINT Count, UINT Capacity, UINT Stride, PNDIS_BUFFER Output, PUINT Length)
{
    NTSTATUS Status;

    ASSERT(Stride != 0);
    if (Count > MAXUINT / Stride)
        Status = STATUS_INTEGER_OVERFLOW;
    else if (!Output || !*Length || Count > Capacity)
    {
        Status = Output && *Length && Count > Capacity ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
        *Length = Count * Stride;
    }
    else
        Status = InfoCopyOut(Rows, Count * Stride, Output, Length);
    if (Rows)
        ExFreePoolWithTag(Rows, TDI_ENTITY_TAG);
    return Status;
}

TDI_STATUS
InfoTdiQueryGetAddrTable(TDIEntityID Id, PNDIS_BUFFER Output, PUINT Length)
{
    PIP_INTERFACE Interface = InetReferenceLink(Id);
    PIPADDR_ENTRY Rows = NULL;
    UINT Count, Capacity;

    C_ASSERT(sizeof(IPADDR_ENTRY) == sizeof(IPAddrEntry));
    if (!Interface)
        return STATUS_INVALID_PARAMETER;
    Count = CountInterfaceAddresses(Interface);
    Capacity = min(Count, *Length / sizeof(*Rows));
    if (Capacity && Output)
    {
        Rows = ExAllocatePoolZero(NonPagedPool, Capacity * sizeof(*Rows), TDI_ENTITY_TAG);
        if (!Rows)
        {
            IPDereferenceInterface(Interface);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    Count = CopyInterfaceAddresses(Interface, Rows, Rows ? Capacity : 0);
    if (!Count)
    {
        IPADDR_ENTRY Unconfigured = {0};

        /* DHCP needs the interface index before a lease creates the first address. */
        Unconfigured.Index = Interface->Index;
        Unconfigured.BcastAddr = MAXULONG;
        IPDereferenceInterface(Interface);
        if (Rows)
            ExFreePoolWithTag(Rows, TDI_ENTITY_TAG);
        return InfoCopyOut((PCHAR)&Unconfigured, sizeof(Unconfigured), Output, Length);
    }
    IPDereferenceInterface(Interface);
    return CopyRows(Rows, Count, Capacity, sizeof(*Rows), Output, Length);
}

TDI_STATUS
InfoTdiQueryGetRouteTable(PIP_INTERFACE Interface, PNDIS_BUFFER Output, PUINT Length)
{
    PIPROUTE_ENTRY Rows = NULL;
    PFIB_ENTRY Routes = NULL;
    UINT Count, Capacity, i;

    if (!Interface)
        return STATUS_INVALID_PARAMETER;
    Count = CountFIBs(Interface);
    Capacity = Output ? min(Count, *Length / sizeof(*Rows)) : 0;
    if (Capacity)
    {
        Routes = ExAllocatePoolWithTag(NonPagedPool, Capacity * sizeof(*Routes), TDI_ENTITY_TAG);
        if (!Routes)
            return STATUS_INSUFFICIENT_RESOURCES;
        Rows = ExAllocatePoolZero(NonPagedPool, Capacity * sizeof(*Rows), TDI_ENTITY_TAG);
        if (!Rows)
        {
            ExFreePoolWithTag(Routes, TDI_ENTITY_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    Count = CopyFIBs(Interface, Routes, Capacity);
    for (i = 0; i < Count && i < Capacity; ++i)
    {
        PFIB_ENTRY Route = &Routes[i];
        PIPROUTE_ENTRY Row = &Rows[i];
        PNEIGHBOR_CACHE_ENTRY Hop = Route->Router;
        BOOLEAN Local;

        ASSERT(Hop->Interface == Interface);
        Local = IsInterfaceAddress(Interface, &Hop->Address) || AddrIsUnspecified(&Hop->Address);
        Row->Dest = Route->NetworkAddress.Address.IPv4Address;
        Row->Mask = Route->Netmask.Address.IPv4Address;
        Row->Index = Interface->Index;
        Row->Metric1 = Route->Metric;
        Row->Metric2 = Row->Metric3 = Row->Metric4 = Row->Metric5 = MAXULONG;
        Row->Gw = Hop->Address.Address.IPv4Address;
        Row->Type = Local ? MIB_IPROUTE_TYPE_DIRECT : MIB_IPROUTE_TYPE_INDIRECT;
        Row->Proto = Local ? MIB_IPPROTO_LOCAL :
                     Route->Origin == NlroRouterAdvertisement ? MIB_IPPROTO_ICMP : MIB_IPPROTO_NETMGMT;
        if (Route->Updated)
            Row->Age = (ULONG)((KeQueryInterruptTime() - Route->Updated) / 10000000);
        NBDereferenceNeighbor(Hop);
    }
    if (Routes)
        ExFreePoolWithTag(Routes, TDI_ENTITY_TAG);
    return CopyRows(Rows, Count, Capacity, sizeof(*Rows), Output, Length);
}

static UINT
RowSize(BOOLEAN Tcp, TDI_TCPUDP_CLASS_INFO Class)
{
    static const UINT Widths[][2] =
    {
        {sizeof(MIB_UDPROW), sizeof(MIB_TCPROW)},
        {sizeof(MIB_UDPROW_OWNER_PID), sizeof(MIB_TCPROW_OWNER_PID)},
        {sizeof(MIB_UDPROW_OWNER_MODULE), sizeof(MIB_TCPROW_OWNER_MODULE)}
    };

    return (UINT)Class < RTL_NUMBER_OF(Widths) ? Widths[Class][!!Tcp] : 0;
}

static VOID
DescribeSocket(PADDRESS_FILE File, PTCP_PCB Pcb, PIP6_ENDPOINT_ROW Row)
{
    IP_ADDRESS Local = File->Address, Peer = {0};

    ASSERT_TCPIP_OBJECT_LOCKED(File);
    RtlZeroMemory(Row, sizeof(*Row));
    Row->Protocol = File->Protocol;
    Row->ProcessId = HandleToUlong(File->ProcessId);
    Row->CreateTime = File->CreationTime;
    Row->ModuleInfo = (ULONG_PTR)File->SubProcessTag;
    Row->LocalPort = File->Port;
    if (Pcb)
    {
        ASSERT(LibTCPCoreHeld());
        Row->State = StreamMibState(Pcb);
        Row->LocalPort = WH2N(MpTcpPort(Pcb, FALSE));
        if (!ip_addr_isany(MpTcpAddress(Pcb, FALSE)))
            LibIPAddressFromLwip(MpTcpAddress(Pcb, FALSE), &Local);
        if (Pcb->state != LISTEN)
        {
            LibIPAddressFromLwip(MpTcpAddress(Pcb, TRUE), &Peer);
            Row->RemotePort = WH2N(MpTcpPort(Pcb, TRUE));
        }
    }
    if (File->Family == TDI_ADDRESS_TYPE_IP6)
    {
        if (Local.Type == IP_ADDRESS_V4)
            TCPMapToDualStack(&Local);
        if (Peer.Type == IP_ADDRESS_V4)
            TCPMapToDualStack(&Peer);
        RtlCopyMemory(Row->LocalAddress, Local.Address.IPv6Address, sizeof(Row->LocalAddress));
        RtlCopyMemory(Row->RemoteAddress, Peer.Address.IPv6Address, sizeof(Row->RemoteAddress));
        Row->LocalScopeId = Local.ScopeId;
        Row->RemoteScopeId = Peer.ScopeId;
    }
    else
    {
        RtlCopyMemory(Row->LocalAddress, &Local.Address.IPv4Address, sizeof(ULONG));
        RtlCopyMemory(Row->RemoteAddress, &Peer.Address.IPv4Address, sizeof(ULONG));
    }
}

static VOID
EncodeIPv4(PIP6_ENDPOINT_ROW Row, PUCHAR Buffer, UINT Width)
{
    if (Row->Protocol == IPPROTO_TCP)
    {
        MIB_TCPROW_OWNER_MODULE Data = {0};

        ASSERT(Width <= sizeof(Data));
        Data.dwState = Row->State;
        RtlCopyMemory(&Data.dwLocalAddr, Row->LocalAddress, sizeof(ULONG));
        RtlCopyMemory(&Data.dwRemoteAddr, Row->RemoteAddress, sizeof(ULONG));
        Data.dwLocalPort = Row->LocalPort;
        Data.dwRemotePort = Row->RemotePort;
        Data.dwOwningPid = Row->ProcessId;
        Data.liCreateTimestamp = Row->CreateTime;
        Data.OwningModuleInfo[0] = Row->ModuleInfo;
        RtlCopyMemory(Buffer, &Data, Width);
    }
    else
    {
        MIB_UDPROW_OWNER_MODULE Data = {0};

        ASSERT(Width <= sizeof(Data));
        RtlCopyMemory(&Data.dwLocalAddr, Row->LocalAddress, sizeof(ULONG));
        Data.dwLocalPort = Row->LocalPort;
        Data.dwOwningPid = Row->ProcessId;
        Data.liCreateTimestamp = Row->CreateTime;
        Data.OwningModuleInfo[0] = Row->ModuleInfo;
        RtlCopyMemory(Buffer, &Data, Width);
    }
}

static ULONG
SocketRows(PADDRESS_FILE File, PUCHAR Rows, UINT Width, UINT Capacity)
{
    PCONNECTION_ENDPOINT Connection;
    IP6_ENDPOINT_ROW Row;
    ULONG Count = 0;
    BOOLEAN Tcp = File->Protocol == IPPROTO_TCP;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (Tcp)
        LOCK_TCPIP_CORE();
    LockObject(File);
    Connection = File->Listener ? File->Listener : File->Connection;
    while (File->Sharers && !File->Raw && (Tcp ? Connection != NULL : File->Protocol == IPPROTO_UDP))
    {
        PTCP_PCB Pcb = Tcp ? Connection->SocketContext : NULL;

        if (!Tcp || (Pcb && Pcb->state != CLOSED))
        {
            if (Count < Capacity)
            {
                DescribeSocket(File, Pcb, &Row);
                if (File->Family == TDI_ADDRESS_TYPE_IP6)
                {
                    ASSERT(Width == sizeof(Row));
                    RtlCopyMemory(Rows + (SIZE_T)Count * Width, &Row, sizeof(Row));
                }
                else
                    EncodeIPv4(&Row, Rows + (SIZE_T)Count * Width, Width);
            }
            ++Count;
        }
        if (!Tcp)
            break;
        Connection = Connection == File->Listener ? File->Connection : Connection->Next;
    }
    UnlockObject(File);
    if (Tcp)
        UNLOCK_TCPIP_CORE();
    return Count;
}

static TDI_STATUS
QuerySockets(PADDRESS_FILE File, PNDIS_BUFFER Output, PUINT Length, TDI_TCPUDP_CLASS_INFO Class, BOOLEAN Tcp)
{
    UINT Width = RowSize(Tcp, Class);
    UINT Capacity, Count;
    PUCHAR Rows = NULL;

    if (!File || File->Family != TDI_ADDRESS_TYPE_IP || File->Protocol != (Tcp ? IPPROTO_TCP : IPPROTO_UDP) || !Width)
        return STATUS_INVALID_PARAMETER;
    Count = SocketRows(File, NULL, Width, 0);
    Capacity = Output ? min(Count, *Length / Width) : 0;
    if (Capacity)
    {
        Rows = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)Capacity * Width, TDI_ENTITY_TAG);
        if (!Rows)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    Count = SocketRows(File, Rows, Width, Capacity);
    return CopyRows(Rows, Count, Capacity, Width, Output, Length);
}

TDI_STATUS
InfoTdiQueryGetConnectionTcpTable(PADDRESS_FILE File, PNDIS_BUFFER Output, PUINT Length, TDI_TCPUDP_CLASS_INFO Class)
{
    return QuerySockets(File, Output, Length, Class, TRUE);
}

TDI_STATUS
InfoTdiQueryGetConnectionUdpTable(PADDRESS_FILE File, PNDIS_BUFFER Output, PUINT Length, TDI_TCPUDP_CLASS_INFO Class)
{
    return QuerySockets(File, Output, Length, Class, FALSE);
}

TDI_STATUS
InfoTdiSetConnectionTcp(PADDRESS_FILE File, PVOID Input, UINT Length)
{
    PCONNECTION_ENDPOINT Connection, Target = NULL;
    MIB_TCPROW Request;
    NTSTATUS Status;

    if (!File || File->Protocol != IPPROTO_TCP || !Input || Length < sizeof(Request))
        return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(&Request, Input, sizeof(Request));
    if (Request.dwState != MIB_TCP_STATE_DELETE_TCB)
        return STATUS_INVALID_PARAMETER;
    LOCK_TCPIP_CORE();
    LockObject(File);
    for (Connection = File->Connection; Connection; Connection = Connection->Next)
    {
        PTCP_PCB Pcb = Connection->SocketContext;

        if (!Pcb || Pcb->state == CLOSED || Pcb->state == LISTEN || !IP_IS_V4(&Pcb->local_ip))
            continue;
        if (Request.dwLocalAddr == ip_2_ip4(MpTcpAddress(Pcb, FALSE))->addr &&
            Request.dwRemoteAddr == ip_2_ip4(MpTcpAddress(Pcb, TRUE))->addr &&
            Request.dwLocalPort == WH2N(MpTcpPort(Pcb, FALSE)) && Request.dwRemotePort == WH2N(MpTcpPort(Pcb, TRUE)))
        {
            Target = Connection;
            ReferenceObject(Target);
            break;
        }
    }
    UnlockObject(File);
    UNLOCK_TCPIP_CORE();
    if (!Target)
        return STATUS_NOT_FOUND;
    Status = TCPDisconnect(Target, TDI_DISCONNECT_ABORT, NULL, NULL, NULL, NULL, NULL);
    DereferenceObject(Target);
    return Status;
}

static NTSTATUS
QueryIPv6Sockets(PIP6_TABLE_HEADER Header, ULONG Length, PULONG UdpCount)
{
    PADDRESS_FILE *Files;
    ULONG Slots = 0, Count = 0, i, Available;
    KIRQL Irql;
    PLIST_ENTRY Link;
    PIP6_ENDPOINT_ROW Rows = (PIP6_ENDPOINT_ROW)(Header + 1);
    NTSTATUS Status = STATUS_SUCCESS;

    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    for (Link = AddressFileListHead.Flink; Link != &AddressFileListHead; Link = Link->Flink)
        ++Slots;
    if (!Slots || Slots > MAXUINT / sizeof(*Files))
    {
        KeReleaseSpinLock(&AddressFileListLock, Irql);
        return Slots ? STATUS_INTEGER_OVERFLOW : STATUS_SUCCESS;
    }
    Files = (PADDRESS_FILE *)ExAllocatePoolWithTag(NonPagedPool, Slots * sizeof(*Files), TDI_ENTITY_TAG);
    if (!Files)
    {
        KeReleaseSpinLock(&AddressFileListLock, Irql);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (Link = AddressFileListHead.Flink; Link != &AddressFileListHead; Link = Link->Flink)
    {
        PADDRESS_FILE File = CONTAINING_RECORD(Link, ADDRESS_FILE, ListEntry);

        ASSERT(Count < Slots);
        if (File->Family == TDI_ADDRESS_TYPE_IP6 && !File->Raw && InetTryReferenceFile(File))
            Files[Count++] = File;
    }
    KeReleaseSpinLock(&AddressFileListLock, Irql);
    Available = (Length - sizeof(*Header)) / sizeof(*Rows);
    for (i = 0; i < Count; ++i)
    {
        PADDRESS_FILE File = Files[i];

        if (UdpCount)
        {
            LockObject(File);
            *UdpCount += File->Sharers && File->Protocol == IPPROTO_UDP;
            UnlockObject(File);
        }
        else if (NT_SUCCESS(Status))
        {
            ULONG Space = Header->Count < Available ? Available - Header->Count : 0;
            ULONG Added = SocketRows(File, Space ? (PUCHAR)(Rows + Header->Count) : NULL, sizeof(*Rows), Space);

            if (Added > (MAXULONG - Header->Needed) / sizeof(*Rows))
                Status = STATUS_INTEGER_OVERFLOW;
            else
            {
                Header->Count += Added;
                Header->Needed += Added * sizeof(*Rows);
            }
        }
        DereferenceObject(File);
    }
    ExFreePoolWithTag((PVOID)Files, TDI_ENTITY_TAG);
    return Status;
}

NTSTATUS
InfoIp6QueryTable(ULONG Table, PVOID Output, ULONG Length, PULONG Information)
{
    PIP6_TABLE_HEADER Header = Output;
    IP6_STATISTICS Data = {0};
    LIBTCP_STATISTICS Tcp;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Information = 0;
    if (Table > Ip6TableDnsSuffixes)
        return STATUS_INVALID_PARAMETER;
    if (!Output || Length < sizeof(*Header))
        return STATUS_BUFFER_TOO_SMALL;
    Header->Needed = sizeof(*Header);
    Header->Count = 0;
    if (Table == Ip6TableEndpoints)
        Status = QueryIPv6Sockets(Header, Length, NULL);
    else if (Table == Ip6TableStatistics)
    {
        ULONG Count, Needed;

        Status = LibIP6QueryTable(Table, NULL, 0, &Count, &Needed, &Data);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = QueryIPv6Sockets(Header, Length, &Data.UdpNumAddresses);
        if (!NT_SUCCESS(Status))
            return Status;
        LibTCPGetStatistics(TRUE, &Tcp);
        Data.TcpActiveOpens = Tcp.ActiveOpens;
        Data.TcpPassiveOpens = Tcp.PassiveOpens;
        Data.TcpAttemptFailures = Tcp.AttemptFails;
        Data.TcpEstablishedResets = Tcp.EstablishedResets;
        Data.TcpCurrentEstablished = Tcp.CurrentEstablished;
        Data.TcpNumConnections = Tcp.Connections;
        Data.TcpInSegments = Tcp.InSegments;
        Data.TcpOutSegments = Tcp.OutSegments;
        Data.TcpRetransmittedSegments = Tcp.RetransmittedSegments;
        Data.TcpOutResets = Tcp.OutResets;
        Data.TcpInErrors = Tcp.InErrors;
        Header->Count = 1;
        Header->Needed += sizeof(Data);
        if (Header->Needed <= Length)
            RtlCopyMemory(Header + 1, &Data, sizeof(Data));
    }
    else
        Status = LibIP6QueryTable(Table, Output, Length, &Header->Count, &Header->Needed, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    *Information = Header->Needed <= Length ? Header->Needed : sizeof(*Header);
    return Header->Needed <= Length ? STATUS_SUCCESS : STATUS_BUFFER_OVERFLOW;
}
