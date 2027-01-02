/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Handles shared by the event log functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "eventquery.h"
#include "eventrender.h"
#include "subscription.h"

#define EVENT_LOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog"

typedef struct _CHANNEL_SETTINGS CHANNEL_SETTINGS, *PCHANNEL_SETTINGS;

struct channel_config
{
    WCHAR file[1];
};

enum channel_kind
{
    CHANNEL_ENUM,
    CHANNEL_CONFIG,
    CHANNEL_LOG,
    CHANNEL_QUERY,
    CHANNEL_EVENT,
    CHANNEL_RENDER_CONTEXT,
    CHANNEL_PUBLISHER,
    CHANNEL_PUBLISHER_ENUM,
    CHANNEL_OBJECT_ARRAY,
    CHANNEL_BOOKMARK,
    CHANNEL_SUBSCRIPTION
};

struct channel_handle
{
    LONG refs;
    enum channel_kind kind;
    struct channel_handle *next;
    EVT_HANDLE handle;
    struct channel_path *paths;
    struct channel_config *config;
    PCHANNEL_SETTINGS settings;
    HANDLE log;
    PEVENT_QUERY query;
    LONG cancelled;
    PSUBSCRIPTION subscription;
    EVENTLOGRECORD *record;
    PBOOKMARK bookmark;
    LANGID language;
    WCHAR *files;
    WCHAR *category_files;
    PRENDER_CONTEXT context;
    WCHAR *log_name;
    WCHAR *source;
    DWORD array;
};

struct channel_handle *alloc_channel( enum channel_kind kind );
struct channel_handle *acquire_channel( EVT_HANDLE handle, enum channel_kind kind );
struct channel_handle *acquire_any_channel( EVT_HANDLE handle );
void release_channel( struct channel_handle *channel );
PBOOKMARK AcquireHandleBookmark( struct channel_handle *channel );
EVT_HANDLE register_channel( struct channel_handle *channel );
DWORD OpenNextEvent( PEVENT_QUERY query, EVT_HANDLE *result );
DWORD validate_channel_path( const WCHAR *path );
DWORD collect_channels( struct channel_path **paths );
void free_channel_paths( struct channel_path *paths );
BOOL next_channel_path( EVT_HANDLE handle, enum channel_kind kind, DWORD size, WCHAR *buffer, DWORD *used );
WCHAR *CopyText( const WCHAR *text );
DWORD ReadChannelSettings( HKEY key, const WCHAR *name, struct channel_handle *channel );
void FreeChannelSettings( PCHANNEL_SETTINGS settings );
DWORD load_message( const WCHAR *files, LANGID language, DWORD id, DWORD flags, WCHAR **args, WCHAR **text );

DWORD
OpenSavedLog(
    _In_ PCWSTR Path,
    _Outptr_ struct channel_handle **Handle);

DWORD
GetEventName(
    _In_opt_ const struct channel_handle *Publisher,
    _In_ const EVENTLOGRECORD *Record,
    _In_ DWORD Kind,
    _Outptr_ PWSTR *Text,
    _Out_ PULONG Length);

DWORD
RenderEventWithNames(
    _In_opt_ const struct channel_handle *Publisher,
    _In_ const EVENTLOGRECORD *Record,
    _In_opt_ PWSTR Message,
    _Outptr_ PWSTR *Text);

DWORD
CheckPublisherFile(
    _In_opt_ PCWSTR Path);
