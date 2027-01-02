/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RPC over HTTP with authentication challenges that cannot be used
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <rpc.h>
#include <rpcdce.h>
#include <rpcdcep.h>

typedef struct _CHALLENGE
{
    PCSTR Name;
    PCSTR Header;
    ULONG Length;
    LONG Invalid;
} CHALLENGE;

static const CHALLENGE Challenges[] =
{
    { "no challenge", "X-Test: ", 0, -1 },
    { "another scheme", "WWW-Authenticate: Basic realm=test", 0, -1 },
    { "no token", "WWW-Authenticate: NTLM", 0, -1 },
    { "empty token", "WWW-Authenticate: NTLM ", 0, -1 },
    { "valid token", "WWW-Authenticate: NTLM ", 1200, -1 },
    { "bad size", "WWW-Authenticate: NTLM ", 1202, -1 },
    { "invalid start", "WWW-Authenticate: NTLM ", 1200, 0 },
    { "invalid end", "WWW-Authenticate: NTLM ", 1200, 1199 },
};

static SOCKET Listener;
static const CHALLENGE *Challenge;
static LONG Requests, Authorizations;

static DWORD WINAPI ServeClient(void *Context)
{
    SOCKET Client = (SOCKET)Context;
    char Buffer[8192], Token[2048];
    int Received, Result;

    memset(Token, 'A', Challenge->Length);
    Token[Challenge->Length] = 0;
    if (Challenge->Invalid >= 0)
        Token[Challenge->Invalid] = '!';
    for (;;)
    {
        Received = 0;
        do
        {
            Result = recv(Client, Buffer + Received, 1, 0);
            if (Result <= 0 || ++Received == sizeof(Buffer) - 1)
            {
                closesocket(Client);
                return 0;
            }
            Buffer[Received] = 0;
        } while (Received < 4 || memcmp(Buffer + Received - 4, "\r\n\r\n", 4));
        InterlockedIncrement(&Requests);
        if (strstr(Buffer, "Authorization: "))
            InterlockedIncrement(&Authorizations);
        Result = sprintf(Buffer, "HTTP/1.1 401 Unauthorized\r\n%s%s\r\nContent-Length: 0\r\nConnection: keep-alive\r\n\r\n",
                         Challenge->Header, Token);
        send(Client, Buffer, Result, 0);
    }
}

static DWORD WINAPI Accept(void *Context)
{
    SOCKET Client;

    while ((Client = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
        CloseHandle(CreateThread(NULL, 0, ServeClient, (void *)Client, 0, NULL));
    return 0;
}

static BOOL HeapsAreValid(void)
{
    HANDLE Heaps[64];
    DWORD Count = GetProcessHeaps(_countof(Heaps), Heaps), Index;
    BOOL Valid = TRUE;

    for (Index = 0; Index < min(Count, _countof(Heaps)); Index++)
        Valid = HeapValidate(Heaps[Index], 0, NULL) && Valid;
    return Valid;
}

static void RunChallenge(void)
{
    static const RPC_CLIENT_INTERFACE Interface =
    {
        sizeof(RPC_CLIENT_INTERFACE),
        {{0x6c7d6a2e, 0x4b0b, 0x4c5e, {0x9b, 0x3a, 0x51, 0x0e, 0x77, 0x21, 0x5c, 0x10}}, {1, 0}},
        {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}},
    };
    RPC_MESSAGE Message = { 0 };
    static WCHAR User[] = L"user", Domain[] = L"", Password[] = L"password";
    static WCHAR Protocol[] = L"ncacn_http", Address[] = L"127.0.0.1", Endpoint[] = L"4747", Options[] = L"RpcProxy=127.0.0.1";
    static ULONG Schemes[] = { RPC_C_HTTP_AUTHN_SCHEME_NTLM };
    SEC_WINNT_AUTH_IDENTITY_W Identity = { User, 4, Domain, 0, Password, 8, SEC_WINNT_AUTH_IDENTITY_UNICODE };
    RPC_HTTP_TRANSPORT_CREDENTIALS_W Credentials = { &Identity, 0, RPC_C_HTTP_AUTHN_TARGET_SERVER, 1, Schemes, NULL };
    RPC_SECURITY_QOS_V2_W Qos = { 2, RPC_C_QOS_CAPABILITIES_DEFAULT, RPC_C_QOS_IDENTITY_STATIC, RPC_C_IMP_LEVEL_IMPERSONATE,
                                  RPC_C_AUTHN_INFO_TYPE_HTTP, { &Credentials } };
    struct sockaddr_in Local = { AF_INET };
    RPC_BINDING_HANDLE Binding = NULL;
    RPC_WSTR String;
    RPC_STATUS Status;
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Local.sin_port = htons(80);
    if (bind(Listener, (struct sockaddr *)&Local, sizeof(Local)))
    {
        skip("Port 80 is in use, error %d\n", WSAGetLastError());
        return;
    }
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    CloseHandle(CreateThread(NULL, 0, Accept, NULL, 0, NULL));

    Status = RpcStringBindingComposeW(NULL, Protocol, Address, Endpoint, Options, &String);
    ok(Status == RPC_S_OK, "RpcStringBindingComposeW returned %ld\n", Status);
    Status = RpcBindingFromStringBindingW(String, &Binding);
    ok(Status == RPC_S_OK, "RpcBindingFromStringBindingW returned %ld\n", Status);
    RpcStringFreeW(&String);
    Status = RpcBindingSetAuthInfoExW(Binding, NULL, RPC_C_AUTHN_LEVEL_CONNECT, RPC_C_AUTHN_WINNT, &Identity, RPC_C_AUTHZ_NONE,
                                      (RPC_SECURITY_QOS *)&Qos);
    ok(Status == RPC_S_OK, "RpcBindingSetAuthInfoExW returned %ld\n", Status);
    Message.Handle = Binding;
    Message.RpcInterfaceInformation = (void *)&Interface;
    Status = I_RpcGetBuffer(&Message);
    if (Status == RPC_S_OK)
    {
        Status = I_RpcSendReceive(&Message);
        I_RpcFreeBuffer(&Message);
    }
    trace("%s: status %ld, %ld requests, %ld with credentials\n", Challenge->Name, Status, Requests, Authorizations);
    ok(Status != RPC_S_OK, "%s: the call succeeded\n", Challenge->Name);
    ok(Requests > 0, "%s: no request\n", Challenge->Name);
    ok(HeapsAreValid(), "%s: a heap is damaged\n", Challenge->Name);
    RpcBindingFree(&Binding);
}

START_TEST(HttpChallenge)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64], **Arguments;
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    UINT Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Challenge = &Challenges[atoi(Arguments[2])];
        RunChallenge();
        return;
    }
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Challenges); Index++)
    {
        sprintf(CommandLine, "\"%s\" HttpChallenge %u", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %u: CreateProcessA failed with %lu\n", Index, GetLastError());
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
