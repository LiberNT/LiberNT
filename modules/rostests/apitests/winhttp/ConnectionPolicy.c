/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Idle secure connections are used again only for the same server and the same checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <winhttp.h>
#include <mbedtls/ssl.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

#define SOCKET_TIMEOUT 60000
#define MAX_LINES 16
#define IGNORE_ALL (SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID | \
                    SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE)

VOID MbedTlsThreadingInitialize(VOID);

static const BYTE ServerCertificate[] =
{
    0x30, 0x82, 0x01, 0xb6, 0x30, 0x82, 0x01, 0x5c, 0xa0, 0x03, 0x02, 0x01,
    0x02, 0x02, 0x14, 0x6e, 0xe7, 0x4d, 0x9e, 0x7f, 0x02, 0x30, 0x94, 0xed,
    0xbd, 0xb5, 0xfa, 0xc8, 0x50, 0xfc, 0x81, 0x23, 0xb0, 0xb5, 0x4a, 0x30,
    0x0a, 0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x04, 0x03, 0x02, 0x30,
    0x14, 0x31, 0x12, 0x30, 0x10, 0x06, 0x03, 0x55, 0x04, 0x03, 0x0c, 0x09,
    0x6c, 0x6f, 0x63, 0x61, 0x6c, 0x68, 0x6f, 0x73, 0x74, 0x30, 0x20, 0x17,
    0x0d, 0x32, 0x36, 0x31, 0x32, 0x32, 0x35, 0x31, 0x37, 0x35, 0x36, 0x30,
    0x35, 0x5a, 0x18, 0x0f, 0x32, 0x31, 0x32, 0x36, 0x31, 0x32, 0x30, 0x31,
    0x31, 0x37, 0x35, 0x36, 0x30, 0x35, 0x5a, 0x30, 0x14, 0x31, 0x12, 0x30,
    0x10, 0x06, 0x03, 0x55, 0x04, 0x03, 0x0c, 0x09, 0x6c, 0x6f, 0x63, 0x61,
    0x6c, 0x68, 0x6f, 0x73, 0x74, 0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a,
    0x86, 0x48, 0xce, 0x3d, 0x02, 0x01, 0x06, 0x08, 0x2a, 0x86, 0x48, 0xce,
    0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00, 0x04, 0x4d, 0x31, 0xff, 0x9b,
    0xfb, 0x87, 0x4a, 0x7a, 0x95, 0xa4, 0x95, 0x7d, 0xda, 0x47, 0x22, 0x53,
    0xcd, 0xb8, 0xf4, 0x83, 0xe2, 0x38, 0xf1, 0x6e, 0x4e, 0xca, 0xa2, 0x03,
    0x6a, 0x1e, 0x6e, 0x2b, 0xde, 0x36, 0x59, 0xbd, 0x33, 0xc2, 0x19, 0x34,
    0xa6, 0x10, 0x65, 0x57, 0x0b, 0x94, 0xbb, 0x48, 0x93, 0xed, 0x63, 0x80,
    0xaa, 0x48, 0x75, 0xa7, 0x52, 0xa5, 0x16, 0xeb, 0xb5, 0x67, 0x12, 0xd3,
    0xa3, 0x81, 0x89, 0x30, 0x81, 0x86, 0x30, 0x1d, 0x06, 0x03, 0x55, 0x1d,
    0x0e, 0x04, 0x16, 0x04, 0x14, 0x08, 0xbf, 0xa9, 0xbe, 0x2c, 0x34, 0x61,
    0x3d, 0x04, 0x91, 0x2f, 0xf6, 0x10, 0x72, 0xf4, 0x30, 0xfa, 0x54, 0xa6,
    0x87, 0x30, 0x1f, 0x06, 0x03, 0x55, 0x1d, 0x23, 0x04, 0x18, 0x30, 0x16,
    0x80, 0x14, 0x08, 0xbf, 0xa9, 0xbe, 0x2c, 0x34, 0x61, 0x3d, 0x04, 0x91,
    0x2f, 0xf6, 0x10, 0x72, 0xf4, 0x30, 0xfa, 0x54, 0xa6, 0x87, 0x30, 0x0f,
    0x06, 0x03, 0x55, 0x1d, 0x13, 0x01, 0x01, 0xff, 0x04, 0x05, 0x30, 0x03,
    0x01, 0x01, 0xff, 0x30, 0x14, 0x06, 0x03, 0x55, 0x1d, 0x11, 0x04, 0x0d,
    0x30, 0x0b, 0x82, 0x09, 0x6c, 0x6f, 0x63, 0x61, 0x6c, 0x68, 0x6f, 0x73,
    0x74, 0x30, 0x1d, 0x06, 0x03, 0x55, 0x1d, 0x25, 0x04, 0x16, 0x30, 0x14,
    0x06, 0x08, 0x2b, 0x06, 0x01, 0x05, 0x05, 0x07, 0x03, 0x01, 0x06, 0x08,
    0x2b, 0x06, 0x01, 0x05, 0x05, 0x07, 0x03, 0x02, 0x30, 0x0a, 0x06, 0x08,
    0x2a, 0x86, 0x48, 0xce, 0x3d, 0x04, 0x03, 0x02, 0x03, 0x48, 0x00, 0x30,
    0x45, 0x02, 0x20, 0x0c, 0x48, 0x3e, 0xb9, 0xd1, 0xac, 0x06, 0x19, 0xc0,
    0xdf, 0x37, 0x3a, 0xdd, 0x86, 0x61, 0x95, 0x07, 0x62, 0x00, 0x7b, 0xf2,
    0xc5, 0x0a, 0x82, 0x8c, 0xf0, 0x70, 0x24, 0x3e, 0x6f, 0xd2, 0x32, 0x02,
    0x21, 0x00, 0x85, 0xaf, 0xb2, 0x6d, 0x52, 0x5c, 0x9f, 0xdb, 0x67, 0xf2,
    0xb3, 0x97, 0x0c, 0xad, 0x4c, 0x17, 0x1b, 0xd2, 0x08, 0x58, 0xdf, 0xcc,
    0x30, 0x4e, 0x9d, 0xab, 0xa8, 0x68, 0x40, 0x2e, 0x23, 0xc3
};

