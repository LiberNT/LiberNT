/*
 * PROJECT:     LiberNT Property System
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Property change objects and arrays
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "propsys.h"
#include "propvarutil.h"

struct property_change
{
    IPropertyChange IPropertyChange_iface;
    LONG ref;
    PKA_FLAGS flags;
    PROPERTYKEY key;
    PROPVARIANT value;
};

struct counted_array
{
    ULONG count;
    BYTE *elems;
};

static ULONG element_size(VARTYPE vt)
{
    switch (vt)
    {
    case VT_I1: case VT_UI1: return 1;
    case VT_I2: case VT_UI2: case VT_BOOL: return 2;
    case VT_I4: case VT_UI4: case VT_R4: return 4;
    case VT_I8: case VT_UI8: case VT_R8: return 8;
    case VT_LPWSTR: return sizeof(WCHAR *);
    default: return 0;
    }
}

static const void *scalar_data(const PROPVARIANT *value)
{
    return &value->cVal;
}

static BOOL elements_equal(VARTYPE vt, const void *a, const void *b)
{
    if (vt == VT_LPWSTR)
    {
        const WCHAR *sa = *(const WCHAR * const *)a, *sb = *(const WCHAR * const *)b;

        if (!sa || !sb)
            return sa == sb;
        return !wcscmp(sa, sb);
    }
    return !memcmp(a, b, element_size(vt));
}

static HRESULT build_vector(VARTYPE vt, const BYTE *elems, ULONG count, ULONG skip, const void *extra,
                            PROPVARIANT *out)
{
    ULONG size = element_size(vt), total = count + (extra ? 1 : 0) - (skip < count ? 1 : 0), i, j = 0;
    struct counted_array *array = (struct counted_array *)&out->caub;
    BYTE *data;

    PropVariantInit(out);
    if (!(data = CoTaskMemAlloc(max(total, 1) * size)))
        return E_OUTOFMEMORY;
    for (i = 0; i < count; i++)
    {
        if (i == skip)
            continue;
        memcpy(data + j++ * size, elems + i * size, size);
    }
    if (extra)
        memcpy(data + j++ * size, extra, size);
    if (vt == VT_LPWSTR)
    {
        for (i = 0; i < total; i++)
        {
            const WCHAR *src = ((WCHAR **)data)[i];
            WCHAR *copy = NULL;

            if (src && (copy = CoTaskMemAlloc((lstrlenW(src) + 1) * sizeof(WCHAR))))
                lstrcpyW(copy, src);
            if (src && !copy)
            {
                while (i--)
                    CoTaskMemFree(((WCHAR **)data)[i]);
                CoTaskMemFree(data);
                return E_OUTOFMEMORY;
            }
            ((WCHAR **)data)[i] = copy;
        }
    }
    out->vt = VT_VECTOR | vt;
    array->count = total;
    array->elems = data;
    return S_OK;
}

static inline struct property_change *impl_from_IPropertyChange(IPropertyChange *iface)
{
    return CONTAINING_RECORD(iface, struct property_change, IPropertyChange_iface);
}

static HRESULT WINAPI change_QueryInterface(IPropertyChange *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IObjectWithPropertyKey) ||
        IsEqualIID(riid, &IID_IPropertyChange))
    {
        *out = iface;
        IPropertyChange_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI change_AddRef(IPropertyChange *iface)
{
    return InterlockedIncrement(&impl_from_IPropertyChange(iface)->ref);
}

static ULONG WINAPI change_Release(IPropertyChange *iface)
{
    struct property_change *change = impl_from_IPropertyChange(iface);
    ULONG ref = InterlockedDecrement(&change->ref);

    if (!ref)
    {
        PropVariantClear(&change->value);
        free(change);
    }
    return ref;
}

static HRESULT WINAPI change_SetPropertyKey(IPropertyChange *iface, REFPROPERTYKEY key)
{
    impl_from_IPropertyChange(iface)->key = *key;
    return S_OK;
}

static HRESULT WINAPI change_GetPropertyKey(IPropertyChange *iface, PROPERTYKEY *key)
{
    *key = impl_from_IPropertyChange(iface)->key;
    return S_OK;
}

static HRESULT WINAPI change_ApplyToPropVariant(IPropertyChange *iface, REFPROPVARIANT in, PROPVARIANT *out)
{
    struct property_change *change = impl_from_IPropertyChange(iface);
    const PROPVARIANT *value = &change->value;
    const struct counted_array *array;
    const BYTE *elems;
    VARTYPE vt = value->vt;
    ULONG count, size, i;

    if (change->flags == PKA_SET)
        return PropVariantCopy(out, value);
    if (change->flags != PKA_APPEND && change->flags != PKA_DELETE)
        return E_INVALIDARG;
    if (vt == VT_EMPTY)
        return PropVariantCopy(out, in);
    if (vt & VT_VECTOR)
        return change->flags == PKA_APPEND ? STG_E_INVALIDPARAMETER : PropVariantCopy(out, in);
    if (!(size = element_size(vt)))
    {
        /* FIXME: only strings and numbers are appended or deleted */
        return change->flags == PKA_APPEND ? STG_E_INVALIDPARAMETER : PropVariantCopy(out, in);
    }

    if (in->vt == VT_EMPTY)
    {
        elems = NULL;
        count = 0;
    }
    else if (in->vt == vt)
    {
        elems = scalar_data(in);
        count = 1;
    }
    else if (in->vt == (VT_VECTOR | vt))
    {
        array = (const struct counted_array *)&in->caub;
        elems = array->elems;
        count = array->count;
    }
    else
    {
        return change->flags == PKA_APPEND ? STG_E_INVALIDPARAMETER : PropVariantCopy(out, in);
    }

    for (i = 0; i < count; i++)
    {
        if (elements_equal(vt, elems + i * size, scalar_data(value)))
            break;
    }
    if (change->flags == PKA_APPEND)
    {
        if (i < count)
            return PropVariantCopy(out, in);
        return build_vector(vt, elems, count, count, scalar_data(value), out);
    }
    if (i == count)
        return PropVariantCopy(out, in);
    if (in->vt == vt)
    {
        PropVariantInit(out);
        return S_OK;
    }
    return build_vector(vt, elems, count, i, NULL, out);
}

