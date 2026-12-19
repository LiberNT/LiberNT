/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local event queries, result lifetime and system properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winbase.h>
#include <winevt.h>

static void
CheckName(const EVT_VARIANT *Value, const void *Buffer, DWORD Used)
{
    ULONG_PTR Start = (ULONG_PTR)Buffer, Address = (ULONG_PTR)Value->StringVal;

    ok_int(Value->Type, EvtVarTypeString);
    ok(Value->Count > 0, "Empty name\n");
    ok(Address >= Start && Address - Start < Used, "Name outside buffer\n");
    if (Address >= Start && Address - Start < Used && Value->Count < (Used - (Address - Start)) / sizeof(WCHAR))
        ok_int(wcsnlen(Value->StringVal, Value->Count + 1), Value->Count);
    else
        ok(0, "Name too long for buffer\n");
}

static ULONGLONG
CheckEvent(EVT_HANDLE Context, EVT_HANDLE Event)
{
    EVT_VARIANT *Values;
    DWORD Size, Used, Count, Error;
    ULONGLONG Number = 0;
    BOOL Result;

    Used = Count = 0;
    Result = EvtRender(Context, Event, EvtRenderEventValues, 0, NULL, &Used, &Count);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "Probe returned %d, error %lu\n", Result, Error);
    ok_int(Count, EvtSystemPropertyIdEND);
    ok(Used > sizeof(EVT_VARIANT) * EvtSystemPropertyIdEND, "Size %lu\n", Used);
    if (Used <= sizeof(EVT_VARIANT) * EvtSystemPropertyIdEND)
        return 0;

    Size = Used;
    Values = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Values != NULL, "Allocation failed\n");
    if (!Values)
        return 0;

    Count = Used = 0;
    Result = EvtRender(Context, Event, EvtRenderEventValues, Size - 1, Values, &Used, &Count);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == Size && Count == EvtSystemPropertyIdEND,
       "Short read returned %d, error %lu, size %lu, count %lu\n", Result, Error, Used, Count);

    Count = Used = 0;
    Result = EvtRender(Context, Event, EvtRenderEventValues, Size, Values, &Used, &Count);
    Error = GetLastError();
    ok(Result && !Error && Used == Size && Count == EvtSystemPropertyIdEND,
       "Render returned %d, error %lu, size %lu, count %lu\n", Result, Error, Used, Count);
    if (Result && Used == Size && Count == EvtSystemPropertyIdEND)
    {
        CheckName(&Values[EvtSystemProviderName], Values, Used);
        CheckName(&Values[EvtSystemChannel], Values, Used);
        CheckName(&Values[EvtSystemComputer], Values, Used);
        ok_int(Values[EvtSystemEventID].Type, EvtVarTypeUInt16);
        ok_int(Values[EvtSystemLevel].Type, EvtVarTypeByte);
        ok_int(Values[EvtSystemTask].Type, EvtVarTypeUInt16);
        ok_int(Values[EvtSystemKeywords].Type, EvtVarTypeHexInt64);
        ok_int(Values[EvtSystemTimeCreated].Type, EvtVarTypeFileTime);
        ok(Values[EvtSystemTimeCreated].FileTimeVal != 0, "Missing timestamp\n");
        ok_int(Values[EvtSystemEventRecordId].Type, EvtVarTypeUInt64);
        Number = Values[EvtSystemEventRecordId].UInt64Val;
        ok(Number > 0, "Missing record number\n");
        Result = EvtRender(Context, Event, EvtRenderEventValues, Size, Values, &Used, NULL);
        ok(Result && Values[EvtSystemEventRecordId].UInt64Val == Number, "Repeated read failed\n");
    }
    HeapFree(GetProcessHeap(), 0, Values);
    return Number;
}

