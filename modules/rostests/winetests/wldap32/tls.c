/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test long TLS handshake records received by an LDAP client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <winsock2.h>
#include <windef.h>
#include <winbase.h>
#include <winldap.h>

#include "wine/test.h"

static const ULONG record_sizes[] = { 0, 1000, 16379, 16380, 16384, 16640, 18432, 40000, 65535 };

struct server
{
    SOCKET listen;
    ULONG record_size;
    LONG connections;
};

static DWORD WINAPI server_thread( void *arg )
{
    static char record[5 + 65535];
    struct server *server = arg;
    char buffer[4096];
    int size, sent;
    SOCKET s;

    record[0] = 0x16;
    record[1] = 3;
    record[2] = 3;
    record[3] = server->record_size >> 8;
    record[4] = server->record_size;

    while ((s = accept( server->listen, NULL, NULL )) != INVALID_SOCKET)
    {
        InterlockedIncrement( &server->connections );
        if (recv( s, buffer, sizeof(buffer), 0 ) > 0)
        {
            for (sent = 0; sent < 5 + server->record_size; sent += size)
                if ((size = send( s, record + sent, 5 + server->record_size - sent, 0 )) <= 0) break;
            shutdown( s, SD_SEND );
            while (recv( s, buffer, sizeof(buffer), 0 ) > 0) {}
        }
        closesocket( s );
    }
    return 0;
}

static BOOL heaps_are_valid(void)
{
    HANDLE heaps[64];
    DWORD count = GetProcessHeaps( ARRAY_SIZE(heaps), heaps ), i;
    BOOL valid = TRUE;

    for (i = 0; i < min( count, ARRAY_SIZE(heaps) ); i++)
        valid = HeapValidate( heaps[i], 0, NULL ) && valid;
    return valid;
}

static void test_record_size( ULONG record_size )
{
    struct sockaddr_in addr = { AF_INET };
    struct l_timeval timeout = { 60, 0 };
    static struct server server;
    int len = sizeof(addr);
    WSADATA data;
    ULONG ret;
    LDAP *ld;

    WSAStartup( MAKEWORD(2, 2), &data );
    server.record_size = record_size;
    server.listen = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
    addr.sin_addr.s_addr = htonl( INADDR_LOOPBACK );
    ret = bind( server.listen, (struct sockaddr *)&addr, sizeof(addr) ) || listen( server.listen, 4 ) ||
          getsockname( server.listen, (struct sockaddr *)&addr, &len );
    ok( !ret, "cannot listen on the loopback address, error %d\n", WSAGetLastError() );
    if (ret) return;
    CloseHandle( CreateThread( NULL, 0, server_thread, &server, 0, NULL ) );

    ld = ldap_sslinitA( (char *)"localhost", ntohs( addr.sin_port ), 1 );
    ok( ld != NULL, "ldap_sslinit failed\n" );
    ret = ldap_connect( ld, &timeout );
    ok( ret == LDAP_SERVER_DOWN, "got %#lx\n", ret );
    ok( heaps_are_valid(), "the heap is damaged\n" );
    ldap_unbind( ld );

    closesocket( server.listen );
    ok( server.connections > 0, "no connection\n" );
}

START_TEST(tls)
{
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    char cmd[MAX_PATH + 32];
    char **argv;
    ULONG i;

    if (winetest_get_mainargs( &argv ) >= 3)
    {
        test_record_size( atoi( argv[2] ) );
        return;
    }

    for (i = 0; i < ARRAY_SIZE(record_sizes); i++)
    {
        winetest_push_context( "%lu bytes", record_sizes[i] );
        sprintf( cmd, "\"%s\" tls %lu", argv[0], record_sizes[i] );
        ok( CreateProcessA( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi ),
            "CreateProcess failed, error %lu\n", GetLastError() );
        winetest_wait_child_process( pi.hProcess );
        CloseHandle( pi.hThread );
        CloseHandle( pi.hProcess );
        winetest_pop_context();
    }
}
