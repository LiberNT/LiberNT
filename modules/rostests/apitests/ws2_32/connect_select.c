/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests nonblocking connect completion through select
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include "ws2_32.h"
#include <mswsock.h>

#define CLIENT_COUNT 16
#define TEST_ROUNDS 32
#define SELECT_TIMEOUT_SECONDS 5

static BOOL
SendProbe(
    _In_ SOCKET Socket,
    _In_ ULONG Round,
    _In_ ULONG Index)
{
    const char Probe = 'C';
    int Result;

    Result = send(Socket, &Probe, sizeof(Probe), 0);
    if (Result != sizeof(Probe))
    {
        ok(FALSE,
           "round %lu client %lu: send returned %d, error %d\n",
           Round,
           Index,
           Result,
           WSAGetLastError());
        return FALSE;
    }

    return TRUE;
}

static BOOL
DrainServerConnections(
    _In_ SOCKET ListenSocket,
    _In_ ULONG Round)
{
    ULONG Accepted;

    for (Accepted = 0; Accepted < CLIENT_COUNT; ++Accepted)
    {
        struct timeval Timeout;
        fd_set ReadSet;
        SOCKET AcceptedSocket;
        char Probe;
        int Result;

        FD_ZERO(&ReadSet);
        FD_SET(ListenSocket, &ReadSet);
        Timeout.tv_sec = SELECT_TIMEOUT_SECONDS;
        Timeout.tv_usec = 0;

        Result = select(0, &ReadSet, NULL, NULL, &Timeout);
        if (Result != 1 || !FD_ISSET(ListenSocket, &ReadSet))
        {
            ok(FALSE,
               "round %lu: listener select returned %d after %lu accepts, error %d\n",
               Round,
               Result,
               Accepted,
               WSAGetLastError());
            return FALSE;
        }

        AcceptedSocket = accept(ListenSocket, NULL, NULL);
        if (AcceptedSocket == INVALID_SOCKET)
        {
            ok(FALSE,
               "round %lu: accept %lu failed with %d\n",
               Round,
               Accepted,
               WSAGetLastError());
            return FALSE;
        }

        FD_ZERO(&ReadSet);
        FD_SET(AcceptedSocket, &ReadSet);
        Timeout.tv_sec = SELECT_TIMEOUT_SECONDS;
        Timeout.tv_usec = 0;

        Result = select(0, &ReadSet, NULL, NULL, &Timeout);
        if (Result != 1 || !FD_ISSET(AcceptedSocket, &ReadSet))
        {
            ok(FALSE,
               "round %lu: accepted socket %lu did not become readable, result %d error %d\n",
               Round,
               Accepted,
               Result,
               WSAGetLastError());
            closesocket(AcceptedSocket);
            return FALSE;
        }

        Result = recv(AcceptedSocket, &Probe, sizeof(Probe), 0);
        ok(Result == sizeof(Probe) && Probe == 'C',
           "round %lu: recv %lu returned %d byte %#x, error %d\n",
           Round,
           Accepted,
           Result,
           Result == sizeof(Probe) ? (UCHAR)Probe : 0,
           WSAGetLastError());
        closesocket(AcceptedSocket);

        if (Result != sizeof(Probe) || Probe != 'C')
            return FALSE;
    }

    return TRUE;
}

static void
CheckSelect(
    _In_ SOCKET Socket,
    _In_ int Error)
{
    struct timeval Now = { 0, 0 };
    fd_set WriteSet = { 0 }, ExceptSet = { 0 };
    int Result, SocketError = -1, Length = sizeof(SocketError);

    FD_ZERO(&WriteSet);
    FD_ZERO(&ExceptSet);
    FD_SET(Socket, &WriteSet);
    FD_SET(Socket, &ExceptSet);
    Result = select(0, NULL, &WriteSet, &ExceptSet, &Now);
    ok(Result == 1, "select returned %d, error %d\n", Result, WSAGetLastError());
    ok(!FD_ISSET(Socket, &WriteSet) == !!Error, "unexpected write state\n");
    ok(!FD_ISSET(Socket, &ExceptSet) == !Error, "unexpected except state\n");
    ok(!getsockopt(Socket, SOL_SOCKET, SO_ERROR, (char *)&SocketError, &Length),
       "SO_ERROR query failed with %d\n", WSAGetLastError());
    ok(SocketError == Error, "SO_ERROR is %d\n", SocketError);
}

