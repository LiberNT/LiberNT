/*
 * Copyright 2019 Hans Leidekker for CodeWeavers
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
#include <limits.h>
#include "windef.h"
#include "winbase.h"
#ifdef __LIBERNT__
#include "winnls.h"
#endif
#define COBJMACROS
#include "objbase.h"
#include "msdasc.h"
#include "msado15_backcompat.h"

#include "wine/debug.h"

#include "msado15_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(msado15);

struct stream
{
    _Stream            Stream_iface;
    LONG               refs;
    ObjectStateEnum    state;
    ConnectModeEnum    mode;
    StreamTypeEnum     type;
    LineSeparatorEnum  sep;
    WCHAR             *charset;
    LONG               size;
    LONG               allocated;
    LONG               pos;
    BYTE              *buf;
};

static inline struct stream *impl_from_Stream( _Stream *iface )
{
    return CONTAINING_RECORD( iface, struct stream, Stream_iface );
}

static ULONG WINAPI stream_AddRef( _Stream *iface )
{
    struct stream *stream = impl_from_Stream( iface );
    return InterlockedIncrement( &stream->refs );
}

static ULONG WINAPI stream_Release( _Stream *iface )
{
    struct stream *stream = impl_from_Stream( iface );
    LONG refs = InterlockedDecrement( &stream->refs );
    if (!refs)
    {
        TRACE( "destroying %p\n", stream );
        free( stream->charset );
        free( stream->buf );
        free( stream );
    }
    return refs;
}

static HRESULT WINAPI stream_QueryInterface( _Stream *iface, REFIID riid, void **obj )
{
    TRACE( "%p, %s, %p\n", iface, debugstr_guid(riid), obj );

    if (IsEqualGUID( riid, &IID__Stream ) || IsEqualGUID( riid, &IID_IDispatch ) ||
        IsEqualGUID( riid, &IID_IUnknown ))
    {
        *obj = iface;
    }
    else
    {
        FIXME( "interface %s not implemented\n", debugstr_guid(riid) );
        return E_NOINTERFACE;
    }
    stream_AddRef( iface );
    return S_OK;
}

static HRESULT WINAPI stream_GetTypeInfoCount( _Stream *iface, UINT *count )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, count );
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI stream_GetTypeInfo( _Stream *iface, UINT index, LCID lcid, ITypeInfo **info )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %u, %lu, %p\n", stream, index, lcid, info );
    return get_typeinfo(Stream_tid, info);
}

static HRESULT WINAPI stream_GetIDsOfNames( _Stream *iface, REFIID riid, LPOLESTR *names, UINT count,
                                            LCID lcid, DISPID *dispid )
{
    struct stream *stream = impl_from_Stream( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %s, %p, %u, %lu, %p\n", stream, debugstr_guid(riid), names, count, lcid, dispid );

    hr = get_typeinfo(Stream_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames(typeinfo, names, count, dispid);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI stream_Invoke( _Stream *iface, DISPID member, REFIID riid, LCID lcid, WORD flags,
                                     DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err )
{
#ifdef __LIBERNT__
    enum { DISPID_STREAM_SIZE = 1, DISPID_STREAM_POSITION = 3 };
#endif
    struct stream *stream = impl_from_Stream( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %ld, %s, %ld, %d, %p, %p, %p, %p\n", stream, member, debugstr_guid(riid), lcid, flags, params,
           result, excep_info, arg_err );

    hr = get_typeinfo(Stream_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke(typeinfo, &stream->Stream_iface, member, flags, params,
                               result, excep_info, arg_err);
        ITypeInfo_Release(typeinfo);
    }

#ifdef __LIBERNT__
    if (SUCCEEDED(hr) && (flags & DISPATCH_PROPERTYGET) && result && V_VT(result) == VT_I8 &&
            (member == DISPID_STREAM_SIZE || member == DISPID_STREAM_POSITION))
        return VariantChangeType(result, result, 0, VT_I4);
#endif
    return hr;
}

static HRESULT WINAPI stream_get_Size( _Stream *iface, ADO_LONGPTR *size )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, size );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );

    *size = stream->size;
    return S_OK;
}

static HRESULT WINAPI stream_get_EOS( _Stream *iface, VARIANT_BOOL *eos )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, eos );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );

    *eos = (stream->pos >= stream->size) ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT WINAPI stream_get_Position( _Stream *iface, ADO_LONGPTR *pos )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, pos );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );

    *pos = stream->pos;
    return S_OK;
}

static HRESULT resize_buffer( struct stream *stream, LONG size )
{
    if (stream->allocated < size)
    {
        BYTE *tmp;
        LONG new_size = size;
        if (stream->allocated <= LONG_MAX / 2)
            new_size = max( size, stream->allocated * 2 );
        if (!(tmp = realloc( stream->buf, new_size ))) return E_OUTOFMEMORY;
        memset( tmp + stream->allocated, 0, new_size - stream->allocated );
        stream->buf = tmp;
        stream->allocated = new_size;
    }
    stream->size = size;
    return S_OK;
}

static HRESULT WINAPI stream_put_Position( _Stream *iface, ADO_LONGPTR pos )
{
    struct stream *stream = impl_from_Stream( iface );

    TRACE( "%p, %Id\n", stream, pos );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (pos < 0) return MAKE_ADO_HRESULT( adErrInvalidArgument );
#ifdef __LIBERNT__
    if (pos > stream->size) return E_INVALIDARG;
#else
    if (pos > stream->size)
    {
        if (stream->type == adTypeBinary) return E_INVALIDARG;
        WARN("Resizing stream buffer currently not supported\n");
        return MAKE_ADO_HRESULT( adErrObjectNotSet );
    }
#endif

    stream->pos = pos;
    return S_OK;
}

static HRESULT WINAPI stream_get_Type( _Stream *iface, StreamTypeEnum *type )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, type );

    *type = stream->type;
    return S_OK;
}

static HRESULT WINAPI stream_put_Type( _Stream *iface, StreamTypeEnum type )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %u\n", stream, type );

    if (type != adTypeBinary && type != adTypeText) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    if (stream->pos) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    stream->type = type;
    return S_OK;
}

static HRESULT WINAPI stream_get_LineSeparator( _Stream *iface, LineSeparatorEnum *sep )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, sep );

    if (stream->type != adTypeText) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    *sep = stream->sep;
    return S_OK;
}

static HRESULT WINAPI stream_put_LineSeparator( _Stream *iface, LineSeparatorEnum sep )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %d\n", stream, sep );

    if (sep != adCRLF && sep != adCR && sep != adLF) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    if (stream->type != adTypeText) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    stream->sep = sep;
    return S_OK;
}

static HRESULT WINAPI stream_get_State( _Stream *iface, ObjectStateEnum *state )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, state );

    *state = stream->state;
    return S_OK;
}

static HRESULT WINAPI stream_get_Mode( _Stream *iface, ConnectModeEnum *mode )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %p\n", stream, mode );

    *mode = stream->mode;
    return S_OK;
}

static HRESULT WINAPI stream_put_Mode( _Stream *iface, ConnectModeEnum mode )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p, %u\n", stream, mode );

    if (stream->state == adStateOpen) return MAKE_ADO_HRESULT( adErrObjectOpen );
    if (mode & ~(adModeReadWrite | adModeShareExclusive | adModeShareDenyNone | adModeRecursive))
        return MAKE_ADO_HRESULT( adErrInvalidArgument );
    stream->mode = mode;
    return S_OK;
}

static HRESULT WINAPI stream_get_Charset( _Stream *iface, BSTR *charset )
{
    struct stream *stream = impl_from_Stream( iface );
    const WCHAR *src = stream->charset ? stream->charset : L"Unicode";
    BSTR dst;

    TRACE( "%p, %p\n", stream, charset );

    if (stream->type != adTypeText) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (!(dst = SysAllocString( src ))) return E_OUTOFMEMORY;
    *charset = dst;
    return S_OK;
}

static HRESULT WINAPI stream_put_Charset( _Stream *iface, BSTR charset )
{
    struct stream *stream = impl_from_Stream( iface );
    WCHAR *str;

    TRACE( "%p, %s\n", stream, debugstr_w(charset) );

    if (!SysStringLen( charset )) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    if (stream->type != adTypeText || stream->pos) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (!(str = wcsdup( charset ))) return E_OUTOFMEMORY;
    free( stream->charset );
    stream->charset = str;
    return S_OK;
}

static HRESULT create_byte_array( BYTE *data, LONG len, VARIANT *ret )
{
    SAFEARRAY *vector;
    LONG i;
    HRESULT hr;

    if (!len)
    {
        V_VT( ret ) = VT_NULL;
        return S_OK;
    }
    if (!(vector = SafeArrayCreateVector( VT_UI1, 0, len ))) return E_OUTOFMEMORY;
    for (i = 0; i < len; i++)
    {
        if ((hr = SafeArrayPutElement( vector, &i, &data[i] )) != S_OK)
        {
            SafeArrayDestroy( vector );
            return hr;
        }
    }

    V_VT( ret ) = VT_ARRAY | VT_UI1;
    V_ARRAY( ret ) = vector;
    return S_OK;
}

#ifdef __LIBERNT__
static BOOL stream_can_read( const struct stream *stream )
{
    return (stream->mode & adModeReadWrite) != adModeWrite;
}

static BOOL stream_can_write( const struct stream *stream )
{
    return (stream->mode & adModeReadWrite) != adModeRead;
}
#endif

static HRESULT WINAPI stream_Read( _Stream *iface, LONG size, VARIANT *val )
{
    struct stream *stream = impl_from_Stream( iface );
    HRESULT hr;

    TRACE( "%p, %ld, %p\n", stream, size, val );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (stream->type != adTypeBinary) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (size < adReadAll) return MAKE_ADO_HRESULT( adErrInvalidArgument );
#ifdef __LIBERNT__
    if (!stream_can_read( stream )) return MAKE_ADO_HRESULT( adErrIllegalOperation );
#endif

    if (size == adReadAll) size = stream->size - stream->pos;
    else size = min( size, stream->size - stream->pos );

    if ((hr = create_byte_array( stream->buf + stream->pos, size, val )) != S_OK) return hr;
    stream->pos += size;
    return S_OK;
}

static HRESULT WINAPI stream_Open( _Stream *iface, VARIANT src, ConnectModeEnum mode, StreamOpenOptionsEnum options,
                                    BSTR username, BSTR password )
{
    struct stream *stream = impl_from_Stream( iface );
    FIXME( "%p, %s, %u, %d, %s, %p\n", stream, debugstr_variant(&src), mode, options, debugstr_w(username), password );

    if (stream->state == adStateOpen) return MAKE_ADO_HRESULT( adErrObjectOpen );

#ifdef __LIBERNT__
    if (V_VT( &src ) == (VT_VARIANT | VT_BYREF) && V_VARIANTREF( &src ))
        src = *V_VARIANTREF( &src );
    switch (V_VT( &src ))
    {
    case VT_ERROR:
        if (mode != adModeUnknown || options != adOpenStreamUnspecified)
            return MAKE_ADO_HRESULT( adErrInvalidArgument );
        break;
    case VT_BSTR:
        if (!SysStringLen( V_BSTR( &src ) )) return MAKE_ADO_HRESULT( adErrInvalidArgument );
        break;
    case VT_DISPATCH:
        if (!V_DISPATCH( &src )) return MAKE_ADO_HRESULT( adErrInvalidArgument );
        break;
    case VT_UNKNOWN:
        if (!V_UNKNOWN( &src )) return MAKE_ADO_HRESULT( adErrInvalidArgument );
        break;
    default:
        return MAKE_ADO_HRESULT( adErrInvalidArgument );
    }
#endif

    stream->state = adStateOpen;
    return S_OK;
}

static HRESULT WINAPI stream_Close( _Stream *iface )
{
    struct stream *stream = impl_from_Stream( iface );

    TRACE( "%p\n", stream );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );

    free( stream->buf );
    stream->buf  = NULL;
    stream->size = stream->allocated = stream->pos = 0;

    stream->state = adStateClosed;
    return S_OK;
}

static HRESULT WINAPI stream_Write( _Stream *iface, VARIANT buf )
{
    struct stream *stream = impl_from_Stream( iface );
    SAFEARRAY *array;
    ULONG size;
    BYTE *data;
    HRESULT hr;

    TRACE( "%p, %s\n", stream, debugstr_variant(&buf) );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (stream->type != adTypeBinary) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (V_VT( &buf ) != (VT_ARRAY | VT_UI1)) return MAKE_ADO_HRESULT( adErrInvalidArgument );
#ifdef __LIBERNT__
    if (!stream_can_write( stream )) return MAKE_ADO_HRESULT( adErrIllegalOperation );
#endif
    array = V_ARRAY( &buf );
    if (!array || SafeArrayGetDim( array ) != 1) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    size = array->rgsabound[0].cElements;
    if (size > (ULONG)(LONG_MAX - stream->pos)) return E_OUTOFMEMORY;
    if (!size) return S_OK;

    hr = SafeArrayAccessData( array, (void **)&data );
    if (FAILED( hr )) return hr;
    hr = resize_buffer( stream, max( stream->size, stream->pos + (LONG)size ) );
    if (SUCCEEDED( hr ))
    {
        memcpy( stream->buf + stream->pos, data, size );
        stream->pos += size;
    }
    SafeArrayUnaccessData( array );
    return hr;
}

static HRESULT WINAPI stream_SetEOS( _Stream *iface )
{
    struct stream *stream = impl_from_Stream( iface );

    TRACE( "%p\n", stream );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    return resize_buffer( stream, stream->pos );
}

#ifdef __LIBERNT__
static HRESULT stream_read_text( struct stream *stream, LONG len, BSTR *ret );

static HRESULT stream_copy_text( struct stream *stream, _Stream *dst, ADO_LONGPTR size )
{
    LONG pos = stream->pos, next_pos;
    BSTR text;
    HRESULT hr;

    if (!size) return S_OK;
    hr = stream_read_text( stream, size > LONG_MAX ? adReadAll : size, &text );
    if (FAILED( hr )) return hr;
    next_pos = stream->pos;
    stream->pos = pos;
    if (SysStringLen( text )) hr = _Stream_WriteText( dst, text, adWriteChar );
    SysFreeString( text );
    if (SUCCEEDED( hr ) && stream->pos == pos && next_pos <= stream->size) stream->pos = next_pos;
    return hr;
}
#endif

static HRESULT WINAPI stream_CopyTo( _Stream *iface, _Stream *dst, ADO_LONGPTR size )
{
    struct stream *stream = impl_from_Stream( iface );
    ObjectStateEnum dst_state;
    StreamTypeEnum dst_type;
    LONG pos, count;
    VARIANT data;
    HRESULT hr;

    TRACE( "%p, %p, %Id\n", stream, dst, size );

#ifdef __LIBERNT__
    if (dst == iface) return S_OK;
#endif
    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (!dst || size < adReadAll) return MAKE_ADO_HRESULT( adErrInvalidArgument );
#ifndef __LIBERNT__
    if (stream->type != adTypeBinary) return E_NOTIMPL;
#endif

    hr = _Stream_get_State( dst, &dst_state );
    if (FAILED( hr )) return hr;
    if (dst_state == adStateClosed) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    hr = _Stream_get_Type( dst, &dst_type );
    if (FAILED( hr )) return hr;
#ifdef __LIBERNT__
    if (stream->type == adTypeText && dst_type == adTypeText) return stream_copy_text( stream, dst, size );
#endif
    if (dst_type != adTypeBinary) return MAKE_ADO_HRESULT( adErrIllegalOperation );

    pos = stream->pos;
    count = stream->size - pos;
    if (size != adReadAll && size < count) count = size;
    if (!count) return S_OK;

    VariantInit( &data );
    hr = create_byte_array( stream->buf + pos, count, &data );
    if (FAILED( hr )) return hr;
    hr = _Stream_Write( dst, data );
    VariantClear( &data );
    if (SUCCEEDED( hr ) && stream->pos == pos && count <= stream->size - pos)
        stream->pos = pos + count;
    return hr;
}

static HRESULT WINAPI stream_Flush( _Stream *iface )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p\n", iface );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    return S_OK;
}

static HRESULT WINAPI stream_SaveToFile( _Stream *iface, BSTR filename, SaveOptionsEnum options )
{
    struct stream *stream = impl_from_Stream( iface );
    DWORD disposition, written;
    HRESULT hr = S_OK;
    HANDLE file;

    TRACE( "%p, %s, %u\n", iface, debugstr_w(filename), options );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (options == adSaveCreateNotExist) disposition = CREATE_NEW;
    else if (options == adSaveCreateOverWrite) disposition = CREATE_ALWAYS;
    else return MAKE_ADO_HRESULT( adErrInvalidArgument );
#ifdef __LIBERNT__
    if (!stream_can_read( stream )) return MAKE_ADO_HRESULT( adErrIllegalOperation );
#else
    if (stream->type != adTypeBinary) return E_NOTIMPL;
#endif

    stream->pos = 0;
    file = CreateFileW( filename, GENERIC_WRITE, 0, NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL );
    if (file == INVALID_HANDLE_VALUE) return MAKE_ADO_HRESULT( adErrWriteFile );
    if (stream->size &&
        (!WriteFile( file, stream->buf, stream->size, &written, NULL ) || written != (DWORD)stream->size))
        hr = MAKE_ADO_HRESULT( adErrWriteFile );
    CloseHandle( file );
    return hr;
}

#ifdef __LIBERNT__
struct stream_encoding
{
    const WCHAR *name;
    UINT codepage;
    LONG unit_size;
    const BYTE *bom;
    LONG bom_size;
    BOOL dbcs;
};

static const BYTE stream_unicode_bom[] = {0xff, 0xfe};
static const BYTE stream_utf16be_bom[] = {0xfe, 0xff};
static const BYTE stream_utf8_bom[] = {0xef, 0xbb, 0xbf};
enum { STREAM_UTF16LE = 1200, STREAM_UTF16BE = 1201 };
static const struct stream_encoding stream_encodings[] =
{
    { L"Unicode",        STREAM_UTF16LE, sizeof(WCHAR), stream_unicode_bom, sizeof(stream_unicode_bom), FALSE },
    { L"UTF-16LE",       STREAM_UTF16LE, sizeof(WCHAR), stream_unicode_bom, sizeof(stream_unicode_bom), FALSE },
    { L"UTF-16BE",       STREAM_UTF16BE, sizeof(WCHAR), NULL,         0, FALSE },
    { L"UTF-8",          CP_UTF8, 1,             stream_utf8_bom,    sizeof(stream_utf8_bom),    FALSE },
    { L"Windows-1250",   1250,    1,             NULL,               0, FALSE },
    { L"Windows-1251",   1251,    1,             NULL,               0, FALSE },
    { L"Windows-1252",   1252,    1,             NULL,               0, FALSE },
    { L"Windows-1253",   1253,    1,             NULL,               0, FALSE },
    { L"Windows-1254",   1254,    1,             NULL,               0, FALSE },
    { L"Windows-1255",   1255,    1,             NULL,               0, FALSE },
    { L"Windows-1256",   1256,    1,             NULL,               0, FALSE },
    { L"Windows-1257",   1257,    1,             NULL,               0, FALSE },
    { L"Windows-1258",   1258,    1,             NULL,               0, FALSE },
    { L"ISO-8859-1",     28591,   1,             NULL,               0, FALSE },
    { L"ISO-8859-2",     28592,   1,             NULL,               0, FALSE },
    { L"ISO-8859-5",     28595,   1,             NULL,               0, FALSE },
    { L"ISO-8859-7",     28597,   1,             NULL,               0, FALSE },
    { L"ISO-8859-15",    28605,   1,             NULL,               0, FALSE },
    { L"US-ASCII",       20127,   1,             NULL,               0, FALSE },
    { L"IBM437",         437,     1,             NULL,               0, FALSE },
    { L"Windows-874",    874,     1,             NULL,               0, FALSE },
    { L"TIS-620",        874,     1,             NULL,               0, FALSE },
    { L"Shift_JIS",      932,     1,             NULL,               0, TRUE },
    { L"GB2312",         936,     1,             NULL,               0, TRUE },
    { L"Big5",           950,     1,             NULL,               0, TRUE },
    { L"ks_c_5601-1987", 949,     1,             NULL,               0, TRUE },
};

static const struct stream_encoding *stream_get_encoding( const struct stream *stream )
{
    if (!stream->charset) return &stream_encodings[0];
    for (UINT i = 0; i < ARRAY_SIZE(stream_encodings); i++)
        if (!_wcsicmp( stream->charset, stream_encodings[i].name )) return &stream_encodings[i];
    return NULL;
}

static BOOL stream_has_bom( const struct stream_encoding *encoding, const BYTE *data, LONG size )
{
    return data && encoding->bom_size && size >= encoding->bom_size &&
           !memcmp( data, encoding->bom, encoding->bom_size );
}

static void stream_swap_utf16( BYTE *out, const BYTE *in, LONG size )
{
    LONG i;

    for (i = 0; i + 1 < size; i += sizeof(WCHAR))
    {
        BYTE first = in[i];

        out[i] = in[i + 1];
        out[i + 1] = first;
    }
    if (i < size) out[i] = in[i];
}
#endif

static HRESULT WINAPI stream_LoadFromFile( _Stream *iface, BSTR filename )
{
    struct stream *stream = impl_from_Stream( iface );
#ifdef __LIBERNT__
    const struct stream_encoding *encoding = NULL;
#endif
    HRESULT hr = S_OK;
    LARGE_INTEGER size;
    BYTE *buffer = NULL;
    DWORD read;
    HANDLE file;

    TRACE( "%p, %s\n", iface, debugstr_w(filename) );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
#ifdef __LIBERNT__
    if (!stream_can_write( stream )) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (stream->type == adTypeText)
    {
        encoding = stream_get_encoding( stream );
        if (!encoding) return E_NOTIMPL;
    }
#else
    if (stream->type != adTypeBinary) return E_NOTIMPL;
#endif

    stream->pos = 0;
    file = CreateFileW( filename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL );
    if (file == INVALID_HANDLE_VALUE) return MAKE_ADO_HRESULT( adErrOpeningFile );

    if (!GetFileSizeEx( file, &size ))
        hr = MAKE_ADO_HRESULT( adErrReadFile );
    else if (size.QuadPart > LONG_MAX)
        hr = E_OUTOFMEMORY;
    else if (size.QuadPart)
    {
        buffer = malloc( (SIZE_T)size.QuadPart );
        if (!buffer) hr = E_OUTOFMEMORY;
        else if (!ReadFile( file, buffer, (DWORD)size.QuadPart, &read, NULL ) || read != (DWORD)size.QuadPart)
            hr = MAKE_ADO_HRESULT( adErrReadFile );
    }
    CloseHandle( file );

#ifdef __LIBERNT__
    if (SUCCEEDED( hr ) && encoding && encoding->codepage == STREAM_UTF16LE &&
        size.QuadPart >= (LONG)sizeof(stream_utf16be_bom) && !memcmp( buffer, stream_utf16be_bom, sizeof(stream_utf16be_bom) ))
        stream_swap_utf16( buffer, buffer, (LONG)size.QuadPart );

    if (SUCCEEDED( hr ) && encoding && encoding->bom_size && !stream_has_bom( encoding, buffer, (LONG)size.QuadPart ))
    {
        if (size.QuadPart > LONG_MAX - encoding->bom_size) hr = E_OUTOFMEMORY;
        else
        {
            BYTE *prefixed = realloc( buffer, (SIZE_T)size.QuadPart + encoding->bom_size );
            if (!prefixed) hr = E_OUTOFMEMORY;
            else
            {
                buffer = prefixed;
                if (size.QuadPart) memmove( buffer + encoding->bom_size, buffer, (SIZE_T)size.QuadPart );
                memcpy( buffer, encoding->bom, encoding->bom_size );
                size.QuadPart += encoding->bom_size;
            }
        }
    }
#endif

    if (FAILED(hr))
    {
        free( buffer );
        return hr;
    }
    free( stream->buf );
    stream->buf = buffer;
    stream->size = stream->allocated = (LONG)size.QuadPart;
    return S_OK;
}

#ifdef __LIBERNT__
static LONG stream_line_separator( const struct stream *stream, const struct stream_encoding *encoding,
                                   BOOL writing, BYTE separator[4] )
{
    LONG unit_size = encoding->unit_size, low_byte = 0;

    if (encoding->codepage == STREAM_UTF16BE)
    {
        if (writing) unit_size = 1;
        else low_byte = 1;
    }

    memset( separator, 0, 4 );
    if (stream->sep == adCRLF)
    {
        separator[low_byte] = '\r';
        separator[unit_size + low_byte] = '\n';
        return 2 * unit_size;
    }
    separator[low_byte] = stream->sep;
    return unit_size;
}

static LONG stream_text_offset( const struct stream *stream, const struct stream_encoding *encoding )
{
    if (!stream->pos && stream_has_bom( encoding, stream->buf, stream->size ))
        return encoding->bom_size;
    return stream->pos;
}

static LONG stream_utf8_trim_incomplete_tail( const BYTE *text, LONG size )
{
    LONG start = size - 1, length, width;
    const BYTE *tail;
    BYTE lead, second;

    while (start >= 0 && size - start <= 3 && (text[start] & 0xc0) == 0x80)
        --start;
    if (start < 0 || size - start >= 4) return size;

    tail = text + start;
    lead = tail[0];
    length = size - start;
    if (lead < 0xc2 || lead > 0xf4) return size;
    width = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    if (length >= width) return size;
    if (length > 1)
    {
        second = tail[1];
        if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0) ||
            (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90))
            return size;
    }
    return start;
}

static LONG stream_utf8_prefix( const BYTE *text, LONG size, LONG units, BOOL *split_pair )
{
    LONG bytes = 0;

    while (bytes < size && units > 0)
    {
        BYTE lead = text[bytes];
        LONG width;

        if (lead < 0x80) width = 1;
        else if (lead < 0xe0) width = 2;
        else if (lead < 0xf0) width = 3;
        else width = 4;
        if (width > size - bytes) return size;

        bytes += width;
        units -= width == 4 ? 2 : 1;
    }
    *split_pair = units < 0;
    return bytes;
}

static LONG stream_dbcs_prefix( UINT codepage, const BYTE *text, LONG size, LONG units )
{
    LONG bytes = 0;

    while (bytes < size && units > 0)
    {
        if (size - bytes > 1 && IsDBCSLeadByteEx( codepage, text[bytes] ))
            ++bytes;
        ++bytes;
        --units;
    }
    return bytes;
}

static HRESULT stream_decode_text( const struct stream_encoding *encoding, const BYTE *data, LONG size,
                                   LONG limit, DWORD flags, BSTR *ret )
{
    LONG chars;
    BSTR text;

    if (encoding->unit_size == sizeof(WCHAR)) chars = size / sizeof(WCHAR);
    else if (!size) chars = 0;
    else
    {
        chars = MultiByteToWideChar( encoding->codepage, flags, (const char *)data, size, NULL, 0 );
        if (!chars) return E_INVALIDARG;
    }

    text = SysAllocStringLen( NULL, chars );
    if (!text) return E_OUTOFMEMORY;
    if (size)
    {
        if (encoding->codepage == STREAM_UTF16BE) stream_swap_utf16( (BYTE *)text, data, size );
        else if (encoding->unit_size == sizeof(WCHAR)) memcpy( text, data, size );
        else if (!MultiByteToWideChar( encoding->codepage, flags, (const char *)data, size, text, chars ))
        {
            SysFreeString( text );
            return E_INVALIDARG;
        }
    }
    if (limit >= 0 && limit < chars)
    {
        BSTR prefix = SysAllocStringLen( text, limit );
        SysFreeString( text );
        if (!prefix) return E_OUTOFMEMORY;
        text = prefix;
    }
    *ret = text;
    return S_OK;
}

static HRESULT stream_read_text( struct stream *stream, LONG len, BSTR *ret )
{
    const struct stream_encoding *encoding;
    const BYTE *data;
    LONG pos, remaining, bytes, consumed;
    BOOL split_pair = FALSE;
    HRESULT hr;

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (stream->type != adTypeText) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (len < adReadLine) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    if (!ret && !stream_can_read( stream )) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    encoding = stream_get_encoding( stream );
    if (!encoding) return E_NOTIMPL;

    pos = stream_text_offset( stream, encoding );
    remaining = stream->size - pos;
    remaining -= remaining % encoding->unit_size;
    data = remaining ? stream->buf + pos : NULL;
    if (len == adReadLine)
    {
        BYTE separator[4];
        LONG separator_size = stream_line_separator( stream, encoding, FALSE, separator );

        for (bytes = 0; remaining - bytes >= separator_size; bytes += encoding->unit_size)
            if (!memcmp( data + bytes, separator, separator_size )) break;
        if (remaining - bytes >= separator_size) consumed = bytes + separator_size;
        else
        {
            bytes = remaining;
            consumed = encoding->codepage == STREAM_UTF16BE ? stream->size - pos : remaining;
            if (consumed != bytes)
            {
                stream->pos = stream->size;
                return E_INVALIDARG;
            }
        }
    }
    else
    {
        if (!remaining || len == adReadAll) bytes = remaining;
        else if (encoding->codepage == CP_UTF8) bytes = stream_utf8_prefix( data, remaining, len, &split_pair );
        else if (encoding->dbcs) bytes = stream_dbcs_prefix( encoding->codepage, data, remaining, len );
        else bytes = min( len, remaining / encoding->unit_size ) * encoding->unit_size;
        consumed = bytes;
        if (encoding->codepage == STREAM_UTF16BE &&
            (len == adReadAll || len > remaining / encoding->unit_size))
            consumed = stream->size - pos;
    }

    if (ret)
    {
        DWORD flags = encoding->codepage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;

        if (flags && len < 0 && bytes && bytes == remaining)
        {
            LONG complete = stream_utf8_trim_incomplete_tail( data, bytes );

            if (complete) bytes = complete;
            else flags = 0;
        }
        hr = stream_decode_text( encoding, data, bytes, len, flags, ret );
        if (FAILED( hr ))
        {
            if (hr == E_INVALIDARG && encoding->codepage == CP_UTF8) stream->pos = pos + consumed;
            return hr;
        }
        if (split_pair) consumed--;
    }
    stream->pos = pos + consumed;
    return S_OK;
}
#endif

static HRESULT WINAPI stream_ReadText( _Stream *iface, LONG len, BSTR *ret )
{
    struct stream *stream = impl_from_Stream( iface );
#ifdef __LIBERNT__
    TRACE( "%p, %ld, %p\n", stream, len, ret );
    return stream_read_text( stream, len, ret );
#else
    BSTR str;

    TRACE( "%p, %ld, %p\n", stream, len, ret );
    if (len == adReadLine)
    {
        FIXME( "adReadLine not supported\n" );
        return E_NOTIMPL;
    }
    if (stream->charset && wcscmp( stream->charset, L"Unicode" ))
    {
        FIXME( "charset %s not supported\n", debugstr_w(stream->charset) );
        return E_NOTIMPL;
    }

    if (stream->type != adTypeText) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (len < adReadLine) return MAKE_ADO_HRESULT( adErrInvalidArgument );

    if (len == adReadAll) len = (stream->size - stream->pos) / sizeof(WCHAR);
    else len = min( len, (stream->size - stream->pos) / sizeof(WCHAR) );

    if (!(str = SysAllocStringLen( NULL, len ))) return E_OUTOFMEMORY;
    memcpy( str, stream->buf + stream->pos, len * sizeof(WCHAR) );
    str[len] = 0;

    stream->pos += len * sizeof(WCHAR);

    *ret = str;
    return S_OK;
#endif
}

static HRESULT WINAPI stream_SkipLine( _Stream *iface )
{
#ifdef __LIBERNT__
    struct stream *stream = impl_from_Stream( iface );

    TRACE( "%p\n", stream );
    return stream_read_text( stream, adReadLine, NULL );
#else
    FIXME( "%p\n", iface );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI stream_WriteText( _Stream *iface, BSTR data, StreamWriteEnum options )
{
    struct stream *stream = impl_from_Stream( iface );
#ifdef __LIBERNT__
    const struct stream_encoding *encoding;
    BYTE *temp = NULL, separator[4];
    const BYTE *bytes = (const BYTE *)data;
    LONG pos, size, end, separator_size = 0;
    UINT len;
    BOOL new_stream;
    HRESULT hr;

    TRACE( "%p, %s, %u\n", stream, debugstr_w(data), options );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (stream->type != adTypeText) return MAKE_ADO_HRESULT( adErrIllegalOperation );
    if (options != adWriteChar && options != adWriteLine) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    if (!stream_can_write( stream )) return STG_E_ACCESSDENIED;
    encoding = stream_get_encoding( stream );
    if (!encoding) return E_NOTIMPL;
    if (options == adWriteLine)
        separator_size = stream_line_separator( stream, encoding, TRUE, separator );

    new_stream = !stream->size;
    pos = new_stream ? encoding->bom_size : stream_text_offset( stream, encoding );
    len = SysStringLen( data );
    if (len > LONG_MAX / encoding->unit_size) return E_OUTOFMEMORY;
    if (encoding->unit_size == sizeof(WCHAR)) size = len * sizeof(WCHAR);
    else if (!len) size = 0;
    else
    {
        size = WideCharToMultiByte( encoding->codepage, 0, data, len, NULL, 0, NULL, NULL );
        if (!size) return E_INVALIDARG;
    }
    if (separator_size > LONG_MAX - pos || size > LONG_MAX - pos - separator_size) return E_OUTOFMEMORY;

    if (size && (encoding->unit_size == 1 || encoding->codepage == STREAM_UTF16BE))
    {
        temp = malloc( size );
        if (!temp) return E_OUTOFMEMORY;
        if (encoding->codepage == STREAM_UTF16BE)
            stream_swap_utf16( temp, bytes, size );
        else if (!WideCharToMultiByte( encoding->codepage, 0, data, len, (char *)temp, size, NULL, NULL ))
        {
            free( temp );
            return E_INVALIDARG;
        }
        bytes = temp;
    }

    end = pos + size + separator_size;
    hr = resize_buffer( stream, max( stream->size, end ) );
    if (SUCCEEDED( hr ))
    {
        if (new_stream && encoding->bom_size) memcpy( stream->buf, encoding->bom, encoding->bom_size );
        if (size) memcpy( stream->buf + pos, bytes, size );
        if (separator_size) memcpy( stream->buf + pos + size, separator, separator_size );
        stream->pos = end;
    }
    free( temp );
    return hr;
#else
    HRESULT hr;
    LONG size;

    TRACE( "%p, %s, %u\n", stream, debugstr_w(data), options );
    if (options != adWriteChar)
    {
        FIXME( "options %u not supported\n", options );
        return E_NOTIMPL;
    }
    if (stream->charset && wcscmp( stream->charset, L"Unicode" ))
    {
        FIXME( "charset %s not supported\n", debugstr_w(stream->charset) );
        return E_NOTIMPL;
    }

    if (stream->type != adTypeText) return MAKE_ADO_HRESULT( adErrIllegalOperation );

    size = (lstrlenW( data ) + 1) * sizeof(WCHAR);
    if ((hr = resize_buffer( stream, stream->size + size )) != S_OK) return hr;

    memcpy( stream->buf + stream->pos, data, size );
    stream->pos += size;

    return S_OK;
#endif
}

static HRESULT WINAPI stream_Cancel( _Stream *iface )
{
    struct stream *stream = impl_from_Stream( iface );
    TRACE( "%p\n", iface );

    if (stream->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    return S_OK;
}

static const struct _StreamVtbl stream_vtbl =
{
    stream_QueryInterface,
    stream_AddRef,
    stream_Release,
    stream_GetTypeInfoCount,
    stream_GetTypeInfo,
    stream_GetIDsOfNames,
    stream_Invoke,
    stream_get_Size,
    stream_get_EOS,
    stream_get_Position,
    stream_put_Position,
    stream_get_Type,
    stream_put_Type,
    stream_get_LineSeparator,
    stream_put_LineSeparator,
    stream_get_State,
    stream_get_Mode,
    stream_put_Mode,
    stream_get_Charset,
    stream_put_Charset,
    stream_Read,
    stream_Open,
    stream_Close,
    stream_SkipLine,
    stream_Write,
    stream_SetEOS,
    stream_CopyTo,
    stream_Flush,
    stream_SaveToFile,
    stream_LoadFromFile,
    stream_ReadText,
    stream_WriteText,
    stream_Cancel
};

HRESULT Stream_create( void **obj )
{
    struct stream *stream;

    if (!(stream = calloc( 1, sizeof(*stream) ))) return E_OUTOFMEMORY;
    stream->Stream_iface.lpVtbl = &stream_vtbl;
    stream->refs = 1;
    stream->type = adTypeText;
    stream->sep  = adCRLF;

    *obj = &stream->Stream_iface;
    TRACE( "returning iface %p\n", *obj );
    return S_OK;
}
