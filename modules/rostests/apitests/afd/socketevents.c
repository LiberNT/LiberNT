/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the driver answers to a poll, and which events it tells to a program that has selected some
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <mswsock.h>

#define HEADER FIELD_OFFSET(AFD_POLL_INFO, Handles)
#define CHECK(Expected, Call) \
    do \
    { \
        LONG Seen = (LONG)(Call); \
        ok(Seen == (LONG)(Expected), "%s: %#lx, expected %#lx\n", #Call, Seen, (LONG)(Expected)); \
    } while (0)

typedef union
{
    AFD_POLL_INFO Info;
    UCHAR Bytes[HEADER + 3 * sizeof(AFD_HANDLE)];
} POLL;

typedef struct
{
    POLL Poll;
    IO_STATUS_BLOCK Io;
    HANDLE Event;
    NTSTATUS Returned;
} REQUEST;

static HANDLE Helper;

static HANDLE
OpenHelper(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Afd\\Events");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE Handle = NULL;

    InitializeObjectAttributes(&Attributes, &Name, 0, NULL, NULL);
    CHECK(STATUS_SUCCESS, NtCreateFile(&Handle, SYNCHRONIZE, &Attributes, &Io, NULL, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, 0,
                                       NULL, 0));
    return Handle;
}

static SOCKET
Datagrams(
    _Out_ SOCKADDR_IN *Name)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, 0);
    int Length = sizeof(*Name);

    ZeroMemory(Name, sizeof(*Name));
    Name->sin_family = AF_INET;
    Name->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(0, bind(Socket, (SOCKADDR *)Name, sizeof(*Name)));
    CHECK(0, getsockname(Socket, (SOCKADDR *)Name, &Length));
    return Socket;
}

static VOID
SendTo(
    _In_ SOCKET Socket,
    _In_ const SOCKADDR_IN *Name)
{
    CHECK(1, sendto(Socket, "x", 1, 0, (const SOCKADDR *)Name, sizeof(*Name)));
}

static VOID
Start(
    _Out_ REQUEST *Request,
    _In_ LONGLONG Timeout,
    _In_ BOOLEAN Exclusive,
    _In_ ULONG Count,
    _In_ const SOCKET *Sockets,
    _In_ ULONG Events,
    _In_ ULONG Input,
    _In_ ULONG Output)
{
    PAFD_POLL_INFO Info = &Request->Poll.Info;
    ULONG Index;

    ZeroMemory(Request, sizeof(*Request));
    Info->Timeout.QuadPart = Timeout;
    Info->HandleCount = Count;
    Info->Exclusive = Exclusive;
    for (Index = 0; Index < min(Count, 3); Index++)
    {
        Info->Handles[Index].Handle = Sockets[Index];
        Info->Handles[Index].Events = Events;
        Info->Handles[Index].Status = 0x55;
    }
    Request->Io.Status = STATUS_PENDING;
    Request->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Request->Returned = NtDeviceIoControlFile(Helper, Request->Event, NULL, NULL, &Request->Io, IOCTL_AFD_SELECT, Info, Input, Info,
                                              Output);
}

static NTSTATUS
End(
    _Inout_ REQUEST *Request)
{
    NTSTATUS Status = Request->Returned;

    if (Status == STATUS_PENDING)
        Status = WaitForSingleObject(Request->Event, 3000) == WAIT_OBJECT_0 ? Request->Io.Status : STATUS_PENDING;
    CloseHandle(Request->Event);
    return Status;
}

static NTSTATUS
Poll(
    _Out_ REQUEST *Request,
    _In_ LONGLONG Timeout,
    _In_ ULONG Count,
    _In_ const SOCKET *Sockets,
    _In_ ULONG Events)
{
    ULONG Size = HEADER + Count * sizeof(AFD_HANDLE);

    Start(Request, Timeout, FALSE, Count, Sockets, Events, Size, Size);
    return End(Request);
}

