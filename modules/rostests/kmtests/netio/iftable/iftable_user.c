/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     NETIO interface table exports, user-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <kmt_test.h>

#include <winsock2.h>

#include "iftable.h"

#define IFTABLE_ENTITY_RETRY_SOCKETS 17

static
DWORD
OpenEntityRetrySockets(
    _Out_ SOCKET *Sockets,
    _Out_ PULONG Opened)
{
    WSADATA WsaData;
    struct sockaddr_in Address;
    DWORD Error;
    ULONG i;

    *Opened = 0;
    Error = WSAStartup(MAKEWORD(2, 2), &WsaData);
    if (Error != 0)
        return Error;

    for (i = 0; i < IFTABLE_ENTITY_RETRY_SOCKETS; i++)
    {
        Sockets[i] = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (Sockets[i] == INVALID_SOCKET)
        {
            Error = WSAGetLastError();
            goto Failure;
        }

        ZeroMemory(&Address, sizeof(Address));
        Address.sin_family = AF_INET;
        if (bind(Sockets[i], (struct sockaddr *)&Address, sizeof(Address)) != 0)
        {
            Error = WSAGetLastError();
            closesocket(Sockets[i]);
            goto Failure;
        }
        (*Opened)++;
    }

    return ERROR_SUCCESS;

Failure:
    while (*Opened != 0)
        closesocket(Sockets[--(*Opened)]);
    WSACleanup();
    return Error;
}

static
VOID
CloseEntityRetrySockets(
    _In_ SOCKET *Sockets,
    _In_ ULONG Opened)
{
    while (Opened != 0)
        closesocket(Sockets[--Opened]);
    WSACleanup();
}

START_TEST(IfTable)
{
    SOCKET RetrySockets[IFTABLE_ENTITY_RETRY_SOCKETS];
    ULONG RetrySocketCount = 0;
    DWORD RetryError;
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"IfTable", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
    {
        return;
    }

    RetryError = OpenEntityRetrySockets(RetrySockets, &RetrySocketCount);
    ok_eq_int(RetryError, ERROR_SUCCESS);
    trace("%lu UDP endpoints bound for the short entity-list retry\n", RetrySocketCount);

    Error = KmtSendToDriver(IOCTL_IFTABLE_RUN);
    ok_eq_int(Error, ERROR_SUCCESS);

    if (RetrySocketCount != 0)
        CloseEntityRetrySockets(RetrySockets, RetrySocketCount);
    KmtCloseDriver();
    KmtUnloadDriver();
}
