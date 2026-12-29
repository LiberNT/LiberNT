/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check same-account socket sharing and wildcard listener selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <strsafe.h>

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

typedef struct
{
    int Stack;
    int Type;
    USHORT Port;
} BIND_REQUEST;

static int
SecondBinds(HANDLE Input, HANDLE Output)
{
    BIND_REQUEST Request;
    int Column, Errors[Cases];
    DWORD Size;

    while (ReadFile(Input, &Request, sizeof(Request), &Size, NULL) && Size == sizeof(Request))
    {
        for (Column = 0; Column < Cases; ++Column)
        {
            SOCKADDR_INET Local;
            int Length = Address(&Local, Request.Stack, Column & 1, Request.Port);
            SOCKET Right = OpenSocket(Request.Stack, Request.Type, Column);

            Errors[Column] = bind(Right, (SOCKADDR *)&Local, Length) ? WSAGetLastError() : 0;
            if (Right != INVALID_SOCKET)
                closesocket(Right);
        }
        if (!WriteFile(Output, Errors, sizeof(Errors), &Size, NULL) || Size != sizeof(Errors))
            return 1;
    }
    return 0;
}

static int
ExpectedBind(int First, int Second, int Row, int Column)
{
    if (First == Dual)
        return Row == ExclusiveAny ? WSAEACCES : 0;
    if (Second == Dual)
        return Column == ExclusiveAny ? WSAEADDRINUSE : 0;
    return Expected[Row][Column];
}

static void
CheckChildRow(HANDLE Input, HANDLE Output, int First, int Second, int Type, int Row)
{
    SOCKET Left = OpenSocket(First, Type, Row);
    BIND_REQUEST Request = {Second, Type, 0};
    SOCKADDR_INET Local;
    int Length = Address(&Local, First, Row & 1, 0);
    int Column, Errors[Cases];
    DWORD Size;
    BOOL Result;

    if (Left == INVALID_SOCKET)
        return;
    Result = !bind(Left, (SOCKADDR *)&Local, Length) && !getsockname(Left, (SOCKADDR *)&Local, &Length);
    Request.Port = First == V4 ? Local.Ipv4.sin_port : Local.Ipv6.sin6_port;
    ok(Result && Request.Port, "Parent bind failed %d\n", WSAGetLastError());
    if (Result && Request.Port)
    {
        Result = WriteFile(Output, &Request, sizeof(Request), &Size, NULL) && Size == sizeof(Request) &&
                 ReadFile(Input, Errors, sizeof(Errors), &Size, NULL) && Size == sizeof(Errors);
        ok(Result, "Child exchange failed %lu\n", GetLastError());
        if (Result)
        {
            for (Column = 0; Column < Cases; ++Column)
            {
                int Want = ExpectedBind(First, Second, Row, Column);
                ok(Errors[Column] == Want, "Child stacks %d/%d type %d cell %d/%d returned %d expected %d\n",
                   First, Second, Type, Row, Column, Errors[Column], Want);
            }
        }
    }
    closesocket(Left);
}

static const int Stacks[][2] = {{V4, V4}, {V6, V6}, {Dual, V4}, {V4, Dual}};

