/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test moving through the results of event queries and event bookmarks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winbase.h>
#include <winreg.h>
#include <winevt.h>

#define FIRST_SOURCE  L"LiberNTMarkA"
#define SECOND_SOURCE L"LiberNTMarkS"
#define SECOND_KEY    L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\System\\" SECOND_SOURCE
#define FIRST_FILTER  L"*[System[Provider[@Name='" FIRST_SOURCE L"'] and EventID=77]]"
#define SECOND_FILTER L"*[System[Provider[@Name='" SECOND_SOURCE L"'] and EventID=77]]"
#define ONE_QUERY     L"<QueryList><Query Id='0'><Select Path='Application'>" FIRST_FILTER L"</Select></Query></QueryList>"
#define TWO_QUERY     L"<QueryList><Query Id='0'><Select Path='System'>" SECOND_FILTER L"</Select>" \
                      L"<Select Path='Application'>" FIRST_FILTER L"</Select></Query></QueryList>"
#define EMPTY_LIST    L"<BookmarkList>\r\n</BookmarkList>"
#define EVENTS        5
#define NO_EVENT      ~0u

typedef struct _EVENT_PLACE
{
    WCHAR Channel[64];
    UINT64 Id;
} EVENT_PLACE, *PEVENT_PLACE;

static EVT_HANDLE System;

static VOID
Report(PCWSTR Name, DWORD Id)
{
    HANDLE Source = RegisterEventSourceW(NULL, Name);

    ok(Source != NULL, "RegisterEventSourceW failed, error %lu\n", GetLastError());
    ok(ReportEventW(Source, EVENTLOG_WARNING_TYPE, 0, Id, NULL, 0, 0, NULL, NULL), "ReportEventW failed, error %lu\n",
       GetLastError());
    DeregisterEventSource(Source);
}

static BOOL
ReadPlace(EVT_HANDLE Event, PEVENT_PLACE Place)
{
    EVT_VARIANT Values[64];
    DWORD Used, Count;

    ZeroMemory(Place, sizeof(*Place));
    if (!EvtRender(System, Event, EvtRenderEventValues, sizeof(Values), Values, &Used, &Count))
    {
        ok(FALSE, "EvtRender failed, error %lu\n", GetLastError());
        return FALSE;
    }
    lstrcpynW(Place->Channel, Values[EvtSystemChannel].StringVal, ARRAYSIZE(Place->Channel));
    Place->Id = Values[EvtSystemEventRecordId].UInt64Val;
    return TRUE;
}

static ULONG
ReadPlaces(EVT_HANDLE Query, PEVENT_PLACE Places, ULONG Size)
{
    EVT_HANDLE Event;
    ULONG Count = 0;
    DWORD Returned;

    while (Count < Size && EvtNext(Query, 1, &Event, INFINITE, 0, &Returned))
    {
        ReadPlace(Event, &Places[Count++]);
        EvtClose(Event);
    }
    return Count;
}

static VOID
CheckNext_(ULONG Line, EVT_HANDLE Query, const EVENT_PLACE *Places, ULONG Index)
{
    EVENT_PLACE Place;
    EVT_HANDLE Event = NULL;
    DWORD Returned;
    BOOL Result;

    Result = EvtNext(Query, 1, &Event, INFINITE, 0, &Returned);
    if (Index == NO_EVENT)
    {
        ok_(__FILE__, Line)(!Result && GetLastError() == ERROR_NO_MORE_ITEMS, "Got %d, error %lu\n", Result,
                            GetLastError());
    }
    else
    {
        ok_(__FILE__, Line)(Result, "EvtNext failed, error %lu\n", GetLastError());
        if (Result && ReadPlace(Event, &Place))
            ok_(__FILE__, Line)(Place.Id == Places[Index].Id && !wcscmp(Place.Channel, Places[Index].Channel),
                                "Got %ls %I64u, expected %ls %I64u\n", Place.Channel, Place.Id, Places[Index].Channel,
                                Places[Index].Id);
    }
    if (Result)
        EvtClose(Event);
}
#define CheckNext(Query, Places, Index) CheckNext_(__LINE__, Query, Places, Index)

