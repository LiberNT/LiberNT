/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Address object options for TCP, UDP and raw IP sockets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "socket_options.h"
#include "../tcpip/ip/datagram/options.h"
#include <libernt/drivers/qosmark.h>
#include <libernt/drivers/udprecv.h>
#include <libernt/drivers/tcplisten.h>

NTSTATUS
InetChangeMembership(PVOID Owner, PIP_MEMBERSHIP_REQUEST Request)
{
    PIP_INTERFACE Interface;
    IPv4_RAW_ADDRESS Group;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Owner != NULL);
    ASSERT(Request != NULL);
    if (Request->Family == TDI_ADDRESS_TYPE_IP6)
        return LibIP6ChangeMembership(Owner, Request->Interface, Request->Group, Request->Join != 0);
    if (Request->Family != TDI_ADDRESS_TYPE_IP)
        return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(&Group, Request->Group, sizeof(Group));
    Interface = GetMulticastInterface(Request->Interface);
    if (!Interface)
    {
        if (!Request->Join && !Request->Interface)
            return IGMPLeaveGroup(Owner, NULL, Group, TRUE);
        return STATUS_INVALID_PARAMETER;
    }
    if (Request->Join)
        Status = IGMPJoinGroup(Owner, Interface, Group, !Request->Interface);
    else
        Status = IGMPLeaveGroup(Owner, Interface, Group, !Request->Interface);
    IPDereferenceInterface(Interface);
    return Status;
}

static NTSTATUS
ChangeGroup(PADDRESS_FILE File, BOOLEAN Join, const UCHAR *Data, UINT Size)
{
    IP_MEMBERSHIP_REQUEST Request = {0};
    UINT Length;

    ASSERT(Data != NULL);
    if (Size == sizeof(IPv4_RAW_ADDRESS) + sizeof(ULONG))
    {
        Request.Family = TDI_ADDRESS_TYPE_IP;
        Length = sizeof(IPv4_RAW_ADDRESS);
    }
    else if (Size == sizeof(Request.Group) + sizeof(ULONG) && File->Family == TDI_ADDRESS_TYPE_IP6)
    {
        Request.Family = TDI_ADDRESS_TYPE_IP6;
        Length = sizeof(Request.Group);
    }
    else
        return STATUS_INVALID_PARAMETER;
    Request.Join = Join;
    RtlCopyMemory(Request.Group, Data, Length);
    RtlCopyMemory(&Request.Interface, Data + Length, sizeof(Request.Interface));
    return InetChangeMembership(File, &Request);
}

static NTSTATUS
AccessScalarLocked(PADDRESS_FILE File, ULONG Option, PULONG Value, BOOLEAN Set)
{
    PBOOLEAN Flag;
    BOOLEAN Invert = FALSE;
    ULONG Limit;

    ASSERT_TCPIP_OBJECT_LOCKED(File);
    ASSERT(Value != NULL);
    switch (Option)
    {
        case AO_OPTION_TTL:
        case AO_OPTION_MCASTTTL:
        {
            PUCHAR Ttl = Option == AO_OPTION_TTL ? &File->TTL : &File->MulticastTTL;

            if (!Set)
                *Value = *Ttl;
            else if (*Value > MAXUCHAR || (!*Value && Option == AO_OPTION_TTL))
                return STATUS_INVALID_PARAMETER;
            else
                *Ttl = (UCHAR)*Value;
            return STATUS_SUCCESS;
        }
        case AO_OPTION_MCASTIF:
        case AO_OPTION_IP_UCASTIF:
        {
            PULONG Selector = Option == AO_OPTION_MCASTIF ? &File->MulticastInterface : &File->UnicastInterface;

            if (Set)
                *Selector = *Value;
            else
                *Value = *Selector;
            return STATUS_SUCCESS;
        }
        case AO_OPTION_BROADCAST:
        case AO_OPTION_IP_DONTFRAGMENT:
        case AO_OPTION_IP_HDRINCL:
        {
            PUINT Field;

            if (Option == AO_OPTION_IP_HDRINCL && !File->Raw)
                return STATUS_INVALID_PARAMETER;
            Field = Option == AO_OPTION_IP_HDRINCL ? &File->HeaderIncl :
                    Option == AO_OPTION_BROADCAST ? &File->BCast : &File->DF;
            if (Set)
                *Field = *Value != 0;
            else
                *Value = *Field;
            return STATUS_SUCCESS;
        }
        case AO_OPTION_UDP_SEND_MSG_SIZE:
            if (File->Protocol != IPPROTO_UDP)
                return STATUS_INVALID_PARAMETER;
            Limit = File->Family == TDI_ADDRESS_TYPE_IP6 ? UDP_MAX_SEND_MSG_SIZE6 : UDP_MAX_SEND_MSG_SIZE;
            if (!Set)
                *Value = File->SendMsgSize;
            else if (*Value > Limit)
                return STATUS_INVALID_PARAMETER;
            else
                WriteULongRelease(&File->SendMsgSize, *Value);
            return STATUS_SUCCESS;
        case AO_OPTION_UDP_RECEIVE_WINDOW:
            if (File->Protocol != IPPROTO_UDP || !Set)
                return STATUS_INVALID_PARAMETER;
            WriteULongRelease(&File->ReceiveWindow, *Value);
            return STATUS_SUCCESS;
        case AO_OPTION_QOS_DSCP:
            if (!Set || (*Value != QOS_MARK_UNMARKED && *Value > QOS_MARK_DSCP_LAST))
                return STATUS_INVALID_PARAMETER;
            File->QosTos = *Value == QOS_MARK_UNMARKED ? 0 : (UCHAR)(*Value << 2);
            ASSERT((File->QosTos & 3) == 0);
            return STATUS_SUCCESS;
        case AO_OPTION_XSUM:
        case AO_OPTION_UDP_CONNRESET:
            if (File->Protocol != IPPROTO_UDP)
                return STATUS_INVALID_PARAMETER;
            Flag = Option == AO_OPTION_XSUM ? &File->NoChecksum : &File->NoPortUnreachable;
            Invert = TRUE;
            break;
        case AO_OPTION_MCASTLOOP:
            Flag = &File->MulticastLoop;
            break;
        case AO_OPTION_IP_PKTINFO:
            Flag = &File->RecvPktInfo;
            break;
        case AO_OPTION_IP_RECVTTL:
            Flag = &File->RecvTtl;
            break;
        case AO_OPTION_IP_RECVTOS:
            Flag = &File->RecvTos;
            break;
        case AO_OPTION_IP_RECVECN:
            Flag = &File->RecvEcn;
            break;
        case AO_OPTION_IP_RECVDSTADDR:
            Flag = &File->RecvDstAddr;
            break;
        case AO_OPTION_IPV6_PKTINFO:
            Flag = &File->RecvPktInfo6;
            break;
        case AO_OPTION_IPV6_RECVHOPLIMIT:
            Flag = &File->RecvHopLimit6;
            break;
        case AO_OPTION_IPV6_RECVTCLASS:
            Flag = &File->RecvTclass6;
            break;
        case AO_OPTION_IPV6_RECVECN:
            Flag = &File->RecvEcn6;
            break;
        default:
            return STATUS_NOT_SUPPORTED;
    }
    if (Set)
        WriteBooleanRelease(Flag, (*Value != 0) != Invert);
    else
        *Value = ReadBooleanAcquire(Flag) != Invert;
    return STATUS_SUCCESS;
}

