/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the library itself decides about a socket call: last error, thread options, protocol infos, exceptions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <winuser.h>

#define BAD ((PVOID)(ULONG_PTR)0x10)
#ifndef SO_OPENTYPE
#define SO_OPENTYPE 0x7008
#endif
#define CHECK(Expected, Call) \
    do \
    { \
        int Seen; \
        WSASetLastError(77); \
        Seen = (Call) ? WSAGetLastError() : NO_ERROR; \
        ok(Seen == (Expected), "%s: error %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)
/* The test functions change the last error themselves */
#define LAST_ERROR(Expected, Call) \
    do \
    { \
        int Seen; \
        BOOL Failed; \
        WSASetLastError(77); \
        Failed = (Call) != 0; \
        Seen = WSAGetLastError(); \
        ok(!Failed, "%s failed: %d\n", #Call, Seen); \
        ok(Seen == (Expected), "%s: last error %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)

/* A call that succeeds clears the last error */
static VOID
LastErrors(VOID)
{
    struct sockaddr_in Name = { AF_INET };
    SOCKET Listener = INVALID_SOCKET, Client = INVALID_SOCKET, Server = INVALID_SOCKET;
    int Length = sizeof(Name), Value = 1;
    struct timeval Second = { 1, 0 };
    WSAOVERLAPPED Overlapped = { 0 };
    WSANETWORKEVENTS Events;
    WSAEVENT Event = WSACreateEvent();
    DWORD Bytes, Flags = 0;
    WSAPOLLFD Entry;
    u_long On = 0;
    CHAR Byte = 'x';
    WSABUF Buffer = { 1, &Byte };
    fd_set Set;

    Name.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    LAST_ERROR(77, htons(1) != 0x100);
    LAST_ERROR(0, (Listener = socket(AF_INET, SOCK_STREAM, 0)) == INVALID_SOCKET);
    LAST_ERROR(0, (Client = WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED)) == INVALID_SOCKET);
    LAST_ERROR(0, bind(Listener, (struct sockaddr *)&Name, sizeof(Name)));
    LAST_ERROR(0, listen(Listener, 2));
    LAST_ERROR(0, getsockname(Listener, (struct sockaddr *)&Name, &Length));
    LAST_ERROR(0, connect(Client, (struct sockaddr *)&Name, sizeof(Name)));
    LAST_ERROR(0, (Server = accept(Listener, NULL, NULL)) == INVALID_SOCKET);
    LAST_ERROR(0, getpeername(Client, (struct sockaddr *)&Name, &Length));
    LAST_ERROR(0, setsockopt(Client, SOL_SOCKET, SO_KEEPALIVE, (char *)&Value, sizeof(Value)));
    Length = sizeof(Value);
    LAST_ERROR(0, getsockopt(Client, SOL_SOCKET, SO_KEEPALIVE, (char *)&Value, &Length));
    LAST_ERROR(0, send(Server, "ab", 2, 0) != 2);
    FD_ZERO(&Set);
    FD_SET(Client, &Set);
    LAST_ERROR(0, select(0, &Set, NULL, NULL, &Second) != 1);
    Entry.fd = Client;
    Entry.events = POLLIN;
    LAST_ERROR(0, WSAPoll(&Entry, 1, 1000) != 1);
    LAST_ERROR(0, recv(Client, &Byte, 1, 0) != 1);
    LAST_ERROR(0, WSARecv(Client, &Buffer, 1, &Bytes, &Flags, &Overlapped, NULL));
    LAST_ERROR(0, !WSAGetOverlappedResult(Client, &Overlapped, &Bytes, FALSE, &Flags));
    LAST_ERROR(0, WSAEventSelect(Client, Event, FD_READ));
    LAST_ERROR(0, WSAEnumNetworkEvents(Client, Event, &Events));
    LAST_ERROR(0, WSAEventSelect(Client, NULL, 0));
    LAST_ERROR(0, WSAAsyncSelect(Client, GetDesktopWindow(), 0, 0));
    LAST_ERROR(0, ioctlsocket(Client, FIONBIO, &On));
    LAST_ERROR(0, shutdown(Client, SD_SEND));
    LAST_ERROR(0, closesocket(Server));
    LAST_ERROR(0, closesocket(Client));
    closesocket(Listener);
    WSACloseEvent(Event);
}

static VOID
OpenType(VOID)
{
    int Value = 0x20, Length = 8;

    CHECK(NO_ERROR, setsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (char *)&Value, sizeof(Value)));
    Value = 0;
    CHECK(NO_ERROR, getsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (char *)&Value, &Length));
    ok(Value == 0x20 && Length == sizeof(Value), "value %#x, length %d\n", Value, Length);
    CHECK(WSAEFAULT, setsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (char *)&Value, 3));
    CHECK(WSAEFAULT, setsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, BAD, sizeof(Value)));
    CHECK(WSAEFAULT, getsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, BAD, &Length));
    CHECK(WSAEFAULT, getsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (char *)&Value, NULL));
    CHECK(WSAEFAULT, getsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (char *)&Value, BAD));
    Length = 3;
    CHECK(WSAEFAULT, getsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (char *)&Value, &Length));
    ok(Length == 3, "length %d\n", Length);
    Value = 0;
    CHECK(NO_ERROR, setsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (char *)&Value, sizeof(Value)));
}

