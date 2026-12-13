/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the limits on IPv4 fragments held for reassembly
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <apitest.h>
#include <ws2tcpip.h>

#define MAX_PACKET 65535
#define BIG_FRAGMENT 64000

typedef struct _FRAGMENT_SOCKETS
{
    SOCKET Receiver;
    SOCKET Sender;
    SOCKADDR_IN Address;
    USHORT Identification;
} FRAGMENT_SOCKETS;

static UCHAR Packet[MAX_PACKET];
static UCHAR Datagram[MAX_PACKET];

static
USHORT
IPv4Checksum(
    const UCHAR *Header,
    UINT Length)
{
    ULONG Sum = 0;
    UINT Index;

    for (Index = 0; Index < Length; Index += 2)
        Sum += ((ULONG)Header[Index] << 8) | Header[Index + 1];
    while (Sum >> 16)
        Sum = (Sum & 0xffff) + (Sum >> 16);
    return htons((USHORT)~Sum);
}

static
BOOL
SendFragment(
    FRAGMENT_SOCKETS *Sockets,
    USHORT Identification,
    UINT Offset,
    UINT Length,
    BOOL More)
{
    USHORT Value;
    INT Result;

    memset(Packet, 0, 20);
    Packet[0] = 0x45;
    Value = htons((USHORT)(20 + Length));
    memcpy(Packet + 2, &Value, sizeof(Value));
    Value = htons(Identification);
    memcpy(Packet + 4, &Value, sizeof(Value));
    Value = htons((USHORT)((More ? 0x2000 : 0) | (Offset / 8)));
    memcpy(Packet + 6, &Value, sizeof(Value));
    Packet[8] = 64;
    Packet[9] = IPPROTO_UDP;
    memcpy(Packet + 12, &Sockets->Address.sin_addr, sizeof(Sockets->Address.sin_addr));
    memcpy(Packet + 16, &Sockets->Address.sin_addr, sizeof(Sockets->Address.sin_addr));
    Value = IPv4Checksum(Packet, 20);
    memcpy(Packet + 10, &Value, sizeof(Value));
    memcpy(Packet + 20, Datagram + Offset, Length);

    Result = sendto(Sockets->Sender, (const CHAR *)Packet, 20 + Length, 0, (const SOCKADDR *)&Sockets->Address,
                    sizeof(Sockets->Address));
    ok(Result == (INT)(20 + Length), "sending a fragment of %u bytes at %u failed with %d\n", Length, Offset,
       WSAGetLastError());
    return Result == (INT)(20 + Length);
}

static
VOID
BuildDatagram(
    FRAGMENT_SOCKETS *Sockets,
    UINT Size,
    UCHAR Seed)
{
    USHORT Value;
    UINT Index;

    Value = htons(40000);
    memcpy(Datagram, &Value, sizeof(Value));
    memcpy(Datagram + 2, &Sockets->Address.sin_port, sizeof(Sockets->Address.sin_port));
    Value = htons((USHORT)Size);
    memcpy(Datagram + 4, &Value, sizeof(Value));
    Datagram[6] = Datagram[7] = 0;
    for (Index = 8; Index < Size; Index++)
        Datagram[Index] = (UCHAR)(Seed + Index);
}

static
BOOL
Delivered(
    FRAGMENT_SOCKETS *Sockets,
    UINT Size)
{
    static UCHAR Buffer[MAX_PACKET];
    fd_set ReadSet;
    struct timeval Timeout = { 1, 0 };
    INT Result;

    FD_ZERO(&ReadSet);
    FD_SET(Sockets->Receiver, &ReadSet);
    if (select(0, &ReadSet, NULL, NULL, &Timeout) != 1)
        return FALSE;
    Result = recv(Sockets->Receiver, (CHAR *)Buffer, sizeof(Buffer), 0);
    ok(Result == (INT)(Size - 8), "received %d bytes instead of %u\n", Result, Size - 8);
    if (Result == (INT)(Size - 8))
        ok(memcmp(Buffer, Datagram + 8, Size - 8) == 0, "the reassembled payload differs\n");
    return TRUE;
}

static
BOOL
SendSmallDatagram(
    FRAGMENT_SOCKETS *Sockets,
    UINT Fragments,
    BOOL Reverse)
{
    USHORT Identification = Sockets->Identification++;
    UINT Index, Fragment;

    BuildDatagram(Sockets, Fragments * 8, (UCHAR)Identification);
    for (Index = 0; Index < Fragments; Index++)
    {
        Fragment = Reverse ? Fragments - 1 - Index : Index;
        if (!SendFragment(Sockets, Identification, Fragment * 8, 8, Fragment + 1 < Fragments))
            return FALSE;
    }
    return Delivered(Sockets, Fragments * 8);
}

