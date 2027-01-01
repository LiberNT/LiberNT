/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session uses the low 16 bits of the port number it is given
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include <apitest.h>
#include <winldap.h>

static
VOID
CheckPort(SOCKET Listener, USHORT Port, ULONG High)
{
    static WCHAR HostName[] = L"127.0.0.1";
    struct timeval NoWait = { 0, 0 };
    ULONG Error;
    fd_set Set;
    SOCKET Peer;
    LDAP *Session;
    INT Ready;

    Session = ldap_initW(HostName, High << 16 | Port);
    ok(Session != NULL, "High part 0x%lx: no session, error %lu\n", High, GetLastError());
    if (!Session)
        return;
    Error = ldap_connect(Session, NULL);
    ok(Error == LDAP_SUCCESS, "High part 0x%lx: connecting gave 0x%lx\n", High, Error);
    FD_ZERO(&Set);
    FD_SET(Listener, &Set);
    Ready = select(0, &Set, NULL, NULL, &NoWait);
    ok(Ready == 1, "High part 0x%lx: %d connections on port %u\n", High, Ready, Port);
    if (Ready == 1)
    {
        Peer = accept(Listener, NULL, NULL);
        ok(Peer != INVALID_SOCKET, "High part 0x%lx: accept failed with %d\n", High, WSAGetLastError());
        closesocket(Peer);
    }
    ldap_unbind(Session);
}

START_TEST(PortNumber)
{
    struct sockaddr_in Address = { 0 };
    INT Length = sizeof(Address);
    WSADATA Data;
    SOCKET Listener;
    USHORT Port;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed with %d\n", WSAGetLastError());
    ok(listen(Listener, SOMAXCONN) == 0, "listen failed with %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&Address, &Length) == 0, "getsockname failed with %d\n", WSAGetLastError());
    Port = ntohs(Address.sin_port);

    CheckPort(Listener, Port, 0);
    CheckPort(Listener, Port, 1);
    CheckPort(Listener, Port, 0xffff);

    closesocket(Listener);
    WSACleanup();
}
