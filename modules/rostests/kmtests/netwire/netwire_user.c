/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Wire-level network injection/capture tests, user-mode part
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <kmt_test.h>
#include <winsock2.h>
#include <iphlpapi.h>

#include "netwire.h"

#define NW_ETHERTYPE_IPV4 0x0800
#define NW_ETHERTYPE_ARP  0x0806
#define NW_IPPROTO_ICMP   1
#define NW_IPPROTO_TCP    6

#define TCP_FLAG_FIN 0x01
#define TCP_FLAG_SYN 0x02
#define TCP_FLAG_RST 0x04
#define TCP_FLAG_PSH 0x08
#define TCP_FLAG_ACK 0x10

#define PAWS_PEER_ISN 0x40001000UL
#define PAWS_PEER_PORT 49321
#define PAWS_TS_BASE 100000UL

static const UCHAR TestPeerMac[6] =
{
    NETWIRE_PEER_MAC_0, NETWIRE_PEER_MAC_1, NETWIRE_PEER_MAC_2,
    NETWIRE_PEER_MAC_3, NETWIRE_PEER_MAC_4, NETWIRE_PEER_MAC_5
};

typedef struct _TEST_ADAPTER
{
    ULONG IfIndex;
    ULONG IpAddress; /* host byte order */
    ULONG Mask;      /* host byte order */
    UCHAR MacAddress[6];
    ULONG WireAdapterIndex;
} TEST_ADAPTER, *PTEST_ADAPTER;

typedef struct _TCP_SEGMENT_INFO
{
    ULONG SourceIp;
    ULONG DestinationIp;
    USHORT SourcePort;
    USHORT DestinationPort;
    ULONG Sequence;
    ULONG Ack;
    UCHAR Flags;
    ULONG PayloadLength;
    BOOL HasTimestamp;
    ULONG TsVal;
    ULONG TsEcho;
} TCP_SEGMENT_INFO, *PTCP_SEGMENT_INFO;

static
VOID
NwStore16(
    _Out_writes_bytes_(2) UCHAR *Address,
    _In_ USHORT Value)
{
    Address[0] = (UCHAR)(Value >> 8);
    Address[1] = (UCHAR)Value;
}

static
VOID
NwStore32(
    _Out_writes_bytes_(4) UCHAR *Address,
    _In_ ULONG Value)
{
    Address[0] = (UCHAR)(Value >> 24);
    Address[1] = (UCHAR)(Value >> 16);
    Address[2] = (UCHAR)(Value >> 8);
    Address[3] = (UCHAR)Value;
}

static
USHORT
NwLoad16(
    _In_reads_bytes_(2) const UCHAR *Address)
{
    return (USHORT)(((USHORT)Address[0] << 8) | Address[1]);
}

static
ULONG
NwLoad32(
    _In_reads_bytes_(4) const UCHAR *Address)
{
    return ((ULONG)Address[0] << 24) |
           ((ULONG)Address[1] << 16) |
           ((ULONG)Address[2] << 8) |
           Address[3];
}

static
ULONG
NwChecksumAdd(
    _In_ ULONG Sum,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    while (Length >= 2)
    {
        Sum += ((ULONG)Data[0] << 8) | Data[1];
        Data += 2;
        Length -= 2;
    }
    if (Length != 0)
    {
        Sum += (ULONG)Data[0] << 8;
    }
    return Sum;
}

static
USHORT
NwChecksumFinish(
    _In_ ULONG Sum)
{
    while ((Sum >> 16) != 0)
    {
        Sum = (Sum & 0xffff) + (Sum >> 16);
    }
    return (USHORT)~Sum;
}

static
ULONG
NwPadFrameLength(
    _In_ ULONG Length)
{
    return Length < 60 ? 60 : Length;
}

static
ULONG
BuildArpRequestFrame(
    _Out_writes_bytes_(NETWIRE_MAX_FRAME_LENGTH) UCHAR *Frame,
    _In_ const UCHAR GuestMac[6],
    _In_ const UCHAR PeerMac[6],
    _In_ ULONG GuestIp,
    _In_ ULONG PeerIp)
{
    ULONG Length = 14 + 28;

    ZeroMemory(Frame, NETWIRE_MAX_FRAME_LENGTH);
    CopyMemory(Frame, GuestMac, 6);
    CopyMemory(Frame + 6, PeerMac, 6);
    NwStore16(Frame + 12, NW_ETHERTYPE_ARP);

    NwStore16(Frame + 14, 1);
    NwStore16(Frame + 16, NW_ETHERTYPE_IPV4);
    Frame[18] = 6;
    Frame[19] = 4;
    NwStore16(Frame + 20, 1);
    CopyMemory(Frame + 22, PeerMac, 6);
    NwStore32(Frame + 28, PeerIp);
    ZeroMemory(Frame + 32, 6);
    NwStore32(Frame + 38, GuestIp);

    return NwPadFrameLength(Length);
}

static
ULONG
BuildIcmpEchoFrame(
    _Out_writes_bytes_(NETWIRE_MAX_FRAME_LENGTH) UCHAR *Frame,
    _In_ const UCHAR GuestMac[6],
    _In_ const UCHAR PeerMac[6],
    _In_ ULONG GuestIp,
    _In_ ULONG PeerIp,
    _In_ USHORT Identifier,
    _In_ USHORT Sequence,
    _In_ BOOL ValidChecksum)
{
    static const UCHAR Payload[16] = { 'N', 'e', 't', 'w', 'i', 'r', 'e', 'I',
                                       'c', 'm', 'p', '0', '0', '0', '0', '0' };
    ULONG IcmpLength = 8 + sizeof(Payload);
    ULONG IpLength = 20 + IcmpLength;
    ULONG Length = 14 + IpLength;
    ULONG Sum;
    USHORT Checksum;

    ZeroMemory(Frame, NETWIRE_MAX_FRAME_LENGTH);
    CopyMemory(Frame, GuestMac, 6);
    CopyMemory(Frame + 6, PeerMac, 6);
    NwStore16(Frame + 12, NW_ETHERTYPE_IPV4);

    Frame[14] = 0x45;
    Frame[15] = 0;
    NwStore16(Frame + 16, (USHORT)IpLength);
    NwStore16(Frame + 18, 0x2000 + Sequence);
    NwStore16(Frame + 20, 0);
    Frame[22] = 64;
    Frame[23] = NW_IPPROTO_ICMP;
    NwStore32(Frame + 26, PeerIp);
    NwStore32(Frame + 30, GuestIp);
    Sum = NwChecksumAdd(0, Frame + 14, 20);
    NwStore16(Frame + 24, NwChecksumFinish(Sum));

    Frame[34] = 8;
    Frame[35] = 0;
    NwStore16(Frame + 36, 0);
    NwStore16(Frame + 38, Identifier);
    NwStore16(Frame + 40, Sequence);
    CopyMemory(Frame + 42, Payload, sizeof(Payload));
    Sum = NwChecksumAdd(0, Frame + 34, IcmpLength);
    Checksum = NwChecksumFinish(Sum);
    if (!ValidChecksum)
    {
        Checksum ^= 0x0001;
    }
    NwStore16(Frame + 36, Checksum);

    return NwPadFrameLength(Length);
}

