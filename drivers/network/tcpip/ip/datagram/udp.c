/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UDP transport, delivery, filtering and segmentation
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Original file: drivers/network/tcpip/ip/transport/udp/udp.c
 * COPYRIGHT:   See COPYING in the top level directory
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 */

#include <ntifs.h>
#include "precomp.h"
#include <udpqueue.h>
#include <icmp.h>
#include "options.h"

static PORT_SET UDPPorts;

typedef struct _UDP_DEFERRED_DELIVERY
{
    LIST_ENTRY ListEntry;
    PADDRESS_FILE AddrFile;
    ULONG InterfaceIndex;
    IP_PACKET Packet;
    UINT DataSize;
    ULONG QueueBytes;
    USHORT SrcPort;
    USHORT DstPort;
    UCHAR Storage[1];
} UDP_DEFERRED_DELIVERY, *PUDP_DEFERRED_DELIVERY;

static LIST_ENTRY UdpDeliveryQueue;
static KSPIN_LOCK UdpDeliveryLock;
static KEVENT UdpDeliveryEvent;
static HANDLE UdpDeliveryThread;
static BOOLEAN UdpDeliverySynchronous;
static BOOLEAN UdpDeliveryStop;
static LONG UDPInDatagrams;
static LONG UDPNoPorts;
static LONG UDPInErrors;
static LONG UDPOutDatagrams;

