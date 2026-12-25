/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test rendering of events as XML, as values and as names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winbase.h>
#include <winreg.h>
#include <sddl.h>
#include <winevt.h>

#define EVENTLOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\Application\\"
#define BUFFER_CHARS 0x4000

typedef BOOL (WINAPI *PEVT_GET_EVENT_INFO)(EVT_HANDLE, EVT_EVENT_PROPERTY_ID, DWORD, PEVT_VARIANT, PDWORD);

static const struct
{
    WORD Type, Category;
    DWORD Id;
    WORD Count;
    PCWSTR Strings[3];
    DWORD DataLength;
    BOOL Sid;
    BYTE Level;
    PCWSTR Keywords;
    PCWSTR Xml;
    PCWSTR LevelName;
    PCWSTR TaskName;
    PCWSTR OpcodeName;
    PCWSTR KeywordNames;
    ULONG KeywordLength;
    PCWSTR Message;
    PCWSTR SystemMessage;
} Events[] =
{
    { EVENTLOG_ERROR_TYPE, 5, 1, 2, { L"alpha", L"beta" }, 0, FALSE, 2, L"0x80000000000000",
      L"<EventData><Data>alpha</Data><Data>beta</Data></EventData>", L"Error", L"Access is denied.", L"Info", L"Classic\0", 8, NULL, L"Incorrect function. " },
    { EVENTLOG_WARNING_TYPE, 0, 2, 0, { NULL }, 4, FALSE, 3, L"0x80000000000000",
      L"<EventData><Binary>AB020304</Binary></EventData>", L"Warning", L"None", L"Info", L"Classic\0", 8, NULL, L"The system cannot find the file specified. " },
    { EVENTLOG_INFORMATION_TYPE, 0, 0xC0000003, 1, { L"<a & \"b'>" }, 0, TRUE, 4, L"0x80000000000000",
      L"<EventData><Data>&lt;a &amp; \"b'&gt;</Data></EventData>", L"Information", L"None", NULL, L"Classic\0", 8, NULL, NULL },
    { EVENTLOG_SUCCESS, 0, 1, 1, { L"" }, 0, FALSE, 0, L"0x80000000000000",
      L"<EventData><Data></Data></EventData>", L"Information", L"None", L"Info", L"Classic\0", 8, NULL, L"Incorrect function. " },
    { EVENTLOG_AUDIT_SUCCESS, 0, 1, 0, { NULL }, 0, FALSE, 0, L"0xa0000000000000",
      L"<EventData></EventData>", L"Information", L"None", L"Info", L"Audit Success\0Classic\0", 22, NULL, L"Incorrect function. " },
    { EVENTLOG_AUDIT_FAILURE, 0, 2, 2, { L"one", L"a\tb\r\nc\x1 d\x5d0\xd83d\xde00" }, 4, FALSE, 0, L"0x90000000000000",
      L"<EventData><Data>one</Data><Data>a\tb\r\nc_ d\x5d0\xd83d\xde00</Data><Binary>AB020304</Binary></EventData>",
      L"Information", L"None", L"Info", L"Audit Failure\0Classic\0", 22, NULL, L"The system cannot find the file specified. " },
    { EVENTLOG_INFORMATION_TYPE, 0, 0x40001B7C, 2, { L"alpha", L"beta" }, 0, FALSE, 4, L"0x80000000000000",
      L"<EventData><Data>alpha</Data><Data>beta</Data></EventData>", L"Information", L"None", NULL, L"Classic\0", 8,
      L"The alpha service entered the beta state.", NULL },
};

static const BYTE Data[] = { 0xab, 2, 3, 4 };
static WCHAR Source[64], Buffer[BUFFER_CHARS], Expected[BUFFER_CHARS];
static EVT_VARIANT Values[256], System[64];

