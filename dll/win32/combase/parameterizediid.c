/*
 * PROJECT:     LiberNT COM base library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface identifiers of parameterized Windows Runtime types
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

#define COBJMACROS
#include "objbase.h"
#include "roparameterizediid.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(combase);

typedef struct
{
    ULONG Unknown[6];
    ULONG State[5];
    ULONG Count[2];
    UCHAR Buffer[64];
} SHA_CTX;

void WINAPI A_SHAInit(SHA_CTX *);
void WINAPI A_SHAUpdate(SHA_CTX *, const UCHAR *, UINT);
void WINAPI A_SHAFinal(SHA_CTX *, ULONG *);

C_ASSERT(sizeof(GUID) == 16);

struct active_type
{
    const struct active_type *outer;
    const WCHAR *name;
};

struct signature
{
    char *text;
    size_t length;
    size_t capacity;
    const IRoMetaDataLocator *locator;
    const struct active_type *active;
};

struct metadata_builder
{
    IRoSimpleMetaDataBuilder IRoSimpleMetaDataBuilder_iface;
    struct signature *signature;
    const WCHAR **names;
    UINT32 count;
    UINT32 *index;
    BOOL described;
    HRESULT hr;
};

static const struct
{
    const WCHAR *name;
    const char *signature;
}
basic_types[] =
{
    { L"UInt8", "u1" },
    { L"Int16", "i2" },
    { L"UInt16", "u2" },
    { L"Int32", "i4" },
    { L"UInt32", "u4" },
    { L"Int64", "i8" },
    { L"UInt64", "u8" },
    { L"Single", "f4" },
    { L"Double", "f8" },
    { L"Boolean", "b1" },
    { L"Char16", "c2" },
    { L"String", "string" },
    { L"Guid", "g16" },
    { L"Object", "cinterface(IInspectable)" },
};

static HRESULT append_type(struct signature *signature, const WCHAR **names, UINT32 count, UINT32 *index);

static HRESULT append_text(struct signature *signature, const char *text, size_t length)
{
    size_t capacity;
    char *grown;

    if (length >= signature->capacity - signature->length)
    {
        if (length >= INT_MAX / 2 - signature->length)
            return E_OUTOFMEMORY;
        capacity = max(signature->capacity * 2, signature->length + length + 1);
        if (!(grown = realloc(signature->text, capacity)))
            return E_OUTOFMEMORY;
        signature->text = grown;
        signature->capacity = capacity;
    }
    memcpy(signature->text + signature->length, text, length);
    signature->length += length;
    signature->text[signature->length] = 0;
    return S_OK;
}

static HRESULT append_string(struct signature *signature, const char *text)
{
    return append_text(signature, text, strlen(text));
}

static HRESULT append_name(struct signature *signature, const WCHAR *name)
{
    HRESULT hr;
    char *text;
    int size;

    if (!(size = WideCharToMultiByte(CP_UTF8, 0, name, -1, NULL, 0, NULL, NULL)))
        return HRESULT_FROM_WIN32(GetLastError());
    if (!(text = malloc(size)))
        return E_OUTOFMEMORY;
    if (WideCharToMultiByte(CP_UTF8, 0, name, -1, text, size, NULL, NULL))
        hr = append_string(signature, text);
    else
        hr = HRESULT_FROM_WIN32(GetLastError());
    free(text);
    return hr;
}

static HRESULT append_guid(struct signature *signature, const GUID *guid)
{
    char text[39];

    sprintf(text, "{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}", guid->Data1, guid->Data2, guid->Data3,
            guid->Data4[0], guid->Data4[1], guid->Data4[2], guid->Data4[3], guid->Data4[4], guid->Data4[5],
            guid->Data4[6], guid->Data4[7]);
    return append_string(signature, text);
}

static HRESULT append_type_list(struct signature *signature, const WCHAR **names, UINT32 count)
{
    UINT32 index = 0;
    HRESULT hr;

    if (!count) return E_UNEXPECTED;
    if (!names) return E_INVALIDARG;
    for (;;)
    {
        if (FAILED(hr = append_type(signature, names, count, &index))) return hr;
        if (index == count) return S_OK;
        if (FAILED(hr = append_string(signature, ";"))) return hr;
    }
}

static BOOL is_active(const struct signature *signature, const WCHAR *name)
{
    const struct active_type *type;

    for (type = signature->active; type; type = type->outer)
        if (!wcscmp(type->name, name)) return TRUE;
    return FALSE;
}

static HRESULT append_named_type(struct signature *signature, const char *kind, const WCHAR *name,
                                 const WCHAR **names, UINT32 count, const GUID *iid)
{
    struct active_type type = { signature->active, name };
    HRESULT hr;

    if (FAILED(hr = append_string(signature, kind))) return hr;
    if (FAILED(hr = append_name(signature, name))) return hr;
    if (FAILED(hr = append_string(signature, ";"))) return hr;
    if (iid)
        hr = append_guid(signature, iid);
    else if (is_active(signature, name))
        hr = append_string(signature, "*");
    else
    {
        signature->active = &type;
        hr = append_type_list(signature, names, count);
        signature->active = type.outer;
    }
    if (FAILED(hr)) return hr;
    return append_string(signature, ")");
}

static inline struct metadata_builder *impl_from_IRoSimpleMetaDataBuilder(IRoSimpleMetaDataBuilder *iface)
{
    return CONTAINING_RECORD(iface, struct metadata_builder, IRoSimpleMetaDataBuilder_iface);
}

static HRESULT begin_description(struct metadata_builder *builder, BOOL valid)
{
    if (builder->described || !valid) return builder->hr = E_INVALIDARG;
    builder->described = TRUE;
    return S_OK;
}

static HRESULT WINAPI builder_SetWinRtInterface(IRoSimpleMetaDataBuilder *iface, GUID iid)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, TRUE))) return builder->hr;
    return builder->hr = append_guid(builder->signature, &iid);
}

static HRESULT WINAPI builder_SetDelegate(IRoSimpleMetaDataBuilder *iface, GUID iid)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, TRUE))) return builder->hr;
    if (FAILED(builder->hr = append_string(builder->signature, "delegate("))) return builder->hr;
    if (FAILED(builder->hr = append_guid(builder->signature, &iid))) return builder->hr;
    return builder->hr = append_string(builder->signature, ")");
}

static HRESULT WINAPI builder_SetInterfaceGroupSimpleDefault(IRoSimpleMetaDataBuilder *iface, const WCHAR *name,
                                                             const WCHAR *default_name, const GUID *default_iid)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, name && (default_name || default_iid)))) return builder->hr;
    return builder->hr = append_named_type(builder->signature, "ig(", name, &default_name, 1, default_iid);
}

static HRESULT WINAPI builder_SetInterfaceGroupParameterizedDefault(IRoSimpleMetaDataBuilder *iface, const WCHAR *name,
                                                                    UINT32 count, const WCHAR **names)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, name != NULL))) return builder->hr;
    return builder->hr = append_named_type(builder->signature, "ig(", name, names, count, NULL);
}

static HRESULT WINAPI builder_SetRuntimeClassSimpleDefault(IRoSimpleMetaDataBuilder *iface, const WCHAR *name,
                                                           const WCHAR *default_name, const GUID *default_iid)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, name && (default_name || default_iid)))) return builder->hr;
    return builder->hr = append_named_type(builder->signature, "rc(", name, &default_name, 1, default_iid);
}

static HRESULT WINAPI builder_SetRuntimeClassParameterizedDefault(IRoSimpleMetaDataBuilder *iface, const WCHAR *name,
                                                                  UINT32 count, const WCHAR **names)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, name != NULL))) return builder->hr;
    return builder->hr = append_named_type(builder->signature, "rc(", name, names, count, NULL);
}

static HRESULT WINAPI builder_SetStruct(IRoSimpleMetaDataBuilder *iface, const WCHAR *name, UINT32 count,
                                        const WCHAR **names)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, name != NULL))) return builder->hr;
    if (is_active(builder->signature, name)) return builder->hr = E_UNEXPECTED;
    return builder->hr = append_named_type(builder->signature, "struct(", name, names, count, NULL);
}

static HRESULT WINAPI builder_SetEnum(IRoSimpleMetaDataBuilder *iface, const WCHAR *name, const WCHAR *base_type)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, name && base_type))) return builder->hr;
    return builder->hr = append_named_type(builder->signature, "enum(", name, &base_type, 1, NULL);
}

static HRESULT append_parameterized(struct metadata_builder *builder, const GUID *iid, UINT32 count)
{
    struct signature *signature = builder->signature;
    HRESULT hr;

    if (FAILED(hr = append_string(signature, "pinterface("))) return hr;
    if (FAILED(hr = append_guid(signature, iid))) return hr;
    while (count--)
    {
        if (FAILED(hr = append_string(signature, ";"))) return hr;
        if (FAILED(hr = append_type(signature, builder->names, builder->count, builder->index))) return hr;
    }
    return append_string(signature, ")");
}

static HRESULT WINAPI builder_SetParameterizedInterface(IRoSimpleMetaDataBuilder *iface, GUID iid, UINT32 count)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, TRUE))) return builder->hr;
    return builder->hr = append_parameterized(builder, &iid, count);
}

static HRESULT WINAPI builder_SetParameterizedDelegate(IRoSimpleMetaDataBuilder *iface, GUID iid, UINT32 count)
{
    struct metadata_builder *builder = impl_from_IRoSimpleMetaDataBuilder(iface);

    if (FAILED(begin_description(builder, TRUE))) return builder->hr;
    return builder->hr = append_parameterized(builder, &iid, count);
}

static const IRoSimpleMetaDataBuilderVtbl builder_vtbl =
{
    builder_SetWinRtInterface,
    builder_SetDelegate,
    builder_SetInterfaceGroupSimpleDefault,
    builder_SetInterfaceGroupParameterizedDefault,
    builder_SetRuntimeClassSimpleDefault,
    builder_SetRuntimeClassParameterizedDefault,
    builder_SetStruct,
    builder_SetEnum,
    builder_SetParameterizedInterface,
    builder_SetParameterizedDelegate,
};

static HRESULT append_type(struct signature *signature, const WCHAR **names, UINT32 count, UINT32 *index)
{
    IRoMetaDataLocator *locator = (IRoMetaDataLocator *)signature->locator;
    struct metadata_builder builder = { { &builder_vtbl }, signature, names, count, index, FALSE, S_OK };
    const WCHAR *name;
    HRESULT hr;
    UINT i;

    if (*index >= count || !(name = names[*index])) return E_INVALIDARG;
    ++*index;

    for (i = 0; i < ARRAY_SIZE(basic_types); i++)
        if (!wcscmp(name, basic_types[i].name)) return append_string(signature, basic_types[i].signature);

    if (FAILED(hr = locator->lpVtbl->Locate(locator, name, &builder.IRoSimpleMetaDataBuilder_iface))) return hr;
    if (FAILED(builder.hr)) return builder.hr;
    return builder.described ? S_OK : E_INVALIDARG;
}

static void hash_signature(const struct signature *signature, GUID *iid)
{
    static const BYTE namespace[] = { 0x11, 0xf4, 0x7a, 0xd5, 0x7b, 0x73, 0x42, 0xc0,
                                      0xab, 0xae, 0x87, 0x8b, 0x1e, 0x16, 0xad, 0xee };
    ULONG digest[5];
    SHA_CTX context;

    A_SHAInit(&context);
    A_SHAUpdate(&context, namespace, sizeof(namespace));
    A_SHAUpdate(&context, (const UCHAR *)signature->text, signature->length);
    A_SHAFinal(&context, digest);

    memcpy(iid, digest, sizeof(*iid));
    iid->Data1 = _byteswap_ulong(iid->Data1);
    iid->Data2 = _byteswap_ushort(iid->Data2);
    iid->Data3 = (_byteswap_ushort(iid->Data3) & 0x0fff) | 0x5000;
    iid->Data4[0] = (iid->Data4[0] & 0x3f) | 0x80;
}

/***********************************************************************
 *      RoGetParameterizedTypeInstanceIID (combase.@)
 */
