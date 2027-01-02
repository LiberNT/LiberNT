/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a stream socket reports and receives when the peer ends or resets the connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <afunix.h>
#include <winuser.h>

#define NOTICE (WM_USER + 5)
#define TO_SEND POLLWRNORM
#define ENDED (POLLWRNORM | POLLHUP)
#define BROKEN (POLLWRNORM | POLLHUP | POLLERR)
#define CHECK(Expected, Call) \
    do \
    { \
        int Seen = (Call); \
        ok(Seen == (Expected), "%s: %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)
#define CHECK_POLL(Socket, Expected) \
    do \
    { \
        int Seen = PollUntil(Socket, Expected); \
        ok(Seen == (Expected), "events %#x, expected %#x\n", Seen, (int)(Expected)); \
    } while (0)
#define CHECK_EVENTS(Socket, Expected, Code) \
    do \
    { \
        int Closed = 0x7777; \
        LONG Seen = CollectEvents(Socket, Expected, &Closed); \
        ok(Seen == (Expected), "events %#lx, expected %#lx\n", Seen, (LONG)(Expected)); \
        if ((Expected) & FD_CLOSE) \
            ok(Closed == (Code), "closed with %d, expected %d\n", Closed, (int)(Code)); \
    } while (0)

typedef enum
{
    ByShutdown,
    ByClose,
    ByReset
} ENDING;

static VOID
Connect(
    _Out_ SOCKET *Socket,
    _Out_ SOCKET *Peer,
    _In_ int BufferSize)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name);

    if (BufferSize)
        setsockopt(Listener, SOL_SOCKET, SO_RCVBUF, (PCHAR)&BufferSize, sizeof(BufferSize));
    *Peer = ConnectLoopback(&Name);
    *Socket = accept(Listener, NULL, NULL);
    ok(*Socket != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    closesocket(Listener);
}

static VOID
Disconnect(
    _In_ SOCKET Socket,
    _In_ SOCKET Peer)
{
    closesocket(Socket);
    if (Peer != INVALID_SOCKET)
        closesocket(Peer);
}

static VOID
EndOf(
    _Inout_ SOCKET *Peer,
    _In_ ENDING Ending)
{
    LINGER Linger = { 1, 0 };

    if (Ending == ByShutdown)
    {
        ok(shutdown(*Peer, SD_SEND) == 0, "shutdown failed with %d\n", WSAGetLastError());
        return;
    }
    if (Ending == ByReset)
        setsockopt(*Peer, SOL_SOCKET, SO_LINGER, (PCHAR)&Linger, sizeof(Linger));
    closesocket(*Peer);
    *Peer = INVALID_SOCKET;
}

/* The events of the socket, after a while if they are not the expected ones */
static int
PollUntil(
    _In_ SOCKET Socket,
    _In_ int Expected)
{
    WSAPOLLFD Entry = { Socket, POLLRDNORM | POLLRDBAND | POLLWRNORM, 0 };
    ULONG Tries;

    for (Tries = 0; Tries < 60; Tries++)
    {
        if (WSAPoll(&Entry, 1, 0) < 0)
            return -WSAGetLastError();
        if (Entry.revents == Expected)
            break;
        Sleep(10);
    }
    return Entry.revents;
}

/* The network events that come until the expected ones are there, or a while if none are expected */
static LONG
CollectEvents(
    _In_ SOCKET Socket,
    _In_ LONG Expected,
    _Out_ int *Closed)
{
    WSANETWORKEVENTS Found;
    LONG Events = 0;
    ULONG Tries;

    for (Tries = 0; Tries < (Expected ? 200 : 15) && (!Expected || (Events & Expected) != Expected); Tries++)
    {
        if (WSAEnumNetworkEvents(Socket, NULL, &Found))
            return -WSAGetLastError();
        Events |= Found.lNetworkEvents;
        if (Found.lNetworkEvents & FD_CLOSE)
            *Closed = Found.iErrorCode[FD_CLOSE_BIT];
        if ((Events & Expected) != Expected || !Expected)
            Sleep(10);
    }
    return Events;
}

/* The number of bytes, or the negative error */
static int
Get(
    _In_ SOCKET Socket,
    _In_ int Length,
    _In_ int Flags)
{
    static CHAR Data[0x4000];
    int Result = recv(Socket, Data, Length, Flags);

    return Result < 0 ? -WSAGetLastError() : Result;
}

static int
Put(
    _In_ SOCKET Socket,
    _In_ PCSTR Data,
    _In_ int Flags)
{
    int Result = send(Socket, Data, (int)strlen(Data), Flags);

    return Result < 0 ? -WSAGetLastError() : Result;
}

static int
Unread(
    _In_ SOCKET Socket)
{
    ULONG Count = 0;

    return ioctlsocket(Socket, FIONREAD, &Count) ? -WSAGetLastError() : (int)Count;
}

static VOID
StartReceive(
    _In_ SOCKET Socket,
    _Out_ LPWSAOVERLAPPED Overlapped,
    _Out_ PCHAR Data,
    _In_ ULONG Length,
    _In_ DWORD Flags)
{
    WSABUF Buffer = { Length, Data };
    int Result;

    ZeroMemory(Overlapped, sizeof(*Overlapped));
    Overlapped->hEvent = WSACreateEvent();
    Result = WSARecv(Socket, &Buffer, 1, NULL, &Flags, Overlapped, NULL) ? WSAGetLastError() : NO_ERROR;
    ok(Result == WSA_IO_PENDING, "the receive does not wait: %d\n", Result);
}

/* The number of bytes, or the negative error; a receive that still waits is cancelled */
static int
Finish(
    _In_ SOCKET Socket,
    _Inout_ LPWSAOVERLAPPED Overlapped)
{
    DWORD Length = 0, Flags = 0;
    int Result;

    if (WaitForSingleObject(Overlapped->hEvent, 3000) != WAIT_OBJECT_0)
    {
        ok(0, "the receive still waits\n");
        CancelIoEx((HANDLE)Socket, Overlapped);
        WaitForSingleObject(Overlapped->hEvent, 3000);
    }
    Result = WSAGetOverlappedResult(Socket, Overlapped, &Length, FALSE, &Flags) ? (int)Length : -WSAGetLastError();
    WSACloseEvent(Overlapped->hEvent);
    return Result;
}

/* The end shows at once, and what came before it can still be received */
static VOID
EndWithUnreadData(
    _In_ ENDING Ending)
{
    struct timeval NoTime = { 0, 0 };
    fd_set Read, Write;
    SOCKET Socket, Peer;

    Connect(&Socket, &Peer, 0);
    CHECK_POLL(Socket, TO_SEND);
    CHECK(5, Put(Peer, "hello", 0));
    CHECK_POLL(Socket, TO_SEND | POLLRDNORM);
    EndOf(&Peer, Ending);
    CHECK_POLL(Socket, ENDED | POLLRDNORM);

    FD_ZERO(&Read);
    FD_ZERO(&Write);
    FD_SET(Socket, &Read);
    FD_SET(Socket, &Write);
    CHECK(2, select(0, &Read, &Write, NULL, &NoTime));

    CHECK(5, Unread(Socket));
    CHECK(5, Get(Socket, 10, MSG_PEEK));
    CHECK(2, Get(Socket, 2, 0));
    CHECK_POLL(Socket, ENDED | POLLRDNORM);
    CHECK(3, Get(Socket, 10, 0));
    CHECK_POLL(Socket, ENDED);
    CHECK(0, Get(Socket, 10, 0));
    CHECK(0, Get(Socket, 10, 0));
    if (Ending == ByShutdown)
    {
        CHECK(3, Put(Socket, "bye", 0));
        CHECK(3, Get(Peer, 10, 0));
    }
    Disconnect(Socket, Peer);
}

static VOID
ResetWithUnreadData(VOID)
{
    SOCKET Socket, Peer;

    Connect(&Socket, &Peer, 0);
    CHECK(5, Put(Peer, "hello", 0));
    CHECK_POLL(Socket, TO_SEND | POLLRDNORM);
    EndOf(&Peer, ByReset);
    CHECK_POLL(Socket, BROKEN);
    CHECK(0, Unread(Socket));
    CHECK(-WSAECONNRESET, Get(Socket, 10, MSG_PEEK));
    CHECK(-WSAECONNRESET, Get(Socket, 10, 0));
    CHECK(-WSAECONNRESET, Put(Socket, "bye", 0));
    Disconnect(Socket, Peer);
}

static VOID
NetworkEvents(VOID)
{
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    SOCKET Socket, Peer;

    Connect(&Socket, &Peer, 0);
    CHECK(0, WSAEventSelect(Socket, Event, FD_READ | FD_CLOSE));
    CHECK(5, Put(Peer, "hello", 0));
    EndOf(&Peer, ByShutdown);
    CHECK_EVENTS(Socket, FD_READ | FD_CLOSE, 0);
    CHECK_EVENTS(Socket, 0, 0);
    CHECK(1, Get(Socket, 1, 0));
    CHECK_EVENTS(Socket, FD_READ, 0);
    CHECK_EVENTS(Socket, 0, 0);
    CHECK(4, Get(Socket, 10, 0));
    CHECK(0, Get(Socket, 10, 0));
    CHECK_EVENTS(Socket, 0, 0);
    Disconnect(Socket, Peer);

    /* The first selection after the end */
    Connect(&Socket, &Peer, 0);
    CHECK(5, Put(Peer, "hello", 0));
    EndOf(&Peer, ByShutdown);
    CHECK_POLL(Socket, ENDED | POLLRDNORM);
    CHECK(0, WSAEventSelect(Socket, Event, FD_CLOSE));
    CHECK_EVENTS(Socket, FD_CLOSE, 0);
    CHECK(0, WSAEventSelect(Socket, Event, FD_CLOSE));
    CHECK_EVENTS(Socket, 0, 0);
    Disconnect(Socket, Peer);

    Connect(&Socket, &Peer, 0);
    CHECK(0, WSAEventSelect(Socket, Event, FD_READ | FD_CLOSE));
    CHECK(5, Put(Peer, "hello", 0));
    CHECK_EVENTS(Socket, FD_READ, 0);
    EndOf(&Peer, ByReset);
    CHECK_EVENTS(Socket, FD_CLOSE, WSAECONNABORTED);
    CHECK_EVENTS(Socket, 0, 0);
    Disconnect(Socket, Peer);
    CloseHandle(Event);
}

static VOID
WindowMessages(VOID)
{
    HWND Window = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    static const LPARAM Expected[] = { FD_READ, FD_CLOSE };
    SOCKET Socket, Peer;
    ULONG Index, Tries;
    MSG Message;

    Connect(&Socket, &Peer, 0);
    CHECK(0, WSAAsyncSelect(Socket, Window, NOTICE, FD_READ | FD_CLOSE));
    CHECK(5, Put(Peer, "hello", 0));
    CHECK_POLL(Socket, TO_SEND | POLLRDNORM);
    EndOf(&Peer, ByShutdown);
    for (Index = 0; Index < ARRAYSIZE(Expected); Index++)
    {
        for (Tries = 0; Tries < 200 && !PeekMessageW(&Message, Window, NOTICE, NOTICE, PM_REMOVE); Tries++)
            Sleep(10);
        ok(Tries < 200 && Message.lParam == Expected[Index], "message %lu: %#Ix, expected %#Ix\n", Index,
           Tries < 200 ? (size_t)Message.lParam : 0, (size_t)Expected[Index]);
    }
    CHECK(5, Unread(Socket));
    Disconnect(Socket, Peer);
    DestroyWindow(Window);
}

static VOID
WaitingReceives(
    _In_ ENDING Ending)
{
    int Expected = Ending == ByReset ? -WSAECONNRESET : 0;
    WSAOVERLAPPED Overlapped[2];
    CHAR Data[2][16];
    SOCKET Socket, Peer;

    Connect(&Socket, &Peer, 0);
    StartReceive(Socket, &Overlapped[0], Data[0], 10, 0);
    StartReceive(Socket, &Overlapped[1], Data[1], 10, 0);
    EndOf(&Peer, Ending);
    CHECK(Expected, Finish(Socket, &Overlapped[0]));
    CHECK(Expected, Finish(Socket, &Overlapped[1]));
    Disconnect(Socket, Peer);

    /* A whole amount of which only a part came */
    Connect(&Socket, &Peer, 0);
    StartReceive(Socket, &Overlapped[0], Data[0], 10, MSG_WAITALL);
    CHECK(5, Put(Peer, "hello", 0));
    Sleep(100);
    ok(!HasOverlappedIoCompleted(&Overlapped[0]), "the receive did not wait for the whole amount\n");
    EndOf(&Peer, Ending);
    CHECK(5, Finish(Socket, &Overlapped[0]));
    ok(!memcmp(Data[0], "hello", 5), "wrong data\n");
    Disconnect(Socket, Peer);
}

typedef struct
{
    SOCKET Socket;
    CHAR Data[16];
    int Result;
} BLOCKING_RECEIVE;

static DWORD WINAPI
ReceiveWholeAmount(
    _In_ PVOID Parameter)
{
    BLOCKING_RECEIVE *Receive = Parameter;

    Receive->Result = recv(Receive->Socket, Receive->Data, 10, MSG_WAITALL);
    if (Receive->Result < 0)
        Receive->Result = -WSAGetLastError();
    return 0;
}

/* An overlapped receive reports the part that it got, one that its caller waits for reports nothing */
static VOID
CancelledWholeAmount(VOID)
{
    BLOCKING_RECEIVE Receive = { INVALID_SOCKET, "", 0x7777 };
    WSAOVERLAPPED Overlapped;
    SOCKET Socket, Peer;
    CHAR Data[16];
    HANDLE Thread;
    ULONG Round;

    Connect(&Socket, &Peer, 0);
    for (Round = 0; Round < 2; Round++)
    {
        StartReceive(Socket, &Overlapped, Data, 10, MSG_WAITALL);
        CHECK(5, Put(Peer, "hello", 0));
        Sleep(100);
        if (Round)
            ok(CancelIo((HANDLE)Socket), "CancelIo failed with %lu\n", GetLastError());
        else
            ok(CancelIoEx((HANDLE)Socket, &Overlapped), "CancelIoEx failed with %lu\n", GetLastError());
        CHECK(5, Finish(Socket, &Overlapped));
        ok(!memcmp(Data, "hello", 5), "wrong data\n");
        CHECK(3, Put(Peer, "bye", 0));
        CHECK(3, Get(Socket, 10, 0));
    }

    for (Round = 0; Round < 2; Round++)
    {
        Receive.Socket = Socket;
        Thread = CreateThread(NULL, 0, ReceiveWholeAmount, &Receive, 0, NULL);
        ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Round)
            CHECK(5, Put(Peer, "hello", 0));
        Sleep(100);
        ok(CancelIoEx((HANDLE)Socket, NULL), "CancelIoEx failed with %lu\n", GetLastError());
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "still waiting\n");
        CloseHandle(Thread);
        CHECK(Round ? 0 : -WSAEINTR, Receive.Result);
        ok(!memcmp(Receive.Data, Round ? "hello" : "", Round ? 5 : 1), "wrong data\n");
        CHECK(3, Put(Peer, "bye", 0));
        CHECK(3, Get(Socket, 10, 0));
    }
    Disconnect(Socket, Peer);
}

