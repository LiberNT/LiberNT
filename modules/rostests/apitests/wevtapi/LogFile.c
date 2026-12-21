/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test clearing event logs, exporting them and reading saved log files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winbase.h>
#include <winevt.h>

#define SOURCE     L"LiberNTLogFile"
#define MINE       L"*[System[Provider[@Name='" SOURCE L"']]]"
#define NOTHING    L"*[System[EventID=64999]]"
#define MAX_TEXT   4096
#define MAX_EVENTS 4

typedef struct _EVENT_LIST
{
    ULONG Count;
    WCHAR Text[MAX_EVENTS][MAX_TEXT];
    WCHAR Path[MAX_EVENTS][MAX_PATH];
    UINT64 Id[MAX_EVENTS];
} EVENT_LIST, *PEVENT_LIST;

static WCHAR Directory[MAX_PATH], Saved[MAX_PATH], Copy[MAX_PATH], Backup[MAX_PATH], Junk[MAX_PATH], LongJunk[MAX_PATH];
static EVENT_LIST Live, File;

static VOID
MakePath(PWSTR Path, PCWSTR Name)
{
    swprintf(Path, MAX_PATH, L"%ls%ls", Directory, Name);
    DeleteFileW(Path);
}

static VOID
WriteJunk(PCWSTR Path, DWORD Size)
{
    BYTE Data[1024];
    DWORD Written;
    HANDLE Handle;

    FillMemory(Data, sizeof(Data), 'x');
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    ok(WriteFile(Handle, Data, Size, &Written, NULL) && Written == Size, "WriteFile failed\n");
    CloseHandle(Handle);
}

