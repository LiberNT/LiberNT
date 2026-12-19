/*
 * Copyright 2012 Austin English
 * Copyright 2012 André Hentschel
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#if defined(__LIBERNT__) || defined(__REACTOS__)
#include "winreg.h"
#endif
#include "winevt.h"
#if defined(__LIBERNT__) || defined(__REACTOS__)
#include "winmeta.h"
#include "wine/winternl.h"
#endif
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wevtapi);

#if !defined(__LIBERNT__) && !defined(__REACTOS__)
static const WCHAR log_pathW[] = L"C:\\windows\\temp\\evt.log";

#endif
EVT_HANDLE WINAPI EvtOpenSession(EVT_LOGIN_CLASS login_class, void *login, DWORD timeout, DWORD flags)
{
    FIXME("(%u %p %lu %lu) stub\n", login_class, login, timeout, flags);
    return NULL;
}

#if !defined(__LIBERNT__) && !defined(__REACTOS__)
EVT_HANDLE WINAPI EvtOpenLog(EVT_HANDLE session, const WCHAR *path, DWORD flags)
{
    FIXME("(%p %s %lu) stub\n", session, debugstr_w(path), flags);
    return NULL;
}

BOOL WINAPI EvtGetChannelConfigProperty(EVT_HANDLE ChannelConfig,
                                        EVT_CHANNEL_CONFIG_PROPERTY_ID PropertyId,
                                        DWORD Flags,
                                        DWORD PropertyValueBufferSize,
                                        PEVT_VARIANT PropertyValueBuffer,
                                        DWORD *PropertyValueBufferUsed)
{
    FIXME("(%p %i %lu %lu %p %p) stub\n", ChannelConfig, PropertyId, Flags, PropertyValueBufferSize,
          PropertyValueBuffer, PropertyValueBufferUsed);

    switch (PropertyId)
    {
    case EvtChannelLoggingConfigLogFilePath:
        *PropertyValueBufferUsed = sizeof(log_pathW) + sizeof(EVT_VARIANT);

        if (PropertyValueBufferSize < sizeof(log_pathW) + sizeof(EVT_VARIANT) || !PropertyValueBuffer)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }

        PropertyValueBuffer->StringVal = (LPWSTR)(PropertyValueBuffer + 1);
        wcscpy((LPWSTR)PropertyValueBuffer->StringVal, log_pathW);
        PropertyValueBuffer->Type = EvtVarTypeString;
        return TRUE;

    default:
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        break;
    }

    return FALSE;
}

#endif
BOOL WINAPI EvtSetChannelConfigProperty(EVT_HANDLE ChannelConfig,
                                        EVT_CHANNEL_CONFIG_PROPERTY_ID PropertyId,
                                        DWORD Flags,
                                        PEVT_VARIANT PropertyValue)
{
    FIXME("(%p %i %lu %p) stub\n", ChannelConfig, PropertyId, Flags, PropertyValue);
    return TRUE;
}

EVT_HANDLE WINAPI EvtSubscribe(EVT_HANDLE Session, HANDLE SignalEvent, LPCWSTR ChannelPath,
                               LPCWSTR Query, EVT_HANDLE Bookmark, PVOID context,
                               EVT_SUBSCRIBE_CALLBACK Callback, DWORD Flags)
{
    FIXME("(%p %p %s %s %p %p %p %lu) stub\n", Session, SignalEvent, debugstr_w(ChannelPath),
          debugstr_w(Query), Bookmark, context, Callback, Flags);
    return NULL;
}

#if defined(__LIBERNT__) || defined(__REACTOS__)
struct channel_path
{
    struct channel_path *next;
    DWORD length;
    WCHAR name[1];
};

struct channel_config
{
    DWORD isolation;
    DWORD max_size;
    DWORD retention;
    DWORD autobackup;
    WCHAR file[1];
};

enum channel_kind
{
    CHANNEL_ENUM,
    CHANNEL_CONFIG,
    CHANNEL_LOG,
    CHANNEL_QUERY,
    CHANNEL_EVENT,
    CHANNEL_SYSTEM_CONTEXT,
    CHANNEL_PUBLISHER
};

struct event_query
{
    SRWLOCK lock;
    struct channel_path *name;
    DWORD flags;
    BYTE *data;
    DWORD size;
    DWORD bytes;
    DWORD offset;
};

struct channel_handle
{
    LONG refs;
    enum channel_kind kind;
    struct channel_handle *next;
    EVT_HANDLE handle;
    struct channel_path *paths;
    struct channel_config *config;
    HANDLE log;
    struct event_query *query;
    EVENTLOGRECORD *record;
    LANGID language;
    WCHAR *files;
};

static SRWLOCK channel_lock = SRWLOCK_INIT;
static struct channel_handle *channel_handles;
static ULONG_PTR next_handle;
static const WCHAR eventlog[] = L"SYSTEM\\CurrentControlSet\\Services\\EventLog";

static struct channel_handle **find_channel_locked( EVT_HANDLE handle )
{
    struct channel_handle **entry;

    for (entry = &channel_handles; *entry && (*entry)->handle != handle; entry = &(*entry)->next)
        ;
    return entry;
}

static EVT_HANDLE register_channel( struct channel_handle *channel )
{
    EVT_HANDLE handle;

    AcquireSRWLockExclusive( &channel_lock );
    do
        handle = (EVT_HANDLE)++next_handle;
    while (!handle || *find_channel_locked( handle ));
    channel->handle = handle;
    channel->next = channel_handles;
    channel_handles = channel;
    ReleaseSRWLockExclusive( &channel_lock );
    SetLastError( ERROR_SUCCESS );
    return handle;
}

static struct channel_handle *alloc_channel( enum channel_kind kind )
{
    struct channel_handle *channel;

    channel = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*channel) );
    if (!channel)
    {
        SetLastError( ERROR_OUTOFMEMORY );
        return NULL;
    }
    channel->refs = 1;
    channel->kind = kind;
    return channel;
}

static struct channel_handle *acquire_channel( EVT_HANDLE handle, enum channel_kind kind )
{
    struct channel_handle *channel;

    AcquireSRWLockShared( &channel_lock );
    channel = *find_channel_locked( handle );
    if (channel && channel->kind == kind) InterlockedIncrement( &channel->refs );
    else channel = NULL;
    ReleaseSRWLockShared( &channel_lock );
    if (!channel) SetLastError( ERROR_INVALID_HANDLE );
    return channel;
}

static void release_channel( struct channel_handle *channel )
{
    struct channel_path *path;

    if (InterlockedDecrement( &channel->refs )) return;
    if (channel->log) CloseEventLog( channel->log );
    if (channel->query)
    {
        if (channel->query->data) HeapFree( GetProcessHeap(), 0, channel->query->data );
        HeapFree( GetProcessHeap(), 0, channel->query );
    }
    if (channel->files) HeapFree( GetProcessHeap(), 0, channel->files );
    if (channel->record) HeapFree( GetProcessHeap(), 0, channel->record );
    if (channel->config) HeapFree( GetProcessHeap(), 0, channel->config );
    while ((path = channel->paths))
    {
        channel->paths = path->next;
        HeapFree( GetProcessHeap(), 0, path );
    }
    HeapFree( GetProcessHeap(), 0, channel );
}

static DWORD collect_channels( struct channel_handle *enumerator )
{
    struct channel_path **tail = &enumerator->paths, *path;
    WCHAR name[256];
    DWORD index, len, error;
    HKEY key;

    error = RegOpenKeyExW( HKEY_LOCAL_MACHINE, eventlog, 0, KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE, &key );
    if (error) return error;
    for (index = 0; ; ++index)
    {
        len = ARRAY_SIZE(name);
        error = RegEnumKeyExW( key, index, name, &len, NULL, NULL, NULL, NULL );
        if (error == ERROR_NO_MORE_ITEMS)
        {
            error = ERROR_SUCCESS;
            break;
        }
        if (error) break;
        if (!wcsicmp( name, L"Parameters" )) continue;
        error = RegGetValueW( key, name, L"File", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, NULL, NULL );
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_UNSUPPORTED_TYPE) continue;
        if (error) break;

        path = HeapAlloc( GetProcessHeap(), 0, sizeof(*path) + len * sizeof(WCHAR) );
        if (!path)
        {
            error = ERROR_OUTOFMEMORY;
            break;
        }
        path->next = NULL;
        path->length = len + 1;
        memcpy( path->name, name, path->length * sizeof(WCHAR) );
        *tail = path;
        tail = &path->next;
    }
    RegCloseKey( key );
    return error;
}

EVT_HANDLE WINAPI EvtOpenChannelEnum(EVT_HANDLE session, DWORD flags)
{
    struct channel_handle *enumerator;
    DWORD error;

    if (flags || session)
    {
        SetLastError( flags ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE );
        return NULL;
    }
    enumerator = alloc_channel( CHANNEL_ENUM );
    if (!enumerator) return NULL;
    error = collect_channels( enumerator );
    if (error)
    {
        release_channel( enumerator );
        SetLastError( error );
        return NULL;
    }

    return register_channel( enumerator );
}

BOOL WINAPI EvtNextChannelPath(EVT_HANDLE channel_enum, DWORD buffer_len, WCHAR *buffer, DWORD *used)
{
    struct channel_handle *enumerator;
    struct channel_path *path = NULL;
    DWORD length = 0, error;

    AcquireSRWLockExclusive( &channel_lock );
    enumerator = *find_channel_locked( channel_enum );
    if (!enumerator || enumerator->kind != CHANNEL_ENUM) error = ERROR_INVALID_HANDLE;
    else if (!used || (buffer_len && !buffer)) error = ERROR_INVALID_PARAMETER;
    else if (!enumerator->paths) error = ERROR_NO_MORE_ITEMS;
    else
    {
        length = enumerator->paths->length;
        if (buffer_len < length) error = ERROR_INSUFFICIENT_BUFFER;
        else
        {
            path = enumerator->paths;
            enumerator->paths = path->next;
            error = ERROR_SUCCESS;
        }
    }
    ReleaseSRWLockExclusive( &channel_lock );

    if (path)
    {
        memcpy( buffer, path->name, length * sizeof(WCHAR) );
        HeapFree( GetProcessHeap(), 0, path );
    }
    if (length) *used = length;
    SetLastError( error );
    return !error;
}

static DWORD read_log_dword( HKEY key, const WCHAR *name, DWORD fallback, DWORD *value )
{
    DWORD size = sizeof(*value), error;

    error = RegGetValueW( key, NULL, name, RRF_RT_REG_DWORD, NULL, value, &size );
    if (error == ERROR_FILE_NOT_FOUND)
    {
        *value = fallback;
        return ERROR_SUCCESS;
    }
    if (!error && size != sizeof(*value)) return ERROR_INVALID_DATA;
    return error;
}

static DWORD read_channel_config( HKEY key, const WCHAR *name, struct channel_handle *channel )
{
    DWORD flags = RRF_RT_REG_SZ;
    struct channel_config *config;
    DWORD size, error;

    if (channel->kind == CHANNEL_CONFIG) flags |= RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
    error = RegGetValueW( key, NULL, L"File", flags, NULL, NULL, &size );
    if (error) return error;
    if (size > MAXDWORD - sizeof(*config)) return ERROR_INVALID_DATA;
    config = HeapAlloc( GetProcessHeap(), 0, sizeof(*config) + size );
    if (!config) return ERROR_OUTOFMEMORY;

    channel->config = config;
    error = RegGetValueW( key, NULL, L"File", flags, NULL, config->file, &size );
    if (error) return error;
    if (size % sizeof(WCHAR)) return ERROR_INVALID_DATA;
    config->file[size / sizeof(WCHAR)] = 0;
    if (channel->kind == CHANNEL_LOG) return ERROR_SUCCESS;

    if (!wcsicmp( name, L"Security" )) config->isolation = EvtChannelIsolationTypeCustom;
    else if (!wcsicmp( name, L"System" )) config->isolation = EvtChannelIsolationTypeSystem;
    else config->isolation = EvtChannelIsolationTypeApplication;

    error = read_log_dword( key, L"MaxSize", 512 * 1024, &config->max_size );
    if (error) return error;
    error = read_log_dword( key, L"Retention", 0, &config->retention );
    if (error) return error;
    return read_log_dword( key, L"AutoBackupLogFiles", 0, &config->autobackup );
}

static DWORD validate_channel_path( const WCHAR *path )
{
    DWORD i;

    if (!path) return ERROR_INVALID_PARAMETER;
    if (!*path) return ERROR_EVT_INVALID_CHANNEL_PATH;
    for (i = 0; path[i]; ++i)
    {
        if (i == 255) return ERROR_EVT_INVALID_CHANNEL_PATH;
        if (path[i] < ' ' || wcschr( L"\\:*?\"<>|", path[i] )) return ERROR_EVT_INVALID_CHANNEL_PATH;
    }
    return ERROR_SUCCESS;
}

static EVT_HANDLE open_local_channel( const WCHAR *path, enum channel_kind kind )
{
    struct channel_handle *channel;
    HKEY root, key;
    DWORD error;

    error = validate_channel_path( path );
    if (error)
    {
        if (kind == CHANNEL_CONFIG && error == ERROR_EVT_INVALID_CHANNEL_PATH && wcsnlen( path, 512 ) == 512) error = RPC_X_BAD_STUB_DATA;
        SetLastError( error );
        return NULL;
    }
    channel = alloc_channel( kind );
    if (!channel) return NULL;
    error = RegOpenKeyExW( HKEY_LOCAL_MACHINE, eventlog, 0, KEY_ENUMERATE_SUB_KEYS, &root );
    if (!error)
    {
        error = RegOpenKeyExW( root, path, 0, KEY_QUERY_VALUE, &key );
        RegCloseKey( root );
        if (!error)
        {
            error = read_channel_config( key, path, channel );
            RegCloseKey( key );
        }
    }
    if (error)
    {
        release_channel( channel );
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_UNSUPPORTED_TYPE) error = ERROR_EVT_CHANNEL_NOT_FOUND;
        SetLastError( error );
        return NULL;
    }
    if (kind == CHANNEL_LOG)
    {
        channel->log = OpenEventLogW( NULL, path );
        if (!channel->log)
        {
            error = GetLastError();
            release_channel( channel );
            SetLastError( error );
            return NULL;
        }
    }
    return register_channel( channel );
}

EVT_HANDLE WINAPI EvtOpenChannelConfig(EVT_HANDLE session, const WCHAR *path, DWORD flags)
{
    if (flags || session)
    {
        SetLastError( flags ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE );
        return NULL;
    }
    return open_local_channel( path, CHANNEL_CONFIG );
}

EVT_HANDLE WINAPI EvtOpenLog(EVT_HANDLE session, const WCHAR *path, DWORD flags)
{
    if (session || !path || flags != EvtOpenChannelPath)
    {
        if (session) SetLastError( ERROR_INVALID_HANDLE );
        else if (path && flags == EvtOpenFilePath) SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
        else SetLastError( ERROR_INVALID_PARAMETER );
        return NULL;
    }
    return open_local_channel( path, CHANNEL_LOG );
}

static DWORD get_log_file_info( const WCHAR *file, WIN32_FILE_ATTRIBUTE_DATA *data )
{
    void *previous;
    DWORD error = ERROR_SUCCESS;
    BOOL redirected;

    redirected = Wow64DisableWow64FsRedirection( &previous );
    if (!GetFileAttributesExW( file, GetFileExInfoStandard, data )) error = GetLastError();
    if (redirected && !Wow64RevertWow64FsRedirection( previous )) return GetLastError();
    return error;
}

static DWORD get_log_property( const struct channel_handle *channel, EVT_LOG_PROPERTY_ID id, EVT_VARIANT *buffer )
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    EVENTLOG_FULL_INFORMATION full;
    DWORD value, needed, error;
    FILETIME time;

    if (id <= EvtLogAttributes)
    {
        error = get_log_file_info( channel->config->file, &data );
        if (error) return error;
    }

    switch (id)
    {
    case EvtLogCreationTime:
    case EvtLogLastAccessTime:
    case EvtLogLastWriteTime:
        if (id == EvtLogCreationTime) time = data.ftCreationTime;
        else if (id == EvtLogLastAccessTime) time = data.ftLastAccessTime;
        else time = data.ftLastWriteTime;
        buffer->FileTimeVal = ((ULONGLONG)time.dwHighDateTime << 32) | time.dwLowDateTime;
        buffer->Type = EvtVarTypeFileTime;
        break;
    case EvtLogAttributes:
        buffer->UInt32Val = data.dwFileAttributes;
        buffer->Type = EvtVarTypeUInt32;
        break;
    case EvtLogFileSize:
        buffer->UInt64Val = ((ULONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow;
        buffer->Type = EvtVarTypeUInt64;
        break;
    case EvtLogNumberOfLogRecords:
        if (!GetNumberOfEventLogRecords( channel->log, &value )) return GetLastError();
        buffer->UInt64Val = value;
        buffer->Type = EvtVarTypeUInt64;
        break;
    case EvtLogOldestRecordNumber:
        if (!GetOldestEventLogRecord( channel->log, &value )) return GetLastError();
        buffer->UInt64Val = value;
        buffer->Type = EvtVarTypeUInt64;
        break;
    case EvtLogFull:
        if (!GetEventLogInformation( channel->log, EVENTLOG_FULL_INFO, &full, sizeof(full), &needed )) return GetLastError();
        buffer->BooleanVal = !!full.dwFull;
        buffer->Type = EvtVarTypeBoolean;
        break;
    default:
        return ERROR_INVALID_PARAMETER;
    }
    buffer->Count = MAXDWORD;
    return ERROR_SUCCESS;
}

BOOL WINAPI EvtGetLogInfo(EVT_HANDLE handle, EVT_LOG_PROPERTY_ID id, DWORD size, EVT_VARIANT *buffer, DWORD *used)
{
    struct channel_handle *channel;
    DWORD error;

    if (!used || (size && !buffer) || (!size && buffer))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    channel = acquire_channel( handle, CHANNEL_LOG );
    if (!channel) return FALSE;

    if (size) memset( buffer, 0, size );
    *used = 0;
    if ((unsigned int)id > EvtLogFull) error = ERROR_INVALID_PARAMETER;
    else if (size < sizeof(*buffer)) error = ERROR_INSUFFICIENT_BUFFER;
    else error = get_log_property( channel, id, buffer );
    if (!error || error == ERROR_INSUFFICIENT_BUFFER) *used = sizeof(*buffer);

    release_channel( channel );
    SetLastError( error );
    return !error;
}

static DWORD get_config_property( const struct channel_config *config, EVT_CHANNEL_CONFIG_PROPERTY_ID id,
                                  DWORD size, EVT_VARIANT *buffer, DWORD *used )
{
    const WCHAR *str = NULL;
    DWORD type, required = sizeof(*buffer);
    ULONGLONG value = 0;

    switch (id)
    {
    case EvtChannelConfigEnabled:
    case EvtChannelConfigClassicEventlog:
        type = EvtVarTypeBoolean;
        value = TRUE;
        break;
    case EvtChannelConfigIsolation:
        type = EvtVarTypeUInt32;
        value = config->isolation;
        break;
    case EvtChannelConfigType:
        type = EvtVarTypeUInt32;
        value = EvtChannelTypeAdmin;
        break;
    case EvtChannelConfigOwningPublisher:
        type = EvtVarTypeString;
        str = L"";
        break;
    case EvtChannelLoggingConfigLogFilePath:
        type = EvtVarTypeString;
        str = config->file;
        break;
    case EvtChannelLoggingConfigRetention:
        type = EvtVarTypeBoolean;
        value = !!config->retention;
        break;
    case EvtChannelLoggingConfigAutoBackup:
        type = EvtVarTypeBoolean;
        value = !!config->autobackup;
        break;
    case EvtChannelLoggingConfigMaxSize:
        type = EvtVarTypeUInt64;
        value = config->max_size;
        break;
    default:
        FIXME( "Property %u not implemented\n", id );
        return ERROR_CALL_NOT_IMPLEMENTED;
    }

    if (str) required += (wcslen( str ) + 1) * sizeof(WCHAR);
    *used = required;
    if (size < required) return ERROR_INSUFFICIENT_BUFFER;
    buffer->Type = type;
    if (str)
    {
        buffer->StringVal = (WCHAR *)(buffer + 1);
        memcpy( buffer + 1, str, required - sizeof(*buffer) );
    }
    else if (type == EvtVarTypeUInt64) buffer->UInt64Val = value;
    else if (type == EvtVarTypeBoolean) buffer->BooleanVal = value;
    else buffer->UInt32Val = value;
    return ERROR_SUCCESS;
}

BOOL WINAPI EvtGetChannelConfigProperty(EVT_HANDLE handle, EVT_CHANNEL_CONFIG_PROPERTY_ID id, DWORD flags,
                                        DWORD size, EVT_VARIANT *buffer, DWORD *used)
{
    struct channel_handle *channel;
    DWORD error;

    if (flags || (unsigned int)id >= EvtChannelConfigPropertyIdEND || !used || (size && !buffer))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }

    channel = acquire_channel( handle, CHANNEL_CONFIG );
    if (!channel) return FALSE;
    error = get_config_property( channel->config, id, size, buffer, used );
    release_channel( channel );
    SetLastError( error );
    return !error;
}

EVT_HANDLE WINAPI EvtQuery(EVT_HANDLE session, const WCHAR *path, const WCHAR *filter, DWORD flags)
{
    const DWORD directions = EvtQueryForwardDirection | EvtQueryReverseDirection;
    struct channel_handle *channel;
    struct channel_path *name;
    struct event_query *query;
    DWORD error;

    if (session)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return NULL;
    }
    if (!(flags & EvtQueryChannelPath) || (flags & ~(EvtQueryChannelPath | directions | EvtQueryTolerateQueryErrors)) ||
        (flags & directions) == directions)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return NULL;
    }
    error = validate_channel_path( path );
    if (error)
    {
        SetLastError( error );
        return NULL;
    }
    if (filter && wcscmp( filter, L"*" ) != 0)
    {
        SetLastError( *filter ? ERROR_CALL_NOT_IMPLEMENTED : ERROR_EVT_INVALID_QUERY );
        return NULL;
    }

    channel = alloc_channel( CHANNEL_QUERY );
    if (!channel) return NULL;
    error = collect_channels( channel );
    if (error) goto failed;
    for (name = channel->paths; name; name = name->next)
        if (!wcsicmp( name->name, path )) break;
    if (!name)
    {
        error = ERROR_EVT_CHANNEL_NOT_FOUND;
        goto failed;
    }
    channel->query = query = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*query) );
    if (!query)
    {
        error = ERROR_OUTOFMEMORY;
        goto failed;
    }
    InitializeSRWLock( &query->lock );
    query->name = name;
    query->flags = EVENTLOG_SEQUENTIAL_READ;
    query->flags |= (flags & EvtQueryReverseDirection) ? EVENTLOG_BACKWARDS_READ : EVENTLOG_FORWARDS_READ;
    channel->log = OpenEventLogW( NULL, name->name );
    if (!channel->log)
    {
        error = GetLastError();
        goto failed;
    }
    return register_channel( channel );

failed:
    release_channel( channel );
    SetLastError( error );
    return NULL;
}

BOOL WINAPI EvtGetQueryInfo(EVT_HANDLE handle, EVT_QUERY_PROPERTY_ID id, DWORD size, EVT_VARIANT *buffer, DWORD *used)
{
    struct channel_handle *channel;
    const struct channel_path *name;
    DWORD required, error;

    if ((unsigned int)id >= EvtQueryPropertyIdEND || !used || (size && !buffer))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    channel = acquire_channel( handle, CHANNEL_QUERY );
    if (!channel) return FALSE;
    name = channel->query->name;
    required = sizeof(*buffer) + (id == EvtQueryNames ? sizeof(WCHAR *) + name->length * sizeof(WCHAR) : sizeof(DWORD));
    *used = required;
    if (size < required) error = ERROR_INSUFFICIENT_BUFFER;
    else
    {
        buffer->Count = 1;
        if (id == EvtQueryNames)
        {
            buffer->Type = EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY;
            buffer->StringArr = (WCHAR **)(buffer + 1);
            buffer->StringArr[0] = (WCHAR *)(buffer->StringArr + 1);
            memcpy( buffer->StringArr[0], name->name, name->length * sizeof(WCHAR) );
        }
        else
        {
            buffer->Type = EvtVarTypeUInt32 | EVT_VARIANT_TYPE_ARRAY;
            buffer->UInt32Arr = (UINT32 *)(buffer + 1);
            buffer->UInt32Arr[0] = ERROR_SUCCESS;
        }
        error = ERROR_SUCCESS;
    }
    release_channel( channel );
    SetLastError( error );
    return !error;
}

#else
EVT_HANDLE WINAPI EvtOpenChannelEnum(EVT_HANDLE session, DWORD flags)
{
    FIXME("(%p %lu) stub\n", session, flags);
    return NULL;
}

BOOL WINAPI EvtNextChannelPath(EVT_HANDLE channel_enum, DWORD buffer_len, WCHAR *buffer, DWORD *used)
{
    FIXME("(%p %lu %p %p) stub\n", channel_enum, buffer_len, buffer, used);
    return FALSE;
}

EVT_HANDLE WINAPI EvtOpenChannelConfig(EVT_HANDLE Session, LPCWSTR ChannelPath, DWORD Flags)
{
    FIXME("(%p %s %lu) stub\n", Session, debugstr_w(ChannelPath), Flags);
    return (EVT_HANDLE)0xdeadbeef;
}

EVT_HANDLE WINAPI EvtQuery(EVT_HANDLE session, const WCHAR *path, const WCHAR *query, DWORD flags)
{
    FIXME("(%p %s %s %lu) stub\n", session, debugstr_w(path), debugstr_w(query), flags);
    return NULL;
}

#endif
BOOL WINAPI EvtSaveChannelConfig(EVT_HANDLE channel, DWORD flags)
{
    FIXME("(%p,%08lx) stub\n", channel, flags);
    return TRUE;
}

BOOL WINAPI EvtClose(EVT_HANDLE handle)
{
#if defined(__LIBERNT__) || defined(__REACTOS__)
    struct channel_handle **entry, *channel;

    AcquireSRWLockExclusive( &channel_lock );
    entry = find_channel_locked( handle );
    channel = *entry;
    if (channel) *entry = channel->next;
    ReleaseSRWLockExclusive( &channel_lock );
    if (!channel)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return FALSE;
    }
    release_channel( channel );
    SetLastError( ERROR_SUCCESS );
#else
    FIXME("(%p) stub\n", handle);
#endif
    return TRUE;
}

#if defined(__LIBERNT__) || defined(__REACTOS__)
static DWORD read_event_batch( HANDLE log, struct event_query *query )
{
    DWORD error, needed, bytes, size = query->size;
    BYTE *data;

    if (!size) size = 0x10000;
    for (;;)
    {
        if (size != query->size)
        {
            data = HeapAlloc( GetProcessHeap(), 0, size );
            if (!data) return ERROR_OUTOFMEMORY;
            if (query->data) HeapFree( GetProcessHeap(), 0, query->data );
            query->data = data;
            query->size = size;
        }
        if (ReadEventLogW( log, query->flags, 0, query->data, query->size, &bytes, &needed )) break;
        error = GetLastError();
        if (error == ERROR_HANDLE_EOF) return ERROR_NO_MORE_ITEMS;
        if (error != ERROR_INSUFFICIENT_BUFFER || needed <= size || needed > 0x7ffff) return error;
        size = needed;
    }
    if (!bytes) return ERROR_NO_MORE_ITEMS;
    if (bytes > query->size) return ERROR_INVALID_DATA;
    query->offset = 0;
    query->bytes = bytes;
    return ERROR_SUCCESS;
}

static DWORD next_event( struct channel_handle *channel, EVT_HANDLE *result )
{
    struct event_query *query = channel->query;
    struct channel_handle *event;
    const EVENTLOGRECORD *record;
    DWORD error, remaining, name_size;

    if (query->offset == query->bytes)
    {
        error = read_event_batch( channel->log, query );
        if (error) return error;
    }
    remaining = query->bytes - query->offset;
    record = (const EVENTLOGRECORD *)(query->data + query->offset);
    if (remaining < sizeof(*record) || record->Length < sizeof(*record) + 2 * sizeof(WCHAR) + sizeof(DWORD) ||
        record->Length > remaining || (record->Length % sizeof(DWORD))) return ERROR_INVALID_DATA;

    name_size = query->name->length * sizeof(WCHAR);
    if (record->Length > MAXDWORD - name_size) return ERROR_INVALID_DATA;
    event = alloc_channel( CHANNEL_EVENT );
    if (!event) return ERROR_OUTOFMEMORY;
    event->record = HeapAlloc( GetProcessHeap(), 0, record->Length + name_size );
    if (!event->record)
    {
        release_channel( event );
        return ERROR_OUTOFMEMORY;
    }
    memcpy( event->record, record, record->Length );
    memcpy( (BYTE *)event->record + record->Length, query->name->name, name_size );
    query->offset += record->Length;
    *result = register_channel( event );
    return ERROR_SUCCESS;
}

BOOL WINAPI EvtNext(EVT_HANDLE result_set, DWORD size, EVT_HANDLE *array, DWORD timeout, DWORD flags, DWORD *ret_count)
{
    struct channel_handle *channel;
    DWORD count = 0, error = ERROR_NO_MORE_ITEMS;

    if (!ret_count || !array)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    channel = acquire_channel( result_set, CHANNEL_QUERY );
    if (!channel) return FALSE;
    while (count < size)
    {
        EVT_HANDLE event;

        AcquireSRWLockExclusive( &channel->query->lock );
        error = next_event( channel, &event );
        ReleaseSRWLockExclusive( &channel->query->lock );
        if (error) break;
        array[count++] = event;
    }
    release_channel( channel );
    *ret_count = count;
    SetLastError( count ? ERROR_SUCCESS : error );
    return count != 0;
}

#else
BOOL WINAPI EvtNext(EVT_HANDLE result_set, DWORD size, EVT_HANDLE *array, DWORD timeout, DWORD flags, DWORD *ret_count)
{
    FIXME("(%p %lu %p %lu %#lx %p) stub!\n", result_set, size, array, timeout, flags, ret_count);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

#endif
BOOL WINAPI EvtExportLog(EVT_HANDLE session, const WCHAR *path, const WCHAR *query, const WCHAR *file, DWORD flags)
{
    FIXME("(%p %s %s %s %#lx) stub!\n", session, debugstr_w(path), debugstr_w(query), debugstr_w(file), flags);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

EVT_HANDLE WINAPI EvtCreateBookmark(const WCHAR *bookmark_xml)
{
    FIXME("(%s) stub!\n", debugstr_w(bookmark_xml));
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

#if defined(__LIBERNT__) || defined(__REACTOS__)
EVT_HANDLE WINAPI EvtCreateRenderContext(DWORD pathcount, const WCHAR **paths, DWORD flags)
{
    struct channel_handle *context;

    if (flags != EvtRenderContextSystem || pathcount || paths)
    {
        if ((flags == EvtRenderContextUser && !pathcount && !paths) ||
            (flags == EvtRenderContextValues && pathcount && paths)) SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
        else SetLastError( ERROR_INVALID_PARAMETER );
        return NULL;
    }
    context = alloc_channel( CHANNEL_SYSTEM_CONTEXT );
    if (!context) return NULL;
    return register_channel( context );
}

static DWORD append_value( EVT_VARIANT *value, DWORD type, const void *src, DWORD count, BYTE *buffer, DWORD size, DWORD offset )
{
    DWORD bytes = type == EvtVarTypeString ? (count + 1) * sizeof(WCHAR) : count;

    value->Type = type;
    value->Count = count;
    if (size >= offset && size - offset >= bytes)
    {
        memcpy( buffer + offset, src, bytes );
        if (type == EvtVarTypeString) value->StringVal = (WCHAR *)(buffer + offset);
        else value->SidVal = buffer + offset;
    }
    return offset + ((bytes + 7) & ~7u);
}

static BYTE get_event_level( WORD type )
{
    switch (type)
    {
    case EVENTLOG_ERROR_TYPE: return WINEVENT_LEVEL_ERROR;
    case EVENTLOG_WARNING_TYPE: return WINEVENT_LEVEL_WARNING;
    case EVENTLOG_INFORMATION_TYPE: return WINEVENT_LEVEL_INFO;
    default: return WINEVENT_LEVEL_LOG_ALWAYS;
    }
}

static DWORD render_system( const EVENTLOGRECORD *record, DWORD size, BYTE *buffer, DWORD *used, DWORD *count )
{
    const WCHAR *provider = (const WCHAR *)(record + 1), *computer, *name;
    DWORD remaining, provider_len, computer_len, offset;
    EVT_VARIANT values[EvtSystemPropertyIdEND] = {0};
    ULONGLONG keywords = WINEVENT_KEYWORD_EVENTLOG_CLASSIC;
    SID *sid = NULL;
    LARGE_INTEGER time;

    remaining = (record->Length - sizeof(*record) - sizeof(DWORD)) / sizeof(WCHAR);
    provider_len = wcsnlen( provider, remaining );
    if (provider_len == remaining) return ERROR_INVALID_DATA;
    computer = provider + provider_len + 1;
    remaining -= provider_len + 1;
    computer_len = wcsnlen( computer, remaining );
    if (computer_len == remaining) return ERROR_INVALID_DATA;
    name = (const WCHAR *)((const BYTE *)record + record->Length);
    if (record->UserSidLength)
    {
        if (record->UserSidOffset < sizeof(*record) || record->UserSidOffset % sizeof(DWORD) ||
            record->UserSidOffset > record->Length - sizeof(DWORD) ||
            record->UserSidLength > record->Length - sizeof(DWORD) - record->UserSidOffset ||
            record->UserSidLength < FIELD_OFFSET(SID, SubAuthority)) return ERROR_INVALID_DATA;
        sid = (SID *)((BYTE *)record + record->UserSidOffset);
        if (GetSidLengthRequired( sid->SubAuthorityCount ) != record->UserSidLength || !IsValidSid( sid ))
            return ERROR_INVALID_DATA;
    }

    if (record->EventType == EVENTLOG_AUDIT_SUCCESS) keywords |= WINEVENT_KEYWORD_AUDIT_SUCCESS;
    if (record->EventType == EVENTLOG_AUDIT_FAILURE) keywords |= WINEVENT_KEYWORD_AUDIT_FAILURE;
    RtlSecondsSince1970ToTime( record->TimeGenerated, &time );
    values[EvtSystemEventID].Type = EvtVarTypeUInt16;
    values[EvtSystemEventID].UInt16Val = LOWORD(record->EventID);
    values[EvtSystemQualifiers].Type = EvtVarTypeUInt16;
    values[EvtSystemQualifiers].UInt16Val = HIWORD(record->EventID);
    values[EvtSystemLevel].Type = EvtVarTypeByte;
    values[EvtSystemLevel].ByteVal = get_event_level( record->EventType );
    values[EvtSystemTask].Type = EvtVarTypeUInt16;
    values[EvtSystemTask].UInt16Val = record->EventCategory;
    values[EvtSystemKeywords].Type = EvtVarTypeHexInt64;
    values[EvtSystemKeywords].UInt64Val = keywords;
    values[EvtSystemTimeCreated].Type = EvtVarTypeFileTime;
    values[EvtSystemTimeCreated].FileTimeVal = time.QuadPart;
    values[EvtSystemEventRecordId].Type = EvtVarTypeUInt64;
    values[EvtSystemEventRecordId].UInt64Val = record->RecordNumber;

    if (size) memset( buffer, 0, size );
    offset = append_value( &values[EvtSystemProviderName], EvtVarTypeString, provider, provider_len, buffer, size, sizeof(values) );
    offset = append_value( &values[EvtSystemChannel], EvtVarTypeString, name, wcslen( name ), buffer, size, offset );
    offset = append_value( &values[EvtSystemComputer], EvtVarTypeString, computer, computer_len, buffer, size, offset );
    if (sid) offset = append_value( &values[EvtSystemUserID], EvtVarTypeSid, sid, record->UserSidLength, buffer, size, offset );
    if (size >= sizeof(*values)) memcpy( buffer, values, min( size / sizeof(*values), ARRAY_SIZE(values) ) * sizeof(*values) );
    *used = offset;
    if (count) *count = ARRAY_SIZE(values);
    return size < offset ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS;
}

BOOL WINAPI EvtRender(EVT_HANDLE context, EVT_HANDLE fragment, DWORD flags, DWORD size, void *buffer,
                      DWORD *used, DWORD *count)
{
    struct channel_handle *renderer, *event;
    DWORD error;

    if (flags != EvtRenderEventValues || !context || !used || (size && !buffer))
    {
        if (flags == EvtRenderEventXml || flags == EvtRenderBookmark) SetLastError( ERROR_CALL_NOT_IMPLEMENTED );
        else SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    renderer = acquire_channel( context, CHANNEL_SYSTEM_CONTEXT );
    if (!renderer) return FALSE;
    event = acquire_channel( fragment, CHANNEL_EVENT );
    release_channel( renderer );
    if (!event)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return FALSE;
    }
    error = render_system( event->record, size, buffer, used, count );
    release_channel( event );
    SetLastError( error );
    return !error;
}

static DWORD read_message_files( HKEY key, const WCHAR *source, WCHAR **files )
{
    DWORD size, error;
    WCHAR *list, *p;

    error = RegGetValueW( key, source, L"EventMessageFile", RRF_RT_REG_SZ, NULL, NULL, &size );
    if (error) return error;
    if (size > MAXDWORD - 2 * sizeof(WCHAR)) return ERROR_INVALID_DATA;
    list = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, size + 2 * sizeof(WCHAR) );
    if (!list) return ERROR_OUTOFMEMORY;
    error = RegGetValueW( key, source, L"EventMessageFile", RRF_RT_REG_SZ, NULL, list, &size );
    if (error || size % sizeof(WCHAR))
    {
        HeapFree( GetProcessHeap(), 0, list );
        return error ? error : ERROR_INVALID_DATA;
    }
    for (p = list; *p; ++p)
        if (*p == ';') *p = 0;
    *files = list;
    return ERROR_SUCCESS;
}

static DWORD find_publisher( const WCHAR *source, struct channel_handle *publisher )
{
    const struct channel_path *path;
    DWORD error;
    HKEY root, key;

    if (!source || !*source) return ERROR_SUCCESS;
    if (wcschr( source, '\\' )) return ERROR_FILE_NOT_FOUND;

    error = collect_channels( publisher );
    if (error) return error;
    error = RegOpenKeyExW( HKEY_LOCAL_MACHINE, eventlog, 0, KEY_ENUMERATE_SUB_KEYS, &root );
    if (error) return error;
    error = ERROR_FILE_NOT_FOUND;
    for (path = publisher->paths; path; path = path->next)
    {
        error = RegOpenKeyExW( root, path->name, 0, KEY_QUERY_VALUE, &key );
        if (!error)
        {
            error = read_message_files( key, source, &publisher->files );
            RegCloseKey( key );
        }
        if (error != ERROR_FILE_NOT_FOUND) break;
    }
    RegCloseKey( root );
    return error;
}

EVT_HANDLE WINAPI EvtOpenPublisherMetadata(EVT_HANDLE session, const WCHAR *source, const WCHAR *file, LCID locale, DWORD flags)
{
    struct channel_handle *publisher;
    DWORD error;

    if (flags || session || file)
    {
        if (flags) SetLastError( ERROR_INVALID_PARAMETER );
        else SetLastError( session ? ERROR_INVALID_HANDLE : ERROR_CALL_NOT_IMPLEMENTED );
        return NULL;
    }
    publisher = alloc_channel( CHANNEL_PUBLISHER );
    if (!publisher) return NULL;
    publisher->language = LANGIDFROMLCID(locale);
    error = find_publisher( source, publisher );
    if (error)
    {
        release_channel( publisher );
        SetLastError( error );
        return NULL;
    }
    return register_channel( publisher );
}

static DWORD load_message( const struct channel_handle *publisher, DWORD id, DWORD flags, WCHAR **args, WCHAR **text )
{
    const WCHAR *path;
    HMODULE module;
    BOOL redirected;
    void *previous;
    DWORD length;

    for (path = publisher->files; path && *path; path += wcslen( path ) + 1)
    {
        if (path[1] != ':' || path[2] != '\\') continue;
        redirected = Wow64DisableWow64FsRedirection( &previous );
        module = LoadLibraryExW( path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE );
        if (redirected && !Wow64RevertWow64FsRedirection( previous ))
        {
            DWORD error = GetLastError();
            if (module) FreeLibrary( module );
            return error;
        }
        if (!module) continue;
        length = FormatMessageW( FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | flags, module, id,
                                 publisher->language, (WCHAR *)text, 0, (va_list *)args );
        FreeLibrary( module );
        if (length) return ERROR_SUCCESS;
    }
    return ERROR_EVT_MESSAGE_LOCALE_NOT_FOUND;
}

static DWORD format_record_message( const struct channel_handle *publisher, const EVENTLOGRECORD *record, DWORD id,
                                    DWORD count, const EVT_VARIANT *values, WCHAR **text )
{
    WCHAR *args[99];
    DWORD i, error = ERROR_SUCCESS, allocated = 0;

    for (i = 0; i < ARRAY_SIZE(args); ++i) args[i] = (WCHAR *)L"";
    if (count)
    {
        if (count > ARRAY_SIZE(args)) return ERROR_INVALID_PARAMETER;
        for (i = 0; i < count; ++i)
        {
            SIZE_T length;

            if (values[i].Type != EvtVarTypeString || (!values[i].StringVal && values[i].Count))
            {
                error = ERROR_INVALID_PARAMETER;
                goto done;
            }
            length = values[i].Count ? wcsnlen( values[i].StringVal, values[i].Count ) : 0;
            if (length >= MAXDWORD / sizeof(WCHAR))
            {
                error = ERROR_INVALID_PARAMETER;
                goto done;
            }
            args[i] = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, (length + 1) * sizeof(WCHAR) );
            if (!args[i])
            {
                error = ERROR_OUTOFMEMORY;
                goto done;
            }
            ++allocated;
            if (length) memcpy( args[i], values[i].StringVal, length * sizeof(WCHAR) );
        }
    }
    else if (record && record->NumStrings)
    {
        DWORD remaining, length;
        WCHAR *str;

        if (record->StringOffset < sizeof(*record) || record->StringOffset % sizeof(WCHAR) ||
            record->StringOffset > record->Length - sizeof(DWORD)) return ERROR_INVALID_DATA;
        str = (WCHAR *)((BYTE *)record + record->StringOffset);
        remaining = (record->Length - sizeof(DWORD) - record->StringOffset) / sizeof(WCHAR);
        count = min( record->NumStrings, ARRAY_SIZE(args) );
        for (i = 0; i < count; ++i)
        {
            length = wcsnlen( str, remaining );
            if (length == remaining) return ERROR_INVALID_DATA;
            args[i] = str;
            str += length + 1;
            remaining -= length + 1;
        }
    }
    error = load_message( publisher, id, count ? FORMAT_MESSAGE_ARGUMENT_ARRAY : FORMAT_MESSAGE_IGNORE_INSERTS, args, text );
done:
    for (i = 0; i < allocated; ++i) HeapFree( GetProcessHeap(), 0, args[i] );
    return error;
}

BOOL WINAPI EvtFormatMessage(EVT_HANDLE metadata, EVT_HANDLE handle, DWORD id, DWORD count, EVT_VARIANT *values,
                             DWORD flags, DWORD size, WCHAR *buffer, DWORD *used)
{
    struct channel_handle *event = NULL, *publisher = NULL;
    DWORD error = ERROR_SUCCESS, length;
    WCHAR *text = NULL;

    if (!used || (size && !buffer) || (count && !values))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    *used = 0;
    if (!flags || flags > EvtFormatMessageXml || (flags != EvtFormatMessageId && !handle))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    if (metadata)
    {
        publisher = acquire_channel( metadata, CHANNEL_PUBLISHER );
        if (!publisher) return FALSE;
    }
    if (handle)
    {
        event = acquire_channel( handle, CHANNEL_EVENT );
        if (!event)
        {
            error = ERROR_INVALID_HANDLE;
            goto done;
        }
    }
    if (size) buffer[0] = 0;
    if (flags == EvtFormatMessageLevel)
    {
        DWORD level = get_event_level( event->record->EventType );
        HMODULE module = GetModuleHandleW( L"wevtapi.dll" );
        if (!module || !FormatMessageW( FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS,
                                        module, level, publisher ? publisher->language : 0, (WCHAR *)&text, 0, NULL ))
            error = ERROR_EVT_MESSAGE_NOT_FOUND;
    }
    else if (flags == EvtFormatMessageId || flags == EvtFormatMessageEvent)
    {
        if (!publisher) error = ERROR_INVALID_HANDLE;
        else if (flags == EvtFormatMessageId) error = format_record_message( publisher, NULL, id, count, values, &text );
        else error = format_record_message( publisher, event->record, event->record->EventID, count, values, &text );
    }
    else error = ERROR_CALL_NOT_IMPLEMENTED;

    if (!error)
    {
        length = wcslen( text );
        while (length && (text[length - 1] == '\r' || text[length - 1] == '\n')) --length;
        *used = length + 2;
        if (size < *used) error = ERROR_INSUFFICIENT_BUFFER;
        else
        {
            memcpy( buffer, text, length * sizeof(WCHAR) );
            buffer[length] = buffer[length + 1] = 0;
        }
    }
done:
    if (text) LocalFree( text );
    if (event) release_channel( event );
    if (publisher) release_channel( publisher );
    SetLastError( error );
    return !error;
}
#else
EVT_HANDLE WINAPI EvtCreateRenderContext(DWORD pathcount, const WCHAR **paths, DWORD flags)
{
    FIXME("(%lu %p %#lx) stub!\n", pathcount, paths, flags);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

BOOL WINAPI EvtRender(EVT_HANDLE context, EVT_HANDLE fragment, DWORD flags, DWORD buffer_size, void *buffer,
                      DWORD *buffer_used, DWORD *property_count)
{
    FIXME("(%p %p %#lx %lu %p %p %p) stub!\n", context, fragment, flags, buffer_size, buffer, buffer_used, property_count);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}
#endif
