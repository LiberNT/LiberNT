/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Which part of a URL with a fragment reaches the server, for a direct request (all of it) and for a redirect (without the fragment)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <wininet.h>
#include <stdio.h>

static SOCKET g_Listener;
static USHORT g_Port;
static CHAR g_Location[256];
static CHAR g_Lines[4][256];
static LONG g_Requests;
static CHAR g_Redirect[512];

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
        if (g_Location[0] && g_Requests == 1)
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

static VOID CALLBACK StatusCallback(HINTERNET Handle, DWORD_PTR Context, DWORD Status, LPVOID Info, DWORD Length)
{
    if (Status == INTERNET_STATUS_REDIRECT)
        lstrcpynA(g_Redirect, Info, sizeof(g_Redirect));
}

static VOID CheckFinal(HINTERNET Request, PCSTR Name, PCSTR ExpectedUrl)
{
    CHAR Url[512] = "", Expected[512], Body[8] = "";
    DWORD Size = sizeof(Url), Read = 0;

    sprintf(Expected, ExpectedUrl, g_Port);
    ok(InternetQueryOptionA(Request, INTERNET_OPTION_URL, Url, &Size), "%s: INTERNET_OPTION_URL failed, error %lu\n", Name, GetLastError());
    ok(!strcmp(Url, Expected), "%s: the URL is %s, expected %s\n", Name, Url, Expected);
    ok(InternetReadFile(Request, Body, sizeof(Body) - 1, &Read) && Read == 2, "%s: read %lu bytes, error %lu\n", Name, Read, GetLastError());
}

static VOID TestRedirect(HINTERNET Internet, PCSTR Location, PCSTR Line, PCSTR FinalUrl)
{
    CHAR Url[128], Notified[sizeof(g_Location) + 32];
    HINTERNET Request;

    sprintf(g_Location, Location, g_Port);
    if (g_Location[0] == '/')
        sprintf(Notified, "http://127.0.0.1:%u%s", g_Port, g_Location);
    else
        strcpy(Notified, g_Location);
    g_Redirect[0] = 0;
    g_Requests = 0;
    memset(g_Lines, 0, sizeof(g_Lines));
    sprintf(Url, "http://127.0.0.1:%u/start", g_Port);
    Request = InternetOpenUrlA(Internet, Url, NULL, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 1);
    ok(Request != NULL, "%s: InternetOpenUrl failed, error %lu\n", Location, GetLastError());
    if (!Request)
        return;
    ok(g_Requests == 2, "%s: %ld requests\n", Location, g_Requests);
    ok(!strcmp(g_Lines[0], "GET /start"), "%s: the first request is %s\n", Location, g_Lines[0]);
    ok(!strcmp(g_Lines[1], Line), "%s: the second request is %s, expected %s\n", Location, g_Lines[1], Line);
    ok(!strcmp(g_Redirect, Notified), "%s: the notification has %s, expected %s\n", Location, g_Redirect, Notified);
    CheckFinal(Request, Location, FinalUrl);
    InternetCloseHandle(Request);
}

static VOID TestOpenUrl(HINTERNET Internet, PCSTR Path, PCSTR Line, PCSTR FinalUrl)
{
    CHAR Url[256];
    HINTERNET Request;

    g_Location[0] = 0;
    g_Requests = 0;
    memset(g_Lines, 0, sizeof(g_Lines));
    sprintf(Url, "http://127.0.0.1:%u%s", g_Port, Path);
    Request = InternetOpenUrlA(Internet, Url, NULL, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    ok(Request != NULL, "%s: InternetOpenUrl failed, error %lu\n", Path, GetLastError());
    if (!Request)
        return;
    ok(g_Requests == 1, "%s: %ld requests\n", Path, g_Requests);
    ok(!strcmp(g_Lines[0], Line), "%s: InternetOpenUrl sent %s, expected %s\n", Path, g_Lines[0], Line);
    CheckFinal(Request, Path, FinalUrl);
    InternetCloseHandle(Request);
}

static VOID TestOpenRequest(HINTERNET Internet, PCSTR Path, PCSTR Line, PCSTR FinalUrl)
{
    HINTERNET Connect, Request;

    g_Location[0] = 0;
    g_Requests = 0;
    memset(g_Lines, 0, sizeof(g_Lines));
    Connect = InternetConnectA(Internet, "127.0.0.1", g_Port, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    ok(Connect != NULL, "InternetConnect failed, error %lu\n", GetLastError());
    Request = HttpOpenRequestA(Connect, "GET", Path, NULL, NULL, NULL, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    ok(Request != NULL, "%s: HttpOpenRequest failed, error %lu\n", Path, GetLastError());
    ok(HttpSendRequestA(Request, NULL, 0, NULL, 0), "%s: HttpSendRequest failed, error %lu\n", Path, GetLastError());
    ok(g_Requests == 1, "%s: %ld requests\n", Path, g_Requests);
    ok(!strcmp(g_Lines[0], Line), "%s: HttpSendRequest sent %s, expected %s\n", Path, g_Lines[0], Line);
    CheckFinal(Request, Path, FinalUrl);
    InternetCloseHandle(Request);
    InternetCloseHandle(Connect);
}

START_TEST(RequestFragment)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    HINTERNET Internet;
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
    Internet = InternetOpenA("fragment", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    ok(Internet != NULL, "InternetOpen failed, error %lu\n", GetLastError());

    InternetSetStatusCallbackA(Internet, StatusCallback);
    TestRedirect(Internet, "http://127.0.0.1:%u/next", "GET /next", "http://127.0.0.1:%u/next");
    TestRedirect(Internet, "http://127.0.0.1:%u/next#", "GET /next", "http://127.0.0.1:%u/next");
    TestRedirect(Internet, "http://127.0.0.1:%u/next#part", "GET /next", "http://127.0.0.1:%u/next");
    TestRedirect(Internet, "http://127.0.0.1:%u/next?a=1#b?c/d", "GET /next?a=1", "http://127.0.0.1:%u/next?a=1");
    TestRedirect(Internet, "/next#part", "GET /next", "http://127.0.0.1:%u/next");
    TestRedirect(Internet, "http://127.0.0.1:%u/next%%23part", "GET /next%23part", "http://127.0.0.1:%u/next%%23part");
    InternetSetStatusCallbackA(Internet, NULL);
    TestOpenUrl(Internet, "/page#part", "GET /page#part", "http://127.0.0.1:%u/page#part");
    TestOpenUrl(Internet, "/page?a=1#part", "GET /page?a=1#part", "http://127.0.0.1:%u/page?a=1#part");
    TestOpenRequest(Internet, "/page#part", "GET /page#part", "http://127.0.0.1:%u/page#part");
    TestOpenRequest(Internet, "/page?a=1#part", "GET /page?a=1#part", "http://127.0.0.1:%u/page?a=1#part");

    InternetCloseHandle(Internet);
    closesocket(g_Listener);
    WaitForSingleObject(Server, INFINITE);
    CloseHandle(Server);
    WSACleanup();
}