static void
CheckOtherProcess(void)
{
    SECURITY_ATTRIBUTES Security = {sizeof(Security), NULL, TRUE};
    HANDLE Input = NULL, Output = NULL, ChildIn = NULL, ChildOut = NULL;
    WCHAR Module[MAX_PATH], Command[MAX_PATH + 96];
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    DWORD Code = ~0u;
    unsigned int Pair;
    int Type, Row;
    BOOL Result;

    Result = CreatePipe(&ChildIn, &Output, &Security, 0) && CreatePipe(&Input, &ChildOut, &Security, 0) &&
             SetHandleInformation(Input, HANDLE_FLAG_INHERIT, 0) && SetHandleInformation(Output, HANDLE_FLAG_INHERIT, 0) &&
             GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module)) &&
             SUCCEEDED(StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" BindSharing child %Ix %Ix",
                                        Module, (ULONG_PTR)ChildIn, (ULONG_PTR)ChildOut)) &&
             CreateProcessW(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Result, "Starting child failed %lu\n", GetLastError());
    if (ChildIn)
        CloseHandle(ChildIn);
    if (ChildOut)
        CloseHandle(ChildOut);
    if (Result)
    {
        CloseHandle(Process.hThread);
        for (Pair = 0; Pair < ARRAYSIZE(Stacks); ++Pair)
            for (Type = SOCK_STREAM; Type <= SOCK_DGRAM; ++Type)
                for (Row = 0; Row < Cases; ++Row)
                    CheckChildRow(Input, Output, Stacks[Pair][0], Stacks[Pair][1], Type, Row);
    }
    if (Output)
        CloseHandle(Output);
    if (Input)
        CloseHandle(Input);
    if (Result)
    {
        ok(WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0, "Child wait failed\n");
        ok(GetExitCodeProcess(Process.hProcess, &Code) && Code == 0, "Child failed %lu\n", Code);
        CloseHandle(Process.hProcess);
    }
}