static
ULONG
BuildTcpFrame(
    _Out_writes_bytes_(NETWIRE_MAX_FRAME_LENGTH) UCHAR *Frame,
    _In_ const UCHAR GuestMac[6],
    _In_ const UCHAR PeerMac[6],
    _In_ ULONG GuestIp,
    _In_ ULONG PeerIp,
    _In_ USHORT LocalPort,
    _In_ USHORT PeerPort,
    _In_ ULONG Sequence,
    _In_ ULONG Ack,
    _In_ UCHAR Flags,
    _In_ ULONG TsVal,
    _In_ ULONG TsEcho,
    _In_reads_bytes_opt_(PayloadLength) const UCHAR *Payload,
    _In_ ULONG PayloadLength)
{
    ULONG TcpHeaderLength = 20 + 12;
    ULONG TcpLength = TcpHeaderLength + PayloadLength;
    ULONG IpLength = 20 + TcpLength;
    ULONG Length = 14 + IpLength;
    UCHAR PseudoHeader[12];
    ULONG Sum;
    PUCHAR Tcp;

    if (Length > NETWIRE_MAX_FRAME_LENGTH)
    {
        return 0;
    }

    ZeroMemory(Frame, NETWIRE_MAX_FRAME_LENGTH);
    CopyMemory(Frame, GuestMac, 6);
    CopyMemory(Frame + 6, PeerMac, 6);
    NwStore16(Frame + 12, NW_ETHERTYPE_IPV4);

    Frame[14] = 0x45;
    Frame[15] = 0;
    NwStore16(Frame + 16, (USHORT)IpLength);
    NwStore16(Frame + 18, (USHORT)(0x6000 | (Sequence & 0xfff)));
    NwStore16(Frame + 20, 0);
    Frame[22] = 64;
    Frame[23] = NW_IPPROTO_TCP;
    NwStore32(Frame + 26, PeerIp);
    NwStore32(Frame + 30, GuestIp);
    Sum = NwChecksumAdd(0, Frame + 14, 20);
    NwStore16(Frame + 24, NwChecksumFinish(Sum));

    Tcp = Frame + 34;
    NwStore16(Tcp, PeerPort);
    NwStore16(Tcp + 2, LocalPort);
    NwStore32(Tcp + 4, Sequence);
    NwStore32(Tcp + 8, Ack);
    Tcp[12] = (UCHAR)((TcpHeaderLength / 4) << 4);
    Tcp[13] = Flags;
    NwStore16(Tcp + 14, 32000);
    NwStore16(Tcp + 16, 0);
    NwStore16(Tcp + 18, 0);

    Tcp[20] = 1; /* NOP */
    Tcp[21] = 1; /* NOP */
    Tcp[22] = 8; /* timestamps */
    Tcp[23] = 10;
    NwStore32(Tcp + 24, TsVal);
    NwStore32(Tcp + 28, TsEcho);

    if (PayloadLength != 0)
    {
        CopyMemory(Tcp + TcpHeaderLength, Payload, PayloadLength);
    }

    NwStore32(PseudoHeader, PeerIp);
    NwStore32(PseudoHeader + 4, GuestIp);
    PseudoHeader[8] = 0;
    PseudoHeader[9] = NW_IPPROTO_TCP;
    NwStore16(PseudoHeader + 10, (USHORT)TcpLength);
    Sum = NwChecksumAdd(0, PseudoHeader, sizeof(PseudoHeader));
    Sum = NwChecksumAdd(Sum, Tcp, TcpLength);
    NwStore16(Tcp + 16, NwChecksumFinish(Sum));

    return NwPadFrameLength(Length);
}

static
BOOL
FindIPv4Adapter(
    _Out_ PTEST_ADAPTER Adapter)
{
    IP_ADAPTER_INFO *Info = NULL;
    IP_ADAPTER_INFO *Current;
    ULONG Size = 0;
    ULONG Error;
    BOOL Found = FALSE;

    ZeroMemory(Adapter, sizeof(*Adapter));
    Error = GetAdaptersInfo(NULL, &Size);
    if ((Error != ERROR_BUFFER_OVERFLOW && Error != ERROR_SUCCESS) || Size == 0)
    {
        Size = 16 * 1024;
    }

    Info = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (Info == NULL)
    {
        return FALSE;
    }

    Error = GetAdaptersInfo(Info, &Size);
    if (Error != ERROR_SUCCESS)
    {
        trace("GetAdaptersInfo failed: %lu\n", Error);
        goto Exit;
    }

    for (Current = Info; Current != NULL; Current = Current->Next)
    {
        ULONG Address;
        ULONG Mask;

        if (Current->Type != MIB_IF_TYPE_ETHERNET || Current->AddressLength != 6)
        {
            continue;
        }

        Address = ntohl(inet_addr(Current->IpAddressList.IpAddress.String));
        Mask = ntohl(inet_addr(Current->IpAddressList.IpMask.String));
        if (Address == 0 || (Address & 0xff000000) == 0x7f000000 ||
            (Address & 0xffff0000) == 0xa9fe0000)
        {
            continue;
        }
        if (Mask == 0)
        {
            Mask = 0xffffff00;
        }

        Adapter->IfIndex = Current->Index;
        Adapter->IpAddress = Address;
        Adapter->Mask = Mask;
        CopyMemory(Adapter->MacAddress, Current->Address, 6);
        Found = TRUE;
        break;
    }

Exit:
    HeapFree(GetProcessHeap(), 0, Info);
    if (Found)
    {
        trace("using IPv4 adapter index %lu, address %lu.%lu.%lu.%lu/%08lx, MAC %02x:%02x:%02x:%02x:%02x:%02x\n",
              Adapter->IfIndex,
              (Adapter->IpAddress >> 24) & 0xff,
              (Adapter->IpAddress >> 16) & 0xff,
              (Adapter->IpAddress >> 8) & 0xff,
              Adapter->IpAddress & 0xff,
              Adapter->Mask,
              Adapter->MacAddress[0], Adapter->MacAddress[1], Adapter->MacAddress[2],
              Adapter->MacAddress[3], Adapter->MacAddress[4], Adapter->MacAddress[5]);
    }
    return Found;
}

