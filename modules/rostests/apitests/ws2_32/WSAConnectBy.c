/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests WSAConnectByList, WSAConnectByNameA and WSAConnectByNameW over loopback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <winnls.h>
#include <mswsock.h>

typedef BOOL (PASCAL *PWSACONNECTBYLIST)(SOCKET, PSOCKET_ADDRESS_LIST, LPDWORD, LPSOCKADDR, LPDWORD, LPSOCKADDR,
                                         const struct timeval *, LPWSAOVERLAPPED);
typedef BOOL (PASCAL *PWSACONNECTBYNAMEA)(SOCKET, LPCSTR, LPCSTR, LPDWORD, LPSOCKADDR, LPDWORD, LPSOCKADDR,
                                          const struct timeval *, LPWSAOVERLAPPED);
typedef BOOL (PASCAL *PWSACONNECTBYNAMEW)(SOCKET, LPCWSTR, LPCWSTR, LPDWORD, LPSOCKADDR, LPDWORD, LPSOCKADDR,
                                          const struct timeval *, LPWSAOVERLAPPED);

static PWSACONNECTBYLIST pWSAConnectByList;
static PWSACONNECTBYNAMEA pWSAConnectByNameA;
static PWSACONNECTBYNAMEW pWSAConnectByNameW;

typedef union _TEST_ADDRESS
{
    SOCKADDR Any;
    SOCKADDR_IN V4;
    SOCKADDR_IN6 V6;
    SOCKADDR_STORAGE Storage;
} TEST_ADDRESS, *PTEST_ADDRESS;

typedef struct _TEST_LIST
{
    SOCKET_ADDRESS_LIST List;
    SOCKET_ADDRESS Extra[3];
} TEST_LIST, *PTEST_LIST;

typedef struct _TEST_OUTPUT
{
    BOOL Result;
    INT Error;
    DWORD LocalLength;
    TEST_ADDRESS Local;
    DWORD RemoteLength;
    TEST_ADDRESS Remote;
} TEST_OUTPUT, *PTEST_OUTPUT;

static SOCKET Listener4, Listener6, Closed4, Closed6;
static TEST_ADDRESS Open4, Open6, Refused4;

static
TEST_ADDRESS
MakeV4(ULONG Address, USHORT Port)
{
    TEST_ADDRESS Result;

    ZeroMemory(&Result, sizeof(Result));
    Result.V4.sin_family = AF_INET;
    Result.V4.sin_addr.s_addr = htonl(Address);
    Result.V4.sin_port = Port;
    return Result;
}

static
TEST_ADDRESS
MakeMapped(ULONG Address, USHORT Port)
{
    TEST_ADDRESS Result;

    ZeroMemory(&Result, sizeof(Result));
    Result.V6.sin6_family = AF_INET6;
    Result.V6.sin6_port = Port;
    Address = htonl(Address);
    Result.V6.sin6_addr.u.Word[5] = 0xffff;
    CopyMemory(&Result.V6.sin6_addr.u.Byte[12], &Address, sizeof(Address));
    return Result;
}

static
PSOCKET_ADDRESS_LIST
MakeList(PTEST_LIST List, PTEST_ADDRESS Addresses, INT Count)
{
    INT i;

    ZeroMemory(List, sizeof(*List));
    List->List.iAddressCount = Count;
    for (i = 0; i < Count; i++)
    {
        List->List.Address[i].lpSockaddr = &Addresses[i].Any;
        List->List.Address[i].iSockaddrLength = Addresses[i].Any.sa_family == AF_INET ? sizeof(SOCKADDR_IN)
                                                                                    : sizeof(SOCKADDR_IN6);
    }
    return &List->List;
}

static
SOCKET
OpenSocket(INT Family, DWORD V6Only)
{
    SOCKET Socket = socket(Family, SOCK_STREAM, IPPROTO_TCP);

    ok(Socket != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Family == AF_INET6)
        ok(!setsockopt(Socket, IPPROTO_IPV6, IPV6_V6ONLY, (PCHAR)&V6Only, sizeof(V6Only)),
           "IPV6_V6ONLY failed with %d\n", WSAGetLastError());
    return Socket;
}

