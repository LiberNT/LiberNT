/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     certutil -urlcache downloads, cache entries, files and exit codes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include "helper.h"

#define BIG_SIZE 70000

static const char Small[] = "hello certutil\r\nline two\r\n";
static BYTE Big[BIG_SIZE];
static USHORT Port;
static volatile LONG AgentSeen;

static void SendAll(SOCKET Socket, const void *Data, int Length)
{
    const char *Next = Data;
    int Sent;

    while (Length > 0 && (Sent = send(Socket, Next, Length, 0)) > 0)
    {
        Next += Sent;
        Length -= Sent;
    }
}

static void Reply(SOCKET Socket, const char *Status, const char *Extra, const void *Body, int Length)
{
    char Header[256];

    StringCchPrintfA(Header, ARRAYSIZE(Header), "HTTP/1.1 %s\r\nContent-Length: %d\r\nConnection: close\r\n%s\r\n",
                     Status, Length, Extra);
    SendAll(Socket, Header, (int)strlen(Header));
    SendAll(Socket, Body, Length);
}

static DWORD WINAPI ServerThread(void *Parameter)
{
    SOCKET Listener = (SOCKET)Parameter, Socket;
    char Request[4096];
    int Length, Got;

    while ((Socket = accept(Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        Length = 0;
        Request[0] = 0;
        while (!strstr(Request, "\r\n\r\n") && Length < (int)sizeof(Request) - 1 &&
               (Got = recv(Socket, Request + Length, sizeof(Request) - 1 - Length, 0)) > 0)
        {
            Length += Got;
            Request[Length] = 0;
        }
        if (strstr(Request, "User-Agent: CertUtil URL Agent\r\n"))
            InterlockedExchange(&AgentSeen, 1);
        if (!strncmp(Request, "GET /small.txt", 14) || !strncmp(Request, "GET /a%20b.txt ", 15))
            Reply(Socket, "200 OK", "", Small, sizeof(Small) - 1);
        else if (!strncmp(Request, "GET /big.bin ", 13))
            Reply(Socket, "200 OK", "", Big, sizeof(Big));
        else if (!strncmp(Request, "GET /empty.txt ", 15))
            Reply(Socket, "200 OK", "", "", 0);
        else if (!strncmp(Request, "GET /moved ", 11))
            Reply(Socket, "302 Found", "Location: /small.txt\r\n", "", 0);
        else if (!strncmp(Request, "GET /broken ", 12))
            Reply(Socket, "500 Internal Server Error", "", "oops", 4);
        else
            Reply(Socket, "404 Not Found", "", "nothing here", 12);
        shutdown(Socket, SD_SEND);
        while (recv(Socket, Request, sizeof(Request), 0) > 0)
            ;
        closesocket(Socket);
    }
    return 0;
}

static SOCKET OpenListener(USHORT *Number)
{
    struct sockaddr_in Address = {0};
    int Size = sizeof(Address);
    SOCKET Socket = socket(AF_INET, SOCK_STREAM, 0);

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (struct sockaddr *)&Address, sizeof(Address)) || listen(Socket, 8) ||
        getsockname(Socket, (struct sockaddr *)&Address, &Size))
    {
        closesocket(Socket);
        return INVALID_SOCKET;
    }
    *Number = ntohs(Address.sin_port);
    return Socket;
}

static DWORD RunOnUrl(LPCWSTR Options, USHORT Number, LPCWSTR Path, LPCWSTR Rest)
{
    WCHAR Arguments[512];

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"%s http://127.0.0.1:%u/%s %s", Options, Number, Path, Rest);
    return RunCertUtil(Arguments);
}

static void CheckFile(int Line, LPCWSTR Name, const void *Expected, DWORD Length)
{
    static BYTE Data[BIG_SIZE + 1];
    DWORD Read = GetFile(Name, Data, sizeof(Data));

    ok_(__FILE__, Line)(Read == Length && !memcmp(Data, Expected, Length), "%ls holds %lu bytes\n", Name, Read);
    DeleteWork(Name);
}

#define check_file(Name, Data, Length) CheckFile(__LINE__, Name, Data, Length)
#define ok_start(Text) ok(!strncmp(Output, Text, strlen(Text)), "output starts:\n%s\n", Output)
#define no_output(Text) ok(strstr(Output, Text) == NULL, "output has \"%s\":\n%s\n", Text, Output)

