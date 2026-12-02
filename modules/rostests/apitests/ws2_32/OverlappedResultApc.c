/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check APC delivery while polling a completed socket receive
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "ws2_32.h"

static VOID CALLBACK CountApc(ULONG_PTR Parameter)
{
    ++*(DWORD *)Parameter;
}

START_TEST(OverlappedResultApc)
{
    SOCKADDR_IN address = {0};
    int length = sizeof(address), result;
    WSAOVERLAPPED overlapped = {0};
    WSADATA data;
    DWORD called = 0, flags = 0, bytes = 0;
    BOOL pending = FALSE;
    char byte;
    WSABUF buffer = {1, &byte};
    SOCKET sock;

    if (WSAStartup(MAKEWORD(2, 2), &data))
    {
        ok(FALSE, "WSAStartup failed\n");
        return;
    }
    sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    overlapped.hEvent = WSACreateEvent();
    if (sock == INVALID_SOCKET || !overlapped.hEvent ||
        bind(sock, (SOCKADDR *)&address, length) || getsockname(sock, (SOCKADDR *)&address, &length))
    {
        ok(FALSE, "Loopback setup failed: %d\n", WSAGetLastError());
        goto done;
    }
    result = WSARecv(sock, &buffer, 1, NULL, &flags, &overlapped, NULL);
    pending = result == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING;
    if (!pending ||
        sendto(sock, "x", 1, 0, (SOCKADDR *)&address, length) != 1 ||
        WaitForSingleObject(overlapped.hEvent, 5000) != WAIT_OBJECT_0)
    {
        ok(FALSE, "Receive did not complete\n");
        goto done;
    }
    pending = FALSE;
    ok(QueueUserAPC(CountApc, GetCurrentThread(), (ULONG_PTR)&called), "QueueUserAPC failed\n");
    ok(WSAGetOverlappedResult(sock, &overlapped, &bytes, FALSE, &flags) && bytes == 1,
       "Completed receive returned %lu bytes, error %d\n", bytes, WSAGetLastError());
    ok(called == 0, "Polling dispatched %lu APCs\n", called);
    SleepEx(0, TRUE);
    ok(called == 1, "Expected one APC after alertable wait, got %lu\n", called);

done:
    if (sock != INVALID_SOCKET) closesocket(sock);
    if (pending) WaitForSingleObject(overlapped.hEvent, INFINITE);
    if (overlapped.hEvent) WSACloseEvent(overlapped.hEvent);
    WSACleanup();
}