static
BOOL
OpenSockets(
    FRAGMENT_SOCKETS *Sockets)
{
    WSADATA WsaData;
    INT AddressLength = sizeof(Sockets->Address);
    BOOL IncludeHeader = TRUE;
    INT Result;

    Sockets->Receiver = Sockets->Sender = INVALID_SOCKET;
    Result = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok(Result == 0, "WSAStartup failed with %d\n", Result);
    if (Result != 0)
        return FALSE;

    Sockets->Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Sockets->Sender = socket(AF_INET, SOCK_RAW, IPPROTO_RAW);
    if (Sockets->Receiver == INVALID_SOCKET || Sockets->Sender == INVALID_SOCKET)
    {
        skip("Raw IPv4 sockets are unavailable, error %d\n", WSAGetLastError());
        return FALSE;
    }
    ZeroMemory(&Sockets->Address, sizeof(Sockets->Address));
    Sockets->Address.sin_family = AF_INET;
    Sockets->Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Result = bind(Sockets->Receiver, (SOCKADDR *)&Sockets->Address, sizeof(Sockets->Address));
    ok(Result == 0, "UDP bind failed with %d\n", WSAGetLastError());
    if (Result != 0)
        return FALSE;
    Result = getsockname(Sockets->Receiver, (SOCKADDR *)&Sockets->Address, &AddressLength);
    ok(Result == 0, "getsockname failed with %d\n", WSAGetLastError());
    if (Result != 0)
        return FALSE;
    Result = setsockopt(Sockets->Sender, IPPROTO_IP, IP_HDRINCL, (const CHAR *)&IncludeHeader, sizeof(IncludeHeader));
    ok(Result == 0, "IP_HDRINCL failed with %d\n", WSAGetLastError());
    if (Result != 0)
        return FALSE;
    Sockets->Identification = (USHORT)GetTickCount();
    return TRUE;
}

static
VOID
CloseSockets(
    FRAGMENT_SOCKETS *Sockets)
{
    if (Sockets->Sender != INVALID_SOCKET)
        closesocket(Sockets->Sender);
    if (Sockets->Receiver != INVALID_SOCKET)
        closesocket(Sockets->Receiver);
    WSACleanup();
}

START_TEST(fragment_order)
{
    FRAGMENT_SOCKETS Sockets;
    USHORT Identification;
    UINT Index;

    if (!OpenSockets(&Sockets))
    {
        CloseSockets(&Sockets);
        return;
    }

    ok(SendSmallDatagram(&Sockets, 200, FALSE), "200 fragments in order were not reassembled\n");
    ok(SendSmallDatagram(&Sockets, 33, TRUE), "32 fragments held out of order were not reassembled\n");
    ok(!SendSmallDatagram(&Sockets, 34, TRUE), "33 fragments held out of order were reassembled\n");

    Identification = Sockets.Identification++;
    BuildDatagram(&Sockets, 40 * 8, (UCHAR)Identification);
    for (Index = 0; Index < 5; Index++)
        SendFragment(&Sockets, Identification, Index * 8, 8, TRUE);
    for (Index = 40; Index-- > 8;)
        SendFragment(&Sockets, Identification, Index * 8, 8, Index + 1 < 40);
    for (Index = 5; Index < 8; Index++)
        SendFragment(&Sockets, Identification, Index * 8, 8, TRUE);
    ok(Delivered(&Sockets, 40 * 8), "fragments in order before a gap counted as held out of order\n");

    Identification = Sockets.Identification++;
    BuildDatagram(&Sockets, 34 * 8, (UCHAR)Identification);
    for (Index = 34; Index-- > 1;)
        SendFragment(&Sockets, Identification, Index * 8, 8, Index + 1 < 34);
    SendFragment(&Sockets, Identification, 0, 8, TRUE);
    ok(!Delivered(&Sockets, 34 * 8), "a datagram past the limit was reassembled\n");
    SendFragment(&Sockets, Identification, 8, 8, TRUE);
    ok(!Delivered(&Sockets, 34 * 8), "the fragments held before the limit was passed were kept\n");

    CloseSockets(&Sockets);
}

START_TEST(fragment_memory)
{
    MEMORYSTATUSEX Memory = { sizeof(Memory) };
    FRAGMENT_SOCKETS Sockets;
    ULONGLONG Fragments, Index;

    if (!OpenSockets(&Sockets))
    {
        CloseSockets(&Sockets);
        return;
    }
    ok(GlobalMemoryStatusEx(&Memory), "GlobalMemoryStatusEx failed with %lu\n", GetLastError());

    if (!SendSmallDatagram(&Sockets, 2, TRUE))
    {
        skip("fragments are still held from an earlier run\n");
        CloseSockets(&Sockets);
        return;
    }

    Fragments = Memory.ullTotalPhys / 64 / BIG_FRAGMENT + 1;
    BuildDatagram(&Sockets, BIG_FRAGMENT + 8, 0);
    for (Index = 0; Index < Fragments; Index++)
    {
        if (!SendFragment(&Sockets, Sockets.Identification++, 0, BIG_FRAGMENT, TRUE))
            break;
    }
    ok(!SendSmallDatagram(&Sockets, 2, TRUE),
       "a new datagram was reassembled while %I64u bytes of fragments were held\n", Fragments * BIG_FRAGMENT);

    CloseSockets(&Sockets);
}
