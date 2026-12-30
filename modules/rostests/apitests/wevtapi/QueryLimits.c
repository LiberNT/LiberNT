/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how deeply an event query may be nested
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winevt.h>

#define LONG_COUNT 2000
#define SMALL_STACK 0x10000

DWORD WINAPI EvtGetExtendedStatus(DWORD BufferSize, LPWSTR Buffer, PDWORD BufferUsed);

static const struct
{
    PCSTR Name;
    PCWSTR Head;
    PCWSTR First;
    PCWSTR More;
    PCWSTR Tail;
    ULONG Accepted;
} Shapes[] =
{
    { "or", L"*[System[", L"EventID=1", L" or EventID=1", L"]]", 23 },
    { "and", L"*[System[", L"EventID=1", L" and EventID=1", L"]]", 23 },
    { "or without comparison", L"*[System[", L"EventID", L" or EventID", L"]]", 24 },
    { "or at the top", L"", L"*", L" or *", L"", 26 },
    { "or with and", L"*[System[", L"EventID=1", L" or EventID=1 and EventID=2", L"]]", 22 },
    { "deep first term", L"*[System[", L"Provider[@Name]", L" or EventID", L"]]", 23 },
    { "deep last term", L"*[System[", L"EventID", L" or EventID", L" or Provider[@Name]]]", 23 },
    { "terms in brackets", L"*[System[", L"EventID", L" or (EventID)", L"]]", 24 },
    { "second group", L"*[System[(EventID or EventID or EventID) or (", L"EventID", L" or EventID", L")]]", 23 },
    { "predicates", L"*[System", L"[EventID=1]", L"[EventID=1]", L"]", 23 },
    { "deep first predicate", L"*[System", L"[Provider[@Name]]", L"[EventID]", L"]", 23 },
    { "deep last predicate", L"*[System", L"[EventID]", L"[EventID]", L"[Provider[@Name]]]", 23 },
    { "steps after predicates", L"*[System", L"[EventID]", L"[EventID]", L"/a/a/a/a]", 20 },
    { "steps", L"*[", L"a", L"/a", L"]", 25 },
    { "steps with a predicate", L"*[a", L"/a", L"/a", L"[a]]", 23 },
    { "steps after nesting", L"*[a[a[a[a[a]]]]", L"/a", L"/a", L"]", 20 },
    { "steps with a comparison", L"*[a", L"/a", L"/a", L"=1]", 23 },
    { "position", L"*[System[", L"position()=1", L" or position()=1", L"]]", 23 },
    { "band", L"*[System[", L"band(Keywords,1)", L" or band(Keywords,1)", L"]]", 23 },
    { "timediff", L"*[System[", L"timediff(a)=1", L" or timediff(a)=1", L"]]", 22 },
    { "attributes", L"*[System[", L"@a=1", L" or @a=1", L"]]", 23 },
};

static PWSTR
BuildQuery(PCWSTR Head, PCWSTR First, PCWSTR More, ULONG Count, PCWSTR Tail)
{
    const SIZE_T Length = wcslen(More);
    PWSTR Query, End;
    ULONG i;

    Query = HeapAlloc(GetProcessHeap(), 0,
                      (wcslen(Head) + wcslen(First) + Length * Count + wcslen(Tail) + 1) * sizeof(WCHAR));
    if (Query == NULL)
        return NULL;
    wcscpy(Query, Head);
    wcscat(Query, First);
    End = Query + wcslen(Query);
    for (i = 1; i < Count; i++, End += Length)
        CopyMemory(End, More, Length * sizeof(WCHAR));
    wcscpy(End, Tail);
    return Query;
}

static DWORD
RunQuery(PWSTR Query, DWORD Code, LONG Position, PBOOL SameText)
{
    const DWORD Flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ARGUMENT_ARRAY;
    DWORD_PTR Argument = (DWORD)Position;
    WCHAR Text[512] = L"", Expected[512] = L"";
    DWORD Error, Used;
    EVT_HANDLE Results, Event;

    if (Query == NULL)
        return ERROR_OUTOFMEMORY;
    Results = EvtQuery(NULL, L"Application", Query, EvtQueryChannelPath);
    Error = Results != NULL ? ERROR_SUCCESS : GetLastError();
    if (Code != ERROR_SUCCESS)
        FormatMessageW(Flags, NULL, Code, 0, Expected, ARRAYSIZE(Expected), (va_list *)&Argument);
    *SameText = EvtGetExtendedStatus(ARRAYSIZE(Text), Text, &Used) == ERROR_SUCCESS && wcscmp(Text, Expected) == 0;
    if (Results != NULL)
    {
        if (EvtNext(Results, 1, &Event, INFINITE, 0, &Used))
            EvtClose(Event);
        else
            Error = GetLastError() == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : GetLastError();
        EvtClose(Results);
    }
    HeapFree(GetProcessHeap(), 0, Query);
    return Error;
}

