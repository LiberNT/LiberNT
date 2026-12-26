/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check same-account socket sharing and wildcard listener selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

enum { V4, V6, Dual };
enum { DefaultAny, DefaultLocal, ReuseAny, ReuseLocal, ExclusiveAny, ExclusiveLocal, Cases };

static const int Expected[Cases][Cases] =
{
    { WSAEADDRINUSE, 0,             WSAEACCES, 0,         WSAEADDRINUSE, 0             },
    { 0,             WSAEADDRINUSE, 0,         WSAEACCES, WSAEADDRINUSE, WSAEADDRINUSE },
    { WSAEADDRINUSE, 0,             0,         0,         WSAEADDRINUSE, 0             },
    { 0,             WSAEADDRINUSE, 0,         0,         WSAEADDRINUSE, WSAEADDRINUSE },
    { WSAEADDRINUSE, WSAEACCES,     WSAEACCES, WSAEACCES, WSAEADDRINUSE, WSAEACCES     },
    { 0,             WSAEADDRINUSE, 0,         WSAEACCES, WSAEADDRINUSE, WSAEADDRINUSE }
};

static int
Address(SOCKADDR_INET *Local, int Stack, BOOL Specific, USHORT Port)
{
    memset(Local, 0, sizeof(*Local));
    if (Stack == V4)
    {
        Local->Ipv4.sin_family = AF_INET;
        Local->Ipv4.sin_addr.s_addr = htonl(Specific ? INADDR_LOOPBACK : INADDR_ANY);
        Local->Ipv4.sin_port = Port;
        return sizeof(Local->Ipv4);
    }
    Local->Ipv6.sin6_family = AF_INET6;
    Local->Ipv6.sin6_addr.s6_addr[15] = Specific;
    Local->Ipv6.sin6_port = Port;
    return sizeof(Local->Ipv6);
}

