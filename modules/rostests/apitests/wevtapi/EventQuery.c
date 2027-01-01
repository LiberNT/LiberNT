/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test event queries with filters and with several channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winbase.h>
#include <winreg.h>
#include <winevt.h>

#define EVENTLOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\"
#define MAX_TEXT     2048

static WCHAR AppSource[64], SysSource[64];

static const struct
{
    PCWSTR Text;
    DWORD Error;
    ULONG Mask;
} Filters[] =
{
    { L"[System]", 0, 0xf },
    { L"[System[EventID=1]]", 0, 0x9 },
    { L"[System[(EventID=1)]]", 0, 0x9 },
    { L"[System/EventID=1]", 0, 0x9 },
    { L"[System[EventID=1 or EventID=2]]", 0, 0xb },
    { L"[System[EventID=1 and Level=2]]", 0, 0x1 },
    { L"[System[EventID!=1]]", 0, 0x6 },
    { L"[System[EventID>1]]", 0, 0x6 },
    { L"[System[EventID>=2 and EventID<=3]]", 0, 0x6 },
    { L"[System[EventID<2]]", 0, 0x9 },
    { L"[System[Level=4 or Level=0]]", 0, 0xc },
    { L"[System[EventID=3 or EventID=1 and Level=2]]", 0, 0x5 },
    { L"[System[(EventID=3 or EventID=1) and Level=2]]", 0, 0x1 },
    { L"[System[EventID='1']]", 0, 0x9 },
    { L"[System[EventID=\"1\"]]", 0, 0x9 },
    { L"[System[EventID='01']]", 0, 0x9 },
    { L"[System[EventID=01]]", 0, 0x9 },
    { L"[System[EventID=1.0]]", 0, 0x9 },
    { L"[System[EventID='0x1']]", 0, 0x9 },
    { L"[System[EventID='one']]", 0, 0 },
    { L"[System[EventID=1.5]]", 0, 0 },
    { L"[System[EventID=-1]]", 0, 0 },
    { L"[System[EventID=99999]]", 0, 0 },
    { L"[EventData[Data='alpha']]", 0, 0x1 },
    { L"[EventData/Data='alpha']", 0, 0x1 },
    { L"[EventData[Data='ALPHA']]", 0, 0x1 },
    { L"[EventData[Data='beta']]", 0, 0x1 },
    { L"[EventData[Data[1]='alpha']]", 0, 0x1 },
    { L"[EventData[Data[2]='beta']]", 0, 0x1 },
    { L"[EventData/Data[1]='alpha']", 0, 0x1 },
    { L"[EventData[Data[@Name='x']='alpha']]", 0, 0 },
    { L"[EventData[Data]]", 0, 0xd },
    { L"[EventData/Data]", 0, 0xd },
    { L"[EventData[Data='']]", 0, 0x8 },
    { L"[EventData[Data!='alpha']]", 0, 0xd },
    { L"[EventData[Binary='01020304']]", 0, 0x2 },
    { L"[EventData[Binary]]", 0, 0x2 },
    { L"[EventData[Data='alpha'] and System[EventID=1]]", 0, 0x1 },
    { L"[System[band(Keywords,36028797018963968)]]", 0, 0xf },
    { L"[System[band(Keywords,'0x80000000000000')]]", 0, 0xf },
    { L"[System[band(Keywords,1)]]", 0, 0 },
    { L"[System[Keywords='0x80000000000000']]", 0, 0xf },
    { L"[System[Keywords=36028797018963968]]", 0, 0xf },
    { L"[System[TimeCreated[@SystemTime>='2020-01-01T00:00:00.000Z']]]", 0, 0xf },
    { L"[System[TimeCreated[@SystemTime<'2020-01-01T00:00:00.000Z']]]", 0, 0 },
    { L"[System/TimeCreated/@SystemTime>='2020-01-01T00:00:00.000Z']", 0, 0xf },
    { L"[System[TimeCreated[@SystemTime>='2020-01-01T00:00:00']]]", 0, 0xf },
    { L"[System[TimeCreated[@SystemTime>='2020']]]", 0, 0 },
    { L"[System[TimeCreated[@SystemTime>='2020-01-01T00:00:00.0000000Z' and @SystemTime<='2099-01-01T00:00:00.000Z']]]", 0, 0xf },
    { L"[System[TimeCreated[timediff(@SystemTime) <= 86400000]]]", 0, 0xf },
    { L"[System[TimeCreated[timediff(@SystemTime) > 86400000]]]", 0, 0 },
    { L"[System[TimeCreated[timediff(@SystemTime,'2099-01-01T00:00:00.000Z') > 0]]]", 0, 0xf },
    { L"[System[Security[@UserID='S-1-5-18']]]", 0, 0x4 },
    { L"[System[Security[@UserID='x']]]", 0, 0 },
    { L"[System[Security[@UserID]]]", 0, 0x4 },
    { L"[System[Security]]", 0, 0xf },
    { L"[System[Channel='Application']]", 0, 0xf },
    { L"[System[Channel='application']]", 0, 0xf },
    { L"[System[Computer!='x']]", 0, 0xf },
    { L"[System[Task=5]]", 0, 0x1 },
    { L"[System[EventID[@Qualifiers=0]]]", 0, 0xb },
    { L"[System[EventID[@Qualifiers=49152]]]", 0, 0x4 },
    { L"[System/EventID/@Qualifiers=0]", 0, 0xb },
    { L"[System[Version=0]]", 0, 0xf },
    { L"[System[Version]]", 0, 0xf },
    { L"[System[Opcode=0]]", 0, 0xf },
    { L"[System[Correlation]]", 0, 0xf },
    { L"[System[EventRecordID>0]]", 0, 0xf },
    { L"[System[*[@Qualifiers=49152]]]", 0, 0x4 },
    { L"[*[EventID=2]]", 0, 0x2 },
    { L"[System[EventID[@*=49152]]]", 0, 0x4 },
    { L"[UserData]", 0, 0 },
    { L"[RenderingInfo]", 0, 0 },
    { L"[System[Foo=1]]", 0, 0 },
    { L"[Foo]", 0, 0 },
    { L"[system[eventid=1]]", 0, 0 },
    { L"[System[EventID[@qualifiers=0]]]", 0, 0 },
    { L"[System[EventID=1]]/System", 0, 0x9 },
    { L"[System[EventID=1]][System[Level=2]]", 0, 0x1 },
    { L"[ System [ EventID = 1 ] ]", 0, 0x9 },
    { L"\t[System\r\n[EventID=1]] ", 0, 0x9 },
    { L"[System[EventID=1] or System[EventID=2]]", 0, 0xb },
    { L"[System[EventID=1 or EventID=3]] and *[System[Level=2]]", 0, 0x1 },
    { L"[System[not(EventID=1)]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[not EventID=1]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[1=EventID]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[EventID=0x1]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[EventID=abc]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[EventID<>1]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[EventID+1=2]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[EventID[.=1]]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[EventID=1 AND Level=2]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[starts-with(Computer,'x')]]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[System[EventID=1]", ERROR_EVT_INVALID_QUERY, 0 },
    { L"[", ERROR_EVT_INVALID_QUERY, 0 },
    { L" | *", ERROR_EVT_INVALID_QUERY, 0 },
};

