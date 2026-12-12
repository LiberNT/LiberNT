/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check off-link TCP connections with the preferred adapter disconnected
 * COPYRIGHT:   Copyright 2026 xor2003
 */

#include "ws2_32.h"

START_TEST(tcp_failover)
{
    char peer[64], source[16];
    struct sockaddr_in remote = {0}, local;
    WSADATA data;
    char *separator, *end;
    unsigned long port;
    DWORD len;
    int size, ret, bound;

    len = GetEnvironmentVariableA("LIBERNT_TEST_FAILOVER_PEER", peer, sizeof(peer));
    if (!len)
    {
        skip("Set LIBERNT_TEST_FAILOVER_PEER to an off-link IPv4 listener (IP:port) "
             "with the preferred adapter disconnected and LIBERNT_TEST_FAILOVER_SOURCE "
             "to the remaining adapter address\n");
        return;
    }
    ok(len < sizeof(peer), "Peer address is too long\n");
    if (len >= sizeof(peer)) return;
    len = GetEnvironmentVariableA("LIBERNT_TEST_FAILOVER_SOURCE", source, sizeof(source));
    ok(len && len < sizeof(source), "Missing or invalid secondary address\n");
    if (!len || len >= sizeof(source)) return;
    ret = WSAStartup(MAKEWORD(2, 2), &data);
    ok(!ret, "WSAStartup returned %d\n", ret);
    if (ret) return;

    separator = strrchr(peer, ':');
    ok(separator != NULL, "Missing port in %s\n", peer);
    if (separator)
    {
        *separator++ = 0;
        port = strtoul(separator, &end, 10);
        remote.sin_family = AF_INET;
        remote.sin_addr.s_addr = inet_addr(peer);
        ok(remote.sin_addr.s_addr != INADDR_NONE && !*end && port && port <= 65535,
           "Invalid IPv4 listener %s:%s\n", peer, separator);
        if (remote.sin_addr.s_addr == INADDR_NONE || *end || !port || port > 65535)
        {
            WSACleanup();
            return;
        }
        remote.sin_port = htons((USHORT)port);
        for (bound = 0; bound <= 1; ++bound)
        {
            SOCKET sock = socket(AF_INET, SOCK_STREAM, 0);
            ok(sock != INVALID_SOCKET, "socket failed: %d\n", WSAGetLastError());
            if (sock == INVALID_SOCKET) break;
            memset(&local, 0, sizeof(local));
            local.sin_family = AF_INET;
            local.sin_addr.s_addr = inet_addr(source);
            ret = bound ? bind(sock, (struct sockaddr *)&local, sizeof(local)) : 0;
            ok(!ret, "bind(%s) failed: %d\n", source, WSAGetLastError());
            if (!ret)
            {
                ret = connect(sock, (struct sockaddr *)&remote, sizeof(remote));
                ok(!ret, "connect (bound %d) failed: %d\n", bound, WSAGetLastError());
                if (!ret)
                {
                    size = sizeof(local);
                    ret = getsockname(sock, (struct sockaddr *)&local, &size);
                    ok(!ret && local.sin_addr.s_addr == inet_addr(source),
                       "bound %d: getsockname returned %d, address %s, expected %s\n",
                       bound, ret, inet_ntoa(local.sin_addr), source);
                }
            }
            closesocket(sock);
        }
    }
    WSACleanup();
}
