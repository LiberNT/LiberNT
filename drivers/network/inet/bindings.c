/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Own port reservations, endpoint publication and address lifetimes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "precomp.h"
#include <datagram.h>
#include <ipifcons.h>
#include <ndk/pstypes.h>
#include <lwip/tcpip.h>
#include "entities.h"

LIST_ENTRY AddressFileListHead, ConnectionEndpointListHead;
KSPIN_LOCK AddressFileListLock, ConnectionEndpointListLock;
LONG64 NextWfpEndpointId;

/* AddressFileListLock precedes port locks and never nests object resources. */
typedef struct _INET_BINDING
{
    ADDRESS_FILE File;
    LIST_ENTRY Reservation;
    IP_ADDRESS Local;
    ULONG64 Sequence;
    BOOLEAN V4;
    BOOLEAN V6;
} INET_BINDING, *PINET_BINDING;

static LIST_ENTRY Reservations = {&Reservations, &Reservations};
static ULONG64 Publication;

static NTSTATUS
CheckSharing(PINET_BINDING First, PINET_BINDING Second)
{
    BOOLEAN AnyFirst, AnySecond;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!KeTestSpinLock(&AddressFileListLock));
    ASSERT(First->File.Protocol == Second->File.Protocol);
    if (First->Local.Type != Second->Local.Type)
    {
        if (First->File.DualStack && First->File.Exclusive)
            return STATUS_ACCESS_DENIED;
        if (Second->File.DualStack && Second->File.Exclusive)
            return STATUS_ADDRESS_ALREADY_EXISTS;
        return STATUS_SUCCESS;
    }
    AnyFirst = AddrIsUnspecified(&First->Local);
    AnySecond = AddrIsUnspecified(&Second->Local);
    if (AnyFirst != AnySecond)
    {
        if (AnyFirst && First->File.Exclusive)
            return STATUS_ACCESS_DENIED;
        if (AnySecond && Second->File.Exclusive)
            return STATUS_ADDRESS_ALREADY_EXISTS;
        return STATUS_SUCCESS;
    }
    if (!AnyFirst && !AddrIsEqual(&First->Local, &Second->Local))
        return STATUS_SUCCESS;
    if (!Second->File.Reuse)
        return STATUS_ADDRESS_ALREADY_EXISTS;
    return First->File.Reuse ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
}

static NTSTATUS
Reserve(PINET_BINDING Binding, USHORT Requested)
{
    PADDRESS_FILE File = &Binding->File;
    BOOLEAN Tcp = File->Protocol == IPPROTO_TCP;
    BOOLEAN Have4 = FALSE, Have6 = FALSE;
    UINT Port = Requested;
    KIRQL Irql;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    ASSERT(!File->Raw);
    Binding->Local = File->Address;
    /* UDP shares a single port bitmap across address families. */
    Binding->V6 = Tcp && File->Address.Type == IP_ADDRESS_V6;
    Binding->V4 = !Binding->V6 || File->DualStack;
    ASSERT(!File->DualStack || AddrIsUnspecified(&Binding->Local));
    ASSERT(!File->Exclusive || !File->Reuse);
    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    if (Requested)
    {
        for (Entry = Reservations.Flink; Entry != &Reservations; Entry = Entry->Flink)
        {
            PINET_BINDING Other = CONTAINING_RECORD(Entry, INET_BINDING, Reservation);

            if (Other->File.Protocol != File->Protocol || Other->File.Port != Requested)
                continue;
            Status = CheckSharing(Other, Binding);
            if (!NT_SUCCESS(Status))
            {
                KeReleaseSpinLock(&AddressFileListLock, Irql);
                return Status;
            }
            Have4 |= Other->V4;
            Have6 |= Other->V6;
        }
    }
    if (Binding->V4 && !Have4)
    {
        Port = Tcp ? TCPAllocatePort(Port) : UDPAllocatePort(Port);
        if (Port == MAXULONG)
        {
            KeReleaseSpinLock(&AddressFileListLock, Irql);
            return STATUS_ADDRESS_ALREADY_EXISTS;
        }
    }
    if (Binding->V6 && !Have6)
    {
        UINT Selected = TCPAllocatePortForAddress(&Binding->Local, Port);

        if (Selected == MAXULONG)
        {
            if (Binding->V4 && !Have4)
                TCPFreePort(Port);
            KeReleaseSpinLock(&AddressFileListLock, Irql);
            return STATUS_ADDRESS_ALREADY_EXISTS;
        }
        Port = Selected;
    }
    ASSERT(Port && Port <= MAXUSHORT);
    File->Port = (USHORT)Port;
    InsertTailList(&Reservations, &Binding->Reservation);
    KeReleaseSpinLock(&AddressFileListLock, Irql);
    return STATUS_SUCCESS;
}

