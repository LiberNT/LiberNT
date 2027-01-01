/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receiver and control data that a program passes with a datagram
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include <ws2ipdef.h>
#include "send.h"

#define AFD_NO_LEVEL (-1)

/* Another thread may change the address while it is read. Its type decides about its length, so the type is read once, and the length
   and the number of addresses that the program writes there never lead behind the copy */
NTSTATUS
AfdCaptureReceiver(PTRANSPORT_ADDRESS UserAddress, KPROCESSOR_MODE Mode, PTRANSPORT_ADDRESS *Address)
{
    const ULONG HeaderLength = FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address);
    NTSTATUS Status = STATUS_SUCCESS;
    TRANSPORT_ADDRESS Header;
    ULONG Length;

    *Address = NULL;
    if (!UserAddress)
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(UserAddress, HeaderLength, sizeof(UCHAR));
        RtlCopyMemory(&Header, UserAddress, HeaderLength);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    Length = TaLengthOfTransportAddressByType(Header.Address[0].AddressType);
    if (!Length)
        return STATUS_INVALID_PARAMETER;
    ASSERT(Length > HeaderLength);
    *Address = ExAllocatePoolWithTag(NonPagedPoolNx, Length, AFD_TAG_TRANSPORT_ADDRESS);
    if (!*Address)
        return STATUS_INSUFFICIENT_RESOURCES;
    Header.TAAddressCount = 1;
    Header.Address[0].AddressLength = (USHORT)min(Header.Address[0].AddressLength, Length - HeaderLength);
    RtlCopyMemory(*Address, &Header, HeaderLength);

    _SEH2_TRY
    {
        if (Mode != KernelMode)
            ProbeForRead(UserAddress, Length, sizeof(UCHAR));
        RtlCopyMemory((PUCHAR)*Address + HeaderLength, (PUCHAR)UserAddress + HeaderLength, Length - HeaderLength);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Address, AFD_TAG_TRANSPORT_ADDRESS);
        *Address = NULL;
    }
    return Status;
}

/* The level of the packet information that names the peer: IPv4 also for an IPv4 address in the form of IPv6 */
static LONG
AfdPacketInfoLevel(PTRANSPORT_ADDRESS Peer)
{
    static const USHORT Mapped[6] = { 0, 0, 0, 0, 0, 0xffff };
    PTDI_ADDRESS_IP6 Address = (PTDI_ADDRESS_IP6)Peer->Address[0].Address;

    if (Peer->Address[0].AddressType != TDI_ADDRESS_TYPE_IP6 || Peer->Address[0].AddressLength < TDI_ADDRESS_LENGTH_IP6)
        return IPPROTO_IP;
    return RtlEqualMemory(Address->sin6_addr, Mapped, sizeof(Mapped)) ? IPPROTO_IP : IPPROTO_IPV6;
}

/* One element of control data in the layout of the program */
typedef struct _AFD_CONTROL_ELEMENT
{
    LONG Level, Type;
    const UCHAR *Data;
    ULONG DataLength;
    ULONG Space;        /* With what follows it up to the next one */
} AFD_CONTROL_ELEMENT, *PAFD_CONTROL_ELEMENT;

static BOOLEAN
AfdReadControlElement(const UCHAR *Source, ULONG Length, BOOLEAN Is32Bit, PAFD_CONTROL_ELEMENT Element)
{
    ULONG HeaderLength, Alignment;
    TDI_CMSGHDR Header;
    ULONG Header32[3];
    SIZE_T Size;

    if (Is32Bit)
    {
        RtlCopyMemory(Header32, Source, sizeof(Header32));
        Size = Header32[0];
        Element->Level = (LONG)Header32[1];
        Element->Type = (LONG)Header32[2];
        HeaderLength = AFD_CMSG32_HEADER_LENGTH;
        Alignment = sizeof(ULONG);
    }
    else
    {
        RtlCopyMemory(&Header, Source, sizeof(Header));
        Size = Header.cmsg_len;
        Element->Level = Header.cmsg_level;
        Element->Type = Header.cmsg_type;
        HeaderLength = (ULONG)TDI_CMSG_LEN(0);
        Alignment = (ULONG)TDI_CMSGHDR_ALIGN(1);
    }
    if (Size < HeaderLength || Size > Length)
        return FALSE;
    Element->Data = Source + HeaderLength;
    Element->DataLength = (ULONG)Size - HeaderLength;
    Element->Space = (ULONG)ALIGN_UP_BY(Size, Alignment);
    return Element->Space <= Length;
}

