/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests UDP send segmentation with UDP_SEND_MSG_SIZE
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "ws2_32.h"
#include <mswsock.h>

#ifndef UDP_SEND_MSG_SIZE
#define UDP_SEND_MSG_SIZE 2
#endif

typedef INT (WSAAPI *PWSASENDMSG)(SOCKET, LPWSAMSG, DWORD, LPDWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);

static CHAR Sent[65536];
static CHAR Received[65536];

static void
MapToIpv6(const struct sockaddr_in *Address, struct sockaddr_in6 *Mapped)
{
    ZeroMemory(Mapped, sizeof(*Mapped));
    Mapped->sin6_family = AF_INET6;
    Mapped->sin6_port = Address->sin_port;
    Mapped->sin6_addr.s6_addr[10] = 0xff;
    Mapped->sin6_addr.s6_addr[11] = 0xff;
    memcpy(&Mapped->sin6_addr.s6_addr[12], &Address->sin_addr, sizeof(Address->sin_addr));
}

static SOCKET
BindLoopback(struct sockaddr_in *Address)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    DWORD Size = 1024 * 1024;
    int Length = sizeof(*Address);

    if (Socket == INVALID_SOCKET)
        return Socket;
    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (const struct sockaddr *)Address, sizeof(*Address)) ||
        getsockname(Socket, (struct sockaddr *)Address, &Length) ||
        setsockopt(Socket, SOL_SOCKET, SO_RCVBUF, (const char *)&Size, sizeof(Size)))
    {
        closesocket(Socket);
        return INVALID_SOCKET;
    }
    return Socket;
}

static int
SendTo(SOCKET Sender, BOOL DualStack, const char *Data, int Length, const struct sockaddr_in *Address)
{
    struct sockaddr_in6 Mapped;

    if (!DualStack)
        return sendto(Sender, Data, Length, 0, (const struct sockaddr *)Address, sizeof(*Address));
    MapToIpv6(Address, &Mapped);
    return sendto(Sender, Data, Length, 0, (const struct sockaddr *)&Mapped, sizeof(Mapped));
}

/* Datagrams from one sender arrive in order, so the fence arrives after every segment */
static void
CheckSegments(SOCKET Receiver, SOCKET Sender, SOCKET Fence, const struct sockaddr_in *FenceAddress,
              BOOL DualStack, int Expected, const int *Lengths, PCSTR Tag)
{
    struct timeval Timeout = { 0, 500 * 1000 };
    fd_set ReadSet;
    u_long NonBlocking = 1;
    int Count = 0, Offset = 0, Result;
    CHAR Byte = 0;

    Result = SendTo(Sender, DualStack, &Byte, 1, FenceAddress);
    ok(Result == 1, "%s: fence send returned %d error %d\n", Tag, Result, WSAGetLastError());
    FD_ZERO(&ReadSet);
    FD_SET(Fence, &ReadSet);
    Result = select(0, &ReadSet, NULL, NULL, &Timeout);
    ok(Result == 1, "%s: fence did not arrive\n", Tag);
    if (Result == 1)
        recv(Fence, &Byte, 1, 0);

    ioctlsocket(Receiver, FIONBIO, &NonBlocking);
    for (;;)
    {
        Result = recv(Receiver, Received, sizeof(Received), 0);
        if (Result == SOCKET_ERROR)
        {
            ok(WSAGetLastError() == WSAEWOULDBLOCK, "%s: recv failed with %d\n", Tag, WSAGetLastError());
            break;
        }
        if (Count < Expected)
        {
            ok(Result == Lengths[Count], "%s: datagram %d is %d bytes, expected %d\n", Tag, Count, Result, Lengths[Count]);
            ok(Result == Lengths[Count] && !memcmp(Received, Sent + Offset, Result),
               "%s: datagram %d does not carry bytes %d to %d\n", Tag, Count, Offset, Offset + Lengths[Count]);
            Offset += Lengths[Count];
        }
        ++Count;
    }
    ok(Count == Expected, "%s: received %d datagrams, expected %d\n", Tag, Count, Expected);
}

