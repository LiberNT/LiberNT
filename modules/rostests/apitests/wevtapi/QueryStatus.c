/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the text that tells why an event query failed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winevt.h>

DWORD WINAPI EvtGetExtendedStatus(DWORD BufferSize, LPWSTR Buffer, PDWORD BufferUsed);

static VOID
ExpectText_(ULONG Line, DWORD Code, LONG Position)
{
    const DWORD Flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ARGUMENT_ARRAY;
    DWORD_PTR Argument = (DWORD)Position;
    WCHAR Text[512], Expected[512];
    DWORD Used = 0xdead, Length = 0, Status;

    Expected[0] = UNICODE_NULL;
    if (Code != ERROR_SUCCESS)
        Length = FormatMessageW(Flags, NULL, Code, 0, Expected, ARRAYSIZE(Expected), (va_list *)&Argument) + 1;
    FillMemory(Text, sizeof(Text), 0xcc);
    Status = EvtGetExtendedStatus(ARRAYSIZE(Text), Text, &Used);
    ok_(__FILE__, Line)(Status == ERROR_SUCCESS, "Status %lu\n", Status);
    ok_(__FILE__, Line)(Used == Length, "Used %lu, expected %lu\n", Used, Length);
    ok_(__FILE__, Line)(wcscmp(Text, Expected) == 0, "Got %ls, expected %ls\n", Text, Expected);
}
#define ExpectText(Code, Position) ExpectText_(__LINE__, Code, Position)

static VOID
ExpectQuery_(ULONG Line, PCWSTR Path, PCWSTR Query, DWORD Flags, DWORD Error, DWORD Code, LONG Position)
{
    EVT_HANDLE Results;

    SetLastError(0xdeadbeef);
    Results = EvtQuery(NULL, Path, Query, Flags);
    ok_(__FILE__, Line)((Results != NULL) == (Error == ERROR_SUCCESS), "%ls returned %p\n", Query, Results);
    ok_(__FILE__, Line)(GetLastError() == Error, "%ls gave error %lu, expected %lu\n", Query, GetLastError(), Error);
    ExpectText_(Line, Code, Position);
    ok_(__FILE__, Line)(GetLastError() == Error, "Last error %lu, expected %lu\n", GetLastError(), Error);
    if (Results != NULL)
        EvtClose(Results);
}
#define ExpectQuery(Path, Query, Flags, Error, Code, Position) \
    ExpectQuery_(__LINE__, Path, Query, Flags, Error, Code, Position)
#define ExpectInvalid(Query, Code, Position) \
    ExpectQuery(L"Application", Query, EvtQueryChannelPath, ERROR_EVT_INVALID_QUERY, Code, Position)
#define ExpectList(Query, Error, Code, Position) \
    ExpectQuery(NULL, L"<QueryList>" Query L"</QueryList>", EvtQueryChannelPath, Error, Code, Position)