static VOID
EndOfWholeAmount(
    _In_ ENDING Ending)
{
    BLOCKING_RECEIVE Receive = { INVALID_SOCKET, "", 0x7777 };
    SOCKET Peer;
    HANDLE Thread;

    Connect(&Receive.Socket, &Peer, 0);
    Thread = CreateThread(NULL, 0, ReceiveWholeAmount, &Receive, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    CHECK(5, Put(Peer, "hello", 0));
    Sleep(100);
    EndOf(&Peer, Ending);
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "still waiting\n");
    CloseHandle(Thread);
    CHECK(Ending == ByReset ? -WSAECONNRESET : 5, Receive.Result);
    ok(!memcmp(Receive.Data, "hello", 5), "wrong data\n");
    CHECK(Ending == ByReset ? -WSAECONNRESET : 0, Get(Receive.Socket, 10, 0));
    Disconnect(Receive.Socket, Peer);
}

/* Whole amounts of more than the receive buffer holds, and an end behind a full buffer */
static VOID
SmallBuffer(VOID)
{
    static CHAR Sent[20000], Data[20000];
    WSAOVERLAPPED Overlapped, Sending;
    WSABUF Buffer = { sizeof(Sent), Sent };
    SOCKET Socket, Peer;
    ULONG Index;
    int Result;

    for (Index = 0; Index < sizeof(Sent); Index++)
        Sent[Index] = (CHAR)(Index * 7 + Index / 256);

    Connect(&Socket, &Peer, 4096);
    StartReceive(Socket, &Overlapped, Data, sizeof(Data), MSG_WAITALL);
    ZeroMemory(&Sending, sizeof(Sending));
    Sending.hEvent = WSACreateEvent();
    Result = WSASend(Peer, &Buffer, 1, NULL, 0, &Sending, NULL) ? WSAGetLastError() : NO_ERROR;
    ok(Result == NO_ERROR || Result == WSA_IO_PENDING, "WSASend failed with %d\n", Result);
    CHECK(sizeof(Data), Finish(Socket, &Overlapped));
    ok(!memcmp(Data, Sent, sizeof(Data)), "wrong data\n");
    CHECK(sizeof(Sent), Finish(Peer, &Sending));

    CHECK(4096, send(Peer, Sent, 4096, 0));
    EndOf(&Peer, ByClose);
    CHECK_POLL(Socket, ENDED | POLLRDNORM);
    CHECK(4096, recv(Socket, Data, sizeof(Data), MSG_WAITALL));
    ok(!memcmp(Data, Sent, 4096), "wrong data\n");
    CHECK_POLL(Socket, ENDED);
    CHECK(0, Get(Socket, 10, 0));
    Disconnect(Socket, Peer);

    /* More than the buffer holds */
    Connect(&Socket, &Peer, 4096);
    CHECK(12288, send(Peer, Sent, 12288, 0));
    EndOf(&Peer, ByClose);
    CHECK(12288, recv(Socket, Data, sizeof(Data), MSG_WAITALL));
    ok(!memcmp(Data, Sent, 12288), "wrong data\n");
    CHECK_POLL(Socket, ENDED);
    Disconnect(Socket, Peer);
}

