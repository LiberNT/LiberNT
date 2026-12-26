/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test TLS renegotiation requested by the server while a response is received
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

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
#define BODY_SIZE 20000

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

typedef struct _RENEGOTIATION_CASE
{
    PCSTR Name;
    ULONG HelloRequests;
    ULONG EarlyData;
    BOOL RequestCertificate;
    DWORD Error;
} RENEGOTIATION_CASE;

static const RENEGOTIATION_CASE Cases[] =
{
    { "none",        0,   0,     FALSE, ERROR_SUCCESS },
    { "simple",      1,   0,     FALSE, ERROR_SUCCESS },
    { "certificate", 1,   0,     TRUE,  ERROR_SUCCESS },
    { "early1900",   1,   1900,  FALSE, ERROR_WINHTTP_SECURE_FAILURE },
    { "early1986",   1,   1986,  FALSE, ERROR_WINHTTP_SECURE_FAILURE },
    { "early1987",   1,   1987,  FALSE, ERROR_WINHTTP_SECURE_FAILURE },
    { "early8000",   1,   8000,  FALSE, ERROR_WINHTTP_SECURE_FAILURE },
    { "early16000",  1,   16000, FALSE, ERROR_WINHTTP_SECURE_FAILURE },
    { "requests61",  61,  0,     FALSE, ERROR_WINHTTP_SECURE_FAILURE },
    { "requests400", 400, 0,     FALSE, ERROR_WINHTTP_SECURE_FAILURE },
};

typedef struct _TLS_SERVER
{
    const RENEGOTIATION_CASE *Case;
    SOCKET Listen;
    SOCKET Socket;
    HANDLE Ready;
    BOOL Cork;
    BOOL Renegotiating;
    BOOL Restarted;
    BOOL Renegotiated;
    ULONG Queued;
    BYTE Queue[0x8000];
    mbedtls_ssl_context Ssl;
    mbedtls_ssl_config Config;
    mbedtls_x509_crt Certificate;
    mbedtls_pk_context Key;
} TLS_SERVER;