static void
CheckXml(EVT_HANDLE Event, ULONG i)
{
    WCHAR Time[40], User[100] = L"";
    SYSTEMTIME Fields;
    DWORD Used, Count, Size;
    BOOL Result;
    PWSTR Sid;

    FileTimeToSystemTime((const FILETIME *)&System[EvtSystemTimeCreated].FileTimeVal, &Fields);
    swprintf(Time, ARRAYSIZE(Time), L"%04u-%02u-%02uT%02u:%02u:%02u.%07luZ", Fields.wYear, Fields.wMonth, Fields.wDay, Fields.wHour,
             Fields.wMinute, Fields.wSecond, (ULONG)(System[EvtSystemTimeCreated].FileTimeVal % 10000000));
    if (System[EvtSystemUserID].Type == EvtVarTypeSid && ConvertSidToStringSidW(System[EvtSystemUserID].SidVal, &Sid))
    {
        swprintf(User, ARRAYSIZE(User), L" UserID='%ls'", Sid);
        LocalFree(Sid);
    }
    swprintf(Expected, ARRAYSIZE(Expected),
             L"<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'><System><Provider Name='%ls'/>"
             L"<EventID Qualifiers='%u'>%u</EventID><Version>0</Version><Level>%u</Level><Task>%u</Task><Opcode>0</Opcode>"
             L"<Keywords>%ls</Keywords><TimeCreated SystemTime='%ls'/><EventRecordID>%I64u</EventRecordID><Correlation/>"
             L"<Execution ProcessID='%u' ThreadID='%u'/><Channel>Application</Channel><Computer>%ls</Computer><Security%ls/></System>",
             Source, HIWORD(Events[i].Id), LOWORD(Events[i].Id), Events[i].Level, Events[i].Category, Events[i].Keywords, Time,
             System[EvtSystemEventRecordId].UInt64Val, System[EvtSystemProcessID].UInt32Val, System[EvtSystemThreadID].UInt32Val,
             System[EvtSystemComputer].StringVal, User);
    wcscat(Expected, Events[i].Xml);
    Size = wcslen(Expected);
    wcscat(Expected, L"</Event>");

    Used = Count = 0;
    Result = EvtRender(NULL, Event, EvtRenderEventXml, 0, NULL, &Used, &Count);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Event %lu: returned %d, error %lu\n", i, Result, GetLastError());
    ok(Used == (wcslen(Expected) + 1) * sizeof(WCHAR), "Event %lu: size %lu, expected %Iu\n", i, Used, (wcslen(Expected) + 1) * sizeof(WCHAR));
    Result = EvtRender(NULL, Event, EvtRenderEventXml, Used - 1, Buffer, &Used, &Count);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Event %lu: returned %d, error %lu\n", i, Result, GetLastError());
    Result = EvtRender(NULL, Event, EvtRenderEventXml, Used, Buffer, &Used, &Count);
    ok(Result, "Event %lu: error %lu\n", i, GetLastError());
    ok(Count == 1, "Event %lu: count %lu\n", i, Count);
    ok(Result && !wcscmp(Buffer, Expected), "Event %lu: got %s\n", i, wine_dbgstr_w(Buffer));
    Expected[Size] = UNICODE_NULL;
}

