/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Password dialogs for servers with long names and for responses without a proxy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <wininet.h>
#include <winuser.h>

typedef struct _DIALOG_CASE
{
    ULONG HostLength;
    ULONG RealmLength;
    BOOL Proxy;
    PCSTR Header;
} DIALOG_CASE;

static const DIALOG_CASE Cases[] =
{
    { 10, 4, TRUE, "WWW-Authenticate: Basic realm=\"%s\"\r\n" },
    { 75, 47, TRUE, "WWW-Authenticate: Basic realm=\"%s\"\r\n" },
    { 126, 4, TRUE, "WWW-Authenticate: Basic realm=\"%s\"\r\n" },
    { 250, 4, TRUE, "WWW-Authenticate: Basic realm=\"%s\"\r\n" },
    { 1000, 100, TRUE, "WWW-Authenticate: Basic realm=\"%s\"\r\n" },
    { 250, 1000, TRUE, "WWW-Authenticate: Basic realm=\"%s\"\r\n" },
    { 250, 0, TRUE, "" },
    { 0, 47, FALSE, "Proxy-Authenticate: Basic realm=\"%s\"\r\n" },
    { 0, 0, FALSE, "" },
};

static SOCKET Listener;
static const DIALOG_CASE *Case;
static LONG Dialogs;

static DWORD WINAPI Serve(void *Context)
{
    static char Buffer[16384], Realm[2048];
    SOCKET Client;
    int Received, Result;

    memset(Realm, 'r', Case->RealmLength);
    while ((Client = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        Received = 0;
        do
        {
            Result = recv(Client, Buffer + Received, sizeof(Buffer) - 1 - Received, 0);
            if (Result <= 0)
                break;
            Received += Result;
            Buffer[Received] = 0;
        } while (!strstr(Buffer, "\r\n\r\n"));
        Result = sprintf(Buffer, "HTTP/1.1 %s\r\nContent-Length: 0\r\nConnection: close\r\n",
                         Case->Proxy ? "401 Unauthorized" : "407 Proxy Authentication Required");
        Result += sprintf(Buffer + Result, Case->Header, Realm);
        Result += sprintf(Buffer + Result, "\r\n");
        send(Client, Buffer, Result, 0);
        shutdown(Client, SD_SEND);
        while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
            ;
        closesocket(Client);
    }
    return 0;
}

static LRESULT CALLBACK Hook(int Code, WPARAM wParam, LPARAM lParam)
{
    WCHAR Class[16];

    if (Code == HCBT_ACTIVATE && GetClassNameW((HWND)wParam, Class, _countof(Class)) && !wcscmp(Class, L"#32770"))
    {
        Dialogs++;
        PostMessageW((HWND)wParam, WM_COMMAND, IDCANCEL, 0);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void RunCase(void)
{
    static char Host[2048];
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    HINTERNET Session, Connect, Request;
    char Proxy[64];
    WSADATA Data;
    HWND Window;
    HHOOK Handle;
    DWORD Result;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    CloseHandle(CreateThread(NULL, 0, Serve, NULL, 0, NULL));

    sprintf(Proxy, "http=http://127.0.0.1:%u", ntohs(Address.sin_port));
    Session = InternetOpenA("LiberNT", Case->Proxy ? INTERNET_OPEN_TYPE_PROXY : INTERNET_OPEN_TYPE_DIRECT,
                            Case->Proxy ? Proxy : NULL, NULL, 0);
    memset(Host, 'h', Case->HostLength);
    Connect = InternetConnectA(Session, Case->Proxy ? Host : "127.0.0.1", Case->Proxy ? 80 : ntohs(Address.sin_port), NULL, NULL,
                               INTERNET_SERVICE_HTTP, 0, 0);
    Request = HttpOpenRequestA(Connect, NULL, "/", NULL, NULL, NULL, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    ok(Request != NULL, "HttpOpenRequestA failed with %lu\n", GetLastError());
    ok(HttpSendRequestA(Request, NULL, 0, NULL, 0), "HttpSendRequestA failed with %lu\n", GetLastError());

    Window = CreateWindowW(L"static", L"parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    Handle = SetWindowsHookExW(WH_CBT, Hook, NULL, GetCurrentThreadId());
    Result = InternetErrorDlg(Window, Request, ERROR_INTERNET_INCORRECT_PASSWORD, 0, NULL);
    UnhookWindowsHookEx(Handle);
    trace("Host %lu, realm %lu: result %lu, %ld dialogs\n", Case->HostLength, Case->RealmLength, Result, Dialogs);
    ok(Dialogs == 1, "%ld dialogs\n", Dialogs);
    DestroyWindow(Window);
    InternetCloseHandle(Request);
    InternetCloseHandle(Connect);
    InternetCloseHandle(Session);
    closesocket(Listener);
}

START_TEST(PasswordDialog)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64], **Arguments;
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    UINT Index;

    if (!is_reactos())
    {
        skip("The dialog belongs to another process on Windows\n");
        return;
    }
    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Case = &Cases[atoi(Arguments[2])];
        RunCase();
        return;
    }
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        sprintf(CommandLine, "\"%s\" PasswordDialog %u", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %u: CreateProcessA failed with %lu\n", Index, GetLastError());
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
