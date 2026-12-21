/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Element tree of an event and the filters that select on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <winevt.h>

typedef struct _EVENT_NODE
{
    PCWSTR Name;
    struct _EVENT_NODE *Next;
    struct _EVENT_NODE *Child;
    BOOL Attribute;
    EVT_VARIANT Value;
} EVENT_NODE, *PEVENT_NODE;

typedef struct _EVENT_DOCUMENT
{
    PEVENT_NODE Root;
    ULONG Count;
    ULONG Capacity;
    EVENT_NODE Nodes[ANYSIZE_ARRAY];
} EVENT_DOCUMENT, *PEVENT_DOCUMENT;

typedef struct _EVENT_FILTER EVENT_FILTER, *PEVENT_FILTER;

typedef struct _QUERY_RULE
{
    struct _QUERY_RULE *Next;
    PWSTR Channel;
    ULONG PathOffset;
    BOOL File;
    PEVENT_FILTER Filter;
    ULONG Group;
    BOOL Suppress;
    DWORD Status;
} QUERY_RULE, *PQUERY_RULE;

DWORD
CreateEventDocument(
    _In_ const EVENTLOGRECORD *Record,
    _In_ PCWSTR Channel,
    _Outptr_ PEVENT_DOCUMENT *Document);

VOID
FreeEventDocument(
    _In_opt_ PEVENT_DOCUMENT Document);

VOID
SetQueryStatus(
    _In_ DWORD Status,
    _In_ LONG Position);

DWORD
GetQueryStatus(VOID);

DWORD
CompileEventFilter(
    _In_ PCWSTR Text,
    _Outptr_ PEVENT_FILTER *Filter);

BOOL
MatchEventFilter(
    _In_ const EVENT_FILTER *Filter,
    _In_ const EVENT_DOCUMENT *Document);

DWORD
CompileEventPath(
    _In_ PCWSTR Text,
    _Outptr_ PEVENT_FILTER *Path);

DWORD
SelectEventNodes(
    _In_ const EVENT_FILTER *Path,
    _In_ const EVENT_DOCUMENT *Document,
    _Out_writes_to_(Document->Count, return) const EVENT_NODE **Nodes);

VOID
FreeEventFilter(
    _In_opt_ PEVENT_FILTER Filter);

DWORD
ParseQueryRules(
    _In_opt_ PCWSTR Path,
    _In_opt_ PCWSTR Text,
    _In_ BOOL File,
    _In_ BOOL Tolerate,
    _Outptr_result_maybenull_ PQUERY_RULE *Rules);

BOOL
MatchQueryRules(
    _In_ const QUERY_RULE *Rules,
    _In_ PCWSTR Channel,
    _In_ const EVENT_DOCUMENT *Document);

VOID
FreeQueryRules(
    _In_opt_ PQUERY_RULE Rules);
