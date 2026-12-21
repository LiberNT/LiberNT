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
};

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

    if (!refs) free( errors );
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
    ITypeInfo *typeinfo;
    HRESULT hr;

    if (!IsEqualIID(iid, &IID_NULL)) return DISP_E_UNKNOWNINTERFACE;
    hr = get_typeinfo( Errors_tid, &typeinfo );
    if (FAILED(hr)) return hr;

    hr = ITypeInfo_GetIDsOfNames( typeinfo, names, count, ids );
    ITypeInfo_Release( typeinfo );
    return hr;
}

static HRESULT WINAPI errors_Invoke( Errors *iface, DISPID id, REFIID iid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *exception, UINT *arg_error )
{
    ITypeInfo *typeinfo;
    HRESULT hr;

    if (!IsEqualIID(iid, &IID_NULL)) return DISP_E_UNKNOWNINTERFACE;
    hr = get_typeinfo( Errors_tid, &typeinfo );
    if (FAILED(hr)) return hr;

    hr = ITypeInfo_Invoke( typeinfo, iface, id, flags, params, result, exception, arg_error );
    ITypeInfo_Release( typeinfo );
    return hr;
}

static HRESULT WINAPI errors_get_Count( Errors *iface, LONG *count )
{
    if (!count) return E_POINTER;
    *count = 0;
    return S_OK;
}

struct errors_enum
{
    IEnumVARIANT iface;
    LONG refs;
};

static struct errors_enum *impl_from_IEnumVARIANT( IEnumVARIANT *iface )
{
    return CONTAINING_RECORD( iface, struct errors_enum, iface );
}

static HRESULT create_errors_enum( IEnumVARIANT **out );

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

    if (!refs) free( enumerator );
    return refs;
}

static HRESULT WINAPI errors_enum_Next( IEnumVARIANT *iface, ULONG requested, VARIANT *values, ULONG *fetched )
{
    if (fetched) *fetched = 0;
    if (requested && (!values || (requested != 1 && !fetched))) return E_POINTER;
    return requested ? S_FALSE : S_OK;
}

static HRESULT WINAPI errors_enum_Skip( IEnumVARIANT *iface, ULONG count )
{
    return count ? S_FALSE : S_OK;
}

static HRESULT WINAPI errors_enum_Reset( IEnumVARIANT *iface )
{
    return S_OK;
}

static HRESULT WINAPI errors_enum_Clone( IEnumVARIANT *iface, IEnumVARIANT **out )
{
    return create_errors_enum( out );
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

static HRESULT create_errors_enum( IEnumVARIANT **out )
{
    struct errors_enum *enumerator;

    if (!out) return E_POINTER;
    *out = NULL;
    enumerator = malloc( sizeof(*enumerator) );
    if (!enumerator) return E_OUTOFMEMORY;
    enumerator->iface.lpVtbl = &errors_enum_vtbl;
    enumerator->refs = 1;
    *out = &enumerator->iface;
    return S_OK;
}

static HRESULT WINAPI errors_NewEnum( Errors *iface, IUnknown **enumerator )
{
    IEnumVARIANT *child;
    HRESULT hr;

    if (!enumerator) return E_POINTER;
    *enumerator = NULL;
    hr = create_errors_enum( &child );
    if (SUCCEEDED(hr)) *enumerator = (IUnknown *)child;
    return hr;
}

static HRESULT WINAPI errors_Refresh( Errors *iface )
{
    return S_OK;
}

static HRESULT WINAPI errors_get_Item( Errors *iface, VARIANT index, Error **error )
{
    if (!error) return E_POINTER;
    *error = NULL;
    return MAKE_ADO_HRESULT( adErrItemNotFound );
}

static HRESULT WINAPI errors_Clear( Errors *iface )
{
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

    errors = malloc( sizeof(*errors) );
    if (!errors) return E_OUTOFMEMORY;
    errors->iface.lpVtbl = &errors_vtbl;
    errors->refs = 1;
    *out = &errors->iface;
    return S_OK;
}