static VOID
CheckSeek_(ULONG Line, EVT_HANDLE Query, INT64 Position, EVT_HANDLE Bookmark, DWORD Timeout, DWORD Flags, DWORD Expected)
{
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = EvtSeek(Query, Position, Bookmark, Timeout, Flags);
    ok_(__FILE__, Line)(Result == (Expected == ERROR_SUCCESS), "EvtSeek returned %d\n", Result);
    ok_(__FILE__, Line)(Result || GetLastError() == Expected, "Error %lu, expected %lu\n", GetLastError(), Expected);
}
#define CheckSeek(Query, Position, Bookmark, Timeout, Flags, Expected) \
    CheckSeek_(__LINE__, Query, Position, Bookmark, Timeout, Flags, Expected)

static VOID
CheckMark_(ULONG Line, EVT_HANDLE Bookmark, PCWSTR Expected)
{
    const DWORD Size = (wcslen(Expected) + 1) * sizeof(WCHAR);
    WCHAR Text[4096];
    DWORD Used = 0, Count = 0;

    Text[0] = UNICODE_NULL;
    ok_(__FILE__, Line)(EvtRender(NULL, Bookmark, EvtRenderBookmark, sizeof(Text), Text, &Used, &Count),
                        "EvtRender failed, error %lu\n", GetLastError());
    ok_(__FILE__, Line)(!wcscmp(Text, Expected), "Got '%ls', expected '%ls'\n", Text, Expected);
    ok_(__FILE__, Line)(Used == Size, "Used %lu, expected %lu\n", Used, Size);
    ok_(__FILE__, Line)(Count == 1, "Count %lu\n", Count);
}
#define CheckMark(Bookmark, Expected) CheckMark_(__LINE__, Bookmark, Expected)

static VOID
CheckRenderError_(ULONG Line, EVT_HANDLE Handle, DWORD Flags, DWORD Size, DWORD Expected, DWORD ExpectedUsed)
{
    WCHAR Text[256];
    DWORD Used = 0, Count = 0;

    SetLastError(0xdeadbeef);
    ok_(__FILE__, Line)(!EvtRender(NULL, Handle, Flags, Size, Text, &Used, &Count), "EvtRender succeeded\n");
    ok_(__FILE__, Line)(GetLastError() == Expected, "Error %lu, expected %lu\n", GetLastError(), Expected);
    ok_(__FILE__, Line)(Used == ExpectedUsed, "Used %lu, expected %lu\n", Used, ExpectedUsed);
}
#define CheckRenderError(Handle, Flags, Size, Expected, Used) \
    CheckRenderError_(__LINE__, Handle, Flags, Size, Expected, Used)

