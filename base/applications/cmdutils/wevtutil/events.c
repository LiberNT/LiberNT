/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List, query, export and archive events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wevtutil.h"
#include <sddl.h>

enum
{
    FormatXml,
    FormatText,
    FormatRenderedXml
};

typedef struct _EVENT_SOURCE
{
    PCWSTR Path;
    PCWSTR Query;
    PWSTR File;
    DWORD Flags;
} EVENT_SOURCE, *PEVENT_SOURCE;

typedef struct _EVENT_VIEW
{
    EVT_HANDLE Session;
    EVT_HANDLE Context;
    EVT_HANDLE Publisher;
    PWSTR PublisherName;
    LCID Locale;
    ULONG Format;
    ULONG Index;
} EVENT_VIEW, *PEVENT_VIEW;

static DWORD
ReadWholeFile(PCWSTR Path, PBYTE *Data, PDWORD Length)
{
    HANDLE File;
    DWORD Size, Error = ERROR_SUCCESS;

    *Data = NULL;
    *Length = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    Size = GetFileSize(File, NULL);
    if (Size >= 0x4000000)
        Error = ERROR_FILE_TOO_LARGE;
    else
    {
        *Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + 2 * sizeof(WCHAR));
        if (*Data == NULL)
            Error = ERROR_OUTOFMEMORY;
        else if (!ReadFile(File, *Data, Size, Length, NULL))
            Error = GetLastError();
    }
    CloseHandle(File);
    if (Error != ERROR_SUCCESS && *Data != NULL)
        HeapFree(GetProcessHeap(), 0, *Data);
    return Error;
}

static DWORD
ReadTextFile(PCWSTR Path, PWSTR *Text)
{
    DWORD Length, Error;
    PBYTE Data;
    PCSTR Start;
    int Count;

    *Text = NULL;
    Error = ReadWholeFile(Path, &Data, &Length);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Length >= sizeof(WCHAR) && Data[0] == 0xFF && Data[1] == 0xFE)
    {
        MoveMemory(Data, Data + sizeof(WCHAR), Length);
        *Text = (PWSTR)Data;
        return ERROR_SUCCESS;
    }
    Start = (PCSTR)Data;
    if (Length >= 3 && Data[0] == 0xEF && Data[1] == 0xBB && Data[2] == 0xBF)
        Start += 3;
    Count = MultiByteToWideChar(CP_UTF8, 0, Start, -1, NULL, 0);
    *Text = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(WCHAR));
    if (*Text != NULL)
        MultiByteToWideChar(CP_UTF8, 0, Start, -1, *Text, Count);
    HeapFree(GetProcessHeap(), 0, Data);
    return *Text != NULL ? ERROR_SUCCESS : ERROR_OUTOFMEMORY;
}

static DWORD
WriteTextFile(PCWSTR Path, PCWSTR Text)
{
    const int Size = WideCharToMultiByte(CP_UTF8, 0, Text, -1, NULL, 0, NULL, NULL);
    DWORD Written, Error = ERROR_SUCCESS;
    HANDLE File;
    PSTR Data;

    Data = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Data == NULL)
        return ERROR_OUTOFMEMORY;
    WideCharToMultiByte(CP_UTF8, 0, Text, -1, Data, Size, NULL, NULL);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        Error = GetLastError();
    else
    {
        if (!WriteFile(File, Data, Size - 1, &Written, NULL))
            Error = GetLastError();
        CloseHandle(File);
    }
    HeapFree(GetProcessHeap(), 0, Data);
    return Error;
}

static DWORD
GetSource(const COMMAND_LINE *Line, PEVENT_SOURCE Source)
{
    BOOL File, Structured;
    DWORD Error;

    GetBooleanOption(Line, OptionLogFile, &File);
    GetBooleanOption(Line, OptionStructuredQuery, &Structured);
    Source->File = NULL;
    Source->Path = Line->Arguments[0];
    Source->Query = Line->Values[OptionQuery];
    Source->Flags = File ? EvtQueryFilePath : EvtQueryChannelPath;
    if (File && Structured)
    {
        ReportResource(IDS_OPTION_CONFLICT, L"structuredquery", L"logfile");
        ReportSystem(ERROR_INVALID_PARAMETER);
        return ERROR_INVALID_PARAMETER;
    }
    if (!Structured)
        return ERROR_SUCCESS;
    Error = ReadTextFile(Source->Path, &Source->File);
    if (Error != ERROR_SUCCESS)
        return Report(Error, IDS_READ_FILE, Source->Path);
    Source->Path = NULL;
    Source->Query = Source->File;
    return ERROR_SUCCESS;
}