static void
TestBlockingAgain(
    _In_ const struct sockaddr_in *Address,
    _In_ int ExpectedError,
    _In_ BOOL CheckFirst)
{
    struct timeval Now = { 0, 0 };
    u_long NonBlocking = 0;
    fd_set WriteSet, ExceptSet;
    WSAEVENT Connected;
    SOCKET Client;
    int Result;

    winetest_push_context("expected error %d, check first %d", ExpectedError, CheckFirst);
    Connected = WSACreateEvent();
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Connected != WSA_INVALID_EVENT && Client != INVALID_SOCKET, "setup failed with %d\n", WSAGetLastError());

    FD_ZERO(&WriteSet);
    FD_ZERO(&ExceptSet);
    FD_SET(Client, &WriteSet);
    FD_SET(Client, &ExceptSet);
    Result = select(0, NULL, &WriteSet, &ExceptSet, &Now);
    ok(Result == 0, "select of a new socket returned %d, error %d\n", Result, WSAGetLastError());

    ok(!WSAEventSelect(Client, Connected, FD_CONNECT), "WSAEventSelect failed with %d\n", WSAGetLastError());
    Result = connect(Client, (const struct sockaddr *)Address, sizeof(*Address));
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK, "connect returned %d, error %d\n",
       Result, WSAGetLastError());
    WaitForSingleObject(Connected, INFINITE);
    if (CheckFirst)
        CheckSelect(Client, ExpectedError);

    ok(!WSAEventSelect(Client, NULL, 0), "WSAEventSelect failed with %d\n", WSAGetLastError());
    ok(!ioctlsocket(Client, FIONBIO, &NonBlocking), "FIONBIO failed with %d\n", WSAGetLastError());
    winetest_push_context("blocking again");
    CheckSelect(Client, ExpectedError);
    winetest_pop_context();

    closesocket(Client);
    WSACloseEvent(Connected);
    winetest_pop_context();
}

static void
TestBlockingRefused(
    _In_ const struct sockaddr_in *Address)
{
    struct timeval Now = { 0, 0 };
    fd_set WriteSet, ExceptSet;
    SOCKET Client;
    int Result, Error = -1, Length = sizeof(Error);
    u_long NonBlocking = 1;

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Result = connect(Client, (const struct sockaddr *)Address, sizeof(*Address));
    ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAECONNREFUSED, "connect returned %d, error %d\n",
       Result, WSAGetLastError());
    FD_ZERO(&WriteSet);
    FD_ZERO(&ExceptSet);
    FD_SET(Client, &WriteSet);
    FD_SET(Client, &ExceptSet);
    Result = select(0, NULL, &WriteSet, &ExceptSet, &Now);
    ok(Result == 1 && FD_ISSET(Client, &ExceptSet), "select returned %d, write %d, except %d\n", Result,
       FD_ISSET(Client, &WriteSet), FD_ISSET(Client, &ExceptSet));
    Result = getsockopt(Client, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length);
    ok(Result == 0 && Error == NO_ERROR, "getsockopt returned %d, SO_ERROR %d\n", Result, Error);
    ok(!ioctlsocket(Client, FIONBIO, &NonBlocking), "FIONBIO failed with %d\n", WSAGetLastError());
    Result = getsockopt(Client, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length);
    ok(Result == 0 && Error == NO_ERROR, "non-blocking: getsockopt returned %d, SO_ERROR %d\n", Result, Error);
    closesocket(Client);
}

static void
TestConnectExRefused(
    _In_ const struct sockaddr_in *Address,
    _In_ u_long NonBlocking)
{
    GUID ConnectExGuid = WSAID_CONNECTEX;
    struct sockaddr_in Local = { AF_INET };
    struct timeval Now = { 0, 0 };
    LPFN_CONNECTEX ConnectExFunction;
    WSAOVERLAPPED Overlapped = { 0 };
    int Result, Error, Length, Round;
    fd_set ExceptSet;
    DWORD Bytes, Flags;
    SOCKET Client;

    winetest_push_context("ConnectEx, non-blocking %lu", NonBlocking);
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Client, (const struct sockaddr *)&Local, sizeof(Local)), "bind failed with %d\n", WSAGetLastError());
    ok(!ioctlsocket(Client, FIONBIO, &NonBlocking), "FIONBIO failed with %d\n", WSAGetLastError());
    Result = WSAIoctl(Client, SIO_GET_EXTENSION_FUNCTION_POINTER, &ConnectExGuid, sizeof(ConnectExGuid),
                      &ConnectExFunction, sizeof(ConnectExFunction), &Bytes, NULL, NULL);
    ok(!Result, "WSAIoctl failed with %d\n", WSAGetLastError());
    Overlapped.hEvent = WSACreateEvent();
    if (!Result)
    {
        Result = ConnectExFunction(Client, (const struct sockaddr *)Address, sizeof(*Address), NULL, 0, NULL,
                                   &Overlapped);
        ok(!Result && WSAGetLastError() == WSA_IO_PENDING, "ConnectEx returned %d, error %d\n", Result,
           WSAGetLastError());
        Result = WSAGetOverlappedResult(Client, &Overlapped, &Bytes, TRUE, &Flags);
        ok(!Result && WSAGetLastError() == WSAECONNREFUSED, "the result is %d, error %d\n", Result, WSAGetLastError());
        for (Round = 0; Round < 2; Round++)
        {
            Error = -1;
            Length = sizeof(Error);
            Result = getsockopt(Client, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length);
            ok(Result == 0 && Error == NO_ERROR, "round %d: getsockopt returned %d, SO_ERROR %d\n", Round, Result, Error);
            FD_ZERO(&ExceptSet);
            FD_SET(Client, &ExceptSet);
            Result = select(0, NULL, NULL, &ExceptSet, &Now);
            ok(Result == 1, "round %d: select returned %d\n", Round, Result);
        }
    }
    WSACloseEvent(Overlapped.hEvent);
    closesocket(Client);
    winetest_pop_context();
}

