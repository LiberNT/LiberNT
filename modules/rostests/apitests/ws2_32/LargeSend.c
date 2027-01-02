/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests sends that are larger than the send buffer while the peer does not read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#define GUARD_TIME 5000

enum { SEND_BLOCKING, SEND_NONBLOCKING, SEND_OVERLAPPED, SEND_PARTS, SEND_KINDS };
enum { END_SHUTDOWN, END_CLOSE, END_KINDS };

static const char *const KindNames[] = { "blocking", "non-blocking", "overlapped", "parts" };
static const char *const EndNames[] = { "shutdown", "close" };
static const ULONG Lengths[] = { 1000000, 5000000, 5000001 };

static BOOL
CreatePair(SOCKET *Client, SOCKET *Server)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    SOCKET Listener;

    *Client = *Server = INVALID_SOCKET;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Listener == INVALID_SOCKET)
        return FALSE;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) &&
        !getsockname(Listener, (struct sockaddr *)&Address, &Length) &&
        !listen(Listener, 1))
    {
        *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (*Client != INVALID_SOCKET && !connect(*Client, (struct sockaddr *)&Address, sizeof(Address)))
            *Server = accept(Listener, NULL, NULL);
    }
    closesocket(Listener);
    if (*Server != INVALID_SOCKET)
        return TRUE;
    if (*Client != INVALID_SOCKET)
        closesocket(*Client);
    return FALSE;
}

static VOID
FillPattern(PUCHAR Data, ULONG Length, ULONG Seed)
{
    ULONG i;

    for (i = 0; i < Length; i++)
        Data[i] = (UCHAR)((i * 31 + (i >> 8) * 7 + (i >> 16) + Seed) & 0xff);
}

/* Reads LENGTH bytes and returns how many of them came as expected */
static ULONG
ReceivePattern(SOCKET Socket, const UCHAR *Expected, ULONG Length)
{
    static UCHAR Buffer[65536];
    ULONG Done = 0;
    int Count;

    while (Done < Length)
    {
        Count = recv(Socket, (char *)Buffer, min(sizeof(Buffer), Length - Done), 0);
        if (Count <= 0 || memcmp(Buffer, Expected + Done, Count))
            break;
        Done += Count;
    }
    return Done;
}

static BOOL
IsWritable(SOCKET Socket)
{
    struct timeval None = { 0, 0 };
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    return select(0, NULL, &Set, NULL, &None) == 1;
}

/* Returns the number of bytes that were accepted at once, or the error as a negative number */
static LONG
SendAtOnce(SOCKET Socket, PUCHAR Data, ULONG Length, ULONG Kind)
{
    DWORD Guard = GUARD_TIME, Sent = 0, Flags = 0;
    WSAOVERLAPPED Overlapped = { 0 };
    WSABUF Buffers[3];
    u_long Enable = 1;
    int Result;

    setsockopt(Socket, SOL_SOCKET, SO_SNDTIMEO, (char *)&Guard, sizeof(Guard));
    Buffers[0].buf = (char *)Data;
    Buffers[0].len = Length;
    switch (Kind)
    {
        case SEND_NONBLOCKING:
            ioctlsocket(Socket, FIONBIO, &Enable);
            /* fall through */
        case SEND_BLOCKING:
            Result = send(Socket, (char *)Data, Length, 0);
            return Result == SOCKET_ERROR ? -(LONG)WSAGetLastError() : Result;

        case SEND_PARTS:
            Buffers[0].len = 3;
            Buffers[1].buf = (char *)Data + 3;
            Buffers[1].len = 0;
            Buffers[2].buf = (char *)Data + 3;
            Buffers[2].len = Length - 3;
            Result = WSASend(Socket, Buffers, 3, &Sent, 0, NULL, NULL);
            return Result == SOCKET_ERROR ? -(LONG)WSAGetLastError() : (LONG)Sent;

        default:
            Overlapped.hEvent = WSACreateEvent();
            Result = WSASend(Socket, Buffers, 1, NULL, 0, &Overlapped, NULL);
            if (Result == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING)
            {
                /* Windows may complete it a moment later, which needs no reader either */
                if (WSAWaitForMultipleEvents(1, &Overlapped.hEvent, TRUE, GUARD_TIME, FALSE) != WSA_WAIT_EVENT_0)
                {
                    CancelIo((HANDLE)Socket);
                    WSAGetOverlappedResult(Socket, &Overlapped, &Sent, TRUE, &Flags);
                    WSACloseEvent(Overlapped.hEvent);
                    return -WSA_IO_PENDING;
                }
                Result = 0;
            }
            if (!Result && !WSAGetOverlappedResult(Socket, &Overlapped, &Sent, FALSE, &Flags))
                Result = SOCKET_ERROR;
            WSACloseEvent(Overlapped.hEvent);
            return Result == SOCKET_ERROR ? -(LONG)WSAGetLastError() : (LONG)Sent;
    }
}