static VOID
FreeSource(PEVENT_SOURCE Source)
{
    if (Source->File != NULL)
        HeapFree(GetProcessHeap(), 0, Source->File);
}

static DWORD
Render(EVT_HANDLE Context, EVT_HANDLE Object, DWORD Flags, PVOID *Data)
{
    DWORD Used = 0, Count, Error;

    *Data = NULL;
    if (EvtRender(Context, Object, Flags, 0, NULL, &Used, &Count))
        return ERROR_INVALID_DATA;
    Error = GetLastError();
    if (Error != ERROR_INSUFFICIENT_BUFFER)
        return Error;
    *Data = HeapAlloc(GetProcessHeap(), 0, Used);
    if (*Data == NULL)
        return ERROR_OUTOFMEMORY;
    if (EvtRender(Context, Object, Flags, Used, *Data, &Used, &Count))
        return ERROR_SUCCESS;
    Error = GetLastError();
    HeapFree(GetProcessHeap(), 0, *Data);
    *Data = NULL;
    return Error;
}

static PWSTR
FormatEvent(PEVENT_VIEW View, EVT_HANDLE Event, DWORD Flags)
{
    DWORD Used = 0;
    PWSTR Text;

    if (EvtFormatMessage(View->Publisher, Event, 0, 0, NULL, Flags, 0, NULL, &Used) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Used + 2) * sizeof(WCHAR));
    if (Text == NULL)
        return NULL;
    if (EvtFormatMessage(View->Publisher, Event, 0, 0, NULL, Flags, Used, Text, &Used))
        return Text;
    HeapFree(GetProcessHeap(), 0, Text);
    return NULL;
}

static VOID
PrintName(PEVENT_VIEW View, EVT_HANDLE Event, PCWSTR Label, DWORD Flags)
{
    PWSTR Text = FormatEvent(View, Event, Flags), Part;

    if (Text == NULL)
    {
        Print(L"  %ls: N/A\r\n", Label);
        return;
    }
    Print(L"  %ls: ", Label);
    if (Flags != EvtFormatMessageKeyword)
        Print(L"%ls", Text);
    else
    {
        for (Part = Text; *Part != UNICODE_NULL; Part += wcslen(Part) + 1)
            Print(L"%ls,", Part);
    }
    Print(L"\r\n");
    HeapFree(GetProcessHeap(), 0, Text);
}

static VOID
PrintUser(const EVT_VARIANT *Value)
{
    WCHAR Name[256], Domain[256];
    DWORD NameLength = ARRAYSIZE(Name), DomainLength = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    PWSTR Sid;

    if (Value->Type != EvtVarTypeSid || !ConvertSidToStringSidW(Value->SidVal, &Sid))
    {
        Print(L"  User: N/A\r\n  User Name: N/A\r\n");
        return;
    }
    Print(L"  User: %ls\r\n", Sid);
    LocalFree(Sid);
    if (LookupAccountSidW(NULL, Value->SidVal, Name, &NameLength, Domain, &DomainLength, &Use))
        Print(L"  User Name: %ls\\%ls\r\n", Domain, Name);
    else
        Print(L"  User Name: N/A\r\n");
}

static PCWSTR
GetText(const EVT_VARIANT *Value)
{
    return Value->Type == EvtVarTypeString && Value->StringVal != NULL ? Value->StringVal : L"";
}

static VOID
PrintEvent(PEVENT_VIEW View, EVT_HANDLE Event, const EVT_VARIANT *Values)
{
    const EVT_VARIANT *Created = &Values[EvtSystemTimeCreated];
    ULARGE_INTEGER Time;
    SYSTEMTIME System;
    FILETIME File;
    PWSTR Text;

    Print(L"Event[%lu]\r\n", View->Index);
    Print(L"  Log Name: %ls\r\n", GetText(&Values[EvtSystemChannel]));
    Print(L"  Source: %ls\r\n", GetText(&Values[EvtSystemProviderName]));
    Time.QuadPart = Created->Type == EvtVarTypeFileTime ? Created->FileTimeVal : 0;
    File.dwLowDateTime = Time.LowPart;
    File.dwHighDateTime = Time.HighPart;
    if (FileTimeToSystemTime(&File, &System) && SystemTimeToTzSpecificLocalTime(NULL, &System, &System))
        Print(L"  Date: %04u-%02u-%02uT%02u:%02u:%02u.%03u0000Z\r\n", System.wYear, System.wMonth, System.wDay,
              System.wHour, System.wMinute, System.wSecond, System.wMilliseconds);
    Print(L"  Event ID: %u\r\n", Values[EvtSystemEventID].UInt16Val);
    PrintName(View, Event, L"Task", EvtFormatMessageTask);
    PrintName(View, Event, L"Level", EvtFormatMessageLevel);
    PrintName(View, Event, L"Opcode", EvtFormatMessageOpcode);
    PrintName(View, Event, L"Keyword", EvtFormatMessageKeyword);
    PrintUser(&Values[EvtSystemUserID]);
    Print(L"  Computer: %ls\r\n", GetText(&Values[EvtSystemComputer]));
    Text = FormatEvent(View, Event, EvtFormatMessageEvent);
    Print(L"  Description: \r\n%ls\r\n\r\n", Text != NULL ? Text : L"N/A");
    if (Text != NULL)
        HeapFree(GetProcessHeap(), 0, Text);
}