static VOID
ReleaseReservation(PINET_BINDING Binding)
{
    PADDRESS_FILE File = &Binding->File;
    BOOLEAN Last4 = Binding->V4, Last6 = Binding->V6;
    PLIST_ENTRY Entry;
    KIRQL Irql;

    if (!Binding->Reservation.Flink)
        return;
    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    RemoveEntryList(&Binding->Reservation);
    for (Entry = Reservations.Flink; Entry != &Reservations && (Last4 || Last6); Entry = Entry->Flink)
    {
        PINET_BINDING Other = CONTAINING_RECORD(Entry, INET_BINDING, Reservation);

        if (Other->File.Protocol != File->Protocol || Other->File.Port != File->Port)
            continue;
        if (Other->V4)
            Last4 = FALSE;
        if (Other->V6)
            Last6 = FALSE;
    }
    if (File->Protocol == IPPROTO_TCP)
    {
        if (Last4)
            TCPFreePort(File->Port);
        if (Last6)
            TCPFreePortForAddress(&Binding->Local, File->Port);
    }
    else if (Last4)
        UDPFreePort(File->Port);
    KeReleaseSpinLock(&AddressFileListLock, Irql);
}

static VOID
DeleteBinding(PVOID Object)
{
    PADDRESS_FILE File = Object;
    PINET_BINDING Binding = CONTAINING_RECORD(File, INET_BINDING, File);

    ASSERT(!File->RefCount);
    ASSERT(!File->Listener);
    ASSERT(!File->Connection);
    ASSERT(!File->UdpPcb);
    ASSERT(IsListEmpty(&File->ReceiveQueue));
    ASSERT(!File->DeferredReceiveBytes);
    ReleaseReservation(Binding);
    DGFreeQueuedDatagrams(File);
    ASSERT(!File->QueuedBytes);
    MpPolicyRelease(File->MptcpPolicy);
    WfpShimEndpointClosed(File->WfpEndpointId);
    ExDeleteResourceLite(&File->Resource);
    ExFreePoolWithTag(Binding, ADDR_FILE_TAG);
}

static NTSTATUS
ValidateLocal(PIP_ADDRESS Local)
{
    PIP_INTERFACE Interface;

    if (AddrIsUnspecified(Local))
        return STATUS_SUCCESS;
    if (Local->Type == IP_ADDRESS_V6)
        return LibIPIsLocalAddress(Local) ? STATUS_SUCCESS : STATUS_INVALID_ADDRESS;
    Interface = AddrLocateInterface(Local);
    if (!Interface)
        return STATUS_INVALID_ADDRESS;
    IPDereferenceInterface(Interface);
    return STATUS_SUCCESS;
}

