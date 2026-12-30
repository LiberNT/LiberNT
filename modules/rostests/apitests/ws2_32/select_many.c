/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests select with more sockets than FD_SETSIZE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

#define SOCKET_COUNT 100
#define READY_INDEX 80

typedef struct _LARGE_FD_SET
{
    u_int fd_count;
    SOCKET fd_array[SOCKET_COUNT];
} LARGE_FD_SET;

static
VOID
FillSet(
    _Out_ LARGE_FD_SET *Set,
    _In_reads_(SOCKET_COUNT) const SOCKET *Sockets)
{
    ULONG i;

    Set->fd_count = SOCKET_COUNT;
    for (i = 0; i < SOCKET_COUNT; i++)
        Set->fd_array[i] = Sockets[i];
}

START_TEST(select_many)
{
    SOCKET Sockets[SOCKET_COUNT];
    struct sockaddr_in Address;
    LARGE_FD_SET Set;
    struct timeval Timeout;
    WSADATA WsaData;
    int AddressLength;
    int Result;
    ULONG Created, i;
    char Byte = 'S';

    Result = WSAStartup(MAKEWORD(2, 2), &WsaData);
    if (Result != 0)
    {
        skip("WSAStartup failed with %d\n", Result);
        return;
    }

    for (Created = 0; Created < SOCKET_COUNT; Created++)
    {
        Sockets[Created] = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (Sockets[Created] == INVALID_SOCKET)
            break;

        ZeroMemory(&Address, sizeof(Address));
        Address.sin_family = AF_INET;
        Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(Sockets[Created], (struct sockaddr *)&Address, sizeof(Address)) == SOCKET_ERROR)
        {
            closesocket(Sockets[Created]);
            break;
        }
    }
    ok(Created == SOCKET_COUNT, "created %lu sockets, error %d\n", Created, WSAGetLastError());
    if (Created != SOCKET_COUNT)
        goto Cleanup;

    FillSet(&Set, Sockets);
    Timeout.tv_sec = 5;
    Timeout.tv_usec = 0;
    Result = select(0, NULL, (fd_set *)&Set, NULL, &Timeout);
    ok(Result == SOCKET_COUNT, "select for write returned %d, error %d\n", Result, WSAGetLastError());
    ok(Set.fd_count == SOCKET_COUNT, "write set holds %u sockets\n", Set.fd_count);

    AddressLength = sizeof(Address);
    Result = getsockname(Sockets[READY_INDEX], (struct sockaddr *)&Address, &AddressLength);
    ok(Result == 0, "getsockname returned %d, error %d\n", Result, WSAGetLastError());
    Result = sendto(Sockets[0], &Byte, sizeof(Byte), 0, (struct sockaddr *)&Address, sizeof(Address));
    ok(Result == sizeof(Byte), "sendto returned %d, error %d\n", Result, WSAGetLastError());

    FillSet(&Set, Sockets);
    Timeout.tv_sec = 5;
    Timeout.tv_usec = 0;
    Result = select(0, (fd_set *)&Set, NULL, NULL, &Timeout);
    ok(Result == 1, "select for read returned %d, error %d\n", Result, WSAGetLastError());
    ok(Set.fd_count == 1, "read set holds %u sockets\n", Set.fd_count);
    ok(Set.fd_count >= 1 && Set.fd_array[0] == Sockets[READY_INDEX],
       "read set does not hold socket %u\n", READY_INDEX);

Cleanup:
    for (i = 0; i < Created; i++)
        closesocket(Sockets[i]);
    WSACleanup();
}
