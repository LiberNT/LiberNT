/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the functions that add, send and return HTTP headers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winsock2.h>
#include <winhttp.h>

#define SENTINEL 0x7777
#define SAFETY_TIMEOUT 30000
#define ADD WINHTTP_ADDREQ_FLAG_ADD
#define NEW WINHTTP_ADDREQ_FLAG_ADD_IF_NEW
#define REPLACE WINHTTP_ADDREQ_FLAG_REPLACE
#define COMMA WINHTTP_ADDREQ_FLAG_COALESCE_WITH_COMMA
#define SEMICOLON WINHTTP_ADDREQ_FLAG_COALESCE_WITH_SEMICOLON
#define UNICODE_STRINGS WINHTTP_EXTENDED_HEADER_FLAG_UNICODE
#define ALL WINHTTP_QUERY_EX_ALL_HEADERS
#define CUSTOM WINHTTP_QUERY_CUSTOM
#define WIRE WINHTTP_QUERY_FLAG_WIRE_ENCODING
#define REQUEST WINHTTP_QUERY_FLAG_REQUEST_HEADERS
#define TRAILERS WINHTTP_QUERY_FLAG_TRAILERS

typedef DWORD (WINAPI *PWINHTTPADDREQUESTHEADERSEX)(HINTERNET, DWORD, ULONGLONG, ULONGLONG, DWORD, WINHTTP_EXTENDED_HEADER *);
typedef DWORD (WINAPI *PWINHTTPQUERYHEADERSEX)(HINTERNET, DWORD, ULONGLONG, UINT, PDWORD, PWINHTTP_HEADER_NAME, PVOID, PDWORD,
                                               PWINHTTP_EXTENDED_HEADER *, PDWORD);

static PWINHTTPADDREQUESTHEADERSEX pWinHttpAddRequestHeadersEx;
static PWINHTTPQUERYHEADERSEX pWinHttpQueryHeadersEx;

typedef struct _NAME_VALUE
{
    PCSTR Name;
    PCSTR Value;
} NAME_VALUE;

static const char Response[] =
    "HTTP/1.1 200 OK\r\nX-Other: 0\r\nServer: test\r\nX-Rep: one\r\nX-Empty: \r\nX-Rep:   two \t \r\nVia: a\r\nx-rep: three\r\n"
    "X-Utf8: caf\xc3\xa9\r\nX-Latin: \xe9z\r\nStatus: 7\r\nVia: b\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello";

/* The headers with a place of their own come first */
static const NAME_VALUE ResponseHeaders[] =
{
    { "Connection", "close" }, { "Via", "a" }, { "Via", "b" }, { "Content-Length", "5" }, { "Server", "test" },
    { "X-Other", "0" }, { "X-Rep", "one" }, { "X-Empty", "" }, { "X-Rep", "two" }, { "x-rep", "three" },
    { "X-Utf8", "caf\xc3\xa9" }, { "X-Latin", "\xe9z" }, { "Status", "7" },
};

static SOCKET Listener;
static HINTERNET Session, Connect;
static char Received[8192];
static const char *Reply;