static
SOCKET
BindLoopback(INT Family, BOOL Listen, PTEST_ADDRESS Address)
{
    SOCKET Socket = OpenSocket(Family, TRUE);
    INT Length = Family == AF_INET ? sizeof(SOCKADDR_IN) : sizeof(SOCKADDR_IN6);

    *Address = MakeV4(INADDR_LOOPBACK, 0);
    if (Family == AF_INET6)
    {
        ZeroMemory(Address, sizeof(*Address));
        Address->V6.sin6_family = AF_INET6;
        Address->V6.sin6_addr.s6_addr[15] = 1;
    }
    ok(!bind(Socket, &Address->Any, Length), "bind failed with %d\n", WSAGetLastError());
    if (Listen)
        ok(!listen(Socket, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    ok(!getsockname(Socket, &Address->Any, &Length), "getsockname failed with %d\n", WSAGetLastError());
    return Socket;
}

static
VOID
PrepareOutput(PTEST_OUTPUT Output, DWORD LocalLength, DWORD RemoteLength)
{
    ZeroMemory(Output, sizeof(*Output));
    Output->LocalLength = LocalLength;
    Output->RemoteLength = RemoteLength;
    WSASetLastError(0xdeadbeef);
}

static
VOID
ConnectList(SOCKET Socket, PTEST_ADDRESS Addresses, INT Count, const struct timeval *Timeout, PTEST_OUTPUT Output)
{
    TEST_LIST List;

    PrepareOutput(Output, sizeof(Output->Local), sizeof(Output->Remote));
    Output->Result = pWSAConnectByList(Socket, MakeList(&List, Addresses, Count), &Output->LocalLength,
                                       &Output->Local.Any, &Output->RemoteLength, &Output->Remote.Any, Timeout, NULL);
    Output->Error = WSAGetLastError();
}

static
VOID
ConnectName(BOOL Unicode, SOCKET Socket, PCSTR Node, PCSTR Service, PTEST_OUTPUT Output)
{
    WCHAR NodeW[64], ServiceW[64];

    PrepareOutput(Output, sizeof(Output->Local), sizeof(Output->Remote));
    if (Unicode)
    {
        if (Node) MultiByteToWideChar(CP_ACP, 0, Node, -1, NodeW, ARRAYSIZE(NodeW));
        if (Service) MultiByteToWideChar(CP_ACP, 0, Service, -1, ServiceW, ARRAYSIZE(ServiceW));
        WSASetLastError(0xdeadbeef);
        Output->Result = pWSAConnectByNameW(Socket, Node ? NodeW : NULL, Service ? ServiceW : NULL,
                                            &Output->LocalLength, &Output->Local.Any,
                                            &Output->RemoteLength, &Output->Remote.Any, NULL, NULL);
    }
    else
    {
        Output->Result = pWSAConnectByNameA(Socket, Node, Service, &Output->LocalLength, &Output->Local.Any,
                                            &Output->RemoteLength, &Output->Remote.Any, NULL, NULL);
    }
    Output->Error = WSAGetLastError();
}

#define ok_failed(Output, ExpectedError) ok_failed_((Output), (ExpectedError), __LINE__)
static
VOID
ok_failed_(PTEST_OUTPUT Output, INT ExpectedError, INT Line)
{
    ok_(__FILE__, Line)(!Output->Result && Output->Error == ExpectedError, "Got %d, error %d, expected error %d\n",
                        Output->Result, Output->Error, ExpectedError);
    ok_(__FILE__, Line)(Output->LocalLength == sizeof(Output->Local) && Output->Local.Any.sa_family == 0,
                        "Local length %lu, family %u\n", Output->LocalLength, Output->Local.Any.sa_family);
    ok_(__FILE__, Line)(Output->RemoteLength == sizeof(Output->Remote) && Output->Remote.Any.sa_family == 0,
                        "Remote length %lu, family %u\n", Output->RemoteLength, Output->Remote.Any.sa_family);
}

#define CheckConnected(Socket, Listener, Output, Expected) \
    CheckConnected_((Socket), (Listener), (Output), (Expected), __LINE__)
static
VOID
CheckConnected_(SOCKET Socket, SOCKET Listener, PTEST_OUTPUT Output, PTEST_ADDRESS Expected, INT Line)
{
    INT ExpectedLength = Expected->Any.sa_family == AF_INET ? sizeof(SOCKADDR_IN) : sizeof(SOCKADDR_IN6);
    TEST_ADDRESS Name, Peer;
    INT Length;
    SOCKET Accepted;
    CHAR Data = 0;

    ok_(__FILE__, Line)(Output->Result == TRUE && Output->Error == 0, "Got %d, error %d\n",
                        Output->Result, Output->Error);
    if (!Output->Result)
        return;

    if (Output->RemoteLength != (DWORD)ExpectedLength || memcmp(&Output->Remote, Expected, ExpectedLength))
    {
        ok_(__FILE__, Line)(FALSE, "Wrong remote address, length %lu\n", Output->RemoteLength);
        return;
    }

    ok_(__FILE__, Line)(!setsockopt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0),
                        "SO_UPDATE_CONNECT_CONTEXT failed with %d\n", WSAGetLastError());

    ZeroMemory(&Name, sizeof(Name));
    Length = sizeof(Name);
    ok_(__FILE__, Line)(!getsockname(Socket, &Name.Any, &Length) && SS_PORT(&Name) != 0,
                        "Wrong socket name, error %d\n", WSAGetLastError());
    ZeroMemory(&Peer, sizeof(Peer));
    Length = sizeof(Peer);
    Accepted = accept(Listener, &Peer.Any, &Length);
    ok_(__FILE__, Line)(Accepted != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    ok_(__FILE__, Line)(SS_PORT(&Peer) == SS_PORT(&Name), "Accepted port %u, socket port %u\n",
                        ntohs(SS_PORT(&Peer)), ntohs(SS_PORT(&Name)));

    SS_PORT(&Name) = 0;
    ok_(__FILE__, Line)(Output->LocalLength == (DWORD)ExpectedLength && !memcmp(&Output->Local, &Name, ExpectedLength),
                        "Wrong local address, length %lu, port %u\n",
                        Output->LocalLength, ntohs(SS_PORT(&Output->Local)));

    ok_(__FILE__, Line)(send(Socket, "x", 1, 0) == 1, "send failed with %d\n", WSAGetLastError());
    ok_(__FILE__, Line)(recv(Accepted, &Data, 1, 0) == 1 && Data == 'x', "recv got %d, error %d\n",
                        Data, WSAGetLastError());
    closesocket(Accepted);
}

static
VOID
TestListInvalid(VOID)
{
    TEST_ADDRESS Mapped = MakeMapped(INADDR_LOOPBACK, SS_PORT(&Open4)), Name;
    TEST_OUTPUT Output;
    TEST_LIST List;
    WSAOVERLAPPED Overlapped;
    SOCKET Socket;
    INT Length = sizeof(Name);

    ZeroMemory(&Overlapped, sizeof(Overlapped));

    ConnectList(0, &Open4, 1, NULL, &Output);
    ok_failed(&Output, WSAENOTSOCK);
    ConnectList(INVALID_SOCKET, &Open4, 1, NULL, &Output);
    ok_failed(&Output, WSAENOTSOCK);

    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, &Open4, 0, NULL, &Output);
    ok_failed(&Output, WSAEINVAL);

    MakeList(&List, &Open4, 1);
    List.List.iAddressCount = -1;
    PrepareOutput(&Output, sizeof(Output.Local), sizeof(Output.Remote));
    ok(!pWSAConnectByList(Socket, &List.List, NULL, NULL, NULL, NULL, NULL, NULL), "Negative count accepted\n");
    ok_dec(WSAGetLastError(), WSAEINVAL);

    WSASetLastError(0xdeadbeef);
    ok(!pWSAConnectByList(Socket, NULL, NULL, NULL, NULL, NULL, NULL, NULL), "NULL list accepted\n");
    ok_dec(WSAGetLastError(), WSAEINVAL);

    WSASetLastError(0xdeadbeef);
    ok(!pWSAConnectByList(Socket, MakeList(&List, &Open4, 1), NULL, NULL, NULL, NULL, NULL, &Overlapped),
       "Reserved accepted\n");
    ok_dec(WSAGetLastError(), WSAEINVAL);

    WSASetLastError(0xdeadbeef);
    ok(!pWSAConnectByList(0, MakeList(&List, &Open4, 1), NULL, NULL, NULL, NULL, NULL, &Overlapped),
       "Reserved accepted\n");
    ok_dec(WSAGetLastError(), WSAENOTSOCK);

    ConnectList(Socket, &Open6, 1, NULL, &Output);
    ok_failed(&Output, WSAEINVAL);
    ok(getsockname(Socket, &Name.Any, &Length) == SOCKET_ERROR && WSAGetLastError() == WSAEINVAL,
       "The socket was bound, error %d\n", WSAGetLastError());
    closesocket(Socket);

    Socket = OpenSocket(AF_INET6, TRUE);
    ConnectList(Socket, &Mapped, 1, NULL, &Output);
    ok_failed(&Output, WSAEINVAL);
    closesocket(Socket);

    Socket = OpenSocket(AF_INET6, FALSE);
    ConnectList(Socket, &Open4, 1, NULL, &Output);
    ok_failed(&Output, WSAEINVAL);
    closesocket(Socket);

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ConnectList(Socket, &Open4, 1, NULL, &Output);
    ok_failed(&Output, WSAEINVAL);
    closesocket(Socket);
}

static
VOID
TestListConnect(VOID)
{
    TEST_ADDRESS Addresses[3], Name;
    TEST_OUTPUT Output;
    SOCKET Socket;
    INT Length;

    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, &Open4, 1, NULL, &Output);
    CheckConnected(Socket, Listener4, &Output, &Open4);
    ConnectList(Socket, &Open4, 1, NULL, &Output);
    ok_failed(&Output, WSAEISCONN);
    closesocket(Socket);

    Addresses[0] = Open6;
    Addresses[1] = Open4;
    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, Addresses, 2, NULL, &Output);
    CheckConnected(Socket, Listener4, &Output, &Open4);
    closesocket(Socket);

    Addresses[0] = MakeV4(INADDR_LOOPBACK, 0);
    Addresses[1] = MakeV4(INADDR_ANY, SS_PORT(&Open4));
    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, &Addresses[0], 1, NULL, &Output);
    ok_failed(&Output, WSAEADDRNOTAVAIL);
    closesocket(Socket);
    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, &Addresses[1], 1, NULL, &Output);
    ok_failed(&Output, WSAEADDRNOTAVAIL);
    closesocket(Socket);
    Addresses[2] = Open4;
    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, Addresses, 3, NULL, &Output);
    CheckConnected(Socket, Listener4, &Output, &Open4);
    closesocket(Socket);

    /* A port the caller bound is reported, unlike the one the function picks */
    Name = MakeV4(INADDR_LOOPBACK + 1, 0);
    Length = sizeof(Name.V4);
    Socket = OpenSocket(AF_INET, FALSE);
    ok(!bind(Socket, &Name.Any, Length), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Socket, &Name.Any, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ConnectList(Socket, &Open4, 1, NULL, &Output);
    ok(Output.Result && Output.Error == 0, "Got %d, error %d\n", Output.Result, Output.Error);
    ok_dec(Output.LocalLength, sizeof(Name.V4));
    ok(!memcmp(&Output.Local, &Name, sizeof(Name.V4)), "Local port %u, bound to %u\n",
       ntohs(Output.Local.V4.sin_port), ntohs(Name.V4.sin_port));
    if (Output.Result) closesocket(accept(Listener4, NULL, NULL));
    closesocket(Socket);
}

