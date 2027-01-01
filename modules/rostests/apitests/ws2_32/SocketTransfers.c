/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rules of sending and receiving: flags, addresses, results without a pointer, completions, disconnect calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

#define BAD ((PVOID)(ULONG_PTR)0x10)
#define ERROR_OF(Call) ((Call) ? WSAGetLastError() : NO_ERROR)
#define CHECK(Expected, Call) \
    do \
    { \
        int Seen = ERROR_OF(Call); \
        ok(Seen == (Expected), "%s: error %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)

static SOCKET Client, Server;

static BOOL
Connected(
    _In_ DWORD Flags)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name);

    Client = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, Flags);
    ok(!connect(Client, (struct sockaddr *)&Name, sizeof(Name)), "connect failed %d\n", WSAGetLastError());
    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    closesocket(Listener);
    return Server != INVALID_SOCKET;
}

static VOID
Disconnected(VOID)
{
    closesocket(Client);
    closesocket(Server);
}

/* Data that is there within a second */
static int
Arrived(
    _In_ SOCKET Socket)
{
    struct timeval Second = { 1, 0 };
    CHAR Data[16];
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    return select(0, &Set, NULL, NULL, &Second) == 1 ? recv(Socket, Data, sizeof(Data), 0) : -2;
}

/* Data on the way makes a receive pend */
static BOOL
IsReadable(
    _In_ SOCKET Socket)
{
    struct timeval Second = { 1, 0 };
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    return select(0, &Set, NULL, NULL, &Second) == 1;
}

static VOID
StreamFlags(VOID)
{
    CHAR Byte = 'x';
    WSABUF Buffer = { 1, &Byte };
    DWORD Bytes = 0, Flags, On = 1;

    if (!Connected(WSA_FLAG_OVERLAPPED))
        return;
    CHECK(WSAEOPNOTSUPP, WSASend(Client, &Buffer, 1, &Bytes, MSG_PEEK, NULL, NULL));
    CHECK(WSAEOPNOTSUPP, WSASend(Client, &Buffer, 1, &Bytes, MSG_WAITALL, NULL, NULL));
    CHECK(WSAENOTSOCK, WSASend(INVALID_SOCKET - 4, &Buffer, 1, &Bytes, MSG_WAITALL, NULL, NULL));
    CHECK(NO_ERROR, WSASend(Client, &Buffer, 1, &Bytes, MSG_DONTROUTE, NULL, NULL));
    ok(Arrived(Server) == 1, "nothing arrived\n");

    Flags = 0x100;
    CHECK(WSAEOPNOTSUPP, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, NULL, NULL));
    ok(Flags == 0x100, "flags %#lx\n", Flags);
    Flags = MSG_WAITALL | MSG_PEEK;
    CHECK(WSAEOPNOTSUPP, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, NULL, NULL));
    ok(Flags == (MSG_WAITALL | MSG_PEEK), "flags %#lx\n", Flags);
    ok(!setsockopt(Client, SOL_SOCKET, SO_OOBINLINE, (PCHAR)&On, sizeof(On)), "no inline data: %d\n", WSAGetLastError());
    Flags = MSG_OOB;
    CHECK(WSAEINVAL, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, NULL, NULL));
    ok(Flags == 0, "flags %#lx\n", Flags);

    ok(send(Server, "abc", 3, 0) == 3, "send failed %d\n", WSAGetLastError());
    Flags = MSG_PEEK;
    CHECK(NO_ERROR, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, NULL, NULL));
    ok(Bytes == 1 && Flags == 0 && Byte == 'a', "%lu bytes, flags %#lx, %c\n", Bytes, Flags, Byte);
    Flags = MSG_PARTIAL;
    CHECK(NO_ERROR, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, NULL, NULL));
    ok(Bytes == 1 && Flags == 0 && Byte == 'a', "%lu bytes, flags %#lx, %c\n", Bytes, Flags, Byte);
    Flags = MSG_PUSH_IMMEDIATE;
    CHECK(NO_ERROR, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, NULL, NULL));
    ok(Bytes == 1 && Flags == 0 && Byte == 'b', "%lu bytes, flags %#lx, %c\n", Bytes, Flags, Byte);
    Disconnected();
}