static const IPropertyChangeVtbl change_vtbl =
{
    change_QueryInterface,
    change_AddRef,
    change_Release,
    change_SetPropertyKey,
    change_GetPropertyKey,
    change_ApplyToPropVariant,
};

HRESULT WINAPI PSCreateSimplePropertyChange(PKA_FLAGS flags, REFPROPERTYKEY key, REFPROPVARIANT propvar, REFIID riid,
                                            void **out)
{
    struct property_change *change;
    HRESULT hr;

    *out = NULL;
    if (!(change = calloc(1, sizeof(*change))))
        return E_OUTOFMEMORY;
    change->IPropertyChange_iface.lpVtbl = &change_vtbl;
    change->ref = 1;
    change->flags = flags;
    change->key = *key;
    if (FAILED(hr = PropVariantCopy(&change->value, propvar)))
    {
        free(change);
        return hr;
    }
    hr = IPropertyChange_QueryInterface(&change->IPropertyChange_iface, riid, out);
    IPropertyChange_Release(&change->IPropertyChange_iface);
    return hr;
}

struct property_change_array
{
    IPropertyChangeArray IPropertyChangeArray_iface;
    LONG ref;
    IPropertyChange **items;
    UINT count;
    UINT capacity;
};

static inline struct property_change_array *impl_from_IPropertyChangeArray(IPropertyChangeArray *iface)
{
    return CONTAINING_RECORD(iface, struct property_change_array, IPropertyChangeArray_iface);
}

