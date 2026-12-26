/*
 * PROJECT:     LiberNT ActiveX Data Objects
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO Connection error collection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef __LIBERNT__
#define COBJMACROS
#include "objbase.h"
#include "oledb.h"
#include "msado15_backcompat.h"
#include "msado15_private.h"
#include <limits.h>
#include <stdlib.h>

enum { DISPID_ERROR_SQL_STATE = 0x60020005 };

static const IID sql_error_info_iid = {0x0c733a74,0x2a1c,0x11ce,{0xad,0xe5,0x00,0xaa,0x00,0x44,0x77,0x3d}};

struct ISQLErrorInfo
{
    const struct ISQLErrorInfoVtbl *lpVtbl;
};

struct errors
{
    Errors iface;
    LONG refs;
    ULONG count;
    Error **items;
};

struct provider_error
{
    Error iface;
    LONG refs;
    HRESULT number;
    LONG native_error;
    BSTR sql_state;
    IErrorInfo *info;
};

static struct provider_error *impl_from_Error( Error *iface )
{
    return CONTAINING_RECORD( iface, struct provider_error, iface );
}

static HRESULT WINAPI error_QueryInterface( Error *iface, REFIID iid, void **obj )
{
    if (!obj) return E_POINTER;
    *obj = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDispatch) && !IsEqualIID(iid, &IID_Error))
        return E_NOINTERFACE;

    Error_AddRef( iface );
    *obj = iface;
    return S_OK;
}

static ULONG WINAPI error_AddRef( Error *iface )
{
    return InterlockedIncrement( &impl_from_Error(iface)->refs );
}

static ULONG WINAPI error_Release( Error *iface )
{
    struct provider_error *error = impl_from_Error( iface );
    LONG refs = InterlockedDecrement( &error->refs );

    if (!refs)
    {
        IErrorInfo_Release( error->info );
        SysFreeString( error->sql_state );
        free( error );
    }
    return refs;
}

static HRESULT WINAPI error_GetTypeInfoCount( Error *iface, UINT *count )
{
    if (!count) return E_POINTER;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI error_GetTypeInfo( Error *iface, UINT index, LCID lcid, ITypeInfo **typeinfo )
{
    if (!typeinfo) return E_POINTER;
    *typeinfo = NULL;
    if (index) return DISP_E_BADINDEX;
    return get_typeinfo( Error_tid, typeinfo );
}

static HRESULT get_ids( tid_t tid, REFIID iid, LPOLESTR *names, UINT count, DISPID *ids )
{
    ITypeInfo *typeinfo;
    HRESULT hr;

    if (!IsEqualIID(iid, &IID_NULL)) return DISP_E_UNKNOWNINTERFACE;
    hr = get_typeinfo( tid, &typeinfo );
    if (FAILED(hr)) return hr;

    hr = ITypeInfo_GetIDsOfNames( typeinfo, names, count, ids );
    ITypeInfo_Release( typeinfo );
    return hr;
}

static HRESULT invoke( tid_t tid, void *iface, DISPID id, REFIID iid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *arg_error )
{
    ITypeInfo *typeinfo;
    HRESULT hr;

    if (!IsEqualIID(iid, &IID_NULL)) return DISP_E_UNKNOWNINTERFACE;
    hr = get_typeinfo( tid, &typeinfo );
    if (FAILED(hr)) return hr;

    hr = ITypeInfo_Invoke( typeinfo, iface, id, flags, params, result, exception, arg_error );
    ITypeInfo_Release( typeinfo );
    return hr;
}

static HRESULT WINAPI error_GetIDsOfNames( Error *iface, REFIID iid, LPOLESTR *names, UINT count,
        LCID lcid, DISPID *ids )
{
    return get_ids( Error_tid, iid, names, count, ids );
}

static HRESULT WINAPI error_Invoke( Error *iface, DISPID id, REFIID iid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *arg_error )
{
    HRESULT hr = invoke( Error_tid, iface, id, iid, flags, params, result, exception, arg_error );

    if (SUCCEEDED(hr) && id == DISPID_ERROR_SQL_STATE && result && V_VT(result) == VT_BSTR &&
            !impl_from_Error(iface)->sql_state)
    {
        SysFreeString( V_BSTR(result) );
        V_BSTR(result) = NULL;
    }
    return hr;
}

static HRESULT WINAPI error_get_Number( Error *iface, LONG *number )
{
    if (!number) return E_POINTER;
    *number = impl_from_Error(iface)->number;
    return S_OK;
}

static HRESULT WINAPI error_get_Source( Error *iface, BSTR *source )
{
    if (!source) return E_POINTER;
    return IErrorInfo_GetSource( impl_from_Error(iface)->info, source );
}

static HRESULT WINAPI error_get_Description( Error *iface, BSTR *description )
{
    if (!description) return E_POINTER;
    return IErrorInfo_GetDescription( impl_from_Error(iface)->info, description );
}

static HRESULT WINAPI error_get_HelpFile( Error *iface, BSTR *help_file )
{
    if (!help_file) return E_POINTER;
    return IErrorInfo_GetHelpFile( impl_from_Error(iface)->info, help_file );
}

static HRESULT WINAPI error_get_HelpContext( Error *iface, LONG *context )
{
    DWORD id;
    HRESULT hr;

    if (!context) return E_POINTER;
    hr = IErrorInfo_GetHelpContext( impl_from_Error(iface)->info, &id );
    if (SUCCEEDED(hr)) *context = id;
    return hr;
}

static HRESULT WINAPI error_get_SQLState( Error *iface, BSTR *sql_state )
{
    BSTR value = impl_from_Error(iface)->sql_state;

    if (!sql_state) return E_POINTER;
    *sql_state = value ? SysAllocStringLen( value, SysStringLen(value) ) : NULL;
    if (value && !*sql_state) return E_OUTOFMEMORY;
    return S_OK;
}

static HRESULT WINAPI error_get_NativeError( Error *iface, LONG *native_error )
{
    if (!native_error) return E_POINTER;
    *native_error = impl_from_Error(iface)->native_error;
    return S_OK;
}

static const ErrorVtbl error_vtbl =
{
    error_QueryInterface,
    error_AddRef,
    error_Release,
    error_GetTypeInfoCount,
    error_GetTypeInfo,
    error_GetIDsOfNames,
    error_Invoke,
    error_get_Number,
    error_get_Source,
    error_get_Description,
    error_get_HelpFile,
    error_get_HelpContext,
    error_get_SQLState,
    error_get_NativeError
};

static Error *create_provider_error( HRESULT number, LONG native_error, IErrorInfo *info )
{
    struct provider_error *error = calloc( 1, sizeof(*error) );

    if (!error) return NULL;
    error->iface.lpVtbl = &error_vtbl;
    error->refs = 1;
    error->number = number;
    error->native_error = native_error;
    error->info = info;
    IErrorInfo_AddRef( info );
    return &error->iface;
}

static Error *create_provider_error_from_result( HRESULT result )
{
    ICreateErrorInfo *create;
    IErrorInfo *info;
    Error *error = NULL;
    WCHAR *message = NULL;
    DWORD length;

    if (FAILED(CreateErrorInfo( &create ))) return NULL;
    ICreateErrorInfo_SetSource( create, L"Provider" );
    length = FormatMessageW( FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                             FORMAT_MESSAGE_IGNORE_INSERTS, NULL, result, 0, (WCHAR *)&message, 0, NULL );
    if (length)
    {
        while (length && (message[length - 1] == '\r' || message[length - 1] == '\n')) --length;
        message[length] = 0;
        ICreateErrorInfo_SetDescription( create, message );
        LocalFree( message );
    }
    if (SUCCEEDED(ICreateErrorInfo_QueryInterface( create, &IID_IErrorInfo, (void **)&info )))
    {
        error = create_provider_error( result, result, info );
        IErrorInfo_Release( info );
    }
    ICreateErrorInfo_Release( create );
    return error;
}

static void release_errors( Error **items, ULONG count )
{
    ULONG i;

    for (i = 0; i < count; ++i) Error_Release( items[i] );
    free( (void *)items );
}

static struct errors *impl_from_Errors( Errors *iface )
{
    return CONTAINING_RECORD( iface, struct errors, iface );
}

static HRESULT WINAPI errors_QueryInterface( Errors *iface, REFIID iid, void **obj )
{
    if (!obj) return E_POINTER;
    *obj = NULL;

    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDispatch) &&
        !IsEqualIID(iid, &IID__Collection) && !IsEqualIID(iid, &IID_Errors))
        return E_NOINTERFACE;

    Errors_AddRef( iface );
    *obj = iface;
    return S_OK;
}

static ULONG WINAPI errors_AddRef( Errors *iface )
{
    struct errors *errors = impl_from_Errors( iface );

    return InterlockedIncrement( &errors->refs );
}

static ULONG WINAPI errors_Release( Errors *iface )
{
    struct errors *errors = impl_from_Errors( iface );
    LONG refs = InterlockedDecrement( &errors->refs );

    if (!refs)
    {
        release_errors( errors->items, errors->count );
        free( errors );
    }
    return refs;
}

static HRESULT WINAPI errors_GetTypeInfoCount( Errors *iface, UINT *count )
{
    if (!count) return E_POINTER;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI errors_GetTypeInfo( Errors *iface, UINT index, LCID lcid, ITypeInfo **typeinfo )
{
    if (!typeinfo) return E_POINTER;
    *typeinfo = NULL;
    if (index) return DISP_E_BADINDEX;
    return get_typeinfo( Errors_tid, typeinfo );
}

static HRESULT WINAPI errors_GetIDsOfNames( Errors *iface, REFIID iid, LPOLESTR *names, UINT count,
        LCID lcid, DISPID *ids )
{
    return get_ids( Errors_tid, iid, names, count, ids );
}

static HRESULT WINAPI errors_Invoke( Errors *iface, DISPID id, REFIID iid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *arg_error )
{
    return invoke( Errors_tid, iface, id, iid, flags, params, result, exception, arg_error );
}

static HRESULT WINAPI errors_get_Count( Errors *iface, LONG *count )
{
    if (!count) return E_POINTER;
    *count = impl_from_Errors(iface)->count;
    return S_OK;
}

struct errors_enum
{
    IEnumVARIANT iface;
    LONG refs;
    Errors *source;
    ULONG position;
};

static struct errors_enum *impl_from_IEnumVARIANT( IEnumVARIANT *iface )
{
    return CONTAINING_RECORD( iface, struct errors_enum, iface );
}

static HRESULT create_errors_enum( Errors *source, ULONG position, IEnumVARIANT **out );

static HRESULT WINAPI errors_enum_QueryInterface( IEnumVARIANT *iface, REFIID iid, void **obj )
{
    if (!obj) return E_POINTER;
    *obj = NULL;

    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IEnumVARIANT))
        return E_NOINTERFACE;

    IEnumVARIANT_AddRef( iface );
    *obj = iface;
    return S_OK;
}

static ULONG WINAPI errors_enum_AddRef( IEnumVARIANT *iface )
{
    return InterlockedIncrement( &impl_from_IEnumVARIANT(iface)->refs );
}

static ULONG WINAPI errors_enum_Release( IEnumVARIANT *iface )
{
    struct errors_enum *enumerator = impl_from_IEnumVARIANT( iface );
    LONG refs = InterlockedDecrement( &enumerator->refs );

    if (!refs)
    {
        Errors_Release( enumerator->source );
        free( enumerator );
    }
    return refs;
}

static HRESULT WINAPI errors_enum_Next( IEnumVARIANT *iface, ULONG requested, VARIANT *values, ULONG *fetched )
{
    struct errors_enum *enumerator = impl_from_IEnumVARIANT( iface );
    struct errors *errors = impl_from_Errors( enumerator->source );
    ULONG count, i;

    if (fetched) *fetched = 0;
    if (!requested) return S_OK;
    if (!values || (requested != 1 && !fetched)) return E_POINTER;
    if (enumerator->position >= errors->count) return S_FALSE;

    count = min( requested, errors->count - enumerator->position );
    for (i = 0; i < count; ++i)
    {
        Error *item = errors->items[enumerator->position + i];

        VariantInit( &values[i] );
        V_VT(&values[i]) = VT_DISPATCH;
        V_DISPATCH(&values[i]) = (IDispatch *)item;
        Error_AddRef( item );
    }
    enumerator->position += count;
    if (fetched) *fetched = count;
    return count == requested ? S_OK : S_FALSE;
}

static HRESULT WINAPI errors_enum_Skip( IEnumVARIANT *iface, ULONG requested )
{
    struct errors_enum *enumerator = impl_from_IEnumVARIANT( iface );
    ULONG size = impl_from_Errors(enumerator->source)->count;
    ULONG count = 0;

    if (enumerator->position < size) count = min( requested, size - enumerator->position );
    enumerator->position += count;
    return count == requested ? S_OK : S_FALSE;
}

static HRESULT WINAPI errors_enum_Reset( IEnumVARIANT *iface )
{
    impl_from_IEnumVARIANT(iface)->position = 0;
    return S_OK;
}

static HRESULT WINAPI errors_enum_Clone( IEnumVARIANT *iface, IEnumVARIANT **out )
{
    struct errors_enum *enumerator = impl_from_IEnumVARIANT( iface );

    return create_errors_enum( enumerator->source, enumerator->position, out );
}

static const IEnumVARIANTVtbl errors_enum_vtbl =
{
    errors_enum_QueryInterface,
    errors_enum_AddRef,
    errors_enum_Release,
    errors_enum_Next,
    errors_enum_Skip,
    errors_enum_Reset,
    errors_enum_Clone
};

static HRESULT create_errors_enum( Errors *source, ULONG position, IEnumVARIANT **out )
{
    struct errors_enum *enumerator;

    if (!out) return E_POINTER;
    *out = NULL;
    enumerator = malloc( sizeof(*enumerator) );
    if (!enumerator) return E_OUTOFMEMORY;
    enumerator->iface.lpVtbl = &errors_enum_vtbl;
    enumerator->refs = 1;
    enumerator->source = source;
    enumerator->position = position;
    Errors_AddRef( source );
    *out = &enumerator->iface;
    return S_OK;
}

static HRESULT WINAPI errors_NewEnum( Errors *iface, IUnknown **enumerator )
{
    IEnumVARIANT *child;
    HRESULT hr;

    if (!enumerator) return E_POINTER;
    *enumerator = NULL;
    hr = create_errors_enum( iface, 0, &child );
    if (SUCCEEDED(hr)) *enumerator = (IUnknown *)child;
    return hr;
}

static HRESULT WINAPI errors_Refresh( Errors *iface )
{
    return S_OK;
}

static HRESULT WINAPI errors_get_Item( Errors *iface, VARIANT index, Error **error )
{
    struct errors *errors = impl_from_Errors( iface );
    VARIANT ordinal = {0};
    LONG i;

    if (!error) return E_POINTER;
    *error = NULL;
    if (!errors->count || V_VT(&index) == VT_EMPTY || V_VT(&index) == VT_NULL ||
        FAILED(VariantChangeType( &ordinal, &index, VARIANT_NOVALUEPROP, VT_I4 )))
        return MAKE_ADO_HRESULT( adErrItemNotFound );
    i = V_I4(&ordinal);
    if (i < 0 || (ULONG)i >= errors->count) return MAKE_ADO_HRESULT( adErrItemNotFound );

    *error = errors->items[i];
    Error_AddRef( *error );
    return S_OK;
}

static HRESULT WINAPI errors_Clear( Errors *iface )
{
    struct errors *errors = impl_from_Errors( iface );
    Error **items = errors->items;
    ULONG count = errors->count;

    errors->items = NULL;
    errors->count = 0;
    release_errors( items, count );
    return S_OK;
}

static const ErrorsVtbl errors_vtbl =
{
    errors_QueryInterface,
    errors_AddRef,
    errors_Release,
    errors_GetTypeInfoCount,
    errors_GetTypeInfo,
    errors_GetIDsOfNames,
    errors_Invoke,
    errors_get_Count,
    errors_NewEnum,
    errors_Refresh,
    errors_get_Item,
    errors_Clear
};

HRESULT Errors_create( Errors **out )
{
    struct errors *errors;

    errors = calloc( 1, sizeof(*errors) );
    if (!errors) return E_OUTOFMEMORY;
    errors->iface.lpVtbl = &errors_vtbl;
    errors->refs = 1;
    *out = &errors->iface;
    return S_OK;
}

static void read_sql_error( IErrorRecords *records, ULONG index, struct provider_error *error )
{
    ISQLErrorInfo *sql_info = NULL;
    BSTR sql_state = NULL;
    LONG native_error = error->native_error;
    HRESULT hr;

    hr = IErrorRecords_GetCustomErrorObject( records, index, &sql_error_info_iid, (IUnknown **)&sql_info );
    if (!sql_info) return;
    if (SUCCEEDED(hr)) hr = sql_info->lpVtbl->GetSQLInfo( sql_info, &sql_state, &native_error );
    sql_info->lpVtbl->Release( sql_info );
    if (SUCCEEDED(hr))
    {
        error->sql_state = sql_state;
        error->native_error = native_error;
    }
    else
        SysFreeString( sql_state );
}

static Error *read_provider_record( IErrorRecords *records, ULONG index )
{
    ERRORINFO basic;
    IErrorInfo *info;
    Error *error;

    if (FAILED(IErrorRecords_GetBasicErrorInfo( records, index, &basic ))) return NULL;
    if (FAILED(IErrorRecords_GetErrorInfo( records, index, GetUserDefaultLCID(), &info )) || !info)
        return NULL;

    error = create_provider_error( basic.hrError, basic.dwMinor, info );
    IErrorInfo_Release( info );
    if (error) read_sql_error( records, index, impl_from_Error(error) );
    return error;
}

static Error **read_provider_records( IErrorInfo *info, ULONG *size )
{
    IErrorRecords *records;
    Error **items = NULL;
    ULONG count, i;

    if (FAILED(IErrorInfo_QueryInterface( info, &IID_IErrorRecords, (void **)&records )) || !records)
        return NULL;
    if (SUCCEEDED(IErrorRecords_GetRecordCount( records, &count )) && count && count <= LONG_MAX)
        items = (Error **)calloc( count, sizeof(*items) );

    if (items)
    {
        for (i = 0; i < count; ++i)
        {
            items[i] = read_provider_record( records, count - i - 1 );
            if (!items[i])
            {
                release_errors( items, i );
                items = NULL;
                break;
            }
        }
        if (items) *size = count;
    }
    IErrorRecords_Release( records );
    return items;
}

HRESULT Errors_record( Errors *iface, HRESULT result, IErrorInfo *info )
{
    struct errors *errors = impl_from_Errors( iface );
    ULONG count;
    HRESULT first;
    Error **items = info ? read_provider_records( info, &count ) : NULL;

    if (!items)
    {
        items = (Error **)malloc( sizeof(*items) );
        if (!items) return result;

        items[0] = info ? create_provider_error( result, 0, info ) : create_provider_error_from_result( result );
        if (!items[0])
        {
            free( (void *)items );
            return result;
        }
        count = 1;
    }

    Errors_Clear( iface );
    errors->items = items;
    errors->count = count;
    first = impl_from_Error(items[0])->number;
    return FAILED(first) ? first : result;
}
#endif