static VOID
Sizes(VOID)
{
    const ULONG One = HEADER + sizeof(AFD_HANDLE);
    SOCKADDR_IN Name;
    SOCKET Socket = Datagrams(&Name), Bad[2] = { Socket, 0x7ffc };
    REQUEST Request;
    HANDLE File;

    Start(&Request, 0, FALSE, 0, NULL, 0, HEADER, HEADER);
    CHECK(STATUS_INVALID_PARAMETER, End(&Request));
    Start(&Request, 0, FALSE, 1, &Socket, AFD_EVENT_SEND, One - 1, One);
    CHECK(STATUS_INVALID_PARAMETER, End(&Request));
    Start(&Request, 0, FALSE, 1, &Socket, AFD_EVENT_SEND, One, One - 1);
    CHECK(STATUS_INVALID_PARAMETER, End(&Request));
    Start(&Request, 0, FALSE, 2, Bad, AFD_EVENT_SEND, One, One);
    CHECK(STATUS_INVALID_PARAMETER, End(&Request));

    CHECK(STATUS_INVALID_HANDLE, Poll(&Request, 0, 2, Bad, AFD_EVENT_SEND));
    Bad[1] = (SOCKET)CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(STATUS_OBJECT_TYPE_MISMATCH, Poll(&Request, 0, 2, Bad, AFD_EVENT_SEND));
    CloseHandle((HANDLE)Bad[1]);
    File = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    Bad[1] = (SOCKET)File;
    CHECK(STATUS_INVALID_HANDLE, Poll(&Request, 0, 2, Bad, AFD_EVENT_SEND));
    CloseHandle(File);
    closesocket(Socket);
}

/* Only the sockets with something to tell are in the answer, from the first place on */
static VOID
Answers(VOID)
{
    SOCKADDR_IN Names[3];
    SOCKET Sockets[3] = { Datagrams(&Names[0]), Datagrams(&Names[1]), Datagrams(&Names[2]) };
    LONGLONG Timeouts[] = { 0, -10000000, MAXLONGLONG };
    PAFD_POLL_INFO Info;
    REQUEST Request;
    ULONG Index;

    CHECK(STATUS_SUCCESS, Poll(&Request, 0, 3, Sockets, AFD_EVENT_RECEIVE));
    CHECK(0, Request.Poll.Info.HandleCount);
    CHECK(HEADER, Request.Io.Information);
    CHECK(STATUS_TIMEOUT, Poll(&Request, -100000, 3, Sockets, AFD_EVENT_RECEIVE));
    CHECK(0, Request.Poll.Info.HandleCount);
    CHECK(HEADER, Request.Io.Information);

    SendTo(Sockets[0], &Names[1]);
    SendTo(Sockets[0], &Names[2]);
    CHECK(STATUS_SUCCESS, Poll(&Request, -10000000, 1, &Sockets[2], AFD_EVENT_RECEIVE));
    for (Index = 0; Index < ARRAYSIZE(Timeouts); Index++)
    {
        CHECK(STATUS_SUCCESS, Poll(&Request, Timeouts[Index], 3, Sockets, AFD_EVENT_RECEIVE | AFD_EVENT_DISCONNECT));
        Info = &Request.Poll.Info;
        CHECK(2, Info->HandleCount);
        CHECK(HEADER + 2 * sizeof(AFD_HANDLE), Request.Io.Information);
        ok(Info->Handles[0].Handle == Sockets[1] && Info->Handles[1].Handle == Sockets[2], "other sockets\n");
        CHECK(AFD_EVENT_RECEIVE, Info->Handles[0].Events);
        CHECK(AFD_EVENT_RECEIVE, Info->Handles[1].Events);
        CHECK(STATUS_SUCCESS, Info->Handles[0].Status);
    }

    Start(&Request, MAXLONGLONG, FALSE, 3, Sockets, AFD_EVENT_OOB_RECEIVE, sizeof(POLL), sizeof(POLL));
    CHECK(STATUS_PENDING, Request.Returned);
    closesocket(Sockets[1]);
    CHECK(STATUS_SUCCESS, End(&Request));
    CHECK(1, Request.Poll.Info.HandleCount);
    CHECK(HEADER + sizeof(AFD_HANDLE), Request.Io.Information);
    ok(Request.Poll.Info.Handles[0].Handle == Sockets[1], "not the closed socket\n");
    CHECK(AFD_EVENT_CLOSE, Request.Poll.Info.Handles[0].Events);
    CHECK(STATUS_SUCCESS, Request.Poll.Info.Handles[0].Status);
    closesocket(Sockets[0]);
    closesocket(Sockets[2]);
}