static void
CheckFormattedXml(EVT_HANDLE Publisher, EVT_HANDLE Event, ULONG i)
{
    PCWSTR Message = Publisher != NULL ? Events[i].Message : Events[i].SystemMessage, Keyword;
    WCHAR Culture[LOCALE_NAME_MAX_LENGTH], Task[64];
    DWORD Used;
    BOOL Result;
    PWSTR Found;

    if (Events[i].Category != 0)
        return;
    GetUserDefaultLocaleName(Culture, ARRAYSIZE(Culture));
    Found = Expected + wcslen(Expected);
    swprintf(Found, BUFFER_CHARS - wcslen(Expected), L"<RenderingInfo Culture='%ls'>", Culture);
    if (Message != NULL)
    {
        wcscat(Expected, L"<Message>");
        wcscat(Expected, Message);
        wcscat(Expected, L"</Message>");
    }
    wcscat(Expected, L"<Level>");
    wcscat(Expected, Events[i].LevelName);
    wcscat(Expected, L"</Level>");
    swprintf(Task, ARRAYSIZE(Task), L"<Task>%ls</Task>", Events[i].TaskName);
    wcscat(Expected, Task);
    if (Events[i].OpcodeName != NULL)
        wcscat(Expected, L"<Opcode>Info</Opcode>");
    wcscat(Expected, L"<Keywords>");
    for (Keyword = Events[i].KeywordNames; *Keyword != UNICODE_NULL; Keyword += wcslen(Keyword) + 1)
    {
        wcscat(Expected, L"<Keyword>");
        wcscat(Expected, Keyword);
        wcscat(Expected, L"</Keyword>");
    }
    wcscat(Expected, L"</Keywords></RenderingInfo></Event>");
    Result = EvtFormatMessage(Publisher, Event, 0, 0, NULL, EvtFormatMessageXml, ARRAYSIZE(Buffer), Buffer, &Used);
    ok(Result, "Event %lu: error %lu\n", i, GetLastError());
    ok(Result && !wcscmp(Buffer, Expected), "Event %lu, publisher %p: got %s\n", i, Publisher, wine_dbgstr_w(Buffer));
    *Found = UNICODE_NULL;
}

static void
CheckString(const EVT_VARIANT *Value, PCWSTR Text, DWORD Terminator, ULONG i)
{
    ok(Value->Type == EvtVarTypeString, "Event %lu: type %lu\n", i, Value->Type);
    if (Value->Type != EvtVarTypeString)
        return;
    ok(Value->Count == wcslen(Text) + Terminator, "Event %lu: length %lu\n", i, Value->Count);
    ok(!wcscmp(Value->StringVal, Text), "Event %lu: got %s\n", i, wine_dbgstr_w(Value->StringVal));
}

static void
CheckSystem(EVT_HANDLE Context, EVT_HANDLE Event, ULONG i)
{
    DWORD Used, Count = 0;
    BOOL Result;

    Result = EvtRender(Context, Event, EvtRenderEventValues, sizeof(System), System, &Used, &Count);
    ok(Result, "Event %lu: error %lu\n", i, GetLastError());
    ok(Count == EvtSystemPropertyIdEND, "Event %lu: %lu properties\n", i, Count);
    ok(System[EvtSystemOpcode].Type == EvtVarTypeByte && System[EvtSystemOpcode].ByteVal == 0, "Event %lu: opcode type %lu\n", i, System[EvtSystemOpcode].Type);
    ok(System[EvtSystemVersion].Type == EvtVarTypeByte && System[EvtSystemVersion].ByteVal == 0, "Event %lu: version type %lu\n", i, System[EvtSystemVersion].Type);
    ok(System[EvtSystemProcessID].Type == EvtVarTypeUInt32, "Event %lu: process type %lu\n", i, System[EvtSystemProcessID].Type);
    ok(System[EvtSystemThreadID].Type == EvtVarTypeUInt32, "Event %lu: thread type %lu\n", i, System[EvtSystemThreadID].Type);
    ok(System[EvtSystemActivityID].Type == EvtVarTypeNull, "Event %lu: activity type %lu\n", i, System[EvtSystemActivityID].Type);
    CheckString(&System[EvtSystemProviderName], Source, 0, i);
    CheckString(&System[EvtSystemChannel], L"Application", 0, i);
    ok(System[EvtSystemLevel].ByteVal == Events[i].Level, "Event %lu: level %u\n", i, System[EvtSystemLevel].ByteVal);
}