START_TEST(connect_select)
{
    WSADATA WsaData;
    struct sockaddr_in ServerAddress;
    SOCKET ListenSocket = INVALID_SOCKET;
    SOCKET Clients[CLIENT_COUNT];
    BOOL Pending[CLIENT_COUNT];
    ULONG TotalPending = 0;
    ULONG Round;
    BOOL ContinueTesting = TRUE;
    int AddressLength;
    int Result;

    Result = WSAStartup(MAKEWORD(2, 2), &WsaData);
    if (Result != 0)
    {
        skip("WSAStartup failed with %d\n", Result);
        return;
    }

    ListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ListenSocket == INVALID_SOCKET)
    {
        skip("listener socket creation failed with %d\n", WSAGetLastError());
        WSACleanup();
        return;
    }

    ZeroMemory(&ServerAddress, sizeof(ServerAddress));
    ServerAddress.sin_family = AF_INET;
    ServerAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ServerAddress.sin_port = 0;

    Result = bind(ListenSocket,
                  (const struct sockaddr *)&ServerAddress,
                  sizeof(ServerAddress));
    if (Result == SOCKET_ERROR)
    {
        skip("listener bind failed with %d\n", WSAGetLastError());
        goto Cleanup;
    }

    AddressLength = sizeof(ServerAddress);
    Result = getsockname(ListenSocket,
                         (struct sockaddr *)&ServerAddress,
                         &AddressLength);
    if (Result == SOCKET_ERROR)
    {
        skip("listener getsockname failed with %d\n", WSAGetLastError());
        goto Cleanup;
    }

    TestBlockingAgain(&ServerAddress, WSAECONNREFUSED, TRUE);
    TestBlockingAgain(&ServerAddress, WSAECONNREFUSED, FALSE);
    TestBlockingRefused(&ServerAddress);
    TestConnectExRefused(&ServerAddress, 0);
    TestConnectExRefused(&ServerAddress, 1);

    Result = listen(ListenSocket, SOMAXCONN);
    if (Result == SOCKET_ERROR)
    {
        skip("listener listen failed with %d\n", WSAGetLastError());
        goto Cleanup;
    }

    TestBlockingAgain(&ServerAddress, NO_ERROR, TRUE);
    closesocket(accept(ListenSocket, NULL, NULL));
    TestBlockingAgain(&ServerAddress, NO_ERROR, FALSE);
    closesocket(accept(ListenSocket, NULL, NULL));

    for (Round = 0; Round < TEST_ROUNDS; ++Round)
    {
        ULONG Index;
        ULONG PendingCount = 0;
        ULONG SentCount = 0;
        u_long NonBlocking = 1;

        for (Index = 0; Index < CLIENT_COUNT; ++Index)
        {
            Clients[Index] = INVALID_SOCKET;
            Pending[Index] = FALSE;
        }

        for (Index = 0; Index < CLIENT_COUNT; ++Index)
        {
            int Error;

            Clients[Index] = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (Clients[Index] == INVALID_SOCKET)
            {
                ok(FALSE,
                   "round %lu client %lu: socket failed with %d\n",
                   Round,
                   Index,
                   WSAGetLastError());
                break;
            }

            Result = ioctlsocket(Clients[Index], FIONBIO, &NonBlocking);
            if (Result == SOCKET_ERROR)
            {
                ok(FALSE,
                   "round %lu client %lu: FIONBIO failed with %d\n",
                   Round,
                   Index,
                   WSAGetLastError());
                break;
            }

            Result = connect(Clients[Index],
                             (const struct sockaddr *)&ServerAddress,
                             sizeof(ServerAddress));
            if (Result == 0)
            {
                if (SendProbe(Clients[Index], Round, Index))
                    ++SentCount;
                continue;
            }

            Error = WSAGetLastError();
            if (Error != WSAEWOULDBLOCK)
            {
                ok(FALSE,
                   "round %lu client %lu: connect failed with %d\n",
                   Round,
                   Index,
                   Error);
                break;
            }

            Pending[Index] = TRUE;
            ++PendingCount;
            ++TotalPending;
        }

        while (PendingCount != 0)
        {
            struct timeval Timeout;
            fd_set WriteSet;
            fd_set ExceptSet;

            FD_ZERO(&WriteSet);
            FD_ZERO(&ExceptSet);
            for (Index = 0; Index < CLIENT_COUNT; ++Index)
            {
                if (Pending[Index])
                {
                    FD_SET(Clients[Index], &WriteSet);
                    FD_SET(Clients[Index], &ExceptSet);
                }
            }

            Timeout.tv_sec = SELECT_TIMEOUT_SECONDS;
            Timeout.tv_usec = 0;
            Result = select(0, NULL, &WriteSet, &ExceptSet, &Timeout);
            if (Result == SOCKET_ERROR)
            {
                ok(FALSE,
                   "round %lu: connect select failed with %d (%lu pending)\n",
                   Round,
                   WSAGetLastError(),
                   PendingCount);
                break;
            }
            if (Result == 0)
            {
                ok(FALSE,
                   "round %lu: connect select timed out with %lu pending\n",
                   Round,
                   PendingCount);
                break;
            }

            for (Index = 0; Index < CLIENT_COUNT; ++Index)
            {
                int SocketError = 0;
                int SocketErrorLength = sizeof(SocketError);
                BOOL Writable;
                BOOL Exceptional;

                Writable = FD_ISSET(Clients[Index], &WriteSet) != 0;
                Exceptional = FD_ISSET(Clients[Index], &ExceptSet) != 0;

                if (!Pending[Index] || (!Writable && !Exceptional))
                {
                    continue;
                }

                Result = getsockopt(Clients[Index],
                                    SOL_SOCKET,
                                    SO_ERROR,
                                    (char *)&SocketError,
                                    &SocketErrorLength);
                ok(Result == 0,
                   "round %lu client %lu socket %Ix: SO_ERROR query failed with %d (write %u except %u)\n",
                   Round,
                   Index,
                   (size_t)Clients[Index],
                   WSAGetLastError(),
                   Writable,
                   Exceptional);
                ok(SocketError == 0,
                   "round %lu client %lu socket %Ix: asynchronous connect failed with %d (write %u except %u)\n",
                   Round,
                   Index,
                   (size_t)Clients[Index],
                   SocketError,
                   Writable,
                   Exceptional);
                ok(Writable,
                   "round %lu client %lu socket %Ix: successful connect was not writable (SO_ERROR %d, except %u)\n",
                   Round,
                   Index,
                   (size_t)Clients[Index],
                   SocketError,
                   Exceptional);

                Pending[Index] = FALSE;
                --PendingCount;
                if (Result == 0 && SocketError == 0 &&
                    Writable &&
                    SendProbe(Clients[Index], Round, Index))
                {
                    ++SentCount;
                }
            }
        }

        ok(SentCount == CLIENT_COUNT,
           "round %lu: sent on %lu of %u connected sockets\n",
           Round,
           SentCount,
           CLIENT_COUNT);

        if (SentCount == CLIENT_COUNT)
            ContinueTesting = DrainServerConnections(ListenSocket, Round);

        for (Index = 0; Index < CLIENT_COUNT; ++Index)
        {
            if (Clients[Index] != INVALID_SOCKET)
                closesocket(Clients[Index]);
        }

        if (SentCount != CLIENT_COUNT || !ContinueTesting)
            break;
    }

    ok(TotalPending != 0,
       "all %u loopback connects completed synchronously; pending select path was not exercised\n",
       CLIENT_COUNT * TEST_ROUNDS);
    trace("exercised %lu pending nonblocking connects across %u rounds\n",
          TotalPending,
          TEST_ROUNDS);

Cleanup:
    if (ListenSocket != INVALID_SOCKET)
        closesocket(ListenSocket);
    WSACleanup();
}