static
VOID
TestListRefused(VOID)
{
    TEST_ADDRESS Addresses[2];
    TEST_OUTPUT Output;
    SOCKET Socket;

    Addresses[0] = Refused4;
    Addresses[1] = Open4;
    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, Addresses, 2, NULL, &Output);
    CheckConnected(Socket, Listener4, &Output, &Open4);
    closesocket(Socket);

    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, &Refused4, 1, NULL, &Output);
    ok_failed(&Output, WSAECONNREFUSED);
    Output.Result = !connect(Socket, &Open4.Any, sizeof(Open4.V4));
    ok(Output.Result, "connect after a refusal failed with %d\n", WSAGetLastError());
    if (Output.Result) closesocket(accept(Listener4, NULL, NULL));
    closesocket(Socket);
}

static
VOID
TestDualStack(VOID)
{
    TEST_ADDRESS Mapped = MakeMapped(INADDR_LOOPBACK, SS_PORT(&Open4)), Addresses[2];
    TEST_OUTPUT Output;
    CHAR Port[8];
    SOCKET Socket;
    INT Unicode;

    Socket = OpenSocket(AF_INET6, FALSE);
    ConnectList(Socket, &Mapped, 1, NULL, &Output);
    CheckConnected(Socket, Listener4, &Output, &Mapped);
    closesocket(Socket);

    /* The addresses are sorted: ::1 comes before ::ffff:127.0.0.1 */
    Addresses[0] = Mapped;
    Addresses[1] = Open6;
    Socket = OpenSocket(AF_INET6, FALSE);
    ConnectList(Socket, Addresses, 2, NULL, &Output);
    CheckConnected(Socket, Listener6, &Output, &Open6);
    closesocket(Socket);

    for (Unicode = 0; Unicode < 2; Unicode++)
    {
        sprintf(Port, "%u", ntohs(SS_PORT(&Open6)));
        Socket = OpenSocket(AF_INET6, TRUE);
        ConnectName(Unicode, Socket, "localhost", Port, &Output);
        CheckConnected(Socket, Listener6, &Output, &Open6);
        closesocket(Socket);

        /* Closed6 holds this port of ::1 without listening */
        sprintf(Port, "%u", ntohs(SS_PORT(&Open4)));
        Socket = OpenSocket(AF_INET6, FALSE);
        ConnectName(Unicode, Socket, "localhost", Port, &Output);
        CheckConnected(Socket, Listener4, &Output, &Mapped);
        closesocket(Socket);

        Socket = OpenSocket(AF_INET6, FALSE);
        ConnectName(Unicode, Socket, "127.0.0.1", Port, &Output);
        CheckConnected(Socket, Listener4, &Output, &Mapped);
        closesocket(Socket);

        Socket = OpenSocket(AF_INET6, TRUE);
        ConnectName(Unicode, Socket, "127.0.0.1", Port, &Output);
        ok_failed(&Output, WSAHOST_NOT_FOUND);
        closesocket(Socket);
    }
}