static DWORD WINAPI Serve(void *Context)
{
    char Buffer[512];
    SOCKET Client = accept(Listener, NULL, NULL);
    int Size = 0, Result;

    do
    {
        Result = recv(Client, Received + Size, sizeof(Received) - 1 - Size, 0);
        if (Result <= 0)
            break;
        Size += Result;
        Received[Size] = 0;
    } while (!strstr(Received, "\r\n\r\n"));
    send(Client, Reply, strlen(Reply), 0);
    shutdown(Client, SD_SEND);
    while (recv(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    closesocket(Client);
    return 0;
}

static HANDLE Send(HINTERNET Request, PCWSTR Headers, const char *Data)
{
    HANDLE Thread;

    Reply = Data;
    Thread = CreateThread(NULL, 0, Serve, NULL, 0, NULL);
    ok(WinHttpSendRequest(Request, Headers, Headers ? -1 : 0, NULL, 0, 0, 0), "WinHttpSendRequest failed with %lu\n", GetLastError());
    ok(WinHttpReceiveResponse(Request, NULL), "WinHttpReceiveResponse failed with %lu\n", GetLastError());
    return Thread;
}

static void Close(HINTERNET Request, HANDLE Thread)
{
    WinHttpCloseHandle(Request);
    ok(WaitForSingleObject(Thread, SAFETY_TIMEOUT) == WAIT_OBJECT_0, "The server did not end\n");
    CloseHandle(Thread);
}

static HINTERNET NewRequest(void)
{
    HINTERNET Request = WinHttpOpenRequest(Connect, NULL, L"/", NULL, NULL, NULL, 0);

    ok(Request != NULL, "WinHttpOpenRequest failed with %lu\n", GetLastError());
    return Request;
}

#define ExpectHeaders(Request, Expected) ExpectHeaders_(__LINE__, Request, Expected)
static void ExpectHeaders_(int Line, HINTERNET Request, PCWSTR Expected)
{
    WCHAR Buffer[512] = L"", *Start;
    DWORD Size = sizeof(Buffer);

    ok_(__FILE__, Line)(WinHttpQueryHeaders(Request, WINHTTP_QUERY_RAW_HEADERS_CRLF | REQUEST, NULL, Buffer, &Size, NULL),
                        "error %lu\n", GetLastError());
    Start = wcsstr(Buffer, L"\r\n");
    ok_(__FILE__, Line)(Start && !wcsncmp(Start + 2, Expected, wcslen(Expected)) &&
                        !wcscmp(Start + 2 + wcslen(Expected), L"\r\n"), "headers %s\n", wine_dbgstr_w(Start));
}

static void TestModifiers(void)
{
    static const struct
    {
        DWORD Modifiers;
        PCWSTR Name;
        PCWSTR Value;
        DWORD Error;
        PCWSTR Expected;
    } Tests[] =
    {
        { 0, L"aa", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\naa: 7\r\n" },
        { ADD, L"aa", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\naa: 7\r\n" },
        { ADD | 1, L"aa", L"", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\naa: \r\n" },
        { NEW, L"aa", L"7", ERROR_WINHTTP_HEADER_ALREADY_EXISTS, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
        { NEW, L"Cc", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\nCc: 7\r\n" },
        { REPLACE, L"aa", L"7", 0, L"aa: 7\r\nBb: 5\r\nAa: 9\r\n" },
        { REPLACE, L"aa", L"", 0, L"Bb: 5\r\nAa: 9\r\n" },
        { REPLACE, L"Cc", L"7", ERROR_WINHTTP_HEADER_NOT_FOUND, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
        { ADD | REPLACE, L"aa", L"7", 0, L"aa: 7\r\nBb: 5\r\nAa: 9\r\n" },
        { ADD | REPLACE, L"Cc", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\nCc: 7\r\n" },
        { COMMA, L"aa", L"7", 0, L"aa: 1, 7\r\nBb: 5\r\nAa: 9\r\n" },
        { COMMA, L"aa", L"", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
        { SEMICOLON, L"aa", L"7", 0, L"aa: 1; 7\r\nBb: 5\r\nAa: 9\r\n" },
        { ADD | COMMA, L"Cc", L"7", 0, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\nCc: 7\r\n" },
        { COMMA | NEW, L"aa", L"7", ERROR_WINHTTP_HEADER_ALREADY_EXISTS, L"Aa: 1\r\nBb: 5\r\nAa: 9\r\n" },
    };
    WINHTTP_EXTENDED_HEADER Header;
    HINTERNET Request;
    WCHAR Line[32];
    DWORD Error;
    BOOL Result;
    UINT Index;

    for (Index = 0; Index < _countof(Tests); Index++)
    {
        winetest_push_context("%u", Index);
        Request = NewRequest();
        WinHttpAddRequestHeaders(Request, L"Aa: 1\r\nBb: 5\r\nAa: 9", -1, ADD);
        _snwprintf(Line, _countof(Line), L"%s: %s", Tests[Index].Name, Tests[Index].Value);
        Result = WinHttpAddRequestHeaders(Request, Line, -1, Tests[Index].Modifiers);
        Error = Result ? ERROR_SUCCESS : GetLastError();
        ok(Error == Tests[Index].Error, "error %lu\n", Error);
        ExpectHeaders(Request, Tests[Index].Expected);
        WinHttpCloseHandle(Request);

        if (pWinHttpAddRequestHeadersEx)
        {
            Request = NewRequest();
            WinHttpAddRequestHeaders(Request, L"Aa: 1\r\nBb: 5\r\nAa: 9", -1, ADD);
            Header.pwszName = Tests[Index].Name;
            Header.pwszValue = Tests[Index].Value;
            Error = pWinHttpAddRequestHeadersEx(Request, Tests[Index].Modifiers, UNICODE_STRINGS, 0, 1, &Header);
            ok(Error == Tests[Index].Error, "error %lu\n", Error);
            ExpectHeaders(Request, Tests[Index].Expected);
            WinHttpCloseHandle(Request);
        }
        winetest_pop_context();
    }
}

#define ExpectAdd(Name, Value, Error, Expected) ExpectAdd_(__LINE__, Name, Value, Error, Expected)
static void ExpectAdd_(int Line, PCWSTR Name, PCWSTR Value, DWORD ExpectedError, PCWSTR Expected)
{
    WINHTTP_EXTENDED_HEADER Headers[3];
    HINTERNET Request = NewRequest();
    DWORD Error;

    Headers[0].pwszName = L"First";
    Headers[0].pwszValue = L"1";
    Headers[1].pwszName = Name;
    Headers[1].pwszValue = Value;
    Headers[2].pwszName = L"Last";
    Headers[2].pwszValue = L"3";
    Error = pWinHttpAddRequestHeadersEx(Request, ADD, UNICODE_STRINGS, 0, _countof(Headers), Headers);
    ok_(__FILE__, Line)(Error == ExpectedError, "error %lu\n", Error);
    ExpectHeaders_(Line, Request, Expected);
    WinHttpCloseHandle(Request);
}

#define ExpectAddResult(Handle, Modifiers, Flags, Extra, Count, Headers, Expected) \
    ExpectAddResult_(__LINE__, Handle, Modifiers, Flags, Extra, Count, Headers, Expected)
static void ExpectAddResult_(int Line, HINTERNET Handle, DWORD Modifiers, ULONGLONG Flags, ULONGLONG Extra, DWORD Count,
                             WINHTTP_EXTENDED_HEADER *Headers, DWORD Expected)
{
    DWORD Error = pWinHttpAddRequestHeadersEx(Handle, Modifiers, Flags, Extra, Count, Headers);

    ok_(__FILE__, Line)(Error == Expected, "error %lu, expected %lu\n", Error, Expected);
}

static void TestAdd(void)
{
    static const WCHAR Rejected[] = L"\"'(),/;<=>?@[]{} \x7f\x01";
    static const DWORD BadModifiers[] = { 0x00010000, 0x00800000, 0x02000000, 0x04000000, 0x08000000 };
    static const DWORD Conflicts[] = { REPLACE | COMMA, REPLACE | SEMICOLON, COMMA | SEMICOLON };
    WINHTTP_EXTENDED_HEADER Header, Two[2];
    HINTERNET Request;
    WCHAR Name[4], *Long;
    UINT Index;
    DWORD Error;

    Header.pwszName = L"Aa";
    Header.pwszValue = L"1";
    Request = NewRequest();
    ExpectAddResult(NULL, ADD, UNICODE_STRINGS, 0, 1, &Header, ERROR_INVALID_HANDLE);
    ExpectAddResult(NULL, ADD, UNICODE_STRINGS, 0, 0, NULL, ERROR_INVALID_PARAMETER);
    ExpectAddResult(Session, ADD, UNICODE_STRINGS, 0, 1, &Header, ERROR_WINHTTP_INCORRECT_HANDLE_TYPE);
    ExpectAddResult(Connect, REPLACE | COMMA, UNICODE_STRINGS, 0, 1, &Header, ERROR_WINHTTP_INCORRECT_HANDLE_TYPE);
    ExpectAddResult(Request, ADD, UNICODE_STRINGS, 0, 0, &Header, ERROR_INVALID_PARAMETER);
    ExpectAddResult(Request, ADD, UNICODE_STRINGS, 0, 1, NULL, ERROR_INVALID_PARAMETER);
    ExpectAddResult(Request, ADD, UNICODE_STRINGS, 1, 1, &Header, ERROR_INVALID_PARAMETER);
    ExpectAddResult(Request, ADD, UNICODE_STRINGS | 2, 0, 1, &Header, ERROR_INVALID_PARAMETER);
    for (Index = 0; Index < _countof(BadModifiers); Index++)
    {
        Error = pWinHttpAddRequestHeadersEx(Request, ADD | BadModifiers[Index], UNICODE_STRINGS, 0, 1, &Header);
        ok(Error == ERROR_INVALID_PARAMETER, "%lx: error %lu\n", BadModifiers[Index], Error);
    }
    for (Index = 0; Index < _countof(Conflicts); Index++)
    {
        Error = pWinHttpAddRequestHeadersEx(Request, Conflicts[Index], UNICODE_STRINGS, 0, 1, &Header);
        ok(Error == ERROR_INVALID_PARAMETER, "%lx: error %lu\n", Conflicts[Index], Error);
    }
    Header.pwszName = L"A a";
    ExpectAddResult(Session, ADD, UNICODE_STRINGS, 0, 1, &Header, ERROR_WINHTTP_INCORRECT_HANDLE_TYPE);
    Header.pwszName = NULL;
    ExpectAddResult(Session, ADD, UNICODE_STRINGS, 0, 1, &Header, ERROR_INVALID_PARAMETER);
    Header.pszName = "Aa";
    Header.pszValue = NULL;
    ExpectAddResult(Request, ADD, 0, 0, 1, &Header, ERROR_INVALID_PARAMETER);
    Header.pszValue = "";
    ExpectAddResult(Request, ADD | REPLACE, 0, 0, 1, &Header, ERROR_WINHTTP_HEADER_NOT_FOUND);
    ExpectHeaders(Request, L"");

    Two[0].pwszName = L"Aa";
    Two[0].pwszValue = L"1";
    Two[1].pwszName = L"aa";
    Two[1].pwszValue = L"2";
    Error = pWinHttpAddRequestHeadersEx(Request, NEW, UNICODE_STRINGS, 0, 2, Two);
    ok(Error == ERROR_WINHTTP_HEADER_ALREADY_EXISTS, "error %lu\n", Error);
    ExpectHeaders(Request, L"Aa: 1\r\n");
    WinHttpCloseHandle(Request);

    ExpectAdd(L"Aa", L"2", 0, L"First: 1\r\nAa: 2\r\nLast: 3\r\n");
    ExpectAdd(L"Aa", NULL, 0, L"First: 1\r\nAa: \r\nLast: 3\r\n");
    ExpectAdd(L"Aa", L"  2 \t", 0, L"First: 1\r\nAa:   2 \t\r\nLast: 3\r\n");
    ExpectAdd(L"Aa", L"2\x01", 0, L"First: 1\r\nAa: 2\x01\r\nLast: 3\r\n");
    ExpectAdd(L"A:a", L"2", 0, L"First: 1\r\nA: a: 2\r\nLast: 3\r\n");
    ExpectAdd(L"A\\", L"2", 0, L"First: 1\r\nA\\: 2\r\nLast: 3\r\n");
    ExpectAdd(L"Aa", L"2\r\nBb:4", 0, L"First: 1\r\nAa: 2\r\nBb: 4\r\nLast: 3\r\n");
    ExpectAdd(L"Aa", L"2\r\n 4", 0, L"First: 1\r\nAa: 2\r\n 4\r\nLast: 3\r\n");
    ExpectAdd(L"Aa", L"2\n\r", 0, L"First: 1\r\nAa: 2\r\nLast: 3\r\n");
    ExpectAdd(L"Aa", L"2\r\nbad", ERROR_INVALID_PARAMETER, L"");
    ExpectAdd(L"Aa", L"2\r\n: bad", ERROR_INVALID_PARAMETER, L"");
    ExpectAdd(L"Aa", L"2\n4", ERROR_INVALID_PARAMETER, L"");
    if (GetACP() == 1252)
    {
        ExpectAdd(L"Aa", L"\x4e2d", ERROR_INVALID_PARAMETER, L"");
        ExpectAdd(L"A\x4e2d", L"2", ERROR_INVALID_PARAMETER, L"");
    }
    ExpectAdd(L"", L"2", ERROR_INVALID_PARAMETER, L"");
    ExpectAdd(NULL, L"2", ERROR_INVALID_PARAMETER, L"");
    for (Index = 0; Index < _countof(Rejected) - 1; Index++)
    {
        winetest_push_context("character %#x", Rejected[Index]);
        _snwprintf(Name, _countof(Name), L"A%ca", Rejected[Index]);
        ExpectAdd(Name, L"2", ERROR_INVALID_PARAMETER, L"");
        winetest_pop_context();
    }

    Long = HeapAlloc(GetProcessHeap(), 0, 65537 * sizeof(WCHAR));
    for (Index = 0; Index < 65536; Index++)
        Long[Index] = 'x';
    Long[65536] = 0;
    Request = NewRequest();
    Header.pwszName = L"Aa";
    Header.pwszValue = Long;
    ExpectAddResult(Request, ADD, UNICODE_STRINGS, 0, 1, &Header, ERROR_INVALID_PARAMETER);
    Header.pwszValue = Long + 1;
    ExpectAddResult(Request, ADD, UNICODE_STRINGS, 0, 1, &Header, ERROR_SUCCESS);
    WinHttpCloseHandle(Request);
    HeapFree(GetProcessHeap(), 0, Long);
}

static void TestSendEmptyHeader(void)
{
    HINTERNET Request = NewRequest();
    HANDLE Thread = Send(Request, L"X-Empty:\r\nX-B: 1", Response);

    ok(strstr(Received, "\r\nX-Empty: \r\n") != NULL, "request %s\n", wine_dbgstr_a(Received));
    ok(strstr(Received, "\r\nX-B: 1\r\n") != NULL, "request %s\n", wine_dbgstr_a(Received));
    Close(Request, Thread);
}

static void TestWire(void)
{
    static const char Utf8Request[] = "\r\nX-Utf8: caf\xc3\xa9\r\n", LatinRequest[] = "\r\nX-Latin: \xe9z\r\n";
    WINHTTP_EXTENDED_HEADER Headers[2];
    HINTERNET Request;
    HANDLE Thread;
    DWORD Error;

    if (GetACP() != 1252)
    {
        skip("The ANSI code page is %u\n", GetACP());
        return;
    }
    Request = NewRequest();
    ok(WinHttpAddRequestHeaders(Request, L"X-Latin: \xe9z", -1, ADD), "error %lu\n", GetLastError());
    Thread = Send(Request, NULL, Response);
    ok(strstr(Received, LatinRequest) != NULL, "request %s\n", wine_dbgstr_a(Received));
    Close(Request, Thread);

    if (!pWinHttpAddRequestHeadersEx)
        return;
    Request = NewRequest();
    Headers[0].pszName = "X-Utf8";
    Headers[0].pszValue = "caf\xc3\xa9";
    Headers[1].pszName = "X-Latin";
    Headers[1].pszValue = "\xe9z";
    Error = pWinHttpAddRequestHeadersEx(Request, ADD, 0, 0, 2, Headers);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    Thread = Send(Request, NULL, Response);
    ok(strstr(Received, Utf8Request) != NULL, "request %s\n", wine_dbgstr_a(Received));
    ok(strstr(Received, LatinRequest) != NULL, "request %s\n", wine_dbgstr_a(Received));
    Close(Request, Thread);
}

#define CheckHeaders(Request, Level, CodePage, Index, Name, Expected, Count) \
    CheckHeaders_(__LINE__, Request, Level, CodePage, Index, Name, Expected, Count)
static void CheckHeaders_(int Line, HINTERNET Request, DWORD Level, UINT CodePage, PDWORD Index, const void *Name,
                          const NAME_VALUE *Expected, DWORD ExpectedCount)
{
    static BYTE Buffer[8192];
    WINHTTP_EXTENDED_HEADER *Headers = (PVOID)1;
    WINHTTP_HEADER_NAME HeaderName;
    DWORD Size = 0, Count = SENTINEL, Error, Item, Position, Length, Offset = ExpectedCount * sizeof(*Headers), Required;
    DWORD CharSize = Level & WIRE ? sizeof(char) : sizeof(WCHAR), Part;
    WCHAR Wide[64];

    HeaderName.pwszName = Name;
    Error = pWinHttpQueryHeadersEx(Request, Level, 0, CodePage, Index, &HeaderName, NULL, &Size, &Headers, &Count);
    ok_(__FILE__, Line)(Error == ERROR_INSUFFICIENT_BUFFER, "error %lu\n", Error);
    ok_(__FILE__, Line)(Count == ExpectedCount, "%lu headers\n", Count);
    ok_(__FILE__, Line)(!Headers, "headers %p\n", Headers);
    Required = Size;

    Headers = (PVOID)1;
    Count = SENTINEL;
    Size = Required - 1;
    Error = pWinHttpQueryHeadersEx(Request, Level, 0, CodePage, Index, &HeaderName, Buffer, &Size, &Headers, &Count);
    ok_(__FILE__, Line)(Error == ERROR_INSUFFICIENT_BUFFER && Size == Required, "error %lu, size %lu\n", Error, Size);
    ok_(__FILE__, Line)(Count == ExpectedCount && !Headers, "%lu headers at %p\n", Count, Headers);

    memset(Buffer, 0xcc, sizeof(Buffer));
    Error = pWinHttpQueryHeadersEx(Request, Level, 0, CodePage, Index, &HeaderName, Buffer, &Size, &Headers, &Count);
    ok_(__FILE__, Line)(Error == ERROR_SUCCESS && Size == Required, "error %lu, size %lu\n", Error, Size);
    ok_(__FILE__, Line)(Count == ExpectedCount && (PVOID)Headers == Buffer, "%lu headers at %p\n", Count, Headers);
    if (Error || Count != ExpectedCount || (PVOID)Headers != Buffer)
        return;

    for (Item = 0; Item < Count; Item++)
    {
        for (Part = 0; Part < 2; Part++)
        {
            PCSTR String = Part ? Headers[Item].pszValue : Headers[Item].pszName;
            PCSTR Text = Part ? Expected[Item].Value : Expected[Item].Name;

            Position = (DWORD)((BYTE *)String - Buffer);
            ok_(__FILE__, Line)(Position == Offset, "header %lu, part %lu: offset %lu, expected %lu\n", Item, Part, Position, Offset);
            if (Position != Offset)
                return;
            if (Level & WIRE)
            {
                ok_(__FILE__, Line)(!strcmp(String, Text), "header %lu, part %lu: %s\n", Item, Part, wine_dbgstr_a(String));
                Length = strlen(Text) + 1;
            }
            else
            {
                Length = MultiByteToWideChar(CodePage, 0, Text, -1, Wide, _countof(Wide));
                ok_(__FILE__, Line)(!wcscmp((PCWSTR)String, Wide), "header %lu, part %lu: %s\n", Item, Part, wine_dbgstr_w((PCWSTR)String));
            }
            Offset += Length * CharSize;
        }
    }
    ok_(__FILE__, Line)(Offset == Required, "size %lu, expected %lu\n", Required, Offset);
    ok_(__FILE__, Line)(Buffer[Required] == 0xcc, "The byte after the headers was written\n");
}

#define ExpectQueryError(Request, Level, Flags, CodePage, Index, Name, Expected) \
    ExpectQueryError_(__LINE__, Request, Level, Flags, CodePage, Index, Name, Expected)
static void ExpectQueryError_(int Line, HINTERNET Request, DWORD Level, ULONGLONG Flags, UINT CodePage, DWORD Index,
                              PCWSTR Name, DWORD Expected)
{
    BYTE Buffer[1024];
    WINHTTP_EXTENDED_HEADER *Headers = (PVOID)1;
    WINHTTP_HEADER_NAME HeaderName = { Name };
    DWORD Size = sizeof(Buffer), Count = SENTINEL, Error, NewIndex = Index;

    Error = pWinHttpQueryHeadersEx(Request, Level, Flags, CodePage, &NewIndex, &HeaderName, Buffer, &Size, &Headers, &Count);
    ok_(__FILE__, Line)(Error == Expected, "error %lu, expected %lu\n", Error, Expected);
    ok_(__FILE__, Line)(Size == sizeof(Buffer) && NewIndex == Index, "size %lu, index %lu\n", Size, NewIndex);
    ok_(__FILE__, Line)(!Headers && (!Count || CodePage), "%lu headers at %p\n", Count, Headers);
}

static void TestQuery(void)
{
    static const NAME_VALUE SentHeaders[] = { { "X-A", "1" }, { "X-B", "" }, { "x-a", " 2 " } };
    static const DWORD BadLevels[] =
    {
        WINHTTP_QUERY_VERSION, WINHTTP_QUERY_STATUS_CODE, WINHTTP_QUERY_STATUS_TEXT, WINHTTP_QUERY_RAW_HEADERS_CRLF,
        WINHTTP_QUERY_MAX + 1, 5000, ALL | WINHTTP_QUERY_FLAG_NUMBER, ALL | WINHTTP_QUERY_FLAG_NUMBER64,
        ALL | WINHTTP_QUERY_FLAG_SYSTEMTIME, ALL | 0x04000000, ALL | 0x10000000, ALL | 0x00010000, ALL | TRAILERS | REQUEST,
    };
    HINTERNET Request;
    WINHTTP_EXTENDED_HEADER Added[3], *Headers;
    BYTE Buffer[16];
    HANDLE Thread;
    DWORD Index, Error, Size, Count;

    if (GetACP() != 1252)
    {
        skip("The ANSI code page is %u\n", GetACP());
        return;
    }
    Request = NewRequest();
    ExpectQueryError(NULL, ALL, 0, 0, 0, NULL, ERROR_INVALID_HANDLE);
    ExpectQueryError(NULL, 5000, 0, 0, 0, NULL, ERROR_INVALID_PARAMETER);
    ExpectQueryError(Session, ALL, 0, 0, 0, NULL, ERROR_WINHTTP_INCORRECT_HANDLE_TYPE);
    ExpectQueryError(Connect, ALL, 0, 0, 0, NULL, ERROR_WINHTTP_INCORRECT_HANDLE_TYPE);
    ExpectQueryError(Request, ALL, 0, 0, 0, NULL, ERROR_WINHTTP_INCORRECT_HANDLE_STATE);
    ExpectQueryError(Request, CUSTOM | REQUEST, 0, 0, 0, L"X-A", ERROR_WINHTTP_HEADER_NOT_FOUND);

    Headers = (PVOID)1;
    Count = SENTINEL;
    Size = sizeof(Buffer);
    Error = pWinHttpQueryHeadersEx(Request, ALL | REQUEST, 0, 0, NULL, NULL, Buffer, &Size, &Headers, &Count);
    ok(Error == ERROR_SUCCESS && !Size && !Count && (PVOID)Headers == Buffer, "error %lu, size %lu, %lu headers at %p\n",
       Error, Size, Count, Headers);

    for (Index = 0; Index < _countof(Added); Index++)
    {
        Added[Index].pszName = SentHeaders[Index].Name;
        Added[Index].pszValue = SentHeaders[Index].Value;
    }
    Error = pWinHttpAddRequestHeadersEx(Request, ADD, 0, 0, _countof(Added), Added);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    CheckHeaders(Request, ALL | REQUEST, 0, NULL, NULL, SentHeaders, _countof(SentHeaders));
    CheckHeaders(Request, ALL | REQUEST | WIRE, 0, NULL, NULL, SentHeaders, _countof(SentHeaders));

    Thread = Send(Request, NULL, Response);
    CheckHeaders(Request, CUSTOM | REQUEST, 0, NULL, L"x-A", &SentHeaders[0], 1);
    Index = 1;
    CheckHeaders(Request, CUSTOM | REQUEST, 0, &Index, L"x-A", &SentHeaders[2], 1);

    CheckHeaders(Request, ALL, 0, NULL, NULL, ResponseHeaders, _countof(ResponseHeaders));
    CheckHeaders(Request, ALL, CP_UTF8, NULL, NULL, ResponseHeaders, _countof(ResponseHeaders));
    CheckHeaders(Request, ALL | WIRE, 0, NULL, NULL, ResponseHeaders, _countof(ResponseHeaders));
    CheckHeaders(Request, ALL | WIRE, 99999, NULL, "X-Rep", ResponseHeaders, _countof(ResponseHeaders));
    CheckHeaders(Request, WINHTTP_QUERY_RAW_HEADERS, 0, NULL, NULL, ResponseHeaders, _countof(ResponseHeaders));
    Index = 3;
    CheckHeaders(Request, ALL, 0, &Index, NULL, ResponseHeaders, _countof(ResponseHeaders));
    ok(Index == 3, "index %lu\n", Index);

    CheckHeaders(Request, WINHTTP_QUERY_SERVER, 0, NULL, NULL, &ResponseHeaders[4], 1);
    CheckHeaders(Request, WINHTTP_QUERY_SERVER, 0, NULL, L"X-Rep", &ResponseHeaders[4], 1);
    Index = 1;
    CheckHeaders(Request, WINHTTP_QUERY_VIA | WIRE, 0, &Index, NULL, &ResponseHeaders[2], 1);
    CheckHeaders(Request, CUSTOM, 0, NULL, L"X-Rep", &ResponseHeaders[6], 1);
    Index = 0;
    CheckHeaders(Request, CUSTOM, 0, &Index, L"X-Rep", &ResponseHeaders[6], 1);
    ok(Index == 0, "index %lu\n", Index);
    Index = 1;
    CheckHeaders(Request, CUSTOM, 0, &Index, L"X-Rep", &ResponseHeaders[8], 1);
    Index = 2;
    CheckHeaders(Request, CUSTOM | WIRE, 0, &Index, "X-Rep", &ResponseHeaders[9], 1);
    CheckHeaders(Request, CUSTOM, 0, NULL, L"X-Empty", &ResponseHeaders[7], 1);
    CheckHeaders(Request, CUSTOM, CP_UTF8, NULL, L"X-Utf8", &ResponseHeaders[10], 1);
    CheckHeaders(Request, CUSTOM, 0, NULL, L"Status", &ResponseHeaders[12], 1);

    ExpectQueryError(Request, CUSTOM, 0, 0, 3, L"X-Rep", ERROR_WINHTTP_HEADER_NOT_FOUND);
    ExpectQueryError(Request, CUSTOM, 0, 0, 0, L"X-Rep:", ERROR_WINHTTP_HEADER_NOT_FOUND);
    ExpectQueryError(Request, CUSTOM, 0, 0, 0, L"", ERROR_WINHTTP_HEADER_NOT_FOUND);
    ExpectQueryError(Request, CUSTOM, 0, 0, 0, NULL, ERROR_INVALID_PARAMETER);
    ExpectQueryError(Request, CUSTOM, 0, 0, 0, L"X-\x4e2d", ERROR_INVALID_PARAMETER);
    ExpectQueryError(Request, WINHTTP_QUERY_DATE, 0, 0, 0, NULL, ERROR_WINHTTP_HEADER_NOT_FOUND);
    ExpectQueryError(Request, WINHTTP_QUERY_REQUEST_METHOD, 0, 0, 0, NULL, ERROR_WINHTTP_HEADER_NOT_FOUND);
    ExpectQueryError(Request, WINHTTP_QUERY_SERVER | REQUEST, 0, 0, 0, NULL, ERROR_WINHTTP_HEADER_NOT_FOUND);
    ExpectQueryError(Request, ALL, 0, 99999, 0, NULL, ERROR_INVALID_PARAMETER);
    ExpectQueryError(Request, ALL, 1, 0, 0, NULL, ERROR_INVALID_PARAMETER);
    ExpectQueryError(Request, ALL, 1ull << 40, 0, 0, NULL, ERROR_INVALID_PARAMETER);
    for (Index = 0; Index < _countof(BadLevels); Index++)
    {
        winetest_push_context("level %#lx", BadLevels[Index]);
        ExpectQueryError(Request, BadLevels[Index], 0, 0, 0, NULL, ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
    Error = pWinHttpQueryHeadersEx(Request, ALL, 0, 0, NULL, NULL, NULL, NULL, &Headers, &Count);
    ok(Error == ERROR_INVALID_PARAMETER, "error %lu\n", Error);

    ExpectQueryError(Request, ALL | TRAILERS, 0, 0, 0, NULL, ERROR_WINHTTP_INCORRECT_HANDLE_STATE);
    while (WinHttpReadData(Request, Buffer, sizeof(Buffer), &Size) && Size)
        ;
    ExpectQueryError(Request, ALL | TRAILERS, 0, 0, 0, NULL, ERROR_WINHTTP_HEADER_NOT_FOUND);
    CheckHeaders(Request, CUSTOM, 0, NULL, L"X-Other", &ResponseHeaders[5], 1);
    Close(Request, Thread);

    Request = NewRequest();
    Thread = Send(Request, NULL, "HTTP/1.1 200 OK\r\n\r\n");
    Size = sizeof(Buffer);
    Count = SENTINEL;
    Error = pWinHttpQueryHeadersEx(Request, ALL, 0, 0, NULL, NULL, Buffer, &Size, &Headers, &Count);
    ok(Error == ERROR_SUCCESS && !Size && !Count, "error %lu, size %lu, %lu headers\n", Error, Size, Count);
    Close(Request, Thread);
}

START_TEST(Headers)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address);
    HMODULE Module = LoadLibraryW(L"winhttp.dll");
    WSADATA Data;

    pWinHttpAddRequestHeadersEx = (PWINHTTPADDREQUESTHEADERSEX)GetProcAddress(Module, "WinHttpAddRequestHeadersEx");
    pWinHttpQueryHeadersEx = (PWINHTTPQUERYHEADERSEX)GetProcAddress(Module, "WinHttpQueryHeadersEx");

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Length);
    Session = WinHttpOpen(L"LiberNT", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    WinHttpSetTimeouts(Session, 5000, 5000, 5000, 5000);
    Connect = WinHttpConnect(Session, L"127.0.0.1", ntohs(Address.sin_port), 0);

    TestModifiers();
    TestSendEmptyHeader();
    TestWire();
    ok(pWinHttpAddRequestHeadersEx != NULL, "WinHttpAddRequestHeadersEx is not exported\n");
    if (pWinHttpAddRequestHeadersEx)
        TestAdd();
    ok(pWinHttpQueryHeadersEx != NULL, "WinHttpQueryHeadersEx is not exported\n");
    if (pWinHttpAddRequestHeadersEx && pWinHttpQueryHeadersEx)
        TestQuery();

    WinHttpCloseHandle(Connect);
    WinHttpCloseHandle(Session);
    closesocket(Listener);
    WSACleanup();
}