static VOID
TestPositions(VOID)
{
    static const struct
    {
        PCWSTR Query;
        LONG Position;
    } Tests[] =
    {
        { L"*[", 2 },
        { L"*[System", 8 },
        { L"*[System[EventID=1]", 19 },
        { L"*[System[EventID=]]", 18 },
        { L"*[System[EventID=1]]]", -1 },
        { L"*[System[(EventID=1]]", 20 },
        { L"*[System[EventID==1]]", 18 },
        { L"*[System[EventID=1 foo]]", 20 },
        { L"  *[", 2 },
        { L"*[System[foo(1)]]", 10 },
        { L"*[System[EventID='1]]", 21 },
        { L"Event[", 6 },
        { L"*[System[EventID=1]] x", 22 },
        { L"*[System[EventID=1 and]]", 23 },
        { L"*]", -1 },
        { L"[", 1 },
        { L"*[]", 3 },
        { L"*[System[]]", 10 },
        { L"*[System[EventID=1x]]", 19 },
        { L"*[System[@]]", 11 },
        { L"*[System[Provider[@Name]]", 25 },
        { L"*[System[Provider[@Name='a' or]]]", 31 },
        { L"*[System[EventID!1]]", 17 },
        { L"*[System[EventID<]]", 18 },
        { L"*[System[EventID=1 or (EventID=2]]", 33 },
        { L"\x20ac", 0 },
        { L"*[System[\x20ac]]", 9 },
        { L"*[System[EventID=1]]  \x20ac", 23 },
        { L"*[  ", 4 },
        { L"*  [", 4 },
        { L"*[System[EventID=1]  ", 21 },
        { L"*#", 2 },
        { L"*[System[EventID=1 #]]", 20 },
        { L"#", 0 },
        { L"/", 1 },
        { L"*[System[EventID=1)]]", 19 },
        { L"*)", -1 },
        { L"*,", -1 },
        { L"* or", 4 },
        { L"(*", 2 },
        { L"*[System[EventID=0x10]]", 19 },
        { L"*[System[EventID=-]]", 19 },
        { L"*[System[EventID=\"a]]", 21 },
        { L"*[System[EventID=1 && EventID=2]]", 20 },
        { L"*[band(a,]", 10 },
        { L"*[band(a,1]", 11 },
        { L"*[band(]", 8 },
        { L"*[position()=]", 14 },
        { L"*[System[EventID= 1  x ]]", 22 },
        { L"*[System[EventID<>1]]", 18 },
        { L"*[System[EventID=>1]]", 18 },
        { L"*/", 2 },
        { L"*/]", 3 },
        { L"*[System[EventID=1]]/", 21 },
        { L"a b", 3 },
        { L"*[&]", 2 },
        { L"*[;]", 2 },
        { L"*[abc(a)]", 3 },
        { L"*[System[Contains()=1]]", 10 },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
        ExpectInvalid(Tests[i].Query, ERROR_EVT_FILTER_PARSEERR, Tests[i].Position);
}

static VOID
TestOperators(VOID)
{
    static const PCWSTR Unsupported[] =
    {
        L"*[System[boolean()=1]]",
        L"*[System[ceiling()=1]]",
        L"*[System[comment()=1]]",
        L"*[System[concat()=1]]",
        L"*[System[contains()=1]]",
        L"*[System[count()=1]]",
        L"*[System[floor()=1]]",
        L"*[System[id()=1]]",
        L"*[System[lang()=1]]",
        L"*[System[last()=1]]",
        L"*[System[local-name()=1]]",
        L"*[System[name()=1]]",
        L"*[System[namespace-uri()=1]]",
        L"*[System[node()=1]]",
        L"*[System[normalize-space()=1]]",
        L"*[System[not()=1]]",
        L"*[System[number()=1]]",
        L"*[System[processing-instruction()=1]]",
        L"*[System[round()=1]]",
        L"*[System[starts-with()=1]]",
        L"*[System[string()=1]]",
        L"*[System[string-length()=1]]",
        L"*[System[substring()=1]]",
        L"*[System[substring-after()=1]]",
        L"*[System[substring-before()=1]]",
        L"*[System[sum()=1]]",
        L"*[System[text()=1]]",
        L"*[System[translate()=1]]",
        L"//x",
        L"/*",
        L"/Event",
        L"*//x",
        L".",
        L"..",
        L"*[.]",
        L"*[.='a']",
        L"*[..]",
        L"*[System[.//a]]",
        L"*[System[EventID=99999999999999999999]]",
    };
    static const PCWSTR Arguments[] =
    {
        L"*[System[EventID=EventID]]",
        L"*[EventID=EventID]",
        L"*[band(a)]",
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Unsupported); i++)
        ExpectInvalid(Unsupported[i], ERROR_EVT_FILTER_UNSUPPORTEDOP, 0);
    for (i = 0; i < ARRAYSIZE(Arguments); i++)
        ExpectInvalid(Arguments[i], ERROR_EVT_FILTER_INVARG, 0);
}

