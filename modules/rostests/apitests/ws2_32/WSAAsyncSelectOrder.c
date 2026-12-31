/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the order of the socket messages of WSAAsyncSelect
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <winuser.h>

#define ALL_EVENTS (FD_READ | FD_WRITE | FD_OOB | FD_CONNECT | FD_CLOSE)
#define ROUNDS 20

static struct
{
    WORD Event;
    WORD Error;
} Messages[32];
static ULONG MessageCount;
static UINT SocketMessage = WM_USER;

static VOID Collect(HWND Window, SOCKET Socket, WORD LastEvent, DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    do
    {
        while (PeekMessageW(&Msg, Window, SocketMessage, SocketMessage, PM_REMOVE))
        {
            if (Msg.wParam != Socket || MessageCount == _countof(Messages))
                continue;
            Messages[MessageCount].Event = WSAGETSELECTEVENT(Msg.lParam);
            Messages[MessageCount].Error = WSAGETSELECTERROR(Msg.lParam);
            MessageCount++;
            if (LastEvent && Messages[MessageCount - 1].Event == LastEvent)
                return;
        }
        Sleep(1);
    } while (GetTickCount() - Start < Milliseconds);
}

static PCSTR Describe(VOID)
{
    static CHAR Text[512];
    ULONG i;

    Text[0] = 0;
    for (i = 0; i < MessageCount; i++)
        sprintf(Text + strlen(Text), "%x/%u ", Messages[i].Event, Messages[i].Error);
    return Text;
}

static SOCKET Listen(struct sockaddr_in *Address)
{
    SOCKET Listener = socket(AF_INET, SOCK_STREAM, 0);
    int Length = sizeof(*Address);

    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)Address, sizeof(*Address)) == 0, "bind: %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)Address, &Length) == 0, "getsockname: %d\n", WSAGetLastError());
    return Listener;
}

static BOOL WaitReadable(SOCKET Socket)
{
    struct timeval Timeout = { 5, 0 };
    fd_set Sockets;

    FD_ZERO(&Sockets);
    FD_SET(Socket, &Sockets);
    return select(0, &Sockets, NULL, NULL, &Timeout) == 1;
}

static VOID TestConnect(HWND Window, BOOL SendAndClose)
{
    ULONG Round, WrongFirst = 0, WrongSecond = 0, WrongError = 0, Early = 0, Incomplete = 0, WrongData = 0;
    CHAR First[512] = "", Buffer[8];
    struct sockaddr_in Address;
    SOCKET Listener, Client, Server;

    Listener = Listen(&Address);
    ok(listen(Listener, 5) == 0, "listen: %d\n", WSAGetLastError());
    for (Round = 0; Round < ROUNDS; Round++)
    {
        MessageCount = 0;
        Client = socket(AF_INET, SOCK_STREAM, 0);
        if (WSAAsyncSelect(Client, Window, ++SocketMessage, ALL_EVENTS) != 0)
        {
            ok(FALSE, "WSAAsyncSelect: %d\n", WSAGetLastError());
            closesocket(Client);
            break;
        }
        Collect(Window, Client, 0, 20);
        Early += MessageCount;
        MessageCount = 0;
        if (connect(Client, (struct sockaddr *)&Address, sizeof(Address)) != 0 && WSAGetLastError() != WSAEWOULDBLOCK)
        {
            ok(FALSE, "connect: %d\n", WSAGetLastError());
            closesocket(Client);
            break;
        }
        Server = WaitReadable(Listener) ? accept(Listener, NULL, NULL) : INVALID_SOCKET;
        if (Server == INVALID_SOCKET)
        {
            ok(FALSE, "No connection: %d\n", WSAGetLastError());
            closesocket(Client);
            break;
        }
        if (SendAndClose)
        {
            if (send(Server, "test", 4, 0) != 4)
                ok(FALSE, "send: %d\n", WSAGetLastError());
            closesocket(Server);
            if (!WaitReadable(Client))
                ok(FALSE, "The data does not arrive\n");
        }
        Collect(Window, Client, SendAndClose ? FD_READ : FD_WRITE, 2000);
        if (MessageCount < 2 || Messages[MessageCount - 1].Event != (SendAndClose ? FD_READ : FD_WRITE))
            Incomplete++;
        if (SendAndClose && (recv(Client, Buffer, sizeof(Buffer), 0) != 4 || memcmp(Buffer, "test", 4)))
            WrongData++;
        if (MessageCount < 1 || Messages[0].Event != FD_CONNECT)
            WrongFirst++;
        if (!SendAndClose && (MessageCount < 2 || Messages[1].Event != FD_WRITE))
            WrongSecond++;
        if (MessageCount < 1 || Messages[0].Error != 0)
            WrongError++;
        if (!First[0] || (MessageCount && Messages[0].Event != FD_CONNECT))
            strcpy(First, Describe());
        closesocket(Client);
        if (!SendAndClose)
            closesocket(Server);
    }
    trace("Messages: %s\n", First);
    ok(Early == 0, "%lu messages before connect\n", Early);
    ok(Incomplete == 0, "%lu of %u connections without the last message\n", Incomplete, ROUNDS);
    ok(WrongData == 0, "%lu of %u connections with wrong data\n", WrongData, ROUNDS);
    ok(WrongFirst == 0, "%lu of %u connections do not start with FD_CONNECT\n", WrongFirst, ROUNDS);
    ok(WrongSecond == 0, "%lu of %u connections do not go on with FD_WRITE\n", WrongSecond, ROUNDS);
    ok(WrongError == 0, "%lu of %u connections start with an error\n", WrongError, ROUNDS);
    closesocket(Listener);
}