static void
CheckUser(EVT_HANDLE Context, EVT_HANDLE Event, ULONG i)
{
    const DWORD Total = Events[i].Count + (Events[i].DataLength != 0);
    DWORD Used = 0, Count = 0, Size, j;
    BOOL Result;

    Result = EvtRender(Context, Event, EvtRenderEventValues, 0, NULL, &Used, &Count);
    ok(Result == (Total == 0), "Event %lu: returned %d, error %lu\n", i, Result, GetLastError());
    ok(Count == Total, "Event %lu: count %lu, expected %lu\n", i, Count, Total);
    if (Total == 0)
    {
        ok(Used == 0, "Event %lu: size %lu\n", i, Used);
        return;
    }
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Event %lu: error %lu\n", i, GetLastError());
    ok(Used > Total * sizeof(EVT_VARIANT) && Used <= sizeof(Values), "Event %lu: size %lu\n", i, Used);
    Size = Used;
    Result = EvtRender(Context, Event, EvtRenderEventValues, Size - 1, Values, &Used, &Count);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Event %lu: returned %d, error %lu\n", i, Result, GetLastError());
    Result = EvtRender(Context, Event, EvtRenderEventValues, Size, Values, &Used, &Count);
    ok(Result, "Event %lu: error %lu\n", i, GetLastError());
    ok(Used == Size, "Event %lu: size %lu, expected %lu\n", i, Used, Size);
    if (!Result || Count != Total)
        return;
    for (j = 0; j < Events[i].Count; j++)
        CheckString(&Values[j], Events[i].Strings[j], 1, i);
    if (Events[i].DataLength != 0)
    {
        ok(Values[j].Type == EvtVarTypeBinary && Values[j].Count == sizeof(Data), "Event %lu: type %lu, length %lu\n", i, Values[j].Type, Values[j].Count);
        ok(!memcmp(Values[j].BinaryVal, Data, sizeof(Data)), "Event %lu: wrong data\n", i);
    }
}

static void
CheckPaths(EVT_HANDLE Context, EVT_HANDLE Event, ULONG i)
{
    DWORD Used, Count = 0, j;
    BOOL Result;

    Result = EvtRender(Context, Event, EvtRenderEventValues, sizeof(Values), Values, &Used, &Count);
    ok(Result, "Event %lu: error %lu\n", i, GetLastError());
    ok(Count == 9, "Event %lu: count %lu\n", i, Count);
    if (!Result || Count != 9)
        return;
    CheckString(&Values[0], Source, 0, i);
    ok(Values[1].Type == EvtVarTypeUInt16 && Values[1].UInt16Val == LOWORD(Events[i].Id), "Event %lu: type %lu, id %u\n", i, Values[1].Type, Values[1].UInt16Val);
    if (Events[i].Count == 0)
        ok(Values[2].Type == EvtVarTypeNull, "Event %lu: type %lu\n", i, Values[2].Type);
    else
    {
        ok(Values[2].Type == (EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY), "Event %lu: type %lu\n", i, Values[2].Type);
        ok(Values[2].Count == Events[i].Count, "Event %lu: count %lu\n", i, Values[2].Count);
        for (j = 0; Values[2].Type == (EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY) && j < Events[i].Count; j++)
            ok(!wcscmp(Values[2].StringArr[j], Events[i].Strings[j]), "Event %lu: string %lu is %s\n", i, j, wine_dbgstr_w(Values[2].StringArr[j]));
    }
    ok(Values[3].Type == EvtVarTypeNull, "Event %lu: type %lu\n", i, Values[3].Type);
    ok(Values[4].Type == (Events[i].Sid ? EvtVarTypeSid : EvtVarTypeNull), "Event %lu: type %lu\n", i, Values[4].Type);
    if (Events[i].Sid && Values[4].Type == EvtVarTypeSid)
        ok(IsWellKnownSid(Values[4].SidVal, WinLocalSystemSid), "Event %lu: wrong user\n", i);
    ok(Values[5].Type == EvtVarTypeNull, "Event %lu: type %lu\n", i, Values[5].Type);
    ok(Values[6].Type == (Events[i].DataLength ? EvtVarTypeBinary : EvtVarTypeNull), "Event %lu: type %lu\n", i, Values[6].Type);
    ok(Values[7].Type == EvtVarTypeFileTime && Values[7].FileTimeVal == System[EvtSystemTimeCreated].FileTimeVal, "Event %lu: type %lu\n", i, Values[7].Type);
    ok(Values[8].Type == EvtVarTypeNull, "Event %lu: type %lu\n", i, Values[8].Type);
}