#define LIST(x)  L"<QueryList>" x L"</QueryList>"
#define QUERY(x) L"<Query Id=\"0\">" x L"</Query>"
#define APP(x)   L"<Select Path=\"Application\">" x L"</Select>"
#define SYS(x)   L"<Select Path=\"System\">" x L"</Select>"
#define MINE     L"*[System/Provider[@Name='%1']]"
#define MINE_SYS L"*[System/Provider[@Name='%2']]"
#define MISSING  L"LntMissingChannel"

static const struct
{
    PCWSTR Text;
    DWORD Error;
    ULONG AppMask;
    ULONG SysMask;
} Lists[] =
{
    { LIST(L"<Query>" APP(MINE) L"</Query>"), 0, 0xf, 0 },
    { LIST(L"<Query Id=\"0\" Path=\"Application\"><Select>" MINE L"</Select></Query>"), 0, 0xf, 0 },
    { LIST(L"<Query Id=\"0\" Path=\"application\"><Select Path=\"application\">*[(System/Provider[@Name='%1']) and (System/EventID=1)]</Select></Query>"), 0, 0x9, 0 },
    { LIST(L"\r\n  <Query Id=\"0\" Path=\"Application\">\r\n    " APP(MINE) L"\r\n    <Suppress Path=\"Application\">*[System[EventID=1]]</Suppress>\r\n  </Query>\r\n"), 0, 0x6, 0 },
    { LIST(QUERY(APP(L"*[System/Provider[@Name='%1'] and System[EventID&gt;1]]") APP(L"*[System/Provider[@Name='%1'] and System[EventID=1]]"))), 0, 0xf, 0 },
    { LIST(QUERY(APP(MINE)) L"<Query Id=\"1\">" APP(MINE) L"</Query>"), 0, 0xf, 0 },
    { LIST(QUERY(APP(MINE) SYS(MINE_SYS))), 0, 0xf, 0x3 },
    { LIST(QUERY(SYS(MINE_SYS) APP(MINE))), 0, 0xf, 0x3 },
    { LIST(QUERY(APP(MINE)) L"<Query Id=\"1\">" SYS(MINE_SYS) L"</Query>"), 0, 0xf, 0x3 },
    { LIST(QUERY(APP(MINE) L"<Suppress Path=\"System\">*</Suppress>")), 0, 0xf, 0 },
    { LIST(QUERY(APP(MINE) L"<Suppress Path=\"Application\">*</Suppress>") L"<Query Id=\"1\">" APP(MINE) L"</Query>"), 0, 0xf, 0 },
    { LIST(L"<!-- c -->" QUERY(APP(MINE))), 0, 0xf, 0 },
    { L"<?xml version=\"1.0\" encoding=\"utf-16\"?>" LIST(QUERY(APP(MINE))), 0, 0xf, 0 },
    { L"\r\n " LIST(QUERY(APP(MINE))) L"\r\n", 0, 0xf, 0 },
    { LIST(L"<Query Id='0'><Select Path='Application'>*[System/Provider[@Name=\"%1\"]]</Select></Query>"), 0, 0xf, 0 },
    { LIST(QUERY(APP(L"*[System/Provider[@Name=&apos;%1&apos;]]"))), 0, 0xf, 0 },
    { LIST(QUERY(APP(L"*[System/Provider[@Name=&#39;%1&#39;]]"))), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(QUERY(APP(L"<![CDATA[" MINE L"]]>"))), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(QUERY(APP(MINE) L"<Select Path=\"" MISSING L"\">*</Select>")), ERROR_EVT_CHANNEL_NOT_FOUND, 0, 0 },
    { LIST(QUERY(APP(MINE) SYS(L"*["))), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(QUERY(L"<Suppress Path=\"Application\">*</Suppress>")), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(QUERY(L"<Select Path=\"Application\"/>")), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(QUERY(APP(L""))), ERROR_INVALID_PARAMETER, 0, 0 },
    { LIST(L""), ERROR_INVALID_PARAMETER, 0, 0 },
    { LIST(QUERY(L"")), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(L"<Query Id=\"x\">" APP(MINE) L"</Query>"), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(L"<Query Id=\"0\" Foo=\"1\">" APP(MINE) L"</Query>"), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { LIST(QUERY(L"text" APP(MINE))), ERROR_EVT_INVALID_QUERY, 0, 0 },
    { L"<Foo/>", ERROR_EVT_INVALID_QUERY, 0, 0 },
    { L"<querylist><query><select path=\"Application\">*</select></query></querylist>", ERROR_EVT_INVALID_QUERY, 0, 0 },
    { L"<QueryList><Query", ERROR_EVT_MALFORMED_XML_TEXT, 0, 0 },
    { LIST(QUERY(APP(MINE))) L"junk", ERROR_EVT_MALFORMED_XML_TEXT, 0, 0 },
    { L"<QueryList>" QUERY(APP(MINE)), ERROR_EVT_MALFORMED_XML_TEXT, 0, 0 },
    { L"<QueryList><Query Id=\"0\">" APP(MINE) L"</Foo></QueryList>", ERROR_EVT_MALFORMED_XML_TEXT, 0, 0 },
    { LIST(QUERY(APP(L"&bad;"))), ERROR_EVT_MALFORMED_XML_TEXT, 0, 0 },
};

static ULONGLONG FirstApp, FirstSys;

static void
Expand(PWSTR Buffer, PCWSTR Text)
{
    PWSTR Out = Buffer;

    for (; *Text != UNICODE_NULL; Text++)
    {
        if (Text[0] == L'%' && (Text[1] == L'1' || Text[1] == L'2'))
        {
            wcscpy(Out, Text[1] == L'1' ? AppSource : SysSource);
            Out += wcslen(Out);
            Text++;
        }
        else
            *Out++ = *Text;
    }
    *Out = UNICODE_NULL;
}

static void
CheckQuery(PCWSTR Path, PCWSTR Text, DWORD Flags, DWORD Error, ULONG AppMask, ULONG SysMask)
{
    const BOOL Reverse = (Flags & EvtQueryReverseDirection) != 0;
    ULONGLONG LastTime = 0, Last[2] = { 0, 0 }, Record, Time;
    ULONG Masks[2] = { 0, 0 }, Others = 0, Channel, i;
    EVT_HANDLE Query, Context, Event;
    EVT_VARIANT Values[64];
    DWORD Count, Used;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Query = EvtQuery(NULL, Path, Text, Flags);
    ok((Query != NULL) == (Error == ERROR_SUCCESS), "%s: query %p, error %lu\n", wine_dbgstr_w(Text), Query, GetLastError());
    ok(GetLastError() == Error, "%s: error %lu, expected %lu\n", wine_dbgstr_w(Text), GetLastError(), Error);
    if (Query == NULL)
        return;

    Context = EvtCreateRenderContext(0, NULL, EvtRenderContextSystem);
    while (EvtNext(Query, 1, &Event, INFINITE, 0, &Count))
    {
        Result = EvtRender(Context, Event, EvtRenderEventValues, sizeof(Values), Values, &Used, &Count);
        EvtClose(Event);
        ok(Result, "%s: render error %lu\n", wine_dbgstr_w(Text), GetLastError());
        if (!Result)
            break;
        if (!wcscmp(Values[EvtSystemProviderName].StringVal, AppSource))
            Channel = 0;
        else if (!wcscmp(Values[EvtSystemProviderName].StringVal, SysSource))
            Channel = 1;
        else
        {
            Others++;
            continue;
        }
        Record = Values[EvtSystemEventRecordId].UInt64Val;
        Time = Values[EvtSystemTimeCreated].FileTimeVal;
        if (LastTime != 0)
            ok(Reverse ? Time <= LastTime : Time >= LastTime, "%s: record %I64u is out of order\n", wine_dbgstr_w(Text), Record);
        if (Last[Channel] != 0)
            ok(Reverse ? Record < Last[Channel] : Record > Last[Channel], "%s: record %I64u after %I64u\n", wine_dbgstr_w(Text), Record, Last[Channel]);
        LastTime = Time;
        Last[Channel] = Record;
        i = (ULONG)(Record - (Channel ? FirstSys : FirstApp));
        ok(i < 32, "%s: record %I64u\n", wine_dbgstr_w(Text), Record);
        Masks[Channel] |= 1u << (i & 31);
    }
    ok(GetLastError() == ERROR_NO_MORE_ITEMS, "%s: ended with error %lu\n", wine_dbgstr_w(Text), GetLastError());
    ok(Masks[0] == AppMask, "%s: got events %lx, expected %lx\n", wine_dbgstr_w(Text), Masks[0], AppMask);
    ok(Masks[1] == SysMask, "%s: got System events %lx, expected %lx\n", wine_dbgstr_w(Text), Masks[1], SysMask);
    ok(Others == 0, "%s: got %lu other events\n", wine_dbgstr_w(Text), Others);
    EvtClose(Context);
    EvtClose(Query);
}

static void
CheckInfo(PCWSTR Path, PCWSTR Text, DWORD Flags, DWORD Channels, const PCWSTR *Names, const DWORD *Statuses)
{
    DWORD Used, Required, i;
    EVT_VARIANT Values[16];
    EVT_HANDLE Query;
    BOOL Result;

    Query = EvtQuery(NULL, Path, Text, Flags);
    ok(Query != NULL, "%s: error %lu\n", wine_dbgstr_w(Text), GetLastError());
    if (Query == NULL)
        return;

    Required = sizeof(EVT_VARIANT) + Channels * sizeof(PWSTR);
    for (i = 0; i < Channels; i++)
        Required += (wcslen(Names[i]) + 1) * sizeof(WCHAR);
    Used = 0;
    Result = EvtGetQueryInfo(Query, EvtQueryNames, Required - 1, Values, &Used);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "%s: returned %d, error %lu\n", wine_dbgstr_w(Text), Result, GetLastError());
    ok(Used == Required, "%s: size %lu, expected %lu\n", wine_dbgstr_w(Text), Used, Required);
    Result = EvtGetQueryInfo(Query, EvtQueryNames, Required, Values, &Used);
    ok(Result, "%s: error %lu\n", wine_dbgstr_w(Text), GetLastError());
    ok(Values->Count == Channels, "%s: %lu names\n", wine_dbgstr_w(Text), Values->Count);
    for (i = 0; Result && i < Channels && i < Values->Count; i++)
        ok(!wcscmp(Values->StringArr[i], Names[i]), "%s: name %lu is %s\n", wine_dbgstr_w(Text), i, wine_dbgstr_w(Values->StringArr[i]));

    Result = EvtGetQueryInfo(Query, EvtQueryStatuses, sizeof(Values), Values, &Used);
    ok(Result, "%s: error %lu\n", wine_dbgstr_w(Text), GetLastError());
    ok(Used == sizeof(EVT_VARIANT) + Channels * sizeof(UINT32), "%s: size %lu\n", wine_dbgstr_w(Text), Used);
    ok(Values->Count == Channels, "%s: %lu statuses\n", wine_dbgstr_w(Text), Values->Count);
    for (i = 0; Result && i < Channels && i < Values->Count; i++)
        ok(Values->UInt32Arr[i] == Statuses[i], "%s: status %lu is %u\n", wine_dbgstr_w(Text), i, Values->UInt32Arr[i]);
    EvtClose(Query);
}