static VOID TestRefused(HWND Window)
{
    struct sockaddr_in Address;
    SOCKET Closed, Client;

    Closed = Listen(&Address);
    closesocket(Closed);

    MessageCount = 0;
    Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(WSAAsyncSelect(Client, Window, ++SocketMessage, ALL_EVENTS) == 0, "WSAAsyncSelect: %d\n", WSAGetLastError());
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAEWOULDBLOCK, "connect: %d\n", WSAGetLastError());
    Collect(Window, Client, FD_CONNECT, 10000);
    Collect(Window, Client, 0, 200);
    trace("Messages: %s\n", Describe());
    ok(MessageCount == 1, "%lu messages\n", MessageCount);
    ok(Messages[0].Event == FD_CONNECT, "The event is %x\n", Messages[0].Event);
    ok(Messages[0].Error == WSAECONNREFUSED, "The error is %u\n", Messages[0].Error);
    closesocket(Client);
}

static VOID TestReset(HWND Window)
{
    struct linger Linger = { 1, 0 };
    struct sockaddr_in Address;
    SOCKET Listener, Client, Server;

    Listener = Listen(&Address);
    ok(listen(Listener, 5) == 0, "listen: %d\n", WSAGetLastError());
    MessageCount = 0;
    Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(WSAAsyncSelect(Client, Window, ++SocketMessage, ALL_EVENTS) == 0, "WSAAsyncSelect: %d\n", WSAGetLastError());
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == 0 || WSAGetLastError() == WSAEWOULDBLOCK,
       "connect: %d\n", WSAGetLastError());
    Server = WaitReadable(Listener) ? accept(Listener, NULL, NULL) : INVALID_SOCKET;
    ok(Server != INVALID_SOCKET, "No connection: %d\n", WSAGetLastError());
    if (Server == INVALID_SOCKET)
    {
        closesocket(Client);
        closesocket(Listener);
        return;
    }
    Collect(Window, Client, FD_WRITE, 2000);
    ok(MessageCount == 2 && Messages[0].Event == FD_CONNECT && Messages[0].Error == 0 &&
       Messages[1].Event == FD_WRITE && Messages[1].Error == 0,
       "Not connected, the messages are %s\n", Describe());
    MessageCount = 0;
    ok(setsockopt(Server, SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger)) == 0, "setsockopt: %d\n", WSAGetLastError());
    closesocket(Server);
    Collect(Window, Client, FD_CLOSE, 2000);
    trace("Messages: %s\n", Describe());
    ok(MessageCount != 0 && Messages[MessageCount - 1].Event == FD_CLOSE, "No FD_CLOSE\n");
    ok(MessageCount != 0 && Messages[MessageCount - 1].Error == WSAECONNABORTED, "The error is not WSAECONNABORTED\n");
    closesocket(Client);
    closesocket(Listener);
}

START_TEST(WSAAsyncSelectOrder)
{
    WSADATA Data;
    HWND Window;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Window = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW: %lu\n", GetLastError());

    TestConnect(Window, FALSE);
    TestConnect(Window, TRUE);
    TestRefused(Window);
    TestReset(Window);

    DestroyWindow(Window);
    WSACleanup();
}
