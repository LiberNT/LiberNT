/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which requests use a connection again after NTLM authentication
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <stdio.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <winhttp.h>
#include <wincrypt.h>
#define SECURITY_WIN32
#include <security.h>

#define SOCKET_TIMEOUT 60000
#define MAX_LINES 32

static SOCKET Listener, ProxyListener;
static CRITICAL_SECTION Lock;
static char Lines[MAX_LINES][64];
static LONG LineCount, Connections;

static void Record(LONG Connection, PCSTR Path, PCSTR Sent)
{
    EnterCriticalSection(&Lock);
    if (LineCount < MAX_LINES)
        _snprintf(Lines[LineCount++], sizeof(Lines[0]) - 1, "%ld %s %s", Connection, Path, Sent);
    LeaveCriticalSection(&Lock);
}

static void Challenge(const BYTE *Token, ULONG Size, char *Text, ULONG TextSize)
{
    CredHandle Credentials;
    CtxtHandle Context;
    TimeStamp Expiry;
    SecBuffer In = { Size, SECBUFFER_TOKEN, (void *)Token }, Out = { 0, SECBUFFER_TOKEN, NULL };
    SecBufferDesc InDesc = { SECBUFFER_VERSION, 1, &In }, OutDesc = { SECBUFFER_VERSION, 1, &Out };
    BYTE Buffer[4096];
    ULONG Attributes;
    SECURITY_STATUS Status;

    Text[0] = 0;
    Out.cbBuffer = sizeof(Buffer);
    Out.pvBuffer = Buffer;
    Status = AcquireCredentialsHandleA(NULL, (char *)"NTLM", SECPKG_CRED_INBOUND, NULL, NULL, NULL, NULL, &Credentials,
                                       &Expiry);
    ok(Status == SEC_E_OK, "AcquireCredentialsHandle returned %#lx\n", Status);
    if (Status != SEC_E_OK)
        return;
    Status = AcceptSecurityContext(&Credentials, NULL, &InDesc, 0, SECURITY_NATIVE_DREP, &Context, &OutDesc,
                                   &Attributes, &Expiry);
    ok(Status == SEC_I_CONTINUE_NEEDED, "AcceptSecurityContext returned %#lx\n", Status);
    if (Status == SEC_I_CONTINUE_NEEDED)
    {
        ok(CryptBinaryToStringA(Buffer, Out.cbBuffer, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, Text, &TextSize),
           "CryptBinaryToString failed with %lu\n", GetLastError());
        DeleteSecurityContext(&Context);
    }
    FreeCredentialsHandle(&Credentials);
}

/* Like a server that keeps the NTLM identity for the life of the connection */
static DWORD WINAPI ServeClient(void *Context)
{
    SOCKET Client = (SOCKET)Context;
    LONG Connection = InterlockedIncrement(&Connections);
    char Request[8192], Response[8192], Text[6000], Path[32], *Value, *End;
    DWORD Timeout = SOCKET_TIMEOUT, Size;
    BOOL Authenticated = FALSE, Proxy;
    BYTE Token[4096];
    int Received, Result;
    PCSTR Sent;

    setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
    for (;;)
    {
        Received = 0;
        do
        {
            Result = recv(Client, Request + Received, sizeof(Request) - 1 - Received, 0);
            if (Result <= 0)
                goto Done;
            Received += Result;
            Request[Received] = 0;
        } while (!strstr(Request, "\r\n\r\n"));

        if (sscanf(Request, "GET %31s", Path) != 1)
            goto Done;
        /* A request for an absolute URL came to us as to a proxy */
        Proxy = !strncmp(Path, "http:", 5);
        if (Proxy)
            memmove(Path, strrchr(Path, '/'), strlen(strrchr(Path, '/')) + 1);
        Value = strstr(Request, Proxy ? "\r\nProxy-Authorization: NTLM " : "\r\nAuthorization: NTLM ");
        Text[0] = 0;
        Sent = "none";
        if (Value)
        {
            Value = strstr(Value, "NTLM ") + 5;
            End = strstr(Value, "\r\n");
            Size = sizeof(Token);
            if (!CryptStringToBinaryA(Value, (DWORD)(End - Value), CRYPT_STRING_BASE64, Token, &Size, NULL, NULL) ||
                Size < 12)
                goto Done;
            if (Token[8] == 1)
            {
                Sent = "negotiate";
                Challenge(Token, Size, Text, sizeof(Text));
            }
            else
            {
                Sent = "authenticate";
                Authenticated = TRUE;
            }
        }
        Record(Connection, Path, Sent);

        if (Authenticated || !strncmp(Path, "/open", 5))
            strcpy(Response, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
        else
            sprintf(Response, "HTTP/1.1 %s\r\n%s: NTLM%s%s\r\nContent-Length: 0\r\n\r\n",
                    Proxy ? "407 Proxy Authentication Required" : "401 Unauthorized",
                    Proxy ? "Proxy-Authenticate" : "WWW-Authenticate", Text[0] ? " " : "", Text);
        send(Client, Response, strlen(Response), 0);
    }
Done:
    closesocket(Client);
    return 0;
}

static DWORD WINAPI Accept(void *Context)
{
    SOCKET Client;

    while ((Client = accept((SOCKET)Context, NULL, NULL)) != INVALID_SOCKET)
        CloseHandle(CreateThread(NULL, 0, ServeClient, (void *)Client, 0, NULL));
    return 0;
}

static SOCKET Listen(USHORT *Port)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    SOCKET Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Socket, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Socket, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Socket, (struct sockaddr *)&Address, &Length);
    *Port = ntohs(Address.sin_port);
    CloseHandle(CreateThread(NULL, 0, Accept, (void *)Socket, 0, NULL));
    return Socket;
}