HRESULT WINAPI RoGetParameterizedTypeInstanceIID(UINT32 name_element_count, const WCHAR **name_elements,
                                                 const IRoMetaDataLocator *meta_data_locator, GUID *iid,
                                                 ROPARAMIIDHANDLE *hiid)
{
    struct signature signature = { NULL, 0, 0, meta_data_locator };
    UINT32 index = 0;
    HRESULT hr;

    TRACE("%u, %p, %p, %p, %p\n", name_element_count, name_elements, meta_data_locator, iid, hiid);

    if (hiid) *hiid = NULL;
    if (!iid) return E_INVALIDARG;
    *iid = GUID_NULL;
    if (!name_element_count) return E_UNEXPECTED;
    if (!name_elements || !meta_data_locator) return E_INVALIDARG;

    hr = append_type(&signature, name_elements, name_element_count, &index);
    if (SUCCEEDED(hr) && index != name_element_count) hr = E_INVALIDARG;
    if (FAILED(hr))
    {
        free(signature.text);
        return hr;
    }

    TRACE("signature %s\n", debugstr_a(signature.text));
    hash_signature(&signature, iid);
    if (hiid)
        *hiid = signature.text;
    else
        free(signature.text);
    return S_OK;
}

/***********************************************************************
 *      RoFreeParameterizedTypeExtra (combase.@)
 */
void WINAPI RoFreeParameterizedTypeExtra(ROPARAMIIDHANDLE extra)
{
    free(extra);
}

/***********************************************************************
 *      RoParameterizedTypeExtraGetTypeSignature (combase.@)
 */
const char * WINAPI RoParameterizedTypeExtraGetTypeSignature(ROPARAMIIDHANDLE extra)
{
    return extra;
}