/* The transfer has happened by the time the result cannot be stored */
static VOID
WithoutResult(VOID)
{
    CHAR Byte = 'x';
    WSABUF Buffer = { 1, &Byte };
    DWORD Bytes = 7, Flags = 0;
    OVERLAPPED Overlapped = { 0 };

    if (!Connected(WSA_FLAG_OVERLAPPED))
        return;
    CHECK(WSAEFAULT, WSASend(Client, &Buffer, 1, NULL, 0, NULL, NULL));
    ok(Arrived(Server) == 1, "nothing arrived\n");
    CHECK(WSAEFAULT, WSASend(Client, &Buffer, 1, BAD, 0, NULL, NULL));
    ok(Arrived(Server) == 1, "nothing arrived\n");

    ok(send(Server, "abcd", 4, 0) == 4, "send failed %d\n", WSAGetLastError());
    CHECK(WSAEFAULT, WSARecv(Client, &Buffer, 1, &Bytes, NULL, NULL, NULL));
    CHECK(WSAEFAULT, WSARecv(Client, &Buffer, 1, &Bytes, BAD, NULL, NULL));
    CHECK(WSAEFAULT, WSARecv(Client, &Buffer, 1, NULL, &Flags, NULL, NULL));
    ok(Byte == 'a', "%c\n", Byte);
    CHECK(WSAEFAULT, WSARecv(Client, &Buffer, 1, BAD, &Flags, NULL, NULL));
    ok(Byte == 'b', "%c\n", Byte);

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(NO_ERROR, WSARecv(Client, &Buffer, 1, NULL, &Flags, &Overlapped, NULL));
    ok(Byte == 'c', "%c\n", Byte);
    CHECK(WSA_IO_PENDING, WSARecv(Client, &Buffer, 1, BAD, &Flags, &Overlapped, NULL));
    ok(WaitForSingleObject(Overlapped.hEvent, 1000) == WAIT_OBJECT_0, "not complete\n");
    ok(Byte == 'd', "%c\n", Byte);
    ok(WSAGetOverlappedResult(Client, &Overlapped, &Bytes, FALSE, &Flags) && Bytes == 1, "%lu bytes, error %d\n", Bytes,
       WSAGetLastError());
    CHECK(WSAEFAULT, WSASend(Client, &Buffer, 1, &Bytes, 0, BAD, NULL));
    CHECK(WSAEFAULT, !WSAGetOverlappedResult(Client, BAD, &Bytes, FALSE, &Flags));
    CHECK(WSAEFAULT, !WSAGetOverlappedResult(Client, NULL, &Bytes, FALSE, &Flags));
    CHECK(WSAEFAULT, !WSAGetOverlappedResult(Client, &Overlapped, NULL, FALSE, &Flags));
    CHECK(WSAEFAULT, !WSAGetOverlappedResult(Client, &Overlapped, &Bytes, FALSE, NULL));
    CloseHandle(Overlapped.hEvent);
    Disconnected();
}