static DWORD Get(HINTERNET Session, PCWSTR Host, USHORT Port, PCWSTR Path, PCWSTR User, DWORD Target)
{
    HINTERNET Connect, Request;
    DWORD Status = 0, Size = sizeof(Status), Read, Disable = WINHTTP_DISABLE_AUTHENTICATION;
    char Buffer[64];
    int Attempt;

    Connect = WinHttpConnect(Session, Host, Port, 0);
    Request = WinHttpOpenRequest(Connect, NULL, Path, NULL, NULL, NULL, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    if (!User)
        ok(WinHttpSetOption(Request, WINHTTP_OPTION_DISABLE_FEATURE, &Disable, sizeof(Disable)),
           "WinHttpSetOption failed with %lu\n", GetLastError());
    for (Attempt = 0; Attempt < 3; Attempt++)
    {
        if (!WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(Request, NULL))
        {
            Status = GetLastError();
            break;
        }
        Size = sizeof(Status);
        WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &Status, &Size, NULL);
        while (WinHttpReadData(Request, Buffer, sizeof(Buffer), &Read) && Read)
            ;
        if (!User || (Status != 401 && Status != 407) || Attempt)
            break;
        ok(WinHttpSetCredentials(Request, Target, WINHTTP_AUTH_SCHEME_NTLM, User, L"password", NULL),
           "WinHttpSetCredentials failed with %lu\n", GetLastError());
    }
    WinHttpCloseHandle(Request);
    WinHttpCloseHandle(Connect);
    return Status;
}

static void Check(PCWSTR Path, DWORD Status, DWORD Expected, ...)
{
    va_list Arguments;
    PCSTR Line;
    LONG Index = 0;

    ok(Status == Expected, "%ls: status %lu\n", Path, Status);
    EnterCriticalSection(&Lock);
    va_start(Arguments, Expected);
    while ((Line = va_arg(Arguments, PCSTR)))
    {
        ok(Index < LineCount && !strcmp(Lines[Index], Line), "%ls: request %ld is '%s', expected '%s'\n", Path, Index,
           Index < LineCount ? Lines[Index] : "missing", Line);
        Index++;
    }
    va_end(Arguments);
    ok(Index == LineCount, "%ls: %ld requests\n", Path, LineCount);
    LineCount = 0;
    LeaveCriticalSection(&Lock);
}

/* A proxy may see the request once more before the client signs in */
static void CheckProxyLogin(DWORD Status, PCSTR First, PCSTR Last)
{
    LONG Index;

    ok(Status == 200, "status %lu\n", Status);
    EnterCriticalSection(&Lock);
    ok(LineCount >= 3, "%ld requests\n", LineCount);
    for (Index = 0; Index < LineCount; Index++)
        ok(!strncmp(Lines[Index], First, strlen(First)), "request %ld is '%s'\n", Index, Lines[Index]);
    ok(LineCount && !strcmp(Lines[LineCount - 1], Last), "the last request is '%s'\n",
       LineCount ? Lines[LineCount - 1] : "missing");
    LineCount = 0;
    LeaveCriticalSection(&Lock);
}

#define SERVER(session, path, user) Get(session, L"127.0.0.1", Port, path, user, WINHTTP_AUTH_TARGET_SERVER)
#define PROXY(session, path, user) Get(session, L"server.test", 80, path, user, WINHTTP_AUTH_TARGET_PROXY)

START_TEST(AuthenticatedConnection)
{
    HINTERNET First, Second, Third, Proxied, OtherProxied;
    WSADATA Data;
    WCHAR Proxy[64];
    USHORT Port, ProxyPort;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    InitializeCriticalSection(&Lock);
    Listener = Listen(&Port);
    ProxyListener = Listen(&ProxyPort);

    First = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    Second = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    Third = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    ok(First && Second && Third, "WinHttpOpen failed with %lu\n", GetLastError());

    Check(L"/open/a", SERVER(First, L"/open/a", NULL), 200, "1 /open/a none", NULL);
    Check(L"/open/b", SERVER(Second, L"/open/b", NULL), 200, "1 /open/b none", NULL);
    Check(L"/login", SERVER(First, L"/login", L"first"), 200,
          "1 /login none", "1 /login negotiate", "1 /login authenticate", NULL);
    Check(L"/again", SERVER(First, L"/again", NULL), 200, "1 /again none", NULL);
    Check(L"/other", SERVER(Second, L"/other", NULL), 401, "2 /other none", NULL);
    Check(L"/third", SERVER(Third, L"/third", L"third"), 200,
          "2 /third none", "2 /third negotiate", "2 /third authenticate", NULL);
    Check(L"/second", SERVER(Second, L"/second", NULL), 401, "3 /second none", NULL);

    swprintf(Proxy, _countof(Proxy), L"127.0.0.1:%u", ProxyPort);
    Proxied = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NAMED_PROXY, Proxy, L"", 0);
    OtherProxied = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NAMED_PROXY, Proxy, L"", 0);
    CheckProxyLogin(PROXY(Proxied, L"/p-login", L"first"), "4 /p-login ", "4 /p-login authenticate");
    Check(L"/p-again", PROXY(Proxied, L"/p-again", NULL), 200, "4 /p-again none", NULL);
    Check(L"/p-other", PROXY(OtherProxied, L"/p-other", NULL), 407, "5 /p-other none", NULL);

    WinHttpCloseHandle(First);
    WinHttpCloseHandle(Second);
    WinHttpCloseHandle(Third);
    WinHttpCloseHandle(Proxied);
    WinHttpCloseHandle(OtherProxied);
    closesocket(Listener);
    closesocket(ProxyListener);
}
