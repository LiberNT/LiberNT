/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The buffer of AcceptEx: lengths that do not fit, the addresses and the first data in it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <mswsock.h>

#define ROOM (sizeof(struct sockaddr_in6) + 16)
#define FILL 0xCC

static LPFN_ACCEPTEX Accept;
static LPFN_GETACCEPTEXSOCKADDRS GetAddresses;
static UCHAR Buffer[0x200];

static BOOL
FindFunctions(VOID)
{
    GUID AcceptId = WSAID_ACCEPTEX, AddressesId = WSAID_GETACCEPTEXSOCKADDRS;
    SOCKET Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    DWORD Size;

    WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &AcceptId, sizeof(AcceptId), &Accept, sizeof(Accept), &Size, NULL, NULL);
    WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &AddressesId, sizeof(AddressesId), &GetAddresses, sizeof(GetAddresses), &Size,
             NULL, NULL);
    closesocket(Socket);
    return Accept && GetAddresses;
}

static SOCKET
Listen(
    _In_ int Family,
    _Out_ struct sockaddr_storage *Name,
    _Out_ int *Length)
{
    SOCKET Listener = socket(Family, SOCK_STREAM, IPPROTO_TCP);

    ZeroMemory(Name, sizeof(*Name));
    Name->ss_family = Family;
    *Length = Family == AF_INET ? sizeof(struct sockaddr_in) : sizeof(struct sockaddr_in6);
    if (Family == AF_INET)
        ((struct sockaddr_in *)Name)->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    else
        ((struct sockaddr_in6 *)Name)->sin6_addr.s6_addr[15] = 1;
    if (bind(Listener, (struct sockaddr *)Name, *Length) || listen(Listener, 5) || getsockname(Listener, (struct sockaddr *)Name, Length))
    {
        closesocket(Listener);
        return INVALID_SOCKET;
    }
    return Listener;
}

static SOCKET
Connect(
    _In_ const struct sockaddr_storage *Name,
    _In_ int Length)
{
    SOCKET Socket = socket(Name->ss_family, SOCK_STREAM, IPPROTO_TCP);

    ok(!connect(Socket, (const struct sockaddr *)Name, Length), "connect failed %d\n", WSAGetLastError());
    return Socket;
}

/* The error of a request that must not wait */
static DWORD
Refused(
    _In_ SOCKET Listener,
    _In_ SOCKET Socket,
    _In_ PVOID Area,
    _In_ DWORD Receive,
    _In_ DWORD Local,
    _In_ DWORD Remote)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Size, Error;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    WSASetLastError(NO_ERROR);
    Error = Accept(Listener, Socket, Area, Receive, Local, Remote, &Size, &Overlapped) ? NO_ERROR : WSAGetLastError();
    if (Error == ERROR_IO_PENDING)
    {
        CancelIoEx((HANDLE)Listener, &Overlapped);
        WaitForSingleObject(Overlapped.hEvent, 5000);
    }
    CloseHandle(Overlapped.hEvent);
    return Error;
}

