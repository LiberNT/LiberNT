/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which options a socket has, the lengths of their values, and which values are refused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

#define INTERNAL_LEVEL 0xFFFE

static const int Flags[] =
    { SO_REUSEADDR, SO_EXCLUSIVEADDRUSE, SO_OOBINLINE, SO_DONTLINGER, SO_DEBUG, SO_CONDITIONAL_ACCEPT };

static int
Get(SOCKET Socket, int Level, int Name, PVOID Value, int *Length)
{
    WSASetLastError(0);
    return getsockopt(Socket, Level, Name, Value, Length) ? WSAGetLastError() : 0;
}

static int
Set(SOCKET Socket, int Level, int Name, const VOID *Value, int Length)
{
    WSASetLastError(0);
    return setsockopt(Socket, Level, Name, Value, Length) ? WSAGetLastError() : 0;
}

static VOID
FlagLengths(VOID)
{
    SOCKET Socket = TcpSocket();
    UCHAR Data[8];
    int Error, Length, Room;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        for (Room = 1; Room <= 8; Room++)
        {
            FillMemory(Data, sizeof(Data), 0xCC);
            Length = Room;
            Error = Get(Socket, SOL_SOCKET, Flags[i], Data, &Length);
            ok(!Error, "Option %#x in %d bytes: error %d\n", Flags[i], Room, Error);
            ok(Length == (Room < 4 ? 1 : 4), "Option %#x in %d bytes: length %d\n", Flags[i], Room, Length);
            ok(Data[0] == (Flags[i] == SO_DONTLINGER), "Option %#x in %d bytes: value %#x\n", Flags[i], Room, Data[0]);
        }
    }
    closesocket(Socket);
}

static VOID
FlagValues(VOID)
{
    static const struct { DWORD Value; int Length; DWORD Result; } Values[] =
        { { 1, 4, 1 }, { 0, 4, 0 }, { 0x100, 4, 1 }, { 0, 1, 0 }, { 1, 1, 1 }, { 0x100, 1, 0 } };
    SOCKET Socket;
    DWORD Result;
    int Error, Length;
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        Socket = TcpSocket();
        for (j = 0; j < ARRAYSIZE(Values); j++)
        {
            Error = Set(Socket, SOL_SOCKET, Flags[i], &Values[j].Value, Values[j].Length);
            ok(!Error, "Option %#x, value %lu: error %d\n", Flags[i], j, Error);
            Result = 0xCCCCCCCC;
            Length = sizeof(Result);
            Error = Get(Socket, SOL_SOCKET, Flags[i], &Result, &Length);
            ok(!Error && Result == Values[j].Result, "Option %#x, value %lu: error %d, reads %#lx\n", Flags[i], j, Error, Result);
        }
        closesocket(Socket);
    }
}

static VOID
WrongKind(VOID)
{
    static const int StreamOnly[] = { SO_LINGER, SO_DONTLINGER, SO_ACCEPTCONN, SO_KEEPALIVE };
    SOCKET Stream = TcpSocket(), Datagram = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    DWORD Value;
    int Error, Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(StreamOnly); i++)
    {
        Length = sizeof(Value);
        Error = Get(Datagram, SOL_SOCKET, StreamOnly[i], &Value, &Length);
        ok(Error == WSAENOPROTOOPT, "Datagram socket, get %#x: error %d\n", StreamOnly[i], Error);
        Value = 0;
        Error = Set(Datagram, SOL_SOCKET, StreamOnly[i], &Value, sizeof(Value));
        ok(Error == WSAENOPROTOOPT, "Datagram socket, set %#x: error %d\n", StreamOnly[i], Error);
    }
    Length = sizeof(Value);
    Error = Get(Stream, SOL_SOCKET, SO_BROADCAST, &Value, &Length);
    ok(Error == WSAENOPROTOOPT, "Stream socket, get the broadcast flag: error %d\n", Error);
    Value = 1;
    Error = Set(Stream, SOL_SOCKET, SO_BROADCAST, &Value, sizeof(Value));
    ok(Error == WSAENOPROTOOPT, "Stream socket, set the broadcast flag: error %d\n", Error);
    Error = Set(Datagram, SOL_SOCKET, SO_BROADCAST, &Value, sizeof(Value));
    ok(!Error, "Datagram socket, set the broadcast flag: error %d\n", Error);
    Length = sizeof(Value);
    Error = Get(Stream, INTERNAL_LEVEL, 1, &Value, &Length);
    ok(Error == WSAENOPROTOOPT, "Get from the internal level: error %d\n", Error);
    Error = Set(Stream, INTERNAL_LEVEL, 1, &Value, sizeof(Value));
    ok(Error == WSAENOPROTOOPT, "Set at the internal level: error %d\n", Error);
    closesocket(Stream);
    closesocket(Datagram);
}

