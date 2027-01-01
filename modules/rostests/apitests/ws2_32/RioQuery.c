/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER error contract
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The WSAID_MULTIPLE_RIO query is implementation-dependent by design: a provider
 * either implements registered I/O and answers the table, or it does not and
 * must say so with WSAEOPNOTSUPP, the documented error for an unsupported
 * operation. Loaders of optional extensions — ctl::ctSocketExtensions in
 * Microsoft ctsTraffic, wil::socket_extension_function_table_t — key on exactly
 * that error to tolerate the absence. Any other failure code is a defect.
 */

#include "ws2_32.h"
#include <mswsock.h>

/* Defined in the official SDK ws2def.h; LiberNT ships it as part of this fix. */
#ifndef SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER
#define SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER _WSAIORW(IOC_WS2, 36)
#endif

#ifndef WSAID_MULTIPLE_RIO
#define WSAID_MULTIPLE_RIO \
    {0x8509e081, 0x96dd, 0x4005, {0xb1, 0x65, 0x9e, 0x2e, 0xe8, 0xc7, 0x9e, 0x3f}}
#endif

static const GUID RandomGUID =
    {0x11111111, 0x2222, 0x3333, {0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb}};

static SOCKET
MakeSocket(int Type)
{
    SOCKET Socket = WSASocketW(AF_INET, Type,
                               Type == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP,
                               NULL, 0, 0);
    ok(Socket != INVALID_SOCKET, "WSASocket failed, error %d\n", WSAGetLastError());
    return Socket;
}

static SOCKET
MakeSocketV6(int Type)
{
    /* ctl::ctSocketExtensions queries extensions on an AF_INET6 datagram socket;
     * a machine without IPv6 cannot be tested that way, so absence is not a failure. */
    return WSASocketW(AF_INET6, Type,
                      Type == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP,
                      NULL, 0, 0);
}

/*
 * A well-formed WSAID_MULTIPLE_RIO query either succeeds (provider implements
 * registered I/O, as Windows 11 msafd does) or fails with WSAEOPNOTSUPP and
 * nothing else. Before the fix LiberNT fell through to the wshtcpip helper and
 * answered WSAEINVAL, which extension loaders treat as fatal.
 */
static void
TestValidQuery(int Type, const char *Name)
{
    RIO_EXTENSION_FUNCTION_TABLE Table;
    GUID Guid = WSAID_MULTIPLE_RIO;
    DWORD Bytes = 0xdeadbeef;
    SOCKET Socket;
    int Result;

    Socket = MakeSocket(Type);
    if (Socket == INVALID_SOCKET)
        return;

    ZeroMemory(&Table, sizeof(Table));
    Table.cbSize = sizeof(Table);
    Result = WSAIoctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                      &Guid, sizeof(Guid), &Table, sizeof(Table), &Bytes, NULL, NULL);
    if (Result == 0)
    {
        trace("%s: provider implements RIO\n", Name);
        ok(Bytes == sizeof(Table), "%s: success returned %lu bytes, expected %u\n",
           Name, Bytes, (unsigned)sizeof(Table));
        ok(Table.RIOReceive != NULL, "%s: RIOReceive is NULL on success\n", Name);
        ok(Table.RIOCreateCompletionQueue != NULL, "%s: RIOCreateCompletionQueue is NULL on success\n", Name);
    }
    else
    {
        int Error = WSAGetLastError();

        ok(Error == WSAEOPNOTSUPP,
           "%s: unsupported RIO query failed with error %d, expected WSAEOPNOTSUPP (%d); "
           "loaders tolerate exactly WSAEOPNOTSUPP\n",
           Name, Error, (int)WSAEOPNOTSUPP);
        ok(Bytes == 0 || Bytes == 0xdeadbeef,
           "%s: failure reported %lu bytes, output must stay untouched\n", Name, Bytes);
    }

    closesocket(Socket);
}

/*
 * A well-formed query for a GUID that is not WSAID_MULTIPLE_RIO must fail;
 * the exact error is whatever the provider answers for a foreign table query.
 * Pinned as observed on Windows 11: the request must never succeed.
 */