TDI_STATUS
SetAddressFileInfo(TDIObjectID *Id, PADDRESS_FILE File, PVOID Data, UINT Size)
{
    NTSTATUS Status;
    ULONG Value = 0;
    ULONG Option;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Id || !File || (!Data && Size))
        return STATUS_INVALID_PARAMETER;
    Option = Id->toi_id;
    if (Option == AO_OPTION_ADD_MCAST || Option == AO_OPTION_DEL_MCAST)
    {
        if (!Data)
            return STATUS_INVALID_PARAMETER;
        return ChangeGroup(File, Option == AO_OPTION_ADD_MCAST, Data, Size);
    }
    if (Option == AO_OPTION_TCP_START_LISTENER)
    {
        ULONG Reuse = 0;

        if (File->Protocol != IPPROTO_TCP)
            return TDI_INVALID_PARAMETER;
        if (Size != 0)
        {
            if (!Data || Size != sizeof(Reuse))
                return TDI_INVALID_PARAMETER;
            RtlCopyMemory(&Reuse, Data, sizeof(Reuse));
        }
        return TCPStartListenerAtBind(File, Reuse);
    }
    if (Option == AO_OPTION_IPOPTIONS)
    {
        if (!File->Raw || Size > sizeof(File->IpOptions) || (Size & 3))
            return STATUS_INVALID_PARAMETER;
        LockObject(File);
        RtlZeroMemory(File->IpOptions, sizeof(File->IpOptions));
        if (Size)
            RtlCopyMemory(File->IpOptions, Data, Size);
        File->IpOptionsSize = (UCHAR)Size;
        UnlockObject(File);
        return STATUS_SUCCESS;
    }
    if (Size != sizeof(Value) &&
        (Size != 1 || (Option != AO_OPTION_TTL && Option != AO_OPTION_MCASTTTL && Option != AO_OPTION_UDP_CONNRESET)))
        return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(&Value, Data, Size);
    LockObject(File);
    Status = AccessScalarLocked(File, Option, &Value, TRUE);
    UnlockObject(File);
    return Status;
}

TDI_STATUS
GetAddressFileInfo(TDIObjectID *Id, PADDRESS_FILE File, PVOID Buffer, PUINT Size)
{
    UCHAR Bytes[sizeof(File->IpOptions)];
    ULONG Value = 0;
    UINT Length;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Id || !File || !Size || (!Buffer && *Size))
        return STATUS_INVALID_PARAMETER;
    LockObject(File);
    if (Id->toi_id == AO_OPTION_IPOPTIONS && File->Raw)
    {
        Length = File->IpOptionsSize;
        ASSERT(Length <= sizeof(Bytes));
        ASSERT(!(Length & 3));
        RtlCopyMemory(Bytes, File->IpOptions, Length);
        UnlockObject(File);
        return InfoCopyOut((PCHAR)Bytes, Length, Buffer, Size);
    }
    Status = AccessScalarLocked(File, Id->toi_id, &Value, FALSE);
    UnlockObject(File);
    if (!NT_SUCCESS(Status))
        return Status;
    return InfoCopyOut((PCHAR)&Value, sizeof(Value), Buffer, Size);
}
