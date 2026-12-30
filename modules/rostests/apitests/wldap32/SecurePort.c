/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session to port 636 or 3269 starts with a TLS handshake, one to port 3268 does not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include <apitest.h>
#include <winldap.h>

#define TLS_HANDSHAKE 0x16

static
DWORD
WINAPI
ConnectThread(PVOID Context)
{
    static WCHAR HostName[] = L"127.0.0.1";
    struct l_timeval Timeout = { 5, 0 };
    LDAP *Session;

    Session = ldap_initW(HostName, *(const USHORT *)Context);
    if (!Session)
        return LDAP_LOCAL_ERROR;
    ldap_connect(Session, &Timeout);
    ldap_unbind(Session);
    return LDAP_SUCCESS;
}

static
BOOL
IsReadable(SOCKET Socket)
{
    struct timeval Timeout = { 3, 0 };
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    return select(0, &Set, NULL, NULL, &Timeout) == 1;
}

static
VOID
CheckPort(USHORT Port, BOOL Secure)
{
    struct sockaddr_in Address = { 0 };
    SOCKET Listener, Peer;
    HANDLE Thread;
    BOOL Handshake;
    BYTE First = 0;

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "Port %u: socket failed with %d\n", Port, WSAGetLastError());
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(Port);
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) != 0 || listen(Listener, SOMAXCONN) != 0)
    {
        skip("Port %u is not free (%d)\n", Port, WSAGetLastError());
        closesocket(Listener);
        return;
    }

    Thread = CreateThread(NULL, 0, ConnectThread, &Port, 0, NULL);
    ok(Thread != NULL, "Port %u: no thread, error %lu\n", Port, GetLastError());
    Peer = IsReadable(Listener) ? accept(Listener, NULL, NULL) : INVALID_SOCKET;
    ok(Peer != INVALID_SOCKET, "Port %u: no connection\n", Port);
    if (Peer != INVALID_SOCKET)
    {
        Handshake = IsReadable(Peer) && recv(Peer, (char *)&First, 1, 0) == 1 && First == TLS_HANDSHAKE;
        ok(Handshake == Secure, "Port %u: handshake %d, first byte 0x%x\n", Port, Handshake, First);
        closesocket(Peer);
    }
    closesocket(Listener);
    if (Thread)
    {
        ok(WaitForSingleObject(Thread, 30000) == WAIT_OBJECT_0, "Port %u: the session did not end\n", Port);
        CloseHandle(Thread);
    }
}

START_TEST(SecurePort)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    CheckPort(3268, FALSE);
    CheckPort(636, TRUE);
    CheckPort(3269, TRUE);
    WSACleanup();
}
