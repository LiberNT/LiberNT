/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the functions that read the body of a response
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <winhttp.h>

#define SENTINEL 0x7777
#define SAFETY_TIMEOUT 30000

#define LENGTH(n) "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " #n "\r\n\r\n"
#define CHUNKED "HTTP/1.1 200 OK\r\nConnection: close\r\nTransfer-Encoding: chunked\r\n\r\n"
#define GZIP_CHUNKED "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Encoding: gzip\r\nTransfer-Encoding: chunked\r\n\r\n"

static DWORD (WINAPI *pRtlComputeCrc32)(DWORD, const BYTE *, ULONG);

/* "hello" and the end of the gzip data in one chunk */
static const char GzipOneChunk[] = GZIP_CHUNKED "1c\r\n\x1f\x8b\x08\x00\x00\x00\x00\x00\x02\x03\x01\x05\x00\xfa\xffhello"
                                   "\x86\xa6\x10\x36\x05\x00\x00\x00\r\n0\r\n\r\n";

static SOCKET Listener;
static HANDLE Gate, Completed;
static HINTERNET Session, Connect;
static const char *Parts[2];
static int PartSizes[2];
static DWORD CallbackStatus, CallbackLength, CallbackError;
static PVOID CallbackInfo;

static DWORD WINAPI Serve(void *Context)
{
    char Buffer[4096];
    SOCKET Client = accept(Listener, NULL, NULL);
    int Received = 0, Result;

    do
    {
        Result = recv(Client, Buffer + Received, sizeof(Buffer) - 1 - Received, 0);
        if (Result <= 0)
            break;
        Received += Result;
        Buffer[Received] = 0;
    } while (!strstr(Buffer, "\r\n\r\n"));
    send(Client, Parts[0], PartSizes[0], 0);
    if (Parts[1])
    {
        WaitForSingleObject(Gate, SAFETY_TIMEOUT);
        send(Client, Parts[1], PartSizes[1], 0);
    }
    shutdown(Client, SD_SEND);
    while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    closesocket(Client);
    return 0;
}

static HANDLE StartServer(const char *First, int FirstSize, const char *Second, int SecondSize)
{
    Parts[0] = First;
    PartSizes[0] = FirstSize;
    Parts[1] = Second;
    PartSizes[1] = SecondSize;
    ResetEvent(Gate);
    return CreateThread(NULL, 0, Serve, NULL, 0, NULL);
}

static void StopServer(HANDLE Thread)
{
    SetEvent(Gate);
    ok(WaitForSingleObject(Thread, SAFETY_TIMEOUT) == WAIT_OBJECT_0, "The server did not end\n");
    CloseHandle(Thread);
}

static HINTERNET SendTo(HINTERNET Connection)
{
    DWORD Decompression = WINHTTP_DECOMPRESSION_FLAG_GZIP;
    HINTERNET Request = WinHttpOpenRequest(Connection, NULL, L"/", NULL, NULL, NULL, 0);

    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    ok(WinHttpSetOption(Request, WINHTTP_OPTION_DECOMPRESSION, &Decompression, sizeof(Decompression)),
       "WinHttpSetOption failed with %lu\n", GetLastError());
    ok(WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0), "WinHttpSendRequest failed with %lu\n", GetLastError());
    ok(WinHttpReceiveResponse(Request, NULL), "WinHttpReceiveResponse failed with %lu\n", GetLastError());
    return Request;
}

#define OPEN(First, Second) \
    Thread = StartServer(First, sizeof(First) - 1, Second, sizeof(Second) - 1); \
    Request = SendTo(Connect)
#define CLOSE() \
    WinHttpCloseHandle(Request); \
    StopServer(Thread)

static void TestOldFunctions(void)
{
    static const char StoredHeaders[] = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Encoding: gzip\r\nContent-Length: 20023\r\n\r\n"
                                        "\x1f\x8b\x08\x00\x00\x00\x00\x00\x02\x03\x01\x20\x4e\xdf\xb1";
    static char Stored[sizeof(StoredHeaders) + 20008];
    static BYTE Body[20000], Expected[20000];
    DWORD Read, Total = 0, Crc, Index, Size = sizeof(StoredHeaders) - 1;
    HINTERNET Request;
    char Buffer[16];
    HANDLE Thread;
    BOOL Result;

    OPEN(CHUNKED "5\r\nhe", "llo\r\n0\r\n\r\n");
    Read = SENTINEL;
    Result = WinHttpQueryDataAvailable(Request, &Read);
    ok(Result && Read == 2, "result %d, %lu bytes available\n", Result, Read);
    CLOSE();

    OPEN(CHUNKED "3\r\nabc\r\n", "");
    SetEvent(Gate);
    Read = SENTINEL;
    Result = WinHttpReadData(Request, Buffer, 3, &Read);
    ok(Result && Read == 3, "result %d, read %lu bytes\n", Result, Read);
    Read = SENTINEL;
    SetLastError(0xdeadbeef);
    Result = WinHttpQueryDataAvailable(Request, &Read);
    ok(!Result && GetLastError() == ERROR_WINHTTP_INVALID_SERVER_RESPONSE, "result %d, error %lu\n", Result, GetLastError());
    ok(Read == SENTINEL, "%lu bytes available\n", Read);
    CLOSE();

    OPEN(CHUNKED "3\r\nabc\r\n", "");
    SetEvent(Gate);
    Read = SENTINEL;
    SetLastError(0xdeadbeef);
    Result = WinHttpReadData(Request, Buffer, 10, &Read);
    ok(!Result && GetLastError() == ERROR_WINHTTP_INVALID_SERVER_RESPONSE, "result %d, error %lu\n", Result, GetLastError());
    ok(Read == SENTINEL, "read %lu bytes\n", Read);
    CLOSE();

    OPEN(GzipOneChunk, "");
    ok(WinHttpReadData(Request, Buffer, 2, &Read) && Read == 2, "error %lu, read %lu bytes\n", GetLastError(), Read);
    Read = SENTINEL;
    Result = WinHttpQueryDataAvailable(Request, &Read);
    ok(Result && Read == 3, "result %d, %lu bytes available\n", Result, Read);
    CLOSE();

    for (Index = 0; Index < sizeof(Expected); Index++)
        Expected[Index] = Index % 251;
    Crc = pRtlComputeCrc32(0, Expected, sizeof(Expected));
    memcpy(Stored, StoredHeaders, Size);
    memcpy(Stored + Size, Expected, sizeof(Expected));
    Size += sizeof(Expected);
    memcpy(Stored + Size, &Crc, sizeof(Crc));
    Size += sizeof(Crc);
    Index = sizeof(Expected);
    memcpy(Stored + Size, &Index, sizeof(Index));
    Size += sizeof(Index);
    Thread = StartServer(Stored, Size, NULL, 0);
    Request = SendTo(Connect);
    while (Total < sizeof(Body) && WinHttpReadData(Request, Body + Total, min(5000, sizeof(Body) - Total), &Read) && Read)
        Total += Read;
    ok(Total == sizeof(Body), "read %lu bytes\n", Total);
    for (Index = 0; Index < Total && Body[Index] == Expected[Index]; Index++)
        ;
    ok(Index == Total, "byte %lu differs\n", Index);
    CLOSE();
}