static void
TestSendMessageSize(BOOL DualStack, BOOL SocketOption, DWORD SegmentSize, int Total, int Expected, const int *Lengths)
{
    struct sockaddr_in Address, FenceAddress;
    struct sockaddr_in6 Local, Mapped;
    CHAR Control[WSA_CMSG_SPACE(sizeof(DWORD))];
    CHAR Tag[64];
    SOCKET Receiver, Sender, Fence;
    PWSASENDMSG pWSASendMsg;
    WSACMSGHDR *Header;
    WSAMSG Message;
    WSABUF Buffer;
    DWORD Bytes = 0, Zero = 0;
    int Result, i;

    sprintf(Tag, "%s %s %lu/%d", DualStack ? "dual-stack" : "ipv4", SocketOption ? "setsockopt" : "cmsg", SegmentSize, Total);
    for (i = 0; i < Total; ++i)
        Sent[i] = (CHAR)(i * 7 + i / 1200 + 3);

    Receiver = BindLoopback(&Address);
    Fence = BindLoopback(&FenceAddress);
    Sender = socket(DualStack ? AF_INET6 : AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Receiver != INVALID_SOCKET && Fence != INVALID_SOCKET && Sender != INVALID_SOCKET,
       "%s: socket setup failed with %d\n", Tag, WSAGetLastError());
    if (Receiver == INVALID_SOCKET || Fence == INVALID_SOCKET || Sender == INVALID_SOCKET)
        goto Cleanup;

    if (DualStack)
    {
        Result = setsockopt(Sender, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&Zero, sizeof(Zero));
        ok(Result == 0, "%s: IPV6_V6ONLY=0 failed with %d\n", Tag, WSAGetLastError());
        ZeroMemory(&Local, sizeof(Local));
        Local.sin6_family = AF_INET6;
        Result = bind(Sender, (const struct sockaddr *)&Local, sizeof(Local));
        ok(Result == 0, "%s: sender bind failed with %d\n", Tag, WSAGetLastError());
    }

    if (SocketOption)
    {
        Result = setsockopt(Sender, IPPROTO_UDP, UDP_SEND_MSG_SIZE, (const char *)&SegmentSize, sizeof(SegmentSize));
        ok(Result == 0, "%s: UDP_SEND_MSG_SIZE failed with %d\n", Tag, WSAGetLastError());
        Result = SendTo(Sender, DualStack, Sent, Total, &Address);
        ok(Result == Total, "%s: sendto returned %d error %d\n", Tag, Result, WSAGetLastError());
        SegmentSize = 0;
        Result = setsockopt(Sender, IPPROTO_UDP, UDP_SEND_MSG_SIZE, (const char *)&SegmentSize, sizeof(SegmentSize));
        ok(Result == 0, "%s: UDP_SEND_MSG_SIZE reset failed with %d\n", Tag, WSAGetLastError());
    }
    else
    {
        pWSASendMsg = (PWSASENDMSG)GetProcAddress(GetModuleHandleW(L"ws2_32.dll"), "WSASendMsg");
        ok(pWSASendMsg != NULL, "%s: WSASendMsg is not exported\n", Tag);
        if (!pWSASendMsg)
            goto Cleanup;
        Buffer.buf = Sent;
        Buffer.len = Total;
        ZeroMemory(&Message, sizeof(Message));
        ZeroMemory(Control, sizeof(Control));
        if (DualStack)
        {
            MapToIpv6(&Address, &Mapped);
            Message.name = (LPSOCKADDR)&Mapped;
            Message.namelen = sizeof(Mapped);
        }
        else
        {
            Message.name = (LPSOCKADDR)&Address;
            Message.namelen = sizeof(Address);
        }
        Message.lpBuffers = &Buffer;
        Message.dwBufferCount = 1;
        Message.Control.buf = Control;
        Message.Control.len = sizeof(Control);
        Header = WSA_CMSG_FIRSTHDR(&Message);
        Header->cmsg_len = WSA_CMSG_LEN(sizeof(DWORD));
        Header->cmsg_level = IPPROTO_UDP;
        Header->cmsg_type = UDP_SEND_MSG_SIZE;
        *(DWORD *)WSA_CMSG_DATA(Header) = SegmentSize;
        Result = pWSASendMsg(Sender, &Message, 0, &Bytes, NULL, NULL);
        ok(Result == 0 && Bytes == (DWORD)Total, "%s: WSASendMsg returned %d error %d bytes %lu\n",
           Tag, Result, Result == SOCKET_ERROR ? WSAGetLastError() : 0, Bytes);
    }

    CheckSegments(Receiver, Sender, Fence, &FenceAddress, DualStack, Expected, Lengths, Tag);

Cleanup:
    if (Receiver != INVALID_SOCKET)
        closesocket(Receiver);
    if (Fence != INVALID_SOCKET)
        closesocket(Fence);
    if (Sender != INVALID_SOCKET)
        closesocket(Sender);
}

START_TEST(udp_send_msg_size)
{
    static const int Four[] = { 1200, 1200, 1200, 500 };
    static const int Three[] = { 1200, 1200, 600 };
    static const int Ten[] = { 1452, 1452, 1452, 1452, 1452, 1452, 1452, 1452, 1452, 1452 };
    static const int One[] = { 500 };
    static const int Whole[] = { 3000 };
    WSADATA WsaData;
    int DualStack;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
    {
        skip("WSAStartup failed\n");
        return;
    }

    for (DualStack = 0; DualStack < 2; ++DualStack)
    {
        TestSendMessageSize(DualStack, FALSE, 1200, 4100, 4, Four);
        TestSendMessageSize(DualStack, FALSE, 1452, 14520, 10, Ten);
        TestSendMessageSize(DualStack, FALSE, 1200, 500, 1, One);
        TestSendMessageSize(DualStack, FALSE, 0, 3000, 1, Whole);
        TestSendMessageSize(DualStack, TRUE, 1200, 3000, 3, Three);
    }

    WSACleanup();
}
