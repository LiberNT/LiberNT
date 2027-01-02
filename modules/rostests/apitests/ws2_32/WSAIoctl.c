/*
 * PROJECT:     LiberNT api tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Control codes of a socket: its base handle, the loopback hint and the first retransmission
 * COPYRIGHT:   Copyright 2026-2027 LiberNT
 */

#include "ws2_32.h"
#include <mswsock.h>
#include <mstcpip.h>

static void CheckLoopbackFastPath(SOCKET Socket, void *Input, DWORD Size, int Expected, const char *Name)
{
    DWORD Bytes = 0xdeadbeef;
    int Result, Error;

    Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, Input, Size, NULL, 0, &Bytes, NULL, NULL);
    Error = WSAGetLastError();
    ok(Expected ? Result == SOCKET_ERROR && Error == Expected : Result == 0,
       "%s returned %d, error %d, expected %d\n", Name, Result, Error, Expected);
    ok(Bytes == 0, "%s returned %lu bytes\n", Name, Bytes);
}

static void CheckLoopbackCompletion(void)
{
    WSAOVERLAPPED Overlapped = {0};
    LPOVERLAPPED Completed = NULL;
    DWORD Enable = 1, Bytes = 0xdeadbeef;
    ULONG_PTR Key = 0;
    HANDLE Port;
    SOCKET Socket;
    int Result, Error;
    BOOL Dequeued;

    Socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(Socket != INVALID_SOCKET, "WSASocketW failed with %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return;

    Overlapped.hEvent = WSACreateEvent();
    ok(Overlapped.hEvent != WSA_INVALID_EVENT, "WSACreateEvent failed with %d\n", WSAGetLastError());
    if (Overlapped.hEvent != WSA_INVALID_EVENT)
    {
        Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, &Enable, sizeof(Enable), NULL, 0, NULL, &Overlapped, NULL);
        Error = WSAGetLastError();
        ok(Result == SOCKET_ERROR && Error == WSAEFAULT, "Null count returned %d, error %d\n", Result, Error);
        ok(WaitForSingleObject(Overlapped.hEvent, 0) == WAIT_TIMEOUT, "Invalid call signaled the event\n");
        WSAResetEvent(Overlapped.hEvent);
        Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, &Enable, sizeof(Enable), NULL, 0, &Bytes, &Overlapped, NULL);
        ok(!Result && !Bytes, "Event call returned %d, bytes %lu, error %d\n", Result, Bytes, WSAGetLastError());
        ok(WaitForSingleObject(Overlapped.hEvent, 0) == WAIT_OBJECT_0, "Missing event completion\n");
        WSACloseEvent(Overlapped.hEvent);
    }

    Port = CreateIoCompletionPort((HANDLE)Socket, NULL, 0x1234, 0);
    ok(Port != NULL, "CreateIoCompletionPort failed with %lu\n", GetLastError());
    if (Port)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Bytes = 0xdeadbeef;
        Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, &Enable, sizeof(Enable), NULL, 0, &Bytes, &Overlapped, NULL);
        ok(!Result && !Bytes, "Port call returned %d, bytes %lu, error %d\n", Result, Bytes, WSAGetLastError());
        Bytes = 0xdeadbeef;
        Dequeued = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 0);
        ok(Dequeued && !Bytes && Key == 0x1234 && Completed == &Overlapped,
           "Dequeued %d, bytes %lu, key %p, completed %p, expected %p\n", Dequeued, Bytes, (PVOID)Key, Completed, &Overlapped);
        CloseHandle(Port);
    }
    closesocket(Socket);
}