static HANDLE
Register(PCWSTR Channel, PCWSTR Source)
{
    static const WCHAR File[] = L"%SystemRoot%\\System32\\netevent.dll";
    WCHAR Path[256];
    HKEY Key;
    LONG Error;

    swprintf(Path, ARRAYSIZE(Path), EVENTLOG_KEY L"%ls\\%ls", Channel, Source);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return NULL;
    Error = RegSetValueExW(Key, L"EventMessageFile", 0, REG_EXPAND_SZ, (const BYTE *)File, sizeof(File));
    ok(Error == ERROR_SUCCESS, "RegSetValueExW failed: %ld\n", Error);
    RegCloseKey(Key);
    return RegisterEventSourceW(NULL, Source);
}

static void
Unregister(PCWSTR Channel, PCWSTR Source)
{
    WCHAR Path[256];

    swprintf(Path, ARRAYSIZE(Path), EVENTLOG_KEY L"%ls\\%ls", Channel, Source);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
}

static ULONGLONG
FindFirst(PCWSTR Channel, PCWSTR Source)
{
    ULONGLONG First = 0;
    EVENTLOGRECORD *Record;
    DWORD Bytes, Needed, Offset;
    HANDLE Log;

    Log = OpenEventLogW(NULL, Channel);
    ok(Log != NULL, "OpenEventLogW failed: %lu\n", GetLastError());
    Record = HeapAlloc(GetProcessHeap(), 0, 0x10000);
    while (First == 0 && ReadEventLogW(Log, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_FORWARDS_READ, 0, Record, 0x10000, &Bytes, &Needed))
    {
        for (Offset = 0; First == 0 && Offset < Bytes; Offset += ((EVENTLOGRECORD *)((PBYTE)Record + Offset))->Length)
        {
            EVENTLOGRECORD *Current = (EVENTLOGRECORD *)((PBYTE)Record + Offset);

            if (!wcscmp((PCWSTR)(Current + 1), Source))
                First = Current->RecordNumber;
        }
    }
    HeapFree(GetProcessHeap(), 0, Record);
    CloseEventLog(Log);
    ok(First != 0, "No event of %s\n", wine_dbgstr_w(Source));
    return First;
}

