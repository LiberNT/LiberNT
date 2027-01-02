/*
 * PROJECT:     LiberNT Web Services
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Named pipe transport for session channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <assert.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "winuser.h"
#include "rpc.h"
#include "bcrypt.h"
#include "webservices.h"

#include "wine/debug.h"
#include "wine/list.h"
#include "webservices_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(webservices);

#define PIPE_BUFFER_SIZE    65536
#define PIPE_RETRY_INTERVAL 10
#define MAX_PLAIN_NAME      128
#define SHA1_SIZE           20
#define SHARED_NAME_SIZE    4096

struct shared_name
{
    LONG initialized;
    GUID pipe;
};

C_ASSERT( FIELD_OFFSET( struct shared_name, pipe ) == 4 );

struct pipe
{
    LONG   refs;
    HANDLE handle;
    HANDLE cancel;
};

HRESULT pipe_create( struct pipe **ret )
{
    struct pipe *pipe;

    if (!(pipe = calloc( 1, sizeof(*pipe) ))) return E_OUTOFMEMORY;
    if (!(pipe->cancel = CreateEventW( NULL, TRUE, FALSE, NULL )))
    {
        HRESULT hr = HRESULT_FROM_WIN32( GetLastError() );
        free( pipe );
        return hr;
    }
    pipe->refs   = 1;
    pipe->handle = INVALID_HANDLE_VALUE;
    *ret = pipe;
    return S_OK;
}

struct pipe *pipe_addref( struct pipe *pipe )
{
    LONG refs = InterlockedIncrement( &pipe->refs );
    assert( refs > 1 );
    return pipe;
}

void pipe_release( struct pipe *pipe )
{
    LONG refs = InterlockedDecrement( &pipe->refs );

    assert( refs >= 0 );
    if (refs) return;
    if (pipe->handle != INVALID_HANDLE_VALUE) CloseHandle( pipe->handle );
    CloseHandle( pipe->cancel );
    free( pipe );
}

void pipe_cancel( struct pipe *pipe )
{
    SetEvent( pipe->cancel );
}

static HRESULT map_pipe_error( DWORD err )
{
    switch (err)
    {
    case ERROR_BROKEN_PIPE:
    case ERROR_NO_DATA:
    case ERROR_PIPE_NOT_CONNECTED:  return WS_E_ENDPOINT_DISCONNECTED;
    case ERROR_ACCESS_DENIED:       return WS_E_ENDPOINT_ACCESS_DENIED;
    case ERROR_OPERATION_ABORTED:   return WS_E_OPERATION_ABORTED;
    default:                        return HRESULT_FROM_WIN32( err );
    }
}

static DWORD remaining_time( ULONGLONG deadline )
{
    ULONGLONG now;

    if (deadline == ~(ULONGLONG)0) return INFINITE;
    now = GetTickCount64();
    return now < deadline ? min( deadline - now, INFINITE - 1 ) : 0;
}

ULONGLONG pipe_deadline( ULONG timeout )
{
    return timeout == INFINITE ? ~(ULONGLONG)0 : GetTickCount64() + timeout;
}

/* waits for an operation that returned err; cancel is an optional second event that ends the wait */
static HRESULT finish_io( struct pipe *pipe, OVERLAPPED *ov, DWORD err, HANDLE cancel, ULONGLONG deadline, DWORD *size )
{
    HANDLE handles[3] = { ov->hEvent, pipe->cancel, cancel };
    HRESULT hr = S_OK;

    if (err == ERROR_IO_PENDING)
    {
        switch (WaitForMultipleObjects( cancel ? 3 : 2, handles, FALSE, remaining_time( deadline ) ))
        {
        case WAIT_OBJECT_0:     break;
        case WAIT_OBJECT_0 + 1:
        case WAIT_OBJECT_0 + 2: hr = WS_E_OPERATION_ABORTED; break;
        case WAIT_TIMEOUT:      hr = WS_E_OPERATION_TIMED_OUT; break;
        default:                hr = HRESULT_FROM_WIN32( GetLastError() ); break;
        }
        if (hr != S_OK) CancelIoEx( pipe->handle, ov );
    }
    else if (err != ERROR_SUCCESS) return map_pipe_error( err );

    if (!GetOverlappedResult( pipe->handle, ov, size, TRUE ) && hr == S_OK) hr = map_pipe_error( GetLastError() );
    return hr;
}

