/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which socket calls raise an exception for a bad pointer, and which return an error
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <pseh/pseh2.h>

#define BAD ((PVOID)(ULONG_PTR)0x10)

/* Stores what a call did: an exception code, or its error with the result in front */
#define RUN(Seen, Call) \
    do \
    { \
        WSASetLastError(0); \
        _SEH2_TRY \
        { \
            Seen = (Call) ? WSAGetLastError() : NO_ERROR; \
        } \
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER) \
        { \
            Seen = _SEH2_GetExceptionCode(); \
        } \
        _SEH2_END; \
    } while (0)

#define CHECK(Expected, Call) \
    do \
    { \
        LONG Seen; \
        RUN(Seen, Call); \
        ok(Seen == (LONG)(Expected), "%s: %#lx, expected %#lx\n", #Call, Seen, (LONG)(Expected)); \
    } while (0)

START_TEST(BadPointers)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    SOCKET Stream, Datagram, Fresh, Listener;
    struct timeval Now = { 0, 0 };
    WSADATA Data;
    WSABUF Buffer = { 4, BAD };
    DWORD Bytes, Flags = 0;
    fd_set Set;
    CHAR Byte = 0;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Listener = TcpSocket();
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) && !listen(Listener, 5) &&
       !getsockname(Listener, (struct sockaddr *)&Address, &Length), "no listener, %d\n", WSAGetLastError());
    Stream = TcpSocket();
    ok(!connect(Stream, (struct sockaddr *)&Address, sizeof(Address)), "no connection, %d\n", WSAGetLastError());
    Datagram = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Fresh = TcpSocket();

    CHECK(STATUS_ACCESS_VIOLATION, bind(Fresh, BAD, sizeof(Address)));
    CHECK(WSAEFAULT, bind(Fresh, NULL, sizeof(Address)));
    CHECK(WSAEFAULT, bind(Fresh, BAD, 4));
    CHECK(WSAEFAULT, connect(Fresh, BAD, sizeof(Address)));
    CHECK(WSAEFAULT, connect(Fresh, NULL, sizeof(Address)));
    CHECK(WSAEFAULT, connect(Fresh, BAD, 4));
    CHECK(WSAEFAULT, connect(Datagram, BAD, sizeof(Address)));
    CHECK(WSAEFAULT, getsockname(Listener, BAD, &Length));
    CHECK(WSAEFAULT, getsockname(Listener, (struct sockaddr *)&Address, BAD));
    CHECK(WSAEFAULT, getpeername(Stream, BAD, &Length));
    CHECK(WSAEFAULT, getpeername(Stream, (struct sockaddr *)&Address, BAD));
    CHECK(WSAEFAULT, setsockopt(Fresh, SOL_SOCKET, SO_REUSEADDR, BAD, 4));
    CHECK(WSAEFAULT, setsockopt(Fresh, SOL_SOCKET, SO_RCVBUF, BAD, 4));
    CHECK(WSAEFAULT, setsockopt(Fresh, IPPROTO_TCP, TCP_NODELAY, BAD, 4));
    CHECK(WSAEFAULT, getsockopt(Fresh, SOL_SOCKET, SO_RCVBUF, BAD, &Length));
    CHECK(WSAEFAULT, getsockopt(Fresh, SOL_SOCKET, SO_RCVBUF, &Byte, BAD));
    CHECK(WSAEFAULT, ioctlsocket(Fresh, FIONBIO, BAD));
    CHECK(WSAEFAULT, ioctlsocket(Stream, FIONREAD, BAD));
    CHECK(WSAEFAULT, send(Stream, BAD, 4, 0));
    CHECK(WSAEFAULT, WSASend(Stream, &Buffer, 1, &Bytes, 0, NULL, NULL));
    CHECK(WSAEFAULT, WSASend(Stream, BAD, 1, &Bytes, 0, NULL, NULL));
    CHECK(WSAEFAULT, sendto(Datagram, &Byte, 1, 0, BAD, sizeof(Address)));
    CHECK(WSAEFAULT, sendto(Datagram, BAD, 4, 0, (struct sockaddr *)&Address, sizeof(Address)));
    CHECK(WSAEFAULT, WSARecv(Stream, BAD, 1, &Bytes, &Flags, NULL, NULL));
    Buffer.buf = &Byte;
    Buffer.len = 1;
    CHECK(WSAEFAULT, WSASend(Stream, &Buffer, 1, BAD, 0, NULL, NULL));
    CHECK(WSAEFAULT, WSARecv(Stream, &Buffer, 1, &Bytes, BAD, NULL, NULL));
    FD_ZERO(&Set);
    FD_SET(Stream, &Set);
    CHECK(WSAEFAULT, select(0, BAD, NULL, NULL, &Now) == SOCKET_ERROR);
    CHECK(WSAEFAULT, select(0, &Set, NULL, NULL, BAD) == SOCKET_ERROR);
    CHECK(WSAEFAULT, WSAEnumNetworkEvents(Stream, NULL, BAD));
    CHECK(WSAEFAULT, accept(Listener, BAD, &Length) == INVALID_SOCKET);
    CHECK(WSAEFAULT, WSAConnect(Fresh, BAD, sizeof(Address), NULL, NULL, NULL, NULL));
    CHECK(WSAEFAULT, getsockname(Listener, (struct sockaddr *)&Address, NULL));
    CHECK(WSAEFAULT, getpeername(Stream, (struct sockaddr *)&Address, NULL));
    Length = sizeof(WSAPROTOCOL_INFOA);
    CHECK(WSAEFAULT, getsockopt(Fresh, SOL_SOCKET, SO_PROTOCOL_INFOA, BAD, &Length));
    CHECK(WSAEFAULT, getsockopt(Fresh, SOL_SOCKET, SO_PROTOCOL_INFOA, (PCHAR)&Data, BAD));
    CHECK(WSAEFAULT, getsockopt(Fresh, SOL_SOCKET, SO_OPENTYPE, BAD, &Length));
    CHECK(WSAEFAULT, getsockopt(Fresh, SOL_SOCKET, SO_OPENTYPE, &Byte, BAD));
    CHECK(WSAEFAULT, setsockopt(Fresh, SOL_SOCKET, SO_OPENTYPE, BAD, 4));
    CHECK(WSAENOTSOCK, setsockopt(INVALID_SOCKET, SOL_SOCKET, SO_REUSEADDR, NULL, 4));
    Length = sizeof(Address);
    Flags = 0;
    CHECK(NO_ERROR, sendto(Datagram, &Byte, 1, 0, (struct sockaddr *)&Address, sizeof(Address)) != 1);
    CHECK(WSAEFAULT, recvfrom(Datagram, &Byte, 1, 0, BAD, &Length) < 0);
    CHECK(WSAEFAULT, recvfrom(Datagram, &Byte, 1, 0, (struct sockaddr *)&Address, BAD) < 0);
    CHECK(WSAEFAULT, WSARecvFrom(Datagram, &Buffer, 1, &Bytes, BAD, NULL, NULL, NULL, NULL));
    CHECK(WSAEFAULT, WSARecvFrom(Datagram, BAD, 1, &Bytes, &Flags, NULL, NULL, NULL, NULL));
    CHECK(WSAEFAULT, WSASendTo(Datagram, BAD, 1, &Bytes, 0, (struct sockaddr *)&Address, sizeof(Address), NULL, NULL));
    CHECK(WSAEFAULT, WSASend(Stream, &Buffer, 1, &Bytes, 0, BAD, NULL));
    CHECK(WSAEFAULT, WSARecv(Stream, &Buffer, 1, &Bytes, &Flags, BAD, NULL));
    CHECK(WSAEFAULT, WSARecvFrom(Datagram, &Buffer, 1, &Bytes, &Flags, NULL, NULL, BAD, NULL));
    CHECK(WSAEFAULT, !WSAGetOverlappedResult(Stream, BAD, &Bytes, FALSE, &Flags));
    CHECK(WSAEFAULT, WSASendMsg(Datagram, BAD, 0, &Bytes, NULL, NULL));
    CHECK(WSAEFAULT, WSAPoll(BAD, 1, 0) == SOCKET_ERROR);
    CHECK(WSAEFAULT, select(0, NULL, BAD, NULL, &Now) == SOCKET_ERROR);
    CHECK(WSAEFAULT, select(0, NULL, NULL, BAD, &Now) == SOCKET_ERROR);

    Buffer.buf = NULL;
    Buffer.len = 4;
    CHECK(WSAEFAULT, sendto(Datagram, NULL, 4, 0, (struct sockaddr *)&Address, sizeof(Address)) < 0);
    CHECK(WSAEFAULT, send(Stream, NULL, 4, 0) < 0);
    CHECK(WSAEFAULT, WSASend(Stream, &Buffer, 1, &Bytes, 0, NULL, NULL));

    closesocket(Fresh);
    closesocket(Datagram);
    closesocket(Stream);
    closesocket(Listener);
    WSACleanup();
}
