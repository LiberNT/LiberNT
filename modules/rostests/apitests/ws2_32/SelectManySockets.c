/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     select() takes more than FD_SETSIZE sockets, in one set and spread over the sets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#define SOCKETS 200

typedef struct _MANY_SOCKETS
{
    u_int Count;
    SOCKET Sockets[SOCKETS + 1];
} MANY_SOCKETS;

static SOCKET Sockets[SOCKETS];
static MANY_SOCKETS Read, Write, Except;

static void
FillSet(MANY_SOCKETS *Set, ULONG First, ULONG Count)
{
    Set->Count = Count;
    CopyMemory(Set->Sockets, &Sockets[First], Count * sizeof(SOCKET));
}

static void
CheckSet(const char *Name, const char *SetName, const MANY_SOCKETS *Set, ULONG First, ULONG Count)
{
    ULONG Index, Wrong = 0;

    ok(Set->Count == Count, "%s: %u sockets are left in the %s set, expected %lu\n", Name, Set->Count, SetName, Count);
    for (Index = 0; Index < min(Set->Count, Count); Index++)
        Wrong += Set->Sockets[Index] != Sockets[First + Index];
    ok(Wrong == 0, "%s: %lu sockets in the %s set are wrong\n", Name, Wrong, SetName);
}

static void
CheckSelect(const char *Name, LONG Seconds, INT Expected, INT ExpectedError)
{
    struct timeval Timeout = { Seconds, 0 };
    INT Result, Error;

    WSASetLastError(0xbad);
    Result = select(0, Read.Count ? (fd_set *)&Read : NULL, Write.Count ? (fd_set *)&Write : NULL,
                    Except.Count ? (fd_set *)&Except : NULL, &Timeout);
    Error = WSAGetLastError();
    ok(Result == Expected, "%s: returned %d, expected %d\n", Name, Result, Expected);
    if (Expected == SOCKET_ERROR)
        ok(Error == ExpectedError, "%s: the error is %d, expected %d\n", Name, Error, ExpectedError);
}

static void
CheckCounts(void)
{
    static const ULONG Counts[] = { 1, 63, 64, 65, 100, 200 };
    CHAR Name[40];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Counts); Index++)
    {
        sprintf(Name, "%lu writable sockets", Counts[Index]);
        FillSet(&Read, 0, 0);
        FillSet(&Write, 0, Counts[Index]);
        FillSet(&Except, 0, 0);
        CheckSelect(Name, 0, Counts[Index], 0);
        CheckSet(Name, "write", &Write, 0, Counts[Index]);

        sprintf(Name, "%lu silent sockets", Counts[Index]);
        FillSet(&Read, 0, Counts[Index]);
        FillSet(&Write, 0, 0);
        CheckSelect(Name, 0, 0, 0);
        CheckSet(Name, "read", &Read, 0, 0);
    }
}

static void
CheckSeparateSets(void)
{
    FillSet(&Read, 0, 40);
    FillSet(&Write, 40, 40);
    FillSet(&Except, 0, 0);
    CheckSelect("40 to read and 40 to write", 0, 40, 0);
    CheckSet("40 to read and 40 to write", "read", &Read, 0, 0);
    CheckSet("40 to read and 40 to write", "write", &Write, 40, 40);

    FillSet(&Read, 0, 64);
    FillSet(&Write, 0, 0);
    FillSet(&Except, 64, 1);
    CheckSelect("64 to read and an exception", 0, 0, 0);
    CheckSet("64 to read and an exception", "read", &Read, 0, 0);
    CheckSet("64 to read and an exception", "exception", &Except, 0, 0);

    FillSet(&Read, 0, 64);
    FillSet(&Write, 64, 64);
    FillSet(&Except, 128, 64);
    CheckSelect("64 in each set", 0, 64, 0);
    CheckSet("64 in each set", "read", &Read, 0, 0);
    CheckSet("64 in each set", "write", &Write, 64, 64);
    CheckSet("64 in each set", "exception", &Except, 0, 0);
}