static void
CheckQuery(EVT_HANDLE Context, DWORD Direction, PCWSTR Filter)
{
    EVT_HANDLE Query, Events[2] = {NULL, NULL};
    EVT_VARIANT Info[8];
    DWORD Used, Count, Error;
    BOOL Result;
    ULONGLONG First, Second;

    Query = EvtQuery(NULL, L"system", Filter, EvtQueryChannelPath | Direction);
    Error = GetLastError();
    ok(Query && !Error, "Query failed, error %lu\n", Error);
    if (!Query)
        return;

    Result = EvtGetQueryInfo(Query, EvtQueryNames, sizeof(Info), Info, &Used);
    ok(Result, "Query names failed, error %lu\n", GetLastError());
    if (Result)
    {
        ok_int(Info->Type, EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY);
        ok_int(Info->Count, 1);
        ok_int(Used, sizeof(EVT_VARIANT) + sizeof(PWSTR) + sizeof(L"System"));
        if (Info->Count == 1 && Info->StringArr && Info->StringArr[0])
            ok(!wcscmp(Info->StringArr[0], L"System"), "Unexpected channel %ls\n", Info->StringArr[0]);
    }
    Result = EvtGetQueryInfo(Query, EvtQueryStatuses, sizeof(Info), Info, &Used);
    ok(Result, "Query statuses failed, error %lu\n", GetLastError());
    if (Result)
    {
        ok_int(Info->Type, EvtVarTypeUInt32 | EVT_VARIANT_TYPE_ARRAY);
        ok_int(Info->Count, 1);
        ok_int(Used, sizeof(EVT_VARIANT) + sizeof(DWORD));
        if (Info->Count == 1 && Info->UInt32Arr)
            ok_long(Info->UInt32Arr[0], ERROR_SUCCESS);
    }

    Count = 0xdeadbeef;
    Result = EvtNext(Query, 1, NULL, INFINITE, 0, &Count);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER && Count == 0xdeadbeef, "Null output returned %d, error %lu\n", Result, Error);
    Result = EvtNext(Query, 1, Events, INFINITE, 0, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER, "Null count returned %d, error %lu\n", Result, Error);
    Result = EvtNext(Query, 0, Events, INFINITE, 0, &Count);
    Error = GetLastError();
    ok(!Result && Error == ERROR_NO_MORE_ITEMS && !Count, "Zero capacity returned %d, error %lu, count %lu\n", Result, Error, Count);

    Count = 0;
    Result = EvtNext(Query, _countof(Events), Events, INFINITE, 0, &Count);
    Error = GetLastError();
    ok(EvtClose(Query), "Could not close query\n");
    if (!Result && Error == ERROR_NO_MORE_ITEMS)
    {
        skip("No events in System\n");
        return;
    }
    ok(Result && !Error && Count && Count <= _countof(Events), "Read returned %d, error %lu, count %lu\n", Result, Error, Count);
    if (!Result || !Count || Count > _countof(Events))
        return;

    First = CheckEvent(Context, Events[0]);
    ok(EvtClose(Events[0]), "First event close failed\n");
    Result = EvtRender(Context, Events[0], EvtRenderEventValues, 0, NULL, &Used, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "Closed event returned %d, error %lu\n", Result, Error);
    if (Count == 2)
    {
        Second = CheckEvent(Context, Events[1]);
        ok(Direction == EvtQueryReverseDirection ? First > Second : First < Second,
           "Unexpected record order %I64u, %I64u\n", First, Second);
        ok(EvtClose(Events[1]), "Second event close failed\n");
    }
}

START_TEST(ChannelQuery)
{
    static const struct { PCWSTR Name, Filter; DWORD Flags, Error; } Invalid[] =
    {
        {L"System", L"*", 0, ERROR_INVALID_PARAMETER},
        {L"System", NULL, EvtQueryChannelPath | EvtQueryForwardDirection | EvtQueryReverseDirection, ERROR_INVALID_PARAMETER},
        {L"ChannelQuery-Test-Nonexistent", L"*", EvtQueryChannelPath, ERROR_EVT_CHANNEL_NOT_FOUND},
        {L"System", L"", EvtQueryChannelPath, ERROR_EVT_INVALID_QUERY}
    };
    EVT_HANDLE Context, Query, Event;
    DWORD Error, Count;
    BOOL Result;
    UINT i;

    for (i = 0; i < _countof(Invalid); ++i)
    {
        Query = EvtQuery(NULL, Invalid[i].Name, Invalid[i].Filter, Invalid[i].Flags);
        Error = GetLastError();
        ok(!Query && Error == Invalid[i].Error, "Case %u returned %p, error %lu\n", i, Query, Error);
        if (Query)
            EvtClose(Query);
    }

    Context = EvtCreateRenderContext(0, NULL, EvtRenderContextValues);
    Error = GetLastError();
    ok(!Context && Error == ERROR_INVALID_PARAMETER, "Empty selector returned %p, error %lu\n", Context, Error);
    if (Context)
        EvtClose(Context);
    Context = EvtCreateRenderContext(0, NULL, EvtRenderContextSystem);
    Error = GetLastError();
    ok(Context && !Error, "System context failed, error %lu\n", Error);
    if (Context)
    {
        Result = EvtNext(Context, 1, &Event, INFINITE, 0, &Count);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_HANDLE, "Wrong type returned %d, error %lu\n", Result, Error);
    }

    CheckQuery(Context, EvtQueryForwardDirection, NULL);
    CheckQuery(Context, EvtQueryReverseDirection, L"*");
    if (Context)
        ok(EvtClose(Context), "Context close failed\n");
}