static
BOOL
WaitForIPv4Adapter(
    _Out_ PTEST_ADAPTER Adapter,
    _In_ ULONG TimeoutMilliseconds)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        if (FindIPv4Adapter(Adapter))
        {
            return TRUE;
        }
        if (GetTickCount() - Start >= TimeoutMilliseconds)
        {
            return FALSE;
        }
        Sleep(500);
    }
}

static
ULONG
ChoosePeerAddress(
    _In_ ULONG GuestIp,
    _In_ ULONG Mask)
{
    ULONG Network = GuestIp & Mask;
    ULONG Broadcast = Network | ~Mask;
    ULONG Candidate;

    Candidate = GuestIp + 1;
    if ((Candidate & Mask) != Network || Candidate == Broadcast)
    {
        Candidate = GuestIp - 1;
    }

    if ((Candidate & Mask) != Network ||
        Candidate == Network ||
        Candidate == Broadcast ||
        Candidate == GuestIp)
    {
        return 0;
    }
    return Candidate;
}

static
DWORD
SendDriverBuffer(
    _In_ DWORD ControlCode,
    _Inout_opt_ PVOID Buffer,
    _In_ DWORD InputLength,
    _In_ DWORD OutputLength,
    _Out_opt_ PDWORD BytesReturned)
{
    DWORD OutLength = OutputLength;
    DWORD Error;

    Error = KmtSendBufferToDriver(ControlCode, Buffer, InputLength, &OutLength);
    if (BytesReturned != NULL)
    {
        *BytesReturned = Error == ERROR_SUCCESS ? OutLength : 0;
    }
    return Error;
}

static
BOOL
LoadAndSelectNetwire(
    _Inout_ PTEST_ADAPTER Adapter)
{
    NETWIRE_ADAPTER_QUERY Query;
    DWORD BytesReturned;
    DWORD Error;
    ULONG i;
    BOOL Found = FALSE;

    Error = KmtLoadAndOpenDriver(L"Netwire", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        return FALSE;
    }

    ZeroMemory(&Query, sizeof(Query));
    Error = SendDriverBuffer(IOCTL_NETWIRE_QUERY_ADAPTERS,
                             &Query,
                             0,
                             sizeof(Query),
                             &BytesReturned);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        return FALSE;
    }
    ok_eq_long(Query.RegistrationStatus, 0L);
    ok(Query.Count != 0, "netwire filter did not attach to any adapter\n");

    for (i = 0; i < Query.Count; i++)
    {
        trace("netwire adapter %lu: ifindex %lu, running %lu, MAC %02x:%02x:%02x:%02x:%02x:%02x\n",
              Query.Adapters[i].AdapterIndex,
              Query.Adapters[i].IfIndex,
              Query.Adapters[i].Running,
              Query.Adapters[i].MacAddress[0], Query.Adapters[i].MacAddress[1],
              Query.Adapters[i].MacAddress[2], Query.Adapters[i].MacAddress[3],
              Query.Adapters[i].MacAddress[4], Query.Adapters[i].MacAddress[5]);
        if (!memcmp(Query.Adapters[i].MacAddress, Adapter->MacAddress, 6) ||
            Query.Adapters[i].IfIndex == Adapter->IfIndex)
        {
            Adapter->WireAdapterIndex = Query.Adapters[i].AdapterIndex;
            Found = TRUE;
            ok(Query.Adapters[i].Running != 0, "matching netwire adapter is not running\n");
            break;
        }
    }

    ok(Found, "netwire did not attach to the selected IPv4 adapter\n");
    return Found;
}

static
VOID
UnloadNetwire(VOID)
{
    KmtCloseDriver();
    KmtUnloadDriverKeepService();
}

static
DWORD
ClearWireEvents(
    _In_ ULONG AdapterIndex)
{
    NETWIRE_CLEAR_EVENTS Clear;
    DWORD BytesReturned;

    Clear.AdapterIndex = AdapterIndex;
    return SendDriverBuffer(IOCTL_NETWIRE_CLEAR_EVENTS,
                            &Clear,
                            sizeof(Clear),
                            0,
                            &BytesReturned);
}

static
DWORD
InjectWireFrame(
    _In_ ULONG AdapterIndex,
    _In_reads_bytes_(FrameLength) const UCHAR *Frame,
    _In_ ULONG FrameLength)
{
    NETWIRE_INJECT_FRAME Inject;
    DWORD BytesReturned;

    if (FrameLength > NETWIRE_MAX_FRAME_LENGTH)
    {
        return ERROR_INVALID_PARAMETER;
    }

    ZeroMemory(&Inject, sizeof(Inject));
    Inject.AdapterIndex = AdapterIndex;
    Inject.FrameLength = FrameLength;
    CopyMemory(Inject.Frame, Frame, FrameLength);
    return SendDriverBuffer(IOCTL_NETWIRE_INJECT_FRAME,
                            &Inject,
                            (DWORD)FIELD_OFFSET(NETWIRE_INJECT_FRAME, Frame) + FrameLength,
                            0,
                            &BytesReturned);
}