static
VOID
TestName(BOOL Unicode)
{
    TEST_OUTPUT Output;
    WSAOVERLAPPED Overlapped;
    CHAR Port[8];
    SOCKET Socket;
    BOOL Result;

    sprintf(Port, "%u", ntohs(SS_PORT(&Open4)));
    ZeroMemory(&Overlapped, sizeof(Overlapped));

    Socket = OpenSocket(AF_INET, FALSE);
    ConnectName(Unicode, Socket, "localhost", Port, &Output);
    CheckConnected(Socket, Listener4, &Output, &Open4);
    closesocket(Socket);

    Socket = OpenSocket(AF_INET, FALSE);
    ConnectName(Unicode, Socket, "127.0.0.1", Port, &Output);
    CheckConnected(Socket, Listener4, &Output, &Open4);
    closesocket(Socket);

    /* Only the ANSI function looks at the names before the socket */
    ConnectName(Unicode, 0, NULL, Port, &Output);
    ok_failed(&Output, Unicode ? WSAENOTSOCK : WSAEINVAL);
    ConnectName(Unicode, 0, "localhost", NULL, &Output);
    ok_failed(&Output, Unicode ? WSAENOTSOCK : WSAEINVAL);
    ConnectName(Unicode, 0, "localhost", Port, &Output);
    ok_failed(&Output, WSAENOTSOCK);
    ConnectName(Unicode, INVALID_SOCKET, "no such name", Port, &Output);
    ok_failed(&Output, WSAENOTSOCK);

    Socket = OpenSocket(AF_INET, FALSE);
    WSASetLastError(0xdeadbeef);
    if (Unicode)
        Result = pWSAConnectByNameW(Socket, L"localhost", L"1", NULL, NULL, NULL, NULL, NULL, &Overlapped);
    else
        Result = pWSAConnectByNameA(Socket, "localhost", "1", NULL, NULL, NULL, NULL, NULL, &Overlapped);
    ok(!Result, "Reserved accepted\n");
    ok_dec(WSAGetLastError(), WSAEINVAL);

    ConnectName(Unicode, Socket, NULL, Port, &Output);
    ok_failed(&Output, WSAEINVAL);
    ConnectName(Unicode, Socket, "localhost", NULL, &Output);
    ok_failed(&Output, WSAEINVAL);
    ConnectName(Unicode, Socket, "::1", Port, &Output);
    ok_failed(&Output, WSAHOST_NOT_FOUND);
    ConnectName(Unicode, Socket, "localhost", "nosuchservice", &Output);
    ok_failed(&Output, WSATYPE_NOT_FOUND);
    ConnectName(Unicode, Socket, "127.0.0.1", "0", &Output);
    ok_failed(&Output, WSAEHOSTUNREACH);
    closesocket(Socket);

    Socket = OpenSocket(AF_INET, FALSE);
    ConnectName(Unicode, Socket, "0.0.0.0", Port, &Output);
    ok_failed(&Output, WSAEHOSTUNREACH);
    closesocket(Socket);

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ConnectName(Unicode, Socket, "localhost", Port, &Output);
    ok_failed(&Output, WSAEINVAL);
    closesocket(Socket);
}