static NTSTATUS
BindTransport(PINET_BINDING Binding, USHORT Requested)
{
    PADDRESS_FILE File = &Binding->File;
    BOOLEAN V6 = File->Address.Type == IP_ADDRESS_V6;
    NTSTATUS Status;

    if (File->Raw)
    {
        if (V6)
            return STATUS_NOT_SUPPORTED;
        File->Send = File->Protocol == IPPROTO_ICMP ? ICMPSendDatagram : RawIPSendDatagram;
        File->HeaderIncl = File->Protocol == IPPROTO_RAW;
        return STATUS_SUCCESS;
    }
    Status = Reserve(Binding, Requested);
    if (!NT_SUCCESS(Status))
        return Status;
    if (File->Protocol == IPPROTO_UDP)
    {
        File->Send = File->Family == TDI_ADDRESS_TYPE_IP6 ? LibUDPSendDatagram : UDPSendDatagram;
        if (V6)
        {
            USHORT Port;

            Status = LibUDPOpen(File, File->Port, &Port);
            if (!NT_SUCCESS(Status))
                return Status;
            ASSERT(File->Port == Port);
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS
FileOpenAddress(PTDI_REQUEST Request, PTA_IP_ADDRESS List, USHORT Protocol, BOOLEAN Raw,
                BOOLEAN Shared, BOOLEAN Exclusive, PVOID Options)
{
    IP_ADDRESS Local = {0};
    USHORT Port, Family;
    ULONG64 EndpointId;
    BOOLEAN DualStack;
    NTSTATUS Status;
    PINET_BINDING Binding;
    PADDRESS_FILE File;
    PTEB Teb;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    UNREFERENCED_PARAMETER(Options);
    if (Protocol == IPPROTO_ICMP)
        Raw = TRUE;
    if (!Request || !List || (!Raw && Protocol != IPPROTO_TCP && Protocol != IPPROTO_UDP))
        return STATUS_INVALID_PARAMETER;
    Status = AddrGetAddress((PTRANSPORT_ADDRESS)List, &Local, &Port);
    if (!NT_SUCCESS(Status))
        return Status;
    Family = List->Address[0].AddressType;
    if (TCPUnmapFromDualStack(&Local) && List->TAAddressCount != 2)
        return STATUS_INVALID_ADDRESS;
    DualStack = List->TAAddressCount == 2 && AddrIsUnspecified(&Local);
    EndpointId = InterlockedIncrement64(&NextWfpEndpointId);
    if (Local.Type == IP_ADDRESS_V6 && !DualStack)
    {
        WFP_SHIM_ENDPOINT Endpoint = {0};

        Endpoint.EndpointId = EndpointId;
        Endpoint.WildcardAddress = AddrIsUnspecified(&Local);
        Endpoint.WildcardPort = !Port;
        Endpoint.Raw = Raw;
        Endpoint.Protocol = (UCHAR)Protocol;
        Endpoint.LocalPort = WN2H(Port);
        Endpoint.ProcessId = PsGetCurrentProcessId();
        if (!WfpShimRedirectBindV6(&Endpoint, Local.Address.IPv6Address, &Local.ScopeId))
            return STATUS_ACCESS_DENIED;
        Port = WH2N(Endpoint.LocalPort);
    }
    else if (Local.Type == IP_ADDRESS_V4 || DualStack)
    {
        WFP_SHIM_ENDPOINT Endpoint = {0};

        Endpoint.EndpointId = EndpointId;
        Endpoint.WildcardAddress = AddrIsUnspecified(&Local);
        Endpoint.WildcardPort = !Port;
        Endpoint.Raw = Raw;
        Endpoint.Protocol = (UCHAR)Protocol;
        Endpoint.LocalAddress = DN2H(Local.Address.IPv4Address);
        Endpoint.LocalPort = WN2H(Port);
        Endpoint.InterfaceType = (Endpoint.LocalAddress >> 24) == 127 ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
        Endpoint.ProcessId = PsGetCurrentProcessId();
        if (!WfpShimRedirectBind(&Endpoint))
            return STATUS_ACCESS_DENIED;
        if (Local.Type == IP_ADDRESS_V4)
            AddrInitIPv4(&Local, DH2N(Endpoint.LocalAddress));
        else if (Endpoint.LocalAddress != 0)
            return STATUS_ACCESS_DENIED;
        Port = WH2N(Endpoint.LocalPort);
    }
    Status = ValidateLocal(&Local);
    if (!NT_SUCCESS(Status))
        return Status;
    Binding = ExAllocatePoolZero(NonPagedPool, sizeof(*Binding), ADDR_FILE_TAG);
    if (!Binding)
        return STATUS_INSUFFICIENT_RESOURCES;
    File = &Binding->File;
    Status = ExInitializeResourceLite(&File->Resource);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Binding, ADDR_FILE_TAG);
        return Status;
    }
    File->RefCount = 1;
    File->Free = DeleteBinding;
    File->Address = Local;
    File->Family = Family;
    File->Protocol = Protocol;
    File->DualStack = DualStack;
    File->Raw = Raw;
    File->Reuse = Shared;
    File->Exclusive = Exclusive;
    File->TTL = IP_DEFAULT_TTL;
    File->MulticastTTL = 1;
    File->MulticastLoop = TRUE;
    File->ReceiveWindow = 0x40000; /* AFD initial receive window */
    File->ProcessId = PsGetCurrentProcessId();
    File->WfpEndpointId = EndpointId;
    KeQuerySystemTime(&File->CreationTime);
    Teb = PsGetCurrentThreadTeb();
    if (Teb)
    {
        _SEH2_TRY
        {
            File->SubProcessTag = Teb->SubProcessTag;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            File->SubProcessTag = NULL;
        }
        _SEH2_END;
    }
    InitializeListHead(&File->ReceiveQueue);
    InitializeListHead(&File->DatagramQueue);
    InitializeListHead(&File->TransmitQueue);
    ExInitializeRundownProtection(&File->ReceiveDatagramRundown);
    if (Local.Type == IP_ADDRESS_V4 || File->DualStack)
    {
        WFP_SHIM_ENDPOINT Endpoint = {0};

        Endpoint.EndpointId = File->WfpEndpointId;
        Endpoint.WildcardAddress = AddrIsUnspecified(&Local);
        Endpoint.WildcardPort = !Port;
        Endpoint.Raw = Raw;
        Endpoint.Protocol = (UCHAR)Protocol;
        Endpoint.LocalAddress = DN2H(Local.Address.IPv4Address);
        Endpoint.LocalPort = WN2H(Port);
        Endpoint.InterfaceType = (Endpoint.LocalAddress >> 24) == 127 ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
        Endpoint.ProcessId = File->ProcessId;
        if (!WfpShimAuthorizeBind(&Endpoint))
        {
            DereferenceObject(File);
            return STATUS_ACCESS_DENIED;
        }
    }
    Status = BindTransport(Binding, Port);
    if (!NT_SUCCESS(Status))
    {
        DereferenceObject(File);
        return Status;
    }
    LockObject(File);
    File->Sharers = 1;
    UnlockObject(File);
    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    Binding->Sequence = ++Publication;
    InsertTailList(&AddressFileListHead, &File->ListEntry);
    KeReleaseSpinLock(&AddressFileListLock, Irql);
    if (!Raw && Family == TDI_ADDRESS_TYPE_IP)
        AddEntity(Protocol == IPPROTO_TCP ? CO_TL_ENTITY : CL_TL_ENTITY, File, Protocol == IPPROTO_TCP ? CO_TL_TCP : CL_TL_UDP);
    Request->Handle.AddressHandle = File;
    return STATUS_SUCCESS;
}

NTSTATUS
FileCloseAddress(PTDI_REQUEST Request)
{
    PADDRESS_FILE File = Request->Handle.AddressHandle;
    PCONNECTION_ENDPOINT Listener;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    RemoveEntryList(&File->ListEntry);
    KeReleaseSpinLock(&AddressFileListLock, Irql);
    RemoveEntityByContext(File);
    LockObject(File);
    ASSERT(File->Sharers == 1);
    File->Sharers = 0;
    File->RegisteredReceiveDatagramHandler = FALSE;
    Listener = File->Listener;
    if (Listener)
        ReferenceObject(Listener);
    UnlockObject(File);
    if (Listener)
    {
        TCPClose(Listener);
        DereferenceObject(Listener);
    }
    if (File->UdpPcb)
        LibUDPClose(File);
    DGCloseReceivers(File, NULL);
    ExWaitForRundownProtectionRelease(&File->ReceiveDatagramRundown);
    IGMPLeaveAllGroups(File);
    LibIP6LeaveAllGroups(File);
    DereferenceObject(File);
    return STATUS_SUCCESS;
}

static PADDRESS_FILE
Lookup(PADDRESS_FILE Pointer, ULONG64 EndpointId)
{
    PLIST_ENTRY Entry;
    PADDRESS_FILE Found = NULL;
    KIRQL Irql;

    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    for (Entry = AddressFileListHead.Flink; Entry != &AddressFileListHead; Entry = Entry->Flink)
    {
        PADDRESS_FILE File = CONTAINING_RECORD(Entry, ADDRESS_FILE, ListEntry);

        if (Pointer ? Pointer == File : EndpointId == File->WfpEndpointId)
        {
            if (InetTryReferenceFile(File))
                Found = File;
            break;
        }
    }
    KeReleaseSpinLock(&AddressFileListLock, Irql);
    return Found;
}

PADDRESS_FILE
AddrFindByWfpEndpointId(ULONG64 EndpointId)
{
    return Lookup(NULL, EndpointId);
}

BOOLEAN
AddrFileReferenceByPointer(PADDRESS_FILE File)
{
    return File && Lookup(File, 0) != NULL;
}

BOOLEAN
AddrFileReceiveMatch(PADDRESS_FILE File, PIP_ADDRESS Destination)
{
    PIP_INTERFACE Interface;
    BOOLEAN Match;

    ASSERT_TCPIP_OBJECT_LOCKED(File);
    if (!File->Sharers)
        return FALSE;
    if (File->Address.Type != Destination->Type)
        return File->DualStack && Destination->Type == IP_ADDRESS_V4;
    if (AddrIsUnspecified(&File->Address) || AddrIsEqual(&File->Address, Destination))
        return TRUE;
    if (Destination->Type == IP_ADDRESS_V6)
        return ((PUCHAR)Destination->Address.IPv6Address)[0] == 0xff;
    if (Destination->Address.IPv4Address == MAXULONG || (DN2H(Destination->Address.IPv4Address) >> 28) == 14)
        return TRUE;
    Interface = AddrLocateInterface(&File->Address);
    if (!Interface)
        return FALSE;
    Match = IsInterfaceBroadcast(Interface, Destination);
    IPDereferenceInterface(Interface);
    return Match;
}

PADDRESS_FILE
AddrSearchFirst(PIP_ADDRESS Address, USHORT Port, USHORT Protocol, PAF_SEARCH Search)
{
    KIRQL Irql;

    Search->Address = Address;
    Search->Port = Port;
    Search->Protocol = Protocol;
    Search->After = 0;
    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    Search->Through = Publication;
    KeReleaseSpinLock(&AddressFileListLock, Irql);
    return AddrSearchNext(Search);
}

/* A delivery callback can close the next file and reuse its address. */
PADDRESS_FILE
AddrSearchNext(PAF_SEARCH Search)
{
    PLIST_ENTRY Entry;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    while (Search->After < Search->Through)
    {
        PADDRESS_FILE Candidate = NULL;
        BOOLEAN Match;

        KeAcquireSpinLock(&AddressFileListLock, &Irql);
        for (Entry = AddressFileListHead.Flink; Entry != &AddressFileListHead; Entry = Entry->Flink)
        {
            PADDRESS_FILE File = CONTAINING_RECORD(Entry, ADDRESS_FILE, ListEntry);
            PINET_BINDING Binding = CONTAINING_RECORD(File, INET_BINDING, File);

            if (Binding->Sequence > Search->Through)
                break;
            if (Binding->Sequence <= Search->After || File->Protocol != Search->Protocol ||
                File->Port != Search->Port || File->Raw != (Search->Port == 0))
                continue;
            if (InetTryReferenceFile(File))
            {
                Search->After = Binding->Sequence;
                Candidate = File;
                break;
            }
        }
        KeReleaseSpinLock(&AddressFileListLock, Irql);
        if (!Candidate)
            break;
        LockObject(Candidate);
        Match = AddrFileReceiveMatch(Candidate, Search->Address);
        UnlockObject(Candidate);
        if (Match)
            return Candidate;
        DereferenceObject(Candidate);
    }
    return NULL;
}

NTSTATUS
FileOpenConnection(PTDI_REQUEST Request, PVOID ClientContext)
{
    PCONNECTION_ENDPOINT Connection = TCPAllocateConnectionEndpoint(ClientContext);
    NTSTATUS Status;

    if (!Connection)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = TCPSocket(Connection, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (NT_SUCCESS(Status))
        Request->Handle.ConnectionContext = Connection;
    else
        TCPClose(Connection);
    return Status;
}

NTSTATUS
FileCloseConnection(PTDI_REQUEST Request)
{
    return TCPClose(Request->Handle.ConnectionContext);
}

static VOID
DeleteChannel(PVOID Object)
{
    ExFreePoolWithTag(Object, CONTROL_CHANNEL_TAG);
}

NTSTATUS
FileOpenControlChannel(PTDI_REQUEST Request)
{
    PCONTROL_CHANNEL Channel = ExAllocatePoolZero(NonPagedPool, sizeof(*Channel), CONTROL_CHANNEL_TAG);

    if (!Channel)
        return STATUS_INSUFFICIENT_RESOURCES;
    Channel->RefCount = 1;
    Channel->Free = DeleteChannel;
    KeInitializeSpinLock(&Channel->Lock);
    Request->Handle.ControlChannel = Channel;
    return STATUS_SUCCESS;
}

NTSTATUS
FileCloseControlChannel(PTDI_REQUEST Request)
{
    PCONTROL_CHANNEL Channel = Request->Handle.ControlChannel;

    DereferenceObject(Channel);
    return STATUS_SUCCESS;
}

VOID
LogActiveObjects(VOID)
{
    PLIST_ENTRY Entry;
    ULONG Addresses = 0, Connections = 0;
    KIRQL Irql;

    KeAcquireSpinLock(&AddressFileListLock, &Irql);
    for (Entry = AddressFileListHead.Flink; Entry != &AddressFileListHead; Entry = Entry->Flink)
        ++Addresses;
    KeReleaseSpinLock(&AddressFileListLock, Irql);
    KeAcquireSpinLock(&ConnectionEndpointListLock, &Irql);
    for (Entry = ConnectionEndpointListHead.Flink; Entry != &ConnectionEndpointListHead; Entry = Entry->Flink)
        ++Connections;
    KeReleaseSpinLock(&ConnectionEndpointListLock, Irql);
    DbgPrintEx(DPFLTR_TCPIP_ID, DPFLTR_TRACE_LEVEL, "TCPIP active addresses %lu connections %lu\n", Addresses, Connections);
}
