/*
 * PROJECT:     LiberNT ActiveX Data Objects
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO Connection error collection
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define COBJMACROS
#include "objbase.h"
#include "oledb.h"
#include "msado15_backcompat.h"
#include "msado15_private.h"
#include <stdlib.h>

struct errors
{
    Errors iface;
    LONG refs;
    Error *item;
};

struct provider_error
{
    Error iface;
    LONG refs;
    HRESULT number;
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
    return invoke( Error_tid, iface, id, iid, flags, params, result, exception, arg_error );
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
    if (!sql_state) return E_POINTER;
    *sql_state = NULL;
    return S_OK;
}

static HRESULT WINAPI error_get_NativeError( Error *iface, LONG *native_error )
{
    if (!native_error) return E_POINTER;
    *native_error = 0;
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

static Error *create_provider_error( HRESULT number, IErrorInfo *info )
{
    struct provider_error *error = calloc( 1, sizeof(*error) );

    if (!error) return NULL;
    error->iface.lpVtbl = &error_vtbl;
    error->refs = 1;
    error->number = number;
    error->info = info;
    IErrorInfo_AddRef( info );
    return &error->iface;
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
        if (errors->item) Error_Release( errors->item );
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
    *count = !!impl_from_Errors(iface)->item;
    return S_OK;
}

struct errors_enum
{
    IEnumVARIANT iface;
    LONG refs;
    Errors *source;
    BOOL consumed;
};

static struct errors_enum *impl_from_IEnumVARIANT( IEnumVARIANT *iface )
{
    return CONTAINING_RECORD( iface, struct errors_enum, iface );
}

static HRESULT create_errors_enum( Errors *source, BOOL consumed, IEnumVARIANT **out );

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
    if (fetched) *fetched = 0;
    if (!requested) return S_OK;
    if (!values || (requested != 1 && !fetched)) return E_POINTER;
    if (enumerator->consumed || !errors->item) return S_FALSE;

    VariantInit( values );
    V_VT(values) = VT_DISPATCH;
    V_DISPATCH(values) = (IDispatch *)errors->item;
    Error_AddRef( errors->item );
    enumerator->consumed = TRUE;
    if (fetched) *fetched = 1;
    return requested == 1 ? S_OK : S_FALSE;
}

static HRESULT WINAPI errors_enum_Skip( IEnumVARIANT *iface, ULONG requested )
{
    struct errors_enum *enumerator = impl_from_IEnumVARIANT( iface );

    if (!requested) return S_OK;
    if (enumerator->consumed || !impl_from_Errors(enumerator->source)->item) return S_FALSE;

    enumerator->consumed = TRUE;
    return requested == 1 ? S_OK : S_FALSE;
}

static HRESULT WINAPI errors_enum_Reset( IEnumVARIANT *iface )
{
    impl_from_IEnumVARIANT(iface)->consumed = FALSE;
    return S_OK;
}

static HRESULT WINAPI errors_enum_Clone( IEnumVARIANT *iface, IEnumVARIANT **out )
{
    struct errors_enum *enumerator = impl_from_IEnumVARIANT( iface );

    return create_errors_enum( enumerator->source, enumerator->consumed, out );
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

static HRESULT create_errors_enum( Errors *source, BOOL consumed, IEnumVARIANT **out )
{
    struct errors_enum *enumerator;

    if (!out) return E_POINTER;
    *out = NULL;
    enumerator = malloc( sizeof(*enumerator) );
    if (!enumerator) return E_OUTOFMEMORY;
    enumerator->iface.lpVtbl = &errors_enum_vtbl;
    enumerator->refs = 1;
    enumerator->source = source;
    enumerator->consumed = consumed;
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
    hr = create_errors_enum( iface, FALSE, &child );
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

    if (!error) return E_POINTER;
    *error = NULL;
    if (!errors->item || V_VT(&index) == VT_EMPTY || V_VT(&index) == VT_NULL ||
        FAILED(VariantChangeType( &ordinal, &index, VARIANT_NOVALUEPROP, VT_I4 )))
        return MAKE_ADO_HRESULT( adErrItemNotFound );
    if (V_I4(&ordinal)) return MAKE_ADO_HRESULT( adErrItemNotFound );

    *error = errors->item;
    Error_AddRef( *error );
    return S_OK;
}

static HRESULT WINAPI errors_Clear( Errors *iface )
{
    struct errors *errors = impl_from_Errors( iface );

    Error *item = errors->item;

    errors->item = NULL;
    if (item) Error_Release( item );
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

HRESULT Errors_record( Errors *iface, HRESULT result, IErrorInfo *info )
{
    struct errors *errors = impl_from_Errors( iface );
    Error *item = create_provider_error( result, info );

    if (!item) return E_OUTOFMEMORY;

    Errors_Clear( iface );
    errors->item = item;
    return S_OK;
}
