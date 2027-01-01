/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test WFP provider contexts of kernel callers, user-mode part
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <winsock2.h>

#include "wfp_context.h"

static
VOID
Listen(VOID)
{
    SOCKADDR_IN Address = { 0 };
    SOCKET Socket;

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "socket failed with error %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return;
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Socket, (SOCKADDR *)&Address, sizeof(Address)), "bind failed with error %d\n", WSAGetLastError());
    ok(!listen(Socket, 1), "listen failed with error %d\n", WSAGetLastError());
    closesocket(Socket);
}

START_TEST(WfpContext)
{
    static const DWORD Codes[] = { IOCTL_WFPCONTEXT_START, IOCTL_WFPCONTEXT_OPTIONS, IOCTL_WFPCONTEXT_FINISH };
    WSADATA Data;
    DWORD Error, Index;

    Error = WSAStartup(MAKEWORD(2, 2), &Data);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;
    Error = KmtLoadAndOpenDriver(L"WfpContext", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error == ERROR_SUCCESS)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Codes); Index++)
        {
            Error = KmtSendToDriver(Codes[Index]);
            ok_eq_int(Error, ERROR_SUCCESS);
            if (Codes[Index] != IOCTL_WFPCONTEXT_FINISH)
                Listen();
        }
        KmtCloseDriver();
        KmtUnloadDriver();
    }
    WSACleanup();
}
