/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     select with more than 64 sockets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#define READABLE 100
#define IDLE 100
#define REFUSED 100
#define ALL (READABLE + IDLE + REFUSED)
#define CAPACITY (ALL + 1)
#define GUARD ((SOCKET)0x5A5A5A5A)

/* the layout of an fd_set that was built with a larger FD_SETSIZE */
typedef struct _LARGE_SET
{
    u_int Count;
    SOCKET Sockets[CAPACITY];
} LARGE_SET;

/* sockets with a datagram, then without one, then with a connect that was refused */
static SOCKET Sockets[ALL];

static void Fill(LARGE_SET *Set, u_int First, u_int Count)
{
    u_int i;

    for (i = 0; i < CAPACITY; i++)
        Set->Sockets[i] = i < Count ? Sockets[First + i] : GUARD;
    Set->Count = Count;
}

static int Select(LARGE_SET *Read, LARGE_SET *Write, LARGE_SET *Except)
{
    struct timeval Now = { 0 };
    int Result;

    WSASetLastError(0xdead);
    Result = select(0, (fd_set *)Read, (fd_set *)Write, (fd_set *)Except, &Now);
    ok(HeapValidate(GetProcessHeap(), 0, NULL), "the heap is damaged\n");
    return Result;
}

static void CheckResult_(int Line, int Result, int Expected)
{
    ok_(__FILE__, Line)(Result == Expected, "select returned %d, expected %d, error %d\n", Result, Expected, WSAGetLastError());
}
#define CheckResult(Result, Expected) CheckResult_(__LINE__, Result, Expected)

/* the set holds Count sockets from First on, in this order, and nothing was written after its first Passed sockets */
static void CheckSet_(int Line, const LARGE_SET *Set, u_int First, u_int Count, u_int Passed)
{
    u_int i;

    ok_(__FILE__, Line)(Set->Count == Count, "the set has %u sockets, expected %u\n", Set->Count, Count);
    for (i = 0; i < Count && i < Set->Count && Set->Sockets[i] == Sockets[First + i]; i++);
    ok_(__FILE__, Line)(i == Count, "socket %u is not the expected one\n", i);
    for (i = Passed; i < CAPACITY && Set->Sockets[i] == GUARD; i++);
    ok_(__FILE__, Line)(i == CAPACITY, "entry %u after the set was written\n", i);
}
#define CheckSet(Set, First, Count, Passed) CheckSet_(__LINE__, Set, First, Count, Passed)

static void TestOneSet(void)
{
    static const u_int Counts[] = { 1, 63, 64, 65, READABLE };
    LARGE_SET Set;
    u_int i;

    for (i = 0; i < _countof(Counts); i++)
    {
        winetest_push_context("%u sockets", Counts[i]);
        Fill(&Set, 0, Counts[i]);
        CheckResult(Select(&Set, NULL, NULL), Counts[i]);
        CheckSet(&Set, 0, Counts[i], Counts[i]);
        Fill(&Set, 0, Counts[i]);
        CheckResult(Select(NULL, &Set, NULL), Counts[i]);
        CheckSet(&Set, 0, Counts[i], Counts[i]);
        Fill(&Set, READABLE + IDLE, Counts[i]);
        CheckResult(Select(NULL, NULL, &Set), Counts[i]);
        CheckSet(&Set, READABLE + IDLE, Counts[i], Counts[i]);
        Fill(&Set, READABLE, Counts[i]);
        CheckResult(Select(&Set, NULL, NULL), 0);
        CheckSet(&Set, READABLE, 0, Counts[i]);
        winetest_pop_context();
    }
}

static void TestSeveralSets(void)
{
    LARGE_SET Read, Write, Except;

    /* no set is larger than 64, all of them together are */
    Fill(&Read, READABLE - 25, 50);
    Fill(&Write, READABLE + IDLE - 50, 50);
    Fill(&Except, READABLE + IDLE, 50);
    CheckResult(Select(&Read, &Write, &Except), 125);
    CheckSet(&Read, READABLE - 25, 25, 50);
    CheckSet(&Write, READABLE + IDLE - 50, 50, 50);
    CheckSet(&Except, READABLE + IDLE, 50, 50);

    /* the 65th socket is in one set only */
    Fill(&Read, READABLE, 64);
    Fill(&Write, 0, 1);
    CheckResult(Select(&Read, &Write, NULL), 1);
    CheckSet(&Read, READABLE, 0, 64);
    CheckSet(&Write, 0, 1, 1);
    Fill(&Read, READABLE, 64);
    Fill(&Except, READABLE + IDLE, 1);
    CheckResult(Select(&Read, NULL, &Except), 1);
    CheckSet(&Read, READABLE, 0, 64);
    CheckSet(&Except, READABLE + IDLE, 1, 1);

    /* every socket in every set */
    Fill(&Read, 0, ALL);
    Fill(&Write, 0, ALL);
    Fill(&Except, 0, ALL);
    CheckResult(Select(&Read, &Write, &Except), READABLE + READABLE + IDLE + REFUSED);
    CheckSet(&Read, 0, READABLE, ALL);
    CheckSet(&Write, 0, READABLE + IDLE, ALL);
    CheckSet(&Except, READABLE + IDLE, REFUSED, ALL);

    /* the results keep the order of the caller, also when another set starts with a later socket */
    Fill(&Read, READABLE - 25, 25);
    Fill(&Write, 0, READABLE);
    CheckResult(Select(&Read, &Write, NULL), 25 + READABLE);
    CheckSet(&Read, READABLE - 25, 25, 25);
    CheckSet(&Write, 0, READABLE, READABLE);

    /* the same set twice */
    Fill(&Read, 0, READABLE + IDLE);
    CheckResult(Select(&Read, &Read, NULL), READABLE + IDLE);
    CheckSet(&Read, 0, READABLE + IDLE, READABLE + IDLE);
}

