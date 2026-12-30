/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which header strings a request accepts and that an asynchronous request reports every result once
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winsock2.h>
#include <winhttp.h>

#define TIMEOUT 10000
#ifndef PAGE_SIZE
#define PAGE_SIZE 0x1000
#endif

static const char Response[] = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";

#define TEXT_LENGTH(Text) Text, ARRAYSIZE(Text) - 1
#define TEXT_NUL(Text) Text, ARRAYSIZE(Text)

static const struct
{
    PCWSTR Headers;
    DWORD Length;
    DWORD AddError;
    DWORD SendError;
    const char *Sent;
} Tests[] =
{
    { L"", -1, ERROR_INVALID_PARAMETER, ERROR_SUCCESS, NULL },
    { L"\r\n", -1, ERROR_SUCCESS, ERROR_SUCCESS, NULL },
    { L"\r\n\r\n", -1, ERROR_SUCCESS, ERROR_SUCCESS, NULL },
    { L"X-First: 1", -1, ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { L"X-First: 1\r\n\r\n", -1, ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { L"\r\nX-First: 1", -1, ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { L"X-Other: 2\r\n\r\nX-First: 1\r\n", -1, ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { L"abc", -1, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { L"abc\r\n", -1, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { L": 1\r\n", -1, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { L" ", -1, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { L"X-First: 1\r\nabc\r\n", -1, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { L"X-First: 1", 0, ERROR_INVALID_PARAMETER, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { TEXT_LENGTH(L"X-First: 1\r\n"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { TEXT_LENGTH(L"X-First: 1"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { TEXT_LENGTH(L"X-First:"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First:" },
    { TEXT_LENGTH(L"X-First"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { L"X-First: 1\r\nabc", 12, ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { L"X-First: 1", 7, ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_NUL(L"X-First: 1"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n" },
    { TEXT_NUL(L"X-First: 1\r\n"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_NUL(L"X-First: 1\r\n\r\n"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_NUL(L"X-First: 1\0\0"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_NUL(L"abc"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_NUL(L"\r\n"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"X-First: 1\0abc"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"X-First: 1\r\n\0abc"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"X-First: 1\0\r\nX-Other: 2"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"X-Fi\0rst: 1"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_NUL(L""), ERROR_INVALID_PARAMETER, ERROR_SUCCESS, NULL },
    { TEXT_LENGTH(L"\0X-First: 1"), ERROR_INVALID_PARAMETER, ERROR_SUCCESS, NULL },
    { TEXT_LENGTH(L"X-First: 1\r\n folded"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n folded\r\n" },
    { TEXT_LENGTH(L"X-First: 1\r\n\tfolded\r\nX-Other: 2"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n\tfolded\r\n" },
    { TEXT_LENGTH(L"X-First: 1\r\n A: b\r\n"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n A: b\r\n" },
    { TEXT_LENGTH(L"X-First: 1\r\n "), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n \r\n" },
    { TEXT_NUL(L"X-First: 1\r\n folded"), ERROR_SUCCESS, ERROR_SUCCESS, "\r\nX-First: 1\r\n folded\r\n" },
    { TEXT_LENGTH(L"X-First: 1\r\n fol\0ded"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"X-First: 1\n folded"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"X-First: 1\r folded"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"X-First: 1\r\n\r\n folded"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L"\r\n folded"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
    { TEXT_LENGTH(L" X-First: 1"), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER, NULL },
};

static SOCKET ListenSocket = INVALID_SOCKET;
static HANDLE RequestSeen;
static char Received[2048];
static HANDLE Completed, Closed;
static LONG Completions, Errors;
static DWORD AsyncError;
static WCHAR *PageEnd;

static DWORD WINAPI ServerThread(void *Context)
{
    char Buffer[sizeof(Received)];
    SOCKET Socket;
    int Size, Count;

    while ((Socket = accept(ListenSocket, NULL, NULL)) != INVALID_SOCKET)
    {
        Size = 0;
        Buffer[0] = 0;
        while (!strstr(Buffer, "\r\n\r\n") && Size < (int)sizeof(Buffer) - 1 &&
               (Count = recv(Socket, Buffer + Size, sizeof(Buffer) - 1 - Size, 0)) > 0)
        {
            Size += Count;
            Buffer[Size] = 0;
        }
        if (Size)
        {
            memcpy(Received, Buffer, Size + 1);
            SetEvent(RequestSeen);
            send(Socket, Response, sizeof(Response) - 1, 0);
        }
        shutdown(Socket, SD_SEND);
        closesocket(Socket);
    }
    return 0;
}

static void CALLBACK StatusCallback(HINTERNET Handle, DWORD_PTR Context, DWORD Status, void *Information, DWORD Length)
{
    switch (Status)
    {
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            InterlockedIncrement(&Completions);
            SetEvent(Completed);
            break;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
            AsyncError = ((WINHTTP_ASYNC_RESULT *)Information)->dwError;
            InterlockedIncrement(&Errors);
            SetEvent(Completed);
            break;
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
            SetEvent(Closed);
            break;
    }
}

static PCWSTR PlaceText(ULONG i)
{
    DWORD Length = Tests[i].Length;
    WCHAR *Text;

    if (!Length || Length == (DWORD)-1)
        Length = wcslen(Tests[i].Headers) + 1;
    Text = PageEnd - Length;
    memcpy(Text, Tests[i].Headers, Length * sizeof(WCHAR));
    return Text;
}

static void CheckSent(ULONG i, const char *Name)
{
    DWORD Wait = WaitForSingleObject(RequestSeen, TIMEOUT);

    ok(Wait == WAIT_OBJECT_0, "%lu: %s: the server got no request\n", i, Name);
    if (Wait != WAIT_OBJECT_0)
        return;
    ok(!strncmp(Received, "GET / HTTP/1.1\r\n", 16), "%lu: %s: got %s\n", i, Name, Received);
    ok(strstr(Received, "\r\nHost: ") != NULL, "%lu: %s: got %s\n", i, Name, Received);
    if (Tests[i].Sent)
        ok(strstr(Received, Tests[i].Sent) != NULL, "%lu: %s: got %s\n", i, Name, Received);
    else
        ok(strstr(Received, "X-First") == NULL, "%lu: %s: got %s\n", i, Name, Received);
}

static void CheckNothingAdded(ULONG i, const char *Name)
{
    DWORD Wait = WaitForSingleObject(RequestSeen, TIMEOUT);

    ok(Wait == WAIT_OBJECT_0, "%lu: %s: the server got no request\n", i, Name);
    if (Wait == WAIT_OBJECT_0)
        ok(strstr(Received, "X-") == NULL, "%lu: %s: got %s\n", i, Name, Received);
}

static void TestSync(HINTERNET Connect, ULONG i)
{
    HINTERNET Request;
    DWORD Error;
    BOOL Ret;

    Request = WinHttpOpenRequest(Connect, NULL, NULL, NULL, NULL, NULL, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    Ret = WinHttpAddRequestHeaders(Request, PlaceText(i), Tests[i].Length, WINHTTP_ADDREQ_FLAG_ADD);
    Error = Ret ? ERROR_SUCCESS : GetLastError();
    ok(Error == Tests[i].AddError, "%lu: add: got %lu\n", i, Error);
    if (Error == Tests[i].AddError)
    {
        Ret = WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0);
        ok(Ret, "%lu: send after add failed with %lu\n", i, GetLastError());
        if (Ret && Error)
            CheckNothingAdded(i, "add");
        else if (Ret)
            CheckSent(i, "add");
    }
    WinHttpCloseHandle(Request);

    Request = WinHttpOpenRequest(Connect, NULL, NULL, NULL, NULL, NULL, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    Ret = WinHttpSendRequest(Request, PlaceText(i), Tests[i].Length, NULL, 0, 0, 0);
    Error = Ret ? ERROR_SUCCESS : GetLastError();
    ok(Error == Tests[i].SendError, "%lu: send: got %lu\n", i, Error);
    if (Ret)
    {
        CheckSent(i, "sync");
    }
    else
    {
        Ret = WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0);
        ok(Ret, "%lu: second send failed with %lu\n", i, GetLastError());
        if (Ret)
            CheckNothingAdded(i, "second send");
    }
    WinHttpCloseHandle(Request);
}

static void TestAsync(HINTERNET Connect, ULONG i)
{
    WINHTTP_STATUS_CALLBACK Previous;
    HINTERNET Request;
    DWORD Error, Wait;
    BOOL Ret;

    Completions = Errors = 0;
    AsyncError = 0;
    Request = WinHttpOpenRequest(Connect, NULL, NULL, NULL, NULL, NULL, 0);
    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    Previous = WinHttpSetStatusCallback(Request, StatusCallback, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0);
    ok(Previous == NULL, "got %p\n", Previous);

    Ret = WinHttpSendRequest(Request, PlaceText(i), Tests[i].Length, NULL, 0, 0, 0);
    Error = Ret ? ERROR_SUCCESS : GetLastError();
    ok(Error == Tests[i].SendError, "%lu: async send: got %lu\n", i, Error);
    if (Ret)
    {
        Wait = WaitForSingleObject(Completed, TIMEOUT);
        ok(Wait == WAIT_OBJECT_0, "%lu: the request reported no result\n", i);
        ok(AsyncError == Tests[i].SendError, "%lu: the request ended with %lu\n", i, AsyncError);
        if (Wait == WAIT_OBJECT_0 && !AsyncError)
            CheckSent(i, "async");
    }

    WinHttpCloseHandle(Request);
    Wait = WaitForSingleObject(Closed, TIMEOUT);
    ok(Wait == WAIT_OBJECT_0, "%lu: the handle was not closed\n", i);
    ok(Completions == (Tests[i].SendError == ERROR_SUCCESS), "%lu: got %ld completions\n", i, Completions);
    ok(Errors == 0, "%lu: got %ld errors\n", i, Errors);
}

START_TEST(SendHeaders)
{
    struct sockaddr_in Address = { AF_INET };
    int AddressSize = sizeof(Address);
    HINTERNET Session, Connect;
    WSADATA Data;
    ULONG i, Async;
    DWORD Protect;
    BOOL Ret;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    PageEnd = VirtualAlloc(NULL, 2 * PAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(PageEnd != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (!PageEnd)
        return;
    PageEnd += PAGE_SIZE / sizeof(WCHAR);
    Ret = VirtualProtect(PageEnd, PAGE_SIZE, PAGE_NOACCESS, &Protect);
    ok(Ret, "VirtualProtect failed with %lu\n", GetLastError());
    RequestSeen = CreateEventW(NULL, FALSE, FALSE, NULL);
    Completed = CreateEventW(NULL, FALSE, FALSE, NULL);
    Closed = CreateEventW(NULL, FALSE, FALSE, NULL);
    ListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Ret = !bind(ListenSocket, (struct sockaddr *)&Address, sizeof(Address)) && !listen(ListenSocket, 4) &&
          !getsockname(ListenSocket, (struct sockaddr *)&Address, &AddressSize);
    ok(Ret, "Cannot listen on the loopback address, error %d\n", WSAGetLastError());
    if (!Ret)
        return;
    CloseHandle(CreateThread(NULL, 0, ServerThread, NULL, 0, NULL));

    for (Async = 0; Async < 2; Async++)
    {
        Session = WinHttpOpen(L"LiberNT apitest", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL,
                              Async ? WINHTTP_FLAG_ASYNC : 0);
        ok(Session != NULL, "WinHttpOpen failed with %lu\n", GetLastError());
        Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);
        ok(Connect != NULL, "WinHttpConnect failed with %lu\n", GetLastError());
        for (i = 0; i < ARRAYSIZE(Tests); i++)
        {
            if (Async)
                TestAsync(Connect, i);
            else
                TestSync(Connect, i);
        }
        WinHttpCloseHandle(Connect);
        WinHttpCloseHandle(Session);
    }

    closesocket(ListenSocket);
    WSACleanup();
}