/* A poll that wants a socket for itself ends the older one that did. It has to wait without a limit */
static VOID
Exclusive(VOID)
{
    const ULONG Size = HEADER + sizeof(AFD_HANDLE);
    REQUEST First, Second;
    SOCKADDR_IN Name;
    SOCKET Socket = Datagrams(&Name);

    Start(&First, MAXLONGLONG, TRUE, 1, &Socket, AFD_EVENT_RECEIVE, Size, Size);
    CHECK(STATUS_PENDING, First.Returned);
    Start(&Second, MAXLONGLONG, TRUE, 1, &Socket, AFD_EVENT_RECEIVE, Size, Size);
    CHECK(STATUS_PENDING, Second.Returned);
    CHECK(WAIT_OBJECT_0, WaitForSingleObject(First.Event, 50));
    CHECK(WAIT_TIMEOUT, WaitForSingleObject(Second.Event, 0));
    SendTo(Socket, &Name);
    CHECK(STATUS_SUCCESS, End(&First));
    CHECK(0, First.Poll.Info.HandleCount);
    CHECK(HEADER, First.Io.Information);
    CHECK(STATUS_SUCCESS, End(&Second));
    CHECK(1, Second.Poll.Info.HandleCount);
    CHECK(Size, Second.Io.Information);

    Start(&First, -10000000, TRUE, 1, &Socket, AFD_EVENT_RECEIVE, Size, Size);
    CHECK(STATUS_INVALID_PARAMETER, End(&First));
    closesocket(Socket);
}

typedef struct
{
    SOCKET Socket;
    HANDLE Started;
} WAITER;

static DWORD WINAPI
WaitForData(
    _In_ PVOID Context)
{
    const ULONG Size = HEADER + sizeof(AFD_HANDLE);
    WAITER *Waiter = Context;
    REQUEST Request;

    Start(&Request, MAXLONGLONG, FALSE, 1, &Waiter->Socket, AFD_EVENT_RECEIVE, Size, Size);
    CHECK(STATUS_PENDING, Request.Returned);
    SetEvent(Waiter->Started);
    CHECK(STATUS_SUCCESS, End(&Request));
    CHECK(1, Request.Poll.Info.HandleCount);
    CHECK(AFD_EVENT_RECEIVE, Request.Poll.Info.Handles[0].Events);
    return 0;
}

/* Threads that wait for the same socket all hear of it */
static VOID
Threads(VOID)
{
    HANDLE Waiting[2];
    SOCKADDR_IN Name;
    WAITER Waiter;
    ULONG Index;

    Waiter.Socket = Datagrams(&Name);
    Waiter.Started = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (Index = 0; Index < ARRAYSIZE(Waiting); Index++)
    {
        Waiting[Index] = CreateThread(NULL, 0, WaitForData, &Waiter, 0, NULL);
        CHECK(WAIT_OBJECT_0, WaitForSingleObject(Waiter.Started, 3000));
    }
    SendTo(Waiter.Socket, &Name);
    CHECK(WAIT_OBJECT_0, WaitForMultipleObjects(ARRAYSIZE(Waiting), Waiting, TRUE, 10000));
    for (Index = 0; Index < ARRAYSIZE(Waiting); Index++)
        CloseHandle(Waiting[Index]);
    CloseHandle(Waiter.Started);
    closesocket(Waiter.Socket);
}