HRESULT pipe_send( struct pipe *pipe, const void *buf, ULONG len )
{
    OVERLAPPED ov = {0};
    DWORD size = 0;
    HRESULT hr;

    assert( pipe->handle != INVALID_HANDLE_VALUE );
    if (WaitForSingleObject( pipe->cancel, 0 ) == WAIT_OBJECT_0) return WS_E_OPERATION_ABORTED;
    if (!(ov.hEvent = CreateEventW( NULL, TRUE, FALSE, NULL ))) return HRESULT_FROM_WIN32( GetLastError() );

    hr = finish_io( pipe, &ov, WriteFile( pipe->handle, buf, len, NULL, &ov ) ? ERROR_SUCCESS : GetLastError(),
                    NULL, pipe_deadline( INFINITE ), &size );
    CloseHandle( ov.hEvent );
    if (hr == S_OK && size != len) hr = WS_E_OTHER;
    return hr;
}

HRESULT pipe_receive( struct pipe *pipe, void *buf, ULONG len, HANDLE cancel, ULONGLONG deadline )
{
    HRESULT hr = S_OK;
    ULONG offset = 0;

    assert( pipe->handle != INVALID_HANDLE_VALUE );
    while (hr == S_OK && offset < len)
    {
        OVERLAPPED ov = {0};
        DWORD size = 0;

        if (WaitForSingleObject( pipe->cancel, 0 ) == WAIT_OBJECT_0) return WS_E_OPERATION_ABORTED;
        if (!(ov.hEvent = CreateEventW( NULL, TRUE, FALSE, NULL ))) return HRESULT_FROM_WIN32( GetLastError() );

        hr = finish_io( pipe, &ov, ReadFile( pipe->handle, (char *)buf + offset, len - offset, NULL, &ov ) ?
                        ERROR_SUCCESS : GetLastError(), cancel, deadline, &size );
        CloseHandle( ov.hEvent );
        assert( size <= len - offset );
        offset += size;
    }
    return hr;
}

static HRESULT hash_name( const char *name, ULONG len, UCHAR *hash )
{
    BCRYPT_ALG_HANDLE alg;
    NTSTATUS status;

    if ((status = BCryptOpenAlgorithmProvider( &alg, BCRYPT_SHA1_ALGORITHM, NULL, 0 ))) return HRESULT_FROM_NT( status );
    status = BCryptHash( alg, NULL, 0, (UCHAR *)name, len, hash, SHA1_SIZE );
    BCryptCloseAlgorithmProvider( alg, 0 );
    return status ? HRESULT_FROM_NT( status ) : S_OK;
}

/* path is the upper case path with a slash at both ends */
static HRESULT shared_object_name( const WCHAR *path, ULONG path_len, BOOL global, WCHAR **ret )
{
    static const char prefix[] = "net.pipe://+";
    static const WCHAR object[] = L"net.pipe:";
    const WCHAR *space = global ? L"Global\\" : L"Local\\";
    unsigned char *encoded = NULL;
    UCHAR hash[SHA1_SIZE];
    HRESULT hr = E_OUTOFMEMORY;
    ULONG len, size, i, pos;
    BOOL hashed;
    char *url;

    assert( path_len && path[0] == '/' && path[path_len - 1] == '/' );

    size = WideCharToMultiByte( CP_UTF8, 0, path, path_len, NULL, 0, NULL, NULL );
    len  = sizeof(prefix) - 1 + size;
    if (!(url = malloc( len ))) return E_OUTOFMEMORY;
    memcpy( url, prefix, sizeof(prefix) - 1 );
    WideCharToMultiByte( CP_UTF8, 0, path, path_len, url + sizeof(prefix) - 1, size, NULL, NULL );

    if ((hashed = len >= MAX_PLAIN_NAME))
    {
        if ((hr = hash_name( url, len, hash )) != S_OK) goto done;
        hr  = E_OUTOFMEMORY;
        len = SHA1_SIZE;
    }

    if (!(encoded = malloc( (len + 2) / 3 * 4 ))) goto done;
    size = encode_base64( hashed ? hash : (unsigned char *)url, len, encoded );
    assert( size == (len + 2) / 3 * 4 );

    if (!(*ret = malloc( (wcslen( space ) + ARRAY_SIZE( object ) + 1 + size) * sizeof(WCHAR) ))) goto done;
    wcscpy( *ret, space );
    wcscat( *ret, object );
    pos = wcslen( *ret );
    (*ret)[pos++] = hashed ? 'H' : 'E';
    for (i = 0; i < size; i++) (*ret)[pos++] = encoded[i];
    (*ret)[pos] = 0;
    hr = S_OK;

done:
    free( encoded );
    free( url );
    return hr;
}