static VOID
TestLengths(VOID)
{
    static const DWORD Lengths[][3] =
    {
        { 0xFFFFFFF0, 0x20, 0x20 }, { 0x20, 0xFFFFFFF0, 0x20 }, { 0x20, 0x20, 0xFFFFFFF0 }, { 0, 0xFFFFFFE0, 0x20 },
        { 0xFFFFFFE0, 0, 0x20 }, { 0x80000000, 0x80000000, 0x20 }, { 0x80000000, 0x20, 0x80000000 },
        { 0, 0x80000020, 0x80000000 }, { 0xFFFFFFC0, 0x20, 0x20 },
        { 0, 0x20, 0 }, { 0, 0, 0 },
    };
    struct sockaddr_storage Name;
    SOCKET Listener, Socket, Peer, Accepted;
    fd_set Readable;
    struct timeval Timeout = { 5, 0 };
    DWORD Error;
    int Length;
    ULONG i;

    Listener = Listen(AF_INET, &Name, &Length);
    ok(Listener != INVALID_SOCKET, "no listener\n");
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    FillMemory(Buffer, sizeof(Buffer), FILL);
    for (i = 0; i < ARRAYSIZE(Lengths); i++)
    {
        Error = Refused(Listener, Socket, Buffer, Lengths[i][0], Lengths[i][1], Lengths[i][2]);
        ok(Error == WSAEFAULT, "%lx, %lx, %lx: error %lu\n", Lengths[i][0], Lengths[i][1], Lengths[i][2], Error);
    }

    /* None of them may take the connection */
    Peer = Connect(&Name, Length);
    FD_ZERO(&Readable);
    FD_SET(Listener, &Readable);
    ok(select(0, &Readable, NULL, NULL, &Timeout) == 1, "no connection waits\n");
    if (FD_ISSET(Listener, &Readable))
    {
        Accepted = accept(Listener, NULL, NULL);
        ok(Accepted != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
        closesocket(Accepted);
    }
    for (i = 0; i < sizeof(Buffer) && Buffer[i] == FILL; i++);
    ok(i == sizeof(Buffer), "byte %lu is written\n", i);
    closesocket(Peer);
    closesocket(Socket);
    closesocket(Listener);
}

static VOID
TestMistakes(VOID)
{
    struct sockaddr_storage Name;
    SOCKET Listener, Socket, Other;
    HANDLE Event;
    DWORD Error;
    int Length;

    Listener = Listen(AF_INET, &Name, &Length);
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Other = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);

    WSASetLastError(NO_ERROR);
    ok(!Accept(Listener, Socket, Buffer, 0, ROOM, ROOM, NULL, NULL) && WSAGetLastError() == ERROR_INVALID_PARAMETER,
       "no overlapped: error %d\n", WSAGetLastError());
    Error = Refused(Listener, Socket, NULL, 0, ROOM, ROOM);
    ok(Error == WSAEFAULT, "no buffer: error %lu\n", Error);
    Error = Refused(Listener, INVALID_SOCKET, Buffer, 0, ROOM, ROOM);
    ok(Error == WSAENOTSOCK, "no accept socket: error %lu\n", Error);
    Error = Refused(Listener, (SOCKET)Event, Buffer, 0, ROOM, ROOM);
    ok(Error == WSAENOTSOCK, "an event to accept into: error %lu\n", Error);
    Error = Refused(Listener, Other, Buffer, 0, ROOM, ROOM);
    ok(Error == WSAEINVAL, "a datagram socket to accept into: error %lu\n", Error);
    Error = Refused(Listener, Listener, Buffer, 0, ROOM, ROOM);
    ok(Error == WSAEINVAL, "the listener to accept into: error %lu\n", Error);
    Error = Refused(INVALID_SOCKET, Socket, Buffer, 0, ROOM, ROOM);
    ok(Error == WSAENOTSOCK, "no listener: error %lu\n", Error);
    Error = Refused((SOCKET)Event, Socket, Buffer, 0, ROOM, ROOM);
    ok(Error == WSAENOTSOCK, "an event as the listener: error %lu\n", Error);
    Error = Refused(Socket, Other, Buffer, 0, ROOM, ROOM);
    ok(Error == WSAEINVAL, "a socket that does not listen: error %lu\n", Error);
    Error = Refused(Listener, Socket, Buffer, 0, ROOM, ROOM);
    ok(Error == ERROR_IO_PENDING, "the socket cannot be used after that: error %lu\n", Error);

    WSASetLastError(NO_ERROR);
    ok(WSAJoinLeaf(Socket, (struct sockaddr *)&Name, Length, NULL, NULL, NULL, NULL, JL_BOTH) == INVALID_SOCKET, "a stream joins a leaf\n");
    ok(WSAGetLastError() == WSAEINVAL, "join: error %d\n", WSAGetLastError());
    CloseHandle(Event);
    closesocket(Other);
    closesocket(Socket);
    closesocket(Listener);
}

static VOID
CheckAddress(
    _In_ PCSTR What,
    _In_ const struct sockaddr *Address,
    _In_ int Length,
    _In_ const struct sockaddr_storage *Expected,
    _In_ int ExpectedLength)
{
    ok(Length == ExpectedLength, "%s: %d bytes, not %d\n", What, Length, ExpectedLength);
    if (Length != ExpectedLength)
        return;
    ok(Address->sa_family == Expected->ss_family, "%s: family %u\n", What, Address->sa_family);
    if (Expected->ss_family == AF_INET)
    {
        const struct sockaddr_in *Got = (const struct sockaddr_in *)Address, *Name = (const struct sockaddr_in *)Expected;

        ok(Got->sin_port == Name->sin_port && Got->sin_addr.s_addr == Name->sin_addr.s_addr, "%s: %lx, port %u\n", What,
           Got->sin_addr.s_addr, ntohs(Got->sin_port));
    }
    else
    {
        const struct sockaddr_in6 *Got = (const struct sockaddr_in6 *)Address, *Name = (const struct sockaddr_in6 *)Expected;

        ok(Got->sin6_port == Name->sin6_port && !memcmp(&Got->sin6_addr, &Name->sin6_addr, sizeof(Got->sin6_addr)), "%s: port %u\n", What,
           ntohs(Got->sin6_port));
    }
}

