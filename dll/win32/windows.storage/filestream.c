/*
 * PROJECT:     LiberNT Windows.Storage
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Random access streams over files and COM streams, and COM streams over them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "initguid.h"
#include "private.h"
#include "roapi.h"
#include "shcore.h"

WINE_DEFAULT_DEBUG_CHANNEL(storage);

/* Identifies the streams of this file to each other */
DEFINE_GUID(IID_stream_backend, 0x5c1f3c52, 0x0b7e, 0x4b0f, 0x9d, 0x2a, 0x61, 0x3f, 0x5e, 0x44, 0x8c, 0x17);

struct backend
{
    LONG ref;
    CRITICAL_SECTION cs;
    HANDLE file;
    IStream *stream;
    BOOL writable;
};

struct random_stream
{
    IRandomAccessStreamWithContentType IRandomAccessStreamWithContentType_iface;
    IRandomAccessStream IRandomAccessStream_iface;
    IInputStream IInputStream_iface;
    IOutputStream IOutputStream_iface;
    IContentTypeProvider IContentTypeProvider_iface;
    IClosable IClosable_iface;
    LONG ref;

    IUnknown *marshaler;
    struct backend *backend;
    WCHAR *content_type;
    UINT64 position;
    BOOL readable;
    BOOL writable;
    BOOL partial;
    BOOL closed;
};

static struct backend *backend_addref( struct backend *backend )
{
    InterlockedIncrement( &backend->ref );
    return backend;
}

static void backend_release( struct backend *backend )
{
    if (InterlockedDecrement( &backend->ref ))
        return;
    if (backend->file != INVALID_HANDLE_VALUE)
        CloseHandle( backend->file );
    if (backend->stream)
        IStream_Release( backend->stream );
    DeleteCriticalSection( &backend->cs );
    free( backend );
}

static struct backend *backend_create( HANDLE file, IStream *stream, BOOL writable )
{
    struct backend *backend;

    if (!(backend = calloc( 1, sizeof(*backend) )))
        return NULL;
    backend->ref = 1;
    backend->file = file;
    backend->writable = writable;
    if ((backend->stream = stream))
        IStream_AddRef( stream );
    InitializeCriticalSection( &backend->cs );
    return backend;
}

static HRESULT last_error(void)
{
    return HRESULT_FROM_WIN32( GetLastError() );
}

static HRESULT backend_get_size( struct backend *backend, UINT64 *size )
{
    LARGE_INTEGER value;
    STATSTG stat;
    HRESULT hr;

    if (!backend->stream)
    {
        if (!GetFileSizeEx( backend->file, &value ))
            return last_error();
        *size = value.QuadPart;
        return S_OK;
    }
    if (FAILED(hr = IStream_Stat( backend->stream, &stat, STATFLAG_NONAME )))
        return hr;
    *size = stat.cbSize.QuadPart;
    return S_OK;
}

static HRESULT backend_set_size( struct backend *backend, UINT64 size )
{
    FILE_END_OF_FILE_INFO info;
    ULARGE_INTEGER value;

    if (!backend->stream)
    {
        info.EndOfFile.QuadPart = size;
        return SetFileInformationByHandle( backend->file, FileEndOfFileInfo, &info, sizeof(info) ) ? S_OK : last_error();
    }
    value.QuadPart = size;
    return IStream_SetSize( backend->stream, value );
}

static HRESULT backend_transfer( struct backend *backend, UINT64 position, void *data, UINT32 count, BOOL write,
                                 UINT32 *transferred )
{
    LARGE_INTEGER offset;
    HRESULT hr = S_OK;
    ULONG done = 0;

    offset.QuadPart = position;
    EnterCriticalSection( &backend->cs );
    if (backend->stream)
    {
        if (SUCCEEDED(hr = IStream_Seek( backend->stream, offset, STREAM_SEEK_SET, NULL )))
            hr = write ? IStream_Write( backend->stream, data, count, &done ) : IStream_Read( backend->stream, data, count, &done );
    }
    else if (!SetFilePointerEx( backend->file, offset, NULL, FILE_BEGIN ) ||
             !(write ? WriteFile( backend->file, data, count, &done, NULL ) : ReadFile( backend->file, data, count, &done, NULL )))
    {
        hr = last_error();
    }
    LeaveCriticalSection( &backend->cs );
    *transferred = done;
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT random_stream_create( struct backend *backend, const WCHAR *content_type, UINT64 position, BOOL readable,
                                     BOOL writable, BOOL partial, struct random_stream **out );

static HRESULT get_marshaler( IUnknown *outer, IUnknown **marshaler, void **out )
{
    IUnknown *current = ReadPointerAcquire( (void *const volatile *)marshaler ), *created;
    HRESULT hr;

    *out = NULL;
    if (!current)
    {
        if (FAILED(hr = CoCreateFreeThreadedMarshaler( outer, &created )))
            return hr;
        if ((current = InterlockedCompareExchangePointer( (void **)marshaler, created, NULL )))
            IUnknown_Release( created );
        else
            current = created;
    }
    return IUnknown_QueryInterface( current, &IID_IMarshal, out );
}

static inline struct random_stream *impl_from_typed( IRandomAccessStreamWithContentType *iface )
{
    return CONTAINING_RECORD( iface, struct random_stream, IRandomAccessStreamWithContentType_iface );
}

static HRESULT WINAPI random_stream_QueryInterface( IRandomAccessStreamWithContentType *iface, REFIID iid, void **out )
{
    struct random_stream *impl = impl_from_typed( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) || IsEqualGUID( iid, &IID_IAgileObject ))
        *out = &impl->IRandomAccessStreamWithContentType_iface;
    else if (!impl->partial && IsEqualGUID( iid, &IID_IRandomAccessStreamWithContentType ))
        *out = &impl->IRandomAccessStreamWithContentType_iface;
    else if (!impl->partial && IsEqualGUID( iid, &IID_IRandomAccessStream ))
        *out = &impl->IRandomAccessStream_iface;
    else if (!impl->partial && IsEqualGUID( iid, &IID_IContentTypeProvider ))
        *out = &impl->IContentTypeProvider_iface;
    else if (impl->readable && IsEqualGUID( iid, &IID_IInputStream ))
        *out = &impl->IInputStream_iface;
    else if ((!impl->partial || impl->writable) && IsEqualGUID( iid, &IID_IOutputStream ))
        *out = &impl->IOutputStream_iface;
    else if (IsEqualGUID( iid, &IID_IClosable ))
        *out = &impl->IClosable_iface;
    else if (!impl->partial && IsEqualGUID( iid, &IID_stream_backend ))
    {
        *out = impl;
        return S_OK;
    }
    else if (IsEqualGUID( iid, &IID_IMarshal ))
    {
        return get_marshaler( (IUnknown *)iface, &impl->marshaler, out );
    }
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }

    IRandomAccessStreamWithContentType_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI random_stream_AddRef( IRandomAccessStreamWithContentType *iface )
{
    return InterlockedIncrement( &impl_from_typed( iface )->ref );
}