static VOID
TestAccepted(PUCHAR Data, ULONG Length, ULONG Kind, ULONG End)
{
    SOCKET Client, Server;
    ULONG Received;
    char Extra;
    LONG Sent;
    int Result;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    Sent = SendAtOnce(Client, Data, Length, Kind);
    ok(Sent == (LONG)Length, "%s %lu %s: sent %ld\n", KindNames[Kind], Length, EndNames[End], Sent);
    if (Sent == (LONG)Length)
    {
        if (End == END_SHUTDOWN)
        {
            Result = shutdown(Client, SD_SEND);
            ok(Result == 0, "%s %lu: shutdown error %d\n", KindNames[Kind], Length, WSAGetLastError());
        }
        else
        {
            Result = closesocket(Client);
            ok(Result == 0, "%s %lu: closesocket error %d\n", KindNames[Kind], Length, WSAGetLastError());
            Client = INVALID_SOCKET;
        }

        Received = ReceivePattern(Server, Data, Length);
        ok(Received == Length, "%s %lu %s: received %lu\n", KindNames[Kind], Length, EndNames[End], Received);
        Result = recv(Server, &Extra, 1, 0);
        ok(Result == 0, "%s %lu %s: end %d error %d\n", KindNames[Kind], Length, EndNames[End], Result, WSAGetLastError());
    }

    if (Client != INVALID_SOCKET)
        closesocket(Client);
    closesocket(Server);
}

/* What follows a large send stays behind it, and the socket takes more once the peer has read */
static VOID
TestOrder(PUCHAR Data, ULONG Length)
{
    WSAOVERLAPPED Overlapped = { 0 };
    SOCKET Client, Server;
    DWORD Sent, Flags = 0;
    ULONG Received, Small = 100, Total, Accepted;
    UCHAR Last[100];
    WSABUF Buffer;
    LONG Count;
    BOOL Success;
    int Result;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    for (Accepted = 0; Accepted < 8; Accepted++)
    {
        Count = SendAtOnce(Client, Data, Length, SEND_NONBLOCKING);
        if (Count != (LONG)Length)
            break;
    }
    ok(Accepted != 0 && Accepted < 8, "accepted %lu\n", Accepted);
    ok(Count == -WSAEWOULDBLOCK, "last send %ld\n", Count);
    ok(!IsWritable(Client), "writable\n");
    if (Count != -WSAEWOULDBLOCK)
        goto Cleanup;

    FillPattern(Last, sizeof(Last), 77);
    Buffer.buf = (char *)Last;
    Buffer.len = Small;
    Overlapped.hEvent = WSACreateEvent();
    Result = WSASend(Client, &Buffer, 1, NULL, 0, &Overlapped, NULL);
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING, "small send %d error %d\n", Result, WSAGetLastError());

    for (Total = 0; Total < Accepted; Total++)
    {
        Received = ReceivePattern(Server, Data, Length);
        ok(Received == Length, "send %lu: received %lu\n", Total, Received);
    }
    Received = ReceivePattern(Server, Last, Small);
    ok(Received == Small, "small send: received %lu\n", Received);
    Success = WSAGetOverlappedResult(Client, &Overlapped, &Sent, TRUE, &Flags);
    ok(Success && Sent == Small, "small send: result %d sent %lu error %d\n", Success, Sent, WSAGetLastError());
    WSACloseEvent(Overlapped.hEvent);

    Count = SendAtOnce(Client, Data, Length, SEND_NONBLOCKING);
    ok(Count == (LONG)Length, "send after reading: %ld\n", Count);
    if (Count == (LONG)Length)
    {
        Received = ReceivePattern(Server, Data, Length);
        ok(Received == Length, "send after reading: received %lu\n", Received);
    }