static VOID
ProtocolInfos(VOID)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, 0), Other;
    WSAPROTOCOL_INFOA Info[2];
    int Length = sizeof(Info);

    CHECK(NO_ERROR, getsockopt(Socket, SOL_SOCKET, SO_PROTOCOL_INFOA, (char *)Info, &Length));
    ok(Length == sizeof(Info), "length %d\n", Length);
    ok(Info[0].iAddressFamily == AF_INET && Info[0].iSocketType == SOCK_DGRAM, "family %d, type %d\n", Info[0].iAddressFamily,
       Info[0].iSocketType);
    Length = 8;
    CHECK(WSAEFAULT, getsockopt(Socket, SOL_SOCKET, SO_PROTOCOL_INFOA, (char *)Info, &Length));
    ok(Length == sizeof(Info[0]), "length %d\n", Length);
    Length = 8;
    CHECK(WSAEFAULT, getsockopt(Socket, SOL_SOCKET, SO_PROTOCOL_INFOA, NULL, &Length));
    ok(Length == sizeof(Info[0]), "length %d\n", Length);
    CHECK(WSAEFAULT, getsockopt(Socket, SOL_SOCKET, SO_PROTOCOL_INFOA, BAD, &Length));
    CHECK(WSAEFAULT, getsockopt(Socket, SOL_SOCKET, SO_PROTOCOL_INFOA, (char *)Info, BAD));
    CHECK(WSAEFAULT, getsockopt(Socket, SOL_SOCKET, SO_PROTOCOL_INFOA, (char *)Info, NULL));

    Other = WSASocketA(FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, Info, 0, 0);
    ok(Other != INVALID_SOCKET, "WSASocketA failed: %d\n", WSAGetLastError());
    closesocket(Other);
    CHECK(WSAEFAULT, WSASocketA(AF_INET, SOCK_DGRAM, 0, BAD, 0, 0) == INVALID_SOCKET);
    CHECK(WSAEFAULT, WSASocketW(AF_INET, SOCK_DGRAM, 0, BAD, 0, 0) == INVALID_SOCKET);
    CHECK(WSAENOTSOCK, setsockopt(INVALID_SOCKET, SOL_SOCKET, SO_BROADCAST, NULL, 4));
    CHECK(WSAENOTSOCK, getsockname(INVALID_SOCKET, NULL, NULL));
    closesocket(Socket);
}

/* The socket is as good after the exception as it was before */
static VOID
RaisingBind(VOID)
{
    struct sockaddr_in Name = { AF_INET };
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, 0);
    BOOL Raised = FALSE;

    _SEH2_TRY
    {
        bind(Socket, BAD, sizeof(Name));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Raised = _SEH2_GetExceptionCode() == STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;
    ok(Raised, "no exception\n");
    Name.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(NO_ERROR, bind(Socket, (struct sockaddr *)&Name, sizeof(Name)));
    CHECK(NO_ERROR, closesocket(Socket));
    CHECK(WSAENOTSOCK, closesocket(Socket));
}

/* What a receive without data leaves in the caller's variables */
static VOID
NoData(VOID)
{
    struct sockaddr_in Name = { AF_INET };
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, 0);
    DWORD Bytes = 77, Flags = MSG_PEEK;
    u_long On = 1;
    CHAR Byte;
    WSABUF Buffer = { 1, &Byte };

    Name.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(Socket, (struct sockaddr *)&Name, sizeof(Name));
    ioctlsocket(Socket, FIONBIO, &On);
    CHECK(WSAEWOULDBLOCK, WSARecv(Socket, &Buffer, 1, &Bytes, &Flags, NULL, NULL));
    ok(Bytes == 77 && Flags == 0, "%lu bytes, flags %#lx\n", Bytes, Flags);
    CHECK(WSAEOPNOTSUPP, recv(Socket, &Byte, 1, MSG_OOB) < 0);
    closesocket(Socket);
}

START_TEST(SocketCalls)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    LastErrors();
    OpenType();
    ProtocolInfos();
    RaisingBind();
    NoData();
    WSACleanup();
}
