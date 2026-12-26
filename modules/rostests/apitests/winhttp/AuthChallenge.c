/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Authentication challenges whose token cannot be decoded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <winhttp.h>

typedef struct _CHALLENGE
{
    PCSTR Name;
    PCSTR Prefix;
    ULONG Length;
    LONG Invalid;
} CHALLENGE;

static const CHALLENGE Challenges[] =
{
    { "no token", "NTLM", 0, -1 },
    { "empty token", "NTLM ", 0, -1 },
    { "valid token", "NTLM ", 1200, -1 },
    { "short token", "NTLM ", 3, -1 },
    { "bad size", "NTLM ", 1202, -1 },
    { "invalid start", "NTLM ", 1200, 0 },
    { "invalid middle", "NTLM ", 1200, 600 },
    { "invalid end", "NTLM ", 1200, 1199 },
    { "negotiate, invalid end", "Negotiate ", 1200, 1199 },
};

static SOCKET Listener;
static const CHALLENGE *Challenge;
static LONG Requests;

static DWORD WINAPI Serve(void *Context)
{
    char Buffer[4096], Token[2048];
    SOCKET Client;
    int Received, Result;

    memset(Token, 'A', Challenge->Length);
    Token[Challenge->Length] = 0;
    if (Challenge->Invalid >= 0)
        Token[Challenge->Invalid] = '!';
    while ((Client = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        Requests++;
        Received = 0;
        do
        {
            Result = recv(Client, Buffer + Received, sizeof(Buffer) - 1 - Received, 0);
            if (Result <= 0)
                break;
            Received += Result;
            Buffer[Received] = 0;
        } while (!strstr(Buffer, "\r\n\r\n"));
        Result = sprintf(Buffer, "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: %s%s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                         Challenge->Prefix, Token);
        send(Client, Buffer, Result, 0);
        shutdown(Client, SD_SEND);
        while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
            ;
        closesocket(Client);
    }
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
    struct sockaddr_in Address = { AF_INET };
    DWORD Status = 0, Size = sizeof(Status), Error = 0;
    int Length = sizeof(Address);
    HINTERNET Session, Connect, Request;
    WSADATA Data;
    BOOL Result;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    CloseHandle(CreateThread(NULL, 0, Serve, NULL, 0, NULL));

    Session = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);
    Request = WinHttpOpenRequest(Connect, NULL, L"/", NULL, NULL, NULL, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    Result = WinHttpSetCredentials(Request, WINHTTP_AUTH_TARGET_SERVER,
                                   *Challenge->Prefix == 'N' && Challenge->Prefix[1] == 'e' ? WINHTTP_AUTH_SCHEME_NEGOTIATE
                                                                                          : WINHTTP_AUTH_SCHEME_NTLM,
                                   L"user", L"password", NULL);
    ok(Result, "WinHttpSetCredentials failed with %lu\n", GetLastError());
    Result = WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(Request, NULL);
    if (!Result)
        Error = GetLastError();
    else
        WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &Status, &Size, NULL);
    trace("%s: result %d, error %lu, status %lu, %ld requests\n", Challenge->Name, Result, Error, Status, Requests);
    ok(Requests <= 4, "%s: %ld requests\n", Challenge->Name, Requests);
    ok(Result && Status == 401, "%s: result %d, error %lu, status %lu\n", Challenge->Name, Result, Error, Status);
    ok(HeapsAreValid(), "%s: a heap is damaged\n", Challenge->Name);
    WinHttpCloseHandle(Request);
    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
    closesocket(Listener);
}

START_TEST(AuthChallenge)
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
        sprintf(CommandLine, "\"%s\" AuthChallenge %u", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %u: CreateProcessA failed with %lu\n", Index, GetLastError());
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