Cleanup:
    closesocket(Client);
    closesocket(Server);
}

/* The peer goes away without reading */
static VOID
TestReset(PUCHAR Data, ULONG Length)
{
    SOCKET Client, Server;
    LONG Sent;
    char Byte;
    int Result;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    Sent = SendAtOnce(Client, Data, Length, SEND_BLOCKING);
    ok(Sent == (LONG)Length, "sent %ld\n", Sent);
    Result = recv(Server, &Byte, 1, 0);
    ok(Result == 1, "recv %d error %d\n", Result, WSAGetLastError());
    closesocket(Server);
    Result = recv(Client, &Byte, 1, 0);
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET, "recv %d error %d\n", Result, WSAGetLastError());
    Result = send(Client, &Byte, 1, 0);
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET, "send %d error %d\n", Result, WSAGetLastError());
    closesocket(Client);
}

/* Without a send buffer the request waits for the peer */
static VOID
TestUnbuffered(PUCHAR Data, ULONG Length)
{
    WSAOVERLAPPED Overlapped = { 0 };
    SOCKET Client, Server;
    DWORD Sent = 0, Flags = 0;
    int Size = 0, Result;
    ULONG Received;
    WSABUF Buffer;
    BOOL Success;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    Result = setsockopt(Client, SOL_SOCKET, SO_SNDBUF, (char *)&Size, sizeof(Size));
    ok(Result == 0, "setsockopt error %d\n", WSAGetLastError());
    Buffer.buf = (char *)Data;
    Buffer.len = Length;
    Overlapped.hEvent = WSACreateEvent();
    Result = WSASend(Client, &Buffer, 1, NULL, 0, &Overlapped, NULL);
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING, "send %d error %d\n", Result, WSAGetLastError());
    Received = ReceivePattern(Server, Data, Length);
    ok(Received == Length, "received %lu\n", Received);
    Success = WSAGetOverlappedResult(Client, &Overlapped, &Sent, TRUE, &Flags);
    ok(Success && Sent == Length, "result %d sent %lu error %d\n", Success, Sent, WSAGetLastError());
    WSACloseEvent(Overlapped.hEvent);
    closesocket(Client);
    closesocket(Server);
}

static VOID
TestBadBuffer(PUCHAR Data, ULONG Length)
{
    SOCKET Client, Server;
    WSABUF Buffers[2];
    DWORD Sent = 0;
    PVOID Bad;
    char Byte;
    int Result;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    Bad = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    Buffers[0].buf = (char *)Data;
    Buffers[0].len = Length;
    Buffers[1].buf = Bad;
    Buffers[1].len = 0x10000;
    Result = WSASend(Client, Buffers, 2, &Sent, 0, NULL, NULL);
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAEFAULT, "send %d error %d\n", Result, WSAGetLastError());
    Result = send(Client, "x", 1, 0);
    ok(Result == 1, "send %d error %d\n", Result, WSAGetLastError());
    Result = recv(Server, &Byte, 1, 0);
    ok(Result == 1 && Byte == 'x', "recv %d error %d byte %x\n", Result, WSAGetLastError(), Byte);
    VirtualFree(Bad, 0, MEM_RELEASE);
    closesocket(Client);
    closesocket(Server);
}

START_TEST(LargeSend)
{
    ULONG Length, Kind, End, i;
    WSADATA WsaData;
    PUCHAR Data;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
    {
        skip("No Winsock\n");
        return;
    }

    Length = Lengths[RTL_NUMBER_OF(Lengths) - 1];
    Data = HeapAlloc(GetProcessHeap(), 0, Length);
    if (Data)
    {
        FillPattern(Data, Length, 5);
        for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
        {
            for (Kind = 0; Kind < SEND_KINDS; Kind++)
            {
                for (End = 0; End < END_KINDS; End++)
                    TestAccepted(Data, Lengths[i], Kind, End);
            }
            TestOrder(Data, Lengths[i]);
            TestReset(Data, Lengths[i]);
            TestUnbuffered(Data, Lengths[i]);
            TestBadBuffer(Data, Lengths[i]);
        }
        HeapFree(GetProcessHeap(), 0, Data);
    }
    WSACleanup();
}