/* The error of a datagram is one for the receive, not for the poll */
static VOID
Unreachable(VOID)
{
    WSANETWORKEVENTS Found = { 0 };
    WSAEVENT Event = WSACreateEvent();
    SOCKADDR_IN Names[2];
    SOCKET Socket = Datagrams(&Names[0]), Gone = Datagrams(&Names[1]);
    REQUEST Request;
    CHAR Data[4];

    CHECK(0, WSAEventSelect(Socket, Event, FD_READ));
    closesocket(Gone);
    SendTo(Socket, &Names[1]);
    CHECK(STATUS_SUCCESS, Poll(&Request, -20000000, 1, &Socket, AFD_EVENT_RECEIVE));
    CHECK(AFD_EVENT_RECEIVE, Request.Poll.Info.Handles[0].Events);
    CHECK(STATUS_SUCCESS, Request.Poll.Info.Handles[0].Status);
    CHECK(0, WSAEnumNetworkEvents(Socket, Event, &Found));
    CHECK(FD_READ, Found.lNetworkEvents);
    CHECK(0, Found.iErrorCode[FD_READ_BIT]);
    CHECK(SOCKET_ERROR, recv(Socket, Data, sizeof(Data), 0));
    CHECK(WSAECONNRESET, WSAGetLastError());
    closesocket(Socket);
    WSACloseEvent(Event);
}

static VOID
Selected(VOID)
{
    WSANETWORKEVENTS Found = { 0 };
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL), Limited = NULL;
    SOCKADDR_IN Name;
    SOCKET Socket = Datagrams(&Name);

    /* The driver only sets the event */
    ok(DuplicateHandle(GetCurrentProcess(), Event, GetCurrentProcess(), &Limited, EVENT_MODIFY_STATE, FALSE, 0), "no handle\n");
    CHECK(0, WSAEventSelect(Socket, Limited, FD_READ));

    /* A call that fails leaves the selection as it is */
    CHECK(SOCKET_ERROR, WSAEventSelect(Socket, (HANDLE)0x7ffc, FD_WRITE));
    CHECK(SOCKET_ERROR, WSAEventSelect(Socket, NULL, FD_WRITE));
    CHECK(WSAEINVAL, WSAGetLastError());
    CHECK(WAIT_TIMEOUT, WaitForSingleObject(Event, 0));
    SendTo(Socket, &Name);
    CHECK(WAIT_OBJECT_0, WaitForSingleObject(Event, 1000));

    CHECK(SOCKET_ERROR, WSAEnumNetworkEvents(Socket, (HANDLE)0x7ffc, &Found));
    CHECK(WAIT_OBJECT_0, WaitForSingleObject(Event, 0));
    CHECK(0, WSAEnumNetworkEvents(Socket, Limited, &Found));
    CHECK(FD_READ, Found.lNetworkEvents);
    CHECK(WAIT_TIMEOUT, WaitForSingleObject(Event, 0));
    CHECK(0, WSAEnumNetworkEvents(Socket, NULL, &Found));
    CHECK(0, Found.lNetworkEvents);

    /* Without a selection there is nothing to tell */
    CHECK(0, WSAEventSelect(Socket, NULL, 0));
    SendTo(Socket, &Name);
    Sleep(50);
    CHECK(0, WSAEnumNetworkEvents(Socket, NULL, &Found));
    CHECK(0, Found.lNetworkEvents);
    CHECK(WAIT_TIMEOUT, WaitForSingleObject(Event, 0));
    CHECK(0, WSAEventSelect(Socket, Event, FD_READ | FD_WRITE));
    CHECK(WAIT_OBJECT_0, WaitForSingleObject(Event, 0));
    closesocket(Socket);
    CloseHandle(Limited);
    CloseHandle(Event);
}

START_TEST(socketevents)
{
    WSADATA Data;

    CHECK(0, WSAStartup(MAKEWORD(2, 2), &Data));
    Helper = OpenHelper();
    if (Helper)
    {
        Sizes();
        Answers();
        Exclusive();
        Threads();
        Unreachable();
        NtClose(Helper);
    }
    Selected();
    WSACleanup();
}