static void
CheckName(EVT_HANDLE Publisher, EVT_HANDLE Event, ULONG i, DWORD Kind, PCWSTR Name, ULONG Length, DWORD Error)
{
    DWORD Used = 0xdeadbeef;
    BOOL Result;

    memset(Buffer, 0x55, 256 * sizeof(WCHAR));
    Result = EvtFormatMessage(Publisher, Event, 0, 0, NULL, Kind, ARRAYSIZE(Buffer), Buffer, &Used);
    ok(Result == (Name != NULL), "Event %lu, kind %lu: returned %d, error %lu\n", i, Kind, Result, GetLastError());
    if (Name == NULL)
    {
        ok(GetLastError() == Error, "Event %lu, kind %lu: error %lu, expected %lu\n", i, Kind, GetLastError(), Error);
        ok(Used == 0, "Event %lu, kind %lu: size %lu\n", i, Kind, Used);
        return;
    }
    if (!Result)
        return;
    ok(Used == Length + 2, "Event %lu, kind %lu: size %lu, expected %lu\n", i, Kind, Used, Length + 2);
    ok(!memcmp(Buffer, Name, Length * sizeof(WCHAR)), "Event %lu, kind %lu: got %s\n", i, Kind, wine_dbgstr_w(Buffer));
    ok(Buffer[Length] == 0 && Buffer[Length + 1] == 0, "Event %lu, kind %lu: not terminated\n", i, Kind);
    Result = EvtFormatMessage(Publisher, Event, 0, 0, NULL, Kind, Length + 1, Buffer, &Used);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Event %lu, kind %lu: returned %d, error %lu\n", i, Kind, Result, GetLastError());
    ok(Used == Length + 2, "Event %lu, kind %lu: size %lu, expected %lu\n", i, Kind, Used, Length + 2);
}

static void
CheckNames(EVT_HANDLE Publisher, EVT_HANDLE Event, ULONG i)
{
    PCWSTR Message = Publisher != NULL ? Events[i].Message : Events[i].SystemMessage;
    DWORD Used;
    BOOL Result;

    CheckName(Publisher, Event, i, EvtFormatMessageEvent, Message, Message != NULL ? wcslen(Message) : 0, ERROR_EVT_MESSAGE_NOT_FOUND);
    CheckName(Publisher, Event, i, EvtFormatMessageLevel, Events[i].LevelName, wcslen(Events[i].LevelName), 0);
    if (Events[i].Category == 0)
        CheckName(Publisher, Event, i, EvtFormatMessageTask, Events[i].TaskName, wcslen(Events[i].TaskName), 0);
    else if (Publisher != NULL)
    {
        Result = EvtFormatMessage(Publisher, Event, 0, 0, NULL, EvtFormatMessageTask, ARRAYSIZE(Buffer), Buffer, &Used);
        ok(Result && !wcsncmp(Buffer, Events[i].TaskName, wcslen(Events[i].TaskName)), "Event %lu: returned %d, error %lu\n", i, Result, GetLastError());
    }
    CheckName(Publisher, Event, i, EvtFormatMessageOpcode, Events[i].OpcodeName, 5, ERROR_EVT_MESSAGE_ID_NOT_FOUND);
    CheckName(Publisher, Event, i, EvtFormatMessageKeyword, Events[i].KeywordNames, Events[i].KeywordLength, 0);
    CheckName(Publisher, Event, i, EvtFormatMessageChannel, NULL, 0, ERROR_EVT_MESSAGE_ID_NOT_FOUND);
    CheckName(Publisher, Event, i, EvtFormatMessageProvider, NULL, 0, ERROR_EVT_MESSAGE_ID_NOT_FOUND);
    CheckName(Publisher, Event, i, EvtFormatMessageId, NULL, 0, ERROR_INVALID_PARAMETER);
}