static
VOID
TestBuffers(VOID)
{
    static const struct
    {
        DWORD LocalLength, RemoteLength;
        BOOL Result;
        BOOL RemoteFilled;
    } Cases[] =
    {
        { sizeof(SOCKADDR_IN), sizeof(SOCKADDR_IN), TRUE, TRUE },
        { sizeof(SOCKADDR_IN) - 1, sizeof(SOCKADDR_IN), FALSE, TRUE },
        { sizeof(SOCKADDR_IN), sizeof(SOCKADDR_IN) - 1, FALSE, FALSE },
        { 0, 0, FALSE, FALSE },
    };
    TEST_LIST List;
    TEST_OUTPUT Output;
    SOCKET Socket;
    BOOL Connected;
    ULONG i;

    MakeList(&List, &Open4, 1);
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Socket = OpenSocket(AF_INET, FALSE);
        PrepareOutput(&Output, Cases[i].LocalLength, Cases[i].RemoteLength);
        Output.Result = pWSAConnectByList(Socket, &List.List, &Output.LocalLength, &Output.Local.Any,
                                          &Output.RemoteLength, &Output.Remote.Any, NULL, NULL);
        Output.Error = WSAGetLastError();
        ok(Output.Result == Cases[i].Result, "%lu: got %d\n", i, Output.Result);
        ok(Output.Error == (Cases[i].Result ? 0 : WSAEFAULT), "%lu: error %d\n", i, Output.Error);
        ok(Output.LocalLength == Cases[i].LocalLength, "%lu: local length %lu\n", i, Output.LocalLength);
        ok(Output.RemoteLength == Cases[i].RemoteLength, "%lu: remote length %lu\n", i, Output.RemoteLength);
        ok(Output.Local.Any.sa_family == (Cases[i].Result ? AF_INET : 0), "%lu: local family %u\n",
           i, Output.Local.Any.sa_family);
        ok(Output.Remote.Any.sa_family == (Cases[i].RemoteFilled ? AF_INET : 0), "%lu: remote family %u\n",
           i, Output.Remote.Any.sa_family);

        /* The connection stays even when an address does not fit */
        Connected = !setsockopt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0);
        ok(Connected, "%lu: SO_UPDATE_CONNECT_CONTEXT failed with %d\n", i, WSAGetLastError());
        if (Connected) closesocket(accept(Listener4, NULL, NULL));
        closesocket(Socket);
    }

    Socket = OpenSocket(AF_INET, FALSE);
    PrepareOutput(&Output, 7, 7);
    Connected = pWSAConnectByList(Socket, &List.List, &Output.LocalLength, NULL, &Output.RemoteLength, NULL, NULL, NULL);
    ok(Connected, "Lengths without buffers, error %d\n", WSAGetLastError());
    ok_dec(Output.LocalLength, 7);
    ok_dec(Output.RemoteLength, 7);
    if (Connected) closesocket(accept(Listener4, NULL, NULL));
    closesocket(Socket);

    Socket = OpenSocket(AF_INET, FALSE);
    PrepareOutput(&Output, 0, 0);
    Connected = pWSAConnectByList(Socket, &List.List, NULL, &Output.Local.Any, NULL, &Output.Remote.Any, NULL, NULL);
    ok(Connected, "Buffers without lengths, error %d\n", WSAGetLastError());
    ok_dec(Output.Local.Any.sa_family, 0);
    ok_dec(Output.Remote.Any.sa_family, 0);
    if (Connected) closesocket(accept(Listener4, NULL, NULL));
    closesocket(Socket);
}

