/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Property store of an audio endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <propidl.h>
#include <propsys.h>
#include <mmdeviceapi.h>

#include "endpoint.h"

/* A GUID in braces, a comma, ten digits and the terminator */
#define PROPERTY_NAME_LENGTH 50

struct property_store
{
    IPropertyStore IPropertyStore_iface;
    LONG references;
    DWORD access;
    struct endpoint endpoint;
    HKEY key;
    const GUID *context;
    GUID context_guid;
    int kind;
};

static struct property_store *store_from_interface(IPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, struct property_store, IPropertyStore_iface);
}

static BOOL parse_property_name(const WCHAR *name, PROPERTYKEY *property)
{
    WCHAR guid[39];
    ULONGLONG id = 0;
    UINT i;

    for (i = 0; i < 38; i++)
    {
        if (!(guid[i] = name[i]))
            return FALSE;
    }
    guid[i] = 0;
    if (name[i++] != ',' || !name[i] || FAILED(CLSIDFromString(guid, &property->fmtid)))
        return FALSE;
    for (; name[i]; i++)
    {
        if (name[i] < '0' || name[i] > '9' || (id = id * 10 + name[i] - '0') > MAXDWORD)
            return FALSE;
    }
    property->pid = (DWORD)id;
    return TRUE;
}

static HRESULT read_adapter_name(HKEY key, PROPVARIANT *value)
{
    HRESULT hr = property_read(key, &key_interface_name, value);

    return SUCCEEDED(hr) && value->vt == VT_EMPTY ? property_read(key, &key_adapter_name, value) : hr;
}

/* Windows stores neither the friendly name nor the GUID: "Speakers (Adapter)" comes from two other properties */
static HRESULT read_friendly_name(HKEY key, PROPVARIANT *value)
{
    PROPVARIANT description, adapter;
    HRESULT hr;

    if (FAILED(hr = property_read(key, &key_description, &description)))
        return hr;
    if (FAILED(hr = read_adapter_name(key, &adapter)))
    {
        PropVariantClear(&description);
        return hr;
    }
    if (description.vt == VT_LPWSTR && adapter.vt == VT_LPWSTR)
    {
        ULONG first = lstrlenW(description.pwszVal), second = lstrlenW(adapter.pwszVal);

        if ((value->pwszVal = CoTaskMemAlloc((first + second + 4) * sizeof(WCHAR))))
        {
            lstrcpyW(value->pwszVal, description.pwszVal);
            lstrcpyW(value->pwszVal + first, L" (");
            lstrcpyW(value->pwszVal + first + 2, adapter.pwszVal);
            lstrcpyW(value->pwszVal + first + 2 + second, L")");
            value->vt = VT_LPWSTR;
        }
        else
            hr = E_OUTOFMEMORY;
    }
    else if (description.vt == VT_LPWSTR)
    {
        *value = description;
        PropVariantInit(&description);
    }
    PropVariantClear(&description);
    PropVariantClear(&adapter);
    return hr;
}

static HRESULT WINAPI store_QueryInterface(IPropertyStore *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IPropertyStore))
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    IPropertyStore_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI store_AddRef(IPropertyStore *iface)
{
    return InterlockedIncrement(&store_from_interface(iface)->references);
}

static ULONG WINAPI store_Release(IPropertyStore *iface)
{
    struct property_store *store = store_from_interface(iface);
    ULONG references = InterlockedDecrement(&store->references);

    if (!references)
    {
        RegCloseKey(store->key);
        free(store);
    }
    return references;
}

static HRESULT WINAPI store_GetCount(IPropertyStore *iface, DWORD *count)
{
    struct property_store *store = store_from_interface(iface);
    LSTATUS error;

    if (!count)
        return E_POINTER;
    *count = 0;
    error = RegQueryInfoKeyW(store->key, NULL, NULL, NULL, NULL, NULL, NULL, count, NULL, NULL, NULL, NULL);
    return HRESULT_FROM_WIN32(error);
}

