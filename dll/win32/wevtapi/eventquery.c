/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the events a query selects from all of its channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "wevtapi_private.h"
#include "logfile.h"

#define NDEBUG
#include <libernt/debug.h>

#define FIRST_BATCH_SIZE 0x10000
#define MAX_BATCH_SIZE   0x7ffff

typedef struct _QUERY_SOURCE
{
    struct _QUERY_SOURCE *Next;
    PCWSTR Name;
    HANDLE Log;
    BOOL File;
    DWORD Base;
    DWORD Status;
    PBYTE Data;
    DWORD Size;
    DWORD Bytes;
    DWORD Offset;
    const EVENTLOGRECORD *Match;
} QUERY_SOURCE, *PQUERY_SOURCE;

struct _EVENT_QUERY
{
    SRWLOCK Lock;
    PQUERY_RULE Rules;
    PQUERY_SOURCE Sources;
    DWORD ReadFlags;
};

const struct channel_path *
FindChannel(
    _In_opt_ const struct channel_path *Channels,
    _In_ PCWSTR Name)
{
    while (Channels != NULL && _wcsicmp(Channels->name, Name) != 0)
        Channels = Channels->next;
    return Channels;
}

static DWORD
OpenRuleFile(PQUERY_RULE Rule, PHANDLE Log)
{
    PWSTR FullPath;
    DWORD Error;

    Error = OpenLogFile(Rule->Channel + Rule->PathOffset, &FullPath, NULL, Log);
    if (Error != ERROR_SUCCESS)
        return Error;
    HeapFree(GetProcessHeap(), 0, Rule->Channel);
    Rule->Channel = FullPath;
    Rule->PathOffset = 0;
    return ERROR_SUCCESS;
}

static DWORD
OpenRuleChannel(PQUERY_RULE Rule, const struct channel_path *Channels, PCWSTR *Name, PHANDLE Log)
{
    const struct channel_path *Channel;
    DWORD Error = validate_channel_path(Rule->Channel);

    if (Error != ERROR_SUCCESS)
        return Error;
    Channel = FindChannel(Channels, Rule->Channel);
    if (Channel == NULL)
        return ERROR_EVT_CHANNEL_NOT_FOUND;
    *Name = Channel->name;
    *Log = OpenEventLogW(NULL, Channel->name);
    return *Log != NULL ? ERROR_SUCCESS : GetLastError();
}

static DWORD
GetFileBase(HANDLE Log, PDWORD Base)
{
    DWORD Oldest;

    if (!GetOldestEventLogRecord(Log, &Oldest))
        return GetLastError();
    *Base = Oldest != 0 ? Oldest - 1 : 0;
    return ERROR_SUCCESS;
}

static DWORD
AddSource(PEVENT_QUERY Query, const struct channel_path *Channels, PQUERY_RULE Rule, BOOL Tolerate)
{
    PQUERY_SOURCE *Link, Source;
    PCWSTR Name = NULL;
    HANDLE Log = NULL;
    INT Order = 1;
    DWORD Error, Base = 0;

    Error = Rule->File ? OpenRuleFile(Rule, &Log) : OpenRuleChannel(Rule, Channels, &Name, &Log);
    ASSERT((Log != NULL) == (Error == ERROR_SUCCESS));
    if (Error == ERROR_SUCCESS && Rule->File)
    {
        Error = GetFileBase(Log, &Base);
        if (Error != ERROR_SUCCESS)
        {
            CloseEventLog(Log);
            Log = NULL;
        }
    }
    if (Error != ERROR_SUCCESS && (!Tolerate || Error == ERROR_OUTOFMEMORY))
        return Error;
    if (Name == NULL)
        Name = Rule->Channel;

    for (Link = &Query->Sources; *Link != NULL; Link = &(*Link)->Next)
    {
        Order = _wcsicmp((*Link)->Name, Name);
        if (Order >= 0)
            break;
    }
    if (*Link != NULL && Order == 0)
    {
        if (Log != NULL)
            CloseEventLog(Log);
        if ((*Link)->Status == ERROR_SUCCESS)
            (*Link)->Status = Rule->Status;
        return ERROR_SUCCESS;
    }

    Source = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Source));
    if (Source == NULL)
    {
        if (Log != NULL)
            CloseEventLog(Log);
        return ERROR_OUTOFMEMORY;
    }
    Source->Name = Name;
    Source->Log = Log;
    Source->File = Rule->File;
    Source->Base = Base;
    Source->Status = Error != ERROR_SUCCESS ? Error : Rule->Status;
    Source->Next = *Link;
    *Link = Source;
    return ERROR_SUCCESS;
}