static int RandomBytes(void *Context, unsigned char *Buffer, size_t Size)
{
    return psa_generate_random(Buffer, Size) == PSA_SUCCESS ? 0 : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static BOOL ServerFlush(TLS_SERVER *Server)
{
    ULONG Sent = 0;
    int Size;

    while (Sent < Server->Queued)
    {
        Size = send(Server->Socket, (const char *)Server->Queue + Sent, Server->Queued - Sent, 0);
        if (Size <= 0)
            return FALSE;
        Sent += Size;
    }
    Server->Queued = 0;
    return TRUE;
}

static int ServerSend(void *Context, const unsigned char *Buffer, size_t Size)
{
    TLS_SERVER *Server = Context;
    int Sent;

    if (Server->Cork)
    {
        if (Size > sizeof(Server->Queue) - Server->Queued)
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        memcpy(Server->Queue + Server->Queued, Buffer, Size);
        Server->Queued += Size;
        return Size;
    }
    Sent = send(Server->Socket, (const char *)Buffer, Size, 0);
    return Sent > 0 ? Sent : MBEDTLS_ERR_SSL_CONN_EOF;
}

static int ServerRecv(void *Context, unsigned char *Buffer, size_t Size)
{
    TLS_SERVER *Server = Context;
    int Received;

    if (Server->Renegotiating)
    {
        if (!mbedtls_ssl_is_handshake_over(&Server->Ssl))
            Server->Restarted = TRUE;
        else if (Server->Restarted)
            return MBEDTLS_ERR_SSL_WANT_READ;
    }
    if (!ServerFlush(Server))
        return MBEDTLS_ERR_SSL_CONN_EOF;
    Received = recv(Server->Socket, (char *)Buffer, Size, 0);
    return Received > 0 ? Received : MBEDTLS_ERR_SSL_CONN_EOF;
}

static BOOL ServerWrite(TLS_SERVER *Server, const char *Buffer, ULONG Size)
{
    int Written;

    while (Size)
    {
        Written = mbedtls_ssl_write(&Server->Ssl, (const unsigned char *)Buffer, Size);
        if (Written <= 0)
            return FALSE;
        Buffer += Written;
        Size -= Written;
    }
    return TRUE;
}

static void ServeConnection(TLS_SERVER *Server)
{
    static char Response[BODY_SIZE + 128];
    unsigned char Request[1024];
    ULONG Size, i;
    int Ret, Received = 0;

    while ((Ret = mbedtls_ssl_handshake(&Server->Ssl)))
    {
        if (Ret != MBEDTLS_ERR_SSL_WANT_READ && Ret != MBEDTLS_ERR_SSL_WANT_WRITE)
            return;
    }
    do
    {
        Ret = mbedtls_ssl_read(&Server->Ssl, Request + Received, sizeof(Request) - 1 - Received);
        if (Ret <= 0)
            return;
        Received += Ret;
        Request[Received] = 0;
    } while (!strstr((char *)Request, "\r\n\r\n"));

    Size = sprintf(Response, "HTTP/1.1 200 OK\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", BODY_SIZE);
    for (i = 0; i < BODY_SIZE; i++)
        Response[Size++] = 'a' + i % 26;

    Server->Cork = TRUE;
    if (Server->Case->HelloRequests)
    {
        if (Server->Case->RequestCertificate)
            mbedtls_ssl_conf_authmode(&Server->Config, MBEDTLS_SSL_VERIFY_OPTIONAL);
        for (i = 0; i < Server->Case->HelloRequests; i++)
        {
            Ret = mbedtls_ssl_renegotiate(&Server->Ssl);
            if (Ret)
                return;
        }
        if (!ServerWrite(Server, Response, Server->Case->EarlyData) || !ServerFlush(Server))
            return;
        SetEvent(Server->Ready);

        Server->Renegotiating = TRUE;
        Ret = mbedtls_ssl_read(&Server->Ssl, Request, sizeof(Request));
        if (!Server->Restarted || Ret != MBEDTLS_ERR_SSL_WANT_READ)
            return;
        Server->Renegotiating = FALSE;
        Server->Renegotiated = TRUE;
    }
    if (ServerWrite(Server, Response + Server->Case->EarlyData, Size - Server->Case->EarlyData) &&
        !mbedtls_ssl_close_notify(&Server->Ssl))
    {
        ServerFlush(Server);
    }
}

static DWORD WINAPI ServerThread(void *Context)
{
    TLS_SERVER *Server = Context;
    DWORD Timeout = SOCKET_TIMEOUT;

    Server->Socket = accept(Server->Listen, NULL, NULL);
    if (Server->Socket != INVALID_SOCKET)
    {
        setsockopt(Server->Socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
        setsockopt(Server->Socket, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Timeout, sizeof(Timeout));
        ServeConnection(Server);
        shutdown(Server->Socket, SD_SEND);
        while (recv(Server->Socket, (char *)Server->Queue, sizeof(Server->Queue), 0) > 0)
            ;
        closesocket(Server->Socket);
    }
    SetEvent(Server->Ready);
    return 0;
}

static BOOL StartServer(TLS_SERVER *Server)
{
    static const int Suites[] = { MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256, 0 };
    int Ret;

    MbedTlsThreadingInitialize();
    Ret = psa_crypto_init();
    ok(Ret == PSA_SUCCESS, "psa_crypto_init returned %d\n", Ret);
    mbedtls_ssl_init(&Server->Ssl);
    mbedtls_ssl_config_init(&Server->Config);
    mbedtls_x509_crt_init(&Server->Certificate);
    mbedtls_pk_init(&Server->Key);
    Ret = mbedtls_x509_crt_parse_der(&Server->Certificate, ServerCertificate, sizeof(ServerCertificate));
    ok(Ret == 0, "mbedtls_x509_crt_parse_der returned -%#x\n", -Ret);
    Ret = mbedtls_pk_parse_key(&Server->Key, ServerKey, sizeof(ServerKey), NULL, 0, RandomBytes, NULL);
    ok(Ret == 0, "mbedtls_pk_parse_key returned -%#x\n", -Ret);
    mbedtls_ssl_config_defaults(&Server->Config, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_rng(&Server->Config, RandomBytes, NULL);
    mbedtls_ssl_conf_authmode(&Server->Config, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_ciphersuites(&Server->Config, Suites);
    mbedtls_ssl_conf_max_tls_version(&Server->Config, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_renegotiation(&Server->Config, MBEDTLS_SSL_RENEGOTIATION_ENABLED);
    Ret = mbedtls_ssl_conf_own_cert(&Server->Config, &Server->Certificate, &Server->Key);
    ok(Ret == 0, "mbedtls_ssl_conf_own_cert returned -%#x\n", -Ret);
    Ret = mbedtls_ssl_setup(&Server->Ssl, &Server->Config);
    ok(Ret == 0, "mbedtls_ssl_setup returned -%#x\n", -Ret);
    mbedtls_ssl_set_bio(&Server->Ssl, Server, ServerSend, ServerRecv, NULL);
    return Ret == 0;
}

static BOOL ReadBody(HINTERNET Request, PDWORD Total, PDWORD Bad)
{
    char Buffer[1000];
    DWORD Read, i;

    *Total = *Bad = 0;
    for (;;)
    {
        if (!WinHttpReadData(Request, Buffer, sizeof(Buffer), &Read))
            return FALSE;
        if (!Read)
            return TRUE;
        for (i = 0; i < Read; i++, (*Total)++)
        {
            if (Buffer[i] != (char)('a' + *Total % 26))
                (*Bad)++;
        }
    }
}

static BOOL HeapsAreValid(void)
{
    HANDLE Heaps[64];
    DWORD Count = GetProcessHeaps(ARRAYSIZE(Heaps), Heaps), i;
    BOOL Valid = TRUE;

    for (i = 0; i < min(Count, ARRAYSIZE(Heaps)); i++)
        Valid = HeapValidate(Heaps[i], 0, NULL) && Valid;
    return Valid;
}

static void RunCase(const RENEGOTIATION_CASE *Case)
{
    static TLS_SERVER Server;
    DWORD Flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                  SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
    DWORD Status = 0, Size = sizeof(Status), Total = 0, Bad = 0, Error = 0;
    struct sockaddr_in Address = { AF_INET };
    int AddressSize = sizeof(Address);
    HINTERNET Session, Connect, Request;
    HANDLE Thread;
    WSADATA Data;
    BOOL Ret;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Server.Case = Case;
    if (!StartServer(&Server))
        return;
    Server.Ready = CreateEventW(NULL, TRUE, !Case->HelloRequests, NULL);
    Server.Listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Ret = !bind(Server.Listen, (struct sockaddr *)&Address, sizeof(Address)) && !listen(Server.Listen, 1) &&
          !getsockname(Server.Listen, (struct sockaddr *)&Address, &AddressSize);
    ok(Ret, "Cannot listen on the loopback address, error %d\n", WSAGetLastError());
    if (!Ret)
        return;
    Thread = CreateThread(NULL, 0, ServerThread, &Server, 0, NULL);

    Session = WinHttpOpen(L"LiberNT apitest", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    WinHttpSetTimeouts(Session, SOCKET_TIMEOUT, SOCKET_TIMEOUT, SOCKET_TIMEOUT, SOCKET_TIMEOUT);
    Connect = WinHttpConnect(Session, L"localhost", ntohs(Address.sin_port), 0);
    Request = WinHttpOpenRequest(Connect, L"GET", L"/", NULL, NULL, NULL, WINHTTP_FLAG_SECURE);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    ok(WinHttpSetOption(Request, WINHTTP_OPTION_SECURITY_FLAGS, &Flags, sizeof(Flags)),
       "Setting the security flags failed with %lu\n", GetLastError());
    ok(WinHttpSetOption(Request, WINHTTP_OPTION_CLIENT_CERT_CONTEXT, WINHTTP_NO_CLIENT_CERT_CONTEXT, 0),
       "Setting no client certificate failed with %lu\n", GetLastError());

    Ret = WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0);
    if (Ret)
    {
        WaitForSingleObject(Server.Ready, INFINITE);
        Ret = WinHttpReceiveResponse(Request, NULL);
    }
    if (Ret)
    {
        WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &Status, &Size, NULL);
        Ret = ReadBody(Request, &Total, &Bad);
    }
    if (!Ret)
        Error = GetLastError();
    ok(Error == Case->Error, "The request ended with error %lu\n", Error);
    ok(Status == (Case->Error ? 0 : HTTP_STATUS_OK), "Status %lu\n", Status);
    ok(Total == (Case->Error ? 0 : BODY_SIZE), "Read %lu bytes\n", Total);
    ok(Bad == 0, "%lu bytes are wrong\n", Bad);
    ok(HeapsAreValid(), "The heap is damaged\n");

    WinHttpCloseHandle(Request);
    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
    closesocket(Server.Listen);
    WaitForSingleObject(Thread, INFINITE);
    ok(Server.Renegotiated == (Case->HelloRequests && !Case->Error), "Renegotiated %d\n", Server.Renegotiated);
    CloseHandle(Thread);
}

START_TEST(Renegotiation)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    char Command[MAX_PATH + 64];
    PROCESS_INFORMATION Process;
    char **Argv;
    ULONG i;
    BOOL Ret;

    if (winetest_get_mainargs(&Argv) >= 3)
    {
        for (i = 0; i < ARRAYSIZE(Cases); i++)
        {
            if (!strcmp(Argv[2], Cases[i].Name))
                RunCase(&Cases[i]);
        }
        return;
    }

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("%s", Cases[i].Name);
        sprintf(Command, "\"%s\" Renegotiation %s", Argv[0], Cases[i].Name);
        Ret = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
        ok(Ret, "CreateProcess failed with %lu\n", GetLastError());
        if (Ret)
        {
            winetest_wait_child_process(Process.hProcess);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
        winetest_pop_context();
    }
}
