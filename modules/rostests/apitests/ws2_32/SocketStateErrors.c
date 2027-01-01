/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Error codes of socket calls in the wrong state or with a wrong address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

static VOID
Listening(VOID)
{
    struct sockaddr_in Name, Other;
    SOCKET Listener = LoopbackListener(&Name), Client = ConnectLoopback(&Name), Unbound = TcpSocket();
    SOCKET Datagram = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int Error;

    Error = listen(Listener, 5) ? WSAGetLastError() : 0;
    ok(!Error, "Listening twice: error %d\n", Error);
    Error = listen(Client, 5) ? WSAGetLastError() : 0;
    ok(Error == WSAEISCONN, "Connected socket: error %d\n", Error);
    Error = listen(Unbound, 5) ? WSAGetLastError() : 0;
    ok(Error == WSAEINVAL, "Unbound socket: error %d\n", Error);
    BindLoopback(Datagram, &Other);
    Error = listen(Datagram, 5) ? WSAGetLastError() : 0;
    ok(Error == WSAEOPNOTSUPP, "Datagram socket: error %d\n", Error);
    closesocket(Datagram);
    closesocket(Unbound);
    closesocket(Client);
    closesocket(Listener);
}

static VOID
ShuttingDown(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name), Client = ConnectLoopback(&Name), Unconnected = TcpSocket();
    int Error;

    Error = shutdown(Unconnected, 7) ? WSAGetLastError() : 0;
    ok(Error == WSAENOTCONN, "Unconnected socket: error %d\n", Error);
    Error = shutdown(Client, 7) ? WSAGetLastError() : 0;
    ok(Error == WSAEINVAL, "Connected socket: error %d\n", Error);
    Error = setsockopt(Unconnected, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0) ? WSAGetLastError() : 0;
    ok(Error == WSAENOTCONN, "The context of an unconnected socket: error %d\n", Error);
    closesocket(Unconnected);
    closesocket(Client);
    closesocket(Listener);
}

static VOID
Names(VOID)
{
    struct sockaddr_in Name;
    SOCKADDR_STORAGE Long = { 0 };
    SOCKET Listener = LoopbackListener(&Name), Socket = TcpSocket();
    int Error, Length = sizeof(Long);

    Error = getsockname(Socket, (struct sockaddr *)&Long, &Length) ? WSAGetLastError() : 0;
    ok(Error == WSAEINVAL, "Name of an unbound socket: error %d\n", Error);
    Error = getsockname(Listener, (struct sockaddr *)0x10, &Length) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "Name into a bad pointer: error %d\n", Error);

    Error = connect(Socket, (struct sockaddr *)&Name, sizeof(Name) - 1) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "Connect to a short name: error %d\n", Error);
    Long.ss_family = AF_INET6;
    Error = connect(Socket, (struct sockaddr *)&Long, sizeof(SOCKADDR_IN6)) ? WSAGetLastError() : 0;
    ok(Error == WSAEAFNOSUPPORT, "Connect to another family: error %d\n", Error);

    /* What follows the name is not looked at */
    ZeroMemory(&Long, sizeof(Long));
    ((struct sockaddr_in *)&Long)->sin_family = AF_INET;
    ((struct sockaddr_in *)&Long)->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Error = bind(Socket, (struct sockaddr *)&Long, sizeof(Long)) ? WSAGetLastError() : 0;
    ok(!Error, "Bind to a long name: error %d\n", Error);
    CopyMemory(&Long, &Name, sizeof(Name));
    Error = connect(Socket, (struct sockaddr *)&Long, sizeof(Long)) ? WSAGetLastError() : 0;
    ok(!Error, "Connect to a long name: error %d\n", Error);
    Error = connect(Socket, (struct sockaddr *)&Name, sizeof(Name)) ? WSAGetLastError() : 0;
    ok(Error == WSAEISCONN, "Connect twice: error %d\n", Error);
    closesocket(Socket);
    closesocket(Listener);
}

static VOID
ExtendedConnect(VOID)
{
    struct sockaddr_in Name, Own;
    SOCKET Listener = LoopbackListener(&Name), Client = ConnectLoopback(&Name), Socket = TcpSocket();
    SOCKET Datagram = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    GUID Id = WSAID_CONNECTEX;
    OVERLAPPED Overlapped = { 0 };
    LPFN_CONNECTEX ConnectExFunction;
    ULONG_PTR Key = 0;
    LPOVERLAPPED Packet = NULL;
    HANDLE Port;
    DWORD Bytes;
    int Error;

    ok(!WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), &ConnectExFunction, sizeof(ConnectExFunction), &Bytes,
                 NULL, NULL), "no ConnectEx: %d\n", WSAGetLastError());
    Error = ConnectExFunction(Client, (struct sockaddr *)&Name, sizeof(Name), NULL, 0, NULL, &Overlapped) ? 0 : WSAGetLastError();
    ok(Error == WSAEISCONN, "Connected socket: error %d\n", Error);
    BindLoopback(Datagram, &Own);
    Error = ConnectExFunction(Datagram, (struct sockaddr *)&Name, sizeof(Name), NULL, 0, NULL, &Overlapped) ? 0 : WSAGetLastError();
    ok(Error == WSAEINVAL, "Datagram socket: error %d\n", Error);

    /* The event does not keep the packet from the port */
    BindLoopback(Socket, &Own);
    Port = CreateIoCompletionPort((HANDLE)Socket, NULL, 5, 0);
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Error = ConnectExFunction(Socket, (struct sockaddr *)&Name, sizeof(Name), NULL, 0, NULL, &Overlapped) ? 0 : WSAGetLastError();
    ok(!Error || Error == WSA_IO_PENDING, "Bound socket: error %d\n", Error);
    ok(GetQueuedCompletionStatus(Port, &Bytes, &Key, &Packet, 5000), "no packet: %lu\n", GetLastError());
    ok(Packet == &Overlapped && Key == 5, "packet %p, key %Iu\n", Packet, (size_t)Key);
    ok(WaitForSingleObject(Overlapped.hEvent, 0) == WAIT_OBJECT_0, "the event is not set\n");
    CloseHandle(Overlapped.hEvent);
    CloseHandle(Port);
    closesocket(Datagram);
    closesocket(Socket);
    closesocket(Client);
    closesocket(Listener);
}

START_TEST(SocketStateErrors)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listening();
    ShuttingDown();
    Names();
    ExtendedConnect();
    WSACleanup();
}