DWORD
OpenEventQuery(
    _In_opt_ const struct channel_path *Channels,
    _In_opt_ PCWSTR Path,
    _In_opt_ PCWSTR Text,
    _In_ DWORD Flags,
    _Outptr_ PEVENT_QUERY *Query)
{
    const BOOL Tolerate = (Flags & EvtQueryTolerateQueryErrors) != 0;
    PQUERY_RULE Rule;
    PEVENT_QUERY New;
    DWORD Error;

    *Query = NULL;
    New = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*New));
    if (New == NULL)
        return ERROR_OUTOFMEMORY;
    InitializeSRWLock(&New->Lock);
    New->ReadFlags = EVENTLOG_SEQUENTIAL_READ;
    New->ReadFlags |= (Flags & EvtQueryReverseDirection) ? EVENTLOG_BACKWARDS_READ : EVENTLOG_FORWARDS_READ;
    Error = ParseQueryRules(Path, Text, (Flags & EvtQueryFilePath) != 0, Tolerate, &New->Rules);
    for (Rule = New->Rules; Error == ERROR_SUCCESS && Rule != NULL; Rule = Rule->Next)
        Error = AddSource(New, Channels, Rule, Tolerate);
    if (Error != ERROR_SUCCESS)
    {
        CloseEventQuery(New);
        return Error;
    }
    ASSERT(New->Sources != NULL);
    *Query = New;
    return ERROR_SUCCESS;
}

VOID
CloseEventQuery(
    _In_opt_ PEVENT_QUERY Query)
{
    PQUERY_SOURCE Source;

    if (Query == NULL)
        return;
    while ((Source = Query->Sources) != NULL)
    {
        Query->Sources = Source->Next;
        if (Source->Log != NULL)
            CloseEventLog(Source->Log);
        if (Source->Data != NULL)
            HeapFree(GetProcessHeap(), 0, Source->Data);
        HeapFree(GetProcessHeap(), 0, Source);
    }
    FreeQueryRules(Query->Rules);
    HeapFree(GetProcessHeap(), 0, Query);
}

static DWORD
ReadBatch(PEVENT_QUERY Query, PQUERY_SOURCE Source)
{
    DWORD Size = Source->Size != 0 ? Source->Size : FIRST_BATCH_SIZE;
    DWORD Error, Bytes, Needed;
    PBYTE Data;

    ASSERT(Source->Offset == Source->Bytes);

    for (;;)
    {
        if (Size != Source->Size)
        {
            Data = HeapAlloc(GetProcessHeap(), 0, Size);
            if (Data == NULL)
                return ERROR_OUTOFMEMORY;
            if (Source->Data != NULL)
                HeapFree(GetProcessHeap(), 0, Source->Data);
            Source->Data = Data;
            Source->Size = Size;
        }
        if (ReadEventLogW(Source->Log, Query->ReadFlags, 0, Source->Data, Source->Size, &Bytes, &Needed))
            break;
        Error = GetLastError();
        if (Error == ERROR_HANDLE_EOF)
            return ERROR_NO_MORE_ITEMS;
        if (Error != ERROR_INSUFFICIENT_BUFFER || Needed <= Size || Needed > MAX_BATCH_SIZE)
            return Error;
        Size = Needed;
    }
    if (Bytes == 0)
        return ERROR_NO_MORE_ITEMS;
    if (Bytes > Source->Size)
        return ERROR_INVALID_DATA;
    Source->Offset = 0;
    Source->Bytes = Bytes;
    return ERROR_SUCCESS;
}

static DWORD
FindMatch(PEVENT_QUERY Query, PQUERY_SOURCE Source)
{
    const EVENTLOGRECORD *Record;
    PEVENT_DOCUMENT Document;
    PCWSTR Channel;
    DWORD Error, Remaining;

    while (Source->Match == NULL)
    {
        if (Source->Offset == Source->Bytes)
        {
            Error = ReadBatch(Query, Source);
            if (Error != ERROR_SUCCESS)
                return Error;
        }
        ASSERT(Source->Offset < Source->Bytes);
        Record = (const EVENTLOGRECORD *)(Source->Data + Source->Offset);
        Remaining = Source->Bytes - Source->Offset;
        if (Remaining < sizeof(*Record) || Record->Length > Remaining)
            return ERROR_INVALID_DATA;
        Channel = GetSavedChannel(Record);
        Error = CreateEventDocument(Record, Channel != NULL ? Channel : Source->Name, &Document);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (MatchQueryRules(Query->Rules, Source->Name, Document))
            Source->Match = Record;
        else
            Source->Offset += Record->Length;
        FreeEventDocument(Document);
    }
    return ERROR_SUCCESS;
}