static VOID
TestOtherErrors(VOID)
{
    ExpectInvalid(L"", ERROR_EVT_INVALID_QUERY, 0);
    ExpectInvalid(L" ", ERROR_EVT_INVALID_QUERY, 0);
    ExpectInvalid(L"<Bad>", ERROR_EVT_INVALID_QUERY, 0);
    ExpectQuery(NULL, L"<QueryList>", EvtQueryChannelPath, ERROR_EVT_MALFORMED_XML_TEXT, ERROR_EVT_MALFORMED_XML_TEXT, 0);
    ExpectList(L"<Query><Select Path='Application'>*[</Select></Query>", ERROR_EVT_INVALID_QUERY, ERROR_EVT_FILTER_PARSEERR, 2);
    ExpectList(L"<Query><Select Path='Application'>*[System[EventID=</Select></Query>", ERROR_EVT_INVALID_QUERY,
               ERROR_EVT_FILTER_PARSEERR, 17);
    ExpectList(L"<Query><Select Path='LntMissing'>*</Select></Query>", ERROR_EVT_CHANNEL_NOT_FOUND, ERROR_EVT_CHANNEL_NOT_FOUND, 0);
    ExpectList(L"<Query><Select>*</Select></Query>", ERROR_EVT_INVALID_QUERY, ERROR_EVT_INVALID_QUERY, 0);
    ExpectQuery(L"LntMissing", L"*", EvtQueryChannelPath, ERROR_EVT_CHANNEL_NOT_FOUND, ERROR_EVT_CHANNEL_NOT_FOUND, 0);
    ExpectQuery(L"C:\\LntMissing.evtx", L"*", EvtQueryFilePath, ERROR_FILE_NOT_FOUND, ERROR_FILE_NOT_FOUND, 0);
    ExpectQuery(NULL, NULL, EvtQueryChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH, ERROR_EVT_INVALID_CHANNEL_PATH, 0);
    ExpectQuery(L"Application", L"*[", 0, ERROR_INVALID_PARAMETER, ERROR_SUCCESS, 0);
    ExpectQuery(L"Application", L"*[", EvtQueryChannelPath | EvtQueryTolerateQueryErrors, ERROR_SUCCESS, ERROR_SUCCESS, 0);
}

static DWORD WINAPI
OtherThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    ExpectText(ERROR_SUCCESS, 0);
    ExpectInvalid(L"*[", ERROR_EVT_FILTER_PARSEERR, 2);
    return 0;
}

static VOID
TestBuffers(VOID)
{
    WCHAR Text[512];
    DWORD Used, Length;
    HANDLE Thread;

    ExpectInvalid(L"*[System", ERROR_EVT_FILTER_PARSEERR, 8);
    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ExpectText(ERROR_EVT_FILTER_PARSEERR, 8);
    ExpectText(ERROR_EVT_FILTER_PARSEERR, 8);

    ok(EvtGetExtendedStatus(0, NULL, NULL) == ERROR_INVALID_PARAMETER, "Accepted no buffer\n");
    ok(EvtGetExtendedStatus(ARRAYSIZE(Text), Text, NULL) == ERROR_INVALID_PARAMETER, "Accepted no size\n");
    Used = 5;
    ok(EvtGetExtendedStatus(0, NULL, &Used) == ERROR_INVALID_PARAMETER, "Accepted no buffer\n");
    ok(EvtGetExtendedStatus(10, NULL, &Used) == ERROR_INVALID_PARAMETER, "Accepted no buffer\n");
    ok(Used == 5, "Used %lu\n", Used);
    ok(EvtGetExtendedStatus(ARRAYSIZE(Text), Text, &Length) == ERROR_SUCCESS, "Failed\n");
    Used = EvtGetExtendedStatus(Length - 1, Text, &Used);
    ok(Used == ERROR_INSUFFICIENT_BUFFER, "Status %lu\n", Used);
    EvtGetExtendedStatus(1, Text, &Used);
    ok(Used == Length, "Used %lu, expected %lu\n", Used, Length);
    ok(EvtGetExtendedStatus(Length, Text, &Used) == ERROR_SUCCESS, "Failed\n");

    ExpectQuery(L"Application", L"*", EvtQueryChannelPath, ERROR_SUCCESS, ERROR_SUCCESS, 0);
    Text[0] = L'z';
    ok(EvtGetExtendedStatus(8, Text, &Used) == ERROR_SUCCESS, "Failed\n");
    ok(Used == 0 && Text[0] == UNICODE_NULL, "Used %lu, text %x\n", Used, Text[0]);
}

START_TEST(QueryStatus)
{
    ExpectText(ERROR_SUCCESS, 0);
    TestPositions();
    TestOperators();
    TestOtherErrors();
    TestBuffers();
}