static
DWORD
ReadWireEvents(
    _In_ ULONG AdapterIndex,
    _In_ ULONGLONG LastSequence,
    _Out_ PNETWIRE_EVENT_QUERY Query)
{
    DWORD BytesReturned;

    ZeroMemory(Query, sizeof(*Query));
    Query->AdapterIndex = AdapterIndex;
    Query->MaxEvents = NETWIRE_MAX_QUERY_EVENTS;
    Query->LastSequence = LastSequence;
    return SendDriverBuffer(IOCTL_NETWIRE_READ_EVENTS,
                            Query,
                            FIELD_OFFSET(NETWIRE_EVENT_QUERY, EventsReturned),
                            sizeof(*Query),
                            &BytesReturned);
}

static
BOOL
ParseTcpEvent(
    _In_ const NETWIRE_EVENT *Event,
    _Out_ PTCP_SEGMENT_INFO Segment)
{
    const UCHAR *Data = Event->Data;
    ULONG Captured = Event->CapturedLength;
    ULONG IpHeaderLength;
    ULONG IpTotalLength;
    ULONG TcpOffset;
    ULONG TcpHeaderLength;
    ULONG PayloadLength;
    ULONG OptionIndex;
    ULONG OptionEnd;

    ZeroMemory(Segment, sizeof(*Segment));
    if (Captured < 14 + 20 + 20 || NwLoad16(Data + 12) != NW_ETHERTYPE_IPV4)
    {
        return FALSE;
    }
    if ((Data[14] & 0xf0) != 0x40)
    {
        return FALSE;
    }
    IpHeaderLength = (Data[14] & 0x0f) * 4;
    if (IpHeaderLength < 20 || Captured < 14 + IpHeaderLength + 20)
    {
        return FALSE;
    }
    IpTotalLength = NwLoad16(Data + 16);
    if (IpTotalLength < IpHeaderLength + 20 ||
        Event->FrameLength < 14 + IpTotalLength ||
        Data[23] != NW_IPPROTO_TCP)
    {
        return FALSE;
    }

    TcpOffset = 14 + IpHeaderLength;
    TcpHeaderLength = (Data[TcpOffset + 12] >> 4) * 4;
    if (TcpHeaderLength < 20 || IpTotalLength < IpHeaderLength + TcpHeaderLength ||
        Captured < TcpOffset + TcpHeaderLength)
    {
        return FALSE;
    }
    PayloadLength = IpTotalLength - IpHeaderLength - TcpHeaderLength;

    Segment->SourceIp = NwLoad32(Data + 26);
    Segment->DestinationIp = NwLoad32(Data + 30);
    Segment->SourcePort = NwLoad16(Data + TcpOffset);
    Segment->DestinationPort = NwLoad16(Data + TcpOffset + 2);
    Segment->Sequence = NwLoad32(Data + TcpOffset + 4);
    Segment->Ack = NwLoad32(Data + TcpOffset + 8);
    Segment->Flags = Data[TcpOffset + 13];
    Segment->PayloadLength = PayloadLength;

    OptionIndex = TcpOffset + 20;
    OptionEnd = TcpOffset + TcpHeaderLength;
    while (OptionIndex < OptionEnd)
    {
        UCHAR Kind = Data[OptionIndex];
        UCHAR OptionLength;

        if (Kind == 0)
        {
            break;
        }
        if (Kind == 1)
        {
            OptionIndex++;
            continue;
        }
        if (OptionIndex + 1 >= OptionEnd)
        {
            break;
        }
        OptionLength = Data[OptionIndex + 1];
        if (OptionLength < 2 || OptionIndex + OptionLength > OptionEnd)
        {
            break;
        }
        if (Kind == 8 && OptionLength == 10)
        {
            Segment->HasTimestamp = TRUE;
            Segment->TsVal = NwLoad32(Data + OptionIndex + 2);
            Segment->TsEcho = NwLoad32(Data + OptionIndex + 6);
        }
        OptionIndex += OptionLength;
    }

    return TRUE;
}

static
BOOL
TcpEventMatches(
    _In_ const NETWIRE_EVENT *Event,
    _In_ const TEST_ADAPTER *Adapter,
    _In_ ULONG PeerIp,
    _In_ USHORT LocalPort,
    _In_ USHORT PeerPort,
    _In_ UCHAR RequiredFlags,
    _In_ UCHAR ForbiddenFlags,
    _Out_opt_ PTCP_SEGMENT_INFO Segment)
{
    TCP_SEGMENT_INFO Parsed;

    if (Event->AdapterIndex != Adapter->WireAdapterIndex ||
        Event->Direction != NETWIRE_DIRECTION_TX ||
        !ParseTcpEvent(Event, &Parsed))
    {
        return FALSE;
    }
    if (memcmp(Event->Data, TestPeerMac, 6) != 0 ||
        memcmp(Event->Data + 6, Adapter->MacAddress, 6) != 0 ||
        Parsed.SourceIp != Adapter->IpAddress ||
        Parsed.DestinationIp != PeerIp ||
        Parsed.SourcePort != LocalPort ||
        Parsed.DestinationPort != PeerPort ||
        (Parsed.Flags & RequiredFlags) != RequiredFlags ||
        (Parsed.Flags & ForbiddenFlags) != 0)
    {
        return FALSE;
    }

    if (Segment != NULL)
    {
        *Segment = Parsed;
    }
    return TRUE;
}

static
BOOL
WaitForTcpSegment(
    _In_ const TEST_ADAPTER *Adapter,
    _In_ ULONG PeerIp,
    _In_ USHORT LocalPort,
    _In_ USHORT PeerPort,
    _In_ UCHAR RequiredFlags,
    _In_ UCHAR ForbiddenFlags,
    _Inout_ ULONGLONG *LastSequence,
    _In_ ULONG TimeoutMilliseconds,
    _Out_opt_ PTCP_SEGMENT_INFO Segment)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        NETWIRE_EVENT_QUERY Query;
        DWORD Error;
        ULONG i;

        Error = ReadWireEvents(Adapter->WireAdapterIndex, *LastSequence, &Query);
        if (Error != ERROR_SUCCESS)
        {
            trace("ReadWireEvents failed: %lu\n", Error);
            return FALSE;
        }

        for (i = 0; i < Query.EventsReturned; i++)
        {
            NETWIRE_EVENT *Event = &Query.Events[i];

            if (Event->Sequence > *LastSequence)
            {
                *LastSequence = Event->Sequence;
            }
            if (TcpEventMatches(Event,
                                Adapter,
                                PeerIp,
                                LocalPort,
                                PeerPort,
                                RequiredFlags,
                                ForbiddenFlags,
                                Segment))
            {
                return TRUE;
            }
        }

        if (GetTickCount() - Start >= TimeoutMilliseconds)
        {
            return FALSE;
        }
        Sleep(20);
    }
}