static VOID
ShortAndBadValues(VOID)
{
    static const int Numbers[] = { SO_LINGER, SO_SNDBUF, SO_RCVBUF, SO_SNDTIMEO, SO_RCVTIMEO, SO_ERROR };
    SOCKET Socket = TcpSocket();
    DWORD Value = 0;
    int Error, Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Numbers); i++)
    {
        Length = 3;
        Error = Get(Socket, SOL_SOCKET, Numbers[i], &Value, &Length);
        ok(Error == WSAEFAULT, "Get %#x in three bytes: error %d\n", Numbers[i], Error);
        Error = Set(Socket, SOL_SOCKET, Numbers[i], &Value, 3);
        ok(Error == WSAEFAULT, "Set %#x from three bytes: error %d\n", Numbers[i], Error);
    }
    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        Value = 1;
        Error = Set(Socket, SOL_SOCKET, Flags[i], &Value, 0);
        ok(Error == (Flags[i] == SO_EXCLUSIVEADDRUSE ? WSAEINVAL : 0), "Set %#x from no bytes: error %d\n", Flags[i], Error);
    }
    for (i = 0; i < ARRAYSIZE(Numbers); i++)
    {
        Error = Set(Socket, SOL_SOCKET, Numbers[i], &Value, 0);
        ok(Error == WSAEFAULT, "Set %#x from no bytes: error %d\n", Numbers[i], Error);
        Error = Set(Socket, SOL_SOCKET, Numbers[i], &Value, -1);
        ok(!Error, "Set %#x from a negative length: error %d\n", Numbers[i], Error);
    }
    Length = 0;
    Error = Get(Socket, SOL_SOCKET, SO_REUSEADDR, &Value, &Length);
    ok(Error == WSAEFAULT, "Get in no bytes: error %d\n", Error);
    Error = Set(Socket, SOL_SOCKET, SO_SNDTIMEO, NULL, 0);
    ok(Error == WSAEFAULT, "Set without a value: error %d\n", Error);
    Length = sizeof(Value);
    Error = Get(Socket, SOL_SOCKET, SO_TYPE, (PVOID)0x10, &Length);
    ok(Error == WSAEFAULT, "Get into a bad pointer: error %d\n", Error);
    Error = Set(Socket, SOL_SOCKET, SO_SNDTIMEO, (PVOID)0x10, sizeof(Value));
    ok(Error == WSAEFAULT, "Set from a bad pointer: error %d\n", Error);
    closesocket(Socket);
}

static VOID
ListeningSocket(VOID)
{
    struct sockaddr_in Name;
    SOCKET Socket = LoopbackListener(&Name);
    BOOL Value = TRUE;
    int Error;

    Error = Set(Socket, SOL_SOCKET, SO_CONDITIONAL_ACCEPT, &Value, sizeof(Value));
    ok(Error == WSAEINVAL, "Conditional accept on a listening socket: error %d\n", Error);
    closesocket(Socket);
}

START_TEST(SocketOptionValues)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    FlagLengths();
    FlagValues();
    WrongKind();
    ShortAndBadValues();
    ListeningSocket();
    WSACleanup();
}
