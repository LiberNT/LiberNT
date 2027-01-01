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
#include <evtnotify.h>

#define NDEBUG
#include <libernt/debug.h>

#define FIRST_BATCH_SIZE 0x10000
#define MAX_BATCH_SIZE   0x7ffff

typedef struct _QUERY_SOURCE
{
    struct _QUERY_SOURCE *Next;
    PCWSTR Name;
    HANDLE Log;
    HANDLE Reopened;
    BOOL File;
    DWORD Base;
    INT64 LastId;
    DWORD NextRecord;
    BOOL Delivered;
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
    BOOL Watched;
    ULONGLONG Position;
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
ReadBatch(PQUERY_SOURCE Source, DWORD Flags, DWORD Record)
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
        if (ReadEventLogW(Source->Log, Flags, Record, Source->Data, Source->Size, &Bytes, &Needed))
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
ReadNextBatch(PEVENT_QUERY Query, PQUERY_SOURCE Source)
{
    DWORD Error, Oldest;

    Error = ReadBatch(Source, Query->ReadFlags, 0);
    /* The service waits for the next record even when it was cleared or overwritten before it was read */
    while (Error == ERROR_NO_MORE_ITEMS && Query->Watched && Source->NextRecord != 0)
    {
        if (!GetOldestEventLogRecord(Source->Log, &Oldest))
            return GetLastError();
        if (Oldest == 0 || (LONG)(Oldest - Source->NextRecord) <= 0)
            break;
        Error = ReadBatch(Source, EVENTLOG_SEEK_READ | EVENTLOG_FORWARDS_READ, Oldest);
        if (Error == ERROR_INVALID_PARAMETER)
            Error = ERROR_NO_MORE_ITEMS;
    }
    return Error;
}

static INT64
GetBookmarkId(const QUERY_SOURCE *Source, const EVENTLOGRECORD *Record)
{
    return (INT64)(DWORD)(Record->RecordNumber - Source->Base);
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
            Error = ReadNextBatch(Query, Source);
            if (Error != ERROR_SUCCESS)
                return Error;
        }
        ASSERT(Source->Offset < Source->Bytes);
        Record = (const EVENTLOGRECORD *)(Source->Data + Source->Offset);
        Remaining = Source->Bytes - Source->Offset;
        if (Remaining < sizeof(*Record) || Record->Length > Remaining)
            return ERROR_INVALID_DATA;
        Source->NextRecord = Record->RecordNumber + 1;
        Channel = GetSavedChannel(Record);
        Error = CreateEventDocument(Record, Channel != NULL ? Channel : Source->Name, &Document);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (MatchQueryRules(Query->Rules, Source->Name, Document))
            Source->Match = Record;
        else
        {
            Source->Offset += Record->Length;
            if (!Source->Delivered)
                Source->LastId = GetBookmarkId(Source, Record);
        }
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
PassMatch(PEVENT_QUERY Query, PQUERY_SOURCE Source)
{
    ASSERT((const BYTE *)Source->Match == Source->Data + Source->Offset);

    Source->LastId = GetBookmarkId(Source, Source->Match);
    Source->Delivered = TRUE;
    Source->Offset += Source->Match->Length;
    Source->Match = NULL;
    Query->Position++;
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

static DWORD
MarkMatch(const EVENT_QUERY *Query, const QUERY_SOURCE *Current, PBOOKMARK *Bookmark)
{
    const BOOL Backwards = (Query->ReadFlags & EVENTLOG_BACKWARDS_READ) != 0;
    const QUERY_SOURCE *Source;
    DWORD Error;
    INT64 Id;

    Error = CreateBookmark(Backwards, Bookmark);
    for (Source = Query->Sources; Error == ERROR_SUCCESS && Source != NULL; Source = Source->Next)
    {
        if (Source->Log == NULL)
            continue;
        if (Source->Match != NULL)
            Id = GetBookmarkId(Source, Source->Match);
        else
            Id = Source->LastId + (Backwards ? -1 : 1);
        Error = AddBookmarkEntry(*Bookmark, Source->Name, Id, Source == Current);
    }
    if (Error != ERROR_SUCCESS)
    {
        ReleaseBookmark(*Bookmark);
        *Bookmark = NULL;
    }
    return Error;
}

DWORD
ReadQueryEvent(
    _Inout_ PEVENT_QUERY Query,
    _Outptr_ EVENTLOGRECORD **Event,
    _Outptr_opt_ PBOOKMARK *Bookmark)
{
    PBOOKMARK Mark = NULL;
    PQUERY_SOURCE Source;
    DWORD Error;

    *Event = NULL;
    AcquireSRWLockExclusive(&Query->Lock);
    Error = SelectSource(Query, &Source);
    if (Error == ERROR_SUCCESS && Bookmark != NULL)
        Error = MarkMatch(Query, Source, &Mark);
    if (Error == ERROR_SUCCESS)
    {
        Error = CopyMatch(Source, Event);
        if (Error == ERROR_SUCCESS)
            PassMatch(Query, Source);
    }
    ReleaseSRWLockExclusive(&Query->Lock);
    if (Error != ERROR_SUCCESS)
    {
        ReleaseBookmark(Mark);
        Mark = NULL;
    }
    if (Bookmark != NULL)
        *Bookmark = Mark;
    ASSERT((*Event != NULL) == (Error == ERROR_SUCCESS));
    ASSERT((Mark != NULL) == (Error == ERROR_SUCCESS && Bookmark != NULL));
    return Error;
}

static DWORD
ReopenSource(PQUERY_SOURCE Source)
{
    PWSTR FullPath;
    DWORD Error;

    ASSERT(Source->Reopened == NULL);

    if (Source->Log == NULL)
        return ERROR_SUCCESS;
    if (!Source->File)
    {
        Source->Reopened = OpenEventLogW(NULL, Source->Name);
        return Source->Reopened != NULL ? ERROR_SUCCESS : GetLastError();
    }
    Error = OpenLogFile(Source->Name, &FullPath, NULL, &Source->Reopened);
    if (Error == ERROR_SUCCESS)
        HeapFree(GetProcessHeap(), 0, FullPath);
    return Error;
}

static DWORD
RewindQuery(PEVENT_QUERY Query)
{
    PQUERY_SOURCE Source;
    HANDLE Reopened, Unused;
    DWORD Error = ERROR_SUCCESS;

    for (Source = Query->Sources; Error == ERROR_SUCCESS && Source != NULL; Source = Source->Next)
        Error = ReopenSource(Source);
    for (Source = Query->Sources; Source != NULL; Source = Source->Next)
    {
        Reopened = Source->Reopened;
        Unused = Reopened;
        Source->Reopened = NULL;
        if (Error == ERROR_SUCCESS && Reopened != NULL)
        {
            Unused = Source->Log;
            Source->Log = Reopened;
            Source->Offset = 0;
            Source->Bytes = 0;
            Source->Match = NULL;
            Source->LastId = 0;
            Source->NextRecord = 0;
            Source->Delivered = FALSE;
        }
        if (Unused != NULL)
            CloseEventLog(Unused);
    }
    if (Error == ERROR_SUCCESS)
        Query->Position = 0;
    return Error;
}

static DWORD
SkipEvents(PEVENT_QUERY Query, ULONGLONG Count)
{
    PQUERY_SOURCE Source;
    DWORD Error;

    for (; Count != 0; Count--)
    {
        Error = SelectSource(Query, &Source);
        if (Error != ERROR_SUCCESS)
            return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Error;
        PassMatch(Query, Source);
    }
    return ERROR_SUCCESS;
}

static BOOL
IsMarked(const EVENT_QUERY *Query, const BOOKMARK *Bookmark, BOOL Current)
{
    const QUERY_SOURCE *Source;
    INT64 Id;

    for (Source = Query->Sources; Source != NULL; Source = Source->Next)
    {
        if (Source->Log != NULL && FindBookmarkEntry(Bookmark, Source->Name, Current, &Id))
            return TRUE;
    }
    return FALSE;
}

static DWORD
SkipToBookmark(PEVENT_QUERY Query, const BOOKMARK *Bookmark, PBOOL Exact)
{
    const BOOL Backwards = (Query->ReadFlags & EVENTLOG_BACKWARDS_READ) != 0;
    const BOOL Current = BookmarkHasCurrent(Bookmark);
    PQUERY_SOURCE Source;
    INT64 Marked, Id;
    DWORD Error;

    *Exact = FALSE;
    Error = RewindQuery(Query);
    if (Error != ERROR_SUCCESS || !IsMarked(Query, Bookmark, Current))
        return Error;
    for (;;)
    {
        Error = SelectSource(Query, &Source);
        if (Error != ERROR_SUCCESS)
            return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Error;
        if (FindBookmarkEntry(Bookmark, Source->Name, Current, &Marked))
        {
            Id = GetBookmarkId(Source, Source->Match);
            if (Backwards ? Id <= Marked : Id >= Marked)
            {
                *Exact = Current && Id == Marked;
                return ERROR_SUCCESS;
            }
        }
        PassMatch(Query, Source);
    }
}

static DWORD
SkipSource(PQUERY_SOURCE Source)
{
    const EVENTLOGRECORD *Record;
    DWORD Count, Oldest, Error;

    for (;;)
    {
        if (!GetNumberOfEventLogRecords(Source->Log, &Count) || !GetOldestEventLogRecord(Source->Log, &Oldest))
            return GetLastError();
        if (Count == 0)
            return ERROR_SUCCESS;
        Error = ReadBatch(Source, EVENTLOG_SEEK_READ | EVENTLOG_FORWARDS_READ, Oldest + Count - 1);
        /* The log was cleared after its size was read */
        if (Error == ERROR_INVALID_PARAMETER || Error == ERROR_NO_MORE_ITEMS)
            continue;
        if (Error != ERROR_SUCCESS)
            return Error;
        break;
    }
    while (Source->Offset < Source->Bytes)
    {
        Record = (const EVENTLOGRECORD *)(Source->Data + Source->Offset);
        if (Source->Bytes - Source->Offset < sizeof(*Record) || Record->Length < sizeof(*Record) ||
            Record->Length > Source->Bytes - Source->Offset)
            return ERROR_INVALID_DATA;
        Source->LastId = GetBookmarkId(Source, Record);
        Source->NextRecord = Record->RecordNumber + 1;
        Source->Offset += Record->Length;
    }
    ASSERT(Source->Offset == Source->Bytes);
    return ERROR_SUCCESS;
}

DWORD
SkipOldEvents(
    _Inout_ PEVENT_QUERY Query)
{
    PQUERY_SOURCE Source;
    DWORD Error = ERROR_SUCCESS;

    AcquireSRWLockExclusive(&Query->Lock);
    ASSERT(Query->Position == 0);
    for (Source = Query->Sources; Error == ERROR_SUCCESS && Source != NULL; Source = Source->Next)
    {
        if (Source->Log != NULL)
            Error = SkipSource(Source);
    }
    ReleaseSRWLockExclusive(&Query->Lock);
    return Error;
}

DWORD
SkipToEventAfter(
    _Inout_ PEVENT_QUERY Query,
    _In_ const BOOKMARK *Bookmark,
    _In_ BOOL Strict)
{
    BOOL Exact;
    DWORD Error;

    AcquireSRWLockExclusive(&Query->Lock);
    Error = SkipToBookmark(Query, Bookmark, &Exact);
    if (Error == ERROR_SUCCESS && Exact)
        Error = SkipEvents(Query, 1);
    ReleaseSRWLockExclusive(&Query->Lock);
    if (Error == ERROR_SUCCESS && Strict && !Exact)
        Error = ERROR_NOT_FOUND;
    return Error;
}

DWORD
WatchEventQuery(
    _Inout_ PEVENT_QUERY Query,
    _In_ HANDLE Event)
{
    const HANDLE Tagged = (HANDLE)((ULONG_PTR)Event | EVENTLOG_NOTIFY_KEEP);
    PQUERY_SOURCE Source;
    DWORD Error = ERROR_SUCCESS;

    AcquireSRWLockExclusive(&Query->Lock);
    for (Source = Query->Sources; Error == ERROR_SUCCESS && Source != NULL; Source = Source->Next)
    {
        ASSERT(!Source->File);
        if (Source->Log != NULL && !NotifyChangeEventLog(Source->Log, Tagged))
            Error = GetLastError();
    }
    Query->Watched = Error == ERROR_SUCCESS;
    ReleaseSRWLockExclusive(&Query->Lock);
    return Error;
}

DWORD
PeekQueryEvent(
    _Inout_ PEVENT_QUERY Query)
{
    PQUERY_SOURCE Source;
    DWORD Error;

    AcquireSRWLockExclusive(&Query->Lock);
    Error = SelectSource(Query, &Source);
    ReleaseSRWLockExclusive(&Query->Lock);
    return Error;
}

static DWORD
MoveQuery(PEVENT_QUERY Query, INT64 Offset, PBOOL Reached)
{
    const ULONGLONG Distance = Offset < 0 ? 0 - (ULONGLONG)Offset : (ULONGLONG)Offset;
    PQUERY_SOURCE Source;
    ULONGLONG Target;
    DWORD Error;

    if (Offset < 0)
    {
        *Reached = Distance <= Query->Position;
        Target = *Reached ? Query->Position - Distance : 0;
        Error = RewindQuery(Query);
        return Error == ERROR_SUCCESS ? SkipEvents(Query, Target) : Error;
    }
    Error = SkipEvents(Query, Distance);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = SelectSource(Query, &Source);
    *Reached = Error == ERROR_SUCCESS;
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Error;
}

DWORD
SeekEventQuery(
    _Inout_ PEVENT_QUERY Query,
    _In_ INT64 Offset,
    _In_opt_ const BOOKMARK *Bookmark,
    _In_ DWORD Origin,
    _In_ BOOL Strict)
{
    BOOL Found = TRUE, Reached = FALSE;
    DWORD Error = ERROR_SUCCESS;

    ASSERT((Bookmark != NULL) == (Origin == EvtSeekRelativeToBookmark));

    if ((Origin == EvtSeekRelativeToFirst && Offset < 0) || (Origin == EvtSeekRelativeToLast && Offset > 0))
        return ERROR_INVALID_PARAMETER;
    AcquireSRWLockExclusive(&Query->Lock);
    if (Origin == EvtSeekRelativeToFirst)
        Error = RewindQuery(Query);
    else if (Origin == EvtSeekRelativeToLast)
    {
        Error = SkipEvents(Query, MAXULONGLONG);
        Offset = Offset == _I64_MIN ? Offset : Offset - 1;
    }
    else if (Origin == EvtSeekRelativeToBookmark)
        Error = SkipToBookmark(Query, Bookmark, &Found);
    if (Error == ERROR_SUCCESS)
        Error = MoveQuery(Query, Offset, &Reached);
    ReleaseSRWLockExclusive(&Query->Lock);
    if (Error == ERROR_SUCCESS && Strict && (!Found || !Reached))
        Error = ERROR_NOT_FOUND;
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