static ULONG WINAPI random_stream_Release( IRandomAccessStreamWithContentType *iface )
{
    struct random_stream *impl = impl_from_typed( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        if (impl->backend)
            backend_release( impl->backend );
        if (impl->marshaler)
            IUnknown_Release( impl->marshaler );
        free( impl->content_type );
        free( impl );
    }
    return ref;
}

static HRESULT WINAPI random_stream_GetIids( IRandomAccessStreamWithContentType *iface, ULONG *count, IID **iids )
{
    struct random_stream *impl = impl_from_typed( iface );
    const IID *list[] = { &IID_IRandomAccessStreamWithContentType, &IID_IRandomAccessStream, &IID_IInputStream,
                          &IID_IOutputStream, &IID_IContentTypeProvider, &IID_IClosable };
    const IID *part[] = { impl->readable ? &IID_IInputStream : &IID_IOutputStream, &IID_IClosable };
    ULONG i, total = impl->partial ? ARRAY_SIZE(part) : ARRAY_SIZE(list);

    if (!(*iids = CoTaskMemAlloc( total * sizeof(**iids) )))
        return E_OUTOFMEMORY;
    for (i = 0; i < total; i++)
        (*iids)[i] = impl->partial ? *part[i] : *list[i];
    *count = total;
    return S_OK;
}

static HRESULT WINAPI random_stream_GetRuntimeClassName( IRandomAccessStreamWithContentType *iface, HSTRING *name )
{
    static const WCHAR file_name[] = L"Windows.Storage.Streams.FileRandomAccessStream";
    static const WCHAR stream_name[] = L"Windows.Storage.Streams.RandomAccessStreamOverStream";
    struct random_stream *impl = impl_from_typed( iface );
    const WCHAR *text = impl->backend && impl->backend->stream ? stream_name : file_name;

    return WindowsCreateString( text, wcslen( text ), name );
}

static HRESULT WINAPI random_stream_GetTrustLevel( IRandomAccessStreamWithContentType *iface, TrustLevel *level )
{
    *level = BaseTrust;
    return S_OK;
}

static const struct IRandomAccessStreamWithContentTypeVtbl random_stream_vtbl =
{
    random_stream_QueryInterface,
    random_stream_AddRef,
    random_stream_Release,
    random_stream_GetIids,
    random_stream_GetRuntimeClassName,
    random_stream_GetTrustLevel,
};

DEFINE_IINSPECTABLE( random_access, IRandomAccessStream, struct random_stream, IRandomAccessStreamWithContentType_iface )

static HRESULT WINAPI random_access_get_Size( IRandomAccessStream *iface, UINT64 *value )
{
    struct random_stream *impl = impl_from_IRandomAccessStream( iface );

    *value = 0;
    return impl->closed ? RO_E_CLOSED : backend_get_size( impl->backend, value );
}

static HRESULT WINAPI random_access_put_Size( IRandomAccessStream *iface, UINT64 value )
{
    struct random_stream *impl = impl_from_IRandomAccessStream( iface );

    if (impl->closed)
        return RO_E_CLOSED;
    return impl->writable ? backend_set_size( impl->backend, value ) : S_OK;
}

static HRESULT get_part( struct random_stream *impl, UINT64 position, BOOL input, REFIID iid, void **out )
{
    struct random_stream *part;
    HRESULT hr;

    *out = NULL;
    if (impl->closed)
        return RO_E_CLOSED;
    if (!input && !impl->writable)
        return E_ACCESSDENIED;
    if (FAILED(hr = random_stream_create( impl->backend, NULL, position, input, !input, TRUE, &part )))
        return hr;
    hr = random_stream_QueryInterface( &part->IRandomAccessStreamWithContentType_iface, iid, out );
    random_stream_Release( &part->IRandomAccessStreamWithContentType_iface );
    return hr;
}

static HRESULT WINAPI random_access_GetInputStreamAt( IRandomAccessStream *iface, UINT64 position, IInputStream **stream )
{
    return get_part( impl_from_IRandomAccessStream( iface ), position, TRUE, &IID_IInputStream, (void **)stream );
}