static VOID
TestParsing(VOID)
{
    static const struct
    {
        PCWSTR Text;
        DWORD Error;
        PCWSTR Rendered;
    } Tests[] =
    {
        { NULL, ERROR_SUCCESS, EMPTY_LIST },
        { L"", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"abc", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"<BookmarkList>", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"<BookmarkList></Other>", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"<BookmarkList></BookmarkList>x", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"<BookmarkList/>", ERROR_INVALID_PARAMETER },
        { L"<Other/>", ERROR_INVALID_PARAMETER },
        { L"<Other></Other>", ERROR_INVALID_PARAMETER },
        { L"<bookmarklist></bookmarklist>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList></BookmarkList>", ERROR_SUCCESS, EMPTY_LIST },
        { L" <?xml version='1.0'?><BookmarkList></BookmarkList>", ERROR_SUCCESS, EMPTY_LIST },
        { L"<?xml version='1.0'?>\r\n<!-- a --><BookmarkList><!-- b --></BookmarkList><!-- c -->\r\n", ERROR_SUCCESS,
          EMPTY_LIST },
        { L"<BookmarkList Direction='backward'></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList Direction='backward'>\r\n</BookmarkList>" },
        { L"<BookmarkList Direction='forward'></BookmarkList>", ERROR_SUCCESS, EMPTY_LIST },
        { L"<BookmarkList Direction='Backward'></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList Direction='backward'>\r\n</BookmarkList>" },
        { L"<BookmarkList Direction='FORWARD'></BookmarkList>", ERROR_SUCCESS, EMPTY_LIST },
        { L"<BookmarkList Direction=''></BookmarkList>", ERROR_INVALID_DATA },
        { L"<BookmarkList Direction='other'></BookmarkList>", ERROR_INVALID_DATA },
        { L"<BookmarkList Direction='forward' Direction='backward'></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList Other='1'></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Other/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList>text</BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='' RecordId='-1'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark RecordId='3'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='' RecordId='3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel=''/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='' RecordId='-1'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><bookmark/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='-1'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3'></Bookmark></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark IsCurrent=\"true\" RecordId=\"3\" Channel=\"A\"/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3' IsCurrent='true'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3' IsCurrent='false'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3' IsCurrent='1'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3' IsCurrent='true'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3' IsCurrent='0'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3' IsCurrent='TRUE'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3' IsCurrent='true'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3' IsCurrent=''/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3' IsCurrent='x'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3' IsCurrent='2'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId=''/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='x'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='3x'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId=' 3'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='+3'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='-'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='-9223372036854775808'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='-9223372036854775808'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='-9223372036854775809'/></BookmarkList>",
          ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='0x3'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='0'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='9223372036854775808'/></BookmarkList>",
          ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='-3'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='-3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='9223372036854775807'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='9223372036854775807'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='18446744073709551616'/></BookmarkList>",
          ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' Other='x' RecordId='3'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' Channel='B' RecordId='3'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel=A RecordId='3'/></BookmarkList>", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"<BookmarkList><Bookmark Channel='A&amp;' RecordId='3'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='&lt;A' RecordId='3'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='&#51;'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='A&bad;' RecordId='3'/></BookmarkList>", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"<BookmarkList><Bookmark Channel='A<' RecordId='3'/></BookmarkList>", ERROR_EVT_MALFORMED_XML_TEXT },
        { L"<BookmarkList><Bookmark Channel=\"A'>\" RecordId='3'/></BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A&apos;&gt;' RecordId='3'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='B' RecordId='4' IsCurrent='true'/>"
          L"<Bookmark Channel='A' RecordId='3' IsCurrent='true'/></BookmarkList>", ERROR_INVALID_PARAMETER },
        { L"<BookmarkList><Bookmark Channel='B' RecordId='4'/><Bookmark Channel='A' RecordId='3' IsCurrent='true'/>"
          L"</BookmarkList>", ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='B' RecordId='4'/>\r\n"
          L"  <Bookmark Channel='A' RecordId='3' IsCurrent='true'/>\r\n</BookmarkList>" },
        { L"<BookmarkList><Bookmark Channel='A' RecordId='4'/><Bookmark Channel='A' RecordId='3'/></BookmarkList>",
          ERROR_SUCCESS,
          L"<BookmarkList>\r\n  <Bookmark Channel='A' RecordId='4'/>\r\n  <Bookmark Channel='A' RecordId='3'/>\r\n"
          L"</BookmarkList>" },
    };
    EVT_HANDLE Bookmark;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        SetLastError(0xdeadbeef);
        Bookmark = EvtCreateBookmark(Tests[i].Text);
        ok((Bookmark != NULL) == (Tests[i].Error == ERROR_SUCCESS), "%lu: got %p\n", i, Bookmark);
        ok(Bookmark != NULL || GetLastError() == Tests[i].Error, "%lu: error %lu, expected %lu\n", i, GetLastError(),
           Tests[i].Error);
        if (Bookmark == NULL)
            continue;
        winetest_push_context("%lu", i);
        CheckMark(Bookmark, Tests[i].Rendered != NULL ? Tests[i].Rendered : L"");
        winetest_pop_context();
        EvtClose(Bookmark);
    }
}