static void
CheckEventInfo(PEVT_GET_EVENT_INFO GetEventInfo, EVT_HANDLE Event)
{
    DWORD Used = 0;
    BOOL Result;

    if (GetEventInfo == NULL)
        return;
    Result = GetEventInfo(Event, EvtEventPath, 0, NULL, &Used);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "Returned %d, error %lu\n", Result, GetLastError());
    ok(Used == sizeof(EVT_VARIANT) + sizeof(L"Application"), "Size %lu\n", Used);
    Result = GetEventInfo(Event, EvtEventPath, Used, Values, &Used);
    ok(Result, "Error %lu\n", GetLastError());
    ok(Result && Values->Type == EvtVarTypeString && !wcscmp(Values->StringVal, L"Application"), "Wrong path\n");
    Result = GetEventInfo(Event, EvtEventQueryIDs, sizeof(Values), Values, &Used);
    ok(Result, "Error %lu\n", GetLastError());
    trace("Ids: size %lu, type %lu, count %lu, value %p\n", Used, Values->Type, Values->Count, Values->UInt32Arr);
    ok(Used == sizeof(EVT_VARIANT), "Size %lu\n", Used);
    ok(Result && Values->Type == (EvtVarTypeUInt32 | EVT_VARIANT_TYPE_ARRAY) && Values->Count == 0, "Wrong ids\n");
}

static void
CheckContexts(void)
{
    static const PCWSTR Bad[] = { L"Event/EventData/Data[1]", L"Event/System[EventID=1]", L"Event/System/EventID=1" };
    PCWSTR Good = L"Event/System/EventID", Empty = L"", Rooted = L"/Event";
    EVT_HANDLE Context;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Bad); i++)
    {
        SetLastError(0xdeadbeef);
        Context = EvtCreateRenderContext(1, (LPCWSTR *)&Bad[i], EvtRenderContextValues);
        ok(Context == NULL && GetLastError() == ERROR_EVT_INVALID_QUERY, "Path %lu: returned %p, error %lu\n", i, Context, GetLastError());
        if (Context != NULL)
            EvtClose(Context);
    }
    Context = EvtCreateRenderContext(1, (LPCWSTR *)&Empty, EvtRenderContextValues);
    ok(Context == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "Returned %p, error %lu\n", Context, GetLastError());
    Context = EvtCreateRenderContext(1, (LPCWSTR *)&Rooted, EvtRenderContextValues);
    ok(Context != NULL, "Error %lu\n", GetLastError());
    if (Context != NULL)
        EvtClose(Context);
    Context = EvtCreateRenderContext(0, NULL, EvtRenderContextValues);
    ok(Context == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "Returned %p, error %lu\n", Context, GetLastError());
    Context = EvtCreateRenderContext(1, (LPCWSTR *)&Good, 3);
    ok(Context == NULL && GetLastError() == ERROR_INVALID_PARAMETER, "Returned %p, error %lu\n", Context, GetLastError());
}

static BOOL
Prepare(void)
{
    static const WCHAR Messages[] = L"%SystemRoot%\\System32\\netevent.dll", Categories[] = L"%SystemRoot%\\System32\\kernel32.dll";
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    WCHAR Path[256];
    HANDLE Log;
    HKEY Key;
    LONG Error;
    ULONG i;

    swprintf(Source, ARRAYSIZE(Source), L"LntRender%lx%lx", GetCurrentProcessId(), GetTickCount());
    swprintf(Path, ARRAYSIZE(Path), EVENTLOG_KEY L"%ls", Source);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    RegSetValueExW(Key, L"EventMessageFile", 0, REG_EXPAND_SZ, (const BYTE *)Messages, sizeof(Messages));
    RegSetValueExW(Key, L"CategoryMessageFile", 0, REG_EXPAND_SZ, (const BYTE *)Categories, sizeof(Categories));
    RegCloseKey(Key);
    CreateWellKnownSid(WinLocalSystemSid, NULL, Sid, &Size);
    Log = RegisterEventSourceW(NULL, Source);
    ok(Log != NULL, "RegisterEventSourceW failed: %lu\n", GetLastError());
    for (i = 0; Log != NULL && i < ARRAYSIZE(Events); i++)
    {
        ok(ReportEventW(Log, Events[i].Type, Events[i].Category, Events[i].Id, Events[i].Sid ? Sid : NULL, Events[i].Count, Events[i].DataLength,
                        Events[i].Count ? (PCWSTR *)Events[i].Strings : NULL, Events[i].DataLength ? (PVOID)Data : NULL),
           "Event %lu: error %lu\n", i, GetLastError());
    }
    DeregisterEventSource(Log);
    return Log != NULL;
}