static VOID
DatagramAddresses(VOID)
{
    SOCKET Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP), Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKET Unbound = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP), Stream = TcpSocket();
    SOCKADDR_STORAGE Long = { 0 };
    struct sockaddr_in Name, From;
    struct sockaddr *To = (struct sockaddr *)&Name;
    int Length = sizeof(From), Short = 4, Zero = 0;
    CHAR Data[4] = "abc";

    BindLoopback(Receiver, &Name);
    CHECK(WSAEFAULT, sendto(Sender, Data, 1, 0, To, 4) < 0);
    CHECK(WSAEFAULT, sendto(Sender, Data, 1, 0, To, 0) < 0);
    CHECK(WSAEFAULT, sendto(Sender, Data, 1, 0, To, -1) < 0);
    CHECK(WSAENOTCONN, sendto(Sender, Data, 1, 0, NULL, sizeof(Name)) < 0);
    CHECK(WSAENOTCONN, send(Sender, Data, 1, 0) < 0);
    CHECK(WSAEOPNOTSUPP, sendto(Sender, Data, 1, MSG_OOB, To, sizeof(Name)) < 0);
    Long.ss_family = AF_INET6;
    CHECK(WSAEAFNOSUPPORT, sendto(Sender, Data, 1, 0, (struct sockaddr *)&Long, sizeof(SOCKADDR_IN6)) < 0);
    From = Name;
    From.sin_addr.s_addr = INADDR_BROADCAST;
    CHECK(WSAEACCES, sendto(Sender, Data, 1, 0, (struct sockaddr *)&From, sizeof(From)) < 0);
    CHECK(WSAEINVAL, getsockname(Sender, (struct sockaddr *)&From, &Length));
    ok(sendto(Sender, Data, 1, MSG_DONTROUTE, To, sizeof(Name)) == 1, "not routed: %d\n", WSAGetLastError());
    ok(Arrived(Receiver) == 1, "nothing arrived\n");
    CopyMemory(&Long, &Name, sizeof(Name));
    ok(sendto(Sender, Data, 2, 0, (struct sockaddr *)&Long, sizeof(Long)) == 2, "long name: %d\n", WSAGetLastError());
    ok(Arrived(Receiver) == 2, "nothing arrived\n");

    CHECK(WSAEINVAL, recvfrom(Unbound, Data, 1, 0, NULL, NULL) < 0);
    CHECK(WSAEINVAL, recv(Unbound, Data, 1, 0) < 0);
    CHECK(WSAEINVAL, recvfrom(Stream, Data, 1, 0, NULL, NULL) < 0);
    CHECK(WSAENOTCONN, recv(Stream, Data, 1, 0) < 0);
    CHECK(WSAENOTCONN, sendto(Stream, Data, 1, 0, To, sizeof(Name)) < 0);
    sendto(Sender, Data, 3, 0, To, sizeof(Name));
    CHECK(WSAEFAULT, recvfrom(Receiver, Data, 3, 0, (struct sockaddr *)&From, NULL) < 0);
    CHECK(WSAEFAULT, recvfrom(Receiver, Data, 3, 0, (struct sockaddr *)&From, &Zero) < 0);
    CHECK(WSAEFAULT, recvfrom(Receiver, Data, 3, 0, NULL, &Length) < 0);
    CHECK(WSAEFAULT, recvfrom(Receiver, Data, 3, 0, (struct sockaddr *)&From, &Short) < 0);
    CHECK(WSAEOPNOTSUPP, recvfrom(Receiver, Data, 3, MSG_OOB, (struct sockaddr *)&From, &Length) < 0);
    CHECK(WSAEFAULT, recvfrom(Receiver, Data, 3, 0, NULL, &Zero) < 0);
    ok(recvfrom(Receiver, Data, 3, 0, NULL, NULL) == 3, "without an address: %d\n", WSAGetLastError());

    ok(!connect(Sender, To, sizeof(Name)), "connect failed %d\n", WSAGetLastError());
    ok(sendto(Sender, Data, 2, 0, To, 0) == 2, "connected, no length: %d\n", WSAGetLastError());
    ok(Arrived(Receiver) == 2, "nothing arrived\n");
    ok(!shutdown(Sender, SD_SEND) && !shutdown(Receiver, SD_RECEIVE), "shutdown failed %d\n", WSAGetLastError());
    CHECK(WSAESHUTDOWN, sendto(Sender, Data, 1, 0, To, sizeof(Name)) < 0);
    CHECK(WSAESHUTDOWN, recvfrom(Receiver, Data, 1, 0, (struct sockaddr *)&From, &Length) < 0);
    closesocket(Stream);
    closesocket(Unbound);
    closesocket(Sender);
    closesocket(Receiver);
}

static struct
{
    ULONG Calls;
    DWORD Error, Bytes, Flags;
    LPWSAOVERLAPPED Overlapped;
} Completion;

static VOID
CALLBACK
Complete(
    DWORD Error,
    DWORD Bytes,
    LPWSAOVERLAPPED Overlapped,
    DWORD Flags)
{
    Completion.Calls++;
    Completion.Error = Error;
    Completion.Bytes = Bytes;
    Completion.Flags = Flags;
    Completion.Overlapped = Overlapped;
}

static VOID
Completed(
    _In_ int Line,
    _In_ LPWSAOVERLAPPED Overlapped,
    _In_ DWORD Error,
    _In_ DWORD Bytes,
    _In_ DWORD Flags)
{
    ok_(__FILE__, Line)(Completion.Calls == 0, "the routine ran during the call\n");
    SleepEx(1000, TRUE);
    ok_(__FILE__, Line)(Completion.Calls == 1 && Completion.Overlapped == Overlapped, "%lu calls\n", Completion.Calls);
    ok_(__FILE__, Line)(Completion.Error == Error && Completion.Bytes == Bytes && Completion.Flags == Flags,
                        "error %lu, %lu bytes, flags %#lx\n", Completion.Error, Completion.Bytes, Completion.Flags);
    ZeroMemory(&Completion, sizeof(Completion));
}