static
VOID
TestSocketModes(VOID)
{
    TEST_OUTPUT Output;
    SOCKET Socket, Accepted;
    HANDLE Port;
    ULONG_PTR Key;
    LPOVERLAPPED Overlapped = NULL;
    ULONG NonBlocking = TRUE;
    DWORD Transferred;
    CHAR Data;

    Socket = OpenSocket(AF_INET, FALSE);
    ok(!ioctlsocket(Socket, FIONBIO, &NonBlocking), "FIONBIO failed with %d\n", WSAGetLastError());
    ConnectList(Socket, &Open4, 1, NULL, &Output);
    ok(Output.Result && Output.Error == 0, "Got %d, error %d\n", Output.Result, Output.Error);
    ok(!setsockopt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0),
       "SO_UPDATE_CONNECT_CONTEXT failed with %d\n", WSAGetLastError());
    if (!Output.Result)
    {
        closesocket(Socket);
        return;
    }
    Accepted = accept(Listener4, NULL, NULL);
    ok(recv(Socket, &Data, 1, 0) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK,
       "The socket is no longer nonblocking, error %d\n", WSAGetLastError());
    closesocket(Accepted);
    closesocket(Socket);

    Socket = OpenSocket(AF_INET, FALSE);
    Port = CreateIoCompletionPort((HANDLE)Socket, NULL, 7, 0);
    ok(Port != NULL, "CreateIoCompletionPort failed with %lu\n", GetLastError());
    ConnectList(Socket, &Open4, 1, NULL, &Output);
    ok(Output.Result && Output.Error == 0, "Got %d, error %d\n", Output.Result, Output.Error);
    ok(!GetQueuedCompletionStatus(Port, &Transferred, &Key, &Overlapped, 0) && Overlapped == NULL,
       "A packet reached the completion port of the caller\n");
    if (Output.Result) closesocket(accept(Listener4, NULL, NULL));
    closesocket(Socket);
    CloseHandle(Port);
}

