/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that wsock32 takes IP options in their Winsock 1.1 numbering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

#define WS1_IP_MULTICAST_TTL 3
#define WS1_IP_MULTICAST_LOOP 4
#define WS1_IP_ADD_MEMBERSHIP 5
#define WS1_IP_DROP_MEMBERSHIP 6
#define WS1_IP_TTL 7

typedef int (WINAPI *PFN_SETSOCKOPT)(SOCKET, int, int, const char *, int);
typedef int (WINAPI *PFN_GETSOCKOPT)(SOCKET, int, int, char *, int *);

START_TEST(Wsock32Options)
{
    PFN_SETSOCKOPT pSetSockOpt;
    PFN_GETSOCKOPT pGetSockOpt;
    struct ip_mreq Request = { 0 };
    WSADATA Data;
    HMODULE Wsock32;
    SOCKET Socket;
    DWORD Value;
    int Length;

    Wsock32 = LoadLibraryW(L"wsock32.dll");
    ok(Wsock32 != NULL, "LoadLibrary failed %lu\n", GetLastError());
    if (!Wsock32)
        return;
    pSetSockOpt = (PFN_SETSOCKOPT)GetProcAddress(Wsock32, "setsockopt");
    pGetSockOpt = (PFN_GETSOCKOPT)GetProcAddress(Wsock32, "getsockopt");
    ok(pSetSockOpt && pGetSockOpt, "setsockopt or getsockopt not exported\n");
    if (!pSetSockOpt || !pGetSockOpt)
        return;

    ok(WSAStartup(MAKEWORD(1, 1), &Data) == 0, "WSAStartup failed\n");
    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Socket != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());

    Value = 7;
    ok(pSetSockOpt(Socket, IPPROTO_IP, WS1_IP_MULTICAST_TTL, (char *)&Value, sizeof(Value)) == 0,
       "multicast TTL: %d\n", WSAGetLastError());
    Value = 0;
    Length = sizeof(Value);
    ok(getsockopt(Socket, IPPROTO_IP, IP_MULTICAST_TTL, (char *)&Value, &Length) == 0 && Value == 7,
       "Winsock 2 multicast TTL %lu, error %d\n", Value, WSAGetLastError());

    Value = 0;
    ok(pSetSockOpt(Socket, IPPROTO_IP, WS1_IP_MULTICAST_LOOP, (char *)&Value, sizeof(Value)) == 0,
       "multicast loop: %d\n", WSAGetLastError());
    Value = 0xdead;
    Length = sizeof(Value);
    ok(pGetSockOpt(Socket, IPPROTO_IP, WS1_IP_MULTICAST_LOOP, (char *)&Value, &Length) == 0 && Value == 0,
       "multicast loop read back %lu, error %d\n", Value, WSAGetLastError());

    Value = 33;
    ok(pSetSockOpt(Socket, IPPROTO_IP, WS1_IP_TTL, (char *)&Value, sizeof(Value)) == 0, "TTL: %d\n", WSAGetLastError());
    Value = 0;
    Length = sizeof(Value);
    ok(getsockopt(Socket, IPPROTO_IP, IP_TTL, (char *)&Value, &Length) == 0 && Value == 33,
       "Winsock 2 TTL %lu, error %d\n", Value, WSAGetLastError());

    Request.imr_multiaddr.s_addr = htonl(0xE00000FF);
    Request.imr_interface.s_addr = htonl(INADDR_ANY);
    ok(pSetSockOpt(Socket, IPPROTO_IP, WS1_IP_ADD_MEMBERSHIP, (char *)&Request, sizeof(Request)) == 0,
       "add membership: %d\n", WSAGetLastError());
    ok(pSetSockOpt(Socket, IPPROTO_IP, WS1_IP_DROP_MEMBERSHIP, (char *)&Request, sizeof(Request)) == 0,
       "drop membership: %d\n", WSAGetLastError());

    closesocket(Socket);
    WSACleanup();
    FreeLibrary(Wsock32);
}