static
BOOL
ArpReplyMatches(
    _In_ const NETWIRE_EVENT *Event,
    _In_ const TEST_ADAPTER *Adapter,
    _In_ ULONG PeerIp)
{
    const UCHAR *Data = Event->Data;

    if (Event->AdapterIndex != Adapter->WireAdapterIndex ||
        Event->Direction != NETWIRE_DIRECTION_TX ||
        Event->CapturedLength < 42 ||
        memcmp(Data, TestPeerMac, 6) != 0 ||
        memcmp(Data + 6, Adapter->MacAddress, 6) != 0 ||
        NwLoad16(Data + 12) != NW_ETHERTYPE_ARP ||
        NwLoad16(Data + 20) != 2)
    {
        return FALSE;
    }

    return memcmp(Data + 22, Adapter->MacAddress, 6) == 0 &&
           NwLoad32(Data + 28) == Adapter->IpAddress &&
           memcmp(Data + 32, TestPeerMac, 6) == 0 &&
           NwLoad32(Data + 38) == PeerIp;
}

static
BOOL
WaitForArpReply(
    _In_ const TEST_ADAPTER *Adapter,
    _In_ ULONG PeerIp,
    _Inout_ ULONGLONG *LastSequence,
    _In_ ULONG TimeoutMilliseconds)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        NETWIRE_EVENT_QUERY Query;
        DWORD Error;
        ULONG i;

        Error = ReadWireEvents(Adapter->WireAdapterIndex, *LastSequence, &Query);
        if (Error != ERROR_SUCCESS)
        {
            trace("ReadWireEvents failed: %lu\n", Error);
            return FALSE;
        }

        for (i = 0; i < Query.EventsReturned; i++)
        {
            if (Query.Events[i].Sequence > *LastSequence)
            {
                *LastSequence = Query.Events[i].Sequence;
            }
            if (ArpReplyMatches(&Query.Events[i], Adapter, PeerIp))
            {
                return TRUE;
            }
        }

        if (GetTickCount() - Start >= TimeoutMilliseconds)
        {
            return FALSE;
        }
        Sleep(20);
    }
}

static
BOOL
IcmpReplyMatches(
    _In_ const NETWIRE_EVENT *Event,
    _In_ const TEST_ADAPTER *Adapter,
    _In_ ULONG PeerIp,
    _In_ USHORT Identifier,
    _In_ USHORT Sequence)
{
    const UCHAR *Data = Event->Data;
    ULONG IpHeaderLength;
    ULONG IcmpOffset;

    if (Event->AdapterIndex != Adapter->WireAdapterIndex ||
        Event->Direction != NETWIRE_DIRECTION_TX ||
        Event->CapturedLength < 42 ||
        memcmp(Data, TestPeerMac, 6) != 0 ||
        memcmp(Data + 6, Adapter->MacAddress, 6) != 0 ||
        NwLoad16(Data + 12) != NW_ETHERTYPE_IPV4 ||
        (Data[14] & 0xf0) != 0x40 ||
        Data[23] != NW_IPPROTO_ICMP)
    {
        return FALSE;
    }

    IpHeaderLength = (Data[14] & 0x0f) * 4;
    if (IpHeaderLength < 20 || Event->CapturedLength < 14 + IpHeaderLength + 8)
    {
        return FALSE;
    }
    IcmpOffset = 14 + IpHeaderLength;

    return NwLoad32(Data + 26) == Adapter->IpAddress &&
           NwLoad32(Data + 30) == PeerIp &&
           Data[IcmpOffset] == 0 &&
           Data[IcmpOffset + 1] == 0 &&
           NwLoad16(Data + IcmpOffset + 4) == Identifier &&
           NwLoad16(Data + IcmpOffset + 6) == Sequence;
}

static
BOOL
WaitForIcmpReply(
    _In_ const TEST_ADAPTER *Adapter,
    _In_ ULONG PeerIp,
    _In_ USHORT Identifier,
    _In_ USHORT Sequence,
    _Inout_ ULONGLONG *LastSequence,
    _In_ ULONG TimeoutMilliseconds)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        NETWIRE_EVENT_QUERY Query;
        DWORD Error;
        ULONG i;

        Error = ReadWireEvents(Adapter->WireAdapterIndex, *LastSequence, &Query);
        if (Error != ERROR_SUCCESS)
        {
            trace("ReadWireEvents failed: %lu\n", Error);
            return FALSE;
        }

        for (i = 0; i < Query.EventsReturned; i++)
        {
            if (Query.Events[i].Sequence > *LastSequence)
            {
                *LastSequence = Query.Events[i].Sequence;
            }
            if (IcmpReplyMatches(&Query.Events[i], Adapter, PeerIp, Identifier, Sequence))
            {
                return TRUE;
            }
        }

        if (GetTickCount() - Start >= TimeoutMilliseconds)
        {
            return FALSE;
        }
        Sleep(20);
    }
}