static
VOID
NTAPI
WaitForNextTick(ULONG_PTR Parameter)
{
    ULONGLONG Start = GetTickCount64();

    while (GetTickCount64() == Start)
        YieldProcessor();
}

static
VOID
TestTimeout(VOID)
{
    enum { RefusedCount = 100 };
    TEST_ADDRESS Addresses[2];
    TEST_OUTPUT Output;
    PSOCKET_ADDRESS_LIST List;
    struct timeval Timeout;
    SOCKET Socket;
    INT i;

    /* Less than a millisecond is no limit */
    Addresses[0] = Refused4;
    Addresses[1] = Open4;
    Timeout.tv_sec = 0;
    Timeout.tv_usec = 999;
    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, Addresses, 2, &Timeout, &Output);
    ok(Output.Result && Output.Error == 0, "Got %d, error %d\n", Output.Result, Output.Error);
    if (Output.Result) closesocket(accept(Listener4, NULL, NULL));
    closesocket(Socket);

    /* The limit does not stop the only attempt */
    Timeout.tv_usec = 1000;
    Socket = OpenSocket(AF_INET, FALSE);
    ConnectList(Socket, &Refused4, 1, &Timeout, &Output);
    ok_failed(&Output, WSAECONNREFUSED);
    closesocket(Socket);

    /* The limit is checked between attempts; the APC passes it when refusals take no time */
    List = calloc(1, FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address[RefusedCount + 1]));
    ok(List != NULL, "calloc failed\n");
    if (!List)
        return;
    for (i = 0; i <= RefusedCount; i++)
    {
        List->Address[i].lpSockaddr = i < RefusedCount ? &Refused4.Any : &Open4.Any;
        List->Address[i].iSockaddrLength = sizeof(SOCKADDR_IN);
    }
    List->iAddressCount = RefusedCount + 1;
    Socket = OpenSocket(AF_INET, FALSE);
    ok(QueueUserAPC(WaitForNextTick, GetCurrentThread(), 0), "QueueUserAPC failed with %lu\n", GetLastError());
    PrepareOutput(&Output, sizeof(Output.Local), sizeof(Output.Remote));
    Output.Result = pWSAConnectByList(Socket, List, &Output.LocalLength, &Output.Local.Any,
                                      &Output.RemoteLength, &Output.Remote.Any, &Timeout, NULL);
    Output.Error = WSAGetLastError();
    ok_failed(&Output, WSAETIMEDOUT);
    SleepEx(0, TRUE);
    closesocket(Socket);
    free(List);
}