START_TEST(EventQuery)
{
    static const PCWSTR Bare[] = { L"/Event", L"//Event", L"[System]", L"" };
    static const PCWSTR Both[] = { L"Application", L"System" }, Unknown[] = { L"Application", MISSING };
    static const DWORD Good[] = { 0, 0 }, Missing[] = { 0, ERROR_EVT_CHANNEL_NOT_FOUND }, Invalid[] = { 0, ERROR_EVT_INVALID_QUERY };
    static const DWORD Bad = ERROR_EVT_INVALID_QUERY, Absent = ERROR_EVT_CHANNEL_NOT_FOUND;
    static const PCWSTR AbsentName = MISSING;
    static const BYTE Data[] = { 1, 2, 3, 4 };
    PCWSTR Strings[] = { L"alpha", L"beta" }, Special = L"<a & \"b'>", Empty = L"";
    WCHAR Text[MAX_TEXT], Source[MAX_TEXT];
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    HANDLE App, Sys;
    ULONG i, j;

    swprintf(AppSource, ARRAYSIZE(AppSource), L"LntQueryApp%lx%lx", GetCurrentProcessId(), GetTickCount());
    swprintf(SysSource, ARRAYSIZE(SysSource), L"LntQuerySys%lx%lx", GetCurrentProcessId(), GetTickCount());
    ok(CreateWellKnownSid(WinLocalSystemSid, NULL, Sid, &Size), "CreateWellKnownSid failed: %lu\n", GetLastError());
    App = Register(L"Application", AppSource);
    Sys = Register(L"System", SysSource);
    ok(App != NULL && Sys != NULL, "No source: %p %p, error %lu\n", App, Sys, GetLastError());
    if (App == NULL || Sys == NULL)
        return;
    ok(ReportEventW(App, EVENTLOG_ERROR_TYPE, 5, 1, NULL, 2, 0, Strings, NULL), "Error %lu\n", GetLastError());
    ok(ReportEventW(Sys, EVENTLOG_ERROR_TYPE, 0, 1, NULL, 0, 0, NULL, NULL), "Error %lu\n", GetLastError());
    ok(ReportEventW(App, EVENTLOG_WARNING_TYPE, 0, 2, NULL, 0, sizeof(Data), NULL, (PVOID)Data), "Error %lu\n", GetLastError());
    ok(ReportEventW(Sys, EVENTLOG_WARNING_TYPE, 0, 2, NULL, 0, 0, NULL, NULL), "Error %lu\n", GetLastError());
    ok(ReportEventW(App, EVENTLOG_INFORMATION_TYPE, 0, 0xC0000003, Sid, 1, 0, &Special, NULL), "Error %lu\n", GetLastError());
    ok(ReportEventW(App, EVENTLOG_SUCCESS, 1, 1, NULL, 1, 0, &Empty, NULL), "Error %lu\n", GetLastError());
    FirstApp = FindFirst(L"Application", AppSource);
    FirstSys = FindFirst(L"System", SysSource);

    for (i = 0; i < ARRAYSIZE(Filters); i++)
    {
        for (j = 0; j < 2; j++)
        {
            Expand(Text, MINE);
            wcscat(Text, Filters[i].Text);
            CheckQuery(L"Application", Text, EvtQueryChannelPath | (j ? EvtQueryReverseDirection : 0), Filters[i].Error, Filters[i].Mask, 0);
        }
    }
    for (i = 0; i < ARRAYSIZE(Bare); i++)
        CheckQuery(L"Application", Bare[i], EvtQueryChannelPath, ERROR_EVT_INVALID_QUERY, 0, 0);
    Expand(Text, L"Event/System/Provider[@Name='%1']");
    CheckQuery(L"Application", Text, EvtQueryChannelPath, 0, 0xf, 0);
    Expand(Text, L" (*[(System[Provider[@Name='%1']])]) ");
    CheckQuery(L"Application", Text, EvtQueryChannelPath, 0, 0xf, 0);
    CheckQuery(L"Application", L"foo", EvtQueryChannelPath, 0, 0, 0);

    for (i = 0; i < ARRAYSIZE(Lists); i++)
    {
        Expand(Text, Lists[i].Text);
        CheckQuery(NULL, Text, EvtQueryChannelPath, Lists[i].Error, Lists[i].AppMask, Lists[i].SysMask);
        CheckQuery(MISSING, Text, EvtQueryChannelPath, Lists[i].Error, Lists[i].AppMask, Lists[i].SysMask);
        CheckQuery(L"", Text, EvtQueryChannelPath | EvtQueryReverseDirection, Lists[i].Error, Lists[i].AppMask, Lists[i].SysMask);
    }
    Expand(Text, LIST(QUERY(L"<Select>" MINE L"</Select>")));
    CheckQuery(NULL, Text, EvtQueryChannelPath, ERROR_EVT_INVALID_QUERY, 0, 0);
    CheckQuery(L"", Text, EvtQueryChannelPath, ERROR_EVT_INVALID_QUERY, 0, 0);
    CheckQuery(MISSING, Text, EvtQueryChannelPath, ERROR_EVT_CHANNEL_NOT_FOUND, 0, 0);
    CheckQuery(L"Application", Text, EvtQueryChannelPath, 0, 0xf, 0);
    CheckQuery(NULL, L"*", EvtQueryChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH, 0, 0);
    CheckQuery(NULL, NULL, EvtQueryChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH, 0, 0);

    Expand(Text, LIST(QUERY(SYS(MINE_SYS) L"<Select Path=\"application\">" MINE L"</Select>" SYS(MINE_SYS))));
    CheckInfo(NULL, Text, EvtQueryChannelPath, 2, Both, Good);
    Expand(Text, LIST(QUERY(APP(MINE) L"<Select Path=\"" MISSING L"\">*</Select>")));
    CheckInfo(NULL, Text, EvtQueryChannelPath | EvtQueryTolerateQueryErrors, 2, Unknown, Missing);
    CheckQuery(NULL, Text, EvtQueryChannelPath | EvtQueryTolerateQueryErrors, 0, 0xf, 0);
    Expand(Text, LIST(QUERY(APP(MINE) SYS(L"*["))));
    CheckInfo(NULL, Text, EvtQueryChannelPath | EvtQueryTolerateQueryErrors, 2, Both, Invalid);
    CheckQuery(NULL, Text, EvtQueryChannelPath | EvtQueryTolerateQueryErrors, 0, 0xf, 0);
    CheckInfo(L"Application", L"*[", EvtQueryChannelPath | EvtQueryTolerateQueryErrors, 1, Both, &Bad);
    CheckInfo(MISSING, L"*", EvtQueryChannelPath | EvtQueryTolerateQueryErrors, 1, &AbsentName, &Absent);
    CheckQuery(MISSING, L"*", EvtQueryChannelPath | EvtQueryTolerateQueryErrors, 0, 0, 0);

    wcscpy(Source, L"*[");
    for (i = 0; i < 200; i++)
        wcscat(Source, L"(");
    CheckQuery(L"Application", Source, EvtQueryChannelPath, ERROR_EVT_INVALID_QUERY, 0, 0);

    Unregister(L"Application", AppSource);
    Unregister(L"System", SysSource);
    DeregisterEventSource(App);
    DeregisterEventSource(Sys);
}