/* returns the upper case path of the URL with a slash at both ends */
static HRESULT get_pipe_path( const WS_STRING *str, BOOL client, WCHAR **path, ULONG *len )
{
    WS_NETPIPE_URL *url;
    WS_HEAP *heap;
    HRESULT hr;

    if ((hr = WsCreateHeap( 1 << 16, 0, NULL, 0, &heap, NULL )) != S_OK) return hr;
    if ((hr = WsDecodeUrl( str, 0, heap, (WS_URL **)&url, NULL )) != S_OK) goto done;

    if (url->url.scheme == WS_URL_NETPIPE_SCHEME_TYPE && url->portAsString.length)
    {
        hr = WS_E_INVALID_FORMAT;
        goto done;
    }
    if (client && (url->url.scheme != WS_URL_NETPIPE_SCHEME_TYPE ||
                   (url->host.length == 1 && (url->host.chars[0] == '+' || url->host.chars[0] == '*'))))
    {
        hr = WS_E_INVALID_ENDPOINT_URL;
        goto done;
    }

    if (!(*path = malloc( (url->path.length + 2) * sizeof(WCHAR) )))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    *len = 0;
    if (!url->path.length || url->path.chars[0] != '/') (*path)[(*len)++] = '/';
    if (url->path.length)
    {
        LCMapStringEx( LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, url->path.chars, url->path.length, *path + *len,
                       url->path.length, NULL, NULL, 0 );
        *len += url->path.length;
    }
    if ((*path)[*len - 1] != '/') (*path)[(*len)++] = '/';

done:
    WsFreeHeap( heap );
    return hr;
}

HRESULT pipe_publish( const WS_STRING *url, HANDLE *section, GUID *id )
{
    struct shared_name *shared;
    HRESULT hr;
    HANDLE mapping = NULL;
    WCHAR *path, *name;
    ULONG len;
    BOOL global;
    DWORD err;

    if ((hr = get_pipe_path( url, FALSE, &path, &len )) != S_OK) return hr;

    for (global = TRUE; ; global = FALSE)
    {
        if ((hr = shared_object_name( path, len, global, &name )) != S_OK) break;
        mapping = CreateFileMappingW( INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, SHARED_NAME_SIZE, name );
        err = GetLastError();
        TRACE( "%s: %p, error %lu\n", debugstr_w(name), mapping, err );
        free( name );

        if (mapping && err != ERROR_ALREADY_EXISTS) break;
        if (mapping)
        {
            CloseHandle( mapping );
            hr = WS_E_SECURITY_VERIFICATION_FAILURE;
            break;
        }
        if (!global || err != ERROR_ACCESS_DENIED)
        {
            hr = map_pipe_error( err );
            break;
        }
    }
    free( path );
    if (hr != S_OK) return hr;

    if (!(shared = MapViewOfFile( mapping, FILE_MAP_WRITE, 0, 0, sizeof(*shared) )))
    {
        hr = HRESULT_FROM_WIN32( GetLastError() );
        CloseHandle( mapping );
        return hr;
    }
    UuidCreate( id );
    shared->pipe = *id;
    InterlockedExchange( &shared->initialized, 1 );
    UnmapViewOfFile( shared );
    *section = mapping;
    return S_OK;
}