static VOID
OpenEventPublisher(PEVENT_VIEW View, PCWSTR Name)
{
    if (View->PublisherName != NULL && wcscmp(View->PublisherName, Name) == 0)
        return;
    if (View->Publisher != NULL)
        EvtClose(View->Publisher);
    free(View->PublisherName);
    View->PublisherName = _wcsdup(Name);
    View->Publisher = EvtOpenPublisherMetadata(View->Session, Name, NULL, View->Locale, 0);
}

static DWORD
ShowEvent(PEVENT_VIEW View, EVT_HANDLE Event)
{
    PVOID Data;
    PWSTR Text;
    DWORD Error;

    if (View->Format == FormatXml)
    {
        Error = Render(NULL, Event, EvtRenderEventXml, &Data);
        if (Error == ERROR_SUCCESS)
        {
            Write(Data, wcslen(Data));
            HeapFree(GetProcessHeap(), 0, Data);
        }
        return Error;
    }
    Error = Render(View->Context, Event, EvtRenderEventValues, &Data);
    if (Error != ERROR_SUCCESS)
        return Error;
    OpenEventPublisher(View, GetText((const EVT_VARIANT *)Data + EvtSystemProviderName));
    if (View->Format == FormatText)
        PrintEvent(View, Event, Data);
    else
    {
        Text = FormatEvent(View, Event, EvtFormatMessageXml);
        if (Text == NULL)
            Error = GetLastError();
        else
        {
            Write(Text, wcslen(Text));
            HeapFree(GetProcessHeap(), 0, Text);
        }
    }
    HeapFree(GetProcessHeap(), 0, Data);
    return Error;
}

static DWORD
SeekToBookmark(EVT_HANDLE Query, PCWSTR Path)
{
    EVT_HANDLE Bookmark;
    PWSTR Text;
    DWORD Error;

    Error = ReadTextFile(Path, &Text);
    if (Error != ERROR_SUCCESS)
        return Report(Error, IDS_READ_FILE, Path);
    Bookmark = EvtCreateBookmark(Text);
    HeapFree(GetProcessHeap(), 0, Text);
    if (Bookmark == NULL || !EvtSeek(Query, 1, Bookmark, 0, EvtSeekRelativeToBookmark))
        Error = GetLastError();
    if (Bookmark != NULL)
        EvtClose(Bookmark);
    return Error == ERROR_SUCCESS ? ERROR_SUCCESS : Report(Error, IDS_SEEK_BOOKMARK, NULL);
}

static DWORD
SaveBookmark(EVT_HANDLE Bookmark, PCWSTR Path)
{
    PVOID Text;
    DWORD Error;

    Error = Render(NULL, Bookmark, EvtRenderBookmark, &Text);
    if (Error == ERROR_SUCCESS)
    {
        Error = WriteTextFile(Path, Text);
        HeapFree(GetProcessHeap(), 0, Text);
    }
    return Error == ERROR_SUCCESS ? ERROR_SUCCESS : Report(Error, IDS_WRITE_FILE, Path);
}

static DWORD
ShowEvents(PEVENT_VIEW View, EVT_HANDLE Query, EVT_HANDLE Bookmark, ULONGLONG Count)
{
    DWORD Error = ERROR_SUCCESS, Returned;
    EVT_HANDLE Event;

    for (View->Index = 0; Error == ERROR_SUCCESS && View->Index < Count; View->Index++)
    {
        if (!EvtNext(Query, 1, &Event, INFINITE, 0, &Returned))
        {
            Error = GetLastError();
            break;
        }
        Error = ShowEvent(View, Event);
        if (Error == ERROR_SUCCESS && Bookmark != NULL && !EvtUpdateBookmark(Bookmark, Event))
            Error = GetLastError();
        EvtClose(Event);
    }
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Error;
}

