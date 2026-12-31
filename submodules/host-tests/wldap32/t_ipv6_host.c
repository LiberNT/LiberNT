/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The directory client connects to hosts that have an IPv6 address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The library brings the socket names of Windows, those of the host would collide with them */
#define fd_set host_fd_set
#define select host_select
#define timeval host_timeval
#define u_long host_u_long
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#undef fd_set
#undef select
#undef timeval
#undef u_long
#undef FD_ZERO
#undef FD_SET
#undef FD_CLR
#undef FD_ISSET
#undef FD_SETSIZE

#define _UNISTD_H
#include "sdk/lib/3rdparty/ldap/libldap/os-ip.c"
#include <hostcheck.h>

#define V4 1
#define V6 2

static struct sockaddr_in Address4;
static struct sockaddr_in6 Address6;
static struct addrinfo Info4, Info6;
static int HostAddresses, Reachable, Tried, Open;

int WSAAPI getaddrinfo(const char *Host, const char *Service, const struct addrinfo *Hints, struct addrinfo **Result)
{
    int Found = HostAddresses;

    if (Hints->ai_family == AF_INET)
        Found &= V4;
    else if (Hints->ai_family == AF_INET6)
        Found &= V6;
    if (!Found)
        return WSAHOST_NOT_FOUND;
    HOST_CHECK(Hints->ai_socktype == SOCK_STREAM);
    Address4.sin_family = AF_INET;
    Address6.sin6_family = AF_INET6;
    Address4.sin_port = Address6.sin6_port = (unsigned short)atoi(Service);
    Info4 = (struct addrinfo){ .ai_family = AF_INET, .ai_addrlen = sizeof(Address4), .ai_addr = (struct sockaddr *)&Address4 };
    Info6 = (struct addrinfo){ .ai_family = AF_INET6, .ai_addrlen = sizeof(Address6), .ai_addr = (struct sockaddr *)&Address6,
                               .ai_next = Found & V4 ? &Info4 : NULL };
    *Result = Found & V6 ? &Info6 : &Info4;
    return 0;
}

void WSAAPI freeaddrinfo(struct addrinfo *Info)
{
}

char *ldap_pvt_gai_strerror(int Error)
{
    return "";
}

const char *WSAAPI inet_ntop(int Family, const void *Address, char *Text, size_t Size)
{
    *Text = 0;
    return Text;
}

SOCKET WSAAPI socket(int Family, int Type, int Protocol)
{
    Open++;
    return Family == AF_INET6 ? V6 : V4;
}

int WSAAPI closesocket(SOCKET Socket)
{
    Open--;
    return 0;
}

int WSAAPI shutdown(SOCKET Socket, int How)
{
    return 0;
}

int WSAAPI setsockopt(SOCKET Socket, int Level, int Name, const char *Value, int Length)
{
    return 0;
}

int WSAAPI connect(SOCKET Socket, const struct sockaddr *Address, int Length)
{
    HOST_CHECK(Address->sa_family == (Socket == V6 ? AF_INET6 : AF_INET));
    HOST_CHECK(Length == (Socket == V6 ? sizeof(struct sockaddr_in6) : sizeof(struct sockaddr_in)));
    HOST_CHECK(((const struct sockaddr_in *)Address)->sin_port == 3268);
    Tried |= (int)Socket;
    return Reachable & Socket ? 0 : SOCKET_ERROR;
}

int WSAAPI WSAGetLastError(void)
{
    return WSAECONNREFUSED;
}

int ber_sockbuf_ctrl(Sockbuf *Buffer, int Option, void *Argument)
{
    return 1;
}

int ldap_pvt_thread_mutex_lock(ldap_pvt_thread_mutex_t *Mutex)
{
    return 0;
}

int ldap_pvt_thread_mutex_unlock(ldap_pvt_thread_mutex_t *Mutex)
{
    return 0;
}

struct ldapoptions ldap_int_global_options;

struct ldapoptions *ldap_int_global_opt(void)
{
    return &ldap_int_global_options;
}

static void Check(const char *Name, int Addresses, int Answering, int Result, int Expected)
{
    LDAPURLDesc Url = { .lud_scheme = "ldap", .lud_host = "host", .lud_port = 3268 };
    LDAP *Session = calloc(1, sizeof(*Session));

    Session->ldc = calloc(1, sizeof(*Session->ldc));
    Session->ld_options.ldo_tm_net.tv_sec = -1;
    HostAddresses = Addresses;
    Reachable = Answering;
    Tried = Open = 0;
    HOST_CHECK_MSG(ldap_connect_to_host(Session, NULL, LDAP_PROTO_TCP, &Url, 0) == Result, "%s: another result", Name);
    HOST_CHECK_MSG(Tried == Expected, "%s: tried %d, expected %d", Name, Tried, Expected);
    HOST_CHECK_MSG(Open == !Result, "%s: %d sockets are open", Name, Open);
    free(Session->ldc);
    free(Session);
}

int main(void)
{
    Check("IPv4", V4, V4, 0, V4);
    Check("IPv6", V6, V6, 0, V6);
    Check("both", V4 | V6, V4 | V6, 0, V6);
    Check("both, only IPv4 answers", V4 | V6, V4, 0, V4 | V6);
    Check("both, nobody answers", V4 | V6, 0, -1, V4 | V6);
    Check("no address", 0, V4 | V6, -1, 0);
    return HOST_CHECK_DONE();
}