static BOOL
Exists(PCWSTR Path)
{
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static VOID
Report(PCWSTR Text)
{
    HANDLE Source = RegisterEventSourceW(NULL, SOURCE);
    PCWSTR Strings[2] = { Text, L"<&>" };
    BYTE Data[5] = { 1, 2, 3, 4, 5 };

    ok(Source != NULL, "RegisterEventSourceW failed, error %lu\n", GetLastError());
    ok(ReportEventW(Source, EVENTLOG_WARNING_TYPE, 3, 77, NULL, 2, sizeof(Data), Strings, Data),
       "ReportEventW failed, error %lu\n", GetLastError());
    DeregisterEventSource(Source);
}

static VOID
ReadEvents(PCWSTR Path, PCWSTR Query, DWORD Flags, PEVENT_LIST List)
{
    EVT_VARIANT Info[64], System[64];
    EVT_HANDLE Results, Event, Context;
    DWORD Returned, Used, Count;
    ULONG i;

    ZeroMemory(List, sizeof(*List));
    Context = EvtCreateRenderContext(0, NULL, EvtRenderContextSystem);
    ok(Context != NULL, "EvtCreateRenderContext failed, error %lu\n", GetLastError());
    Results = EvtQuery(NULL, Path, Query, Flags);
    ok(Results != NULL, "EvtQuery %ls failed, error %lu\n", Path, GetLastError());
    while (Results != NULL && EvtNext(Results, 1, &Event, INFINITE, 0, &Returned))
    {
        i = List->Count++;
        if (i < MAX_EVENTS)
        {
            ok(EvtRender(NULL, Event, EvtRenderEventXml, sizeof(List->Text[i]), List->Text[i], &Used, &Count),
               "EvtRender failed, error %lu\n", GetLastError());
            ok(EvtRender(Context, Event, EvtRenderEventValues, sizeof(System), System, &Used, &Count),
               "EvtRender failed, error %lu\n", GetLastError());
            List->Id[i] = System[EvtSystemEventRecordId].UInt64Val;
            ok(wcscmp(System[EvtSystemChannel].StringVal, L"Application") == 0, "Channel is %ls\n",
               System[EvtSystemChannel].StringVal);
            ok(EvtGetEventInfo(Event, EvtEventPath, sizeof(Info), Info, &Used), "EvtGetEventInfo failed, error %lu\n",
               GetLastError());
            swprintf(List->Path[i], MAX_PATH, L"%ls", Info[0].StringVal);
        }
        EvtClose(Event);
    }
    if (Results != NULL)
        ok(GetLastError() == ERROR_NO_MORE_ITEMS, "EvtNext error %lu\n", GetLastError());
    EvtClose(Results);
    EvtClose(Context);
}

static VOID
CheckQueryError_(ULONG Line, PCWSTR Path, PCWSTR Query, DWORD Flags, DWORD Expected)
{
    EVT_HANDLE Results;

    SetLastError(0xdeadbeef);
    Results = EvtQuery(NULL, Path, Query, Flags);
    ok_(__FILE__, Line)(Results == NULL && GetLastError() == Expected, "Got %p, error %lu, expected %lu\n", Results,
                        GetLastError(), Expected);
    if (Results != NULL)
        EvtClose(Results);
}
#define CheckQueryError(Path, Query, Flags, Expected) CheckQueryError_(__LINE__, Path, Query, Flags, Expected)

static VOID
CheckStatus_(ULONG Line, PCWSTR Path, PCWSTR Query, DWORD Flags, PCWSTR Name, DWORD Status)
{
    EVT_HANDLE Results, Event;
    EVT_VARIANT Info[128];
    DWORD Used, Returned;

    Results = EvtQuery(NULL, Path, Query, Flags);
    ok_(__FILE__, Line)(Results != NULL, "EvtQuery failed, error %lu\n", GetLastError());
    if (Results == NULL)
        return;
    ok_(__FILE__, Line)(EvtGetQueryInfo(Results, EvtQueryNames, sizeof(Info), Info, &Used), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Info[0].Count == 1, "Count %lu\n", Info[0].Count);
    ok_(__FILE__, Line)(_wcsicmp(Info[0].StringArr[0], Name) == 0, "Name %ls, expected %ls\n", Info[0].StringArr[0], Name);
    ok_(__FILE__, Line)(EvtGetQueryInfo(Results, EvtQueryStatuses, sizeof(Info), Info, &Used), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Info[0].UInt32Arr[0] == Status, "Status %lu, expected %lu\n", (ULONG)Info[0].UInt32Arr[0], Status);
    if (Status != ERROR_SUCCESS)
        ok_(__FILE__, Line)(!EvtNext(Results, 1, &Event, INFINITE, 0, &Returned) && GetLastError() == ERROR_NO_MORE_ITEMS,
                            "EvtNext returned an event or error %lu\n", GetLastError());
    EvtClose(Results);
}
#define CheckStatus(Path, Query, Flags, Name, Status) CheckStatus_(__LINE__, Path, Query, Flags, Name, Status)

static VOID
CheckExport_(ULONG Line, PCWSTR Path, PCWSTR Query, PCWSTR Target, DWORD Flags, DWORD Expected, BOOL Created)
{
    BOOL Result;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Result = EvtExportLog(NULL, Path, Query, Target, Flags);
    Error = Result ? ERROR_SUCCESS : GetLastError();
    ok_(__FILE__, Line)(Error == Expected, "Error %lu, expected %lu\n", Error, Expected);
    if (Target != NULL && *Target != UNICODE_NULL)
        ok_(__FILE__, Line)(Exists(Target) == Created, "File exists %d, expected %d\n", Exists(Target), Created);
}
#define CheckExport(Path, Query, Target, Flags, Expected, Created) \
    CheckExport_(__LINE__, Path, Query, Target, Flags, Expected, Created)

static VOID
CheckClear_(ULONG Line, PCWSTR Path, PCWSTR Target, DWORD Flags, DWORD Expected)
{
    BOOL Result;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Result = EvtClearLog(NULL, Path, Target, Flags);
    Error = Result ? ERROR_SUCCESS : GetLastError();
    ok_(__FILE__, Line)(Error == Expected, "Error %lu, expected %lu\n", Error, Expected);
}
#define CheckClear(Path, Target, Flags, Expected) CheckClear_(__LINE__, Path, Target, Flags, Expected)

static VOID
CheckLog_(ULONG Line, PCWSTR Path, UINT64 Records, UINT64 Oldest)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;
    EVT_HANDLE Log;
    EVT_VARIANT Value;
    DWORD Used;

    Log = EvtOpenLog(NULL, Path, EvtOpenFilePath);
    ok_(__FILE__, Line)(Log != NULL, "EvtOpenLog failed, error %lu\n", GetLastError());
    if (Log == NULL)
        return;
    ok_(__FILE__, Line)(GetFileAttributesExW(Path, GetFileExInfoStandard, &Data), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(EvtGetLogInfo(Log, EvtLogNumberOfLogRecords, sizeof(Value), &Value, &Used), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Value.UInt64Val == Records, "%I64u records, expected %I64u\n", Value.UInt64Val, Records);
    ok_(__FILE__, Line)(EvtGetLogInfo(Log, EvtLogOldestRecordNumber, sizeof(Value), &Value, &Used), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Value.UInt64Val == Oldest, "Oldest %I64u, expected %I64u\n", Value.UInt64Val, Oldest);
    ok_(__FILE__, Line)(EvtGetLogInfo(Log, EvtLogFileSize, sizeof(Value), &Value, &Used), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Value.UInt64Val == Data.nFileSizeLow, "Size %I64u, expected %lu\n", Value.UInt64Val, Data.nFileSizeLow);
    ok_(__FILE__, Line)(EvtGetLogInfo(Log, EvtLogAttributes, sizeof(Value), &Value, &Used), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Value.UInt32Val == Data.dwFileAttributes, "Attributes %#lx\n", (ULONG)Value.UInt32Val);
    ok_(__FILE__, Line)(EvtGetLogInfo(Log, EvtLogFull, sizeof(Value), &Value, &Used), "Error %lu\n", GetLastError());
    ok_(__FILE__, Line)(!Value.BooleanVal, "The log is full\n");
    EvtClose(Log);
}
#define CheckLog(Path, Records, Oldest) CheckLog_(__LINE__, Path, Records, Oldest)

static VOID
CheckLogError_(ULONG Line, PCWSTR Path, DWORD Flags, DWORD Expected)
{
    EVT_HANDLE Log;

    SetLastError(0xdeadbeef);
    Log = EvtOpenLog(NULL, Path, Flags);
    ok_(__FILE__, Line)(Log == NULL && GetLastError() == Expected, "Got %p, error %lu, expected %lu\n", Log,
                        GetLastError(), Expected);
    if (Log != NULL)
        EvtClose(Log);
}
#define CheckLogError(Path, Flags, Expected) CheckLogError_(__LINE__, Path, Flags, Expected)

static VOID
CheckSameEvent(const EVENT_LIST *Left, ULONG LeftIndex, const EVENT_LIST *Right, ULONG RightIndex)
{
    ok(wcscmp(Left->Text[LeftIndex], Right->Text[RightIndex]) == 0, "Event %ls\nexpected %ls\n", Right->Text[RightIndex],
       Left->Text[LeftIndex]);
    ok(Left->Id[LeftIndex] == Right->Id[RightIndex], "Id %I64u, expected %I64u\n", Right->Id[RightIndex],
       Left->Id[LeftIndex]);
}

static VOID
TestExportErrors(VOID)
{
    CheckExport(NULL, NULL, Saved, EvtExportLogChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH, FALSE);
    CheckExport(NULL, MINE, Saved, EvtExportLogChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH, FALSE);
    CheckExport(L"Application", MINE, NULL, EvtExportLogChannelPath, ERROR_INVALID_PARAMETER, FALSE);
    CheckExport(L"Application", MINE, L"", EvtExportLogChannelPath, ERROR_INVALID_PARAMETER, FALSE);
    CheckExport(L"Application", MINE, Saved, 0, ERROR_INVALID_PARAMETER, FALSE);
    CheckExport(L"Application", MINE, Saved, 3, ERROR_INVALID_PARAMETER, FALSE);
    CheckExport(L"Application", MINE, Saved, 0x11, ERROR_INVALID_PARAMETER, FALSE);
    CheckExport(L"LntMissingLog", MINE, Saved, EvtExportLogChannelPath, ERROR_EVT_CHANNEL_NOT_FOUND, FALSE);
    CheckExport(L"Application", L"*[", Saved, EvtExportLogChannelPath, ERROR_EVT_INVALID_QUERY, FALSE);
    CheckExport(L"Application", MINE, L"C:\\LntMissing\\x.evtx", EvtExportLogChannelPath, ERROR_PATH_NOT_FOUND, FALSE);
    CheckExport(L"Application", MINE, L"C:\\a?b.evtx", EvtExportLogChannelPath, ERROR_INVALID_NAME, FALSE);
    CheckExport(L"Application", MINE, Directory, EvtExportLogChannelPath, ERROR_INVALID_PARAMETER, TRUE);
    CheckExport(L"Application", MINE, Directory, EvtExportLogChannelPath | EvtExportLogOverwrite, ERROR_INVALID_PARAMETER, TRUE);
    CheckExport(L"C:\\LntMissing.evtx", MINE, Saved, EvtExportLogFilePath, ERROR_FILE_NOT_FOUND, FALSE);
    CheckExport(LongJunk, MINE, Saved, EvtExportLogFilePath, ERROR_FILE_NOT_SUPPORTED, FALSE);
    CheckExport(L"LntMissingLog", MINE, Saved, EvtExportLogChannelPath | EvtExportLogTolerateQueryErrors, ERROR_SUCCESS, TRUE);
    ReadEvents(Saved, NULL, EvtQueryFilePath, &File);
    ok(File.Count == 0, "%lu events\n", File.Count);
    DeleteFileW(Saved);
}

static VOID
TestExport(VOID)
{
    WCHAR Query[1024], Prefixed[MAX_PATH + 8];
    ULONG i;

    ReadEvents(L"Application", MINE, EvtQueryChannelPath, &Live);
    ok(Live.Count == 2, "%lu events\n", Live.Count);
    CheckExport(L"Application", MINE, Saved, EvtExportLogChannelPath, ERROR_SUCCESS, TRUE);
    CheckExport(L"Application", MINE, Saved, EvtExportLogChannelPath, ERROR_FILE_EXISTS, TRUE);
    CheckExport(L"Application", L"*[", Saved, EvtExportLogChannelPath, ERROR_EVT_INVALID_QUERY, TRUE);
    CheckExport(L"Application", MINE, Saved, EvtExportLogChannelPath | EvtExportLogOverwrite, ERROR_SUCCESS, TRUE);
    CheckExport(Saved, NULL, Saved, EvtExportLogFilePath | EvtExportLogOverwrite, ERROR_SHARING_VIOLATION, TRUE);
    CheckLog(Saved, 2, 1);

    ReadEvents(Saved, NULL, EvtQueryFilePath, &File);
    ok(File.Count == 2, "%lu events\n", File.Count);
    for (i = 0; i < 2; i++)
    {
        CheckSameEvent(&Live, i, &File, i);
        ok(_wcsicmp(File.Path[i], Saved) == 0, "Path %ls\n", File.Path[i]);
        ok(wcscmp(Live.Path[i], L"Application") == 0, "Path %ls\n", Live.Path[i]);
    }
    ReadEvents(Saved, L"*", EvtQueryFilePath | EvtQueryReverseDirection, &File);
    ok(File.Count == 2, "%lu events\n", File.Count);
    CheckSameEvent(&Live, 0, &File, 1);
    CheckSameEvent(&Live, 1, &File, 0);
    ReadEvents(Saved, L"*[EventData[Data='two']]", EvtQueryFilePath, &File);
    ok(File.Count == 1, "%lu events\n", File.Count);
    CheckSameEvent(&Live, 1, &File, 0);
    ReadEvents(Saved, L"*[System[Channel='Application']]", EvtQueryFilePath, &File);
    ok(File.Count == 2, "%lu events\n", File.Count);

    swprintf(Query, ARRAYSIZE(Query), L"<QueryList><Query Id='0'><Select Path='FILE://%ls'>*</Select></Query></QueryList>", Saved);
    ReadEvents(NULL, Query, EvtQueryFilePath, &File);
    ok(File.Count == 2, "%lu events\n", File.Count);
    ReadEvents(NULL, Query, EvtQueryChannelPath, &File);
    ok(File.Count == 2, "%lu events\n", File.Count);
    CheckStatus(NULL, Query, EvtQueryChannelPath, Saved, ERROR_SUCCESS);
    swprintf(Query, ARRAYSIZE(Query), L"<QueryList><Query Id='0'><Select Path='%ls'>*</Select></Query></QueryList>", Saved);
    CheckQueryError(NULL, Query, EvtQueryFilePath, ERROR_EVT_INVALID_CHANNEL_PATH);
    swprintf(Query, ARRAYSIZE(Query), L"<QueryList><Query Id='0'><Select Path='Application'>%ls</Select>"
             L"<Select Path='file://%ls'>*</Select></Query></QueryList>", MINE, Saved);
    ReadEvents(NULL, Query, EvtQueryFilePath, &File);
    ok(File.Count == 4, "%lu events\n", File.Count);

    swprintf(Prefixed, ARRAYSIZE(Prefixed), L"file://%ls", Saved);
    CheckQueryError(Prefixed, L"*", EvtQueryFilePath, ERROR_INVALID_NAME);
    CheckQueryError(Prefixed, L"*", EvtQueryChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH);
    CheckQueryError(Saved, L"*", EvtQueryChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH);

    CheckExport(Saved, L"*[EventData[Data='two']]", Copy, EvtExportLogFilePath, ERROR_SUCCESS, TRUE);
    ReadEvents(Copy, L"*", EvtQueryFilePath, &File);
    ok(File.Count == 1, "%lu events\n", File.Count);
    CheckSameEvent(&Live, 1, &File, 0);
    CheckLog(Copy, 1, 1);
    DeleteFileW(Copy);

    CheckExport(L"Application", NOTHING, Copy, EvtExportLogChannelPath, ERROR_SUCCESS, TRUE);
    ReadEvents(Copy, L"*", EvtQueryFilePath, &File);
    ok(File.Count == 0, "%lu events\n", File.Count);
    CheckLog(Copy, 0, 0);
    DeleteFileW(Copy);
}

static VOID
TestRelativePath(VOID)
{
    WCHAR Old[MAX_PATH];

    GetCurrentDirectoryW(ARRAYSIZE(Old), Old);
    ok(SetCurrentDirectoryW(Directory), "SetCurrentDirectoryW failed, error %lu\n", GetLastError());
    CheckExport(L"Application", MINE, L"copy", EvtExportLogChannelPath, ERROR_SUCCESS, TRUE);
    CheckStatus(L"copy", NULL, EvtQueryFilePath, Copy, ERROR_SUCCESS);
    CheckStatus(L".\\copy", NULL, EvtQueryFilePath, Copy, ERROR_SUCCESS);
    CheckLog(L"copy", 2, 1);
    SetCurrentDirectoryW(Old);
    DeleteFileW(Copy);
}

static VOID
TestFileErrors(VOID)
{
    static const WCHAR Missing[] = L"C:\\LntMissing.evtx";
    static const WCHAR Marked[] = L"<QueryList><Query Id='0'><Select Path='file://C:\\LntMissing.evtx'>*</Select></Query></QueryList>";

    CheckQueryError(Missing, L"*", EvtQueryFilePath, ERROR_FILE_NOT_FOUND);
    CheckQueryError(NULL, Marked, EvtQueryFilePath, ERROR_FILE_NOT_FOUND);
    CheckQueryError(Junk, L"*", EvtQueryFilePath, ERROR_UNIDENTIFIED_ERROR);
    CheckQueryError(LongJunk, L"*", EvtQueryFilePath, ERROR_FILE_NOT_SUPPORTED);
    CheckQueryError(Directory, L"*", EvtQueryFilePath, ERROR_INVALID_PARAMETER);
    CheckQueryError(L"C:\\a?b.evtx", L"*", EvtQueryFilePath, ERROR_INVALID_NAME);
    CheckQueryError(L"", L"*", EvtQueryFilePath, ERROR_INVALID_PARAMETER);
    CheckQueryError(NULL, L"*", EvtQueryFilePath, ERROR_EVT_INVALID_CHANNEL_PATH);
    CheckQueryError(Saved, L"*", EvtQueryFilePath | EvtQueryChannelPath, ERROR_INVALID_PARAMETER);
    CheckQueryError(Saved, L"*", 0, ERROR_INVALID_PARAMETER);
    CheckStatus(Missing, L"*", EvtQueryFilePath | EvtQueryTolerateQueryErrors, Missing, ERROR_FILE_NOT_FOUND);
    CheckStatus(NULL, Marked, EvtQueryFilePath | EvtQueryTolerateQueryErrors, L"file://C:\\LntMissing.evtx", ERROR_FILE_NOT_FOUND);
    CheckStatus(LongJunk, L"*", EvtQueryFilePath | EvtQueryTolerateQueryErrors, LongJunk, ERROR_FILE_NOT_SUPPORTED);

    CheckLogError(Missing, EvtOpenFilePath, ERROR_FILE_NOT_FOUND);
    CheckLogError(Junk, EvtOpenFilePath, ERROR_UNIDENTIFIED_ERROR);
    CheckLogError(Saved, EvtOpenChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH);
    CheckLogError(NULL, EvtOpenFilePath, ERROR_INVALID_PARAMETER);
}

static VOID
TestClear(VOID)
{
    UINT64 LastId;

    CheckClear(NULL, NULL, 0, ERROR_INVALID_PARAMETER);
    CheckClear(L"", NULL, 0, ERROR_EVT_INVALID_CHANNEL_PATH);
    CheckClear(L"a\\b", NULL, 0, ERROR_EVT_INVALID_CHANNEL_PATH);
    CheckClear(Saved, NULL, 0, ERROR_EVT_INVALID_CHANNEL_PATH);
    CheckClear(L"LntMissingLog", NULL, 0, ERROR_EVT_CHANNEL_NOT_FOUND);
    CheckClear(L"Application", NULL, 1, ERROR_INVALID_PARAMETER);
    CheckClear(L"Application", L"", 0, ERROR_INVALID_PARAMETER);
    CheckClear(L"Application", Saved, 0, ERROR_FILE_EXISTS);
    CheckClear(L"Application", L"C:\\LntMissing\\x.evtx", 0, ERROR_PATH_NOT_FOUND);
    CheckClear(L"Application", L"C:\\Windows", 0, ERROR_ACCESS_DENIED);
    ReadEvents(L"Application", MINE, EvtQueryChannelPath, &Live);
    ok(Live.Count == 2, "%lu events\n", Live.Count);
    LastId = Live.Id[1];

    CheckClear(L"application", Backup, 0, ERROR_SUCCESS);
    ok(Exists(Backup), "No backup was written\n");
    ReadEvents(L"Application", MINE, EvtQueryChannelPath, &File);
    ok(File.Count == 0, "%lu events\n", File.Count);
    ReadEvents(Backup, MINE, EvtQueryFilePath, &File);
    ok(File.Count == 2, "%lu events\n", File.Count);
    CheckSameEvent(&Live, 0, &File, 0);
    CheckSameEvent(&Live, 1, &File, 1);

    Report(L"three");
    ReadEvents(L"Application", MINE, EvtQueryChannelPath, &Live);
    ok(Live.Count == 1, "%lu events\n", Live.Count);
    ok(Live.Id[0] > LastId, "Id %I64u after %I64u\n", Live.Id[0], LastId);
    CheckClear(L"Application", NULL, 0, ERROR_SUCCESS);
    ReadEvents(L"Application", MINE, EvtQueryChannelPath, &File);
    ok(File.Count == 0, "%lu events\n", File.Count);
}

START_TEST(LogFile)
{
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetLongPathNameW(Directory, Directory, ARRAYSIZE(Directory));
    wcscat(Directory, L"LiberNTLogFile\\");
    CreateDirectoryW(Directory, NULL);
    MakePath(Saved, L"saved.evtx");
    MakePath(Copy, L"copy");
    MakePath(Backup, L"backup.evtx");
    MakePath(Junk, L"junk.evtx");
    MakePath(LongJunk, L"longjunk.evtx");
    WriteJunk(Junk, 11);
    WriteJunk(LongJunk, 1024);
    ok(EvtClearLog(NULL, L"Application", NULL, 0), "EvtClearLog failed, error %lu\n", GetLastError());
    Report(L"one");
    Report(L"two");

    TestExportErrors();
    TestExport();
    TestRelativePath();
    TestFileErrors();
    TestClear();

    DeleteFileW(Saved);
    DeleteFileW(Backup);
    DeleteFileW(Junk);
    DeleteFileW(LongJunk);
    ok(RemoveDirectoryW(Directory), "RemoveDirectoryW failed, error %lu\n", GetLastError());
}