static HRESULT WINAPI store_GetAt(IPropertyStore *iface, DWORD index, PROPERTYKEY *property)
{
    struct property_store *store = store_from_interface(iface);
    WCHAR name[PROPERTY_NAME_LENGTH];
    DWORD length = ARRAYSIZE(name);
    LSTATUS error;

    if (!property)
        return E_POINTER;
    ZeroMemory(property, sizeof(*property));
    error = RegEnumValueW(store->key, index, name, &length, NULL, NULL, NULL, NULL);
    if (error)
        return error == ERROR_NO_MORE_ITEMS ? E_INVALIDARG : HRESULT_FROM_WIN32(error);
    return parse_property_name(name, property) ? S_OK : HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
}

static HRESULT WINAPI store_GetValue(IPropertyStore *iface, REFPROPERTYKEY property, PROPVARIANT *value)
{
    struct property_store *store = store_from_interface(iface);

    if (!property || !value)
        return E_POINTER;
    PropVariantInit(value);
    if (store->access == STGM_WRITE)
        return E_ACCESSDENIED;
    if (store->context)
        return property_read(store->key, property, value);
    if (IsEqualPropertyKey(*property, PKEY_AudioEndpoint_GUID))
    {
        if (!(value->pwszVal = CoTaskMemAlloc(39 * sizeof(WCHAR))))
            return E_OUTOFMEMORY;
        StringFromGUID2(&store->endpoint.guid, value->pwszVal, 39);
        value->vt = VT_LPWSTR;
        return S_OK;
    }
    if (IsEqualPropertyKey(*property, key_friendly_name))
        return read_friendly_name(store->key, value);
    if (IsEqualPropertyKey(*property, key_interface_name))
        return read_adapter_name(store->key, value);
    return property_read(store->key, property, value);
}

static HRESULT WINAPI store_SetValue(IPropertyStore *iface, REFPROPERTYKEY property, REFPROPVARIANT value)
{
    struct property_store *store = store_from_interface(iface);
    HRESULT hr;

    if (!property || !value)
        return E_POINTER;
    if (store->access == STGM_READ)
        return E_ACCESSDENIED;
    if (FAILED(hr = property_write(store->key, property, value)))
        return hr;
    if (store->context)
        effects_notify_property(&store->endpoint, store->context, store->kind, property);
    else
        enumerator_notify_property(&store->endpoint, property);
    return hr;
}

static HRESULT WINAPI store_Commit(IPropertyStore *iface)
{
    return S_OK;
}

static const IPropertyStoreVtbl store_vtbl =
{
    store_QueryInterface,
    store_AddRef,
    store_Release,
    store_GetCount,
    store_GetAt,
    store_GetValue,
    store_SetValue,
    store_Commit
};

static HRESULT open_store(const struct endpoint *endpoint, const WCHAR *subkey, DWORD access, struct property_store **result)
{
    struct property_store *store;
    REGSAM rights;
    HRESULT hr;

    *result = NULL;
    if (access == STGM_READ)
        rights = KEY_QUERY_VALUE;
    else if (access == STGM_WRITE || access == STGM_READWRITE)
        rights = KEY_QUERY_VALUE | KEY_SET_VALUE;
    else
        return E_INVALIDARG;
    if (!(store = calloc(1, sizeof(*store))))
        return E_OUTOFMEMORY;
    store->IPropertyStore_iface.lpVtbl = &store_vtbl;
    store->references = 1;
    store->access = access;
    store->endpoint = *endpoint;
    if (FAILED(hr = endpoint_open_key(endpoint, subkey, rights, &store->key)))
    {
        free(store);
        return hr;
    }
    *result = store;
    return S_OK;
}

HRESULT endpoint_open_store(const struct endpoint *endpoint, DWORD access, IPropertyStore **result)
{
    struct property_store *store;
    HRESULT hr;

    *result = NULL;
    if (SUCCEEDED(hr = open_store(endpoint, L"Properties", access, &store)))
        *result = &store->IPropertyStore_iface;
    return hr;
}

HRESULT effects_open_store(const struct endpoint *endpoint, const WCHAR *subkey, const GUID *context, int kind, DWORD access,
                           IPropertyStore **result)
{
    struct property_store *store;
    HRESULT hr;

    *result = NULL;
    if (FAILED(hr = open_store(endpoint, subkey, access, &store)))
        return hr;
    store->context_guid = *context;
    store->context = &store->context_guid;
    store->kind = kind;
    *result = &store->IPropertyStore_iface;
    return S_OK;
}