START_TEST(EventRender)
{
    PCWSTR Paths[] = { L"Event/System/Provider/@Name", L"Event/System/EventID", L"Event/EventData/Data", L"Event/System/Foo", L"Event/System/Security/@UserID",
                       L"Event/EventData/Data[@Name='x']", L"Event/EventData/Binary", L"Event/System/TimeCreated/@SystemTime", L"System/EventID" };
    EVT_HANDLE Query, Event, SystemContext, UserContext, PathContext, Publisher, Handles[64];
    PEVT_GET_EVENT_INFO GetEventInfo;
    DWORD Count, Used, Found = 0, First, i;
    WCHAR Path[256];
    BOOL Result;

    if (!Prepare())
        return;
    GetEventInfo = (PEVT_GET_EVENT_INFO)GetProcAddress(GetModuleHandleW(L"wevtapi.dll"), "EvtGetEventInfo");
    ok(GetEventInfo != NULL, "EvtGetEventInfo is missing\n");
    CheckContexts();
    SystemContext = EvtCreateRenderContext(0, NULL, EvtRenderContextSystem);
    ok(SystemContext != NULL, "Error %lu\n", GetLastError());
    UserContext = EvtCreateRenderContext(0, NULL, EvtRenderContextUser);
    ok(UserContext != NULL, "Error %lu\n", GetLastError());
    PathContext = EvtCreateRenderContext(ARRAYSIZE(Paths), (LPCWSTR *)Paths, EvtRenderContextValues);
    ok(PathContext != NULL, "Error %lu\n", GetLastError());
    Publisher = EvtOpenPublisherMetadata(NULL, Source, NULL, 0, 0);
    ok(Publisher != NULL, "Error %lu\n", GetLastError());

    Query = EvtQuery(NULL, L"Application", L"*", EvtQueryChannelPath | EvtQueryReverseDirection);
    ok(Query != NULL, "Error %lu\n", GetLastError());
    while (Query != NULL && Found < ARRAYSIZE(Events) && EvtNext(Query, 1, &Event, INFINITE, 0, &Count))
    {
        Result = EvtRender(SystemContext, Event, EvtRenderEventValues, sizeof(System), System, &Used, &Count);
        if (Result && !wcscmp(System[EvtSystemProviderName].StringVal, Source))
            Handles[Found++] = Event;
        else
            EvtClose(Event);
    }
    ok(Found == ARRAYSIZE(Events), "Found %lu events\n", Found);

    for (First = Found, i = 0; Found == ARRAYSIZE(Events) && First-- > 0; i++)
    {
        CheckSystem(SystemContext, Handles[First], i);
        CheckXml(Handles[First], i);
        CheckFormattedXml(Publisher, Handles[First], i);
        CheckFormattedXml(NULL, Handles[First], i);
        CheckNames(Publisher, Handles[First], i);
        CheckNames(NULL, Handles[First], i);
        CheckEventInfo(GetEventInfo, Handles[First]);
        if (UserContext != NULL)
            CheckUser(UserContext, Handles[First], i);
        if (PathContext != NULL)
            CheckPaths(PathContext, Handles[First], i);
    }

    for (i = 0; i < Found; i++)
        EvtClose(Handles[i]);
    EvtClose(Query);
    EvtClose(Publisher);
    if (PathContext != NULL)
        EvtClose(PathContext);
    if (UserContext != NULL)
        EvtClose(UserContext);
    EvtClose(SystemContext);
    swprintf(Path, ARRAYSIZE(Path), EVENTLOG_KEY L"%ls", Source);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
}
