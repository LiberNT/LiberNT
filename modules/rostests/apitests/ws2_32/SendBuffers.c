/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sends whose buffers are not valid, or go away while the send waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

#define PIECE       0x100000
#define PIECES      8
#define BROKEN      (POLLWRNORM | POLLHUP | POLLERR)
#define CHECK(Expected, Call) \
    do \
    { \
        int Seen = (Call); \
        ok(Seen == (int)(Expected), "%s: %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)

typedef enum
{
    Released,
    Protected,
    Kept,
    Fates
} FATE;

static SOCKET Socket, Peer;

/* Page is followed by memory that is not there; Edge are its last two bytes */
static PCHAR Page, Edge, Nowhere;

/* A result, or the error with a minus */
static int
Result(
    _In_ int Value)
{
    return Value == SOCKET_ERROR ? -WSAGetLastError() : Value;
}

static BOOL
Connect(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name);
    DWORD Limit = 3000;

    Peer = ConnectLoopback(&Name);
    Socket = accept(Listener, NULL, NULL);
    closesocket(Listener);
    ok(Socket != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    setsockopt(Peer, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Limit, sizeof(Limit));
    return Socket != INVALID_SOCKET;
}

static VOID
Disconnect(VOID)
{
    closesocket(Socket);
    closesocket(Peer);
}

/* What a send gives in the end: the count of its bytes, or the error with a minus */
static int
SendArray(
    _In_ WSABUF *Buffers,
    _In_ DWORD Count,
    _In_ DWORD Flags,
    _In_ BOOL Overlapped)
{
    WSAOVERLAPPED Request = { 0 };
    DWORD Sent = 0, Seen;
    int Value;

    if (!Overlapped)
    {
        Value = Result(WSASend(Socket, Buffers, Count, &Sent, Flags, NULL, NULL));
        return Value ? Value : (int)Sent;
    }
    Request.hEvent = WSACreateEvent();
    Value = Result(WSASend(Socket, Buffers, Count, NULL, Flags, &Request, NULL));
    if (!Value || Value == -WSA_IO_PENDING)
        Value = WSAGetOverlappedResult(Socket, &Request, &Sent, TRUE, &Seen) ? (int)Sent : -WSAGetLastError();
    WSACloseEvent(Request.hEvent);
    return Value;
}

/* The connection still works, and the peer gets nothing but the bytes that are expected and those of one more send */
static VOID
CheckPeer(
    _In_ PCSTR Expected)
{
    int Length = (int)strlen(Expected) + 4, Count = 0, More;
    CHAR Data[64];

    CHECK(0, Result(send(Socket, NULL, 0, 0)));
    CHECK(4, Result(send(Socket, "last", 4, 0)));
    shutdown(Socket, SD_SEND);
    while ((More = Result(recv(Peer, Data + Count, sizeof(Data) - Count, 0))) > 0)
        Count += More;
    ok(!More, "the peer sees the error %d\n", -More);
    ok(Count == Length && !memcmp(Data, Expected, Length - 4) && !memcmp(Data + Length - 4, "last", 4), "the peer got %d bytes '%.*s'\n", Count, Count, Data);
}

/* Nothing of a send with a bad buffer reaches the peer, not even the buffers before it */
static VOID
TestStreamBuffers(VOID)
{
    const struct
    {
        PCSTR Name;
        PVOID Buffer;
        ULONG Length;
        BOOL Valid;
    } Cases[] =
    {
        { "NULL", NULL, 4, FALSE },
        { "nowhere", Nowhere, 4, FALSE },
        { "across the edge", Edge, 4, FALSE },
        { "far across the edge", Edge, 6000, FALSE },
        { "larger than any buffer of a socket", Page, PIECE + 1, FALSE },
        { "of the system", (PVOID)(ULONG_PTR)-0x10000, 4, FALSE },
        { "NULL without length", NULL, 0, TRUE },
        { "nowhere without length", Nowhere, 0, TRUE },
        { "up to the edge", Edge, 2, TRUE },
    };
    WSABUF Buffers[3] = { { 3, "abc" }, { 0, NULL }, { 3, "xyz" } };
    ULONG Index, Way;
    u_long On = 1;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Buffers[1].buf = Cases[Index].Buffer;
        Buffers[1].len = Cases[Index].Length;
        for (Way = 0; Way < 4; Way++)
        {
            winetest_push_context("%s, way %lu", Cases[Index].Name, Way);
            if (Connect())
            {
                if (Way == 1)
                    ioctlsocket(Socket, FIONBIO, &On);
                CHECK(Cases[Index].Valid ? (int)Buffers[1].len : -WSAEFAULT, SendArray(Buffers + 1, 1, Way == 2 ? MSG_OOB : 0, Way == 3));
                CHECK(Cases[Index].Valid ? (int)Buffers[1].len + 6 : -WSAEFAULT, SendArray(Buffers, 3, 0, Way == 3));
                if (!Cases[Index].Valid)
                    CheckPeer("");
                else if (!Cases[Index].Length)
                    CheckPeer("abcxyz");
                Disconnect();
            }
            winetest_pop_context();
        }
    }
}

static int
Write(
    _In_opt_ const VOID *Data,
    _In_ DWORD Length)
{
    OVERLAPPED Request = { 0 };
    DWORD Sent = 0;
    int Value;

    Request.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (WriteFile((HANDLE)Socket, Data, Length, NULL, &Request) || GetLastError() == ERROR_IO_PENDING)
        Value = GetOverlappedResult((HANDLE)Socket, &Request, &Sent, TRUE) ? (int)Sent : -(int)GetLastError();
    else
        Value = -(int)GetLastError();
    CloseHandle(Request.hEvent);
    return Value;
}

static VOID
TestStreamArrays(VOID)
{
    WSABUF Two[2] = { { 0x80000001, Nowhere }, { 0x80000001, Nowhere } }, One = { 1, "x" }, Empty = { 0, Nowhere };

    if (!Connect())
        return;
    CHECK(-WSAEFAULT, SendArray(Two, 2, 0, FALSE));
    CHECK(-WSAEFAULT, SendArray((PVOID)Nowhere, 1, 0, FALSE));
    CHECK(-WSAEFAULT, SendArray((PVOID)Nowhere, 1, 0, TRUE));
    CHECK(-WSAEINVAL, SendArray(&One, 0, 0, FALSE));
    CHECK(-WSAEINVAL, SendArray(NULL, 0, 0, FALSE));
    CHECK(-WSAEINVAL, SendArray(NULL, 1, 0, FALSE));
    CHECK(-WSAEINVAL, SendArray(&One, 0x10000001, 0, FALSE));
    CHECK(-WSAEINVAL, SendArray(&One, 0x7fffffff, 0, FALSE));
    CHECK(0, SendArray(&Empty, 1, 0, FALSE));
    CHECK(1, SendArray(&One, 1, 0, FALSE));

    CHECK(-ERROR_NOACCESS, Write(Nowhere, 4));
    CHECK(-ERROR_NOACCESS, Write(NULL, 4));
    CHECK(-ERROR_NOACCESS, Write(Edge, 4));
    CHECK(0, Write(NULL, 0));
    CHECK(2, Write("yz", 2));
    CheckPeer("xyz");
    Disconnect();
}

/* What is wrong with the socket comes before what is wrong with the buffer, but a reset by the peer comes behind it */
static VOID
TestStates(VOID)
{
    struct linger Hard = { 1, 0 };
    WSABUF Bad = { 4, Nowhere };
    struct sockaddr_in Name;
    WSAPOLLFD Entry;

    Socket = TcpSocket();
    CHECK(-WSAENOTCONN, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(-WSAENOTCONN, Result(send(Socket, NULL, 4, 0)));
    CHECK(-WSAENOTCONN, Result(send(Socket, NULL, 0, 0)));
    CHECK(-WSAENOTCONN, SendArray((PVOID)Nowhere, 1, 0, FALSE));
    CHECK(-WSAENOTCONN, SendArray(&Bad, 1, 0, TRUE));
    closesocket(Socket);

    Socket = LoopbackListener(&Name);
    CHECK(-WSAENOTCONN, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(-WSAENOTCONN, Result(send(Socket, "x", 1, 0)));
    closesocket(Socket);

    if (!Connect())
        return;
    CHECK(0, Result(shutdown(Socket, SD_SEND)));
    CHECK(-WSAESHUTDOWN, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(-WSAESHUTDOWN, Result(send(Socket, NULL, 0, 0)));
    CHECK(-WSAESHUTDOWN, SendArray((PVOID)Nowhere, 1, 0, FALSE));
    Disconnect();

    if (!Connect())
        return;
    setsockopt(Peer, SOL_SOCKET, SO_LINGER, (const char *)&Hard, sizeof(Hard));
    closesocket(Peer);
    Entry.fd = Socket;
    Entry.events = POLLRDNORM;
    CHECK(1, WSAPoll(&Entry, 1, 3000));
    CHECK(-WSAEFAULT, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(-WSAEFAULT, Result(send(Socket, NULL, 4, 0)));
    CHECK(-WSAECONNRESET, Result(send(Socket, "x", 1, 0)));
    CHECK(-WSAECONNRESET, Result(send(Socket, NULL, 0, 0)));
    CHECK(-WSAEFAULT, Result(send(Socket, Nowhere, 4, 0)));
    closesocket(Socket);
}

/* A send that finds the peer gone breaks the connection, and a broken connection does not keep a program from sending */
static VOID
TestBrokenBySend(VOID)
{
    WSAPOLLFD Entry;
    int Value;

    if (!Connect())
        return;
    closesocket(Peer);
    Entry.fd = Socket;
    Entry.events = POLLRDNORM | POLLWRNORM;
    do
        Value = Result(send(Socket, Page, 4096, 0));
    while (Value > 0);
    CHECK(-WSAECONNABORTED, Value);
    CHECK(-WSAECONNABORTED, Result(send(Socket, NULL, 0, 0)));
    CHECK(-WSAECONNABORTED, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(1, WSAPoll(&Entry, 1, 3000));
    CHECK(BROKEN, Entry.revents);
    closesocket(Socket);
}

static int
SendArrayTo(
    _In_opt_ WSABUF *Buffers,
    _In_ DWORD Count,
    _In_opt_ const struct sockaddr_in *Name)
{
    DWORD Sent = 0;
    int Value = Result(WSASendTo(Socket, Buffers, Count, &Sent, 0, (const struct sockaddr *)Name, Name ? sizeof(*Name) : 0, NULL, NULL));

    return Value ? Value : (int)Sent;
}

static int
SendMessageTo(
    _In_opt_ const struct sockaddr_in *Name,
    _In_ WSABUF *Buffer,
    _In_opt_ PVOID Control,
    _In_ ULONG ControlLength)
{
    WSAMSG Message = { (struct sockaddr *)Name, Name ? sizeof(*Name) : 0, Buffer, 1, { ControlLength, Control }, 0 };
    DWORD Sent = 0;
    int Value = Result(WSASendMsg(Socket, &Message, 0, &Sent, NULL, NULL));

    return Value ? Value : (int)Sent;
}

static VOID
TestDatagrams(VOID)
{
    WSABUF Mixed[2] = { { 1, "x" }, { 4, Nowhere } }, Bad = { 4, Nowhere }, Null = { 4, NULL }, One = { 1, "x" };
    struct sockaddr_in Name;
    int Index, Length = sizeof(Name);

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    CHECK(-WSAENOTCONN, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(-WSAENOTCONN, Result(send(Socket, "x", 1, 0)));
    CHECK(-WSAEFAULT, SendMessageTo(NULL, &Bad, NULL, 0));
    CHECK(-WSAEINVAL, SendMessageTo(NULL, &One, NULL, 0));
    CHECK(-WSAEFAULT, SendMessageTo(NULL, &One, Nowhere, 16));
    CHECK(0, Result(getsockname(Socket, (struct sockaddr *)&Name, &Length)));
    CHECK(-WSAENOTCONN, SendArrayTo(&Bad, 1, NULL));
    closesocket(Socket);

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (!BindLoopback(Socket, &Name))
        return;
    CHECK(-WSAEFAULT, SendMessageTo(NULL, &Bad, NULL, 0));
    CHECK(-WSAEFAULT, SendMessageTo(NULL, &One, Nowhere, 16));
    CHECK(-WSAEINVAL, SendMessageTo(NULL, &One, NULL, 0));

    for (Index = 0; Index < 2; Index++)
    {
        winetest_push_context("connected %d", Index);
        CHECK(-WSAEFAULT, SendArrayTo(&Bad, 1, &Name));
        CHECK(-WSAEFAULT, SendArrayTo(&Null, 1, &Name));
        Bad.buf = Edge;
        CHECK(-WSAEFAULT, SendArrayTo(&Bad, 1, &Name));
        Bad.buf = Nowhere;
        Bad.len = 70000;
        CHECK(-WSAEFAULT, SendArrayTo(&Bad, 1, &Name));
        Bad.buf = Page;
        CHECK(-WSAEMSGSIZE, SendArrayTo(&Bad, 1, &Name));
        Bad.buf = Nowhere;
        Bad.len = 0;
        CHECK(0, SendArrayTo(&Bad, 1, &Name));
        Bad.len = 4;
        CHECK(-WSAEFAULT, SendArrayTo(Mixed, 2, &Name));
        Mixed[1].buf = NULL;
        CHECK(-WSAEFAULT, SendArrayTo(Mixed, 2, &Name));
        Mixed[1].len = 0;
        CHECK(1, SendArrayTo(Mixed, 2, &Name));
        Mixed[1].buf = Nowhere;
        Mixed[1].len = 4;
        CHECK(-WSAEFAULT, SendArrayTo((PVOID)Nowhere, 1, &Name));
        CHECK(-WSAEINVAL, SendArrayTo(&One, 0, &Name));
        CHECK(-WSAEINVAL, SendArrayTo(NULL, 0, &Name));

        CHECK(-WSAEFAULT, SendMessageTo(&Name, &One, Nowhere, 32));
        CHECK(-WSAEFAULT, SendMessageTo(&Name, &One, NULL, 32));
        CHECK(-WSAEFAULT, SendMessageTo(&Name, &Bad, NULL, 0));
        CHECK(-WSAEFAULT, SendMessageTo(&Name, &One, Nowhere, 0));
        if (!Index)
            CHECK(0, Result(connect(Socket, (struct sockaddr *)&Name, sizeof(Name))));
        winetest_pop_context();
    }
    CHECK(-WSAEFAULT, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(-WSAEFAULT, Result(send(Socket, NULL, 4, 0)));
    CHECK(2, Result(send(Socket, "yz", 2, 0)));

    /* Only the good ones have arrived */
    for (Index = 0; Index < 5; Index++)
    {
        static const struct
        {
            int Length;
            CHAR Data[4];
        } Expected[] = { { 0, "" }, { 1, "x" }, { 0, "" }, { 1, "x" }, { 2, "yz" } };
        CHAR Data[16];
        int Length;

        Length = Result(recv(Socket, Data, sizeof(Data), 0));
        ok(Length == Expected[Index].Length && !memcmp(Data, Expected[Index].Data, Length), "datagram %d: %d bytes\n", Index, Length);
    }
    CHECK(0, Result(shutdown(Socket, SD_SEND)));
    CHECK(-WSAESHUTDOWN, Result(send(Socket, Nowhere, 4, 0)));
    CHECK(-WSAESHUTDOWN, SendArrayTo((PVOID)Nowhere, 1, &Name));
    closesocket(Socket);
}

/* The data of a send that waits is safe from what the program does to its memory */
static VOID
TestWaitingBuffers(
    _In_ FATE Fate)
{
    WSAOVERLAPPED Requests[PIECES];
    int Room = 8192, More, Total = 0, Wrong = 0, Index;
    PCHAR Data = malloc(0x10000), Piece;
    DWORD Sent, Flags, Old;
    WSABUF Buffer;

    if (!Connect())
        return;
    winetest_push_context("fate %d", Fate);
    setsockopt(Peer, SOL_SOCKET, SO_RCVBUF, (const char *)&Room, sizeof(Room));
    setsockopt(Socket, SOL_SOCKET, SO_SNDBUF, (const char *)&Room, sizeof(Room));
    ZeroMemory(Requests, sizeof(Requests));
    for (Index = 0; Index < PIECES; Index++)
    {
        Piece = VirtualAlloc(NULL, PIECE, MEM_COMMIT, PAGE_READWRITE);
        FillMemory(Piece, PIECE, 'A' + Index);
        Requests[Index].hEvent = WSACreateEvent();
        Buffer.buf = Piece;
        Buffer.len = PIECE;
        More = Result(WSASend(Socket, &Buffer, 1, NULL, 0, &Requests[Index], NULL));
        ok(!More || More == -WSA_IO_PENDING, "send %d: %d\n", Index, More);
        if (Fate == Released)
            ok(VirtualFree(Piece, 0, MEM_RELEASE), "VirtualFree failed %lu\n", GetLastError());
        else if (Fate == Protected)
            ok(VirtualProtect(Piece, PIECE, PAGE_NOACCESS, &Old), "VirtualProtect failed %lu\n", GetLastError());
    }
    while (Total < PIECES * PIECE && (More = Result(recv(Peer, Data, 0x10000, 0))) > 0)
    {
        for (Index = 0; Index < More; Index++)
            Wrong += Data[Index] != 'A' + (Total + Index) / PIECE;
        Total += More;
    }
    ok(Total == PIECES * PIECE && !Wrong, "%d bytes arrived, %d of them wrong\n", Total, Wrong);
    for (Index = 0; Index < PIECES; Index++)
    {
        Sent = 0;
        ok(WSAGetOverlappedResult(Socket, &Requests[Index], &Sent, TRUE, &Flags) && Sent == PIECE, "send %d: %lu bytes, error %d\n", Index, Sent, WSAGetLastError());
        WSACloseEvent(Requests[Index].hEvent);
    }
    Disconnect();
    free(Data);
    winetest_pop_context();
}

START_TEST(SendBuffers)
{
    WSADATA Data;
    FATE Fate;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    Page = VirtualAlloc(NULL, 2 * PIECE, MEM_RESERVE, PAGE_NOACCESS);
    ok(VirtualAlloc(Page, PIECE, MEM_COMMIT, PAGE_READWRITE) == Page, "no memory\n");
    Edge = Page + PIECE - 2;
    Nowhere = Page + PIECE + PIECE / 2;

    TestStreamBuffers();
    TestStreamArrays();
    TestStates();
    TestBrokenBySend();
    TestDatagrams();
    for (Fate = Released; Fate < Fates; Fate++)
        TestWaitingBuffers(Fate);
    VirtualFree(Page, 0, MEM_RELEASE);
    WSACleanup();
}
