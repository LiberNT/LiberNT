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
    DWORD called = 0, flags = 0, bytes = 0, wait = WAIT_FAILED;
    BOOL pending = FALSE;
    char byte = 0;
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
    if (sock != INVALID_SOCKET && overlapped.hEvent != WSA_INVALID_EVENT &&
        !bind(sock, (SOCKADDR *)&address, length) && !getsockname(sock, (SOCKADDR *)&address, &length))
    {
        result = WSARecv(sock, &buffer, 1, NULL, &flags, &overlapped, NULL);
        pending = result == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING;
    }
    ok(pending, "Receive did not pend: %d\n", WSAGetLastError());
    if (pending && sendto(sock, "x", 1, 0, (SOCKADDR *)&address, length) == 1)
        wait = WaitForSingleObject(overlapped.hEvent, 5000);
    ok(wait == WAIT_OBJECT_0, "Receive did not complete: %lu\n", wait);
    if (wait == WAIT_OBJECT_0)
    {
        pending = FALSE;
        ok(QueueUserAPC(CountApc, GetCurrentThread(), (ULONG_PTR)&called), "QueueUserAPC failed\n");
        ok(WSAGetOverlappedResult(sock, &overlapped, &bytes, FALSE, &flags) && bytes == 1,
           "Completed receive returned %lu bytes, error %d\n", bytes, WSAGetLastError());
        ok(called == 0, "Polling dispatched %lu APCs\n", called);
        SleepEx(0, TRUE);
        ok(called == 1, "Expected one APC after alertable wait, got %lu\n", called);
    }

    if (sock != INVALID_SOCKET)
        closesocket(sock);
    if (pending)
        ok(WaitForSingleObject(overlapped.hEvent, 5000) == WAIT_OBJECT_0, "Cancelled receive did not complete\n");
    if (overlapped.hEvent != WSA_INVALID_EVENT)
        WSACloseEvent(overlapped.hEvent);
    WSACleanup();
}
