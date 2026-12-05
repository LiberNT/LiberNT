/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WFP listen authorization of a WSK socket, user-mode part
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <kmt_test.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include "wfp_listen.h"

static VOID RunListenTest(DWORD ControlCode)
{
    DWORD Error;

    Error = KmtLoadAndOpenDriver(L"WfpListen", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
    {
        return;
    }

    Error = KmtSendToDriver(ControlCode);
    ok_eq_int(Error, ERROR_SUCCESS);

    KmtCloseDriver();
    KmtUnloadDriver();
}

START_TEST(WfpListen)
{
    RunListenTest(IOCTL_WFPLISTEN_RUN);
}

START_TEST(WfpBindRedirect)
{
    RunListenTest(IOCTL_WFPLISTEN_BIND_REDIRECT);
}

START_TEST(WfpBindRedirectV6)
{
    SOCKADDR_IN6 Address = {0};
    SOCKADDR_IN6 BoundAddress = {0};
    int Size = sizeof(BoundAddress);
    DWORD Error;
    WSADATA Data;
    SOCKET Socket;
    DWORD V6Only = 1;
    int Result;

    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok_eq_int(Result, 0);
    if (Result != 0)
        return;

    Error = KmtLoadAndOpenDriver(L"WfpListen", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        goto cleanup;

    Error = KmtSendToDriver(IOCTL_WFPLISTEN_START_REDIRECT_V6);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        goto unload;

    Socket = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "IPv6 socket failed: %d\n", WSAGetLastError());
    if (Socket != INVALID_SOCKET)
    {
        Result = setsockopt(Socket, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&V6Only, sizeof(V6Only));
        ok_eq_int(Result, 0);
        Address.sin6_family = AF_INET6;
        Address.sin6_port = htons(WFPLISTEN_PORT);
        Result = bind(Socket, (SOCKADDR *)&Address, sizeof(Address));
        ok(Result == 0, "IPv6 bind failed: %d\n", WSAGetLastError());
        if (Result == 0)
        {
            Result = getsockname(Socket, (SOCKADDR *)&BoundAddress, &Size);
            ok(Result == 0, "IPv6 getsockname failed: %d\n", WSAGetLastError());
            if (Result == 0)
            {
                ok_eq_int(Size, sizeof(BoundAddress));
                ok_eq_uint(BoundAddress.sin6_family, AF_INET6);
                ok_eq_uint(ntohs(BoundAddress.sin6_port), WFPLISTEN_REDIRECT_PORT);
                ok(IN6_IS_ADDR_LOOPBACK(&BoundAddress.sin6_addr),
                   "IPv6 wildcard was not redirected to loopback\n");
            }
        }
        closesocket(Socket);
    }
    Error = KmtSendToDriver(IOCTL_WFPLISTEN_STOP_REDIRECT_V6);
    ok_eq_int(Error, ERROR_SUCCESS);

unload:
    KmtCloseDriver();
    KmtUnloadDriver();
cleanup:
    WSACleanup();
}