static HRESULT find_shared_name( const WCHAR *path, ULONG len, GUID *id )
{
    struct shared_name *shared;
    BOOL found = FALSE;
    HANDLE mapping;
    WCHAR *name;
    HRESULT hr;
    ULONG i;

    for (;;)
    {
        for (i = 0; i < 2; i++)
        {
            if ((hr = shared_object_name( path, len, !i, &name )) != S_OK) return hr;
            mapping = OpenFileMappingW( FILE_MAP_READ, FALSE, name );
            free( name );
            if (!mapping) continue;
            if ((shared = MapViewOfFile( mapping, FILE_MAP_READ, 0, 0, sizeof(*shared) )))
            {
                if ((found = ReadAcquire( &shared->initialized ) != 0)) *id = shared->pipe;
                UnmapViewOfFile( shared );
            }
            CloseHandle( mapping );
            if (found) return S_OK;
        }
        if (len == 1) return WS_E_ENDPOINT_NOT_FOUND;
        do len--; while (path[len - 1] != '/');
    }
}

static void pipe_path_from_guid( const GUID *id, WCHAR *path, ULONG len )
{
    swprintf( path, len, L"\\\\.\\pipe\\%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", id->Data1, id->Data2,
              id->Data3, id->Data4[0], id->Data4[1], id->Data4[2], id->Data4[3], id->Data4[4], id->Data4[5],
              id->Data4[6], id->Data4[7] );
}

HRESULT pipe_connect( struct pipe *pipe, const WS_STRING *url, ULONGLONG deadline )
{
    WCHAR *path, name[64];
    HRESULT hr;
    HANDLE handle;
    ULONG len;
    GUID id;
    DWORD err;

    assert( pipe->handle == INVALID_HANDLE_VALUE );
    if ((hr = get_pipe_path( url, TRUE, &path, &len )) != S_OK) return hr;

    while ((hr = find_shared_name( path, len, &id )) == S_OK)
    {
        pipe_path_from_guid( &id, name, ARRAY_SIZE(name) );
        handle = CreateFileW( name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL );
        if (handle != INVALID_HANDLE_VALUE)
        {
            pipe->handle = handle;
            break;
        }
        err = GetLastError();
        if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PIPE_BUSY)
        {
            hr = map_pipe_error( err );
            break;
        }
        if (!remaining_time( deadline ))
        {
            hr = WS_E_OPERATION_TIMED_OUT;
            break;
        }
        /* the listener creates the pipe only while it accepts, so there is nothing to wait on */
        if (WaitForSingleObject( pipe->cancel, PIPE_RETRY_INTERVAL ) == WAIT_OBJECT_0)
        {
            hr = WS_E_OPERATION_ABORTED;
            break;
        }
    }
    free( path );
    return hr;
}

HRESULT pipe_accept( struct pipe *pipe, const GUID *id, HANDLE cancel )
{
    OVERLAPPED ov = {0};
    WCHAR name[64];
    DWORD size, err;
    HRESULT hr;

    assert( pipe->handle == INVALID_HANDLE_VALUE );
    pipe_path_from_guid( id, name, ARRAY_SIZE(name) );
    pipe->handle = CreateNamedPipeW( name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                                     PIPE_TYPE_MESSAGE | PIPE_READMODE_BYTE | PIPE_REJECT_REMOTE_CLIENTS,
                                     PIPE_UNLIMITED_INSTANCES, PIPE_BUFFER_SIZE, PIPE_BUFFER_SIZE, 0, NULL );
    if (pipe->handle == INVALID_HANDLE_VALUE) return map_pipe_error( GetLastError() );

    if (!(ov.hEvent = CreateEventW( NULL, TRUE, FALSE, NULL ))) return HRESULT_FROM_WIN32( GetLastError() );
    err = ConnectNamedPipe( pipe->handle, &ov ) ? ERROR_SUCCESS : GetLastError();
    if (err == ERROR_PIPE_CONNECTED) hr = S_OK;
    else hr = finish_io( pipe, &ov, err, cancel, pipe_deadline( INFINITE ), &size );
    CloseHandle( ov.hEvent );
    return hr;
}