/* A datagram that is too long is an error for a call that waits, and a completion for one that does not */
static VOID
Truncation(VOID)
{
    SOCKET Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP), Sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in Name, From;
    CHAR First, Second;
    WSABUF Buffers[2] = { { 1, &First }, { 1, &Second } };
    WSAOVERLAPPED Overlapped = { 0 };
    int Length = sizeof(From), Pass;
    DWORD Bytes = 0, Flags = 0;

    BindLoopback(Receiver, &Name);
    for (Pass = 0; Pass < 4; Pass++)
        sendto(Sender, "abcd", 4, 0, (struct sockaddr *)&Name, sizeof(Name));
    CHECK(WSAEMSGSIZE, WSARecvFrom(Receiver, Buffers, 2, &Bytes, &Flags, (struct sockaddr *)&From, &Length, NULL, NULL));
    ok(Bytes == 2 && First == 'a' && Second == 'b' && Flags == 0, "%lu bytes, flags %#lx\n", Bytes, Flags);
    CHECK(WSAEMSGSIZE, recv(Receiver, &First, 1, 0) < 0);

    Flags = 0;
    Bytes = 7;
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(WSA_IO_PENDING, WSARecvFrom(Receiver, Buffers, 2, &Bytes, &Flags, NULL, NULL, &Overlapped, NULL));
    ok(Bytes == 7 && Flags == 0, "%lu bytes, flags %#lx\n", Bytes, Flags);
    ok(WaitForSingleObject(Overlapped.hEvent, 1000) == WAIT_OBJECT_0, "not complete\n");
    Flags = 7;
    CHECK(WSAEMSGSIZE, !WSAGetOverlappedResult(Receiver, &Overlapped, &Bytes, FALSE, &Flags));
    ok(Bytes == 2 && Flags == 7, "%lu bytes, flags %#lx\n", Bytes, Flags);
    CloseHandle(Overlapped.hEvent);

    Flags = 0;
    Overlapped.hEvent = BAD;
    CHECK(WSA_IO_PENDING, WSARecv(Receiver, Buffers, 2, &Bytes, &Flags, &Overlapped, Complete));
    Completed(__LINE__, &Overlapped, WSAEMSGSIZE, 2, 0);
    closesocket(Sender);
    closesocket(Receiver);
}

static VOID
Completions(VOID)
{
    CHAR Data[4];
    WSABUF Buffer = { sizeof(Data), Data };
    WSAOVERLAPPED Overlapped = { 0 };
    DWORD Bytes = 0, Flags = 0;
    LPOVERLAPPED Packet;
    ULONG_PTR Key;
    HANDLE Port, Event = CreateEventW(NULL, TRUE, FALSE, NULL);

    if (!Connected(WSA_FLAG_OVERLAPPED))
        return;
    Overlapped.hEvent = Event;
    CHECK(NO_ERROR, WSASend(Client, &Buffer, 1, &Bytes, 0, &Overlapped, Complete));
    Completed(__LINE__, &Overlapped, NO_ERROR, 4, 0);
    ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "the event belongs to the application\n");
    ok(IsReadable(Server), "nothing arrived\n");
    CHECK(NO_ERROR, WSARecv(Server, &Buffer, 1, &Bytes, &Flags, &Overlapped, Complete));
    Completed(__LINE__, &Overlapped, NO_ERROR, 4, 0);
    CHECK(WSA_IO_PENDING, WSARecv(Server, &Buffer, 1, &Bytes, &Flags, &Overlapped, Complete));
    Bytes = Flags = 7;
    CHECK(WSA_IO_INCOMPLETE, !WSAGetOverlappedResult(Server, &Overlapped, &Bytes, FALSE, &Flags));
    ok(Flags == 7, "flags %#lx\n", Flags);
    ok(CancelIo((HANDLE)Server), "CancelIo failed %lu\n", GetLastError());
    Completed(__LINE__, &Overlapped, WSA_OPERATION_ABORTED, 0, 0);
    Disconnected();

    Overlapped.hEvent = (HANDLE)(ULONG_PTR)0xABC0;
    if (!Connected(WSA_FLAG_OVERLAPPED))
        return;
    CHECK(ERROR_INVALID_HANDLE, WSASend(Client, &Buffer, 1, &Bytes, 0, &Overlapped, NULL));
    Port = CreateIoCompletionPort((HANDLE)Client, NULL, 5, 0);
    Overlapped.hEvent = Event;
    CHECK(NO_ERROR, WSASend(Client, &Buffer, 1, &Bytes, 0, &Overlapped, NULL));
    ok(GetQueuedCompletionStatus(Port, &Bytes, &Key, &Packet, 1000) && Packet == &Overlapped, "no packet: %lu\n", GetLastError());
    ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the event is not set\n");
    ResetEvent(Event);
    Overlapped.hEvent = (HANDLE)((ULONG_PTR)Event | 1);
    CHECK(NO_ERROR, WSASend(Client, &Buffer, 1, &Bytes, 0, &Overlapped, NULL));
    ok(!GetQueuedCompletionStatus(Port, &Bytes, &Key, &Packet, 100), "a packet came\n");
    ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the event is not set\n");
    CloseHandle(Port);
    Disconnected();

    /* Without the overlapped attribute the call waits for its end */
    if (!Connected(0))
        return;
    Overlapped.hEvent = Event;
    ResetEvent(Event);
    Bytes = Flags = 0;
    CHECK(NO_ERROR, WSASend(Client, &Buffer, 1, &Bytes, 0, &Overlapped, NULL));
    ok(Bytes == 4 && WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "%lu bytes\n", Bytes);
    ok(Arrived(Server) == 4, "nothing arrived\n");
    send(Server, "abc", 3, 0);
    CHECK(NO_ERROR, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, &Overlapped, NULL));
    ok(Bytes == 3 && !memcmp(Data, "abc", 3), "%lu bytes\n", Bytes);
    Disconnected();
    CloseHandle(Event);
}