static const BYTE ServerKey[] =
{
    0x30, 0x77, 0x02, 0x01, 0x01, 0x04, 0x20, 0x40, 0xb8, 0x3f, 0xbd, 0xdb,
    0xbe, 0x85, 0x06, 0x77, 0xaf, 0x4a, 0xbd, 0xad, 0x76, 0x5d, 0xc0, 0xbc,
    0x01, 0xae, 0x8d, 0xd7, 0xf9, 0x95, 0xcf, 0xea, 0xcc, 0x69, 0xcb, 0xc0,
    0x31, 0xe0, 0x00, 0xa0, 0x0a, 0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d,
    0x03, 0x01, 0x07, 0xa1, 0x44, 0x03, 0x42, 0x00, 0x04, 0x4d, 0x31, 0xff,
    0x9b, 0xfb, 0x87, 0x4a, 0x7a, 0x95, 0xa4, 0x95, 0x7d, 0xda, 0x47, 0x22,
    0x53, 0xcd, 0xb8, 0xf4, 0x83, 0xe2, 0x38, 0xf1, 0x6e, 0x4e, 0xca, 0xa2,
    0x03, 0x6a, 0x1e, 0x6e, 0x2b, 0xde, 0x36, 0x59, 0xbd, 0x33, 0xc2, 0x19,
    0x34, 0xa6, 0x10, 0x65, 0x57, 0x0b, 0x94, 0xbb, 0x48, 0x93, 0xed, 0x63,
    0x80, 0xaa, 0x48, 0x75, 0xa7, 0x52, 0xa5, 0x16, 0xeb, 0xb5, 0x67, 0x12,
    0xd3
};

static SOCKET Listener;
static CRITICAL_SECTION Lock;
static char Lines[MAX_LINES][128];
static LONG LineCount;
static mbedtls_ssl_config Config;
static mbedtls_x509_crt Certificate;
static mbedtls_pk_context Key;

