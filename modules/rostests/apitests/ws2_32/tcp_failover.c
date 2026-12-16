/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check off-link IPv4 traffic across preferred adapter transitions
 * COPYRIGHT:   Copyright 2026 xor2003
 */

#include "ws2_32.h"

#include <iphlpapi.h>

/* The controller changes the link and arms the peer before sending the
 * phase number on stdin. A delayed carrier update requests another ack,
 * never a transition to the next phase. The controller bounds the run. */
static BOOL
WaitForCarrier(DWORD Index, DWORD Phase)
{
    MIB_IFROW Row;
    DWORD Error, Attempt;
    char Ack[16];

    for (Attempt = 0; Attempt < 120; ++Attempt)
    {
        printf("tcp_failover ready %lu\n", Phase);
        fflush(stdout);
        if (!fgets(Ack, sizeof(Ack), stdin) || Ack[0] != '0' + Phase ||
            (Ack[1] != '\n' && strcmp(Ack + 1, "\r\n") != 0))
        {
            ok(FALSE, "missing or wrong controller acknowledgement for phase %lu\n", Phase);
            return FALSE;
        }

        ZeroMemory(&Row, sizeof(Row));
        Row.dwIndex = Index;
        Error = GetIfEntry(&Row);
        if (Error != NO_ERROR)
        {
            ok(FALSE, "GetIfEntry(%lu) returned %lu\n", Index, Error);
            return FALSE;
        }
        if (Phase == 1 ? (Row.dwOperStatus == MIB_IF_OPER_STATUS_DISCONNECTED ||
                          Row.dwOperStatus == MIB_IF_OPER_STATUS_NON_OPERATIONAL)
                       : (Row.dwOperStatus == MIB_IF_OPER_STATUS_OPERATIONAL ||
                          Row.dwOperStatus == MIB_IF_OPER_STATUS_CONNECTED))
            return TRUE;
    }
    ok(FALSE, "interface %lu never reached phase %lu\n", Index, Phase);
    return FALSE;
}

static void
CheckPath(const struct sockaddr_in *Remote, const char *Source, int Type,
          BOOL Bound, DWORD PhaseIndex, const char *Phase)
{
    struct sockaddr_in Local = {0};
    struct in_addr Observed;
    SOCKET Sock;
    DWORD Timeout = 5000;
    int Size, Ret;
    char Marker[2] = {0, Bound ? 'B' : 'U'};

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
    if (PhaseIndex == MAXDWORD)
        goto done;

    Ret = setsockopt(Sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    ok(!Ret, "SO_RCVTIMEO failed %d\n", WSAGetLastError());
    if (Ret)
        goto done;
    Marker[0] = (char)('0' + PhaseIndex);
    Ret = send(Sock, Marker, sizeof(Marker), 0);
    ok(Ret == sizeof(Marker), "%s send returned %d\n", Phase, Ret);
    if (Ret != sizeof(Marker))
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
                CheckPath(&remote, source, SOCK_STREAM, bound, MAXDWORD, "down");
        }
        else
        {
            for (phase = 0; phase < ARRAYSIZE(phases); ++phase)
            {
                const char *expected = phase == 1 ? source : preferred;
                if (!WaitForCarrier(link, phase))
                    break;
                for (bound = 0; bound <= 1; ++bound)
                {
                    CheckPath(&remote, expected, SOCK_STREAM, bound, phase, phases[phase]);
                    CheckPath(&remote, expected, SOCK_DGRAM, bound, phase, phases[phase]);
                }
                printf("tcp_failover phase %s complete\n", phases[phase]);
                fflush(stdout);
            }
        }
    }
    WSACleanup();
}
