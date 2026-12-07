/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local datagram delivery with interface rundown protection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

PIP_INTERFACE Loopback;

typedef struct _LOCAL_FRAME
{
    PIP_INTERFACE Interface;
    IP_PACKET Packet;
} LOCAL_FRAME, *PLOCAL_FRAME;

static VOID
DeliverLocal(PVOID Context)
{
    PLOCAL_FRAME Local = Context;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Local->Interface == Loopback);
    IPReceive(Local->Interface, &Local->Packet);
    IPDereferenceInterface(Local->Interface);
    ExFreePoolWithTag(Local, PACKET_BUFFER_TAG);
}

static VOID
SendLocal(PVOID Context, PNDIS_PACKET Frame, UINT Offset, PVOID LinkAddress, USHORT Type)
{
    PIP_INTERFACE Interface = Loopback;
    PLOCAL_FRAME Local;
    UINT Length, Available;
    PCHAR Data;
    NDIS_STATUS Status = NDIS_STATUS_RESOURCES;
    BOOLEAN Inline;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(PC(Frame)->DLComplete);
    NdisQueryPacket(Frame, NULL, NULL, NULL, &Length);
    if (Offset >= Length || (Type != LAN_PROTO_IPv4 && Type != LAN_PROTO_IPv6))
    {
        Status = NDIS_STATUS_INVALID_PACKET;
        goto Done;
    }
    if (!Interface || !IPReferenceInterface(Interface))
    {
        Status = NDIS_STATUS_ADAPTER_REMOVED;
        goto Done;
    }
    Local = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Local), PACKET_BUFFER_TAG);
    if (!Local)
        goto Release;
    Local->Interface = Interface;
    IPInitializePacket(&Local->Packet, Type == LAN_PROTO_IPv4 ? IP_ADDRESS_V4 : IP_ADDRESS_V6);
    Local->Packet.WfpTag = PC(Frame)->WfpTag;
    Local->Packet.TotalSize = Length -= Offset;
    if (AllocatePacketWithBuffer(&Local->Packet.NdisPacket, NULL, Length) != NDIS_STATUS_SUCCESS)
        goto Free;
    GetDataPtr(Local->Packet.NdisPacket, 0, &Data, &Available);
    if (!Data || Available < Length || CopyPacketToBuffer(Data, Frame, Offset, Length) != Length)
        goto Free;

    Inline = KeGetCurrentIrql() == PASSIVE_LEVEL && IoGetRemainingStackSize() >= KERNEL_STACK_SIZE / 2;
    if (!Inline && !ChewCreate(DeliverLocal, Local))
        goto Free;
    PC(Frame)->DLComplete(PC(Frame)->Context, Frame, NDIS_STATUS_SUCCESS);
    if (Inline)
        DeliverLocal(Local);
    return;

Free:
    Local->Packet.Free(&Local->Packet);
    ExFreePoolWithTag(Local, PACKET_BUFFER_TAG);
Release:
    IPDereferenceInterface(Interface);
Done:
    PC(Frame)->DLComplete(PC(Frame)->Context, Frame, Status);
}

NDIS_STATUS
LoopRegisterAdapter(PNDIS_STRING Name, PLAN_ADAPTER *Adapter)
{
    LLIP_BIND_INFO Bind = {0};
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Loopback);
    Bind.MTU = LWIP_LOOPBACK_MTU;
    Bind.Transmit = SendLocal;
    Loopback = IPCreateInterface(&Bind);
    if (!Loopback)
        return NDIS_STATUS_RESOURCES;
    Loopback->Speed = 1073741824;
    Loopback->TransmitLinkSpeed = 1073741824;
    RtlInitUnicodeString(&Loopback->Description, L"Software Loopback Interface 1");
    if (!IPRegisterInterface(Loopback))
    {
        IPDestroyInterface(Loopback);
        Loopback = NULL;
        return NDIS_STATUS_FAILURE;
    }
    Status = IPAddInterfaceAddress(Loopback, LOOPBACK_ADDRESS_IPv4, LOOPBACK_ADDRMASK_IPv4, NULL, NULL);
    if (!NT_SUCCESS(Status))
        LoopUnregisterAdapter(NULL);
    return Status;
}

NDIS_STATUS
LoopUnregisterAdapter(PLAN_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Loopback)
    {
        IPUnregisterInterface(Loopback);
        IPDestroyInterface(Loopback);
        Loopback = NULL;
    }
    return NDIS_STATUS_SUCCESS;
}