static
VOID
TraceRecentWireEvents(
    _In_ const TEST_ADAPTER *Adapter)
{
    NETWIRE_EVENT_QUERY Query;
    DWORD Error;
    ULONG i;

    Error = ReadWireEvents(Adapter->WireAdapterIndex, 0, &Query);
    if (Error != ERROR_SUCCESS)
    {
        trace("wire-event diagnostic read failed: %lu\n", Error);
        return;
    }

    trace("recent wire events: %lu returned, dropped %lu, more %lu\n",
          Query.EventsReturned, Query.Dropped, Query.More);
    for (i = 0; i < Query.EventsReturned; i++)
    {
        const NETWIRE_EVENT *Event = &Query.Events[i];
        ULONG EtherType = Event->CapturedLength >= 14 ? NwLoad16(Event->Data + 12) : 0;
        TCP_SEGMENT_INFO Segment;

        trace("  event %llu dir %lu frame %lu captured %lu ethertype %04lx\n",
              Event->Sequence,
              Event->Direction,
              Event->FrameLength,
              Event->CapturedLength,
              EtherType);
        if (EtherType == NW_ETHERTYPE_IPV4 && ParseTcpEvent(Event, &Segment))
        {
            trace("    tcp %lu.%lu.%lu.%lu:%u -> %lu.%lu.%lu.%lu:%u "
                  "seq %08lx ack %08lx flags %02x len %lu ts %lu/%lu\n",
                  (Segment.SourceIp >> 24) & 0xff,
                  (Segment.SourceIp >> 16) & 0xff,
                  (Segment.SourceIp >> 8) & 0xff,
                  Segment.SourceIp & 0xff,
                  Segment.SourcePort,
                  (Segment.DestinationIp >> 24) & 0xff,
                  (Segment.DestinationIp >> 16) & 0xff,
                  (Segment.DestinationIp >> 8) & 0xff,
                  Segment.DestinationIp & 0xff,
                  Segment.DestinationPort,
                  Segment.Sequence,
                  Segment.Ack,
                  Segment.Flags,
                  Segment.PayloadLength,
                  Segment.HasTimestamp ? Segment.TsVal : 0,
                  Segment.HasTimestamp ? Segment.TsEcho : 0);
        }
    }
}

static
BOOL
SocketReadable(
    _In_ SOCKET Socket,
    _In_ LONG Milliseconds)
{
    struct timeval Timeout;
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    Timeout.tv_sec = Milliseconds / 1000;
    Timeout.tv_usec = (Milliseconds % 1000) * 1000;
    return select(0, &Set, NULL, NULL, &Timeout) == 1;
}

static
INT
ReceiveExact(
    _In_ SOCKET Socket,
    _Out_writes_bytes_(Length) UCHAR *Buffer,
    _In_ INT Length,
    _In_ ULONG TimeoutMilliseconds)
{
    DWORD Start = GetTickCount();
    INT Total = 0;

    while (Total < Length && GetTickCount() - Start < TimeoutMilliseconds)
    {
        ULONG Remaining = TimeoutMilliseconds - (GetTickCount() - Start);
        INT Received;

        if (!SocketReadable(Socket, (LONG)Remaining))
        {
            break;
        }
        Received = recv(Socket, (char *)Buffer + Total, Length - Total, 0);
        if (Received <= 0)
        {
            break;
        }
        Total += Received;
    }
    return Total;
}

static
SOCKET
AcceptTcpClient(
    _In_ SOCKET Listener,
    _In_ ULONG TimeoutMilliseconds,
    _Out_ INT *LastError)
{
    DWORD Start = GetTickCount();
    u_long Nonblocking = 1;
    u_long Blocking = 0;
    SOCKET Accepted;

    *LastError = 0;
    if (ioctlsocket(Listener, FIONBIO, &Nonblocking) != 0)
    {
        *LastError = WSAGetLastError();
        return INVALID_SOCKET;
    }

    for (;;)
    {
        Accepted = accept(Listener, NULL, NULL);
        if (Accepted != INVALID_SOCKET)
        {
            break;
        }
        *LastError = WSAGetLastError();
        if (*LastError != WSAEWOULDBLOCK ||
            GetTickCount() - Start >= TimeoutMilliseconds)
        {
            return INVALID_SOCKET;
        }
        Sleep(20);
    }

    if (ioctlsocket(Accepted, FIONBIO, &Blocking) != 0)
    {
        *LastError = WSAGetLastError();
        closesocket(Accepted);
        return INVALID_SOCKET;
    }
    *LastError = 0;
    return Accepted;
}

static
SOCKET
OpenTcpListener(
    _In_ const TEST_ADAPTER *Adapter,
    _Out_ USHORT *Port)
{
    SOCKET Listener;
    struct sockaddr_in Address;
    INT AddressLength = sizeof(Address);

    *Port = 0;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Listener == INVALID_SOCKET)
    {
        return INVALID_SOCKET;
    }

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(Adapter->IpAddress);
    Address.sin_port = 0;
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) != 0 ||
        listen(Listener, 1) != 0 ||
        getsockname(Listener, (struct sockaddr *)&Address, &AddressLength) != 0)
    {
        closesocket(Listener);
        return INVALID_SOCKET;
    }

    *Port = ntohs(Address.sin_port);
    return Listener;
}

static
VOID
PrepareArpNeighbor(
    _In_ const TEST_ADAPTER *Adapter,
    _In_ ULONG PeerIp,
    _Inout_ ULONGLONG *LastSequence,
    _Out_ PBOOL Success)
{
    UCHAR Frame[NETWIRE_MAX_FRAME_LENGTH];
    ULONG FrameLength;
    DWORD Error;

    *Success = FALSE;
    FrameLength = BuildArpRequestFrame(Frame,
                                       Adapter->MacAddress,
                                       TestPeerMac,
                                       Adapter->IpAddress,
                                       PeerIp);
    Error = InjectWireFrame(Adapter->WireAdapterIndex, Frame, FrameLength);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        return;
    }

    if (!WaitForArpReply(Adapter, PeerIp, LastSequence, 2000))
    {
        ok(FALSE, "no ARP reply observed for injected wire request\n");
        TraceRecentWireEvents(Adapter);
        return;
    }
    *Success = TRUE;
}

