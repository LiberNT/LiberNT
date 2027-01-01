/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WSASendMsg export: which sockets and messages it takes, and what it returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

#define BAD ((PVOID)(ULONG_PTR)0x10)
#define CHECK(Expected, Call) \
    do \
    { \
        int Seen; \
        WSASetLastError(77); \
        Seen = (Call) ? WSAGetLastError() : NO_ERROR; \
        ok(Seen == (Expected), "%s: error %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)
#define SEND(Expected, Socket) CHECK(Expected, WSASendMsg(Socket, &Message, 0, &Bytes, NULL, NULL))
#define NOTHING_CAME(Socket) \
    do \
    { \
        int Count_ = recv(Socket, Data, sizeof(Data), 0), Error_ = WSAGetLastError(); \
        ok(Count_ < 0 && Error_ == WSAEWOULDBLOCK, "%d bytes came, error %d\n", Count_, Error_); \
    } while (0)
#define CAME(Socket, Count) \
    do \
    { \
        fd_set Readable_ = { 1, { Socket } }; \
        struct timeval Limit_ = { 2, 0 }; \
        int Ready_ = select(0, &Readable_, NULL, NULL, &Limit_); \
        int Count_ = recv(Socket, Data, sizeof(Data), 0), Error_ = WSAGetLastError(); \
        ok(Ready_ == 1 && Count_ == (Count), "%d bytes came, error %d\n", Count_, Error_); \
    } while (0)

static struct sockaddr_in Name;
static WSABUF Buffer = { 3, "abc" };
static WSAMSG Message;
static DWORD Bytes;
static CHAR Data[16];
static DWORD RoutineError, RoutineBytes;

static VOID CALLBACK
Routine(DWORD Error, DWORD Count, LPWSAOVERLAPPED Overlapped, DWORD Flags)
{
    RoutineError = Error;
    RoutineBytes = Count;
}

static VOID
SetMessage(
    _In_opt_ PVOID Address,
    _In_ INT Length)
{
    ZeroMemory(&Message, sizeof(Message));
    Message.name = Address;
    Message.namelen = Length;
    Message.lpBuffers = &Buffer;
    Message.dwBufferCount = 1;
}

static VOID
Handles(VOID)
{
    SetMessage(&Name, sizeof(Name));
    SEND(WSAEINVAL, 0);
    SEND(WSAENOTSOCK, INVALID_SOCKET);
    SEND(WSAENOTSOCK, 0x4444);
}

static VOID
Datagrams(
    _In_ SOCKET Receiver,
    _In_ SOCKET Sender)
{
    int Error, Result;

    SetMessage(&Name, sizeof(Name));
    Bytes = 0;
    WSASetLastError(77);
    Result = WSASendMsg(Sender, &Message, 0, &Bytes, NULL, NULL);
    Error = WSAGetLastError();
    ok(Result == 0 && Error == 0 && Bytes == 3, "returned %d, error %d, %lu bytes\n", Result, Error, Bytes);
    CAME(Receiver, 3);
    CHECK(WSAEFAULT, WSASendMsg(Sender, NULL, 0, &Bytes, NULL, NULL));
    CHECK(WSAEFAULT, WSASendMsg(Sender, BAD, 0, &Bytes, NULL, NULL));
    CHECK(WSAEFAULT, WSASendMsg(Sender, &Message, 0, &Bytes, BAD, NULL));
    CHECK(WSAEOPNOTSUPP, WSASendMsg(Sender, &Message, 0x1000, &Bytes, NULL, NULL));

    Message.Control.len = 8;
    SEND(WSAEFAULT, Sender);
    Message.Control.len = 0;
    Message.Control.buf = Data;
    SEND(WSAEFAULT, Sender);
    SetMessage(&Name, 0);
    SEND(WSAEFAULT, Sender);
    SetMessage(NULL, sizeof(Name));
    SEND(WSAEFAULT, Sender);
    SetMessage(&Name, 8);
    SEND(WSAEFAULT, Sender);
    SetMessage(&Name, 200);
    SEND(WSAEFAULT, Sender);
    SetMessage(NULL, 0);
    SEND(WSAEINVAL, Sender);
    NOTHING_CAME(Receiver);

    /* The message is on its way when the missing count is noticed */
    SetMessage(&Name, sizeof(Name));
    CHECK(WSAEFAULT, WSASendMsg(Sender, &Message, 0, NULL, NULL, NULL));
    CAME(Receiver, 3);
}

static VOID
Overlapped(
    _In_ SOCKET Receiver,
    _In_ SOCKET Sender)
{
    WSAOVERLAPPED Request = { 0 };
    DWORD Count = 0, Flags = 0;
    int Result, Error;

    SetMessage(&Name, sizeof(Name));
    Request.hEvent = WSACreateEvent();
    Result = WSASendMsg(Sender, &Message, 0, NULL, &Request, NULL);
    Error = WSAGetLastError();
    ok(Result == 0 || Error == WSA_IO_PENDING, "returned %d, error %d\n", Result, Error);
    ok(WSAWaitForMultipleEvents(1, &Request.hEvent, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0, "the event is not set\n");
    CHECK(NO_ERROR, !WSAGetOverlappedResult(Sender, &Request, &Count, FALSE, &Flags));
    ok(Count == 3, "%lu bytes\n", Count);
    CAME(Receiver, 3);

    RoutineError = RoutineBytes = 77;
    Result = WSASendMsg(Sender, &Message, 0, NULL, &Request, Routine);
    Error = WSAGetLastError();
    ok(Result == 0 || Error == WSA_IO_PENDING, "returned %d, error %d\n", Result, Error);
    ok(SleepEx(5000, TRUE) == WAIT_IO_COMPLETION, "no routine ran\n");
    ok(RoutineError == 0 && RoutineBytes == 3, "error %lu, %lu bytes\n", RoutineError, RoutineBytes);
    CAME(Receiver, 3);
    WSACloseEvent(Request.hEvent);
}

/* Only a socket without a connection sends messages */
static VOID
Streams(VOID)
{
    struct sockaddr_in Address;
    SOCKET Listener = LoopbackListener(&Address), Client = ConnectLoopback(&Address), Server = accept(Listener, NULL, NULL);
    u_long On = 1;

    ioctlsocket(Server, FIONBIO, &On);
    SetMessage(NULL, 0);
    SEND(WSAEINVAL, Client);
    SetMessage(&Address, sizeof(Address));
    SEND(WSAEINVAL, Client);
    SEND(WSAEINVAL, Listener);
    Sleep(50);
    NOTHING_CAME(Server);
    closesocket(Server);
    closesocket(Client);
    closesocket(Listener);
}

/* The code that the export uses succeeds and returns the error of the message */
static VOID
ControlCode(
    _In_ SOCKET Receiver,
    _In_ SOCKET Sender)
{
    WSASENDMSG Request = { &Message, 0x1000, &Bytes, NULL, NULL };
    DWORD Returned = 0;
    int Answer = 77;

    SetMessage(&Name, sizeof(Name));
    CHECK(NO_ERROR, WSAIoctl(Sender, SIO_EXT_SENDMSG, &Request, sizeof(Request), &Answer, sizeof(Answer), &Returned, NULL, NULL));
    ok(Answer == WSAEOPNOTSUPP && Returned == sizeof(Answer), "answer %d, %lu bytes\n", Answer, Returned);
    NOTHING_CAME(Receiver);
    Request.dwFlags = 0;
    CHECK(NO_ERROR, WSAIoctl(Sender, SIO_EXT_SENDMSG, &Request, sizeof(Request), &Answer, sizeof(Answer), &Returned, NULL, NULL));
    ok(Answer == NO_ERROR && Returned == sizeof(Answer), "answer %d, %lu bytes\n", Answer, Returned);
    CAME(Receiver, 3);
    CHECK(WSAEFAULT, WSAIoctl(Sender, SIO_EXT_SENDMSG, NULL, 0, &Answer, sizeof(Answer), &Returned, NULL, NULL));
}

START_TEST(SocketMessages)
{
    SOCKET Receiver, Sender;
    u_long On = 1;
    WSADATA Start;

    SetMessage(NULL, 0);
    SEND(WSANOTINITIALISED, 0);
    SEND(WSANOTINITIALISED, 0x4444);
    ok(WSAStartup(MAKEWORD(2, 2), &Start) == 0, "WSAStartup failed\n");
    Receiver = socket(AF_INET, SOCK_DGRAM, 0);
    Sender = WSASocketW(AF_INET, SOCK_DGRAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED);
    BindLoopback(Receiver, &Name);
    ioctlsocket(Receiver, FIONBIO, &On);

    Handles();
    Datagrams(Receiver, Sender);
    Overlapped(Receiver, Sender);
    Streams();
    ControlCode(Receiver, Sender);

    closesocket(Sender);
    closesocket(Receiver);
    WSACleanup();
}