static DWORD
ShowQuery(const COMMAND_LINE *Line, PEVENT_VIEW View, const EVENT_SOURCE *Source, ULONGLONG Count)
{
    const PCWSTR Element = View->Format != FormatText ? Line->Values[OptionElement] : NULL;
    EVT_HANDLE Query, Bookmark = NULL;
    BOOL Reverse;
    DWORD Error = ERROR_SUCCESS;

    GetBooleanOption(Line, OptionReverse, &Reverse);
    Query = EvtQuery(View->Session, Source->Path, Source->Query,
                     Source->Flags | (Reverse ? EvtQueryReverseDirection : EvtQueryForwardDirection));
    if (Query == NULL)
        return ReportQuery(GetLastError());
    if (Line->Values[OptionBookmark] != NULL)
        Error = SeekToBookmark(Query, Line->Values[OptionBookmark]);
    if (Error == ERROR_SUCCESS)
    {
        if (Line->Values[OptionSaveBookmark] != NULL)
            Bookmark = EvtCreateBookmark(NULL);
        if (Element != NULL)
            Print(L"<%ls>\r\n", Element);
        Error = ShowEvents(View, Query, Bookmark, Count);
        if (Error != ERROR_SUCCESS)
            Report(Error, IDS_READ_EVENT, NULL);
        else if (Element != NULL)
            Print(L"</%ls>\r\n", Element);
        if (Error == ERROR_SUCCESS && Bookmark != NULL && View->Index != 0)
            Error = SaveBookmark(Bookmark, Line->Values[OptionSaveBookmark]);
        if (Bookmark != NULL)
            EvtClose(Bookmark);
    }
    EvtClose(Query);
    return Error;
}

DWORD
QueryEvents(const COMMAND_LINE *Line)
{
    static const PCWSTR Formats[] = { L"XML", L"Text", L"RenderedXml" };
    EVENT_VIEW View = { Line->Session };
    ULONGLONG Count = MAXULONGLONG;
    EVENT_SOURCE Source;
    DWORD Error;

    Error = GetFormatOption(Line, Formats, ARRAYSIZE(Formats), &View.Format);
    if (Error == ERROR_SUCCESS)
        Error = GetLocaleOption(Line, &View.Locale);
    if (Error == ERROR_SUCCESS && Line->Values[OptionCount] != NULL)
    {
        Error = GetNumberOption(Line, OptionCount, L"count", &Count);
        if (Error == ERROR_SUCCESS && (LONGLONG)Count <= 0)
            Error = Report(ERROR_INVALID_PARAMETER, IDS_PROPERTY_VALUE, L"count");
    }
    if (Error == ERROR_SUCCESS)
        Error = GetSource(Line, &Source);
    if (Error != ERROR_SUCCESS)
        return Error;
    View.Context = EvtCreateRenderContext(0, NULL, EvtRenderContextSystem);
    if (View.Context != NULL)
        Error = ShowQuery(Line, &View, &Source, Count);
    else
        Error = Report(GetLastError(), IDS_OPEN_QUERY, NULL);
    if (View.Context != NULL)
        EvtClose(View.Context);
    if (View.Publisher != NULL)
        EvtClose(View.Publisher);
    free(View.PublisherName);
    FreeSource(&Source);
    return Error;
}

DWORD
ExportLog(const COMMAND_LINE *Line)
{
    EVENT_SOURCE Source;
    BOOL Overwrite;
    DWORD Error, Flags;

    Error = GetSource(Line, &Source);
    if (Error != ERROR_SUCCESS)
        return Error;
    GetBooleanOption(Line, OptionOverwrite, &Overwrite);
    Flags = Source.Flags == EvtQueryFilePath ? EvtExportLogFilePath : EvtExportLogChannelPath;
    if (Overwrite)
        Flags |= EvtExportLogOverwrite;
    if (!EvtExportLog(Line->Session, Source.Path, Source.Query, Line->Arguments[1], Flags))
        Error = Report(GetLastError(), IDS_EXPORT_LOG, Line->Arguments[0]);
    FreeSource(&Source);
    return Error;
}

DWORD
ArchiveLog(const COMMAND_LINE *Line)
{
    LCID Locale;
    DWORD Error = GetLocaleOption(Line, &Locale);

    if (Error == ERROR_SUCCESS && !EvtArchiveExportedLog(Line->Session, Line->Arguments[0], Locale, 0))
        Error = Report(GetLastError(), IDS_ARCHIVE_LOG, Line->Arguments[0]);
    return Error;
}
