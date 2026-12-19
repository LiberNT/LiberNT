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
#include "winreg.h"
#include "winevt.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wevtapi);

EVT_HANDLE WINAPI EvtOpenSession(EVT_LOGIN_CLASS login_class, void *login, DWORD timeout, DWORD flags)
{
    FIXME("(%u %p %lu %lu) stub\n", login_class, login, timeout, flags);
    return NULL;
}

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
    CHANNEL_LOG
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

EVT_HANDLE WINAPI EvtQuery(EVT_HANDLE session, const WCHAR *path, const WCHAR *query, DWORD flags)
{
    FIXME("(%p %s %s %lu) stub\n", session, debugstr_w(path), debugstr_w(query), flags);
    return NULL;
}

BOOL WINAPI EvtSaveChannelConfig(EVT_HANDLE channel, DWORD flags)
{
    FIXME("(%p,%08lx) stub\n", channel, flags);
    return TRUE;
}

BOOL WINAPI EvtClose(EVT_HANDLE handle)
{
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
    return TRUE;
}

BOOL WINAPI EvtNext(EVT_HANDLE result_set, DWORD size, EVT_HANDLE *array, DWORD timeout, DWORD flags, DWORD *ret_count)
{
    FIXME("(%p %lu %p %lu %#lx %p) stub!\n", result_set, size, array, timeout, flags, ret_count);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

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