static void
CheckPair(int First, int Second, int Type, int Row, int Column)
{
    SOCKET Left = OpenSocket(First, Type, Row), Right = OpenSocket(Second, Type, Column);
    SOCKADDR_INET Local;
    int Length = Address(&Local, First, Row & 1, 0);
    int Error, Want = ExpectedBind(First, Second, Row, Column);
    USHORT Port;

    if (Left != INVALID_SOCKET && Right != INVALID_SOCKET)
    {
        Error = bind(Left, (SOCKADDR *)&Local, Length) || getsockname(Left, (SOCKADDR *)&Local, &Length);
        Port = First == V4 ? Local.Ipv4.sin_port : Local.Ipv6.sin6_port;
        ok(!Error && Port, "Stack %d type %d first bind %d failed %d\n", First, Type, Row, WSAGetLastError());
        if (!Error && Port)
        {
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

enum { PlainV4, Mapped, Unspecified, Nonlocal };

static void
CheckName(int Stack, int Type, int Kind, int Length)
{
    SOCKADDR_STORAGE Storage = {0}, Result;
    SOCKADDR_INET *Local = (SOCKADDR_INET *)&Storage;
    SOCKADDR_IN6 *Name = (SOCKADDR_IN6 *)&Result;
    SOCKET Socket = OpenSocket(Stack, Type, DefaultAny);
    int Error, Want = 0, Size = sizeof(Result);

    if (Socket == INVALID_SOCKET)
        return;
    Address(Local, Kind == PlainV4 ? V4 : Stack, Kind == PlainV4, 0);
    if (Kind == Mapped || Kind == Nonlocal)
    {
        BYTE *Bytes = Local->Ipv6.sin6_addr.s6_addr;
        Bytes[10] = Bytes[11] = 0xff;
        Bytes[12] = Kind == Mapped ? 127 : 192;
        Bytes[14] = Kind == Mapped ? 0 : 2;
        Bytes[15] = 1;
    }
    if (Length < (int)sizeof(SOCKADDR_IN6))
        Want = WSAEFAULT;
    else if (Kind == PlainV4)
        Want = WSAEAFNOSUPPORT;
    else if (Kind == Nonlocal || (Kind == Mapped && Stack == V6))
        Want = WSAEADDRNOTAVAIL;

    Error = getsockname(Socket, (SOCKADDR *)&Result, &Size) ? WSAGetLastError() : 0;
    ok(Error == WSAEINVAL && Size == sizeof(Result), "Unbound name %d size %d\n", Error, Size);
    Error = bind(Socket, (SOCKADDR *)Local, Length) ? WSAGetLastError() : 0;
    ok(Error == Want, "Stack %d type %d kind %d length %d: bind %d expected %d\n", Stack, Type, Kind, Length, Error, Want);
    Size = sizeof(Result);
    Error = getsockname(Socket, (SOCKADDR *)&Result, &Size) ? WSAGetLastError() : 0;
    if (Want)
        ok(Error == WSAEINVAL && Size == sizeof(Result), "After failed bind %d size %d\n", Error, Size);
    else
    {
        ok(!Error && Size == sizeof(*Name), "Bound name %d size %d\n", Error, Size);
        if (!Error && Size == sizeof(*Name))
        {
            ok(Name->sin6_family == AF_INET6 && Name->sin6_port && IN6_ADDR_EQUAL(&Name->sin6_addr, &Local->Ipv6.sin6_addr),
               "Wrong local name, stack %d type %d kind %d length %d\n", Stack, Type, Kind, Length);
            Error = bind(Socket, (SOCKADDR *)Local, Length) ? WSAGetLastError() : 0;
            ok(Error == WSAEINVAL, "Second bind returned %d\n", Error);
            Local->Ipv6.sin6_port = Name->sin6_port;
            ok(!getsockname(Socket, (SOCKADDR *)&Result, &Size) && Name->sin6_port == Local->Ipv6.sin6_port,
               "Second bind changed the port\n");
        }
    }
    closesocket(Socket);
}

static void
CheckBusyPort(int Type)
{
    SOCKET Owner = OpenSocket(V4, Type, DefaultLocal);
    SOCKET DualSocket = OpenSocket(Dual, Type, DefaultAny);
    SOCKET Second = OpenSocket(V4, Type, DefaultLocal);
    SOCKADDR_INET Local;
    int Error, Size = Address(&Local, V4, TRUE, 0);

    if (Owner != INVALID_SOCKET && DualSocket != INVALID_SOCKET && Second != INVALID_SOCKET)
    {
        Error = bind(Owner, (SOCKADDR *)&Local, Size) || getsockname(Owner, (SOCKADDR *)&Local, &Size);
        ok(!Error && Local.Ipv4.sin_port, "Owner failed %d\n", WSAGetLastError());
        if (!Error && Local.Ipv4.sin_port)
        {
            Error = bind(DualSocket, (SOCKADDR *)&Local, Size) ? WSAGetLastError() : 0;
            ok(Error == WSAEFAULT, "Dual bind returned %d\n", Error);
            Error = bind(Second, (SOCKADDR *)&Local, Size) ? WSAGetLastError() : 0;
            ok(Error == WSAEADDRINUSE, "Busy bind returned %d\n", Error);
            closesocket(Owner);
            Owner = INVALID_SOCKET;
            ok(!bind(Second, (SOCKADDR *)&Local, Size), "Free port retry failed %d\n", WSAGetLastError());
        }
    }
    if (Second != INVALID_SOCKET)
        closesocket(Second);
    if (DualSocket != INVALID_SOCKET)
        closesocket(DualSocket);
    if (Owner != INVALID_SOCKET)
        closesocket(Owner);
}

static void
CheckFamily(int Stack, int Type, ADDRESS_FAMILY Family)
{
    SOCKADDR_STORAGE Storage = {0}, Result;
    SOCKADDR *Name = (SOCKADDR *)&Storage;
    int Length = Address((SOCKADDR_INET *)Name, Stack, FALSE, 0);
    int Error, Size = sizeof(Result);
    SOCKET Socket;

    if (Type == SOCK_RAW)
    {
        Socket = WSASocketW(Name->sa_family, Type, Stack == V4 ? IPPROTO_ICMP : IPPROTO_ICMPV6, NULL, 0, WSA_FLAG_OVERLAPPED);
        if (Socket == INVALID_SOCKET && WSAGetLastError() == WSAEACCES)
        {
            skip("Raw sockets require elevation\n");
            return;
        }
        if (Socket == INVALID_SOCKET && Stack == V6 && WSAGetLastError() == WSAESOCKTNOSUPPORT)
        {
            skip("IPv6 raw sockets are not supported\n");
            return;
        }
        ok(Socket != INVALID_SOCKET, "Raw socket failed %d\n", WSAGetLastError());
    }
    else
        Socket = OpenSocket(Stack, Type, DefaultAny);
    if (Socket == INVALID_SOCKET)
        return;

    Name->sa_family = Family;
    Error = bind(Socket, Name, Length - 1) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "Stack %d type %d family %u short bind returned %d\n", Stack, Type, Family, Error);
    Error = bind(Socket, Name, Length) ? WSAGetLastError() : 0;
    ok(Error == WSAEAFNOSUPPORT, "Stack %d type %d family %u bind returned %d\n", Stack, Type, Family, Error);
    Error = getsockname(Socket, (SOCKADDR *)&Result, &Size) ? WSAGetLastError() : 0;
    ok(Error == WSAEINVAL && Size == sizeof(Result), "After family mismatch %d size %d\n", Error, Size);
    Name->sa_family = Stack == V4 ? AF_INET : AF_INET6;
    ok(!bind(Socket, Name, Length), "Stack %d type %d retry failed %d\n", Stack, Type, WSAGetLastError());
    closesocket(Socket);
}

static void
CheckFlag(SOCKET Socket, int Option, int ExpectedValue)
{
    int Value = -1, Size = sizeof(Value);
    int Error = getsockopt(Socket, SOL_SOCKET, Option, (char *)&Value, &Size) ? WSAGetLastError() : 0;

    ok(!Error && Size == sizeof(Value) && Value == ExpectedValue,
       "Option %d read %d expected %d size %d error %d\n", Option, Value, ExpectedValue, Size, Error);
}

static void
CheckConflict(int Stack, int Type, int First, int Second)
{
    SOCKET Socket = OpenSocket(Stack, Type, DefaultAny);
    int One = 1, Zero = 0, High = 256, Error;

    if (Socket == INVALID_SOCKET)
        return;
    ok(!setsockopt(Socket, SOL_SOCKET, First, (char *)&One, sizeof(One)), "First option %d failed %d\n", First, WSAGetLastError());
    ok(!setsockopt(Socket, SOL_SOCKET, Second, (char *)&Zero, sizeof(Zero)), "Clearing %d failed %d\n", Second, WSAGetLastError());
    Error = setsockopt(Socket, SOL_SOCKET, Second, (char *)&High, sizeof(High)) ? WSAGetLastError() : 0;
    ok(Error == WSAEINVAL, "Stack %d type %d options %d/%d returned %d\n", Stack, Type, First, Second, Error);
    CheckFlag(Socket, First, 1);
    CheckFlag(Socket, Second, 0);
    ok(!setsockopt(Socket, SOL_SOCKET, First, (char *)&Zero, sizeof(Zero)), "Clearing %d failed %d\n", First, WSAGetLastError());
    ok(!setsockopt(Socket, SOL_SOCKET, Second, (char *)&High, sizeof(High)), "Second option %d failed %d\n", Second, WSAGetLastError());
    CheckFlag(Socket, First, 0);
    CheckFlag(Socket, Second, 1);
    closesocket(Socket);
}

static void
CheckLateOption(int Type, int Before, int Option)
{
    SOCKET Left = OpenSocket(V4, Type, Before);
    SOCKET Right = OpenSocket(V4, Type, ReuseLocal);
    SOCKADDR_INET Local;
    int Length = Address(&Local, V4, TRUE, 0);
    int One = 1, Value = -1, Size = sizeof(Value), Error;
    BOOL Conflict = (Before == ReuseLocal && Option == SO_EXCLUSIVEADDRUSE) ||
                    (Before == ExclusiveLocal && Option == SO_REUSEADDR);

    if (Left != INVALID_SOCKET && Right != INVALID_SOCKET)
    {
        Error = bind(Left, (SOCKADDR *)&Local, Length) || getsockname(Left, (SOCKADDR *)&Local, &Length);
        ok(!Error && Local.Ipv4.sin_port, "First bind failed %d\n", WSAGetLastError());
        if (!Error && Local.Ipv4.sin_port)
        {
            Error = setsockopt(Left, SOL_SOCKET, Option, (char *)&One, sizeof(One)) ? WSAGetLastError() : 0;
            ok(Error == (Conflict ? WSAEINVAL : 0), "Type %d before %d late %d returned %d\n", Type, Before, Option, Error);
            Error = getsockopt(Left, SOL_SOCKET, Option, (char *)&Value, &Size);
            ok(!Error && Value == !Conflict, "Type %d before %d late %d read %d\n", Type, Before, Option, Value);
            if (Conflict)
                CheckFlag(Left, Before == ReuseLocal ? SO_REUSEADDR : SO_EXCLUSIVEADDRUSE, 1);
            Error = bind(Right, (SOCKADDR *)&Local, Length) ? WSAGetLastError() : 0;
            ok(Error == Expected[Before][ReuseLocal], "Type %d before %d late %d share %d\n", Type, Before, Option, Error);
        }
    }
    if (Right != INVALID_SOCKET)
        closesocket(Right);
    if (Left != INVALID_SOCKET)
        closesocket(Left);
}

START_TEST(BindSharing)
{
    static const int Lengths[] = {0, 15, 16, 24, 27, 28, 29, sizeof(SOCKADDR_STORAGE)};
    WSADATA Data;
    char **Argv;
    int Argc = winetest_get_mainargs(&Argv);
    int Type, Row, Column;
    unsigned int Pair;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (Argc == 5 && !strcmp(Argv[2], "child"))
    {
        int Result = SecondBinds((HANDLE)(ULONG_PTR)_strtoui64(Argv[3], NULL, 16), (HANDLE)(ULONG_PTR)_strtoui64(Argv[4], NULL, 16));
        WSACleanup();
        exit(Result);
    }
    CheckOtherProcess();
    for (Row = V4; Row <= V6; ++Row)
    {
        CheckFamily(Row, SOCK_RAW, AF_UNSPEC);
        CheckFamily(Row, SOCK_RAW, Row == V4 ? AF_INET6 : AF_INET);
    }
    for (Type = SOCK_STREAM; Type <= SOCK_DGRAM; ++Type)
    {
        CheckBusyPort(Type);
        for (Row = V4; Row <= Dual; ++Row)
        {
            CheckFamily(Row, Type, AF_UNSPEC);
            CheckFamily(Row, Type, Row == V4 ? AF_INET6 : AF_INET);
            CheckConflict(Row, Type, SO_REUSEADDR, SO_EXCLUSIVEADDRUSE);
            CheckConflict(Row, Type, SO_EXCLUSIVEADDRUSE, SO_REUSEADDR);
        }
        for (Row = DefaultLocal; Row <= ExclusiveLocal; Row += 2)
        {
            CheckLateOption(Type, Row, SO_REUSEADDR);
            CheckLateOption(Type, Row, SO_EXCLUSIVEADDRUSE);
        }
        for (Row = V6; Row <= Dual; ++Row)
            for (Column = PlainV4; Column <= Nonlocal; ++Column)
                for (Pair = 0; Pair < ARRAYSIZE(Lengths); ++Pair)
                    CheckName(Row, Type, Column, Lengths[Pair]);
    }
    for (Pair = 0; Pair < ARRAYSIZE(Stacks); ++Pair)
        for (Type = SOCK_STREAM; Type <= SOCK_DGRAM; ++Type)
            for (Row = 0; Row < Cases; ++Row)
                for (Column = 0; Column < Cases; ++Column)
                    CheckPair(Stacks[Pair][0], Stacks[Pair][1], Type, Row, Column);
    WSACleanup();
}