static void CALLBACK StatusCallback(HINTERNET Handle, DWORD_PTR Context, DWORD Status, LPVOID Info, DWORD Length)
{
    if (!(Status & (WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING)))
        return;
    CallbackStatus = Status;
    CallbackInfo = Info;
    CallbackLength = Length;
    CallbackError = Status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR ? ((WINHTTP_ASYNC_RESULT *)Info)->dwError : 0;
    SetEvent(Completed);
}

#define ExpectStatus(Expected) ExpectStatus_(__LINE__, Expected)
static void ExpectStatus_(int Line, DWORD Expected)
{
    ok_(__FILE__, Line)(WaitForSingleObject(Completed, SAFETY_TIMEOUT) == WAIT_OBJECT_0, "No notification\n");
    ok_(__FILE__, Line)(CallbackStatus == Expected, "status %lx, error %lu\n", CallbackStatus, CallbackError);
}

static HINTERNET SendAsync(HINTERNET Connection)
{
    HINTERNET Request = WinHttpOpenRequest(Connection, NULL, L"/", NULL, NULL, NULL, 0);

    WinHttpSetStatusCallback(Request, StatusCallback, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0);
    ok(WinHttpSendRequest(Request, NULL, 0, NULL, 0, 0, 0), "WinHttpSendRequest failed with %lu\n", GetLastError());
    ExpectStatus(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE);
    ok(WinHttpReceiveResponse(Request, NULL), "WinHttpReceiveResponse failed with %lu\n", GetLastError());
    ExpectStatus(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE);
    return Request;
}

static void TestAsyncChunks(DWORD Port)
{
    static const char First[] = CHUNKED "3\r\nabc\r\n", Second[] = "4\r\ndefg\r\n0\r\n\r\n";
    HINTERNET AsyncSession, AsyncConnect, Request;
    char Buffer[16] = "";
    HANDLE Thread;
    BOOL Result;

    AsyncSession = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, WINHTTP_FLAG_ASYNC);
    WinHttpSetTimeouts(AsyncSession, 5000, 5000, 5000, 5000);
    AsyncConnect = WinHttpConnect(AsyncSession, L"127.0.0.1", Port, 0);
    Thread = StartServer(First, sizeof(First) - 1, Second, sizeof(Second) - 1);
    Request = SendAsync(AsyncConnect);
    ok(WinHttpReadData(Request, Buffer, 3, NULL), "WinHttpReadData failed with %lu\n", GetLastError());
    ExpectStatus(WINHTTP_CALLBACK_STATUS_READ_COMPLETE);
    ok(CallbackLength == 3 && !memcmp(Buffer, "abc", 3), "read %lu bytes: %.3s\n", CallbackLength, Buffer);

    /* The next chunk did not arrive: the function has to return without it */
    SetLastError(0xdeadbeef);
    Result = WinHttpReadData(Request, Buffer, 4, NULL);
    ok(Result && GetLastError() == ERROR_IO_PENDING, "result %d, error %lu\n", Result, GetLastError());
    SetEvent(Gate);
    ExpectStatus(WINHTTP_CALLBACK_STATUS_READ_COMPLETE);
    ok(CallbackLength == 4 && CallbackInfo == Buffer, "read %lu bytes at %p\n", CallbackLength, CallbackInfo);
    ok(!memcmp(Buffer, "defg", 4), "read %.4s\n", Buffer);

    WinHttpCloseHandle(Request);
    ExpectStatus(WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING);
    StopServer(Thread);
    WinHttpCloseHandle(AsyncConnect);
    WinHttpCloseHandle(AsyncSession);
}

START_TEST(ReadData)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    WSADATA Data;

    pRtlComputeCrc32 = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlComputeCrc32");

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    Gate = CreateEventW(NULL, FALSE, FALSE, NULL);
    Completed = CreateEventW(NULL, FALSE, FALSE, NULL);
    Session = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    WinHttpSetTimeouts(Session, 5000, 5000, 5000, 5000);
    Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);

    TestOldFunctions();
    TestAsyncChunks(ntohs(Address.sin_port));

    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
    CloseHandle(Completed);
    CloseHandle(Gate);
    closesocket(Listener);
    WSACleanup();
}
