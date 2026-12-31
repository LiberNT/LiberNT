/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The path that WinHTTP requests after a redirect to an absolute, a rooted or a relative location
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <winhttp.h>
#include <stdio.h>

static SOCKET g_Listener;
static USHORT g_Port;
static CHAR g_Location[256];
static CHAR g_Lines[4][256];
static LONG g_Requests;

static DWORD WINAPI ServerThread(LPVOID Parameter)
{
    SOCKET Client;

    while ((Client = accept(g_Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        CHAR Request[4096], Answer[512], *End;
        int Length = 0, Read;

        Request[0] = 0;
        while (Length < (int)sizeof(Request) - 1 && (Read = recv(Client, Request + Length, sizeof(Request) - 1 - Length, 0)) > 0)
        {
            Length += Read;
            Request[Length] = 0;
            if (strstr(Request, "\r\n\r\n"))
                break;
        }
        if ((End = strstr(Request, " HTTP/")) && g_Requests < (LONG)RTL_NUMBER_OF(g_Lines))
        {
            *End = 0;
            lstrcpynA(g_Lines[g_Requests], Request, sizeof(g_Lines[0]));
            g_Requests++;
        }
        if (g_Requests == 1)
            sprintf(Answer, "HTTP/1.1 302 Found\r\nLocation: %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", g_Location);
        else
            strcpy(Answer, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok");
        send(Client, Answer, (int)strlen(Answer), 0);
        shutdown(Client, SD_SEND);
        while (recv(Client, Request, sizeof(Request), 0) > 0);
        closesocket(Client);
    }
    return 0;
}

static VOID TestRedirect(HINTERNET Session, PCWSTR Start, PCSTR Location, PCSTR Line, PCSTR FinalPath)
{
    WCHAR Url[512] = L"";
    CHAR Expected[256], Final[512];
    HINTERNET Connect, Request;
    DWORD Size = sizeof(Url);

    sprintf(g_Location, Location, g_Port);
    sprintf(Expected, "http://127.0.0.1:%u%s", g_Port, FinalPath);
    g_Requests = 0;
    memset(g_Lines, 0, sizeof(g_Lines));
    Connect = WinHttpConnect(Session, L"127.0.0.1", g_Port, 0);
    ok(Connect != NULL, "WinHttpConnect failed, error %lu\n", GetLastError());
    Request = WinHttpOpenRequest(Connect, L"GET", Start, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed, error %lu\n", GetLastError());
    ok(WinHttpSendRequest(Request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0), "%s: WinHttpSendRequest failed, error %lu\n", Location, GetLastError());
    ok(WinHttpReceiveResponse(Request, NULL), "%s: WinHttpReceiveResponse failed, error %lu\n", Location, GetLastError());
    ok(g_Requests == 2, "%s: %ld requests\n", Location, g_Requests);
    ok(!strcmp(g_Lines[1], Line), "%s: the second request is %s, expected %s\n", Location, g_Lines[1], Line);
    ok(WinHttpQueryOption(Request, WINHTTP_OPTION_URL, Url, &Size), "%s: WINHTTP_OPTION_URL failed, error %lu\n", Location, GetLastError());
    WideCharToMultiByte(CP_ACP, 0, Url, -1, Final, sizeof(Final), NULL, NULL);
    ok(!strcmp(Final, Expected), "%s: the URL is %s, expected %s\n", Location, Final, Expected);
    WinHttpCloseHandle(Request);
    WinHttpCloseHandle(Connect);
}

static VOID TestDirect(HINTERNET Session, PCWSTR Path, PCSTR Line)
{
    HINTERNET Connect, Request;

    strcpy(g_Location, "/end");
    g_Requests = 0;
    memset(g_Lines, 0, sizeof(g_Lines));
    Connect = WinHttpConnect(Session, L"127.0.0.1", g_Port, 0);
    ok(Connect != NULL, "WinHttpConnect failed, error %lu\n", GetLastError());
    Request = WinHttpOpenRequest(Connect, L"GET", Path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed, error %lu\n", GetLastError());
    ok(WinHttpSendRequest(Request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, NULL, 0, 0, 0), "%ls: WinHttpSendRequest failed, error %lu\n", Path, GetLastError());
    ok(WinHttpReceiveResponse(Request, NULL), "%ls: WinHttpReceiveResponse failed, error %lu\n", Path, GetLastError());
    ok(!strcmp(g_Lines[0], Line), "%ls: the request is %s, expected %s\n", Path, g_Lines[0], Line);
    WinHttpCloseHandle(Request);
    WinHttpCloseHandle(Connect);
}

START_TEST(RedirectPath)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    HINTERNET Session;
    HANDLE Server;
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    g_Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (g_Listener == INVALID_SOCKET || bind(g_Listener, (struct sockaddr *)&Address, sizeof(Address)) ||
        listen(g_Listener, 5) || getsockname(g_Listener, (struct sockaddr *)&Address, &Length))
    {
        skip("no local socket, error %d\n", WSAGetLastError());
        return;
    }
    g_Port = ntohs(Address.sin_port);
    Server = CreateThread(NULL, 0, ServerThread, NULL, 0, NULL);
    ok(Server != NULL, "CreateThread failed\n");
    Session = WinHttpOpen(L"redirect", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    ok(Session != NULL, "WinHttpOpen failed, error %lu\n", GetLastError());

    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next", "GET /next", "/next");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next#", "GET /next", "/next#");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next#part", "GET /next", "/next#part");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next?a=1#b?c/d", "GET /next?a=1#b?c/d", "/next?a=1#b?c/d");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next?a=1#part", "GET /next?a=1#part", "/next?a=1#part");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next?#part", "GET /next?#part", "/next?#part");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next#b?c", "GET /next", "/next#b?c");
    TestRedirect(Session, L"/start", "/next?a=1#part", "GET /next?a=1#part", "/next?a=1#part");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/next%%23part", "GET /next%23part", "/next%23part");
    TestRedirect(Session, L"/start", "/next?a=1", "GET /next?a=1", "/next?a=1");
    TestRedirect(Session, L"/start", "/ne\"xt?a=\"b\"#\"p", "GET /ne\"xt?a=\"b\"#\"p", "/ne\"xt?a=\"b\"#\"p");
    TestRedirect(Session, L"/start", "http://127.0.0.1:%u/ne\"xt?a=\"b\"#\"p", "GET /ne\"xt?a=\"b\"#\"p", "/ne\"xt?a=\"b\"#\"p");
    TestRedirect(Session, L"/start", "/next#part", "GET /next", "/next#part");
    TestRedirect(Session, L"/start", "next", "GET /next", "/next");
    TestRedirect(Session, L"/start", "next#part", "GET /next", "/next#part");
    TestRedirect(Session, L"/dir/start", "next", "GET /dir/next", "/dir/next");
    TestRedirect(Session, L"/dir/start?a=/b", "next?c=1", "GET /dir/next?c=1", "/dir/next?c=1");

    TestDirect(Session, L"/page#part", "GET /page%23part");
    TestDirect(Session, L"/page?a=1#part", "GET /page?a=1%23part");

    WinHttpCloseHandle(Session);
    closesocket(g_Listener);
    WaitForSingleObject(Server, INFINITE);
    CloseHandle(Server);
    WSACleanup();
}