static DWORD
SelectSource(PEVENT_QUERY Query, PQUERY_SOURCE *Selected)
{
    const BOOL Backwards = (Query->ReadFlags & EVENTLOG_BACKWARDS_READ) != 0;
    PQUERY_SOURCE Source, Best = NULL;
    DWORD Error;

    *Selected = NULL;
    for (Source = Query->Sources; Source != NULL; Source = Source->Next)
    {
        if (Source->Log == NULL)
            continue;
        Error = FindMatch(Query, Source);
        if (Error == ERROR_NO_MORE_ITEMS)
            continue;
        if (Error != ERROR_SUCCESS)
            return Error;
        ASSERT(Source->Match != NULL);
        /* FIXME: events of one second keep the order of their channels, the records have no finer time */
        if (Best == NULL ||
            (Backwards ? Source->Match->TimeGenerated > Best->Match->TimeGenerated
                       : Source->Match->TimeGenerated < Best->Match->TimeGenerated))
            Best = Source;
    }
    *Selected = Best;
    return Best != NULL ? ERROR_SUCCESS : ERROR_NO_MORE_ITEMS;
}

static VOID
PassMatch(PQUERY_SOURCE Source)
{
    ASSERT((const BYTE *)Source->Match == Source->Data + Source->Offset);

    Source->Offset += Source->Match->Length;
    Source->Match = NULL;
}

static DWORD
CopyMatch(const QUERY_SOURCE *Source, EVENTLOGRECORD **Event)
{
    const DWORD Length = Source->Match->Length;
    const SIZE_T NameSize = (wcslen(Source->Name) + 1) * sizeof(WCHAR);

    *Event = HeapAlloc(GetProcessHeap(), 0, Length + NameSize);
    if (*Event == NULL)
        return ERROR_OUTOFMEMORY;
    CopyMemory(*Event, Source->Match, Length);
    CopyMemory((PBYTE)*Event + Length, Source->Name, NameSize);
    return ERROR_SUCCESS;
}

DWORD
ReadQueryEvent(
    _Inout_ PEVENT_QUERY Query,
    _Outptr_ EVENTLOGRECORD **Event)
{
    PQUERY_SOURCE Source;
    DWORD Error;

    *Event = NULL;
    AcquireSRWLockExclusive(&Query->Lock);
    Error = SelectSource(Query, &Source);
    if (Error == ERROR_SUCCESS)
    {
        Error = CopyMatch(Source, Event);
        if (Error == ERROR_SUCCESS)
            PassMatch(Source);
    }
    ReleaseSRWLockExclusive(&Query->Lock);
    ASSERT((*Event != NULL) == (Error == ERROR_SUCCESS));
    return Error;
}

DWORD
GetEventQueryProperty(
    _In_ const EVENT_QUERY *Query,
    _In_ EVT_QUERY_PROPERTY_ID Id,
    _In_ DWORD Size,
    _Out_writes_bytes_opt_(Size) PEVT_VARIANT Buffer,
    _Out_ PDWORD Used)
{
    const SIZE_T Element = Id == EvtQueryNames ? sizeof(PWSTR) : sizeof(UINT32);
    const QUERY_SOURCE *Source;
    SIZE_T Length, Required = sizeof(*Buffer);
    DWORD Count = 0;
    PWSTR Name;

    ASSERT(Id < EvtQueryPropertyIdEND);

    for (Source = Query->Sources; Source != NULL; Source = Source->Next, Count++)
        Required += Element + (Id == EvtQueryNames ? (wcslen(Source->Name) + 1) * sizeof(WCHAR) : 0);
    if (Required > MAXDWORD)
        return ERROR_ARITHMETIC_OVERFLOW;
    *Used = (DWORD)Required;
    if (Size < Required)
        return ERROR_INSUFFICIENT_BUFFER;

    Buffer->Count = Count;
    Buffer->Type = (Id == EvtQueryNames ? EvtVarTypeString : EvtVarTypeUInt32) | EVT_VARIANT_TYPE_ARRAY;
    Buffer->StringArr = (PWSTR *)(Buffer + 1);
    Name = (PWSTR)(Buffer->StringArr + Count);
    for (Source = Query->Sources, Count = 0; Source != NULL; Source = Source->Next, Count++)
    {
        if (Id == EvtQueryStatuses)
        {
            Buffer->UInt32Arr[Count] = Source->Status;
            continue;
        }
        Length = wcslen(Source->Name) + 1;
        CopyMemory(Name, Source->Name, Length * sizeof(WCHAR));
        Buffer->StringArr[Count] = Name;
        Name += Length;
    }
    ASSERT(Count == Buffer->Count);
    return ERROR_SUCCESS;
}
