/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Property values in the registry; part of mmdevapi.dll and audioses.dll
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

const PROPERTYKEY key_description = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
const PROPERTYKEY key_friendly_name = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
/* Programs ask for the first, Windows stores the second */
const PROPERTYKEY key_interface_name = { { 0x026e516e, 0xb814, 0x414b, { 0x83, 0xcd, 0x85, 0x6d, 0x6f, 0xef, 0x48, 0x22 } }, 2 };
const PROPERTYKEY key_adapter_name = { { 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } }, 6 };
/* "{2}." and the path of the filter that has the connector; IMMDeviceEnumerator::GetDevice takes it */
const PROPERTYKEY key_device_path = { { 0x233164c8, 0x1b2c, 0x4c7d, { 0xbc, 0x68, 0xb6, 0x71, 0x68, 0x7a, 0x25, 0x67 } }, 1 };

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