START_TEST(loopback_fast_path)
{
    WSADATA Data;
    SOCKET Listener, Client, Peer, Other;
    SOCKADDR_IN Address = {0};
    int Result, Length = sizeof(Address);
    DWORD Enable[2] = {1, 0}, Disable = 0;
    char Byte = 0;

    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Result, "WSAStartup returned %d\n", Result);
    if (Result)
        return;

    CheckLoopbackCompletion();
    Listener = socket(AF_INET, SOCK_STREAM, 0);
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "Failed to create listener\n");
    ok(Client != INVALID_SOCKET, "Failed to create client\n");
    if (Listener == INVALID_SOCKET || Client == INVALID_SOCKET)
        goto Cleanup;

    CheckLoopbackFastPath(Listener, Enable, sizeof(DWORD), 0, "enable");
    CheckLoopbackFastPath(Listener, &Disable, sizeof(Disable), 0, "disable");
    CheckLoopbackFastPath(Listener, NULL, sizeof(DWORD), WSAEFAULT, "null");
    CheckLoopbackFastPath(Listener, Enable, 0, WSAEFAULT, "empty");
    CheckLoopbackFastPath(Listener, Enable, 1, 0, "one byte");
    CheckLoopbackFastPath(Listener, Enable, sizeof(Enable), 0, "long");

    Other = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Other != INVALID_SOCKET, "UDP socket failed with %d\n", WSAGetLastError());
    if (Other != INVALID_SOCKET)
    {
        CheckLoopbackFastPath(Other, Enable, sizeof(DWORD), WSAEOPNOTSUPP, "UDP");
        closesocket(Other);
    }

    Other = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    if (Other != INVALID_SOCKET)
    {
        CheckLoopbackFastPath(Other, Enable, sizeof(DWORD), 0, "IPv6");
        closesocket(Other);
    }
    else
        skip("IPv6 socket failed with %d\n", WSAGetLastError());

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Result = bind(Listener, (SOCKADDR *)&Address, Length);
    ok(!Result, "bind failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckLoopbackFastPath(Listener, Enable, sizeof(DWORD), 0, "bound");
    Result = listen(Listener, 1);
    ok(!Result, "listen failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckLoopbackFastPath(Listener, Enable, sizeof(DWORD), 0, "listening");
    Result = getsockname(Listener, (SOCKADDR *)&Address, &Length);
    ok(!Result && Address.sin_port, "getsockname returned %d, port %u\n", Result, ntohs(Address.sin_port));
    if (Result || !Address.sin_port)
        goto Cleanup;
    CheckLoopbackFastPath(Client, Enable, sizeof(DWORD), 0, "client");
    Result = connect(Client, (SOCKADDR *)&Address, Length);
    ok(!Result, "connect failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckLoopbackFastPath(Client, Enable, sizeof(DWORD), WSAEOPNOTSUPP, "connected");
    CheckLoopbackFastPath(Client, &Disable, sizeof(Disable), WSAEOPNOTSUPP, "connected disable");
    Peer = accept(Listener, NULL, NULL);
    ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    if (Peer != INVALID_SOCKET)
    {
        CheckLoopbackFastPath(Peer, Enable, sizeof(DWORD), WSAEOPNOTSUPP, "accepted");
        Result = send(Client, "x", 1, 0);
        ok(Result == 1, "send returned %d\n", Result);
        if (Result == 1)
        {
            Result = recv(Peer, &Byte, 1, 0);
            ok(Result == 1 && Byte == 'x', "recv returned %d, byte %d\n", Result, Byte);
        }
        closesocket(Peer);
    }

Cleanup:
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
    WSACleanup();
}

static void CheckBaseHandle(int Family, int Type)
{
    SOCKET Socket, Base = INVALID_SOCKET;
    DWORD Bytes = 0;

    Socket = socket(Family, Type, 0);
    ok(Socket != INVALID_SOCKET, "%d/%d: no socket, error %d\n", Family, Type, WSAGetLastError());
    ok(!WSAIoctl(Socket, SIO_BASE_HANDLE, NULL, 0, &Base, sizeof(Base), &Bytes, NULL, NULL), "%d/%d: error %d\n", Family, Type,
       WSAGetLastError());
    ok(Base == Socket, "%d/%d: got %Ix for %Ix\n", Family, Type, Base, Socket);
    ok(Bytes == sizeof(Base), "%d/%d: got %lu bytes\n", Family, Type, Bytes);
    closesocket(Socket);
}

START_TEST(WSAIoctl)
{
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "Winsock does not start\n");
    CheckBaseHandle(AF_INET, SOCK_STREAM);
    CheckBaseHandle(AF_INET, SOCK_DGRAM);
    CheckBaseHandle(AF_INET6, SOCK_STREAM);
    WSACleanup();
}

static void
CheckInitialRto(SOCKET Socket, PVOID Input, DWORD Size, INT Expected, const char *Name)
{
    DWORD Bytes = 0xdeadbeef;
    INT Result, Error;

    WSASetLastError(0xdeadbeef);
    Result = WSAIoctl(Socket, SIO_TCP_INITIAL_RTO, Input, Size, NULL, 0, &Bytes, NULL, NULL);
    Error = WSAGetLastError();
    ok(Result == (Expected ? SOCKET_ERROR : 0), "%s: result %d, error %d\n", Name, Result, Error);
    ok(Error == Expected, "%s: error %d, expected %d\n", Name, Error, Expected);
    ok(Bytes == 0, "%s: returned %lu bytes\n", Name, Bytes);
}

START_TEST(tcp_initial_rto)
{
    TCP_INITIAL_RTO_PARAMETERS Params[2] = {{1000, 2}};
    const DWORD Size = sizeof(Params[0]);
    SOCKADDR_IN Address = {0};
    INT Length = sizeof(Address);
    SOCKET Client, Listener, Peer, Other;
    WSADATA Data;
    INT Result;

    C_ASSERT(sizeof(TCP_INITIAL_RTO_PARAMETERS) == 4);
    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Result, "WSAStartup failed with %d\n", Result);
    if (Result)
        return;

    Other = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Other != INVALID_SOCKET, "UDP socket failed with %d\n", WSAGetLastError());
    if (Other != INVALID_SOCKET)
    {
        CheckInitialRto(Other, Params, Size, WSAEOPNOTSUPP, "UDP");
        CheckInitialRto(Other, Params, 1, WSAEOPNOTSUPP, "UDP short");
        closesocket(Other);
    }

    Other = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    ok(Other != INVALID_SOCKET, "IPv6 socket failed with %d\n", WSAGetLastError());
    if (Other != INVALID_SOCKET)
    {
        CheckInitialRto(Other, Params, Size, 0, "IPv6");
        closesocket(Other);
    }

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Client != INVALID_SOCKET, "client socket failed with %d\n", WSAGetLastError());
    ok(Listener != INVALID_SOCKET, "listener socket failed with %d\n", WSAGetLastError());
    if (Client == INVALID_SOCKET || Listener == INVALID_SOCKET)
        goto Cleanup;

    CheckInitialRto(Client, NULL, Size, WSAEFAULT, "NULL");
    CheckInitialRto(Client, Params, Size - 1, WSAEFAULT, "short");
    CheckInitialRto(Client, Params, sizeof(Params), 0, "extra bytes");
    Params[0].Rtt = TCP_INITIAL_RTO_UNSPECIFIED_RTT;
    Params[0].MaxSynRetransmissions = TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS;
    CheckInitialRto(Client, Params, Size, 0, "no retries");
    Params[0].Rtt = 1;
    Params[0].MaxSynRetransmissions = TCP_INITIAL_RTO_UNSPECIFIED_MAX_SYN_RETRANSMISSIONS;
    CheckInitialRto(Client, Params, Size, 0, "RTT only");
    Params[0].Rtt = TCP_INITIAL_RTO_DEFAULT_RTT;
    Params[0].MaxSynRetransmissions = TCP_INITIAL_RTO_DEFAULT_MAX_SYN_RETRANSMISSIONS;
    CheckInitialRto(Client, Params, Size, 0, "restore defaults");
    Params[0].Rtt = 1000;
    Params[0].MaxSynRetransmissions = 2;
    CheckInitialRto(Client, Params, Size, 0, "unbound");

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Result = bind(Listener, (SOCKADDR *)&Address, Length);
    ok(!Result, "bind failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckInitialRto(Listener, Params, Size, 0, "bound");
    Result = listen(Listener, 1);
    ok(!Result, "listen failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckInitialRto(Listener, Params, Size, 0, "listening");
    Result = getsockname(Listener, (SOCKADDR *)&Address, &Length);
    ok(!Result && Address.sin_port, "getsockname returned %d, port %u\n", Result, ntohs(Address.sin_port));
    if (Result || !Address.sin_port)
        goto Cleanup;
    Result = connect(Client, (SOCKADDR *)&Address, Length);
    ok(!Result, "connect failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckInitialRto(Client, Params, Size, WSAEINVAL, "connected");
    CheckInitialRto(Client, Params, 1, WSAEINVAL, "connected short");
    Peer = accept(Listener, NULL, NULL);
    ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    if (Peer != INVALID_SOCKET)
    {
        CheckInitialRto(Peer, Params, Size, WSAEINVAL, "accepted");
        closesocket(Peer);
    }

Cleanup:
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
    WSACleanup();
}
