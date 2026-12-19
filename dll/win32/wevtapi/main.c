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

static const WCHAR log_pathW[] = L"C:\\windows\\temp\\evt.log";

EVT_HANDLE WINAPI EvtOpenSession(EVT_LOGIN_CLASS login_class, void *login, DWORD timeout, DWORD flags)
{
    FIXME("(%u %p %lu %lu) stub\n", login_class, login, timeout, flags);
    return NULL;
}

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

struct channel_enum
{
    struct channel_enum *next;
    EVT_HANDLE handle;
    struct channel_path *paths;
};

static SRWLOCK channel_lock = SRWLOCK_INIT;
static struct channel_enum *channel_enums;
static ULONG_PTR next_handle;
static const EVT_HANDLE config_stub = (EVT_HANDLE)0xdeadbeef;

static struct channel_enum **find_enum_locked( EVT_HANDLE handle )
{
    struct channel_enum **entry;

    for (entry = &channel_enums; *entry && (*entry)->handle != handle; entry = &(*entry)->next)
        ;
    return entry;
}

static void free_enum( struct channel_enum *enumerator )
{
    struct channel_path *path;

    while ((path = enumerator->paths))
    {
        enumerator->paths = path->next;
        HeapFree( GetProcessHeap(), 0, path );
    }
    HeapFree( GetProcessHeap(), 0, enumerator );
}

static DWORD collect_channels( struct channel_enum *enumerator )
{
    static const WCHAR eventlog[] = L"SYSTEM\\CurrentControlSet\\Services\\EventLog";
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
    struct channel_enum *enumerator;
    EVT_HANDLE handle;
    DWORD error;

    if (flags || session)
    {
        SetLastError( flags ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE );
        return NULL;
    }
    if (!(enumerator = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*enumerator) )))
    {
        SetLastError( ERROR_OUTOFMEMORY );
        return NULL;
    }
    if ((error = collect_channels( enumerator )))
    {
        free_enum( enumerator );
        SetLastError( error );
        return NULL;
    }

    AcquireSRWLockExclusive( &channel_lock );
    do
        handle = (EVT_HANDLE)++next_handle;
    while (!handle || handle == config_stub || *find_enum_locked( handle ));
    enumerator->handle = handle;
    enumerator->next = channel_enums;
    channel_enums = enumerator;
    ReleaseSRWLockExclusive( &channel_lock );
    SetLastError( ERROR_SUCCESS );
    return handle;
}

BOOL WINAPI EvtNextChannelPath(EVT_HANDLE channel_enum, DWORD buffer_len, WCHAR *buffer, DWORD *used)
{
    struct channel_enum *enumerator;
    struct channel_path *path = NULL;
    DWORD length = 0, error;

    AcquireSRWLockExclusive( &channel_lock );
    enumerator = *find_enum_locked( channel_enum );
    if (!enumerator) error = ERROR_INVALID_HANDLE;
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

EVT_HANDLE WINAPI EvtOpenChannelConfig(EVT_HANDLE Session, LPCWSTR ChannelPath, DWORD Flags)
{
    FIXME("(%p %s %lu) stub\n", Session, debugstr_w(ChannelPath), Flags);
    return config_stub;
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
    struct channel_enum **entry, *enumerator;

    if (handle == config_stub) return TRUE;
    AcquireSRWLockExclusive( &channel_lock );
    entry = find_enum_locked( handle );
    if ((enumerator = *entry)) *entry = enumerator->next;
    ReleaseSRWLockExclusive( &channel_lock );
    if (!enumerator)
    {
        SetLastError( ERROR_INVALID_HANDLE );
        return FALSE;
    }
    free_enum( enumerator );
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