START_TEST(Netwire)
{
    TEST_ADAPTER Adapter;
    WSADATA WsaData;
    ULONGLONG LastSequence = 0;
    ULONG PeerIp;
    DWORD Error;
    BOOL DriverLoaded = FALSE;
    BOOL HaveAdapter;
    BOOL ArpReady = FALSE;
    UCHAR Frame[NETWIRE_MAX_FRAME_LENGTH];
    ULONG FrameLength;

    Error = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok_eq_int(Error, 0);
    if (Error != 0)
    {
        return;
    }

    HaveAdapter = WaitForIPv4Adapter(&Adapter, 15000);
    if (skip(HaveAdapter, "No suitable non-loopback IPv4 adapter\n"))
    {
        goto Cleanup;
    }

    PeerIp = ChoosePeerAddress(Adapter.IpAddress, Adapter.Mask);
    ok(PeerIp != 0, "could not choose a peer address in the local subnet\n");
    if (PeerIp == 0)
    {
        goto Cleanup;
    }
    trace("using synthetic peer %lu.%lu.%lu.%lu\n",
          (PeerIp >> 24) & 0xff, (PeerIp >> 16) & 0xff,
          (PeerIp >> 8) & 0xff, PeerIp & 0xff);

    DriverLoaded = LoadAndSelectNetwire(&Adapter);
    if (!DriverLoaded)
    {
        goto Cleanup;
    }

    Error = ClearWireEvents(Adapter.WireAdapterIndex);
    ok_eq_int(Error, ERROR_SUCCESS);

    PrepareArpNeighbor(&Adapter, PeerIp, &LastSequence, &ArpReady);
    if (!ArpReady)
    {
        goto Cleanup;
    }

    FrameLength = BuildIcmpEchoFrame(Frame,
                                     Adapter.MacAddress,
                                     TestPeerMac,
                                     Adapter.IpAddress,
                                     PeerIp,
                                     0x4e57,
                                     1,
                                     FALSE);
    Error = InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);
    ok_eq_int(Error, ERROR_SUCCESS);
    ok(!WaitForIcmpReply(&Adapter, PeerIp, 0x4e57, 1, &LastSequence, 350),
       "ICMP echo request with a bad checksum was answered\n");

    FrameLength = BuildIcmpEchoFrame(Frame,
                                     Adapter.MacAddress,
                                     TestPeerMac,
                                     Adapter.IpAddress,
                                     PeerIp,
                                     0x4e57,
                                     2,
                                     TRUE);
    Error = InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);
    ok_eq_int(Error, ERROR_SUCCESS);
    ok(WaitForIcmpReply(&Adapter, PeerIp, 0x4e57, 2, &LastSequence, 2000),
       "valid ICMP echo request was not answered\n");

Cleanup:
    if (DriverLoaded)
    {
        UnloadNetwire();
    }
    WSACleanup();
}