static NTSTATUS
BuildUDPPacket(PADDRESS_FILE File, PIP_PACKET Packet, PIP_ADDRESS Remote, USHORT RemotePort,
               PIP_ADDRESS Local, USHORT LocalPort, PCHAR Data, ULONG Length)
{
    PUDP_HEADER Header;
    NTSTATUS Status;
    USHORT Checksum;

    ASSERT_TCPIP_OBJECT_LOCKED(File);
    if (Length > UDP_MAX_SEND_MSG_SIZE || (Length && !Data))
        return STATUS_INVALID_BUFFER_SIZE;
    IPInitializePacket(Packet, IP_ADDRESS_V4);
    Packet->TotalSize = sizeof(IPv4_HEADER) + sizeof(*Header) + Length;
    Status = AllocatePacketWithBuffer(&Packet->NdisPacket, NULL, Packet->TotalSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = AddGenericHeaderIPv4(File, Remote, RemotePort, Local, LocalPort, Packet, Length, IPPROTO_UDP, sizeof(*Header), (PVOID *)&Header);
    if (!NT_SUCCESS(Status))
    {
        Packet->Free(Packet);
        return Status;
    }
    Header->SourcePort = LocalPort;
    Header->DestPort = RemotePort;
    Header->Length = WH2N((USHORT)(sizeof(*Header) + Length));
    Header->Checksum = 0;
    if (Length)
        RtlCopyMemory(Packet->Data, Data, Length);
    if (!File->NoChecksum)
    {
        Checksum = (USHORT)UDPv4ChecksumCalculate(Packet->Header, (PUCHAR)Header, sizeof(*Header) + Length);
        Header->Checksum = Checksum ? WH2N(Checksum) : MAXUSHORT;
    }
    return STATUS_SUCCESS;
}

static BOOLEAN UDPClassify(
    PADDRESS_FILE AddrFile,
    BOOLEAN Outbound,
    PIP_INTERFACE Interface,
    PIP_ADDRESS LocalAddress,
    USHORT LocalPort,
    PIP_ADDRESS RemoteAddress,
    USHORT RemotePort,
    PVOID IpHeader,
    ULONG IpHeaderSize,
    PVOID Data,
    ULONG DataSize,
    const WFP_SHIM_TAG *Tag)
{
    WFP_SHIM_DATAGRAM Datagram;
    UDP_HEADER UDPHeader;

    if (!WfpShimDatagramActive())
        return TRUE;

    UDPHeader.SourcePort = Outbound ? LocalPort : RemotePort;
    UDPHeader.DestPort = Outbound ? RemotePort : LocalPort;
    UDPHeader.Length = WH2N((USHORT)(DataSize + sizeof(UDP_HEADER)));
    UDPHeader.Checksum = 0;

    RtlZeroMemory(&Datagram, sizeof(Datagram));
    Datagram.EndpointId = AddrFile->WfpEndpointId;
    Datagram.Outbound = Outbound;
    Datagram.Loopback = (Interface == Loopback);
    Datagram.Protocol = IPPROTO_UDP;
    Datagram.LocalAddress = DN2H(LocalAddress->Address.IPv4Address);
    Datagram.RemoteAddress = DN2H(RemoteAddress->Address.IPv4Address);
    Datagram.LocalPort = WN2H(LocalPort);
    Datagram.RemotePort = WN2H(RemotePort);
    Datagram.InterfaceIndex = Interface->Index;
    Datagram.InterfaceType = (Interface == Loopback) ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    Datagram.ProcessId = AddrFile->ProcessId;
    Datagram.IpHeader = IpHeader;
    Datagram.IpHeaderSize = IpHeaderSize;
    Datagram.TransportHeader = &UDPHeader;
    Datagram.TransportHeaderSize = sizeof(UDPHeader);
    Datagram.Data = Data;
    Datagram.DataLength = DataSize;
    Datagram.Tag = *Tag;

    return WfpShimClassifyDatagram(&Datagram);
}

static
BOOLEAN
UDPIsBroadcastAddress(
    _In_ PIP_ADDRESS Address)
{
    BOOLEAN IsBroadcast = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (Address->Type != IP_ADDRESS_V4)
        return FALSE;

    if (Address->Address.IPv4Address == 0xFFFFFFFF)
        return TRUE;

    TcpipAcquireSpinLock(&NetTableListLock, &OldIrql);

    for (Entry = NetTableListHead.Flink; Entry != &NetTableListHead; Entry = Entry->Flink) {
        PIP_NTE Nte = CONTAINING_RECORD(Entry, IP_NTE, ListEntry);

        if (Nte->Interface != Loopback && AddrIsEqual(&Nte->Broadcast, Address))
        {
            IsBroadcast = TRUE;
            break;
        }
    }

    TcpipReleaseSpinLock(&NetTableListLock, OldIrql);

    return IsBroadcast;
}

static BOOLEAN UDPIsHeldNonUnicast(
    PIP_ADDRESS Address)
{
    ULONG Indexes[16], Count = 0, i;
    KIRQL OldIrql;
    IF_LIST_ITER(CurrentIF);

    if (UDPIsBroadcastAddress(Address))
        return TRUE;
    if ((DN2H(Address->Address.IPv4Address) & 0xf0000000) != 0xe0000000)
        return FALSE;

    TcpipAcquireSpinLock(&InterfaceListLock, &OldIrql);
    ForEachInterface(CurrentIF) {
        if (CurrentIF != Loopback && Count < RTL_NUMBER_OF(Indexes))
            Indexes[Count++] = CurrentIF->Index;
    } EndFor(CurrentIF);
    TcpipReleaseSpinLock(&InterfaceListLock, OldIrql);

    for (i = 0; i < Count; i++)
    {
        if (DN2H(Address->Address.IPv4Address) == 0xE0000001 || IGMPIsJoined(Indexes[i], Address->Address.IPv4Address))
            return TRUE;
    }
    return FALSE;
}

NTSTATUS UDPLocatePktInfoInterface(
    const UDP_SEND_CONTROL *Control,
    PIP_INTERFACE *Interface)
{
    IP_ADDRESS Source = Control->Source;
    BOOLEAN Unspecified = (Source.Address.IPv4Address == 0);
    PIP_INTERFACE Located;

    ASSERT(Control->PktInfo);
    ASSERT(Source.Type == IP_ADDRESS_V4);

    *Interface = NULL;
    if (Control->InterfaceIndex)
    {
        Located = IPLocateInterfaceByIndex(Control->InterfaceIndex);
        if (!Located)
            return STATUS_INVALID_PARAMETER;
        if (!Unspecified && !IsInterfaceAddress(Located, &Source))
        {
            IPDereferenceInterface(Located);
            return STATUS_INVALID_ADDRESS;
        }
    }
    else if (!Unspecified)
    {
        Located = IPLocateUnicastInterface(&Source);
        if (!Located)
            return UDPIsHeldNonUnicast(&Source) ? STATUS_INVALID_ADDRESS : STATUS_INVALID_PARAMETER;
    }
    else
    {
        return STATUS_SUCCESS;
    }

    *Interface = Located;
    return STATUS_SUCCESS;
}

static VOID UDPApplySendControl(
    PIP_PACKET Packet,
    const UDP_SEND_CONTROL *Control,
    BOOLEAN DontFragment,
    UCHAR QosTos)
{
    PIPv4_HEADER Header = (PIPv4_HEADER)Packet->Header;

    ASSERT(Packet->Type == IP_ADDRESS_V4);
    ASSERT(Header->FlagsFragOfs == 0);
    ASSERT((QosTos & 3) == 0);
    if (DontFragment)
        Header->FlagsFragOfs = WH2N(IPv4_DF_MASK);
    Header->Tos = (UCHAR)((Header->Tos & 3) | QosTos);
    if (!Control)
        return;
    ASSERT(Control->Ecn <= 2);
    if (Control->HopLimit)
        Header->Ttl = Control->Ttl;
    Header->Tos = (Header->Tos & ~3) | Control->Ecn;
}

static NTSTATUS UDPSendToAddress(
    PADDRESS_FILE AddrFile,
    IP_ADDRESS RemoteAddress,
    USHORT RemotePort,
    PCHAR BufferData,
    ULONG DataSize,
    const WFP_SHIM_TAG *Tag,
    const UDP_SEND_CONTROL *Control)
{
    IP_PACKET Packet;
    IP_ADDRESS LocalAddress;
    NTSTATUS Status;
    PNEIGHBOR_CACHE_ENTRY NCE;
    IP_PACKET LoopPacket;

    USHORT LocalPort;


    PNEIGHBOR_CACHE_ENTRY LoopNCE = NULL;
    BOOLEAN IsBroadcast;
    BOOLEAN IsMulticast;
    BOOLEAN DontFragment;
    UCHAR QosTos;
    ULONG Flow;
    BOOLEAN UsePktInfo;

    IsBroadcast = UDPIsBroadcastAddress(&RemoteAddress);
    IsMulticast = ((DN2H(RemoteAddress.Address.IPv4Address) & 0xf0000000) == 0xe0000000);

    LockObject(AddrFile);
    LocalAddress = AddrFile->Address;
    DontFragment = (Control && Control->DontFragmentSet) ? Control->DontFragment : (AddrFile->DF != 0);

    if (LocalAddress.Type == IP_ADDRESS_V6)
    {
        ASSERT(AddrFile->DualStack);
        ASSERT(AddrIsUnspecified(&LocalAddress));
        AddrInitIPv4(&LocalAddress, 0);
    }
    UsePktInfo = Control && Control->PktInfo && AddrIsUnspecified(&LocalAddress);
    Flow = RouteFlowKey(UsePktInfo ? Control->Source.Address.IPv4Address : LocalAddress.Address.IPv4Address, IPPROTO_UDP, AddrFile->Port, RemotePort);
    if (UsePktInfo)
    {
        Status = UDPRoutePktInfo(Control, AddrFile->MulticastInterface, Flow, &RemoteAddress, IsMulticast, IsBroadcast, &LocalAddress, &NCE);
        if (!NT_SUCCESS(Status))
        {
            UnlockObject(AddrFile);
            return Status;
        }
    }
    else if ((DN2H(RemoteAddress.Address.IPv4Address) & 0xf0000000) == 0xe0000000)
    {
        ULONG Selector = AddrFile->MulticastInterface;
        if (!Selector) Selector = LocalAddress.Address.IPv4Address;
        NCE = RouteGetMulticastRoute(&RemoteAddress, Selector);
        if (!NCE)
        {
            TCPIP_STATS_INC(IPSnmpStats.ipsi_outnoroutes);
            UnlockObject(AddrFile);
            return STATUS_NETWORK_UNREACHABLE;
        }
        if (AddrIsUnspecified(&LocalAddress)) GetInterfaceSourceAddress(NCE->Interface, &RemoteAddress, &NCE->Address, &LocalAddress);
    }
    else if (AddrFile->UnicastInterface)
    {
        PIP_INTERFACE Interface = GetMulticastInterface(AddrFile->UnicastInterface);

        NCE = Interface ? RouteIPv4(&RemoteAddress, Interface, Flow) : NULL;
        if (Interface)
            IPDereferenceInterface(Interface);
        if (!NCE)
        {
            UnlockObject(AddrFile);
            return STATUS_INVALID_ADDRESS;
        }
        if (AddrIsUnspecified(&LocalAddress)) GetInterfaceSourceAddress(NCE->Interface, &RemoteAddress, &NCE->Address, &LocalAddress);
    }
    else if (AddrIsUnspecified(&LocalAddress))
    {
        NCE = RouteIPv4(&RemoteAddress, NULL, Flow);
        if (!NCE)
        {
            TCPIP_STATS_INC(IPSnmpStats.ipsi_outnoroutes);
            UnlockObject(AddrFile);
            return STATUS_NETWORK_UNREACHABLE;
        }
        GetInterfaceSourceAddress(NCE->Interface, &RemoteAddress, &NCE->Address, &LocalAddress);
    }
    else
    {
        PIP_INTERFACE Interface = AddrLocateInterface(&LocalAddress);

        if (!Interface)
        {
            UnlockObject(AddrFile);
            return STATUS_INVALID_ADDRESS;
        }
        NCE = RouteIPv4(&RemoteAddress, Interface->WeakHostSend || Interface == Loopback ? NULL : Interface, Flow);
        IPDereferenceInterface(Interface);
        if (!NCE) {
            TCPIP_STATS_INC(IPSnmpStats.ipsi_outnoroutes);
            UnlockObject(AddrFile);
            return STATUS_NETWORK_UNREACHABLE;
        }
    }

    if (DontFragment && sizeof(IPv4_HEADER) + sizeof(UDP_HEADER) + DataSize > NCE->Interface->MTU)
    {
        UnlockObject(AddrFile);
        NBDereferenceNeighbor(NCE);
        return STATUS_BUFFER_OVERFLOW;
    }

    LocalPort = AddrFile->Port;
    UnlockObject(AddrFile);

    if (!UDPClassify(AddrFile, TRUE, NCE->Interface, &LocalAddress, LocalPort, &RemoteAddress, RemotePort, NULL, 0, BufferData, DataSize, Tag))
    {
        NBDereferenceNeighbor(NCE);
        return STATUS_SUCCESS;
    }
    LockObject(AddrFile);
    Status = BuildUDPPacket(AddrFile, &Packet, &RemoteAddress, RemotePort, &LocalAddress, LocalPort, BufferData, DataSize);
    if (NT_SUCCESS(Status) && (IsBroadcast || IsMulticast) && Loopback != NULL && NCE->Interface != Loopback)
    {
        LoopNCE = NBLocateNeighbor(&Loopback->Unicast, Loopback);
        if (LoopNCE && !NT_SUCCESS(BuildUDPPacket(AddrFile, &LoopPacket, &RemoteAddress, RemotePort, &LocalAddress, LocalPort, BufferData, DataSize)))
        {
            NBDereferenceNeighbor(LoopNCE);
            LoopNCE = NULL;
        }
    }
    QosTos = AddrFile->QosTos;
    UnlockObject(AddrFile);
    if (!NT_SUCCESS(Status))
    {
        NBDereferenceNeighbor(NCE);
        return Status;
    }
    UDPApplySendControl(&Packet, Control, DontFragment, QosTos);
    if (LoopNCE != NULL)
        UDPApplySendControl(&LoopPacket, Control, DontFragment, QosTos);

    Packet.WfpTag = *Tag;
    Status = IPSendDatagram(&Packet, NCE);
    NBDereferenceNeighbor(NCE);
    if (NT_SUCCESS(Status))
        InterlockedIncrement(&UDPOutDatagrams);

    if (LoopNCE != NULL)
    {
        LoopPacket.WfpTag = *Tag;
        IPSendDatagram(&LoopPacket, LoopNCE);
        NBDereferenceNeighbor(LoopNCE);
    }

    return Status;
}

NTSTATUS
UDPSendDatagram(PADDRESS_FILE AddrFile, PTDI_CONNECTION_INFORMATION ConnInfo, PCHAR BufferData, ULONG DataSize, PULONG DataUsed)
{
    static const WFP_SHIM_TAG NoTag;
    UDP_SEND_CONTROL Control;
    IP_ADDRESS RemoteAddress;
    USHORT RemotePort;
    NTSTATUS Status;
    ULONG SendMsgSize, Offset, Chunk;

    *DataUsed = 0;
    if (!ConnInfo || !ConnInfo->RemoteAddress || ConnInfo->RemoteAddressLength < (LONG)sizeof(TA_IP_ADDRESS))
        return STATUS_INVALID_ADDRESS;
    if (((PTRANSPORT_ADDRESS)ConnInfo->RemoteAddress)->Address[0].AddressType == TDI_ADDRESS_TYPE_IP6 &&
        ConnInfo->RemoteAddressLength < (LONG)sizeof(TA_IP6_ADDRESS))
        return STATUS_INVALID_ADDRESS;
    Status = AddrBuildAddress(ConnInfo->RemoteAddress, &RemoteAddress, &RemotePort);
    if (!NT_SUCCESS(Status))
        return Status;
    if (RemoteAddress.Type == IP_ADDRESS_V6 &&
        (AddrFile->Family != TDI_ADDRESS_TYPE_IP6 || !TCPUnmapFromDualStack(&RemoteAddress)))
        return STATUS_INVALID_ADDRESS;
    Status = UDPParseSendControl(ConnInfo, !AddrIsUnspecified(&AddrFile->Address), FALSE, &Control);
    if (!NT_SUCCESS(Status))
        return Status;

    SendMsgSize = Control.SendMsgSizeSet ? Control.SendMsgSize : ReadULongAcquire(&AddrFile->SendMsgSize);
    if (SendMsgSize == 0 || SendMsgSize >= DataSize)
        SendMsgSize = DataSize;
    if (SendMsgSize > UDP_MAX_SEND_MSG_SIZE)
        return STATUS_BUFFER_OVERFLOW;

    Offset = 0;
    do
    {
        Chunk = min(SendMsgSize, DataSize - Offset);
        Status = UDPSendToAddress(AddrFile, RemoteAddress, RemotePort, Offset ? BufferData + Offset : BufferData, Chunk, &NoTag, &Control);
        if (!NT_SUCCESS(Status))
            return Status;
        Offset += Chunk;
        *DataUsed = Offset;
    } while (Offset < DataSize);
    return STATUS_SUCCESS;
}

typedef struct _UDP_WFP_INJECTION
{
    BOOLEAN Send;
    ULONG64 EndpointId;
    ULONG RemoteAddress;
    ULONG InterfaceIndex;
    WFP_SHIM_TAG Tag;
    PWFP_SHIM_COMPLETE Complete;
    PVOID Context;
    ULONG Length;
    UCHAR Data[ANYSIZE_ARRAY];
} UDP_WFP_INJECTION, *PUDP_WFP_INJECTION;

static NTSTATUS UDPInjectReceive(
    PUDP_WFP_INJECTION Injection)
{
    PIPv4_HEADER IPv4Header = (PIPv4_HEADER)Injection->Data;
    PIP_INTERFACE Interface = NULL;
    PNDIS_PACKET NdisPacket;
    IP_PACKET IPPacket;
    KIRQL OldIrql;
    IF_LIST_ITER(CurrentIF);

    if (Injection->Length < sizeof(IPv4_HEADER))
        return STATUS_INVALID_PARAMETER;

    if ((DN2H(IPv4Header->SrcAddr) >> 24) == 127 || (DN2H(IPv4Header->DstAddr) >> 24) == 127)
        return STATUS_DATA_NOT_ACCEPTED;

    TcpipAcquireSpinLock(&InterfaceListLock, &OldIrql);
    ForEachInterface(CurrentIF) {
        if (CurrentIF->Index == Injection->InterfaceIndex) {
            if (IPReferenceInterface(CurrentIF)) Interface = CurrentIF;
            break;
        }
    } EndFor(CurrentIF);
    TcpipReleaseSpinLock(&InterfaceListLock, OldIrql);
    if (!Interface)
        return STATUS_INVALID_PARAMETER;

    if (!NT_SUCCESS(AllocatePacketWithBuffer(&NdisPacket, (PCHAR)Injection->Data, Injection->Length)))
    {
        IPDereferenceInterface(Interface);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    IPInitializePacket(&IPPacket, 0);
    IPPacket.NdisPacket = NdisPacket;
    GetDataPtr(NdisPacket, 0, (PCHAR *)&IPPacket.Header, &IPPacket.TotalSize);
    IPPacket.MappedHeader = TRUE;
    IPPacket.WfpTag = Injection->Tag;

    IPReceive(Interface, &IPPacket);
    IPDereferenceInterface(Interface);

    return IPPacket.WfpAccepted ? STATUS_SUCCESS : STATUS_DATA_NOT_ACCEPTED;
}

static VOID UDPInjectWorker(
    PVOID Context)
{
    PUDP_WFP_INJECTION Injection = Context;
    PUDP_HEADER UDPHeader = (PUDP_HEADER)Injection->Data;
    PADDRESS_FILE AddrFile;
    IP_ADDRESS RemoteAddress;
    NTSTATUS Status;

    if (!Injection->Send)
    {
        Status = UDPInjectReceive(Injection);
    }
    else if ((AddrFile = AddrFindByWfpEndpointId(Injection->EndpointId)) == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
    }
    else
    {
        if (AddrFile->Protocol != IPPROTO_UDP || AddrFile->Raw || Injection->Length < sizeof(UDP_HEADER))
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            AddrInitIPv4(&RemoteAddress, DH2N(Injection->RemoteAddress));
            Status = UDPSendToAddress(AddrFile,
                                      RemoteAddress,
                                      UDPHeader->DestPort,
                                      (PCHAR)(UDPHeader + 1),
                                      Injection->Length - sizeof(UDP_HEADER),
                                      &Injection->Tag,
                                      NULL);
        }
        DereferenceObject(AddrFile);
    }

    Injection->Complete(Injection->Context, Status);
    ExFreePoolWithTag(Injection, PACKET_BUFFER_TAG);
}

static NTSTATUS UDPQueueInjection(
    BOOLEAN Send,
    ULONG64 EndpointId,
    ULONG RemoteAddress,
    ULONG InterfaceIndex,
    const VOID *Data,
    ULONG Length,
    const WFP_SHIM_TAG *Tag,
    PWFP_SHIM_COMPLETE Complete,
    PVOID Context)
{
    PUDP_WFP_INJECTION Injection;

    Injection = ExAllocatePoolWithTag(NonPagedPool,
                                      FIELD_OFFSET(UDP_WFP_INJECTION, Data) + Length,
                                      PACKET_BUFFER_TAG);
    if (!Injection)
        return STATUS_INSUFFICIENT_RESOURCES;

    Injection->Send = Send;
    Injection->EndpointId = EndpointId;
    Injection->RemoteAddress = RemoteAddress;
    Injection->InterfaceIndex = InterfaceIndex;
    Injection->Tag = *Tag;
    Injection->Complete = Complete;
    Injection->Context = Context;
    Injection->Length = Length;
    RtlCopyMemory(Injection->Data, Data, Length);

    if (!ChewCreate(UDPInjectWorker, Injection))
    {
        ExFreePoolWithTag(Injection, PACKET_BUFFER_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI UDPWfpInjectSend(
    ULONG64 EndpointId,
    ULONG RemoteAddress,
    const VOID *Datagram,
    ULONG Length,
    const WFP_SHIM_TAG *Tag,
    PWFP_SHIM_COMPLETE Complete,
    PVOID Context)
{
    return UDPQueueInjection(TRUE, EndpointId, RemoteAddress, 0, Datagram, Length, Tag, Complete, Context);
}

static NTSTATUS NTAPI UDPWfpInjectReceive(
    ULONG InterfaceIndex,
    const VOID *Packet,
    ULONG Length,
    const WFP_SHIM_TAG *Tag,
    PWFP_SHIM_COMPLETE Complete,
    PVOID Context)
{
    return UDPQueueInjection(FALSE, 0, 0, InterfaceIndex, Packet, Length, Tag, Complete, Context);
}


static VOID NTAPI
UdpDeliveryWorkerThread(PVOID Context)
{
    KIRQL OldIrql;
    PLIST_ENTRY Entry;
    PUDP_DEFERRED_DELIVERY Delivery;
    BOOLEAN Stop;

    UNREFERENCED_PARAMETER(Context);

    for (;;)
    {
        KeWaitForSingleObject(&UdpDeliveryEvent, Executive, KernelMode, FALSE, NULL);

        for (;;)
        {
            KeAcquireSpinLock(&UdpDeliveryLock, &OldIrql);
            if (IsListEmpty(&UdpDeliveryQueue))
            {
                Stop = UdpDeliveryStop;
                KeReleaseSpinLock(&UdpDeliveryLock, OldIrql);
                break;
            }

            Entry = RemoveHeadList(&UdpDeliveryQueue);
            Delivery = CONTAINING_RECORD(Entry, UDP_DEFERRED_DELIVERY, ListEntry);
            /* The receiver can act on this datagram before DGDeliverData returns */
            ASSERT(Delivery->AddrFile->DeferredReceiveBytes >= UDPReceiveCharge(Delivery->DataSize));
            Delivery->AddrFile->DeferredReceiveBytes -= UDPReceiveCharge(Delivery->DataSize);
            KeReleaseSpinLock(&UdpDeliveryLock, OldIrql);

            DGDeliverData(Delivery->AddrFile,
                          &Delivery->Packet.SrcAddr,
                          &Delivery->Packet.DstAddr,
                          Delivery->SrcPort,
                          Delivery->DstPort,
                          &Delivery->Packet,
                          Delivery->DataSize,
                          Delivery->InterfaceIndex);

            DereferenceObject(Delivery->AddrFile);
            ExFreePoolWithTag(Delivery, DATAGRAM_QUEUE_TAG);
        }

        if (Stop)
            break;
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID
UDPStopDeliveryThread(VOID)
{
    KIRQL OldIrql;

    if (UdpDeliverySynchronous)
        return;

    KeAcquireSpinLock(&UdpDeliveryLock, &OldIrql);
    UdpDeliveryStop = TRUE;
    KeReleaseSpinLock(&UdpDeliveryLock, OldIrql);
    KeSetEvent(&UdpDeliveryEvent, 0, FALSE);
    ZwWaitForSingleObject(UdpDeliveryThread, FALSE, NULL);
    ZwClose(UdpDeliveryThread);
    UdpDeliveryThread = NULL;
}

typedef enum _UDP_DEFER_RESULT
{
    UdpDeferUnavailable,
    UdpDeferQueued,
    UdpDeferDropped
} UDP_DEFER_RESULT;

static UDP_DEFER_RESULT
UDPDeferDelivery(
    _In_ PADDRESS_FILE AddrFile,
    _In_ PIP_INTERFACE Interface,
    _In_ PIP_PACKET IPPacket,
    _In_ UINT DataSize,
    _In_ USHORT SrcPort,
    _In_ USHORT DstPort)
{
    PUDP_DEFERRED_DELIVERY Delivery;
    ULONG HeaderSize = IPPacket->HeaderSize;
    ULONG QueueBytes = FIELD_OFFSET(UDP_DEFERRED_DELIVERY, Storage) + HeaderSize + DataSize;
    KIRQL OldIrql;
    BOOLEAN Drop = FALSE;

    if (UdpDeliverySynchronous)
        return UdpDeferUnavailable;

    Delivery = ExAllocatePoolWithTag(NonPagedPool,
                                     QueueBytes,
                                     DATAGRAM_QUEUE_TAG);
    if (!Delivery)
        return UdpDeferDropped; /* UDP may drop under resource pressure. */

    RtlCopyMemory(Delivery->Storage, IPPacket->Header, HeaderSize);
    RtlCopyMemory(Delivery->Storage + HeaderSize, IPPacket->Data, DataSize);

    Delivery->Packet = *IPPacket;
    Delivery->Packet.Header = Delivery->Storage;
    Delivery->Packet.Data = Delivery->Storage + HeaderSize;
    Delivery->Packet.TotalSize = HeaderSize + DataSize;
    Delivery->AddrFile = AddrFile;
    Delivery->InterfaceIndex = Interface->Index;
    Delivery->DataSize = DataSize;
    Delivery->QueueBytes = QueueBytes;
    Delivery->SrcPort = SrcPort;
    Delivery->DstPort = DstPort;

    ReferenceObject(AddrFile);

    KeAcquireSpinLock(&UdpDeliveryLock, &OldIrql);
    if (UdpDeliveryStop || !UDPChargeReceiveQueue(&AddrFile->DeferredReceiveBytes,
                                                ReadULongAcquire(&AddrFile->ReceiveWindow), UDPReceiveCharge(DataSize)))
    {
        Drop = TRUE;
    }
    else
    {
        InsertTailList(&UdpDeliveryQueue, &Delivery->ListEntry);
        KeSetEvent(&UdpDeliveryEvent, 0, FALSE);
    }
    KeReleaseSpinLock(&UdpDeliveryLock, OldIrql);

    if (Drop)
    {
        DereferenceObject(AddrFile);
        ExFreePoolWithTag(Delivery, DATAGRAM_QUEUE_TAG);
    }

    return Drop ? UdpDeferDropped : UdpDeferQueued;
}

static
BOOLEAN
UDPDeliverToAddrFile(
    _In_ PADDRESS_FILE AddrFile,
    _In_ PIP_INTERFACE Interface,
    _In_ PIP_PACKET IPPacket,
    _In_ PIPv4_HEADER IPv4Header,
    _In_ PUDP_HEADER UDPHeader,
    _In_ UINT DataSize)
{
    if (!UDPClassify(AddrFile,
                     FALSE,
                     Interface,
                     &IPPacket->DstAddr,
                     UDPHeader->DestPort,
                     &IPPacket->SrcAddr,
                     UDPHeader->SourcePort,
                     IPv4Header,
                     IPPacket->HeaderSize,
                     IPPacket->Data,
                     DataSize,
                     &IPPacket->WfpTag))
    {
        return FALSE;
    }

    IPPacket->WfpAccepted = TRUE;
    switch (UDPDeferDelivery(AddrFile, Interface, IPPacket, DataSize,
                             UDPHeader->SourcePort, UDPHeader->DestPort))
    {
        case UdpDeferUnavailable:
            DGDeliverData(AddrFile,
                          &IPPacket->SrcAddr,
                          &IPPacket->DstAddr,
                          UDPHeader->SourcePort,
                          UDPHeader->DestPort,
                          IPPacket,
                          DataSize,
                          Interface->Index);
            break;

        case UdpDeferQueued:
            break;

        case UdpDeferDropped:
            return FALSE;
    }
    return TRUE;
}

VOID
UDPReceive(PIP_INTERFACE Interface, PIP_PACKET IPPacket)
{
    PIPv4_HEADER IPv4Header = IPPacket->Header;
    PUDP_HEADER UDPHeader = IPPacket->Data;
    PIP_ADDRESS SrcAddress = &IPPacket->SrcAddr;
    PIP_ADDRESS DstAddress = &IPPacket->DstAddr;
    PIP_INTERFACE SourceInterface;
    PADDRESS_FILE AddrFile, Chosen = NULL;
    BOOLEAN IsMulticast, DeliverToAll, ChosenSpecific = FALSE;
    BOOLEAN Delivered = FALSE, Refused = FALSE;
    ULONG MemberIndex;
    UINT Length, DataSize;
    AF_SEARCH SearchContext;

    ASSERT(IPPacket->Type == IP_ADDRESS_V4);
    if (IPPacket->TotalSize < IPPacket->HeaderSize + sizeof(*UDPHeader))
        goto Invalid;
    Length = WN2H(UDPHeader->Length);
    if (Length < sizeof(*UDPHeader) || Length > IPPacket->TotalSize - IPPacket->HeaderSize)
        goto Invalid;
    if (UDPHeader->Checksum && (USHORT)UDPv4ChecksumCalculate(IPv4Header, (PUCHAR)UDPHeader, Length))
        goto Invalid;
    IPPacket->Data = UDPHeader + 1;
    IPPacket->Position = IPPacket->HeaderSize + sizeof(*UDPHeader);
    DataSize = Length - sizeof(*UDPHeader);
    IsMulticast = (DN2H(DstAddress->Address.IPv4Address) >> 28) == 14;
    MemberIndex = Interface->Index;
    if (IsMulticast && Interface == Loopback)
    {
        SourceInterface = AddrLocateInterface(SrcAddress);
        if (SourceInterface)
        {
            MemberIndex = SourceInterface->Index;
            IPDereferenceInterface(SourceInterface);
        }
    }
    DeliverToAll = IsMulticast || UDPIsBroadcastAddress(DstAddress);
    AddrFile = AddrSearchFirst(DstAddress, UDPHeader->DestPort, IPPROTO_UDP, &SearchContext);
    while (AddrFile)
    {
        if (DeliverToAll)
        {
            if (!IsMulticast || ((Interface != Loopback || ReadBooleanAcquire(&AddrFile->MulticastLoop)) &&
                                 IGMPIsMember(AddrFile, MemberIndex, DstAddress->Address.IPv4Address)))
            {
                if (UDPDeliverToAddrFile(AddrFile, Interface, IPPacket, IPv4Header, UDPHeader, DataSize))
                    Delivered = TRUE;
                else
                    Refused = TRUE;
            }
        }
        else if (!Chosen || (!ChosenSpecific && !AddrIsUnspecified(&AddrFile->Address)))
        {
            if (Chosen)
                DereferenceObject(Chosen);
            Chosen = AddrFile;
            ChosenSpecific = !AddrIsUnspecified(&Chosen->Address);
            AddrFile = NULL;
        }
        if (AddrFile)
            DereferenceObject(AddrFile);
        AddrFile = AddrSearchNext(&SearchContext);
    }
    if (Chosen)
    {
        Delivered = UDPDeliverToAddrFile(Chosen, Interface, IPPacket, IPv4Header, UDPHeader, DataSize);
        Refused = !Delivered;
        DereferenceObject(Chosen);
    }
    else if (!DeliverToAll && !AddrIsUnspecified(SrcAddress) && !UDPIsBroadcastAddress(SrcAddress) &&
             (DN2H(SrcAddress->Address.IPv4Address) >> 28) != 14)
    {
        ICMPSendDestinationUnreachable(Interface, IPPacket, UDPHeader, ICMP_CODE_DU_PORT_UNREACH, 0);
    }
    if (Delivered)
        InterlockedIncrement(&UDPInDatagrams);
    else if (Refused)
        InterlockedIncrement(&UDPInErrors);
    else
        InterlockedIncrement(&UDPNoPorts);
    return;
Invalid:
    InterlockedIncrement(&UDPInErrors);
}

VOID UDPReceiveUnreachable(PIP_INTERFACE Interface, PIP_PACKET IPPacket)
/*
 * FUNCTION: Reports an ICMP port unreachable message to the socket whose datagram it answers
 * ARGUMENTS:
 *     Interface = Interface the message was received on
 *     IPPacket  = The ICMP message
 */
{
  PUCHAR Icmp = IPPacket->Data;
  UINT DataSize = IPPacket->TotalSize - IPPacket->HeaderSize;
  PADDRESS_FILE AddrFile, Chosen = NULL;
  IP_ADDRESS Local, Remote;
  PIP_INTERFACE Owner;
  AF_SEARCH SearchContext;
  PIPv4_HEADER Quoted;
  PUDP_HEADER QuotedUdp;
  ULONG QuotedHeader;

  UNREFERENCED_PARAMETER(Interface);

  if (DataSize < sizeof(ICMP_HEADER) + sizeof(IPv4_HEADER) + sizeof(UDP_HEADER))
    return;

  Quoted = (PIPv4_HEADER)(Icmp + sizeof(ICMP_HEADER));
  QuotedHeader = (Quoted->VerIHL & 0x0F) * 4;
  if ((Quoted->VerIHL >> 4) != 4 || QuotedHeader < sizeof(IPv4_HEADER) ||
      DataSize < sizeof(ICMP_HEADER) + QuotedHeader + sizeof(UDP_HEADER) || Quoted->Protocol != IPPROTO_UDP)
    return;

  /* The quoted datagram has to be one this host could have sent */
  AddrInitIPv4(&Local, Quoted->SrcAddr);
  AddrInitIPv4(&Remote, Quoted->DstAddr);
  Owner = AddrLocateInterface(&Local);
  if (!Owner)
    return;
  IPDereferenceInterface(Owner);

  QuotedUdp = (PUDP_HEADER)((PUCHAR)Quoted + QuotedHeader);
  AddrFile = AddrSearchFirst(&Local, QuotedUdp->SourcePort, IPPROTO_UDP, &SearchContext);
  while (AddrFile != NULL) {
    if (Chosen == NULL || (AddrIsUnspecified(&Chosen->Address) && !AddrIsUnspecified(&AddrFile->Address))) {
      if (Chosen != NULL)
        DereferenceObject(Chosen);
      Chosen = AddrFile;
    } else {
      DereferenceObject(AddrFile);
    }
    AddrFile = AddrSearchNext(&SearchContext);
  }

  if (Chosen != NULL) {
    DGDeliverError(Chosen, &Remote, QuotedUdp->DestPort, STATUS_PORT_UNREACHABLE);
    DereferenceObject(Chosen);
  }
}


static const WFP_SHIM_DISPATCH UDPWfpDispatch =
{
    UDPWfpInjectSend,
    UDPWfpInjectReceive,
    LibTCPWfpInjectStream
};

VOID
UDPGetStatistics(
    PMIB_UDPSTATS Statistics)
{
    KIRQL OldIrql;
    ULONG Index;
    ULONG Addresses = 0;

    ASSERT(Statistics != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    RtlZeroMemory(Statistics, sizeof(*Statistics));
    Statistics->dwInDatagrams = (DWORD)InterlockedCompareExchange(&UDPInDatagrams, 0, 0);
    Statistics->dwNoPorts = (DWORD)InterlockedCompareExchange(&UDPNoPorts, 0, 0);
    Statistics->dwInErrors = (DWORD)InterlockedCompareExchange(&UDPInErrors, 0, 0);
    Statistics->dwOutDatagrams = (DWORD)InterlockedCompareExchange(&UDPOutDatagrams, 0, 0);

    TcpipAcquireSpinLock(&EntityListLock, &OldIrql);
    for (Index = 0; Index < EntityCount; Index++)
    {
        if (EntityList[Index].tei_entity != CL_TL_ENTITY || EntityList[Index].flags != CL_TL_UDP)
            continue;
        ASSERT(EntityList[Index].context != NULL);
        ASSERT(((PADDRESS_FILE)EntityList[Index].context)->Address.Type == IP_ADDRESS_V4);
        Addresses++;
    }
    ASSERT(Addresses <= EntityCount);
    TcpipReleaseSpinLock(&EntityListLock, OldIrql);
    Statistics->dwNumAddrs = Addresses;
}

NTSTATUS
UDPStartup(VOID)
{
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = PortsStartup(&UDPPorts, 1, MAXUSHORT);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeListHead(&UdpDeliveryQueue);
    KeInitializeSpinLock(&UdpDeliveryLock);
    KeInitializeEvent(&UdpDeliveryEvent, SynchronizationEvent, FALSE);
    UdpDeliveryStop = FALSE;
    UdpDeliveryThread = NULL;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&UdpDeliveryThread, SYNCHRONIZE, &Attributes, NULL, NULL, UdpDeliveryWorkerThread, NULL);
    UdpDeliverySynchronous = !NT_SUCCESS(Status);
    IPRegisterProtocol(IPPROTO_UDP, UDPReceive);
    WfpShimRegister(&UDPWfpDispatch);
    return STATUS_SUCCESS;
}

NTSTATUS
UDPShutdown(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    WfpShimRegister(NULL);
    IPRegisterProtocol(IPPROTO_UDP, NULL);
    UDPStopDeliveryThread();
    PortsShutdown(&UDPPorts);
    return STATUS_SUCCESS;
}

UINT
UDPAllocatePort(UINT Hint)
{
    if (Hint)
        return AllocatePort(&UDPPorts, Hint) ? Hint : MAXULONG;
    return AllocatePortFromRange(&UDPPorts, DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST);
}

VOID
UDPFreePort(UINT Port)
{
    DeallocatePort(&UDPPorts, Port);
}