static void TestDownload(void)
{
    DWORD ExitCode;

    ExitCode = RunOnUrl(L"-urlcache -f", Port, L"small.txt", L"a.txt");
    ok(ExitCode == 0, "download exit code %#lx\n", ExitCode);
    ok_start("****  Online  ****\r\nCertUtil: -URLCache ");
    ok(AgentSeen, "the download did not name the CertUtil agent\n");
    check_file(L"a.txt", Small, sizeof(Small) - 1);

    PutFile(L"a.txt", Big, 100);
    ExitCode = RunOnUrl(L"-URLCache -split -f", Port, L"small.txt", L"a.txt");
    ok(ExitCode == 0, "download with -split exit code %#lx\n", ExitCode);
    ok_start("****  Online  ****\r\n  0000  ...\r\n  001a\r\nCertUtil: ");
    check_file(L"a.txt", Small, sizeof(Small) - 1);

    ExitCode = RunOnUrl(L"-urlcache -f -split", Port, L"big.bin", L"big.out");
    ok(ExitCode == 0, "large download exit code %#lx\n", ExitCode);
    ok_output("\r\n  000000  ...\r\n  011170\r\n");
    check_file(L"big.out", Big, sizeof(Big));

    ExitCode = RunOnUrl(L"-urlcache -f", Port, L"moved", L"moved.txt");
    ok(ExitCode == 0, "redirected download exit code %#lx\n", ExitCode);
    check_file(L"moved.txt", Small, sizeof(Small) - 1);

    ExitCode = RunOnUrl(L"-urlcache -f", Port, L"empty.txt", L"empty.txt");
    ok(ExitCode == 0, "empty download exit code %#lx\n", ExitCode);
    ok(FileExists(L"empty.txt"), "empty download left no file\n");
    check_file(L"empty.txt", "", 0);
}

static void TestNoFile(void)
{
    DWORD ExitCode;

    ExitCode = RunOnUrl(L"-urlcache -f", Port, L"small.txt", L"");
    ok(ExitCode == 0, "display exit code %#lx\n", ExitCode);
    ok_output("****  Online  ****\r\n"
              "  0000  ...\r\n"
              "  001a\r\n"
              "    0000  68 65 6c 6c 6f 20 63 65  72 74 75 74 69 6c 0d 0a   hello certutil..\r\n"
              "    0010  6c 69 6e 65 20 74 77 6f  0d 0a                     line two..\r\n");
    ok(!FileExists(L"small.txt"), "display created a file\n");

    ExitCode = RunOnUrl(L"-urlcache -split -f", Port, L"small.txt?x=1", L"");
    ok(ExitCode == 0, "named by query URL exit code %#lx\n", ExitCode);
    ok_output("  0000  ...\r\n  001a\r\n");
    no_output("    0000  68");
    ok(!FileExists(L"small.txt"), "the part before the query named a file\n");

    ExitCode = RunOnUrl(L"-urlcache -split -f", Port, L"small.txt", L"");
    ok(ExitCode == 0, "named by URL exit code %#lx\n", ExitCode);
    no_output("    0000  68");
    check_file(L"small.txt", Small, sizeof(Small) - 1);

    ExitCode = RunOnUrl(L"-urlcache -split -f", Port, L"a%20b.txt", L"");
    ok(ExitCode == 0, "escaped name exit code %#lx\n", ExitCode);
    check_file(L"a%20b.txt", Small, sizeof(Small) - 1);
}

static void TestFailure(USHORT ClosedPort)
{
    DWORD ExitCode;

    ExitCode = RunOnUrl(L"-urlcache -f", Port, L"missing", L"m.txt");
    ok(ExitCode == 0x80190194, "missing exit code %#lx\n", ExitCode);
    ok_output("0x80190194 (-2145844844 HTTP_E_STATUS_NOT_FOUND)");
    check_file(L"m.txt", "nothing here", 12);

    ExitCode = RunOnUrl(L"-urlcache -f", Port, L"broken", L"b.txt");
    ok(ExitCode == 0x801901f4, "server error exit code %#lx\n", ExitCode);
    ok_output("0x801901f4 (-2145844748 HTTP_E_STATUS_SERVER_ERROR)");
    check_file(L"b.txt", "oops", 4);

    ExitCode = RunOnUrl(L"-urlcache -f", ClosedPort, L"x", L"c.txt");
    ok(ExitCode == 0x80072efd, "refused exit code %#lx\n", ExitCode);
    ok_output("****  Online  ****\r\n\r\n\r\nCertUtil: ");
    ok_output("0x80072efd (WinHttp: 12029 ERROR_WINHTTP_CANNOT_CONNECT)");
    ok(!FileExists(L"c.txt"), "refused download created a file\n");

    ExitCode = RunCertUtil(L"-urlcache -f notaurl n.txt");
    ok(ExitCode == 0x80070032, "invalid URL exit code %#lx\n", ExitCode);
    ok_output("0x80070032 (WIN32: 50 ERROR_NOT_SUPPORTED)");
    ok(!FileExists(L"n.txt"), "invalid URL created a file\n");

    ExitCode = RunOnUrl(L"-urlcache -f", Port, L"small.txt", L"x.txt y.txt");
    ok(ExitCode == 1, "extra argument exit code %#lx\n", ExitCode);
    ok_output("CertUtil");
    ok_output("-URLCache [URL | CRL | * [delete]]");
    ok(!FileExists(L"x.txt"), "extra argument run created a file\n");
}