static HRESULT WINAPI array_QueryInterface(IPropertyChangeArray *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IPropertyChangeArray))
    {
        *out = iface;
        IPropertyChangeArray_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI array_AddRef(IPropertyChangeArray *iface)
{
    return InterlockedIncrement(&impl_from_IPropertyChangeArray(iface)->ref);
}

static ULONG WINAPI array_Release(IPropertyChangeArray *iface)
{
    struct property_change_array *array = impl_from_IPropertyChangeArray(iface);
    ULONG ref = InterlockedDecrement(&array->ref);
    UINT i;

    if (!ref)
    {
        for (i = 0; i < array->count; i++)
            IPropertyChange_Release(array->items[i]);
        free(array->items);
        free(array);
    }
    return ref;
}

static HRESULT WINAPI array_GetCount(IPropertyChangeArray *iface, UINT *count)
{
    *count = impl_from_IPropertyChangeArray(iface)->count;
    return S_OK;
}

static HRESULT WINAPI array_GetAt(IPropertyChangeArray *iface, UINT index, REFIID riid, void **out)
{
    struct property_change_array *array = impl_from_IPropertyChangeArray(iface);

    *out = NULL;
    if (index >= array->count)
        return E_FAIL;
    return IPropertyChange_QueryInterface(array->items[index], riid, out);
}

static HRESULT WINAPI array_InsertAt(IPropertyChangeArray *iface, UINT index, IPropertyChange *change)
{
    struct property_change_array *array = impl_from_IPropertyChangeArray(iface);

    if (array->count == array->capacity)
    {
        UINT capacity = max(4, array->capacity * 2);
        IPropertyChange **items = realloc(array->items, capacity * sizeof(*items));

        if (!items)
            return E_OUTOFMEMORY;
        array->items = items;
        array->capacity = capacity;
    }
    if (index > array->count)
        index = array->count;
    memmove(array->items + index + 1, array->items + index, (array->count - index) * sizeof(*array->items));
    array->items[index] = change;
    IPropertyChange_AddRef(change);
    array->count++;
    return S_OK;
}

static HRESULT WINAPI array_Append(IPropertyChangeArray *iface, IPropertyChange *change)
{
    return array_InsertAt(iface, impl_from_IPropertyChangeArray(iface)->count, change);
}

static HRESULT WINAPI array_AppendOrReplace(IPropertyChangeArray *iface, IPropertyChange *change)
{
    struct property_change_array *array = impl_from_IPropertyChangeArray(iface);
    PROPERTYKEY key, existing;
    UINT i;
    HRESULT hr;

    if (FAILED(hr = IPropertyChange_GetPropertyKey(change, &key)))
        return hr;
    for (i = 0; i < array->count; i++)
    {
        if (SUCCEEDED(IPropertyChange_GetPropertyKey(array->items[i], &existing)) && IsEqualPropertyKey(key, existing))
        {
            IPropertyChange_AddRef(change);
            IPropertyChange_Release(array->items[i]);
            array->items[i] = change;
            return S_OK;
        }
    }
    return array_Append(iface, change);
}

static HRESULT WINAPI array_RemoveAt(IPropertyChangeArray *iface, UINT index)
{
    struct property_change_array *array = impl_from_IPropertyChangeArray(iface);

    if (index >= array->count)
        return E_FAIL;
    IPropertyChange_Release(array->items[index]);
    array->count--;
    memmove(array->items + index, array->items + index + 1, (array->count - index) * sizeof(*array->items));
    return S_OK;
}

static HRESULT WINAPI array_IsKeyInArray(IPropertyChangeArray *iface, REFPROPERTYKEY key)
{
    struct property_change_array *array = impl_from_IPropertyChangeArray(iface);
    PROPERTYKEY existing;
    UINT i;

    for (i = 0; i < array->count; i++)
    {
        if (SUCCEEDED(IPropertyChange_GetPropertyKey(array->items[i], &existing)) && IsEqualPropertyKey(*key, existing))
            return S_OK;
    }
    return S_FALSE;
}

static const IPropertyChangeArrayVtbl array_vtbl =
{
    array_QueryInterface,
    array_AddRef,
    array_Release,
    array_GetCount,
    array_GetAt,
    array_InsertAt,
    array_Append,
    array_AppendOrReplace,
    array_RemoveAt,
    array_IsKeyInArray,
};

HRESULT WINAPI PSCreatePropertyChangeArray(const PROPERTYKEY *keys, const PKA_FLAGS *flags, const PROPVARIANT *values,
                                           UINT count, REFIID riid, void **out)
{
    struct property_change_array *array;
    IPropertyChange *change;
    HRESULT hr = S_OK;
    UINT i;

    *out = NULL;
    if (count && (!keys || !flags || !values))
        return E_INVALIDARG;
    if (!(array = calloc(1, sizeof(*array))))
        return E_OUTOFMEMORY;
    array->IPropertyChangeArray_iface.lpVtbl = &array_vtbl;
    array->ref = 1;
    for (i = 0; i < count && SUCCEEDED(hr); i++)
    {
        if (SUCCEEDED(hr = PSCreateSimplePropertyChange(flags[i], &keys[i], &values[i], &IID_IPropertyChange,
                                                        (void **)&change)))
        {
            hr = array_Append(&array->IPropertyChangeArray_iface, change);
            IPropertyChange_Release(change);
        }
    }
    if (SUCCEEDED(hr))
        hr = IPropertyChangeArray_QueryInterface(&array->IPropertyChangeArray_iface, riid, out);
    IPropertyChangeArray_Release(&array->IPropertyChangeArray_iface);
    return hr;
}