static SOCKET
OpenSocket(int Stack, int Type, int Choice)
{
    SOCKET Socket = socket(Stack == V4 ? AF_INET : AF_INET6, Type, 0);
    int Only = Stack == V6, One = 1;

    ok(Socket != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return Socket;
    if (Stack != V4)
        ok(!setsockopt(Socket, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&Only, sizeof(Only)), "V6ONLY failed %d\n", WSAGetLastError());
    if (Choice >= ReuseAny)
    {
        int Option = Choice >= ExclusiveAny ? SO_EXCLUSIVEADDRUSE : SO_REUSEADDR;
        ok(!setsockopt(Socket, SOL_SOCKET, Option, (char *)&One, sizeof(One)), "Option %d failed %d\n", Option, WSAGetLastError());
    }
    return Socket;
}

static void
Deliver(SOCKET Any, SOCKET Specific, int Stack, int Type, USHORT Port)
{
    SOCKET Sender = OpenSocket(Stack, Type, DefaultAny);
    SOCKADDR_INET Local;
    int Length = Address(&Local, Stack, TRUE, Port);
    int Result;
    fd_set Ready;
    char Byte;

    if (Sender == INVALID_SOCKET)
        return;
    if (Type == SOCK_STREAM)
        Result = connect(Sender, (SOCKADDR *)&Local, Length);
    else
        Result = sendto(Sender, "x", 1, 0, (SOCKADDR *)&Local, Length) - 1;
    ok(!Result, "Stack %d type %d send or connect failed %d\n", Stack, Type, WSAGetLastError());
    if (!Result)
    {
        FD_ZERO(&Ready);
        FD_SET(Any, &Ready);
        FD_SET(Specific, &Ready);
        Result = select(0, &Ready, NULL, NULL, NULL);
        ok(Result == 1 && FD_ISSET(Specific, &Ready), "Stack %d type %d ready %d specific %d\n", Stack, Type, Result, FD_ISSET(Specific, &Ready));
        if (Result > 0 && FD_ISSET(Specific, &Ready))
        {
            if (Type == SOCK_STREAM)
            {
                SOCKET Accepted = accept(Specific, NULL, NULL);
                ok(Accepted != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
                if (Accepted != INVALID_SOCKET)
                    closesocket(Accepted);
            }
            else
                ok(recv(Specific, &Byte, 1, 0) == 1 && Byte == 'x', "Wrong datagram\n");
        }
    }
    closesocket(Sender);
}

static void
CheckPair(int First, int Second, int Type, int Row, int Column)
{
    SOCKET Left = OpenSocket(First, Type, Row), Right = OpenSocket(Second, Type, Column);
    SOCKADDR_INET Local;
    int Length = Address(&Local, First, Row & 1, 0);
    int Error, Want = Expected[Row][Column];
    USHORT Port;

    if (Left != INVALID_SOCKET && Right != INVALID_SOCKET)
    {
        Error = bind(Left, (SOCKADDR *)&Local, Length) || getsockname(Left, (SOCKADDR *)&Local, &Length);
        Port = First == V4 ? Local.Ipv4.sin_port : Local.Ipv6.sin6_port;
        ok(!Error && Port, "Stack %d type %d first bind %d failed %d\n", First, Type, Row, WSAGetLastError());
        if (!Error && Port)
        {
            if (First == Dual)
                Want = Row == ExclusiveAny ? WSAEACCES : 0;
            if (Second == Dual)
                Want = Column == ExclusiveAny ? WSAEADDRINUSE : 0;
            Length = Address(&Local, Second, Column & 1, Port);
            Error = bind(Right, (SOCKADDR *)&Local, Length) ? WSAGetLastError() : 0;
            ok(Error == Want, "Stacks %d/%d type %d cell %d/%d returned %d expected %d\n", First, Second, Type, Row, Column, Error, Want);
            if (First == V4 && Second == V4 && Type == SOCK_STREAM && Row == DefaultLocal && Column == DefaultLocal && Error)
            {
                int One = 1;
                ok(!setsockopt(Right, SOL_SOCKET, SO_REUSEADDR, (char *)&One, sizeof(One)), "Reuse failed %d\n", WSAGetLastError());
                Error = bind(Right, (SOCKADDR *)&Local, Length) ? WSAGetLastError() : 0;
                ok(Error == WSAEACCES, "Retry with reuse returned %d\n", Error);
            }
            if (!Want && !Error && Row <= DefaultLocal && Column <= DefaultLocal && Row != Column)
            {
                BOOL Separate = (First == Dual && Row) || (Second == Dual && Column);
                if (!Separate)
                {
                    if (Type == SOCK_STREAM)
                    {
                        Error = listen(Left, 1) || listen(Right, 1);
                        ok(!Error, "Stacks %d/%d cell %d/%d listen failed %d\n", First, Second, Row, Column, WSAGetLastError());
                    }
                    if (!Error)
                        Deliver(Row ? Right : Left, Row ? Left : Right, Row ? First : Second, Type, Port);
                }
            }
            if (!Error && First == Second && Type == SOCK_STREAM && Row == ReuseLocal && Column == ReuseLocal)
            {
                ok(!listen(Left, 1), "First listen failed %d\n", WSAGetLastError());
                Error = listen(Right, 1) ? WSAGetLastError() : 0;
                ok(!Error, "Stack %d second reuse listen returned %d\n", First, Error);
            }
        }
    }
    if (Right != INVALID_SOCKET)
        closesocket(Right);
    if (Left != INVALID_SOCKET)
        closesocket(Left);
}

START_TEST(BindSharing)
{
    static const int Stacks[][2] = {{V4, V4}, {V6, V6}, {Dual, V4}, {V4, Dual}};
    WSADATA Data;
    int Type, Row, Column;
    unsigned int Pair;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    for (Pair = 0; Pair < ARRAYSIZE(Stacks); ++Pair)
        for (Type = SOCK_STREAM; Type <= SOCK_DGRAM; ++Type)
            for (Row = 0; Row < Cases; ++Row)
                for (Column = 0; Column < Cases; ++Column)
                    CheckPair(Stacks[Pair][0], Stacks[Pair][1], Type, Row, Column);
    WSACleanup();
}