static void
TestForeignGuid(void)
{
    UCHAR Output[256];
    GUID Guid = RandomGUID;
    DWORD Bytes;
    SOCKET Socket;
    int Result;

    Socket = MakeSocket(SOCK_DGRAM);
    if (Socket == INVALID_SOCKET)
        return;

    ZeroMemory(Output, sizeof(Output));
    Result = WSAIoctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                      &Guid, sizeof(Guid), Output, sizeof(Output), &Bytes, NULL, NULL);
    ok(Result == SOCKET_ERROR, "foreign GUID query succeeded, must always fail\n");
    if (Result == SOCKET_ERROR)
    {
        int Error = WSAGetLastError();
        trace("foreign GUID query failed with error %d\n", Error);
        ok(Error == WSAEINVAL || Error == WSAEOPNOTSUPP || Error == WSAEFAULT,
           "foreign GUID query failed with unexpected error %d\n", Error);
    }

    closesocket(Socket);
}

/*
 * Requests too small to even carry the GUID are malformed and must fail.
 * The validation path is shared with every ioctl and not specific to this fix;
 * the pin is the failure itself, not the error number.
 */
static void
TestMalformedInput(DWORD InputLength, const char *Name)
{
    UCHAR Output[256];
    GUID Guid = WSAID_MULTIPLE_RIO;
    DWORD Bytes;
    SOCKET Socket;
    int Result;

    Socket = MakeSocket(SOCK_DGRAM);
    if (Socket == INVALID_SOCKET)
        return;

    ZeroMemory(Output, sizeof(Output));
    Result = WSAIoctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                      &Guid, InputLength, Output, sizeof(Output), &Bytes, NULL, NULL);
    ok(Result == SOCKET_ERROR, "%s: malformed query (input %lu) succeeded, must fail\n",
       Name, InputLength);
    if (Result == SOCKET_ERROR)
        trace("%s: malformed query failed with error %d\n", Name, WSAGetLastError());

    closesocket(Socket);
}

/* An invalid output buffer does not test provider support. Windows 11
 * returns WSAEFAULT and the legacy LiberNT helper returns WSAEINVAL. */
static void
TestMalformedOutput(void)
{
    RIO_EXTENSION_FUNCTION_TABLE Table;
    GUID Guid = WSAID_MULTIPLE_RIO;
    SOCKET Socket = MakeSocket(SOCK_DGRAM);
    DWORD Bytes;
    int Result, Error;

    if (Socket == INVALID_SOCKET)
        return;

    ZeroMemory(&Table, sizeof(Table));
    Table.cbSize = sizeof(Table);
    Result = WSAIoctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                      &Guid, sizeof(Guid), &Table, sizeof(Table) - 1, &Bytes, NULL, NULL);
    Error = WSAGetLastError();
    ok(Result == SOCKET_ERROR && (Error == WSAEFAULT || Error == WSAEINVAL),
       "short output returned %d, error %d\n", Result, Error);

    Result = WSAIoctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                      &Guid, sizeof(Guid), NULL, 0, &Bytes, NULL, NULL);
    Error = WSAGetLastError();
    ok(Result == SOCKET_ERROR && (Error == WSAEFAULT || Error == WSAEINVAL),
       "missing output returned %d, error %d\n", Result, Error);

    closesocket(Socket);
}

START_TEST(RioQuery)
{
    WSADATA WsaData;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData) != 0)
    {
        skip("WSAStartup failed\n");
        return;
    }

    TestValidQuery(SOCK_DGRAM, "udp");
    TestValidQuery(SOCK_STREAM, "tcp");

    /* the ctl loader queries on AF_INET6; pin the same contract there when IPv6 exists */
    {
        RIO_EXTENSION_FUNCTION_TABLE Table;
        GUID Guid = WSAID_MULTIPLE_RIO;
        DWORD Bytes = 0xdeadbeef;
        SOCKET Socket = MakeSocketV6(SOCK_DGRAM);

        if (Socket == INVALID_SOCKET)
        {
            skip("udp-v6: no IPv6 datagram socket, error %d\n", WSAGetLastError());
        }
        else
        {
            int Result;

            ZeroMemory(&Table, sizeof(Table));
            Table.cbSize = sizeof(Table);
            Result = WSAIoctl(Socket, SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                              &Guid, sizeof(Guid), &Table, sizeof(Table), &Bytes, NULL, NULL);
            if (Result != 0)
            {
                int Error = WSAGetLastError();
                ok(Error == WSAEOPNOTSUPP,
                   "udp-v6: unsupported RIO query failed with error %d, expected WSAEOPNOTSUPP\n", Error);
            }
            closesocket(Socket);
        }
    }

    TestForeignGuid();
    TestMalformedOutput();
    TestMalformedInput(0, "input-0");
    TestMalformedInput(8, "input-8");

    WSACleanup();
}