static VOID
TestSeek(DWORD Direction, const EVENT_PLACE *Places)
{
    EVENT_PLACE Reverse[EVENTS];
    EVT_HANDLE Query, Bookmark, Event = NULL;
    WCHAR Text[256];
    DWORD Returned;
    ULONG i;

    if (Direction == EvtQueryReverseDirection)
    {
        for (i = 0; i < EVENTS; i++)
            Reverse[i] = Places[EVENTS - 1 - i];
        Places = Reverse;
    }
    Query = EvtQuery(NULL, NULL, ONE_QUERY, EvtQueryChannelPath | Direction);
    ok(Query != NULL, "EvtQuery failed, error %lu\n", GetLastError());

    CheckSeek(Query, 0, NULL, 0, EvtSeekRelativeToFirst, ERROR_SUCCESS);
    CheckNext(Query, Places, 0);
    CheckSeek(Query, 2, NULL, 0, EvtSeekRelativeToFirst, ERROR_SUCCESS);
    CheckNext(Query, Places, 2);
    CheckSeek(Query, -1, NULL, 0, EvtSeekRelativeToFirst, ERROR_INVALID_PARAMETER);
    CheckNext(Query, Places, 3);
    CheckSeek(Query, EVENTS, NULL, 0, EvtSeekRelativeToFirst, ERROR_SUCCESS);
    CheckNext(Query, Places, NO_EVENT);
    CheckSeek(Query, EVENTS - 1, NULL, 0, EvtSeekRelativeToFirst | EvtSeekStrict, ERROR_SUCCESS);
    CheckNext(Query, Places, EVENTS - 1);
    CheckSeek(Query, 1, NULL, 0, EvtSeekRelativeToFirst, ERROR_SUCCESS);
    CheckSeek(Query, EVENTS, NULL, 0, EvtSeekRelativeToFirst | EvtSeekStrict, ERROR_NOT_FOUND);
    CheckNext(Query, Places, NO_EVENT);
    CheckSeek(Query, _I64_MAX, NULL, 0, EvtSeekRelativeToFirst, ERROR_SUCCESS);
    CheckNext(Query, Places, NO_EVENT);

    CheckSeek(Query, 0, NULL, 0, EvtSeekRelativeToLast, ERROR_SUCCESS);
    CheckNext(Query, Places, EVENTS - 1);
    CheckNext(Query, Places, NO_EVENT);
    CheckSeek(Query, -1, NULL, 0, EvtSeekRelativeToLast, ERROR_SUCCESS);
    CheckNext(Query, Places, EVENTS - 2);
    CheckSeek(Query, 1, NULL, 0, EvtSeekRelativeToLast, ERROR_INVALID_PARAMETER);
    CheckNext(Query, Places, EVENTS - 1);
    CheckSeek(Query, 1 - EVENTS, NULL, 0, EvtSeekRelativeToLast | EvtSeekStrict, ERROR_SUCCESS);
    CheckNext(Query, Places, 0);
    CheckSeek(Query, -EVENTS, NULL, 0, EvtSeekRelativeToLast, ERROR_SUCCESS);
    CheckNext(Query, Places, 0);
    CheckSeek(Query, -EVENTS, NULL, 0, EvtSeekRelativeToLast | EvtSeekStrict, ERROR_NOT_FOUND);
    CheckNext(Query, Places, 0);
    CheckSeek(Query, _I64_MIN, NULL, 0, EvtSeekRelativeToLast, ERROR_SUCCESS);
    CheckNext(Query, Places, 0);

    CheckSeek(Query, 1, NULL, 0, EvtSeekRelativeToCurrent, ERROR_SUCCESS);
    CheckNext(Query, Places, 2);
    CheckSeek(Query, -1, NULL, 0, EvtSeekRelativeToCurrent, ERROR_SUCCESS);
    CheckNext(Query, Places, 2);
    CheckSeek(Query, 0, NULL, 0, EvtSeekRelativeToCurrent | EvtSeekStrict, ERROR_SUCCESS);
    CheckNext(Query, Places, 3);
    CheckSeek(Query, _I64_MAX, NULL, 0, EvtSeekRelativeToCurrent, ERROR_SUCCESS);
    CheckNext(Query, Places, NO_EVENT);
    CheckSeek(Query, 1, NULL, 0, EvtSeekRelativeToCurrent | EvtSeekStrict, ERROR_NOT_FOUND);
    CheckNext(Query, Places, NO_EVENT);
    CheckSeek(Query, -2, NULL, 0, EvtSeekRelativeToCurrent, ERROR_SUCCESS);
    CheckNext(Query, Places, EVENTS - 2);
    CheckSeek(Query, -50, NULL, 0, EvtSeekRelativeToCurrent | EvtSeekStrict, ERROR_NOT_FOUND);
    CheckNext(Query, Places, 0);
    CheckSeek(Query, _I64_MIN, NULL, 0, EvtSeekRelativeToCurrent, ERROR_SUCCESS);
    CheckNext(Query, Places, 0);

    CheckSeek(Query, 0, NULL, 0, 0, ERROR_INVALID_PARAMETER);
    CheckSeek(Query, 0, NULL, 0, EvtSeekStrict, ERROR_INVALID_PARAMETER);
    CheckSeek(Query, 0, NULL, 0, 5, ERROR_INVALID_PARAMETER);
    CheckSeek(Query, 0, NULL, 0, EvtSeekOriginMask, ERROR_INVALID_PARAMETER);
    CheckSeek(Query, 0, NULL, 0, EvtSeekRelativeToFirst | 0x100, ERROR_INVALID_PARAMETER);
    CheckSeek(Query, 0, NULL, 1, EvtSeekRelativeToFirst, ERROR_INVALID_PARAMETER);
    CheckSeek(Query, 0, NULL, 0, EvtSeekRelativeToBookmark, ERROR_INVALID_HANDLE);
    CheckSeek(NULL, 0, NULL, 0, EvtSeekRelativeToFirst, ERROR_INVALID_HANDLE);
    CheckNext(Query, Places, 1);

    Bookmark = EvtCreateBookmark(NULL);
    ok(Bookmark != NULL, "EvtCreateBookmark failed, error %lu\n", GetLastError());
    CheckMark(Bookmark, EMPTY_LIST);
    CheckSeek(Query, 0, Bookmark, 0, EvtSeekRelativeToBookmark, ERROR_SUCCESS);
    CheckNext(Query, Places, 0);
    CheckNext(Query, Places, 1);
    ok(EvtNext(Query, 1, &Event, INFINITE, 0, &Returned), "EvtNext failed, error %lu\n", GetLastError());
    ok(EvtUpdateBookmark(Bookmark, Event), "EvtUpdateBookmark failed, error %lu\n", GetLastError());
    swprintf(Text, ARRAYSIZE(Text), L"<BookmarkList%ls>\r\n  <Bookmark Channel='Application' RecordId='%I64u' "
             L"IsCurrent='true'/>\r\n</BookmarkList>",
             Direction == EvtQueryReverseDirection ? L" Direction='backward'" : L"", Places[2].Id);
    CheckMark(Bookmark, Text);
    CheckSeek(Query, 0, Bookmark, 0, EvtSeekRelativeToBookmark, ERROR_SUCCESS);
    CheckNext(Query, Places, 2);
    CheckSeek(Query, 1, Bookmark, 0, EvtSeekRelativeToBookmark | EvtSeekStrict, ERROR_SUCCESS);
    CheckNext(Query, Places, 3);
    CheckSeek(Query, -1, Bookmark, 0, EvtSeekRelativeToBookmark, ERROR_SUCCESS);
    CheckNext(Query, Places, 1);
    CheckSeek(Query, 3, Bookmark, 0, EvtSeekRelativeToBookmark, ERROR_SUCCESS);
    CheckNext(Query, Places, NO_EVENT);
    CheckSeek(Query, 3, Bookmark, 0, EvtSeekRelativeToBookmark | EvtSeekStrict, ERROR_NOT_FOUND);
    CheckNext(Query, Places, NO_EVENT);
    CheckSeek(Query, -3, Bookmark, 0, EvtSeekRelativeToBookmark | EvtSeekStrict, ERROR_NOT_FOUND);
    CheckNext(Query, Places, 0);
    CheckSeek(Query, 0, Bookmark, 0, EvtSeekRelativeToFirst, ERROR_INVALID_PARAMETER);
    CheckSeek(Query, 0, Event, 0, EvtSeekRelativeToBookmark, ERROR_INVALID_HANDLE);
    CheckNext(Query, Places, 1);

    SetLastError(0xdeadbeef);
    ok(!EvtUpdateBookmark(Bookmark, Query), "A query was accepted\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "Error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!EvtUpdateBookmark(Bookmark, NULL), "No event was accepted\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "Error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!EvtUpdateBookmark(Event, Event), "An event was accepted as bookmark\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "Error %lu\n", GetLastError());
    CheckMark(Bookmark, Text);
    CheckRenderError(Event, EvtRenderBookmark, sizeof(Text), ERROR_INVALID_HANDLE, 0);
    CheckRenderError(Bookmark, EvtRenderEventXml, sizeof(Text), ERROR_INVALID_HANDLE, 0);
    CheckRenderError(Bookmark, EvtRenderBookmark, 0, ERROR_INSUFFICIENT_BUFFER, (wcslen(Text) + 1) * sizeof(WCHAR));
    CheckRenderError(Bookmark, EvtRenderBookmark, wcslen(Text) * sizeof(WCHAR), ERROR_INSUFFICIENT_BUFFER,
                     (wcslen(Text) + 1) * sizeof(WCHAR));
    EvtClose(Event);
    EvtClose(Query);
    CheckMark(Bookmark, Text);
    EvtClose(Bookmark);
}

static VOID
TestLoaded(DWORD Direction, PCWSTR Channel, INT64 Id, DWORD Flags, DWORD Expected, const EVENT_PLACE *Places, ULONG Index)
{
    EVT_HANDLE Query, Bookmark;
    WCHAR Text[256];

    swprintf(Text, ARRAYSIZE(Text), L"<BookmarkList><Bookmark Channel='%ls' RecordId='%I64d' %ls/></BookmarkList>",
             Channel, Id, (Flags & 0x100) ? L"" : L"IsCurrent='true'");
    winetest_push_context("%lu %ls", Direction, Text);
    Bookmark = EvtCreateBookmark(Text);
    ok(Bookmark != NULL, "EvtCreateBookmark failed, error %lu\n", GetLastError());
    Query = EvtQuery(NULL, NULL, ONE_QUERY, EvtQueryChannelPath | Direction);
    ok(Query != NULL, "EvtQuery failed, error %lu\n", GetLastError());
    CheckNext(Query, Places, Direction == EvtQueryReverseDirection ? EVENTS - 1 : 0);
    CheckSeek(Query, 0, Bookmark, 0, EvtSeekRelativeToBookmark | (Flags & EvtSeekStrict), Expected);
    CheckNext(Query, Places, Index);
    EvtClose(Query);
    EvtClose(Bookmark);
    winetest_pop_context();
}

static INT64
GetPendingId(DWORD Direction, const EVENT_PLACE *Places, ULONG Current, PCWSTR Channel)
{
    const INT64 Step = Direction == EvtQueryReverseDirection ? -1 : 1;
    INT64 Last = 0;
    ULONG i;

    for (i = 0; i < EVENTS + 2; i++)
    {
        if (wcscmp(Places[i].Channel, Channel) != 0)
            continue;
        if (i >= Current)
            return Places[i].Id;
        Last = Places[i].Id;
    }
    return Last + Step;
}

static PCWSTR
FormatPlaces(PWSTR Text, ULONG Size, DWORD Direction, const EVENT_PLACE *Places, ULONG Current)
{
    const BOOL First = !wcscmp(Places[Current].Channel, L"Application");

    swprintf(Text, Size, L"<BookmarkList%ls>\r\n  <Bookmark Channel='Application' RecordId='%I64d'%ls/>\r\n"
             L"  <Bookmark Channel='System' RecordId='%I64d'%ls/>\r\n</BookmarkList>",
             Direction == EvtQueryReverseDirection ? L" Direction='backward'" : L"",
             GetPendingId(Direction, Places, Current, L"Application"), First ? L" IsCurrent='true'" : L"",
             GetPendingId(Direction, Places, Current, L"System"), First ? L"" : L" IsCurrent='true'");
    return Text;
}

static VOID
TestTwoChannels(DWORD Direction)
{
    EVENT_PLACE Places[2 * EVENTS];
    EVT_HANDLE Query, Second, Event, Bookmark;
    WCHAR Text[1024];
    DWORD Returned;
    ULONG i;

    Query = EvtQuery(NULL, NULL, TWO_QUERY, EvtQueryChannelPath | Direction);
    ok(Query != NULL, "EvtQuery failed, error %lu\n", GetLastError());
    ok(ReadPlaces(Query, Places, ARRAYSIZE(Places)) == EVENTS + 2, "Wrong number of events\n");
    CheckSeek(Query, 0, NULL, 0, EvtSeekRelativeToFirst, ERROR_SUCCESS);
    Second = EvtQuery(NULL, NULL, TWO_QUERY, EvtQueryChannelPath | Direction);
    Bookmark = EvtCreateBookmark(NULL);
    for (i = 0; i < EVENTS + 2; i++)
    {
        winetest_push_context("%lu %lu", Direction, i);
        ok(EvtNext(Query, 1, &Event, INFINITE, 0, &Returned), "EvtNext failed, error %lu\n", GetLastError());
        ok(EvtUpdateBookmark(Bookmark, Event), "EvtUpdateBookmark failed, error %lu\n", GetLastError());
        CheckMark(Bookmark, FormatPlaces(Text, ARRAYSIZE(Text), Direction, Places, i));
        CheckSeek(Second, 0, Bookmark, 0, EvtSeekRelativeToBookmark, ERROR_SUCCESS);
        CheckNext(Second, Places, i);
        CheckSeek(Second, 1, Bookmark, 0, EvtSeekRelativeToBookmark, ERROR_SUCCESS);
        CheckNext(Second, Places, i + 1 < EVENTS + 2 ? i + 1 : NO_EVENT);
        EvtClose(Event);
        winetest_pop_context();
    }
    EvtClose(Bookmark);
    EvtClose(Second);
    EvtClose(Query);
}

START_TEST(Bookmark)
{
    static const WCHAR File[] = L"%SystemRoot%\\System32\\kernel32.dll";
    EVENT_PLACE Places[EVENTS] = { 0 };
    EVT_HANDLE Query;
    HKEY Key;
    ULONG i;

    ok_long(RegCreateKeyExW(HKEY_LOCAL_MACHINE, SECOND_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL), ERROR_SUCCESS);
    ok_long(RegSetValueExW(Key, L"EventMessageFile", 0, REG_EXPAND_SZ, (const BYTE *)File, sizeof(File)), ERROR_SUCCESS);
    RegCloseKey(Key);
    EvtClearLog(NULL, L"Application", NULL, 0);
    EvtClearLog(NULL, L"System", NULL, 0);
    for (i = 0; i < EVENTS; i++)
    {
        Report(FIRST_SOURCE, 77);
        if (i == 1 || i == 2)
            Report(SECOND_SOURCE, 77);
    }
    Report(SECOND_SOURCE, 78);
    Report(SECOND_SOURCE, 78);
    System = EvtCreateRenderContext(0, NULL, EvtRenderContextSystem);
    ok(System != NULL, "EvtCreateRenderContext failed, error %lu\n", GetLastError());
    Query = EvtQuery(NULL, NULL, ONE_QUERY, EvtQueryChannelPath);
    ok(Query != NULL, "EvtQuery failed, error %lu\n", GetLastError());
    ok_long(ReadPlaces(Query, Places, EVENTS), EVENTS);
    CheckNext(Query, Places, NO_EVENT);
    EvtClose(Query);

    TestParsing();
    TestSeek(EvtQueryForwardDirection, Places);
    TestSeek(EvtQueryReverseDirection, Places);
    for (i = 0; i <= EvtSeekStrict; i += EvtSeekStrict)
    {
        TestLoaded(EvtQueryForwardDirection, L"Application", Places[2].Id, i, ERROR_SUCCESS, Places, 2);
        TestLoaded(EvtQueryReverseDirection, L"Application", Places[2].Id, i, ERROR_SUCCESS, Places, 2);
        TestLoaded(EvtQueryForwardDirection, L"APPLICATION", Places[2].Id, i, ERROR_SUCCESS, Places, 2);
        TestLoaded(EvtQueryForwardDirection, L"Application", 0, i, i ? ERROR_NOT_FOUND : 0, Places, 0);
        TestLoaded(EvtQueryForwardDirection, L"Application", 99999999, i, i ? ERROR_NOT_FOUND : 0, Places, NO_EVENT);
        TestLoaded(EvtQueryReverseDirection, L"Application", 0, i, i ? ERROR_NOT_FOUND : 0, Places, NO_EVENT);
        TestLoaded(EvtQueryReverseDirection, L"Application", 99999999, i, i ? ERROR_NOT_FOUND : 0, Places, EVENTS - 1);
        TestLoaded(EvtQueryForwardDirection, L"System", Places[2].Id, i, i ? ERROR_NOT_FOUND : 0, Places, 0);
        TestLoaded(EvtQueryForwardDirection, L"Application", Places[2].Id, i | 0x100, i ? ERROR_NOT_FOUND : 0, Places, 2);
    }
    TestTwoChannels(EvtQueryForwardDirection);
    TestTwoChannels(EvtQueryReverseDirection);

    EvtClose(System);
    ok_long(RegDeleteKeyW(HKEY_LOCAL_MACHINE, SECOND_KEY), ERROR_SUCCESS);
}
