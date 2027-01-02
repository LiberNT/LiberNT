/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session uses the port of its host or its own, and starts with a TLS handshake on port 636 and 3269
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <apitest.h>
#include <winldap.h>

#define TLS_HANDSHAKE 0x16

typedef struct _SESSION_TARGET
{
    PWCHAR HostName;
    PWCHAR NewHostName;
    USHORT Port;
    BOOL SecureSession;
} SESSION_TARGET;

static
DWORD
WINAPI
ConnectThread(PVOID Context)
{
    SESSION_TARGET *Target = Context;
    struct l_timeval Timeout = { 5, 0 };
    LDAP *Session;
    ULONG Result;

    Session = Target->SecureSession ? ldap_sslinitW(Target->HostName, Target->Port, TRUE)
                                    : ldap_initW(Target->HostName, Target->Port);
    ok(Session != NULL, "Port %u: no session for %S\n", Target->Port, Target->HostName);
    if (!Session)
        return LDAP_LOCAL_ERROR;
    if (Target->NewHostName)
    {
        Result = ldap_set_optionW(Session, LDAP_OPT_HOST_NAME, &Target->NewHostName);
        ok(Result == LDAP_SUCCESS, "Port %u: the option gave 0x%lx\n", Target->Port, Result);
    }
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
CheckTarget(SESSION_TARGET *Target, ADDRESS_FAMILY Family, USHORT Port, BOOL Secure)
{
    struct sockaddr_in6 Address6 = { 0 };
    struct sockaddr_in Address = { 0 };
    SOCKET Listener, Peer;
    INT Result;
    HANDLE Thread;
    BOOL Handshake;
    BYTE First = 0;

    Listener = socket(Family, SOCK_STREAM, IPPROTO_TCP);
    if (Family == AF_INET6 && Listener == INVALID_SOCKET)
    {
        skip("No IPv6 (%d)\n", WSAGetLastError());
        return;
    }
    ok(Listener != INVALID_SOCKET, "Port %u: socket failed with %d\n", Port, WSAGetLastError());
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(Port);
    Address6.sin6_family = AF_INET6;
    Address6.sin6_addr.s6_addr[15] = 1;
    Address6.sin6_port = htons(Port);
    Result = Family == AF_INET6 ? bind(Listener, (struct sockaddr *)&Address6, sizeof(Address6))
                                : bind(Listener, (struct sockaddr *)&Address, sizeof(Address));
    if (Result != 0 || listen(Listener, SOMAXCONN) != 0)
    {
        skip("Port %u is not free (%d)\n", Port, WSAGetLastError());
        closesocket(Listener);
        return;
    }

    Thread = CreateThread(NULL, 0, ConnectThread, Target, 0, NULL);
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

static
VOID
CheckPort(PWCHAR HostName, USHORT DefaultPort, USHORT Port, BOOL Secure)
{
    SESSION_TARGET Target = { HostName, NULL, DefaultPort, FALSE };

    CheckTarget(&Target, AF_INET, Port, Secure);
}

static
VOID
CheckOption(PWCHAR HostName, USHORT DefaultPort, BOOL SecureSession, PWCHAR NewHostName, USHORT Port, BOOL Secure)
{
    SESSION_TARGET Target = { HostName, NewHostName, DefaultPort, SecureSession };

    CheckTarget(&Target, AF_INET, Port, Secure);
}

static
VOID
CheckAddress6(PWCHAR HostName, USHORT DefaultPort, USHORT Port, BOOL Secure)
{
    SESSION_TARGET Target = { HostName, NULL, DefaultPort, FALSE };

    CheckTarget(&Target, AF_INET6, Port, Secure);
}

static
VOID
CheckNoHost(PWCHAR NewHostName)
{
    struct l_timeval Timeout = { 5, 0 };
    struct sockaddr_in Address = { 0 };
    LDAP *Session;
    SOCKET Listener;
    ULONG Result;

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(3268);
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) != 0 || listen(Listener, SOMAXCONN) != 0)
    {
        skip("Port 3268 is not free (%d)\n", WSAGetLastError());
        closesocket(Listener);
        return;
    }

    Session = ldap_initW(NULL, 3268);
    ok(Session != NULL, "No session without a host\n");
    if (Session)
    {
        if (NewHostName)
        {
            Result = ldap_set_optionW(Session, LDAP_OPT_HOST_NAME, &NewHostName);
            ok(Result == LDAP_SUCCESS, "The option gave 0x%lx\n", Result);
        }
        Result = ldap_connect(Session, &Timeout);
        ok(Result == LDAP_SERVER_DOWN, "New host %S: ldap_connect gave 0x%lx\n", NewHostName ? NewHostName : L"-", Result);
        ldap_unbind(Session);
    }
    closesocket(Listener);
}

START_TEST(SecurePort)
{
    static WCHAR Address6[] = L"::1", Bracketed6[] = L"[::1]", Secure6[] = L"[::1]:636", SpaceAfter[] = L"127.0.0.1 ";
    static WCHAR HostName[] = L"127.0.0.1", Secure[] = L"127.0.0.1:636", SecureCatalog[] = L"127.0.0.1:3269";
    static WCHAR Catalog[] = L"127.0.0.1:3268";
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    CheckPort(HostName, 3268, 3268, FALSE);
    CheckPort(HostName, 636, 636, TRUE);
    CheckPort(HostName, 3269, 3269, TRUE);
    CheckPort(Secure, 389, 636, TRUE);
    CheckPort(SecureCatalog, 389, 3269, TRUE);
    CheckPort(Catalog, 636, 3268, FALSE);
    CheckPort(SpaceAfter, 3268, 3268, FALSE);
    CheckOption(HostName, 3268, FALSE, HostName, 3268, FALSE);
    CheckOption(HostName, 636, FALSE, HostName, 636, TRUE);
    CheckOption(HostName, 5000, TRUE, HostName, 5000, TRUE);
    CheckNoHost(NULL);
    CheckNoHost(HostName);
    CheckOption(Secure, 3268, FALSE, HostName, 3268, FALSE);
    CheckOption(HostName, 5000, TRUE, Catalog, 3268, TRUE);
    CheckOption(HostName, 3268, FALSE, Secure, 636, TRUE);
    CheckAddress6(Address6, 3268, 3268, FALSE);
    CheckAddress6(Address6, 636, 636, TRUE);
    CheckAddress6(Bracketed6, 3268, 3268, FALSE);
    CheckAddress6(Secure6, 389, 636, TRUE);
    WSACleanup();
}
