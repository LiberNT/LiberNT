/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check off-link IPv4 traffic across preferred adapter transitions
 * COPYRIGHT:   Copyright 2026 xor2003
 */

#include "ws2_32.h"

#include <iphlpapi.h>

static BOOL
WaitForCarrier(DWORD Index, BOOL Connected)
{
    MIB_IFROW Row;
    DWORD Error, Attempt;

    for (Attempt = 0; Attempt < 240; ++Attempt)
    {
        ZeroMemory(&Row, sizeof(Row));
        Row.dwIndex = Index;
        Error = GetIfEntry(&Row);
        if (Error != NO_ERROR)
        {
            ok(FALSE, "GetIfEntry(%lu) returned %lu\n", Index, Error);
            return FALSE;
        }
        if (Connected ? (Row.dwOperStatus == MIB_IF_OPER_STATUS_OPERATIONAL ||
                         Row.dwOperStatus == MIB_IF_OPER_STATUS_CONNECTED)
                      : (Row.dwOperStatus == MIB_IF_OPER_STATUS_DISCONNECTED ||
                         Row.dwOperStatus == MIB_IF_OPER_STATUS_NON_OPERATIONAL))
            return TRUE;
        Sleep(500);
    }
    ok(FALSE, "interface %lu never reached connected=%d\n", Index, Connected);
    return FALSE;
}

static void
CheckPath(const struct sockaddr_in *Remote, const char *Source, int Type,
          BOOL Bound, BOOL CheckPeer, const char *Phase)
{
    struct sockaddr_in Local = {0};
    struct in_addr Observed;
    SOCKET Sock;
    DWORD Timeout = 5000;
    int Size, Ret;
    char Marker = Bound ? 'B' : 'U';

    Sock = socket(AF_INET, Type, 0);
    ok(Sock != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    if (Sock == INVALID_SOCKET)
        return;

    Local.sin_family = AF_INET;
    Local.sin_addr.s_addr = inet_addr(Source);
    if (Bound && bind(Sock, (struct sockaddr *)&Local, sizeof(Local)) != 0)
    {
        ok(FALSE, "%s bind(%s) failed %d\n", Phase, Source, WSAGetLastError());
        goto done;
    }
    Ret = connect(Sock, (const struct sockaddr *)Remote, sizeof(*Remote));
    ok(!Ret, "%s connect type %d bound %d failed %d\n", Phase, Type, Bound, WSAGetLastError());
    if (Ret)
        goto done;
    Size = sizeof(Local);
    Ret = getsockname(Sock, (struct sockaddr *)&Local, &Size);
    ok(!Ret && Local.sin_addr.s_addr == inet_addr(Source),
       "%s type %d bound %d local %s expected %s, result %d\n",
       Phase, Type, Bound, inet_ntoa(Local.sin_addr), Source, Ret);
    if (!CheckPeer)
        goto done;

    Ret = setsockopt(Sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    ok(!Ret, "SO_RCVTIMEO failed %d\n", WSAGetLastError());
    if (Ret)
        goto done;
    Ret = send(Sock, &Marker, sizeof(Marker), 0);
    ok(Ret == 1, "%s send returned %d\n", Phase, Ret);
    if (Ret != 1)
        goto done;
    Ret = recv(Sock, (char *)&Observed, sizeof(Observed), Type == SOCK_STREAM ? MSG_WAITALL : 0);
    ok(Ret == sizeof(Observed), "%s peer reply size %d, error %d\n", Phase, Ret, WSAGetLastError());
    if (Ret == sizeof(Observed))
    {
        trace("%s type %d bound %d peer observed %s\n", Phase, Type, Bound, inet_ntoa(Observed));
        ok(Observed.s_addr == inet_addr(Source), "%s peer saw %s expected %s\n",
           Phase, inet_ntoa(Observed), Source);
    }
done:
    closesocket(Sock);
}

START_TEST(tcp_failover)
{
    char peer[64], source[16], preferred[16], index[16];
    struct sockaddr_in remote = {0};
    WSADATA data;
    char *separator, *end;
    unsigned long port;
    DWORD len;
    int ret, bound;
    DWORD link = 0, phase;
    static const char *phases[] = {"baseline", "down", "restored"};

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
    len = GetEnvironmentVariableA("LIBERNT_TEST_FAILOVER_PREFERRED", preferred, sizeof(preferred));
    if (len)
    {
        if (len >= sizeof(preferred) || inet_addr(preferred) == INADDR_NONE ||
            inet_addr(source) == INADDR_NONE || inet_addr(preferred) == inet_addr(source))
        {
            ok(FALSE, "invalid or identical adapter addresses\n");
            return;
        }
        len = GetEnvironmentVariableA("LIBERNT_TEST_LINK_IFINDEX", index, sizeof(index));
        if (len && len < sizeof(index))
        {
            link = strtoul(index, &end, 10);
            if (*end || link == MAXDWORD)
                link = 0;
        }
        ok(link != 0, "set LIBERNT_TEST_LINK_IFINDEX to the preferred adapter index\n");
        if (!link)
            return;
    }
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
        if (!link)
        {
            for (bound = 0; bound <= 1; ++bound)
                CheckPath(&remote, source, SOCK_STREAM, bound, FALSE, "down");
        }
        else
        {
            for (phase = 0; phase < ARRAYSIZE(phases); ++phase)
            {
                const char *expected = phase == 1 ? source : preferred;
                if (!WaitForCarrier(link, phase != 1))
                    break;
                for (bound = 0; bound <= 1; ++bound)
                {
                    CheckPath(&remote, expected, SOCK_STREAM, bound, TRUE, phases[phase]);
                    CheckPath(&remote, expected, SOCK_DGRAM, bound, TRUE, phases[phase]);
                }
                printf("tcp_failover phase %s complete\n", phases[phase]);
                fflush(stdout);
            }
        }
    }
    WSACleanup();
}
