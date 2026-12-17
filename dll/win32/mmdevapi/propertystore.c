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

/* What Windows puts before every value that is stored as REG_BINARY */
struct property_header
{
    ULONG type;
    ULONG count;
};
C_ASSERT(sizeof(struct property_header) == 8);

struct property_store
{
    IPropertyStore IPropertyStore_iface;
    LONG references;
    DWORD access;
    struct endpoint endpoint;
    HKEY key;
};

const PROPERTYKEY key_description = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
const PROPERTYKEY key_friendly_name = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
/* Programs ask for the first, Windows stores the second */
const PROPERTYKEY key_interface_name = { { 0x026e516e, 0xb814, 0x414b, { 0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22 } }, 2 };
const PROPERTYKEY key_adapter_name = { { 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } }, 6 };
/* "{2}." and the path of the filter that has the connector; IMMDeviceEnumerator::GetDevice takes it */
const PROPERTYKEY key_device_path = { { 0x233164c8, 0x1b2c, 0x4c7d, { 0xbc, 0x68, 0xb6, 0x71, 0x68, 0x7a, 0x25, 0x67 } }, 1 };

static struct property_store *store_from_interface(IPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, struct property_store, IPropertyStore_iface);
}

static void format_property_name(const PROPERTYKEY *property, WCHAR name[PROPERTY_NAME_LENGTH])
{
    WCHAR *end = name + StringFromGUID2(&property->fmtid, name, PROPERTY_NAME_LENGTH) - 1;
    DWORD id = property->pid, divisor = 1;

    assert(end == name + 38);
    *end++ = ',';
    while (id / divisor >= 10)
        divisor *= 10;
    for (; divisor; divisor /= 10)
        *end++ = (WCHAR)('0' + id / divisor % 10);
    *end = 0;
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

/* The size of a type that has one, as it is stored: a boolean takes four bytes */
static ULONG stored_size(VARTYPE type)
{
    switch (type)
    {
        case VT_I1:
        case VT_UI1:
            return 1;
        case VT_I2:
        case VT_UI2:
            return 2;
        case VT_BOOL:
        case VT_I4:
        case VT_UI4:
        case VT_INT:
        case VT_UINT:
        case VT_R4:
        case VT_ERROR:
            return 4;
        case VT_I8:
        case VT_UI8:
        case VT_R8:
        case VT_CY:
        case VT_DATE:
        case VT_FILETIME:
            return 8;
        case VT_CLSID:
            return sizeof(GUID);
        default:
            return 0;
    }
}

static HRESULT read_string_list(const WCHAR *text, ULONG length, PROPVARIANT *value)
{
    ULONG count = 0, i, start;
    LPWSTR *strings;

    for (i = start = 0; i < length; i++)
    {
        if (text[i])
            continue;
        if (i == start)
            break;
        count++;
        start = i + 1;
    }
    if (!(strings = CoTaskMemAlloc(max(count, 1) * sizeof(*strings))))
        return E_OUTOFMEMORY;
    ZeroMemory(strings, max(count, 1) * sizeof(*strings));
    value->vt = VT_VECTOR | VT_LPWSTR;
    value->calpwstr.cElems = count;
    value->calpwstr.pElems = strings;
    for (i = 0; i < count; i++)
    {
        ULONG size = (lstrlenW(text) + 1) * sizeof(WCHAR);

        if (!(strings[i] = CoTaskMemAlloc(size)))
        {
            PropVariantClear(value);
            return E_OUTOFMEMORY;
        }
        CopyMemory(strings[i], text, size);
        text += size / sizeof(WCHAR);
    }
    return S_OK;
}

static HRESULT read_binary(const BYTE *data, ULONG size, PROPVARIANT *value)
{
    const struct property_header *header = (const struct property_header *)data;
    const BYTE *content = data + sizeof(*header);
    ULONG element, length;
    void *copy;

    if (size < sizeof(*header) || header->type > MAXWORD)
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    length = size - sizeof(*header);
    element = stored_size(header->type & VT_TYPEMASK);

    if (header->type == VT_BLOB)
    {
        if (!(copy = CoTaskMemAlloc(max(length, 1))))
            return E_OUTOFMEMORY;
        CopyMemory(copy, content, length);
        value->vt = VT_BLOB;
        value->blob.cbSize = length;
        value->blob.pBlobData = copy;
        return S_OK;
    }
    if (header->type & VT_VECTOR)
    {
        /* TODO: vectors of booleans and of types without a fixed size */
        if (!element || (header->type & VT_TYPEMASK) == VT_BOOL || header->type & ~(VT_VECTOR | VT_TYPEMASK) ||
            header->count > length / element)
            return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        if (!(copy = CoTaskMemAlloc(max(header->count * element, 1))))
            return E_OUTOFMEMORY;
        CopyMemory(copy, content, header->count * element);
        value->vt = (VARTYPE)header->type;
        value->caub.cElems = header->count;
        value->caub.pElems = copy;
        return S_OK;
    }
    if (!element || header->type & ~VT_TYPEMASK || header->count != 1 || length < element)
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (header->type == VT_CLSID)
    {
        if (!(value->puuid = CoTaskMemAlloc(sizeof(GUID))))
            return E_OUTOFMEMORY;
        CopyMemory(value->puuid, content, sizeof(GUID));
    }
    else if (header->type == VT_BOOL)
        value->boolVal = *(const SHORT *)content;
    else
        CopyMemory(&value->bVal, content, element);
    value->vt = (VARTYPE)header->type;
    return S_OK;
}

HRESULT property_read(HKEY key, const PROPERTYKEY *property, PROPVARIANT *value)
{
    WCHAR name[PROPERTY_NAME_LENGTH];
    DWORD type, size = 0, allocated;
    BYTE *data = NULL;
    LSTATUS error;
    HRESULT hr;

    PropVariantInit(value);
    format_property_name(property, name);
    error = RegQueryValueExW(key, name, NULL, &type, NULL, &size);
    while (!error || error == ERROR_MORE_DATA)
    {
        /* Two more characters end a string and a list that were stored without an end */
        allocated = size + 2 * sizeof(WCHAR);
        free(data);
        if (!(data = calloc(1, allocated)))
            return E_OUTOFMEMORY;
        size = allocated - 2 * sizeof(WCHAR);
        error = RegQueryValueExW(key, name, NULL, &type, data, &size);
        if (!error)
            break;
    }
    if (error)
    {
        free(data);
        return error == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(error);
    }

    switch (type)
    {
        case REG_SZ:
            size = (lstrlenW((WCHAR *)data) + 1) * sizeof(WCHAR);
            if (!(value->pwszVal = CoTaskMemAlloc(size)))
            {
                hr = E_OUTOFMEMORY;
                break;
            }
            CopyMemory(value->pwszVal, data, size);
            value->vt = VT_LPWSTR;
            hr = S_OK;
            break;
        case REG_DWORD:
            value->ulVal = *(DWORD *)data;
            value->vt = VT_UI4;
            hr = size == sizeof(DWORD) ? S_OK : HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            break;
        case REG_MULTI_SZ:
            hr = read_string_list((WCHAR *)data, size / sizeof(WCHAR) + 2, value);
            break;
        case REG_BINARY:
            hr = read_binary(data, size, value);
            break;
        default:
            hr = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            break;
    }
    free(data);
    if (FAILED(hr))
        PropVariantInit(value);
    return hr;
}

static HRESULT write_binary(HKEY key, const WCHAR *name, ULONG type, ULONG count, const void *content, ULONG size)
{
    struct property_header *header;
    LSTATUS error;

    if (size > MAXLONG - sizeof(*header) || !(header = malloc(sizeof(*header) + size)))
        return E_OUTOFMEMORY;
    header->type = type;
    header->count = count;
    if (size)
        CopyMemory(header + 1, content, size);
    error = RegSetValueExW(key, name, 0, REG_BINARY, (const BYTE *)header, sizeof(*header) + size);
    free(header);
    return HRESULT_FROM_WIN32(error);
}

static HRESULT write_string_list(HKEY key, const WCHAR *name, const CALPWSTR *list)
{
    ULONG length = 1, i;
    WCHAR *text, *end;
    LSTATUS error;

    for (i = 0; i < list->cElems; i++)
    {
        if (!list->pElems[i] || !list->pElems[i][0])
            return E_INVALIDARG;
        length += lstrlenW(list->pElems[i]) + 1;
    }
    if (!(text = malloc(length * sizeof(WCHAR))))
        return E_OUTOFMEMORY;
    for (i = 0, end = text; i < list->cElems; i++)
    {
        lstrcpyW(end, list->pElems[i]);
        end += lstrlenW(end) + 1;
    }
    *end = 0;
    error = RegSetValueExW(key, name, 0, REG_MULTI_SZ, (const BYTE *)text, length * sizeof(WCHAR));
    free(text);
    return HRESULT_FROM_WIN32(error);
}

HRESULT property_write(HKEY key, const PROPERTYKEY *property, const PROPVARIANT *value)
{
    WCHAR name[PROPERTY_NAME_LENGTH];
    ULONG element;
    LSTATUS error;
    LONG boolean;

    format_property_name(property, name);
    switch (value->vt)
    {
        case VT_EMPTY:
            error = RegDeleteValueW(key, name);
            return error == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(error);
        case VT_LPWSTR:
            if (!value->pwszVal)
                return E_INVALIDARG;
            error = RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value->pwszVal,
                                   (lstrlenW(value->pwszVal) + 1) * sizeof(WCHAR));
            return HRESULT_FROM_WIN32(error);
        case VT_UI4:
            error = RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&value->ulVal, sizeof(DWORD));
            return HRESULT_FROM_WIN32(error);
        case VT_VECTOR | VT_LPWSTR:
            return write_string_list(key, name, &value->calpwstr);
        case VT_BLOB:
            if (value->blob.cbSize && !value->blob.pBlobData)
                return E_INVALIDARG;
            return write_binary(key, name, VT_BLOB, 1, value->blob.pBlobData, value->blob.cbSize);
        case VT_CLSID:
            return value->puuid ? write_binary(key, name, VT_CLSID, 1, value->puuid, sizeof(GUID)) : E_INVALIDARG;
        case VT_BOOL:
            boolean = value->boolVal ? MAKELONG(VARIANT_TRUE, 0) : 0;
            return write_binary(key, name, VT_BOOL, 1, &boolean, sizeof(boolean));
        default:
            break;
    }

    element = stored_size(value->vt & VT_TYPEMASK);
    if (!element)
        return E_NOTIMPL; /* TODO: the types without a fixed size */
    if (!(value->vt & ~VT_TYPEMASK))
        return write_binary(key, name, value->vt, 1, &value->bVal, element);
    if ((value->vt & ~VT_TYPEMASK) != VT_VECTOR || (value->vt & VT_TYPEMASK) == VT_BOOL)
        return E_NOTIMPL;
    if ((value->caub.cElems && !value->caub.pElems) || value->caub.cElems > MAXLONG / element)
        return E_INVALIDARG;
    return write_binary(key, name, value->vt, value->caub.cElems, value->caub.pElems, value->caub.cElems * element);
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
        return STG_E_ACCESSDENIED;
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
        return STG_E_ACCESSDENIED;
    if (SUCCEEDED(hr = property_write(store->key, property, value)))
        enumerator_notify_property(&store->endpoint, property);
    return hr;
}

static HRESULT WINAPI store_Commit(IPropertyStore *iface)
{
    return store_from_interface(iface)->access == STGM_READ ? STG_E_ACCESSDENIED : S_OK;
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

HRESULT endpoint_open_store(const struct endpoint *endpoint, DWORD access, IPropertyStore **result)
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
    if (FAILED(hr = endpoint_open_key(endpoint, L"Properties", rights, &store->key)))
    {
        free(store);
        return hr;
    }
    *result = &store->IPropertyStore_iface;
    return S_OK;
}
