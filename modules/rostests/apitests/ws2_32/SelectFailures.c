/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The error codes of a select that fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

static SOCKET OpenBoundSocket(void)
{
    struct sockaddr_in Address = { AF_INET };
    SOCKET Socket;
    int Result;

    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Socket = socket(AF_INET, SOCK_DGRAM, 0);
    ok(Socket != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return INVALID_SOCKET;
    Result = bind(Socket, (struct sockaddr *)&Address, sizeof(Address));
    ok(!Result, "bind failed with %d\n", WSAGetLastError());
    if (Result)
    {
        closesocket(Socket);
        return INVALID_SOCKET;
    }
    return Socket;
}

static void CheckFailure(int Kind, fd_set *Set, int ExpectedError)
{
    struct timeval Now = { 0 };
    int Result, Error;

    WSASetLastError(0xdead);
    Result = select(0, Kind == 0 ? Set : NULL, Kind == 1 ? Set : NULL, Kind == 2 ? Set : NULL, &Now);
    Error = WSAGetLastError();
    ok(Result == SOCKET_ERROR, "select returned %d\n", Result);
    ok(Error == ExpectedError, "the error is %d, expected %d\n", Error, ExpectedError);
}

static void TestClosedHandle(int Order, int Kind)
{
    SOCKET Open, Closed;
    fd_set Set, Before;
    BOOL IsClosed;

    Open = OpenBoundSocket();
    if (Open == INVALID_SOCKET)
        return;
    Closed = OpenBoundSocket();
    if (Closed == INVALID_SOCKET)
    {
        closesocket(Open);
        return;
    }
    FD_ZERO(&Set);
    if (Order == 1)
        FD_SET(Open, &Set);
    FD_SET(Closed, &Set);
    if (Order == 2)
        FD_SET(Open, &Set);
    Before = Set;

    IsClosed = CloseHandle((HANDLE)Closed);
    ok(IsClosed, "CloseHandle failed with %lu\n", GetLastError());
    if (IsClosed)
    {
        CheckFailure(Kind, &Set, WSAENOTSOCK);
        ok(Set.fd_count == Before.fd_count, "the set has %u sockets\n", Set.fd_count);
        ok(!memcmp(Set.fd_array, Before.fd_array, Before.fd_count * sizeof(SOCKET)), "the set was changed\n");
    }
    closesocket(Closed);
    closesocket(Open);
}

typedef struct _SELECT_CALL
{
    SOCKET Socket;
    fd_set Set;
    int Result;
    int Error;
} SELECT_CALL;

static DWORD WINAPI SelectThread(void *Parameter)
{
    SELECT_CALL *Call = Parameter;

    WSASetLastError(0xdead);
    Call->Result = select(0, &Call->Set, NULL, NULL, NULL);
    Call->Error = WSAGetLastError();
    return 0;
}

static void TestCancelledRequest(void)
{
    SELECT_CALL Call;
    BOOL IsCancelled;
    HANDLE Thread;
    DWORD Error;

    Call.Socket = OpenBoundSocket();
    if (Call.Socket == INVALID_SOCKET)
        return;
    FD_ZERO(&Call.Set);
    FD_SET(Call.Socket, &Call.Set);
    Thread = CreateThread(NULL, 0, SelectThread, &Call, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
    {
        closesocket(Call.Socket);
        return;
    }

    for (;;)
    {
        IsCancelled = CancelIoEx((HANDLE)Call.Socket, NULL);
        Error = GetLastError();
        if (IsCancelled || Error != ERROR_NOT_FOUND || WaitForSingleObject(Thread, 0) != WAIT_TIMEOUT)
            break;
        SwitchToThread();
    }
    ok(IsCancelled, "nothing was cancelled, error %lu\n", Error);
    if (!IsCancelled)
        closesocket(Call.Socket);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    if (IsCancelled)
    {
        ok(Call.Result == SOCKET_ERROR, "select returned %d\n", Call.Result);
        ok(Call.Error == WSAEINTR, "the error is %d\n", Call.Error);
        ok(Call.Set.fd_count == 1 && Call.Set.fd_array[0] == Call.Socket, "the set was changed\n");
        closesocket(Call.Socket);
    }
}

static void TestHugeCount(u_int Count, int Kind)
{
    SOCKET Socket;
    fd_set Set;

    Socket = OpenBoundSocket();
    if (Socket == INVALID_SOCKET)
        return;
    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    Set.fd_count = Count;
    CheckFailure(Kind, &Set, WSAENOBUFS);
    ok(Set.fd_count == Count, "the set has %u sockets\n", Set.fd_count);
    ok(Set.fd_array[0] == Socket, "the set was changed\n");
    closesocket(Socket);
}

START_TEST(SelectFailures)
{
    static const u_int Counts[] = { 0x10000000, 0xFFFFFFFF };
    WSADATA Data;
    int Result, Index, Kind;

    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Result, "WSAStartup failed with %d\n", Result);
    if (Result)
        return;
    for (Kind = 0; Kind < 3; Kind++)
    {
        for (Index = 0; Index < 3; Index++)
        {
            winetest_push_context("closed handle, order %d, set %d", Index, Kind);
            TestClosedHandle(Index, Kind);
            winetest_pop_context();
        }
        for (Index = 0; Index < ARRAYSIZE(Counts); Index++)
        {
            winetest_push_context("count 0x%x, set %d", Counts[Index], Kind);
            TestHugeCount(Counts[Index], Kind);
            winetest_pop_context();
        }
    }
    winetest_push_context("cancelled request");
    TestCancelledRequest();
    winetest_pop_context();
    WSACleanup();
}