static int RandomBytes(void *Context, unsigned char *Buffer, size_t Size)
{
    return psa_generate_random(Buffer, Size) == PSA_SUCCESS ? 0 : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int ServerSend(void *Context, const unsigned char *Buffer, size_t Size)
{
    int Sent = send((SOCKET)Context, (const char *)Buffer, Size, 0);

    return Sent > 0 ? Sent : MBEDTLS_ERR_SSL_CONN_EOF;
}

static int ServerRecv(void *Context, unsigned char *Buffer, size_t Size)
{
    int Received = recv((SOCKET)Context, (char *)Buffer, Size, 0);

    return Received > 0 ? Received : MBEDTLS_ERR_SSL_CONN_EOF;
}

static void Record(PCSTR Format, PCSTR Text)
{
    EnterCriticalSection(&Lock);
    if (LineCount < MAX_LINES)
        _snprintf(Lines[LineCount++], sizeof(Lines[0]) - 1, Format, Text);
    LeaveCriticalSection(&Lock);
}

static DWORD WINAPI ServeClient(void *Context)
{
    static const char Established[] = "HTTP/1.1 200 Connection established\r\n\r\n";
    static const char Response[] = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: keep-alive\r\n\r\nok";
    SOCKET Client = (SOCKET)Context;
    char Request[4096], First;
    mbedtls_ssl_context Ssl;
    DWORD Timeout = SOCKET_TIMEOUT;
    int Received, Result;

    setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    if (recv(Client, &First, 1, MSG_PEEK) == 1 && First == 'C')
    {
        Received = 0;
        do
        {
            Result = recv(Client, Request + Received, 1, 0);
            if (Result <= 0 || ++Received == sizeof(Request) - 1)
                goto Done;
            Request[Received] = 0;
        } while (Received < 4 || memcmp(Request + Received - 4, "\r\n\r\n", 4));
        *strstr(Request, " HTTP/") = 0;
        Record("%s", Request);
        send(Client, Established, sizeof(Established) - 1, 0);
    }
    else
    {
        Record("%s", "direct");
    }

    mbedtls_ssl_init(&Ssl);
    if (!mbedtls_ssl_setup(&Ssl, &Config))
    {
        mbedtls_ssl_set_bio(&Ssl, (void *)Client, ServerSend, ServerRecv, NULL);
        while ((Result = mbedtls_ssl_handshake(&Ssl)) == MBEDTLS_ERR_SSL_WANT_READ || Result == MBEDTLS_ERR_SSL_WANT_WRITE)
            ;
        while (!Result)
        {
            Received = 0;
            do
            {
                Result = mbedtls_ssl_read(&Ssl, (unsigned char *)Request + Received, sizeof(Request) - 1 - Received);
                if (Result <= 0)
                    break;
                Received += Result;
                Request[Received] = 0;
            } while (!strstr(Request, "\r\n\r\n"));
            if (Result <= 0)
                break;
            *strstr(Request, " HTTP/") = 0;
            Record("GET %s", strrchr(Request, '/'));
            Result = mbedtls_ssl_write(&Ssl, (const unsigned char *)Response, sizeof(Response) - 1) != sizeof(Response) - 1;
        }
    }
    mbedtls_ssl_free(&Ssl);
Done:
    closesocket(Client);
    return 0;
}

static DWORD WINAPI Accept(void *Context)
{
    SOCKET Client;

    while ((Client = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
        CloseHandle(CreateThread(NULL, 0, ServeClient, (void *)Client, 0, NULL));
    return 0;
}

static DWORD Get(HINTERNET Session, PCWSTR Host, USHORT Port, PCWSTR Path, DWORD Flags)
{
    HINTERNET Connect, Request;
    char Buffer[64];
    DWORD Read, Error = ERROR_SUCCESS;

    Connect = WinHttpConnect(Session, Host, Port, 0);
    Request = WinHttpOpenRequest(Connect, NULL, Path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    if (Flags)
        ok(WinHttpSetOption(Request, WINHTTP_OPTION_SECURITY_FLAGS, &Flags, sizeof(Flags)), "WinHttpSetOption failed with %lu\n",
           GetLastError());
    if (!WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(Request, NULL))
        Error = GetLastError();
    while (!Error && WinHttpReadData(Request, Buffer, sizeof(Buffer), &Read) && Read)
        ;
    WinHttpCloseHandle(Request);
    WinHttpCloseHandle(Connect);
    return Error;
}

static void Check(PCSTR Name, ...)
{
    va_list Arguments;
    PCSTR Expected;
    LONG Index = 0;

    EnterCriticalSection(&Lock);
    va_start(Arguments, Name);
    while ((Expected = va_arg(Arguments, PCSTR)))
    {
        ok(Index < LineCount && !strcmp(Lines[Index], Expected), "%s: event %ld is %s, expected %s\n", Name, Index,
           Index < LineCount ? Lines[Index] : "missing", Expected);
        Index++;
    }
    va_end(Arguments);
    for (Index = 0; Index < LineCount; Index++)
        trace("%s: event %ld: %s\n", Name, Index, Lines[Index]);
    LineCount = 0;
    LeaveCriticalSection(&Lock);
}

START_TEST(ConnectionPolicy)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    HINTERNET Proxied, Direct, Other;
    WSADATA Data;
    WCHAR Proxy[64];
    USHORT Port;
    DWORD Error;
    LONG Index;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    InitializeCriticalSection(&Lock);
    MbedTlsThreadingInitialize();
    ok(psa_crypto_init() == PSA_SUCCESS, "psa_crypto_init failed\n");
    mbedtls_ssl_config_init(&Config);
    mbedtls_x509_crt_init(&Certificate);
    mbedtls_pk_init(&Key);
    ok(!mbedtls_x509_crt_parse_der(&Certificate, ServerCertificate, sizeof(ServerCertificate)), "No certificate\n");
    ok(!mbedtls_pk_parse_key(&Key, ServerKey, sizeof(ServerKey), NULL, 0, RandomBytes, NULL), "No key\n");
    mbedtls_ssl_config_defaults(&Config, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_rng(&Config, RandomBytes, NULL);
    mbedtls_ssl_conf_authmode(&Config, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_max_tls_version(&Config, MBEDTLS_SSL_VERSION_TLS1_2);
    ok(!mbedtls_ssl_conf_own_cert(&Config, &Certificate, &Key), "mbedtls_ssl_conf_own_cert failed\n");

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    Port = ntohs(Address.sin_port);
    CloseHandle(CreateThread(NULL, 0, Accept, NULL, 0, NULL));

    swprintf(Proxy, _countof(Proxy), L"127.0.0.1:%u", Port);
    Proxied = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NAMED_PROXY, Proxy, L"", 0);
    Direct = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    Other = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    ok(Proxied && Direct && Other, "WinHttpOpen failed with %lu\n", GetLastError());

    Error = Get(Proxied, L"one.test", 443, L"/first", IGNORE_ALL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    Error = Get(Proxied, L"one.test", 443, L"/second", IGNORE_ALL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    Check("same server", "CONNECT one.test:443", "GET /first", "GET /second", NULL);

    Error = Get(Proxied, L"two.test", 443, L"/third", IGNORE_ALL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    Check("another server", "CONNECT two.test:443", "GET /third", NULL);

    Error = Get(Proxied, L"two.test", 8443, L"/fourth", IGNORE_ALL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    Check("another port", "CONNECT two.test:8443", "GET /fourth", NULL);

    Error = Get(Direct, L"localhost", Port, L"/lenient", IGNORE_ALL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    Error = Get(Direct, L"localhost", Port, L"/same", 0);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    Check("same session", "direct", "GET /lenient", "GET /same", NULL);

    Error = Get(Other, L"localhost", Port, L"/strict", 0);
    ok(Error == ERROR_WINHTTP_SECURE_FAILURE, "error %lu\n", Error);
    Error = Get(Other, L"localhost", Port, L"/date", SECURITY_FLAG_IGNORE_CERT_DATE_INVALID);
    ok(Error == ERROR_WINHTTP_SECURE_FAILURE, "error %lu\n", Error);
    for (Index = 0; Index < LineCount; Index++)
        ok(!strcmp(Lines[Index], "direct"), "another session: event %ld is %s\n", Index, Lines[Index]);
    Check("another session", "direct", NULL);

    WinHttpCloseHandle(Proxied);
    WinHttpCloseHandle(Direct);
    WinHttpCloseHandle(Other);
    closesocket(Listener);
}