static void TestRepeatedSocket(void)
{
    LARGE_SET Read, Write;
    u_int i;

    Fill(&Read, 0, READABLE);
    for (i = 0; i < READABLE; i++)
        Read.Sockets[i] = Sockets[i / 2];
    Write = Read;
    CheckResult(Select(&Read, &Write, NULL), READABLE / 2 + READABLE / 2);
    CheckSet(&Read, 0, READABLE / 2, READABLE);
    CheckSet(&Write, 0, READABLE / 2, READABLE);
}

static void TestInvalidSocket(void)
{
    LARGE_SET Set, Before;
    u_int i;
    int Result;

    for (i = 0; i < 3; i++)
    {
        winetest_push_context("set %u", i);
        Fill(&Set, 0, READABLE);
        Set.Sockets[70] = INVALID_SOCKET;
        Before = Set;
        Result = Select(i == 0 ? &Set : NULL, i == 1 ? &Set : NULL, i == 2 ? &Set : NULL);
        ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAENOTSOCK, "select returned %d, error %d\n", Result, WSAGetLastError());
        ok(Set.Count == Before.Count && !memcmp(Set.Sockets, Before.Sockets, sizeof(Set.Sockets)), "the set was changed\n");
        winetest_pop_context();
    }
}

static void TestHugeCount(void)
{
    static const u_int Counts[] = { 0x10000000, 0xFFFFFFFF };
    LARGE_SET Set;
    u_int i, j;
    int Result;

    for (i = 0; i < _countof(Counts); i++)
    {
        for (j = 0; j < 3; j++)
        {
            winetest_push_context("count 0x%x, set %u", Counts[i], j);
            Fill(&Set, 0, READABLE);
            Set.Count = Counts[i];
            Result = Select(j == 0 ? &Set : NULL, j == 1 ? &Set : NULL, j == 2 ? &Set : NULL);
            ok(Result == SOCKET_ERROR && WSAGetLastError() == WSAENOBUFS, "select returned %d, error %d\n", Result, WSAGetLastError());
            ok(Set.Count == Counts[i], "the set has %u sockets\n", Set.Count);
            winetest_pop_context();
        }
    }
}

/* FALSE when the socket is not in the state that the tests need */
static BOOL OpenSocket(u_int Index, const struct sockaddr_in *Refusing)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    u_long NonBlocking = 1;
    BOOL Refused = Index >= READABLE + IDLE;
    SOCKET Socket;

    Socket = socket(AF_INET, Refused ? SOCK_STREAM : SOCK_DGRAM, 0);
    Sockets[Index] = Socket;
    if (Socket == INVALID_SOCKET)
        return FALSE;
    if (Refused)
    {
        return !ioctlsocket(Socket, FIONBIO, &NonBlocking) &&
               connect(Socket, (const struct sockaddr *)Refusing, sizeof(*Refusing)) == SOCKET_ERROR &&
               WSAGetLastError() == WSAEWOULDBLOCK;
    }
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (struct sockaddr *)&Address, sizeof(Address)) ||
        getsockname(Socket, (struct sockaddr *)&Address, &Length))
    {
        return FALSE;
    }
    return Index >= READABLE || sendto(Socket, "", 1, 0, (struct sockaddr *)&Address, sizeof(Address)) == 1;
}

/* one socket at a time, which does not depend on what is tested */
static BOOL WaitForSocket(u_int Index)
{
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Sockets[Index], &Set);
    if (Index < READABLE)
        return select(0, &Set, NULL, NULL, NULL) == 1;
    return Index < READABLE + IDLE || select(0, NULL, NULL, &Set, NULL) == 1;
}

START_TEST(SelectManySockets)
{
    struct sockaddr_in Refusing = { AF_INET };
    int Length = sizeof(Refusing), Result;
    SOCKET Bound;
    WSADATA Data;
    BOOL Ready;
    u_int i;

    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Result, "WSAStartup failed with %d\n", Result);
    if (Result)
        return;
    for (i = 0; i < ALL; i++)
        Sockets[i] = INVALID_SOCKET;

    /* this port stays bound and does not listen */
    Refusing.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Bound = socket(AF_INET, SOCK_STREAM, 0);
    Ready = Bound != INVALID_SOCKET && !bind(Bound, (struct sockaddr *)&Refusing, sizeof(Refusing)) &&
            !getsockname(Bound, (struct sockaddr *)&Refusing, &Length);
    ok(Ready, "there is no port to refuse on, error %d\n", WSAGetLastError());
    for (i = 0; Ready && i < ALL; i++)
    {
        Ready = OpenSocket(i, &Refusing);
        ok(Ready, "socket %u is not open, error %d\n", i, WSAGetLastError());
    }
    for (i = 0; Ready && i < ALL; i++)
    {
        Ready = WaitForSocket(i);
        ok(Ready, "socket %u is not ready, error %d\n", i, WSAGetLastError());
    }
    if (Ready)
    {
        TestOneSet();
        TestSeveralSets();
        TestRepeatedSocket();
        TestInvalidSocket();
        TestHugeCount();
    }

    for (i = 0; i < ALL; i++)
    {
        if (Sockets[i] != INVALID_SOCKET)
            closesocket(Sockets[i]);
    }
    if (Bound != INVALID_SOCKET)
        closesocket(Bound);
    WSACleanup();
}
