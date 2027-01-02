/*
 * PROJECT:     LiberNT Task Scheduler client
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Late binding of the task scheduler objects through the type library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "initguid.h"
#include "objbase.h"
#include "taskschd.h"
#include "taskschd_private.h"

/* TODO: ITaskSettings3, IExecAction2 and IPrincipal2 are not implemented, their base interfaces answer instead */

static ITypeLib *type_library;

static HRESULT get_type_library(ITypeLib **library)
{
    ITypeLib *loaded, *current = ReadPointerAcquire((void **)&type_library);
    HRESULT hr;

    if (!current)
    {
        if (FAILED(hr = LoadRegTypeLib(&LIBID_TaskScheduler, 1, 0, LOCALE_SYSTEM_DEFAULT, &loaded))) return hr;
        assert(loaded);
        if ((current = InterlockedCompareExchangePointer((void **)&type_library, loaded, NULL))) ITypeLib_Release(loaded);
        else current = loaded;
    }
    *library = current;
    return S_OK;
}

HRESULT get_optional_string(const VARIANT *value, BSTR *text)
{
    VARIANT converted;
    HRESULT hr;

    assert(value && text);
    *text = NULL;
    if (V_VT(value) == VT_EMPTY || V_VT(value) == VT_NULL) return S_OK;
    if (V_VT(value) == VT_ERROR && V_ERROR(value) == DISP_E_PARAMNOTFOUND) return S_OK;

    VariantInit(&converted);
    if (FAILED(hr = VariantChangeType(&converted, value, 0, VT_BSTR))) return hr;
    assert(V_VT(&converted) == VT_BSTR);
    if (SysStringLen(V_BSTR(&converted))) *text = V_BSTR(&converted);
    else VariantClear(&converted);
    return S_OK;
}

HRESULT dispatch_get_type_info_count(UINT *count)
{
    if (!count) return E_POINTER;
    *count = 1;
    return S_OK;
}

HRESULT dispatch_get_type_info(REFIID type, UINT index, ITypeInfo **info)
{
    ITypeLib *library;
    HRESULT hr;

    if (!info) return E_POINTER;
    *info = NULL;
    if (index) return DISP_E_BADINDEX;
    if (FAILED(hr = get_type_library(&library))) return hr;
    return ITypeLib_GetTypeInfoOfGuid(library, type, info);
}

HRESULT dispatch_get_ids_of_names(REFIID type, LPOLESTR *names, UINT count, DISPID *ids)
{
    ITypeInfo *info;
    HRESULT hr;

    if (!names || !count || !ids) return E_INVALIDARG;
    if (FAILED(hr = dispatch_get_type_info(type, 0, &info))) return hr;
    hr = ITypeInfo_GetIDsOfNames(info, names, count, ids);
    ITypeInfo_Release(info);
    return hr;
}

HRESULT dispatch_invoke(void *object, REFIID type, DISPID id, WORD flags, DISPPARAMS *params, VARIANT *result,
                        EXCEPINFO *exception, UINT *bad_argument)
{
    ITypeInfo *info;
    HRESULT hr;

    assert(object);
    if (FAILED(hr = dispatch_get_type_info(type, 0, &info))) return hr;
    hr = ITypeInfo_Invoke(info, object, id, flags, params, result, exception, bad_argument);
    ITypeInfo_Release(info);
    return hr;
}

typedef struct
{
    IEnumVARIANT IEnumVARIANT_iface;
    LONG ref;
    ULONG position;
    ULONG count;
    IDispatch *items[1];
} object_enum;

static const IEnumVARIANTVtbl object_enum_vtbl;

static inline object_enum *impl_from_IEnumVARIANT(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, object_enum, IEnumVARIANT_iface);
}

static HRESULT object_enum_create(IDispatch *const *items, ULONG count, ULONG position, IEnumVARIANT **out)
{
    object_enum *objects;
    ULONG i;

    assert(position <= count);
    if (!(objects = malloc(FIELD_OFFSET(object_enum, items[count])))) return E_OUTOFMEMORY;
    objects->IEnumVARIANT_iface.lpVtbl = &object_enum_vtbl;
    objects->ref = 1;
    objects->position = position;
    objects->count = count;
    for (i = 0; i < count; i++)
    {
        IDispatch_AddRef(items[i]);
        objects->items[i] = items[i];
    }
    *out = &objects->IEnumVARIANT_iface;
    return S_OK;
}

static HRESULT WINAPI object_enum_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **obj)
{
    if (!obj) return E_POINTER;
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IEnumVARIANT))
    {
        IEnumVARIANT_AddRef(iface);
        *obj = iface;
        return S_OK;
    }
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI object_enum_AddRef(IEnumVARIANT *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_IEnumVARIANT(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI object_enum_Release(IEnumVARIANT *iface)
{
    object_enum *objects = impl_from_IEnumVARIANT(iface);
    LONG ref = InterlockedDecrement(&objects->ref);

    assert(ref >= 0);
    if (!ref)
    {
        while (objects->count) IDispatch_Release(objects->items[--objects->count]);
        free(objects);
    }
    return ref;
}

static HRESULT WINAPI object_enum_Next(IEnumVARIANT *iface, ULONG count, VARIANT *values, ULONG *fetched)
{
    object_enum *objects = impl_from_IEnumVARIANT(iface);
    ULONG i;

    if (count && !values) return E_POINTER;
    for (i = 0; i < count && objects->position < objects->count; i++)
    {
        V_VT(&values[i]) = VT_DISPATCH;
        V_DISPATCH(&values[i]) = objects->items[objects->position++];
        IDispatch_AddRef(V_DISPATCH(&values[i]));
    }
    if (fetched) *fetched = i;
    return i == count ? S_OK : S_FALSE;
}

static HRESULT WINAPI object_enum_Skip(IEnumVARIANT *iface, ULONG count)
{
    object_enum *objects = impl_from_IEnumVARIANT(iface);
    ULONG left = objects->count - objects->position;

    objects->position += min(count, left);
    return count <= left ? S_OK : S_FALSE;
}

static HRESULT WINAPI object_enum_Reset(IEnumVARIANT *iface)
{
    impl_from_IEnumVARIANT(iface)->position = 0;
    return S_OK;
}

static HRESULT WINAPI object_enum_Clone(IEnumVARIANT *iface, IEnumVARIANT **out)
{
    object_enum *objects = impl_from_IEnumVARIANT(iface);

    if (!out) return E_POINTER;
    return object_enum_create(objects->items, objects->count, objects->position, out);
}

static const IEnumVARIANTVtbl object_enum_vtbl =
{
    object_enum_QueryInterface,
    object_enum_AddRef,
    object_enum_Release,
    object_enum_Next,
    object_enum_Skip,
    object_enum_Reset,
    object_enum_Clone
};

HRESULT dispatch_new_enum(IDispatch *const *items, ULONG count, IUnknown **penum)
{
    if (!penum) return E_POINTER;
    return object_enum_create(items, count, 0, (IEnumVARIANT **)penum);
}