/* A local stream whose receive buffer is full keeps every byte */
static VOID
LocalStream(VOID)
{
    static CHAR Sent[20000], Data[20000];
    WSABUF Buffer = { sizeof(Sent), Sent };
    CHAR Folder[MAX_PATH], File[MAX_PATH];
    SOCKET Listener, Socket, Peer;
    int Size = 4096, Result, Got = 0;
    SOCKADDR_UN Name = { AF_UNIX };
    WSAOVERLAPPED Sending;
    ULONG Index;

    Listener = socket(AF_UNIX, SOCK_STREAM, 0);
    if (Listener == INVALID_SOCKET)
    {
        skip("no local stream sockets: %d\n", WSAGetLastError());
        return;
    }
    GetTempPathA(ARRAYSIZE(Folder), Folder);
    GetTempFileNameA(Folder, "end", 0, File);
    DeleteFileA(File);
    lstrcpynA(Name.sun_path, File, ARRAYSIZE(Name.sun_path));
    CHECK(0, bind(Listener, (struct sockaddr *)&Name, sizeof(Name)));
    CHECK(0, listen(Listener, 1));
    Peer = socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(0, connect(Peer, (struct sockaddr *)&Name, sizeof(Name)));
    Socket = accept(Listener, NULL, NULL);
    ok(Socket != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    setsockopt(Socket, SOL_SOCKET, SO_RCVBUF, (PCHAR)&Size, sizeof(Size));

    for (Index = 0; Index < sizeof(Sent); Index++)
        Sent[Index] = (CHAR)(Index * 7 + Index / 256);
    ZeroMemory(&Sending, sizeof(Sending));
    Sending.hEvent = WSACreateEvent();
    Result = WSASend(Peer, &Buffer, 1, NULL, 0, &Sending, NULL) ? WSAGetLastError() : NO_ERROR;
    ok(Result == NO_ERROR || Result == WSA_IO_PENDING, "WSASend failed with %d\n", Result);
    Sleep(100);
    while (Got < (int)sizeof(Data) && (Result = recv(Socket, Data + Got, min(1000, (int)sizeof(Data) - Got), 0)) > 0)
        Got += Result;
    ok(Got == sizeof(Data), "%d bytes, then %d\n", Got, Result);
    ok(!memcmp(Data, Sent, sizeof(Data)), "wrong data\n");
    CHECK(sizeof(Sent), Finish(Peer, &Sending));
    EndOf(&Peer, ByClose);
    CHECK(0, Get(Socket, 10, 0));
    Disconnect(Socket, Listener);
    DeleteFileA(File);
}

static VOID
UrgentData(VOID)
{
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    SOCKET Socket, Peer;

    Connect(&Socket, &Peer, 0);
    CHECK(1, Put(Peer, "X", MSG_OOB));
    CHECK_POLL(Socket, TO_SEND | POLLRDBAND);
    EndOf(&Peer, ByShutdown);
    CHECK_POLL(Socket, ENDED | POLLRDBAND);
    CHECK(1, Get(Socket, 1, MSG_OOB));
    CHECK_POLL(Socket, ENDED);
    CHECK(0, Get(Socket, 1, MSG_OOB));
    Disconnect(Socket, Peer);

    /* The event is recorded for each new byte, and again by the receive that leaves some */
    Connect(&Socket, &Peer, 0);
    CHECK(0, WSAEventSelect(Socket, Event, FD_OOB));
    CHECK(1, Put(Peer, "X", MSG_OOB));
    CHECK_EVENTS(Socket, FD_OOB, 0);
    CHECK(1, Put(Peer, "Y", MSG_OOB));
    CHECK_EVENTS(Socket, FD_OOB, 0);
    CHECK_EVENTS(Socket, 0, 0);
    CHECK(1, Get(Socket, 1, MSG_OOB));
    CHECK_EVENTS(Socket, FD_OOB, 0);
    CHECK(1, Get(Socket, 1, MSG_OOB));
    CHECK_EVENTS(Socket, 0, 0);
    Disconnect(Socket, Peer);

    Connect(&Socket, &Peer, 0);
    CHECK(1, Put(Peer, "X", MSG_OOB));
    CHECK_POLL(Socket, TO_SEND | POLLRDBAND);
    EndOf(&Peer, ByReset);
    CHECK_POLL(Socket, BROKEN);
    CHECK(-WSAECONNRESET, Get(Socket, 1, MSG_OOB));
    Disconnect(Socket, Peer);
    CloseHandle(Event);
}

/* The program gave up receiving before the peer ends */
static VOID
AfterOwnShutdown(
    _In_ ENDING Ending,
    _In_ int How)
{
    WSAOVERLAPPED Overlapped[2];
    SOCKET Socket, Peer;
    CHAR Data[2][16];

    Connect(&Socket, &Peer, 0);
    CHECK(0, shutdown(Socket, How));
    CHECK_POLL(Socket, TO_SEND);
    CHECK(-WSAESHUTDOWN, Get(Socket, 10, 0));
    if (How == SD_RECEIVE)
    {
        CHECK(3, Put(Socket, "bye", 0));
        CHECK(3, Get(Peer, 10, 0));
    }
    EndOf(&Peer, Ending);
    CHECK_POLL(Socket, Ending == ByReset ? BROKEN : ENDED);
    Disconnect(Socket, Peer);

    /* The receives that wait already go on */
    Connect(&Socket, &Peer, 0);
    StartReceive(Socket, &Overlapped[0], Data[0], 5, 0);
    StartReceive(Socket, &Overlapped[1], Data[1], 5, 0);
    CHECK(0, shutdown(Socket, How));
    CHECK(5, Put(Peer, "hello", 0));
    CHECK(5, Finish(Socket, &Overlapped[0]));
    ok(!memcmp(Data[0], "hello", 5), "wrong data\n");
    ok(!HasOverlappedIoCompleted(&Overlapped[1]), "the second receive did not go on\n");
    EndOf(&Peer, Ending);
    CHECK(Ending == ByReset ? -WSAECONNRESET : 0, Finish(Socket, &Overlapped[1]));
    Disconnect(Socket, Peer);
}

static VOID
DatagramsAfterOwnShutdown(VOID)
{
    struct sockaddr_in Name;
    WSAOVERLAPPED Overlapped[2];
    CHAR Data[2][16];
    SOCKET Socket, Peer = socket(AF_INET, SOCK_DGRAM, 0);
    int Length = sizeof(Name);

    Socket = socket(AF_INET, SOCK_DGRAM, 0);
    BindLoopback(Socket, &Name);
    StartReceive(Socket, &Overlapped[0], Data[0], 10, 0);
    StartReceive(Socket, &Overlapped[1], Data[1], 10, 0);
    CHECK(0, shutdown(Socket, SD_RECEIVE));
    CHECK(5, sendto(Peer, "hello", 5, 0, (struct sockaddr *)&Name, Length));
    CHECK(5, Finish(Socket, &Overlapped[0]));
    ok(!HasOverlappedIoCompleted(&Overlapped[1]), "the second receive did not go on\n");
    CHECK(3, sendto(Peer, "bye", 3, 0, (struct sockaddr *)&Name, Length));
    CHECK(3, Finish(Socket, &Overlapped[1]));
    CHECK(-WSAESHUTDOWN, Get(Socket, 10, 0));
    CHECK(5, sendto(Peer, "hello", 5, 0, (struct sockaddr *)&Name, Length));
    CHECK_POLL(Socket, TO_SEND | POLLRDNORM);
    Disconnect(Socket, Peer);
}

START_TEST(PeerEnds)
{
    WSADATA Startup;
    ENDING Ending;

    ok(WSAStartup(MAKEWORD(2, 2), &Startup) == 0, "WSAStartup failed\n");
    EndWithUnreadData(ByShutdown);
    EndWithUnreadData(ByClose);
    ResetWithUnreadData();
    NetworkEvents();
    WindowMessages();
    for (Ending = ByShutdown; Ending <= ByReset; Ending++)
    {
        WaitingReceives(Ending);
        AfterOwnShutdown(Ending, SD_RECEIVE);
        AfterOwnShutdown(Ending, SD_BOTH);
        EndOfWholeAmount(Ending);
    }
    CancelledWholeAmount();
    SmallBuffer();
    LocalStream();
    UrgentData();
    DatagramsAfterOwnShutdown();
    WSACleanup();
}
