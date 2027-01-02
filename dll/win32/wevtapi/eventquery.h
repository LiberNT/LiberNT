/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the events a query selects from all of its channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "bookmark.h"
#include "eventdoc.h"

struct channel_path
{
    struct channel_path *next;
    DWORD length;
    WCHAR name[1];
};

typedef struct _EVENT_QUERY EVENT_QUERY, *PEVENT_QUERY;

const struct channel_path *
FindChannel(
    _In_opt_ const struct channel_path *Channels,
    _In_ PCWSTR Name);

DWORD
OpenEventQuery(
    _In_opt_ const struct channel_path *Channels,
    _In_opt_ PCWSTR Path,
    _In_opt_ PCWSTR Text,
    _In_ DWORD Flags,
    _Outptr_ PEVENT_QUERY *Query);

DWORD
ReadQueryEvent(
    _Inout_ PEVENT_QUERY Query,
    _Outptr_ EVENTLOGRECORD **Event,
    _Outptr_opt_ PBOOKMARK *Bookmark);

DWORD
SeekEventQuery(
    _Inout_ PEVENT_QUERY Query,
    _In_ INT64 Offset,
    _In_opt_ const BOOKMARK *Bookmark,
    _In_ DWORD Origin,
    _In_ BOOL Strict);

DWORD
PeekQueryEvent(
    _Inout_ PEVENT_QUERY Query);

DWORD
SkipOldEvents(
    _Inout_ PEVENT_QUERY Query);

DWORD
SkipToEventAfter(
    _Inout_ PEVENT_QUERY Query,
    _In_ const BOOKMARK *Bookmark,
    _In_ BOOL Strict);

DWORD
WatchEventQuery(
    _Inout_ PEVENT_QUERY Query,
    _In_ HANDLE Event);

DWORD
GetEventQueryProperty(
    _In_ const EVENT_QUERY *Query,
    _In_ EVT_QUERY_PROPERTY_ID Id,
    _In_ DWORD Size,
    _Out_writes_bytes_opt_(Size) PEVT_VARIANT Buffer,
    _Out_ PDWORD Used);

VOID
CloseEventQuery(
    _In_opt_ PEVENT_QUERY Query);