static VOID
TestAddresses(
    _In_ int Family,
    _In_ BOOL Early,
    _In_ DWORD Receive)
{
    struct sockaddr_storage Name, PeerName;
    struct sockaddr *Local = NULL, *Remote = NULL;
    int Length, PeerLength = sizeof(PeerName), LocalLength = 0, RemoteLength = 0;
    SOCKET Listener, Socket, Peer = INVALID_SOCKET;
    OVERLAPPED Overlapped = { 0 };
    DWORD Size = 0, Flags;
    BOOL Result;

    Listener = Listen(Family, &Name, &Length);
    if (Listener == INVALID_SOCKET)
    {
        skip("no listener of family %d\n", Family);
        return;
    }
    Socket = socket(Family, SOCK_STREAM, IPPROTO_TCP);
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FillMemory(Buffer, sizeof(Buffer), FILL);
    if (Early)
        Peer = Connect(&Name, Length);
    Result = Accept(Listener, Socket, Buffer, Receive, ROOM, ROOM, &Size, &Overlapped);
    ok(Result || WSAGetLastError() == ERROR_IO_PENDING, "AcceptEx failed %d\n", WSAGetLastError());
    if (!Early)
        Peer = Connect(&Name, Length);
    if (Receive)
    {
        ok(WaitForSingleObject(Overlapped.hEvent, 200) == WAIT_TIMEOUT, "the request does not wait for data\n");
        ok(send(Peer, "data", 4, 0) == 4, "send failed %d\n", WSAGetLastError());
    }
    ok(WaitForSingleObject(Overlapped.hEvent, 5000) == WAIT_OBJECT_0, "the request does not end\n");
    ok(WSAGetOverlappedResult(Listener, &Overlapped, &Size, FALSE, &Flags), "error %d\n", WSAGetLastError());
    ok(Size == (Receive ? 4u : 0u), "%lu bytes\n", Size);
    ok(!Receive || !memcmp(Buffer, "data", 4), "other data\n");

    GetAddresses(Buffer, Receive, ROOM, ROOM, &Local, &LocalLength, &Remote, &RemoteLength);
    ok(!getsockname(Peer, (struct sockaddr *)&PeerName, &PeerLength), "getsockname failed %d\n", WSAGetLastError());
    CheckAddress("local", Local, LocalLength, &Name, Length);
    CheckAddress("remote", Remote, RemoteLength, &PeerName, PeerLength);
    ok(Buffer[Receive + 2 * ROOM] == FILL, "written beyond the addresses\n");
    CloseHandle(Overlapped.hEvent);
    closesocket(Peer);
    closesocket(Socket);
    closesocket(Listener);
}

/* The request fails, and the connection is there for the next accept */
static VOID
TestTooSmall(VOID)
{
    struct sockaddr_storage Name;
    OVERLAPPED Overlapped = { 0 };
    SOCKET Listener, Socket, Peer;
    DWORD Size, Flags;
    BOOL Result;
    int Length;

    Listener = Listen(AF_INET, &Name, &Length);
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Result = Accept(Listener, Socket, Buffer, 0, ROOM, sizeof(struct sockaddr_in) - 4, &Size, &Overlapped);
    ok(!Result && WSAGetLastError() == ERROR_IO_PENDING, "AcceptEx: error %d\n", WSAGetLastError());
    Peer = Connect(&Name, Length);
    ok(WaitForSingleObject(Overlapped.hEvent, 5000) == WAIT_OBJECT_0, "the request does not end\n");
    ok(!WSAGetOverlappedResult(Listener, &Overlapped, &Size, FALSE, &Flags) && WSAGetLastError() == WSAEFAULT, "error %d\n",
       WSAGetLastError());

    ResetEvent(Overlapped.hEvent);
    Result = Accept(Listener, Socket, Buffer, 0, ROOM, ROOM, &Size, &Overlapped);
    ok(Result || WSAGetLastError() == ERROR_IO_PENDING, "the second AcceptEx failed %d\n", WSAGetLastError());
    ok(WaitForSingleObject(Overlapped.hEvent, 5000) == WAIT_OBJECT_0, "the connection is lost\n");
    ok(WSAGetOverlappedResult(Listener, &Overlapped, &Size, FALSE, &Flags), "error %d\n", WSAGetLastError());
    ok(send(Socket, "x", 1, 0) == 1, "send failed %d\n", WSAGetLastError());
    closesocket(Listener);
    WaitForSingleObject(Overlapped.hEvent, 5000);
    CloseHandle(Overlapped.hEvent);
    closesocket(Peer);
    closesocket(Socket);
}

START_TEST(AcceptBuffers)
{
    WSADATA Data;
    ULONG i;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (!FindFunctions())
    {
        ok(FALSE, "the provider has no AcceptEx\n");
        return;
    }
    TestLengths();
    TestMistakes();
    for (i = 0; i < 8; i++)
        TestAddresses(i & 1 ? AF_INET6 : AF_INET, (i & 2) != 0, i & 4 ? 16 : 0);
    TestTooSmall();
    WSACleanup();
}