static void TestCache(void)
{
    char Url[64], QueryUrl[64];
    DWORD ExitCode;

    StringCchPrintfA(Url, ARRAYSIZE(Url), "http://127.0.0.1:%u/small.txt\r\n\r\n", Port);
    StringCchPrintfA(QueryUrl, ARRAYSIZE(QueryUrl), "http://127.0.0.1:%u/small.txt?x=1\r\n\r\n", Port);
    ExitCode = RunOnUrl(L"-urlcache", Port, L"SMALL.TX", L"");
    ok(ExitCode == 0, "part of a URL exit code %#lx\n", ExitCode);
    ok_output(Url);
    ok_output(QueryUrl);
    ok_output(": 2\r\n\r\n****  OFFLINE  ****\r\n");
    no_output("    0000  68");

    ExitCode = RunOnUrl(L"-urlcache", Port, L"small.txt?x=1", L"delete");
    ok(ExitCode == 0, "query delete exit code %#lx\n", ExitCode);
    ok_start(QueryUrl);
    ok_output(": 1\r\n\r\n");

    ExitCode = RunOnUrl(L"-urlcache", Port, L"small.txt", L"");
    ok(ExitCode == 0, "cached exit code %#lx\n", ExitCode);
    ok_start(Url);
    ok_output(": 1\r\n\r\n****  OFFLINE  ****\r\n  0000  ...\r\n  001a\r\n    0000  68 65 6c 6c 6f 20 63 65  72");

    ExitCode = RunOnUrl(L"-urlcache", Port, L"small.tx", L"delete");
    ok(ExitCode == 0, "delete exit code %#lx\n", ExitCode);
    ok_start(Url);
    ok_output(": 1\r\n\r\n");

    ExitCode = RunOnUrl(L"-urlcache", Port, L"small.txt", L"delete");
    ok(ExitCode == 0, "second delete exit code %#lx\n", ExitCode);
    no_output("http://");
    ok_output(": 0\r\n\r\n");

    ExitCode = RunOnUrl(L"-urlcache", Port, L"small.txt", L"d.txt");
    ok(ExitCode == 0, "not cached exit code %#lx\n", ExitCode);
    ok_start("\r\n\r\n****  OFFLINE  ****\r\n");
    no_output("    0000  68");
    ok(!FileExists(L"d.txt"), "an entry that is not cached created a file\n");
}

START_TEST(UrlCache)
{
    static const LPCWSTR Cached[] = {L"moved", L"empty.txt", L"big.bin", L"a%20b.txt"};
    SOCKET Listener, Closed;
    USHORT ClosedPort = 0;
    WSADATA Data;
    HANDLE Thread;
    DWORD i;

    if (!StartCertUtilTest())
        return;
    for (i = 0; i < sizeof(Big); i++)
        Big[i] = (BYTE)(i * 7 + i / 256);
    WSAStartup(MAKEWORD(2, 2), &Data);
    Listener = OpenListener(&Port);
    Closed = OpenListener(&ClosedPort);
    ok(Listener != INVALID_SOCKET && Closed != INVALID_SOCKET, "no listener: %d\n", WSAGetLastError());
    closesocket(Closed);
    Thread = CreateThread(NULL, 0, ServerThread, (void *)Listener, 0, NULL);

    if (RunOnUrl(L"-urlcache -f", Port, L"empty.txt", L"probe.txt") == MAXDWORD)
    {
        skip("certutil cannot be started for a download\n");
    }
    else
    {
        DeleteWork(L"probe.txt");
        TestDownload();
        TestNoFile();
        TestFailure(ClosedPort);
        TestCache();
        for (i = 0; i < ARRAYSIZE(Cached); i++)
            RunOnUrl(L"-urlcache", Port, Cached[i], L"delete");
    }

    closesocket(Listener);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    WSACleanup();
    RemoveDirectoryW(WorkDir);
}
