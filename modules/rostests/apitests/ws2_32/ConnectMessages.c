/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window messages about a connection: their order and their errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <winuser.h>

static HWND Window;

static BOOL
NextMessage(
    _In_ DWORD Milliseconds,
    _Out_ PINT Event,
    _Out_ PINT Error)
{
    DWORD End = GetTickCount() + Milliseconds;
    MSG Message;

    *Event = *Error = -1;
    while ((INT)(End - GetTickCount()) > 0)
    {
        if (PeekMessageW(&Message, Window, WM_USER, WM_USER, PM_REMOVE))
        {
            *Event = WSAGETSELECTEVENT(Message.lParam);
            *Error = WSAGETSELECTERROR(Message.lParam);
            return TRUE;
        }
        Sleep(10);
    }
    return FALSE;
}

static VOID
Connected(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name), Client = TcpSocket(), Server;
    LINGER Abort = { 1, 0 };
    INT Event, Error;

    ok(!WSAAsyncSelect(Client, Window, WM_USER, FD_CONNECT | FD_WRITE | FD_READ | FD_CLOSE), "error %d\n", WSAGetLastError());
    Error = connect(Client, (struct sockaddr *)&Name, sizeof(Name)) ? WSAGetLastError() : 0;
    ok(Error == WSAEWOULDBLOCK, "connect: error %d\n", Error);
    NextMessage(5000, &Event, &Error);
    ok(Event == FD_CONNECT && !Error, "first message: event %#x, error %d\n", Event, Error);
    NextMessage(5000, &Event, &Error);
    ok(Event == FD_WRITE && !Error, "second message: event %#x, error %d\n", Event, Error);

    /* The peer ends the connection hard */
    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    setsockopt(Server, SOL_SOCKET, SO_LINGER, (char *)&Abort, sizeof(Abort));
    closesocket(Server);
    NextMessage(5000, &Event, &Error);
    ok(Event == FD_CLOSE && Error == WSAECONNABORTED, "third message: event %#x, error %d\n", Event, Error);
    closesocket(Client);
    closesocket(Listener);
}

static VOID
Refused(VOID)
{
    struct sockaddr_in Name;
    SOCKET Closed = TcpSocket(), Client = TcpSocket();
    INT Event, Error;

    /* Bound but not listening: nobody else gets the port */
    BindLoopback(Closed, &Name);
    ok(!WSAAsyncSelect(Client, Window, WM_USER, FD_CONNECT), "error %d\n", WSAGetLastError());
    Error = connect(Client, (struct sockaddr *)&Name, sizeof(Name)) ? WSAGetLastError() : 0;
    ok(Error == WSAEWOULDBLOCK, "connect: error %d\n", Error);
    NextMessage(20000, &Event, &Error);
    ok(Event == FD_CONNECT && Error == WSAECONNREFUSED, "event %#x, error %d\n", Event, Error);
    closesocket(Client);
    closesocket(Closed);
}

START_TEST(ConnectMessages)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed %lu\n", GetLastError());
    if (Window)
    {
        Connected();
        Refused();
        DestroyWindow(Window);
    }
    WSACleanup();
}