/* Writes the elements in the layout of the transport, or only counts their bytes. The packet information of a connected socket is left out */
static NTSTATUS
AfdConvertControl(const UCHAR *Source, ULONG Length, BOOLEAN Is32Bit, LONG SkippedLevel, PUCHAR Target, PULONG Written)
{
    const ULONG HeaderLength = Is32Bit ? AFD_CMSG32_HEADER_LENGTH : (ULONG)TDI_CMSG_LEN(0);
    AFD_CONTROL_ELEMENT Element;
    ULONG Offset, Used = 0;

    for (Offset = 0; Length - Offset >= HeaderLength; Offset += Element.Space)
    {
        if (!AfdReadControlElement(Source + Offset, Length - Offset, Is32Bit, &Element))
            return STATUS_INVALID_PARAMETER;
        if (Element.Level == SkippedLevel && Element.Type == (SkippedLevel == IPPROTO_IP ? IP_PKTINFO : IPV6_PKTINFO))
            continue;
        if (Target)
        {
            RtlZeroMemory(Target + Used, TDI_CMSG_SPACE(Element.DataLength));
            TDI_INIT_CMSGHDR(Target + Used, Element.Level, Element.Type, Element.DataLength);
            RtlCopyMemory(TDI_CMSG_DATA(Target + Used), Element.Data, Element.DataLength);
        }
        Used += (ULONG)TDI_CMSG_SPACE(Element.DataLength);
    }
    if (Is32Bit && Offset != Length)
        return STATUS_INVALID_PARAMETER;
    *Written = Used;
    return STATUS_SUCCESS;
}

/* Data that is wrong in itself does not make the capture fail, but the send: its status is FormatStatus */
NTSTATUS
AfdCaptureSendControl(PIRP Irp, const AFD_SEND_PARAMETERS *Parameters, PTRANSPORT_ADDRESS Peer, PVOID *Control, PULONG ControlLength,
                      PNTSTATUS FormatStatus)
{
    const LONG SkippedLevel = Peer ? AfdPacketInfoLevel(Peer) : AFD_NO_LEVEL;
    const BOOLEAN Is32Bit = AfdIs32bitIoctl(Irp);
    const ULONG Length = (ULONG)Parameters->ControlLength;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Needed = 0;
    PUCHAR Captured;

    *Control = NULL;
    *ControlLength = 0;
    *FormatStatus = STATUS_SUCCESS;
    if (!Length)
        return STATUS_SUCCESS;
    if (Length > MAXLONG || (Is32Bit && Length < AFD_CMSG32_HEADER_LENGTH))
        return STATUS_INVALID_PARAMETER;
    if (!Parameters->Control)
        return STATUS_ACCESS_VIOLATION;
    Captured = ExAllocatePoolWithTag(NonPagedPoolNx, Length, AFD_TAG_DATA_BUFFER);
    if (!Captured)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        if (Irp->RequestorMode != KernelMode)
            ProbeForRead(Parameters->Control, Length, sizeof(UCHAR));
        RtlCopyMemory(Captured, Parameters->Control, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
        *FormatStatus = AfdConvertControl(Captured, Length, Is32Bit, SkippedLevel, NULL, &Needed);
    if (NT_SUCCESS(Status) && NT_SUCCESS(*FormatStatus) && Needed)
    {
        *Control = ExAllocatePoolWithTag(NonPagedPoolNx, Needed, AFD_TAG_DATA_BUFFER);
        if (*Control)
            NT_VERIFY(NT_SUCCESS(AfdConvertControl(Captured, Length, Is32Bit, SkippedLevel, *Control, ControlLength)));
        else
            Status = STATUS_INSUFFICIENT_RESOURCES;
        ASSERT(!*Control || *ControlLength == Needed);
    }
    ExFreePoolWithTag(Captured, AFD_TAG_DATA_BUFFER);
    return Status;
}