static VOID
DisconnectCalls(VOID)
{
    SOCKET Unconnected = TcpSocket(), Datagram = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    CHAR Data[4] = "bye";
    WSABUF Buffer = { sizeof(Data), Data }, NoData = { 4, BAD };
    struct sockaddr_in Name;

    CHECK(WSAENOTCONN, WSASendDisconnect(Unconnected, NULL));
    CHECK(WSAENOTCONN, WSARecvDisconnect(Unconnected, NULL));
    CHECK(WSAENOTSOCK, WSASendDisconnect(INVALID_SOCKET, NULL));
    BindLoopback(Datagram, &Name);
    CHECK(NO_ERROR, WSASendDisconnect(Datagram, NULL));
    CHECK(WSAESHUTDOWN, sendto(Datagram, Data, 1, 0, (struct sockaddr *)&Name, sizeof(Name)) < 0);
    CHECK(NO_ERROR, WSARecvDisconnect(Datagram, NULL));
    if (!Connected(WSA_FLAG_OVERLAPPED))
        return;
    CHECK(NO_ERROR, WSASendDisconnect(Client, NULL));
    ok(Arrived(Server) == 0, "the end did not arrive\n");
    CHECK(WSAESHUTDOWN, send(Client, Data, 1, 0) < 0);
    CHECK(NO_ERROR, WSARecvDisconnect(Server, NULL));
    CHECK(WSAESHUTDOWN, recv(Server, Data, 1, 0) < 0);
    Disconnected();
    if (!Connected(WSA_FLAG_OVERLAPPED))
        return;
    CHECK(WSAEFAULT, WSASendDisconnect(Client, BAD));
    CHECK(WSAEFAULT, WSASendDisconnect(Client, &NoData));
    CHECK(NO_ERROR, WSASendDisconnect(Client, &Buffer));
    ok(Arrived(Server) == 0, "the end did not arrive\n");
    CHECK(NO_ERROR, WSARecvDisconnect(Server, &Buffer));
    ok(Buffer.len == 4, "%lu bytes\n", Buffer.len);
    Disconnected();
    if (!Connected(WSA_FLAG_OVERLAPPED))
        return;
    CHECK(WSAEFAULT, WSARecvDisconnect(Server, BAD));
    CHECK(WSAESHUTDOWN, recv(Server, Data, 1, 0) < 0);
    Disconnected();
    closesocket(Datagram);
    closesocket(Unconnected);
}

START_TEST(SocketTransfers)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    StreamFlags();
    WithoutResult();
    DatagramAddresses();
    Truncation();
    Completions();
    DisconnectCalls();
    WSACleanup();
}