static VOID
ExpectResult_(ULONG Line, PCSTR Name, ULONG Count, PWSTR Query, DWORD Error, DWORD Code, LONG Position)
{
    BOOL SameText = FALSE;
    DWORD Status = RunQuery(Query, Code, Position, &SameText);

    ok_(__FILE__, Line)(Status == Error, "%s, %lu: error %lu, expected %lu\n", Name, Count, Status, Error);
    ok_(__FILE__, Line)(SameText, "%s, %lu: wrong text\n", Name, Count);
}
#define ExpectResult(Name, Count, Query, Error, Code, Position) \
    ExpectResult_(__LINE__, Name, Count, Query, Error, Code, Position)

static VOID
TestShapes(VOID)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Shapes); i++)
    {
        ExpectResult(Shapes[i].Name, Shapes[i].Accepted,
                     BuildQuery(Shapes[i].Head, Shapes[i].First, Shapes[i].More, Shapes[i].Accepted, Shapes[i].Tail),
                     ERROR_SUCCESS, ERROR_SUCCESS, 0);
        ExpectResult(Shapes[i].Name, Shapes[i].Accepted + 1,
                     BuildQuery(Shapes[i].Head, Shapes[i].First, Shapes[i].More, Shapes[i].Accepted + 1, Shapes[i].Tail),
                     ERROR_EVT_INVALID_QUERY, ERROR_EVT_FILTER_UNSUPPORTEDOP, 0);
    }
}

static VOID
TestBrackets(VOID)
{
    static const ULONG Counts[] = { 1, 24, 25, 40, 400 };
    WCHAR Head[512], Tail[512];
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Counts); i++)
    {
        wcscpy(Head, L"*[System[");
        Tail[0] = UNICODE_NULL;
        for (j = 0; j < Counts[i]; j++)
        {
            wcscat(Head, L"(");
            wcscat(Tail, L")");
        }
        wcscat(Tail, L"]]");
        if (Counts[i] <= 24)
            ExpectResult("brackets", Counts[i], BuildQuery(Head, L"EventID", L"", 1, Tail), ERROR_SUCCESS, ERROR_SUCCESS, 0);
        else
            ExpectResult("brackets", Counts[i], BuildQuery(Head, L"EventID", L"", 1, Tail), ERROR_EVT_INVALID_QUERY,
                         ERROR_EVT_FILTER_PARSEERR, -1);
    }
}

static VOID
TestSyntaxFirst(VOID)
{
    ExpectResult("not closed", 100, BuildQuery(L"*[System[", L"EventID=1", L" or EventID=1", 100, L""),
                 ERROR_EVT_INVALID_QUERY, ERROR_EVT_FILTER_PARSEERR, 1305);
    ExpectResult("unknown function", 100, BuildQuery(L"*[System[", L"EventID=1", L" or EventID=1", 100, L" or foo(1)]]"),
                 ERROR_EVT_INVALID_QUERY, ERROR_EVT_FILTER_PARSEERR, 1310);
}

static DWORD WINAPI
RunLongQuery(PVOID Context)
{
    const ULONG Shape = (ULONG)(ULONG_PTR)Context;
    BOOL SameText = FALSE;
    DWORD Error;

    Error = RunQuery(BuildQuery(Shapes[Shape].Head, Shapes[Shape].First, Shapes[Shape].More, LONG_COUNT, Shapes[Shape].Tail),
                     ERROR_EVT_FILTER_UNSUPPORTEDOP, 0, &SameText);
    return SameText ? Error : ERROR_INVALID_DATA;
}

static VOID
TestLongQueries(PCSTR Program)
{
    PROCESS_INFORMATION Process;
    CHAR Command[MAX_PATH + 32];
    DWORD ExitCode;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Shapes); i++)
    {
        STARTUPINFOA Startup = { sizeof(Startup) };
        BOOL Started;

        sprintf(Command, "\"%s\" QueryLimits %lu", Program, i);
        Started = CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
        ok(Started, "%s: CreateProcessA failed, error %lu\n", Shapes[i].Name, GetLastError());
        if (!Started)
            continue;
        WaitForSingleObject(Process.hProcess, INFINITE);
        ExitCode = 0;
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == ERROR_EVT_INVALID_QUERY, "%s, %u: the program ended with 0x%lx\n", Shapes[i].Name, LONG_COUNT, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}

START_TEST(QueryLimits)
{
    DWORD ExitCode = ERROR_NOT_ENOUGH_MEMORY;
    PSTR *Arguments;
    HANDLE Thread;

    if (winetest_get_mainargs(&Arguments) > 2)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        Thread = CreateThread(NULL, SMALL_STACK, RunLongQuery, (PVOID)(ULONG_PTR)strtoul(Arguments[2], NULL, 10),
                              STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (Thread != NULL)
        {
            WaitForSingleObject(Thread, INFINITE);
            GetExitCodeThread(Thread, &ExitCode);
        }
        ExitProcess(ExitCode);
    }
    TestShapes();
    TestBrackets();
    TestSyntaxFirst();
    TestLongQueries(Arguments[0]);
}
