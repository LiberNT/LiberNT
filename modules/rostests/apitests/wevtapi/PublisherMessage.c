/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Formatting messages from a registered event source
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <winbase.h>
#include <winevt.h>
#include <netevent.h>

static void
CheckMessage(EVT_HANDLE Publisher, DWORD Count, EVT_VARIANT *Values, PCWSTR Expected)
{
    WCHAR Buffer[256];
    DWORD Size = wcslen(Expected) + 2, Used, Error;
    BOOL Result;

    Used = 0;
    Result = EvtFormatMessage(Publisher, NULL, EVENT_SERVICE_STATUS_SUCCESS, Count, Values, EvtFormatMessageId, 0, NULL, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == Size,
       "Probe returned %d, error %lu, size %lu instead of %lu\n", Result, Error, Used, Size);

    memset(Buffer, 0x55, sizeof(Buffer));
    Used = 0;
    Result = EvtFormatMessage(Publisher, NULL, EVENT_SERVICE_STATUS_SUCCESS, Count, Values, EvtFormatMessageId, Size - 1, Buffer, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == Size,
       "Short read returned %d, error %lu, size %lu\n", Result, Error, Used);
    ok_int(Buffer[0], 0);
    ok_int(Buffer[Size - 1], 0x5555);

    memset(Buffer, 0x55, sizeof(Buffer));
    Used = 0;
    Result = EvtFormatMessage(Publisher, NULL, EVENT_SERVICE_STATUS_SUCCESS, Count, Values, EvtFormatMessageId, Size, Buffer, &Used);
    Error = GetLastError();
    ok(Result && !Error && Used == Size, "Read returned %d, error %lu, size %lu\n", Result, Error, Used);
    if (Result)
    {
        ok(!wcsncmp(Buffer, Expected, Size - 1), "Unexpected text %.120ls\n", Buffer);
        ok_int(Buffer[Size - 1], 0);
        ok_int(Buffer[Size], 0x5555);
    }
}

static void
CheckEventMessage(EVT_HANDLE Publisher)
{
    EVT_HANDLE Query, Event, Context;
    EVT_VARIANT Properties[128];
    WCHAR Buffer[256];
    DWORD Returned, Count, Used, Error;
    BOOL Result;

    Query = EvtQuery(NULL, L"System", L"*", EvtQueryChannelPath | EvtQueryReverseDirection);
    ok(Query != NULL, "System query failed\n");
    if (!Query)
        return;

    Result = EvtNext(Query, 1, &Event, INFINITE, 0, &Returned);
    Error = GetLastError();
    EvtClose(Query);
    if (!Result && Error == ERROR_NO_MORE_ITEMS)
    {
        skip("No events in System\n");
        return;
    }
    ok(Result && Returned == 1, "Event read returned %d, error %lu\n", Result, Error);
    if (!Result)
        return;

    Context = EvtCreateRenderContext(0, NULL, EvtRenderContextSystem);
    ok(Context != NULL, "No system context\n");
    if (Context)
    {
        Result = EvtRender(Context, Event, EvtRenderEventValues, sizeof(Properties), Properties, &Used, &Count);
        ok(Result, "Could not render system properties, error %lu\n", GetLastError());
        if (Result && Count == EvtSystemPropertyIdEND &&
            Properties[EvtSystemEventID].UInt16Val == LOWORD(EVENT_SERVICE_STATUS_SUCCESS) &&
            Properties[EvtSystemProviderName].Type == EvtVarTypeString &&
            !wcscmp(Properties[EvtSystemProviderName].StringVal, L"Service Control Manager"))
        {
            Result = EvtFormatMessage(Publisher, Event, 0, 0, NULL, EvtFormatMessageLevel, _countof(Buffer), Buffer, &Used);
            ok(Result && Used == sizeof(L"Information") / sizeof(WCHAR) + 1 && !wcscmp(Buffer, L"Information"),
               "Level returned %d, error %lu, size %lu\n", Result, GetLastError(), Used);
            Result = EvtFormatMessage(Publisher, Event, 0, 0, NULL, EvtFormatMessageEvent, _countof(Buffer), Buffer, &Used);
            ok(Result, "Message failed, error %lu\n", GetLastError());
            if (Result)
            {
                ok_int(Used, wcslen(Buffer) + 2);
                ok(!wcsncmp(Buffer, L"The ", 4) && wcsstr(Buffer, L" service entered the ") && !wcsstr(Buffer, L"%1"),
                   "Unexpected event text %.120ls\n", Buffer);
            }
        }
        EvtClose(Context);
    }
    EvtClose(Event);
}

static void
TestPublisher(void)
{
    EVT_VARIANT Values[2] = {0};
    EVT_HANDLE Publisher, Other;
    WCHAR Buffer[128];
    DWORD Used, Error;
    BOOL Result;

    Publisher = EvtOpenPublisherMetadata(NULL, L"Service Control Manager", NULL, 0x409, 0);
    Error = GetLastError();
    ok(Publisher && !Error, "Open failed, error %lu\n", Error);
    if (!Publisher)
        return;

    Other = EvtOpenPublisherMetadata(NULL, L"service control manager", NULL, 0, 0);
    ok(Other && Other != Publisher, "Unexpected second handle %p\n", Other);
    if (Other)
        ok(EvtClose(Other), "Could not close the second publisher\n");
    Other = EvtOpenPublisherMetadata(NULL, L"PublisherMessage-Test-Nonexistent", NULL, 0, 0);
    Error = GetLastError();
    ok(!Other && Error == ERROR_FILE_NOT_FOUND, "Missing publisher returned %p, error %lu\n", Other, Error);
    if (Other)
        EvtClose(Other);
    Other = EvtOpenPublisherMetadata(NULL, L"Service Control Manager", NULL, 0, 1);
    Error = GetLastError();
    ok(!Other && Error == ERROR_INVALID_PARAMETER, "Reserved flag returned %p, error %lu\n", Other, Error);
    if (Other)
        EvtClose(Other);

    CheckEventMessage(Publisher);
    CheckMessage(Publisher, 0, NULL, L"The %1 service entered the %2 state.");
    Values[0].Type = Values[1].Type = EvtVarTypeString;
    Values[0].StringVal = L"ServiceABC";
    Values[1].StringVal = L"RunningDEF";
    CheckMessage(Publisher, 2, Values, L"The  service entered the  state.");
    Values[0].Count = wcslen(Values[0].StringVal);
    Values[1].Count = wcslen(Values[1].StringVal);
    CheckMessage(Publisher, 2, Values, L"The ServiceABC service entered the RunningDEF state.");

    Used = 0xdeadbeef;
    Buffer[0] = 0x5555;
    Result = EvtFormatMessage(Publisher, NULL, 0x12345678, 0, NULL, EvtFormatMessageId, _countof(Buffer), Buffer, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_EVT_MESSAGE_LOCALE_NOT_FOUND && !Used && !Buffer[0],
       "Unknown ID returned %d, error %lu, size %lu\n", Result, Error, Used);
    Used = 0xdeadbeef;
    Result = EvtFormatMessage(Publisher, NULL, 0, 0, NULL, EvtFormatMessageEvent, _countof(Buffer), Buffer, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER && Used == 0,
       "Missing event returned %d, error %lu, size %lu\n", Result, Error, Used);
    ok(EvtClose(Publisher), "Could not close publisher\n");
}

START_TEST(PublisherMessage)
{
    StartSeh()
    {
        TestPublisher();
    }
    EndSeh(STATUS_SUCCESS);
}