static HRESULT WINAPI random_access_GetOutputStreamAt( IRandomAccessStream *iface, UINT64 position, IOutputStream **stream )
{
    return get_part( impl_from_IRandomAccessStream( iface ), position, FALSE, &IID_IOutputStream, (void **)stream );
}

static HRESULT WINAPI random_access_get_Position( IRandomAccessStream *iface, UINT64 *value )
{
    struct random_stream *impl = impl_from_IRandomAccessStream( iface );

    *value = impl->closed ? 0 : impl->position;
    return impl->closed ? RO_E_CLOSED : S_OK;
}

static HRESULT WINAPI random_access_Seek( IRandomAccessStream *iface, UINT64 position )
{
    struct random_stream *impl = impl_from_IRandomAccessStream( iface );

    if (impl->closed)
        return RO_E_CLOSED;
    impl->position = position;
    return S_OK;
}

static HRESULT WINAPI random_access_CloneStream( IRandomAccessStream *iface, IRandomAccessStream **stream )
{
    struct random_stream *impl = impl_from_IRandomAccessStream( iface );
    struct random_stream *clone;
    HRESULT hr;

    *stream = NULL;
    if (impl->closed)
        return RO_E_CLOSED;
    hr = random_stream_create( impl->backend, impl->content_type, 0, TRUE, impl->writable, FALSE, &clone );
    if (SUCCEEDED(hr))
        *stream = &clone->IRandomAccessStream_iface;
    return hr;
}

static HRESULT WINAPI random_access_get_CanRead( IRandomAccessStream *iface, BOOLEAN *value )
{
    struct random_stream *impl = impl_from_IRandomAccessStream( iface );

    *value = !impl->closed;
    return impl->closed ? RO_E_CLOSED : S_OK;
}

static HRESULT WINAPI random_access_get_CanWrite( IRandomAccessStream *iface, BOOLEAN *value )
{
    struct random_stream *impl = impl_from_IRandomAccessStream( iface );

    *value = !impl->closed && impl->writable;
    return impl->closed ? RO_E_CLOSED : S_OK;
}

static const struct IRandomAccessStreamVtbl random_access_vtbl =
{
    random_access_QueryInterface,
    random_access_AddRef,
    random_access_Release,
    random_access_GetIids,
    random_access_GetRuntimeClassName,
    random_access_GetTrustLevel,
    random_access_get_Size,
    random_access_put_Size,
    random_access_GetInputStreamAt,
    random_access_GetOutputStreamAt,
    random_access_get_Position,
    random_access_Seek,
    random_access_CloneStream,
    random_access_get_CanRead,
    random_access_get_CanWrite,
};

DEFINE_IINSPECTABLE( content_type, IContentTypeProvider, struct random_stream, IRandomAccessStreamWithContentType_iface )

static HRESULT WINAPI content_type_get_ContentType( IContentTypeProvider *iface, HSTRING *value )
{
    struct random_stream *impl = impl_from_IContentTypeProvider( iface );
    const WCHAR *text = impl->content_type ? impl->content_type : L"";

    return WindowsCreateString( text, wcslen( text ), value );
}

static const struct IContentTypeProviderVtbl content_type_vtbl =
{
    content_type_QueryInterface,
    content_type_AddRef,
    content_type_Release,
    content_type_GetIids,
    content_type_GetRuntimeClassName,
    content_type_GetTrustLevel,
    content_type_get_ContentType,
};

DEFINE_IINSPECTABLE( closable, IClosable, struct random_stream, IRandomAccessStreamWithContentType_iface )

static HRESULT WINAPI closable_Close( IClosable *iface )
{
    impl_from_IClosable( iface )->closed = TRUE;
    return S_OK;
}

static const struct IClosableVtbl closable_vtbl =
{
    closable_QueryInterface,
    closable_AddRef,
    closable_Release,
    closable_GetIids,
    closable_GetRuntimeClassName,
    closable_GetTrustLevel,
    closable_Close,
};

static HRESULT get_buffer_data( IBuffer *buffer, BYTE **data )
{
    IBufferByteAccess *access;
    HRESULT hr;

    if (FAILED(hr = IBuffer_QueryInterface( buffer, &IID_IBufferByteAccess, (void **)&access )))
        return hr;
    hr = IBufferByteAccess_Buffer( access, data );
    IBufferByteAccess_Release( access );
    return hr;
}

struct transfer_params
{
    IUnknown IUnknown_iface;
    LONG ref;
    IBuffer *buffer;
    UINT32 count;
};

static void transfer_params_destroy( struct transfer_params *params )
{
    IBuffer_Release( params->buffer );
    free( params );
}

DEFINE_ASYNC_PARAMS( transfer_params )

DEFINE_IINSPECTABLE( input, IInputStream, struct random_stream, IRandomAccessStreamWithContentType_iface )

static HRESULT input_async( IUnknown *invoker, IUnknown *param, PROPVARIANT *result, BOOL called_async )
{
    struct random_stream *impl = impl_from_IInputStream( (IInputStream *)invoker );
    struct transfer_params *params = transfer_params_from_IUnknown( param );
    UINT32 done;
    BYTE *data;
    HRESULT hr;

    if (FAILED(hr = get_buffer_data( params->buffer, &data )) ||
        FAILED(hr = backend_transfer( impl->backend, impl->position, data, params->count, FALSE, &done )) ||
        FAILED(hr = IBuffer_put_Length( params->buffer, done )))
    {
        return hr;
    }
    impl->position += done;
    result->vt = VT_UNKNOWN;
    result->punkVal = (IUnknown *)params->buffer;
    IUnknown_AddRef( result->punkVal );
    return S_OK;
}