static void
CheckData(void)
{
    static const ULONG Targets[] = { 0, 63, 64, 150 };
    struct sockaddr_in Address;
    ULONG Index, Target;
    CHAR Name[40], Data;
    INT Length;

    for (Index = 0; Index < ARRAYSIZE(Targets); Index++)
    {
        Target = Targets[Index];
        sprintf(Name, "data for socket %lu", Target);
        Length = sizeof(Address);
        getsockname(Sockets[Target], (struct sockaddr *)&Address, &Length);
        ok(sendto(Sockets[1], "x", 1, 0, (struct sockaddr *)&Address, Length) == 1, "%s: not sent, %d\n", Name,
           WSAGetLastError());
        FillSet(&Read, 0, SOCKETS);
        FillSet(&Write, 0, 0);
        FillSet(&Except, 0, 0);
        CheckSelect(Name, 5, 1, 0);
        CheckSet(Name, "read", &Read, Target, 1);
        FillSet(&Read, 0, SOCKETS);
        FillSet(&Write, Target, 1);
        CheckSelect(Name, 5, 2, 0);
        CheckSet(Name, "read", &Read, Target, 1);
        CheckSet(Name, "write", &Write, Target, 1);
        ok(recv(Sockets[Target], &Data, 1, 0) == 1, "%s: not received, %d\n", Name, WSAGetLastError());
    }
}

static void
CheckInvalid(void)
{
    static const ULONG Places[] = { 0, 63, 64, 99 };
    CHAR Name[40];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Places); Index++)
    {
        sprintf(Name, "a bad socket at %lu", Places[Index]);
        FillSet(&Read, 0, 0);
        FillSet(&Write, 0, 100);
        FillSet(&Except, 0, 0);
        Write.Sockets[Places[Index]] = 0xdead0;
        CheckSelect(Name, 0, SOCKET_ERROR, WSAENOTSOCK);
        ok(Write.Count == 100, "%s: %u sockets are left\n", Name, Write.Count);
    }

    FillSet(&Write, 0, 2);
    Write.Sockets[1] = Sockets[0];
    CheckSelect("the same socket twice", 0, 1, 0);
    CheckSet("the same socket twice", "write", &Write, 0, 1);
    FillSet(&Write, 0, 0);
    CheckSelect("no sockets", 0, SOCKET_ERROR, WSAEINVAL);
}

static DWORD WINAPI
CloseLater(PVOID Parameter)
{
    Sleep(200);
    return closesocket((SOCKET)Parameter);
}

static void
CheckClosed(ULONG Count)
{
    struct sockaddr_in Address = { AF_INET };
    struct timeval Timeout = { 3, 0 };
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ULONGLONG Start;
    HANDLE Thread;
    INT Result;

    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Socket, (struct sockaddr *)&Address, sizeof(Address)) == 0, "The socket is not bound, %d\n", WSAGetLastError());
    FillSet(&Read, 0, Count);
    Read.Sockets[Count - 1] = Socket;
    Thread = CreateThread(NULL, 0, CloseLater, (PVOID)Socket, 0, NULL);
    Start = GetTickCount64();
    Result = select(0, (fd_set *)&Read, NULL, NULL, &Timeout);
    ok(Result == 1, "a closed socket of %lu: returned %d, error %d\n", Count, Result, WSAGetLastError());
    ok(Read.Count == 1 && Read.Sockets[0] == Socket, "a closed socket of %lu: the set has %u sockets\n", Count, Read.Count);
    ok(GetTickCount64() - Start < 2500, "a closed socket of %lu: the wait went on\n", Count);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(SelectManySockets)
{
    struct sockaddr_in Address = { AF_INET };
    WSADATA Data;
    ULONG Index;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "The start failed\n");
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (Index = 0; Index < SOCKETS; Index++)
    {
        Sockets[Index] = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (Sockets[Index] == INVALID_SOCKET || bind(Sockets[Index], (struct sockaddr *)&Address, sizeof(Address)) != 0)
        {
            skip("Socket %lu is not usable, error %d\n", Index, WSAGetLastError());
            break;
        }
    }
    if (Index == SOCKETS)
    {
        CheckCounts();
        CheckSeparateSets();
        CheckData();
        CheckInvalid();
        CheckClosed(1);
        CheckClosed(2);
        CheckClosed(100);
    }
    for (Index = 0; Index < SOCKETS; Index++)
    {
        if (Sockets[Index] && Sockets[Index] != INVALID_SOCKET)
            closesocket(Sockets[Index]);
    }
    WSACleanup();
}