START_TEST(TcpPaws)
{
    TEST_ADAPTER Adapter;
    WSADATA WsaData;
    ULONGLONG LastSequence = 0;
    ULONG PeerIp;
    ULONG Error;
    BOOL DriverLoaded = FALSE;
    BOOL HaveAdapter;
    BOOL ArpReady = FALSE;
    SOCKET Listener = INVALID_SOCKET;
    SOCKET Accepted = INVALID_SOCKET;
    USHORT LocalPort = 0;
    UCHAR Frame[NETWIRE_MAX_FRAME_LENGTH];
    ULONG FrameLength;
    ULONG PeerNext;
    ULONG ServerNext;
    ULONG ServerTsEcho;
    TCP_SEGMENT_INFO Segment;
    BOOL Found;
    UCHAR Payload;
    INT Received;
    INT AcceptError = 0;

    Error = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok_eq_int(Error, 0);
    if (Error != 0)
    {
        return;
    }

    HaveAdapter = WaitForIPv4Adapter(&Adapter, 15000);
    if (skip(HaveAdapter, "No suitable non-loopback IPv4 adapter\n"))
    {
        goto Cleanup;
    }

    PeerIp = ChoosePeerAddress(Adapter.IpAddress, Adapter.Mask);
    ok(PeerIp != 0, "could not choose a peer address in the local subnet\n");
    if (PeerIp == 0)
    {
        goto Cleanup;
    }

    DriverLoaded = LoadAndSelectNetwire(&Adapter);
    if (!DriverLoaded)
    {
        goto Cleanup;
    }

    Error = ClearWireEvents(Adapter.WireAdapterIndex);
    ok_eq_int((INT)Error, ERROR_SUCCESS);
    PrepareArpNeighbor(&Adapter, PeerIp, &LastSequence, &ArpReady);
    if (!ArpReady)
    {
        goto Cleanup;
    }

    Error = ClearWireEvents(Adapter.WireAdapterIndex);
    ok_eq_int((INT)Error, ERROR_SUCCESS);
    LastSequence = 0;

    Listener = OpenTcpListener(&Adapter, &LocalPort);
    ok(Listener != INVALID_SOCKET, "TCP listener setup failed: %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
    {
        goto Cleanup;
    }
    trace("TCP listener on port %u\n", LocalPort);

    FrameLength = BuildTcpFrame(Frame,
                                Adapter.MacAddress,
                                TestPeerMac,
                                Adapter.IpAddress,
                                PeerIp,
                                LocalPort,
                                PAWS_PEER_PORT,
                                PAWS_PEER_ISN,
                                0,
                                TCP_FLAG_SYN,
                                PAWS_TS_BASE,
                                0,
                                NULL,
                                0);
    Error = InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);
    ok_eq_int((INT)Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        goto Cleanup;
    }

    ZeroMemory(&Segment, sizeof(Segment));
    Found = WaitForTcpSegment(&Adapter,
                              PeerIp,
                              LocalPort,
                              PAWS_PEER_PORT,
                              TCP_FLAG_SYN | TCP_FLAG_ACK,
                              0,
                              &LastSequence,
                              2000,
                              &Segment);
    ok(Found, "no SYN-ACK observed for injected TCP SYN\n");
    if (!Found)
    {
        TraceRecentWireEvents(&Adapter);
        goto Cleanup;
    }
    ok_eq_ulong(Segment.Ack, PAWS_PEER_ISN + 1);
    ok(Segment.HasTimestamp, "SYN-ACK does not negotiate TCP timestamps\n");
    if (!Segment.HasTimestamp)
    {
        goto Cleanup;
    }
    trace("SYN-ACK seq %08lx ack %08lx ts %lu\n",
          Segment.Sequence, Segment.Ack, Segment.TsVal);

    PeerNext = PAWS_PEER_ISN + 1;
    ServerNext = Segment.Sequence + 1;
    ServerTsEcho = Segment.TsVal;

    FrameLength = BuildTcpFrame(Frame,
                                Adapter.MacAddress,
                                TestPeerMac,
                                Adapter.IpAddress,
                                PeerIp,
                                LocalPort,
                                PAWS_PEER_PORT,
                                PeerNext,
                                ServerNext,
                                TCP_FLAG_ACK,
                                PAWS_TS_BASE + 1,
                                ServerTsEcho,
                                NULL,
                                0);
    Error = InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);
    ok_eq_int((INT)Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        goto Cleanup;
    }

    Accepted = AcceptTcpClient(Listener, 1500, &AcceptError);
    ok(Accepted != INVALID_SOCKET, "accept failed after injected handshake: %d\n", AcceptError);
    if (Accepted == INVALID_SOCKET)
    {
        TraceRecentWireEvents(&Adapter);
        goto Cleanup;
    }

    Payload = 'A';
    FrameLength = BuildTcpFrame(Frame,
                                Adapter.MacAddress,
                                TestPeerMac,
                                Adapter.IpAddress,
                                PeerIp,
                                LocalPort,
                                PAWS_PEER_PORT,
                                PeerNext,
                                ServerNext,
                                TCP_FLAG_ACK | TCP_FLAG_PSH,
                                PAWS_TS_BASE + 2,
                                ServerTsEcho,
                                &Payload,
                                1);
    Error = InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);
    ok_eq_int((INT)Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        goto Cleanup;
    }

    ZeroMemory(&Segment, sizeof(Segment));
    Found = WaitForTcpSegment(&Adapter,
                              PeerIp,
                              LocalPort,
                              PAWS_PEER_PORT,
                              TCP_FLAG_ACK,
                              TCP_FLAG_SYN | TCP_FLAG_RST | TCP_FLAG_FIN,
                              &LastSequence,
                              2000,
                              &Segment);
    ok(Found, "no ACK observed for valid timestamped data\n");
    if (!Found)
    {
        TraceRecentWireEvents(&Adapter);
    }
    if (Found)
    {
        ok_eq_ulong(Segment.Ack, PeerNext + 1);
        ok(Segment.HasTimestamp, "data ACK does not carry timestamps\n");
        if (Segment.HasTimestamp)
        {
            ServerTsEcho = Segment.TsVal;
        }
    }
    Received = ReceiveExact(Accepted, &Payload, 1, 1500);
    ok_eq_int(Received, 1);
    if (Received == 1)
    {
        ok_eq_int(Payload, 'A');
    }
    PeerNext++;

    /* A stale timestamp at the next sequence is the negative control. */
    Payload = 'B';
    FrameLength = BuildTcpFrame(Frame,
                                Adapter.MacAddress,
                                TestPeerMac,
                                Adapter.IpAddress,
                                PeerIp,
                                LocalPort,
                                PAWS_PEER_PORT,
                                PeerNext,
                                ServerNext,
                                TCP_FLAG_ACK | TCP_FLAG_PSH,
                                PAWS_TS_BASE + 1,
                                ServerTsEcho,
                                &Payload,
                                1);
    Error = InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);
    ok_eq_int((INT)Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        goto Cleanup;
    }

    ZeroMemory(&Segment, sizeof(Segment));
    Found = WaitForTcpSegment(&Adapter,
                              PeerIp,
                              LocalPort,
                              PAWS_PEER_PORT,
                              TCP_FLAG_ACK,
                              TCP_FLAG_SYN | TCP_FLAG_RST | TCP_FLAG_FIN,
                              &LastSequence,
                              2000,
                              &Segment);
    ok(Found, "PAWS discard did not produce the RFC 7323 acknowledgment\n");
    if (!Found)
    {
        TraceRecentWireEvents(&Adapter);
    }
    if (Found)
    {
        ok_eq_ulong(Segment.Ack, PeerNext);
        if (Segment.HasTimestamp)
        {
            ServerTsEcho = Segment.TsVal;
        }
    }
    Payload = 'C';
    FrameLength = BuildTcpFrame(Frame,
                                Adapter.MacAddress,
                                TestPeerMac,
                                Adapter.IpAddress,
                                PeerIp,
                                LocalPort,
                                PAWS_PEER_PORT,
                                PeerNext,
                                ServerNext,
                                TCP_FLAG_ACK | TCP_FLAG_PSH,
                                PAWS_TS_BASE + 3,
                                ServerTsEcho,
                                &Payload,
                                1);
    Error = InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);
    ok_eq_int((INT)Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        goto Cleanup;
    }

    ZeroMemory(&Segment, sizeof(Segment));
    Found = WaitForTcpSegment(&Adapter,
                              PeerIp,
                              LocalPort,
                              PAWS_PEER_PORT,
                              TCP_FLAG_ACK,
                              TCP_FLAG_SYN | TCP_FLAG_RST | TCP_FLAG_FIN,
                              &LastSequence,
                              2000,
                              &Segment);
    ok(Found, "no ACK observed for valid post-PAWS data\n");
    if (!Found)
    {
        TraceRecentWireEvents(&Adapter);
    }
    if (Found)
    {
        ok_eq_ulong(Segment.Ack, PeerNext + 1);
        if (Segment.HasTimestamp)
        {
            ServerTsEcho = Segment.TsVal;
        }
    }
    Received = ReceiveExact(Accepted, &Payload, 1, 1500);
    ok_eq_int(Received, 1);
    if (Received == 1)
    {
        ok_eq_int(Payload, 'C');
    }
    PeerNext++;

    FrameLength = BuildTcpFrame(Frame,
                                Adapter.MacAddress,
                                TestPeerMac,
                                Adapter.IpAddress,
                                PeerIp,
                                LocalPort,
                                PAWS_PEER_PORT,
                                PeerNext,
                                ServerNext,
                                TCP_FLAG_RST | TCP_FLAG_ACK,
                                PAWS_TS_BASE + 4,
                                ServerTsEcho,
                                NULL,
                                0);
    (VOID)InjectWireFrame(Adapter.WireAdapterIndex, Frame, FrameLength);

Cleanup:
    if (Accepted != INVALID_SOCKET)
    {
        closesocket(Accepted);
    }
    if (Listener != INVALID_SOCKET)
    {
        closesocket(Listener);
    }
    if (DriverLoaded)
    {
        UnloadNetwire();
    }
    WSACleanup();
}