static HRESULT WINAPI input_ReadAsync( IInputStream *iface, IBuffer *buffer, UINT32 count, InputStreamOptions options,
                                       IAsyncOperationWithProgress_IBuffer_UINT32 **operation )
{
    struct random_stream *impl = impl_from_IInputStream( iface );
    struct transfer_params *params;
    UINT32 capacity;
    HRESULT hr;

    *operation = NULL;
    if (!buffer)
        return E_POINTER;
    if (impl->closed)
        return RO_E_CLOSED;
    if (FAILED(hr = IBuffer_get_Capacity( buffer, &capacity )))
        return hr;
    if (capacity < count)
        return E_INVALIDARG;
    if (!(params = transfer_params_alloc()))
        return E_OUTOFMEMORY;
    params->buffer = buffer;
    params->count = count;
    IBuffer_AddRef( buffer );
    hr = async_operation_buffer_uint32_create( (IUnknown *)iface, &params->IUnknown_iface, input_async, operation );
    IUnknown_Release( &params->IUnknown_iface );
    return hr;
}

static const struct IInputStreamVtbl input_vtbl =
{
    input_QueryInterface,
    input_AddRef,
    input_Release,
    input_GetIids,
    input_GetRuntimeClassName,
    input_GetTrustLevel,
    input_ReadAsync,
};

DEFINE_IINSPECTABLE( output, IOutputStream, struct random_stream, IRandomAccessStreamWithContentType_iface )

static HRESULT output_async( IUnknown *invoker, IUnknown *param, PROPVARIANT *result, BOOL called_async )
{
    struct random_stream *impl = impl_from_IOutputStream( (IOutputStream *)invoker );
    IBuffer *buffer = (IBuffer *)param;
    UINT32 length, done;
    BYTE *data;
    HRESULT hr;

    if (FAILED(hr = IBuffer_get_Length( buffer, &length )) || FAILED(hr = get_buffer_data( buffer, &data )) ||
        FAILED(hr = backend_transfer( impl->backend, impl->position, data, length, TRUE, &done )))
    {
        return hr;
    }
    impl->position += done;
    result->vt = VT_UI4;
    result->ulVal = done;
    return S_OK;
}

static HRESULT WINAPI output_WriteAsync( IOutputStream *iface, IBuffer *buffer, IAsyncOperationWithProgress_UINT32_UINT32 **operation )
{
    struct random_stream *impl = impl_from_IOutputStream( iface );

    *operation = NULL;
    if (!buffer)
        return E_POINTER;
    if (impl->closed)
        return RO_E_CLOSED;
    if (!impl->writable)
        return E_ACCESSDENIED;
    return async_operation_uint32_uint32_create( (IUnknown *)iface, (IUnknown *)buffer, output_async, operation );
}

struct flush_operation
{
    IAsyncOperation_boolean IAsyncOperation_boolean_iface;
    IAsyncInfo IAsyncInfo_iface;
    LONG ref;
    IAsyncOperationCompletedHandler_boolean *handler;
    HRESULT result;
};

static inline struct flush_operation *impl_from_IAsyncOperation_boolean( IAsyncOperation_boolean *iface )
{
    return CONTAINING_RECORD( iface, struct flush_operation, IAsyncOperation_boolean_iface );
}

static HRESULT WINAPI flush_operation_QueryInterface( IAsyncOperation_boolean *iface, REFIID iid, void **out )
{
    struct flush_operation *impl = impl_from_IAsyncOperation_boolean( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) || IsEqualGUID( iid, &IID_IAsyncOperation_boolean ))
        *out = iface;
    else if (IsEqualGUID( iid, &IID_IAsyncInfo ))
        *out = &impl->IAsyncInfo_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    IAsyncOperation_boolean_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI flush_operation_AddRef( IAsyncOperation_boolean *iface )
{
    return InterlockedIncrement( &impl_from_IAsyncOperation_boolean( iface )->ref );
}

static ULONG WINAPI flush_operation_Release( IAsyncOperation_boolean *iface )
{
    struct flush_operation *impl = impl_from_IAsyncOperation_boolean( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        if (impl->handler)
            IAsyncOperationCompletedHandler_boolean_Release( impl->handler );
        free( impl );
    }
    return ref;
}