START_TEST(WSAConnectBy)
{
    WSADATA WsaData;
    HMODULE Ws2_32 = GetModuleHandleW(L"ws2_32.dll");
    INT ErrorList, ErrorA, ErrorW;
    TEST_ADDRESS Address;

    pWSAConnectByList = (PWSACONNECTBYLIST)GetProcAddress(Ws2_32, "WSAConnectByList");
    pWSAConnectByNameA = (PWSACONNECTBYNAMEA)GetProcAddress(Ws2_32, "WSAConnectByNameA");
    pWSAConnectByNameW = (PWSACONNECTBYNAMEW)GetProcAddress(Ws2_32, "WSAConnectByNameW");
    if (!pWSAConnectByList || !pWSAConnectByNameA || !pWSAConnectByNameW)
    {
        ok(FALSE, "WSAConnectBy functions missing\n");
        return;
    }

    WSASetLastError(0xdeadbeef);
    ok(!pWSAConnectByList(0, NULL, NULL, NULL, NULL, NULL, NULL, NULL), "WSAConnectByList before WSAStartup\n");
    ErrorList = WSAGetLastError();
    ok_dec(ErrorList, WSANOTINITIALISED);
    WSASetLastError(0xdeadbeef);
    ok(!pWSAConnectByNameA(0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL), "WSAConnectByNameA before WSAStartup\n");
    ErrorA = WSAGetLastError();
    ok_dec(ErrorA, WSANOTINITIALISED);
    WSASetLastError(0xdeadbeef);
    ok(!pWSAConnectByNameW(0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL), "WSAConnectByNameW before WSAStartup\n");
    ErrorW = WSAGetLastError();
    ok_dec(ErrorW, WSANOTINITIALISED);
    if (ErrorList == (INT)0xdeadbeef || ErrorA == (INT)0xdeadbeef || ErrorW == (INT)0xdeadbeef)
    {
        skip("WSAConnectBy functions are stubs\n");
        return;
    }

    ok_dec(WSAStartup(MAKEWORD(2, 2), &WsaData), 0);
    Listener4 = BindLoopback(AF_INET, TRUE, &Open4);
    Listener6 = BindLoopback(AF_INET6, TRUE, &Open6);
    Closed4 = BindLoopback(AF_INET, FALSE, &Refused4);
    Address = Open6;
    SS_PORT(&Address) = SS_PORT(&Open4);
    Closed6 = OpenSocket(AF_INET6, TRUE);
    ok(!bind(Closed6, &Address.Any, sizeof(Address.V6)), "bind failed with %d\n", WSAGetLastError());

    TestListInvalid();
    TestListConnect();
    TestListRefused();
    TestDualStack();
    TestName(FALSE);
    TestName(TRUE);
    TestBuffers();
    TestSocketModes();
    TestTimeout();

    closesocket(Closed6);
    closesocket(Closed4);
    closesocket(Listener6);
    closesocket(Listener4);
    ok_dec(WSACleanup(), 0);
}