static HRESULT WINAPI flush_operation_GetIids( IAsyncOperation_boolean *iface, ULONG *count, IID **iids )
{
    if (!(*iids = CoTaskMemAlloc( sizeof(**iids) )))
        return E_OUTOFMEMORY;
    **iids = IID_IAsyncOperation_boolean;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI flush_operation_GetRuntimeClassName( IAsyncOperation_boolean *iface, HSTRING *name )
{
    static const WCHAR text[] = L"Windows.Foundation.IAsyncOperation`1<Boolean>";

    return WindowsCreateString( text, ARRAY_SIZE(text) - 1, name );
}

static HRESULT WINAPI flush_operation_GetTrustLevel( IAsyncOperation_boolean *iface, TrustLevel *level )
{
    *level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI flush_operation_put_Completed( IAsyncOperation_boolean *iface,
                                                     IAsyncOperationCompletedHandler_boolean *handler )
{
    struct flush_operation *impl = impl_from_IAsyncOperation_boolean( iface );

    if (!handler)
        return S_OK;
    if (InterlockedCompareExchangePointer( (void **)&impl->handler, handler, NULL ))
        return E_ILLEGAL_DELEGATE_ASSIGNMENT;
    IAsyncOperationCompletedHandler_boolean_AddRef( handler );
    IAsyncOperationCompletedHandler_boolean_Invoke( handler, iface, FAILED(impl->result) ? Error : Completed );
    return S_OK;
}

static HRESULT WINAPI flush_operation_get_Completed( IAsyncOperation_boolean *iface,
                                                     IAsyncOperationCompletedHandler_boolean **handler )
{
    struct flush_operation *impl = impl_from_IAsyncOperation_boolean( iface );

    if ((*handler = impl->handler))
        IAsyncOperationCompletedHandler_boolean_AddRef( *handler );
    return S_OK;
}

static HRESULT WINAPI flush_operation_GetResults( IAsyncOperation_boolean *iface, boolean *result )
{
    struct flush_operation *impl = impl_from_IAsyncOperation_boolean( iface );

    *result = SUCCEEDED(impl->result);
    return impl->result;
}

static const struct IAsyncOperation_booleanVtbl flush_operation_vtbl =
{
    flush_operation_QueryInterface,
    flush_operation_AddRef,
    flush_operation_Release,
    flush_operation_GetIids,
    flush_operation_GetRuntimeClassName,
    flush_operation_GetTrustLevel,
    flush_operation_put_Completed,
    flush_operation_get_Completed,
    flush_operation_GetResults,
};

DEFINE_IINSPECTABLE( flush_info, IAsyncInfo, struct flush_operation, IAsyncOperation_boolean_iface )

static HRESULT WINAPI flush_info_get_Id( IAsyncInfo *iface, UINT32 *id )
{
    *id = 1;
    return S_OK;
}

static HRESULT WINAPI flush_info_get_Status( IAsyncInfo *iface, AsyncStatus *status )
{
    *status = FAILED(impl_from_IAsyncInfo( iface )->result) ? Error : Completed;
    return S_OK;
}

static HRESULT WINAPI flush_info_get_ErrorCode( IAsyncInfo *iface, HRESULT *code )
{
    *code = impl_from_IAsyncInfo( iface )->result;
    return S_OK;
}

static HRESULT WINAPI flush_info_Cancel( IAsyncInfo *iface )
{
    return S_OK;
}

static HRESULT WINAPI flush_info_Close( IAsyncInfo *iface )
{
    return S_OK;
}

static const struct IAsyncInfoVtbl flush_info_vtbl =
{
    flush_info_QueryInterface,
    flush_info_AddRef,
    flush_info_Release,
    flush_info_GetIids,
    flush_info_GetRuntimeClassName,
    flush_info_GetTrustLevel,
    flush_info_get_Id,
    flush_info_get_Status,
    flush_info_get_ErrorCode,
    flush_info_Cancel,
    flush_info_Close,
};

static HRESULT WINAPI output_FlushAsync( IOutputStream *iface, IAsyncOperation_boolean **operation )
{
    struct random_stream *impl = impl_from_IOutputStream( iface );
    struct flush_operation *flush;

    *operation = NULL;
    if (impl->closed)
        return RO_E_CLOSED;
    if (!(flush = calloc( 1, sizeof(*flush) )))
        return E_OUTOFMEMORY;
    flush->IAsyncOperation_boolean_iface.lpVtbl = &flush_operation_vtbl;
    flush->IAsyncInfo_iface.lpVtbl = &flush_info_vtbl;
    flush->ref = 1;
    if (impl->backend->stream)
        flush->result = IStream_Commit( impl->backend->stream, STGC_DEFAULT );
    else if (impl->writable && !FlushFileBuffers( impl->backend->file ))
        flush->result = last_error();
    *operation = &flush->IAsyncOperation_boolean_iface;
    return S_OK;
}

static const struct IOutputStreamVtbl output_vtbl =
{
    output_QueryInterface,
    output_AddRef,
    output_Release,
    output_GetIids,
    output_GetRuntimeClassName,
    output_GetTrustLevel,
    output_WriteAsync,
    output_FlushAsync,
};

static HRESULT random_stream_create( struct backend *backend, const WCHAR *content_type, UINT64 position, BOOL readable,
                                     BOOL writable, BOOL partial, struct random_stream **out )
{
    struct random_stream *impl;

    *out = NULL;
    if (!(impl = calloc( 1, sizeof(*impl) )))
        return E_OUTOFMEMORY;

    impl->IRandomAccessStreamWithContentType_iface.lpVtbl = &random_stream_vtbl;
    impl->IRandomAccessStream_iface.lpVtbl = &random_access_vtbl;
    impl->IInputStream_iface.lpVtbl = &input_vtbl;
    impl->IOutputStream_iface.lpVtbl = &output_vtbl;
    impl->IContentTypeProvider_iface.lpVtbl = &content_type_vtbl;
    impl->IClosable_iface.lpVtbl = &closable_vtbl;
    impl->ref = 1;
    impl->backend = backend_addref( backend );
    impl->position = position;
    impl->readable = readable;
    impl->writable = writable;
    impl->partial = partial;
    if (content_type && !(impl->content_type = _wcsdup( content_type )))
    {
        random_stream_Release( &impl->IRandomAccessStreamWithContentType_iface );
        return E_OUTOFMEMORY;
    }
    *out = impl;
    return S_OK;
}

static void query_content_type( const WCHAR *path, WCHAR *type, DWORD size )
{
    const WCHAR *extension = wcsrchr( path, '.' );

    type[0] = 0;
    if (!extension || wcspbrk( extension, L"\\/" ) ||
        RegGetValueW( HKEY_CLASSES_ROOT, extension, L"Content Type", RRF_RT_REG_SZ, NULL, type, &size ))
    {
        type[0] = 0;
    }
}

static HRESULT create_random_stream( struct backend *backend, const WCHAR *content_type, REFIID iid, void **out )
{
    struct random_stream *stream;
    HRESULT hr;

    *out = NULL;
    if (!backend)
        return E_OUTOFMEMORY;
    hr = random_stream_create( backend, content_type, 0, TRUE, backend->writable, FALSE, &stream );
    backend_release( backend );
    if (FAILED(hr))
        return hr;
    hr = random_stream_QueryInterface( &stream->IRandomAccessStreamWithContentType_iface, iid, out );
    random_stream_Release( &stream->IRandomAccessStreamWithContentType_iface );
    return hr;
}

HRESULT WINAPI StorageCreateRandomAccessStreamOnFile( const WCHAR *path, DWORD mode, REFIID iid, void **out )
{
    DWORD access = GENERIC_READ, share = FILE_SHARE_READ | FILE_SHARE_DELETE;
    BOOL writable = mode != FileAccessMode_Read;
    struct backend *backend;
    WCHAR type[128];
    HANDLE file;

    TRACE( "path %s, mode %#lx, iid %s, out %p.\n", debugstr_w( path ), mode, debugstr_guid( iid ), out );

    *out = NULL;
    if (writable)
        access |= GENERIC_WRITE;
    else
        share |= FILE_SHARE_WRITE;
    file = CreateFileW( path, access, share, NULL, OPEN_EXISTING, 0, NULL );
    if (file == INVALID_HANDLE_VALUE)
        return last_error();
    if (!(backend = backend_create( file, NULL, writable )))
    {
        CloseHandle( file );
        return E_OUTOFMEMORY;
    }
    query_content_type( path, type, sizeof(type) );
    return create_random_stream( backend, type, iid, out );
}

HRESULT WINAPI StorageCreateRandomAccessStreamOverStream( IStream *stream, DWORD options, REFIID iid, void **out )
{
    LARGE_INTEGER start = {{0}};
    STATSTG stat;
    HRESULT hr;

    TRACE( "stream %p, options %#lx, iid %s, out %p.\n", stream, options, debugstr_guid( iid ), out );

    *out = NULL;
    if (FAILED(hr = IStream_Stat( stream, &stat, STATFLAG_NONAME )) ||
        FAILED(hr = IStream_Seek( stream, start, STREAM_SEEK_SET, NULL )))
        return hr;
    return create_random_stream( backend_create( INVALID_HANDLE_VALUE, stream, (stat.grfMode & (STGM_WRITE | STGM_READWRITE)) != 0 ),
                                 NULL, iid, out );
}

struct com_stream
{
    IStream IStream_iface;
    LONG ref;
    IUnknown *marshaler;
    struct backend *backend;
    UINT64 position;
    IRandomAccessStream *source;
};

static inline struct com_stream *impl_from_IStream( IStream *iface )
{
    return CONTAINING_RECORD( iface, struct com_stream, IStream_iface );
}

static HRESULT WINAPI com_stream_QueryInterface( IStream *iface, REFIID iid, void **out )
{
    struct com_stream *impl = impl_from_IStream( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IStream ) ||
        (impl->backend && (IsEqualGUID( iid, &IID_IInspectable ) || IsEqualGUID( iid, &IID_IAgileObject ))))
    {
        *out = iface;
        IStream_AddRef( iface );
        return S_OK;
    }
    if (impl->backend && IsEqualGUID( iid, &IID_IMarshal ))
        return get_marshaler( (IUnknown *)iface, &impl->marshaler, out );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI com_stream_AddRef( IStream *iface )
{
    return InterlockedIncrement( &impl_from_IStream( iface )->ref );
}

static ULONG WINAPI com_stream_Release( IStream *iface )
{
    struct com_stream *impl = impl_from_IStream( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        if (impl->backend)
            backend_release( impl->backend );
        if (impl->source)
            IRandomAccessStream_Release( impl->source );
        if (impl->marshaler)
            IUnknown_Release( impl->marshaler );
        free( impl );
    }
    return ref;
}

struct completion
{
    IUnknown IUnknown_iface;
    HRESULT (WINAPI *invoke)( struct completion *completion, IInspectable *operation, AsyncStatus status );
    HANDLE event;
};

static HRESULT WINAPI completion_QueryInterface( struct completion *completion, REFIID iid, void **out )
{
    if (IsEqualGUID( iid, &IID_IMarshal ))
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    *out = completion;
    return S_OK;
}

static ULONG WINAPI completion_AddRef( struct completion *completion )
{
    return 2;
}

static ULONG WINAPI completion_Release( struct completion *completion )
{
    return 1;
}

static HRESULT WINAPI completion_Invoke( struct completion *completion, IInspectable *operation, AsyncStatus status )
{
    SetEvent( completion->event );
    return S_OK;
}

static const struct
{
    HRESULT (WINAPI *QueryInterface)( struct completion *, REFIID, void ** );
    ULONG (WINAPI *AddRef)( struct completion * );
    ULONG (WINAPI *Release)( struct completion * );
    HRESULT (WINAPI *Invoke)( struct completion *, IInspectable *, AsyncStatus );
} completion_vtbl = { completion_QueryInterface, completion_AddRef, completion_Release, completion_Invoke };

static HRESULT create_buffer( UINT32 capacity, IBuffer **buffer )
{
    IBufferFactory *factory;
    HSTRING_HEADER header;
    HSTRING name;
    HRESULT hr;

    if (FAILED(hr = WindowsCreateStringReference( RuntimeClass_Windows_Storage_Streams_Buffer,
                                                  ARRAY_SIZE(RuntimeClass_Windows_Storage_Streams_Buffer) - 1, &header, &name )) ||
        FAILED(hr = RoGetActivationFactory( name, &IID_IBufferFactory, (void **)&factory )))
    {
        return hr;
    }
    hr = IBufferFactory_Create( factory, capacity, buffer );
    IBufferFactory_Release( factory );
    return hr;
}

static HRESULT source_read( IRandomAccessStream *source, void *data, UINT32 count, UINT32 *done )
{
    IAsyncOperationWithProgress_IBuffer_UINT32 *operation = NULL;
    struct completion completion = { { (const IUnknownVtbl *)&completion_vtbl } };
    IBuffer *buffer = NULL, *filled = NULL;
    IInputStream *input = NULL;
    BYTE *bytes;
    HRESULT hr;

    *done = 0;
    if (!(completion.event = CreateEventW( NULL, TRUE, FALSE, NULL )))
        return last_error();
    if (SUCCEEDED(hr = create_buffer( count, &buffer )) &&
        SUCCEEDED(hr = IRandomAccessStream_QueryInterface( source, &IID_IInputStream, (void **)&input )) &&
        SUCCEEDED(hr = IInputStream_ReadAsync( input, buffer, count, InputStreamOptions_None, &operation )) &&
        SUCCEEDED(hr = IAsyncOperationWithProgress_IBuffer_UINT32_put_Completed( operation, (void *)&completion )))
    {
        WaitForSingleObject( completion.event, INFINITE );
        if (SUCCEEDED(hr = IAsyncOperationWithProgress_IBuffer_UINT32_GetResults( operation, &filled )) && filled &&
            SUCCEEDED(hr = IBuffer_get_Length( filled, done )) && SUCCEEDED(hr = get_buffer_data( filled, &bytes )))
        {
            *done = min( *done, count );
            memcpy( data, bytes, *done );
        }
    }
    if (filled) IBuffer_Release( filled );
    if (operation) IAsyncOperationWithProgress_IBuffer_UINT32_Release( operation );
    if (input) IInputStream_Release( input );
    if (buffer) IBuffer_Release( buffer );
    CloseHandle( completion.event );
    return hr;
}

static HRESULT source_write( IRandomAccessStream *source, const void *data, UINT32 count, UINT32 *done )
{
    IAsyncOperationWithProgress_UINT32_UINT32 *operation = NULL;
    struct completion completion = { { (const IUnknownVtbl *)&completion_vtbl } };
    IOutputStream *output = NULL;
    IBuffer *buffer = NULL;
    BYTE *bytes;
    HRESULT hr;

    *done = 0;
    if (!(completion.event = CreateEventW( NULL, TRUE, FALSE, NULL )))
        return last_error();
    if (SUCCEEDED(hr = create_buffer( count, &buffer )) && SUCCEEDED(hr = get_buffer_data( buffer, &bytes )))
    {
        memcpy( bytes, data, count );
        if (SUCCEEDED(hr = IBuffer_put_Length( buffer, count )) &&
            SUCCEEDED(hr = IRandomAccessStream_QueryInterface( source, &IID_IOutputStream, (void **)&output )) &&
            SUCCEEDED(hr = IOutputStream_WriteAsync( output, buffer, &operation )) &&
            SUCCEEDED(hr = IAsyncOperationWithProgress_UINT32_UINT32_put_Completed( operation, (void *)&completion )))
        {
            WaitForSingleObject( completion.event, INFINITE );
            hr = IAsyncOperationWithProgress_UINT32_UINT32_GetResults( operation, done );
        }
    }
    if (operation) IAsyncOperationWithProgress_UINT32_UINT32_Release( operation );
    if (output) IOutputStream_Release( output );
    if (buffer) IBuffer_Release( buffer );
    CloseHandle( completion.event );
    return hr;
}

static HRESULT WINAPI com_stream_Read( IStream *iface, void *data, ULONG count, ULONG *read )
{
    struct com_stream *impl = impl_from_IStream( iface );
    UINT32 done = 0;
    HRESULT hr = S_OK;

    if (read)
        *read = 0;
    if (!impl->backend && !data)
        return E_INVALIDARG;
    if (count)
    {
        if (impl->backend)
        {
            if (SUCCEEDED(hr = backend_transfer( impl->backend, impl->position, data, count, FALSE, &done )))
                impl->position += done;
        }
        else
        {
            hr = source_read( impl->source, data, count, &done );
        }
        if (FAILED(hr))
            return hr;
    }
    if (read)
        *read = done;
    return done == count || (impl->backend && done) ? S_OK : S_FALSE;
}

static HRESULT WINAPI com_stream_Write( IStream *iface, const void *data, ULONG count, ULONG *written )
{
    struct com_stream *impl = impl_from_IStream( iface );
    UINT32 done = 0;
    HRESULT hr;

    if (written)
        *written = 0;
    if (impl->backend)
        return STG_E_ACCESSDENIED;
    if (!data)
        return E_INVALIDARG;
    hr = source_write( impl->source, data, count, &done );
    if (written)
        *written = done;
    return hr;
}

static HRESULT com_stream_get_size( struct com_stream *impl, UINT64 *size )
{
    return impl->backend ? backend_get_size( impl->backend, size ) : IRandomAccessStream_get_Size( impl->source, size );
}

static HRESULT WINAPI com_stream_Seek( IStream *iface, LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER *position )
{
    struct com_stream *impl = impl_from_IStream( iface );
    UINT64 base = 0, size = 0;
    HRESULT hr;

    if (position)
        position->QuadPart = 0;
    switch (origin)
    {
        case STREAM_SEEK_SET:
            break;
        case STREAM_SEEK_CUR:
            if (impl->backend)
                base = impl->position;
            else if (FAILED(hr = IRandomAccessStream_get_Position( impl->source, &base )))
                return hr;
            break;
        case STREAM_SEEK_END:
            if (FAILED(hr = com_stream_get_size( impl, &base )))
                return hr;
            break;
        default:
            return impl->backend ? STG_E_INVALIDPARAMETER : E_INVALIDARG;
    }

    base += move.QuadPart;
    if (impl->backend)
    {
        if (FAILED(hr = com_stream_get_size( impl, &size )))
            return hr;
        if (base > size)
            return STG_E_INVALIDFUNCTION;
        impl->position = base;
    }
    else if (FAILED(hr = IRandomAccessStream_Seek( impl->source, base )))
    {
        return hr;
    }
    if (position)
        position->QuadPart = base;
    return S_OK;
}

static HRESULT WINAPI com_stream_SetSize( IStream *iface, ULARGE_INTEGER size )
{
    struct com_stream *impl = impl_from_IStream( iface );

    return impl->backend ? STG_E_ACCESSDENIED : IRandomAccessStream_put_Size( impl->source, size.QuadPart );
}

static HRESULT WINAPI com_stream_CopyTo( IStream *iface, IStream *target, ULARGE_INTEGER count, ULARGE_INTEGER *read,
                                         ULARGE_INTEGER *written )
{
    UINT64 total_read = 0, total_written = 0;
    ULONG chunk, done;
    BYTE data[4096];
    HRESULT hr = S_OK;

    if (!target)
        return STG_E_INVALIDPOINTER;
    while (count.QuadPart)
    {
        chunk = min( count.QuadPart, sizeof(data) );
        if (FAILED(hr = IStream_Read( iface, data, chunk, &done )) || !done)
            break;
        total_read += done;
        count.QuadPart -= done;
        chunk = done;
        if (FAILED(hr = IStream_Write( target, data, chunk, &done )))
            break;
        total_written += done;
        if (done < chunk)
            break;
    }
    if (read) read->QuadPart = total_read;
    if (written) written->QuadPart = total_written;
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT WINAPI com_stream_Commit( IStream *iface, DWORD flags )
{
    return impl_from_IStream( iface )->backend ? E_NOTIMPL : S_OK;
}

static HRESULT WINAPI com_stream_Revert( IStream *iface )
{
    return E_NOTIMPL;
}

static HRESULT WINAPI com_stream_LockRegion( IStream *iface, ULARGE_INTEGER offset, ULARGE_INTEGER count, DWORD type )
{
    return E_NOTIMPL;
}

static HRESULT WINAPI com_stream_UnlockRegion( IStream *iface, ULARGE_INTEGER offset, ULARGE_INTEGER count, DWORD type )
{
    return E_NOTIMPL;
}

static HRESULT WINAPI com_stream_Stat( IStream *iface, STATSTG *stat, DWORD flags )
{
    struct com_stream *impl = impl_from_IStream( iface );
    BOOLEAN writable = FALSE;
    UINT64 size;
    HRESULT hr;

    memset( stat, 0, sizeof(*stat) );
    if (FAILED(hr = com_stream_get_size( impl, &size )))
        return hr;
    if (impl->backend && !(flags & STATFLAG_NONAME))
    {
        if (!(stat->pwcsName = CoTaskMemAlloc( sizeof(WCHAR) )))
            return E_OUTOFMEMORY;
        stat->pwcsName[0] = 0;
    }
    if (impl->source)
        IRandomAccessStream_get_CanWrite( impl->source, &writable );
    stat->type = STGTY_STREAM;
    stat->cbSize.QuadPart = size;
    stat->grfMode = writable ? STGM_READWRITE | STGM_SHARE_DENY_WRITE : STGM_READ;
    return S_OK;
}

static HRESULT WINAPI com_stream_Clone( IStream *iface, IStream **stream )
{
    return E_NOTIMPL;
}

static const IStreamVtbl com_stream_vtbl =
{
    com_stream_QueryInterface,
    com_stream_AddRef,
    com_stream_Release,
    com_stream_Read,
    com_stream_Write,
    com_stream_Seek,
    com_stream_SetSize,
    com_stream_CopyTo,
    com_stream_Commit,
    com_stream_Revert,
    com_stream_LockRegion,
    com_stream_UnlockRegion,
    com_stream_Stat,
    com_stream_Clone,
};

HRESULT WINAPI StorageCreateStreamOverRandomAccessStream( IUnknown *random_access, REFIID iid, void **out )
{
    struct random_stream *own = NULL;
    IRandomAccessStream *source;
    struct com_stream *impl;
    HRESULT hr;

    TRACE( "random_access %p, iid %s, out %p.\n", random_access, debugstr_guid( iid ), out );

    *out = NULL;
    if (FAILED(hr = IUnknown_QueryInterface( random_access, &IID_IRandomAccessStream, (void **)&source )))
        return hr;
    if (FAILED(IUnknown_QueryInterface( random_access, &IID_stream_backend, (void **)&own )))
        own = NULL;

    if (own && own->backend->stream)
    {
        hr = IStream_QueryInterface( own->backend->stream, iid, out );
        IRandomAccessStream_Release( source );
        return hr;
    }

    if (!(impl = calloc( 1, sizeof(*impl) )))
    {
        IRandomAccessStream_Release( source );
        return E_OUTOFMEMORY;
    }
    impl->IStream_iface.lpVtbl = &com_stream_vtbl;
    impl->ref = 1;
    if (own && !own->writable)
    {
        impl->backend = backend_addref( own->backend );
        impl->position = own->position;
        IRandomAccessStream_Release( source );
    }
    else
    {
        impl->source = source;
    }
    hr = com_stream_QueryInterface( &impl->IStream_iface, iid, out );
    com_stream_Release( &impl->IStream_iface );
    return hr;
}
