/*
 *    DWrite
 *
 * Copyright 2012 Nikolay Sivov for CodeWeavers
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

#define COBJMACROS

#ifdef __LIBERNT__
#include <assert.h>
#endif
#include <stdarg.h>
#include <math.h>

#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "winreg.h"
#include "winternl.h"

#include "initguid.h"

#include "dwrite_private.h"
#include "unixlib.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(dwrite);

HMODULE dwrite_module = 0;
static IDWriteFactory7 *shared_factory;
static void release_shared_factory(IDWriteFactory7 *factory);

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD reason, LPVOID reserved)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
        dwrite_module = hinstDLL;
        DisableThreadLibraryCalls( hinstDLL );
#ifdef __LIBERNT__
        UNIX_CALL(process_attach, NULL);
#else
        if (!__wine_init_unix_call())
            UNIX_CALL(process_attach, NULL);
#endif
        init_local_fontfile_loader();
        break;
    case DLL_PROCESS_DETACH:
        if (reserved) break;
        release_shared_factory(shared_factory);
        release_system_fallback_data();
        UNIX_CALL(process_detach, NULL);
    }
    return TRUE;
}

struct renderingparams
{
    IDWriteRenderingParams3 IDWriteRenderingParams3_iface;
    LONG refcount;

    float gamma;
    float contrast;
    float grayscalecontrast;
    float cleartype_level;
    DWRITE_PIXEL_GEOMETRY geometry;
    DWRITE_RENDERING_MODE1 mode;
    DWRITE_GRID_FIT_MODE gridfit;
};

static inline struct renderingparams *impl_from_IDWriteRenderingParams3(IDWriteRenderingParams3 *iface)
{
    return CONTAINING_RECORD(iface, struct renderingparams, IDWriteRenderingParams3_iface);
}

static HRESULT WINAPI renderingparams_QueryInterface(IDWriteRenderingParams3 *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteRenderingParams3) ||
        IsEqualIID(riid, &IID_IDWriteRenderingParams2) ||
        IsEqualIID(riid, &IID_IDWriteRenderingParams1) ||
        IsEqualIID(riid, &IID_IDWriteRenderingParams) ||
        IsEqualIID(riid, &IID_IUnknown))
    {
        *obj = iface;
        IDWriteRenderingParams3_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;

    return E_NOINTERFACE;
}

static ULONG WINAPI renderingparams_AddRef(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);
    ULONG refcount = InterlockedIncrement(&params->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI renderingparams_Release(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);
    ULONG refcount = InterlockedDecrement(&params->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    if (!refcount)
        free(params);

    return refcount;
}

static float WINAPI renderingparams_GetGamma(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return params->gamma;
}

static float WINAPI renderingparams_GetEnhancedContrast(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return params->contrast;
}

static float WINAPI renderingparams_GetClearTypeLevel(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return params->cleartype_level;
}

static DWRITE_PIXEL_GEOMETRY WINAPI renderingparams_GetPixelGeometry(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return params->geometry;
}

static DWRITE_RENDERING_MODE rendering_mode_from_mode1(DWRITE_RENDERING_MODE1 mode)
{
    static const DWRITE_RENDERING_MODE rendering_modes[] = {
        DWRITE_RENDERING_MODE_DEFAULT,           /* DWRITE_RENDERING_MODE1_DEFAULT */
        DWRITE_RENDERING_MODE_ALIASED,           /* DWRITE_RENDERING_MODE1_ALIASED */
        DWRITE_RENDERING_MODE_GDI_CLASSIC,       /* DWRITE_RENDERING_MODE1_GDI_CLASSIC */
        DWRITE_RENDERING_MODE_GDI_NATURAL,       /* DWRITE_RENDERING_MODE1_GDI_NATURAL */
        DWRITE_RENDERING_MODE_NATURAL,           /* DWRITE_RENDERING_MODE1_NATURAL */
        DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, /* DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC */
        DWRITE_RENDERING_MODE_OUTLINE,           /* DWRITE_RENDERING_MODE1_OUTLINE */
        DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, /* DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED */
    };

    return rendering_modes[mode];
}

static DWRITE_RENDERING_MODE WINAPI renderingparams_GetRenderingMode(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return rendering_mode_from_mode1(params->mode);
}

static float WINAPI renderingparams1_GetGrayscaleEnhancedContrast(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return params->grayscalecontrast;
}

static DWRITE_GRID_FIT_MODE WINAPI renderingparams2_GetGridFitMode(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return params->gridfit;
}

static DWRITE_RENDERING_MODE1 WINAPI renderingparams3_GetRenderingMode1(IDWriteRenderingParams3 *iface)
{
    struct renderingparams *params = impl_from_IDWriteRenderingParams3(iface);

    TRACE("%p.\n", iface);

    return params->mode;
}

static const IDWriteRenderingParams3Vtbl renderingparamsvtbl =
{
    renderingparams_QueryInterface,
    renderingparams_AddRef,
    renderingparams_Release,
    renderingparams_GetGamma,
    renderingparams_GetEnhancedContrast,
    renderingparams_GetClearTypeLevel,
    renderingparams_GetPixelGeometry,
    renderingparams_GetRenderingMode,
    renderingparams1_GetGrayscaleEnhancedContrast,
    renderingparams2_GetGridFitMode,
    renderingparams3_GetRenderingMode1
};

static HRESULT create_renderingparams(float gamma, float contrast, float grayscalecontrast, float cleartype_level,
        DWRITE_PIXEL_GEOMETRY geometry, DWRITE_RENDERING_MODE1 mode, DWRITE_GRID_FIT_MODE gridfit,
        IDWriteRenderingParams3 **params)
{
    struct renderingparams *object;

    *params = NULL;

    if (gamma <= 0.0f || gamma > 256.0f || contrast < 0.0f || grayscalecontrast < 0.0f || cleartype_level < 0.0f)
        return E_INVALIDARG;

    if ((UINT32)gridfit > DWRITE_GRID_FIT_MODE_ENABLED || (UINT32)geometry > DWRITE_PIXEL_GEOMETRY_BGR)
        return E_INVALIDARG;

    if (!(object = malloc(sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IDWriteRenderingParams3_iface.lpVtbl = &renderingparamsvtbl;
    object->refcount = 1;

    object->gamma = gamma;
    object->contrast = contrast;
    object->grayscalecontrast = grayscalecontrast;
    object->cleartype_level = cleartype_level;
    object->geometry = geometry;
    object->mode = mode;
    object->gridfit = gridfit;

    *params = &object->IDWriteRenderingParams3_iface;

    return S_OK;
}

struct localizedpair {
    WCHAR *locale;
    WCHAR *string;
};

struct localizedstrings
{
    IDWriteLocalizedStrings IDWriteLocalizedStrings_iface;
    IDWriteStringList IDWriteStringList_iface;
    LONG refcount;

    struct localizedpair *data;
    size_t size;
    size_t count;
};

static inline struct localizedstrings *impl_from_IDWriteLocalizedStrings(IDWriteLocalizedStrings *iface)
{
    return CONTAINING_RECORD(iface, struct localizedstrings, IDWriteLocalizedStrings_iface);
}

static HRESULT WINAPI localizedstrings_QueryInterface(IDWriteLocalizedStrings *iface, REFIID riid, void **obj)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);

    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDWriteLocalizedStrings))
    {
        *obj = iface;
        IDWriteLocalizedStrings_AddRef(iface);
        return S_OK;
    }

    if (strings->IDWriteStringList_iface.lpVtbl && IsEqualIID(riid, &IID_IDWriteStringList))
    {
        *obj = &strings->IDWriteStringList_iface;
        IDWriteLocalizedStrings_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;

    return E_NOINTERFACE;
}

static ULONG WINAPI localizedstrings_AddRef(IDWriteLocalizedStrings *iface)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    ULONG refcount = InterlockedIncrement(&strings->refcount);

    TRACE("%p, refcount %ld.\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI localizedstrings_Release(IDWriteLocalizedStrings *iface)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    ULONG refcount = InterlockedDecrement(&strings->refcount);
    size_t i;

    TRACE("%p, refcount %ld.\n", iface, refcount);

    if (!refcount)
    {
        for (i = 0; i < strings->count; ++i)
        {
            free(strings->data[i].locale);
            free(strings->data[i].string);
        }

        free(strings->data);
        free(strings);
    }

    return refcount;
}

static UINT32 WINAPI localizedstrings_GetCount(IDWriteLocalizedStrings *iface)
{
    TRACE("%p.\n", iface);

    return get_localizedstrings_count(iface);
}

static HRESULT WINAPI localizedstrings_FindLocaleName(IDWriteLocalizedStrings *iface,
    WCHAR const *locale_name, UINT32 *index, BOOL *exists)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    size_t i;

    TRACE("%p, %s, %p, %p.\n", iface, debugstr_w(locale_name), index, exists);

    *exists = FALSE;
    *index = ~0;

    for (i = 0; i < strings->count; ++i)
    {
        if (!wcsicmp(strings->data[i].locale, locale_name))
        {
            *exists = TRUE;
            *index = i;
            break;
        }
    }

    return S_OK;
}

static HRESULT WINAPI localizedstrings_GetLocaleNameLength(IDWriteLocalizedStrings *iface, UINT32 index, UINT32 *length)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);

    TRACE("%p, %u, %p.\n", iface, index, length);

    if (index >= strings->count)
    {
        *length = (UINT32)-1;
        return E_FAIL;
    }

    *length = wcslen(strings->data[index].locale);
    return S_OK;
}

static HRESULT WINAPI localizedstrings_GetLocaleName(IDWriteLocalizedStrings *iface, UINT32 index, WCHAR *buffer, UINT32 size)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);

    TRACE("%p, %u, %p, %u.\n", iface, index, buffer, size);

    if (index >= strings->count)
    {
        if (buffer) *buffer = 0;
        return E_FAIL;
    }

    if (size < wcslen(strings->data[index].locale) + 1)
    {
        if (buffer) *buffer = 0;
        return E_NOT_SUFFICIENT_BUFFER;
    }

    wcscpy(buffer, strings->data[index].locale);
    return S_OK;
}

static HRESULT WINAPI localizedstrings_GetStringLength(IDWriteLocalizedStrings *iface, UINT32 index, UINT32 *length)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);

    TRACE("%p, %u, %p.\n", iface, index, length);

    if (index >= strings->count)
    {
        *length = ~0u;
        return E_FAIL;
    }

    *length = wcslen(strings->data[index].string);
    return S_OK;
}

static HRESULT WINAPI localizedstrings_GetString(IDWriteLocalizedStrings *iface, UINT32 index, WCHAR *buffer, UINT32 size)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);

    TRACE("%p, %u, %p, %u.\n", iface, index, buffer, size);

    if (index >= strings->count)
    {
        if (buffer) *buffer = 0;
        return E_FAIL;
    }

    if (size < wcslen(strings->data[index].string) + 1)
    {
        if (buffer) *buffer = 0;
        return E_NOT_SUFFICIENT_BUFFER;
    }

    wcscpy(buffer, strings->data[index].string);
    return S_OK;
}

static const IDWriteLocalizedStringsVtbl localizedstringsvtbl =
{
    localizedstrings_QueryInterface,
    localizedstrings_AddRef,
    localizedstrings_Release,
    localizedstrings_GetCount,
    localizedstrings_FindLocaleName,
    localizedstrings_GetLocaleNameLength,
    localizedstrings_GetLocaleName,
    localizedstrings_GetStringLength,
    localizedstrings_GetString
};

HRESULT create_localizedstrings(IDWriteLocalizedStrings **strings)
{
    struct localizedstrings *object;

    *strings = NULL;

    if (!(object = calloc(1, sizeof(*object))))
        return E_OUTOFMEMORY;

    object->IDWriteLocalizedStrings_iface.lpVtbl = &localizedstringsvtbl;
    object->refcount = 1;

    *strings = &object->IDWriteLocalizedStrings_iface;

    return S_OK;
}

static HRESULT append_localizedstring(struct localizedstrings *strings, const WCHAR *locale, const WCHAR *string)
{
    size_t count = strings->count;

    if (!dwrite_array_reserve((void **)&strings->data, &strings->size, count + 1, sizeof(*strings->data)))
        return E_OUTOFMEMORY;

    strings->data[count].locale = wcsdup(locale);
    strings->data[count].string = wcsdup(string);
    if (!strings->data[count].locale || !strings->data[count].string)
    {
        free(strings->data[count].locale);
        free(strings->data[count].string);
        return E_OUTOFMEMORY;
    }
    wcslwr(strings->data[count].locale);
    strings->count++;

    return S_OK;
}

HRESULT add_localizedstring(IDWriteLocalizedStrings *iface, const WCHAR *locale, const WCHAR *string)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    size_t i;

    /* Make sure there's no duplicates, unless it's empty. This is used by dlng/slng entries of 'meta' table. */
    if (*locale)
    {
        for (i = 0; i < strings->count; i++)
            if (!wcsicmp(strings->data[i].locale, locale))
                return S_OK;
    }

    return append_localizedstring(strings, locale, string);
}

HRESULT add_localizedstring_sorted(IDWriteLocalizedStrings *iface, const WCHAR *locale, const WCHAR *string)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    size_t index, last = strings->count;
    struct localizedpair pair;
    HRESULT hr;

    if (FAILED(hr = append_localizedstring(strings, locale, string)))
        return hr;

    pair = strings->data[last];
    for (index = last; index && wcscmp(strings->data[index - 1].locale, pair.locale) > 0; --index)
        strings->data[index] = strings->data[index - 1];
    strings->data[index] = pair;
    return S_OK;
}

HRESULT clone_localizedstrings(IDWriteLocalizedStrings *iface, IDWriteLocalizedStrings **ret)
{
    struct localizedstrings *strings, *strings_clone;
    size_t i;

    *ret = NULL;

    if (!iface)
        return S_FALSE;

    strings = impl_from_IDWriteLocalizedStrings(iface);
    if (!(strings_clone = calloc(1, sizeof(*strings_clone))))
        return E_OUTOFMEMORY;

    if (!dwrite_array_reserve((void **)&strings_clone->data, &strings_clone->size, strings->count,
            sizeof(*strings_clone->data)))
    {
        free(strings_clone);
        return E_OUTOFMEMORY;
    }

    strings_clone->IDWriteLocalizedStrings_iface.lpVtbl = &localizedstringsvtbl;
    strings_clone->refcount = 1;
    strings_clone->count = strings->count;

    for (i = 0; i < strings_clone->count; ++i)
    {
        strings_clone->data[i].locale = wcsdup(strings->data[i].locale);
        strings_clone->data[i].string = wcsdup(strings->data[i].string);
    }

    *ret = &strings_clone->IDWriteLocalizedStrings_iface;

    return S_OK;
}

void set_en_localizedstring(IDWriteLocalizedStrings *iface, const WCHAR *string)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    UINT32 i;

    for (i = 0; i < strings->count; i++)
    {
        if (!wcsicmp(strings->data[i].locale, L"en-US"))
        {
            free(strings->data[i].string);
            strings->data[i].string = wcsdup(string);
            break;
        }
    }
}

static int __cdecl localizedstrings_sorting_compare(const void *left, const void *right)
{
    const struct localizedpair *_l = left, *_r = right;

    return wcscmp(_l->locale, _r->locale);
};

void sort_localizedstrings(IDWriteLocalizedStrings *iface)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);

    qsort(strings->data, strings->count, sizeof(*strings->data), localizedstrings_sorting_compare);
}

unsigned int get_localizedstrings_count(IDWriteLocalizedStrings *iface)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    return strings->count;
}

BOOL localizedstrings_contains(IDWriteLocalizedStrings *iface, const WCHAR *str)
{
    struct localizedstrings *strings = impl_from_IDWriteLocalizedStrings(iface);
    unsigned int i;

    for (i = 0; i < strings->count; ++i)
    {
        if (!wcsicmp(strings->data[i].string, str)) return TRUE;
    }

    return FALSE;
}

static IDWriteLocalizedStrings *localizedstrings_from_stringlist(IDWriteStringList *iface)
{
    struct localizedstrings *strings = CONTAINING_RECORD(iface, struct localizedstrings, IDWriteStringList_iface);
    return &strings->IDWriteLocalizedStrings_iface;
}

static HRESULT WINAPI stringlist_QueryInterface(IDWriteStringList *iface, REFIID riid, void **object)
{
    return IDWriteLocalizedStrings_QueryInterface(localizedstrings_from_stringlist(iface), riid, object);
}

static ULONG WINAPI stringlist_AddRef(IDWriteStringList *iface)
{
    return IDWriteLocalizedStrings_AddRef(localizedstrings_from_stringlist(iface));
}

static ULONG WINAPI stringlist_Release(IDWriteStringList *iface)
{
    return IDWriteLocalizedStrings_Release(localizedstrings_from_stringlist(iface));
}

static UINT32 WINAPI stringlist_GetCount(IDWriteStringList *iface)
{
    return IDWriteLocalizedStrings_GetCount(localizedstrings_from_stringlist(iface));
}

static HRESULT WINAPI stringlist_GetLocaleNameLength(IDWriteStringList *iface, UINT32 index, UINT32 *length)
{
    return IDWriteLocalizedStrings_GetLocaleNameLength(localizedstrings_from_stringlist(iface), index, length);
}

static HRESULT WINAPI stringlist_GetLocaleName(IDWriteStringList *iface, UINT32 index, WCHAR *name, UINT32 size)
{
    if (!size)
        return E_NOT_SUFFICIENT_BUFFER;
    if (!name)
        return E_INVALIDARG;
    return IDWriteLocalizedStrings_GetLocaleName(localizedstrings_from_stringlist(iface), index, name, size);
}

static HRESULT WINAPI stringlist_GetStringLength(IDWriteStringList *iface, UINT32 index, UINT32 *length)
{
    return IDWriteLocalizedStrings_GetStringLength(localizedstrings_from_stringlist(iface), index, length);
}

static HRESULT WINAPI stringlist_GetString(IDWriteStringList *iface, UINT32 index, WCHAR *text, UINT32 size)
{
    if (!size)
        return E_NOT_SUFFICIENT_BUFFER;
    if (!text)
        return E_INVALIDARG;
    return IDWriteLocalizedStrings_GetString(localizedstrings_from_stringlist(iface), index, text, size);
}

static const IDWriteStringListVtbl stringlist_vtbl =
{
    stringlist_QueryInterface,
    stringlist_AddRef,
    stringlist_Release,
    stringlist_GetCount,
    stringlist_GetLocaleNameLength,
    stringlist_GetLocaleName,
    stringlist_GetStringLength,
    stringlist_GetString,
};

HRESULT create_font_property_list(IDWriteStringList **ret)
{
    IDWriteLocalizedStrings *iface;
    struct localizedstrings *strings;
    HRESULT hr;

    *ret = NULL;
    if (FAILED(hr = create_localizedstrings(&iface)))
        return hr;

    strings = impl_from_IDWriteLocalizedStrings(iface);
    strings->IDWriteStringList_iface.lpVtbl = &stringlist_vtbl;
    *ret = &strings->IDWriteStringList_iface;
    return S_OK;
}

static const struct localizedpair *find_font_property_locale(const struct localizedstrings *strings,
        const WCHAR *locale, size_t length)
{
    size_t i, language;

    if (!length)
        return NULL;

    for (i = 0; i < strings->count; ++i)
    {
        if (wcslen(strings->data[i].locale) == length && !wcsnicmp(strings->data[i].locale, locale, length))
            return &strings->data[i];
    }

    for (language = 0; language < length && locale[language] != '-'; ++language) {}
    for (i = 0; i < strings->count; ++i)
    {
        const WCHAR *candidate = strings->data[i].locale;
        if (!wcsnicmp(candidate, locale, language) && (!candidate[language] || candidate[language] == '-'))
            return &strings->data[i];
    }
    return NULL;
}

static const struct localizedpair *choose_font_property_locale(const struct localizedstrings *strings,
        const WCHAR *preferred)
{
    const struct localizedpair *pair;
    const WCHAR *end;
    WCHAR locale[LOCALE_NAME_MAX_LENGTH];
    int length;

    while (*preferred)
    {
        end = preferred + wcscspn(preferred, L";,");
        if ((pair = find_font_property_locale(strings, preferred, end - preferred)))
            return pair;
        preferred = *end ? end + 1 : end;
    }
    length = GetUserDefaultLocaleName(locale, ARRAY_SIZE(locale));
    if (length > 1 && (pair = find_font_property_locale(strings, locale, length - 1)))
        return pair;
    if ((pair = find_font_property_locale(strings, L"en-us", 5)))
        return pair;
    return &strings->data[0];
}

HRESULT font_property_list_add_strings(IDWriteStringList *iface, IDWriteLocalizedStrings *properties,
        const WCHAR *preferred_locales)
{
    struct localizedstrings *target = impl_from_IDWriteLocalizedStrings(localizedstrings_from_stringlist(iface));
    const struct localizedstrings *source = impl_from_IDWriteLocalizedStrings(properties);
    const struct localizedpair *entries = source->data;
    size_t i, j, count = source->count;
    HRESULT hr;

    if (!count)
        return S_OK;
    if (preferred_locales)
    {
        entries = choose_font_property_locale(source, preferred_locales);
        count = 1;
    }

    for (i = 0; i < count; ++i)
    {
        for (j = 0; j < target->count; ++j)
        {
            if ((preferred_locales || !wcsicmp(target->data[j].locale, entries[i].locale)) &&
                    !wcsicmp(target->data[j].string, entries[i].string))
                break;
        }
        if (j == target->count && FAILED(hr = append_localizedstring(target, entries[i].locale, entries[i].string)))
            return hr;
    }
    return S_OK;
}

struct collectionloader
{
    struct list entry;
    IDWriteFontCollectionLoader *loader;
};

struct fileloader
{
    struct list entry;
    struct list fontfaces;
    IDWriteFontFileLoader *loader;
};

enum system_fontset_kind
{
    SYSTEM_FONTSET_LEGACY,
    SYSTEM_FONTSET_LOCAL,
    SYSTEM_FONTSET_COUNT,
};

struct system_fonts_timestamp
{
    FILETIME machine;
    FILETIME user;
};

struct dwritefactory
{
    IDWriteFactory7 IDWriteFactory7_iface;
    IDWriteFontDownloadQueue IDWriteFontDownloadQueue_iface;
    LONG refcount;
#ifdef __LIBERNT__
    /* COM references plus the references objects hold without counting in refcount */
    LONG lifetime;
#endif

    IDWriteFontCollection *system_collections[DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE + 1];
    IDWriteFontCollection1 *eudc_collection;
    IDWriteGdiInterop1 *gdiinterop;
    IDWriteFontFallback1 *fallback;

    struct system_fonts_timestamp system_set_timestamp;
    struct font_expiration *system_expiration;
    IDWriteFontSet4 *system_sets[SYSTEM_FONTSET_COUNT];

    IDWriteFontFileLoader *localfontfileloader;
    struct list localfontfaces;

    struct list collection_loaders;
    struct list file_loaders;

    IDWriteFontDownloadListener **download_listeners;
    UINT32 download_listener_count;
    size_t download_listener_capacity;
    UINT64 download_generation;

    CRITICAL_SECTION cs;
};

static inline struct dwritefactory *impl_from_IDWriteFactory7(IDWriteFactory7 *iface)
{
    return CONTAINING_RECORD(iface, struct dwritefactory, IDWriteFactory7_iface);
}

static void release_fontface_cache(struct list *fontfaces)
{
    struct fontfacecached *fontface, *fontface2;

    LIST_FOR_EACH_ENTRY_SAFE(fontface, fontface2, fontfaces, struct fontfacecached, entry) {
        list_remove(&fontface->entry);
        fontface_detach_from_cache(fontface->fontface);
        free(fontface);
    }
}

static void release_fileloader(struct fileloader *fileloader)
{
    list_remove(&fileloader->entry);
    release_fontface_cache(&fileloader->fontfaces);
    IDWriteFontFileLoader_Release(fileloader->loader);
    free(fileloader);
}

static void factory_cleanup_fontset(struct dwritefactory *factory)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(factory->system_sets); ++i)
    {
        if (factory->system_sets[i])
        {
            fontset_release_cached_set(factory->system_sets[i]);
            factory->system_sets[i] = NULL;
        }
    }
    release_font_expiration(factory->system_expiration);
    factory->system_expiration = NULL;
}

static void release_dwritefactory(struct dwritefactory *factory)
{
    struct fileloader *fileloader, *fileloader2;
    struct collectionloader *loader, *loader2;
    unsigned int i;

    EnterCriticalSection(&factory->cs);
    release_fontface_cache(&factory->localfontfaces);
    LeaveCriticalSection(&factory->cs);

    LIST_FOR_EACH_ENTRY_SAFE(loader, loader2, &factory->collection_loaders, struct collectionloader, entry) {
        list_remove(&loader->entry);
        IDWriteFontCollectionLoader_Release(loader->loader);
        free(loader);
    }

    LIST_FOR_EACH_ENTRY_SAFE(fileloader, fileloader2, &factory->file_loaders, struct fileloader, entry)
        release_fileloader(fileloader);

    for (i = 0; i < ARRAY_SIZE(factory->system_collections); ++i)
    {
        if (factory->system_collections[i])
            IDWriteFontCollection_Release(factory->system_collections[i]);
    }
    factory_cleanup_fontset(factory);
    if (factory->eudc_collection)
        IDWriteFontCollection1_Release(factory->eudc_collection);
    if (factory->fallback)
        release_system_fontfallback(factory->fallback);

    for (i = 0; i < factory->download_listener_count; ++i)
    {
        if (factory->download_listeners[i])
            IDWriteFontDownloadListener_Release(factory->download_listeners[i]);
    }
    free(factory->download_listeners);

    factory->cs.DebugInfo->Spare[0] = 0;
    DeleteCriticalSection(&factory->cs);
    free(factory);
}

static void release_shared_factory(IDWriteFactory7 *iface)
{
    struct dwritefactory *factory;
    if (!iface) return;
    factory = impl_from_IDWriteFactory7(iface);
    release_dwritefactory(factory);
}

static struct fileloader *factory_get_file_loader(struct dwritefactory *factory, IDWriteFontFileLoader *loader)
{
    struct fileloader *entry, *found = NULL;

    LIST_FOR_EACH_ENTRY(entry, &factory->file_loaders, struct fileloader, entry) {
        if (entry->loader == loader) {
            found = entry;
            break;
        }
    }

    return found;
}

static struct collectionloader *factory_get_collection_loader(struct dwritefactory *factory,
        IDWriteFontCollectionLoader *loader)
{
    struct collectionloader *entry, *found = NULL;

    LIST_FOR_EACH_ENTRY(entry, &factory->collection_loaders, struct collectionloader, entry) {
        if (entry->loader == loader) {
            found = entry;
            break;
        }
    }

    return found;
}

static HRESULT factory_refresh_system_fontsets(struct dwritefactory *factory);

static HRESULT factory_get_system_collection(struct dwritefactory *factory,
        DWRITE_FONT_FAMILY_MODEL family_model, REFIID riid, void **out)
{
    IDWriteFontCollection *collection;
    HRESULT hr;

    *out = NULL;

    if (family_model != DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC &&
            family_model != DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE)
    {
        return E_INVALIDARG;
    }

    EnterCriticalSection(&factory->cs);
    if (SUCCEEDED(hr = factory_refresh_system_fontsets(factory)))
    {
        if ((collection = factory->system_collections[family_model]))
            hr = IDWriteFontCollection_QueryInterface(collection, riid, out);
        else if (SUCCEEDED(hr = create_font_collection_from_set(&factory->IDWriteFactory7_iface,
                (IDWriteFontSet *)factory->system_sets[SYSTEM_FONTSET_LEGACY], family_model, TRUE,
                &IID_IDWriteFontCollection, (void **)&collection)))
        {
            factory->system_collections[family_model] = collection;
            hr = IDWriteFontCollection_QueryInterface(collection, riid, out);
            IDWriteFontCollection_Release(collection);
        }
    }
    LeaveCriticalSection(&factory->cs);
    return hr;
}

static HRESULT WINAPI dwritefactory_QueryInterface(IDWriteFactory7 *iface, REFIID riid, void **obj)
{
    TRACE("%p, %s, %p.\n", iface, debugstr_guid(riid), obj);

    if (IsEqualIID(riid, &IID_IDWriteFactory7) ||
        IsEqualIID(riid, &IID_IDWriteFactory6) ||
        IsEqualIID(riid, &IID_IDWriteFactory5) ||
        IsEqualIID(riid, &IID_IDWriteFactory4) ||
        IsEqualIID(riid, &IID_IDWriteFactory3) ||
        IsEqualIID(riid, &IID_IDWriteFactory2) ||
        IsEqualIID(riid, &IID_IDWriteFactory1) ||
        IsEqualIID(riid, &IID_IDWriteFactory) ||
        IsEqualIID(riid, &IID_IUnknown))
   {
        *obj = iface;
        IDWriteFactory7_AddRef(iface);
        return S_OK;
    }

    *obj = NULL;

    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefactory_AddRef(IDWriteFactory7 *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    ULONG refcount = InterlockedIncrement(&factory->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

#ifdef __LIBERNT__
    InterlockedIncrement(&factory->lifetime);
#endif
    return refcount;
}

static ULONG WINAPI dwritefactory_Release(IDWriteFactory7 *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    ULONG refcount = InterlockedDecrement(&factory->refcount);

    TRACE("%p, refcount %lu.\n", iface, refcount);

#ifdef __LIBERNT__
    assert(refcount != ~0u);
    if (!InterlockedDecrement(&factory->lifetime))
        release_dwritefactory(factory);
#else
    if (!refcount)
        release_dwritefactory(factory);
#endif

    return refcount;
}

#ifdef __LIBERNT__
/* Collections and the font sets made from them keep the factory alive without a COM reference */
void factory_internal_addref(IDWriteFactory7 *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    LONG lifetime = InterlockedIncrement(&factory->lifetime);

    assert(lifetime > 1);
}

void factory_internal_release(IDWriteFactory7 *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    LONG lifetime = InterlockedDecrement(&factory->lifetime);

    assert(lifetime >= 0);
    if (!lifetime)
        release_dwritefactory(factory);
}

#endif

static HRESULT WINAPI dwritefactory_GetSystemFontCollection(IDWriteFactory7 *iface,
        IDWriteFontCollection **collection, BOOL check_for_updates)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);

    TRACE("%p, %p, %d.\n", iface, collection, check_for_updates);

    if (check_for_updates)
        FIXME("checking for system font updates not implemented\n");

    return factory_get_system_collection(factory, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE,
            &IID_IDWriteFontCollection, (void **)collection);
}

static HRESULT WINAPI dwritefactory_CreateCustomFontCollection(IDWriteFactory7 *iface,
    IDWriteFontCollectionLoader *loader, void const *key, UINT32 key_size, IDWriteFontCollection **collection)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    IDWriteFontFileEnumerator *enumerator;
    struct collectionloader *found;
    HRESULT hr;

    TRACE("%p, %p, %p, %u, %p.\n", iface, loader, key, key_size, collection);

    *collection = NULL;

    if (!loader)
        return E_INVALIDARG;

    found = factory_get_collection_loader(factory, loader);
    if (!found)
        return E_INVALIDARG;

    hr = IDWriteFontCollectionLoader_CreateEnumeratorFromKey(found->loader, (IDWriteFactory *)iface,
            key, key_size, &enumerator);
    if (FAILED(hr))
        return hr;

    hr = create_font_collection(iface, enumerator, (IDWriteFontCollection3 **)collection);
    IDWriteFontFileEnumerator_Release(enumerator);
    return hr;
}

static HRESULT WINAPI dwritefactory_RegisterFontCollectionLoader(IDWriteFactory7 *iface,
    IDWriteFontCollectionLoader *loader)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    struct collectionloader *entry;

    TRACE("%p, %p.\n", iface, loader);

    if (!loader)
        return E_INVALIDARG;

    if (factory_get_collection_loader(factory, loader))
        return DWRITE_E_ALREADYREGISTERED;

    if (!(entry = malloc(sizeof(*entry))))
        return E_OUTOFMEMORY;

    entry->loader = loader;
    IDWriteFontCollectionLoader_AddRef(loader);
    list_add_tail(&factory->collection_loaders, &entry->entry);

    return S_OK;
}

static HRESULT WINAPI dwritefactory_UnregisterFontCollectionLoader(IDWriteFactory7 *iface,
    IDWriteFontCollectionLoader *loader)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    struct collectionloader *found;

    TRACE("%p, %p.\n", iface, loader);

    if (!loader)
        return E_INVALIDARG;

    found = factory_get_collection_loader(factory, loader);
    if (!found)
        return E_INVALIDARG;

    IDWriteFontCollectionLoader_Release(found->loader);
    list_remove(&found->entry);
    free(found);

    return S_OK;
}

static HRESULT WINAPI dwritefactory_CreateFontFileReference(IDWriteFactory7 *iface,
    WCHAR const *path, FILETIME const *writetime, IDWriteFontFile **font_file)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    UINT32 key_size;
    HRESULT hr;
    void *key;

    TRACE("%p, %s, %p, %p.\n", iface, debugstr_w(path), writetime, font_file);

    *font_file = NULL;

    /* Get a reference key in local file loader format. */
    hr = get_local_refkey(path, writetime, &key, &key_size);
    if (FAILED(hr))
        return hr;

    hr = create_font_file(factory->localfontfileloader, key, key_size, font_file);
    free(key);

    return hr;
}

static HRESULT WINAPI dwritefactory_CreateCustomFontFileReference(IDWriteFactory7 *iface,
    void const *reference_key, UINT32 key_size, IDWriteFontFileLoader *loader, IDWriteFontFile **font_file)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    BOOL registered;

    TRACE("%p, %p, %u, %p, %p.\n", iface, reference_key, key_size, loader, font_file);

    *font_file = NULL;

    if (!loader)
        return E_INVALIDARG;

    EnterCriticalSection(&factory->cs);
    registered = factory->localfontfileloader == loader || factory_get_file_loader(factory, loader);
    LeaveCriticalSection(&factory->cs);
    if (!registered)
        return E_INVALIDARG;

    return create_font_file(loader, reference_key, key_size, font_file);
}

void factory_lock(IDWriteFactory7 *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    EnterCriticalSection(&factory->cs);
}

void factory_unlock(IDWriteFactory7 *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    LeaveCriticalSection(&factory->cs);
}

HRESULT factory_get_cached_fontface(const struct fontface_desc *desc, REFIID riid, void **obj)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(desc->factory);
    struct fontfacecached *cached;
    IDWriteFontFileLoader *loader;
    struct fileloader *fileloader;
    struct list *fontfaces;
    UINT32 key_size;
    const void *key;
    BOOL local;
    HRESULT hr;

    *obj = NULL;

    hr = IDWriteFontFile_GetReferenceKey(desc->file, &key, &key_size);
    if (FAILED(hr))
        return hr;

    hr = IDWriteFontFile_GetLoader(desc->file, &loader);
    if (FAILED(hr))
        return hr;

    local = loader == factory->localfontfileloader;
    /* The release may run a loader callback that unregisters the loader, so the registration is looked up after it */
    IDWriteFontFileLoader_Release(loader);

    EnterCriticalSection(&factory->cs);
    if (local)
        fontfaces = &factory->localfontfaces;
    else if ((fileloader = factory_get_file_loader(factory, loader)))
        fontfaces = &fileloader->fontfaces;
    else
    {
        LeaveCriticalSection(&factory->cs);
#ifdef __LIBERNT__
        /* A file whose loader belongs to another factory still makes a face, just not a cached one */
        return S_FALSE;
#else
        return E_INVALIDARG;
#endif
    }

    /* search through cache list */
    LIST_FOR_EACH_ENTRY(cached, fontfaces, struct fontfacecached, entry) {
        const struct dwrite_fontface *face = unsafe_impl_from_IDWriteFontFace((IDWriteFontFace *)cached->fontface);
        UINT32 cached_key_size, count = 1;
        const void *cached_key;
        IDWriteFontFile *file;

        if (face->index != desc->index || face->simulations != desc->simulations ||
                face->fontset_entry != desc->fontset_entry || face->axis_value_count != desc->axis_value_count ||
                face->reference_axis_value_count != desc->reference_axis_value_count)
            continue;
        if (desc->axis_value_count && memcmp(face->axis_values, desc->axis_values,
                desc->axis_value_count * sizeof(*desc->axis_values)))
            continue;
        if (desc->reference_axis_value_count && memcmp(face->reference_axis_values, desc->reference_axis_values,
                desc->reference_axis_value_count * sizeof(*desc->reference_axis_values)))
            continue;

        hr = IDWriteFontFace7_GetFiles(cached->fontface, &count, &file);
        if (FAILED(hr))
            break;

        hr = IDWriteFontFile_GetReferenceKey(file, &cached_key, &cached_key_size);
        IDWriteFontFile_Release(file);
        if (FAILED(hr))
            break;

        if (cached_key_size == key_size && !memcmp(cached_key, key, key_size))
        {
            if (FAILED(hr = IDWriteFontFace7_QueryInterface(cached->fontface, riid, obj)))
                WARN("Failed to get %s from fontface, hr %#lx.\n", debugstr_guid(riid), hr);

            TRACE("returning cached fontface %p\n", cached->fontface);
            break;
        }
    }

    LeaveCriticalSection(&factory->cs);

    return *obj ? S_OK : S_FALSE;
}

struct fontfacecached *factory_cache_fontface(IDWriteFactory7 *iface, IDWriteFontFile *file,
        IDWriteFontFace7 *fontface)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    struct fontfacecached *cached;
    IDWriteFontFileLoader *loader;
    struct fileloader *fileloader;
    struct list *fontfaces = NULL;
    BOOL local;
    HRESULT hr;

    if (FAILED(hr = IDWriteFontFile_GetLoader(file, &loader)))
        return NULL;
    local = loader == factory->localfontfileloader;
    /* The release may run a loader callback that unregisters the loader, so the registration is looked up after it */
    IDWriteFontFileLoader_Release(loader);

    /* new cache entry */
    if (!(cached = malloc(sizeof(*cached))))
        return NULL;

    cached->fontface = fontface;
    EnterCriticalSection(&factory->cs);
    if (local)
        fontfaces = &factory->localfontfaces;
    else if ((fileloader = factory_get_file_loader(factory, loader)))
        fontfaces = &fileloader->fontfaces;
    if (fontfaces)
        list_add_tail(fontfaces, &cached->entry);
    LeaveCriticalSection(&factory->cs);

    if (!fontfaces)
    {
        free(cached);
        return NULL;
    }
    return cached;
}

HRESULT factory_create_fontface(struct fontface_desc *desc, IDWriteFontFace7 **fontface)
{
    DWRITE_FONT_FILE_TYPE file_type;
    DWRITE_FONT_FACE_TYPE face_type;
    struct fontface_desc normalized = *desc;
    DWRITE_FONT_AXIS_VALUE *axis_values = NULL;
    BOOL is_supported = FALSE;
    UINT32 face_count, axis_value_count;
    HRESULT hr;

    *fontface = NULL;

    if (!desc->file || !is_face_type_supported(desc->face_type))
        return E_INVALIDARG;

#ifdef __LIBERNT__
    /* Bare CFF data is a face type that cannot be created */
    if (desc->face_type == DWRITE_FONT_FACE_TYPE_RAW_CFF)
        return DWRITE_E_UNSUPPORTEDOPERATION;
#endif

    if (desc->face_type != DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION && desc->index)
        return E_INVALIDARG;

    if (!is_simulation_valid(desc->simulations))
        return E_INVALIDARG;

    if (FAILED(hr = get_filestream_from_file(desc->file, &desc->stream)))
        return hr;

    face_type = DWRITE_FONT_FACE_TYPE_UNKNOWN;
    hr = opentype_analyze_font(desc->stream, &is_supported, &file_type, &face_type, &face_count);
    if (FAILED(hr))
        goto failed;

    if (!is_supported)
    {
        hr = E_FAIL;
        goto failed;
    }

    if (face_type != desc->face_type)
    {
        hr = DWRITE_E_FILEFORMAT;
        goto failed;
    }

    if (FAILED(hr = fontface_resolve_axes(desc, &axis_values, &axis_value_count)))
        goto failed;

    normalized.stream = desc->stream;
    normalized.axis_values = axis_values;
    normalized.axis_value_count = axis_value_count;
    if (!desc->fontset_entry)
    {
        normalized.reference_axis_values = desc->axis_values;
        normalized.reference_axis_value_count = desc->axis_value_count;
    }
    hr = factory_get_cached_fontface(&normalized, &IID_IDWriteFontFace5, (void **)fontface);
    if (hr == S_FALSE)
        hr = create_fontface(&normalized, fontface);
    free(axis_values);

failed:
    IDWriteFontFileStream_Release(desc->stream);
    return hr;
}

static HRESULT WINAPI dwritefactory_CreateFontFace(IDWriteFactory7 *iface, DWRITE_FONT_FACE_TYPE req_facetype,
    UINT32 files_number, IDWriteFontFile* const* font_files, UINT32 index, DWRITE_FONT_SIMULATIONS simulations,
    IDWriteFontFace **fontface)
{
    struct fontface_desc desc = { 0 };

    TRACE("%p, %d, %u, %p, %u, %#x, %p.\n", iface, req_facetype, files_number, font_files, index,
        simulations, fontface);

    desc.factory = iface;
    desc.face_type = req_facetype;
    desc.file = font_files ? *font_files : NULL;
    desc.index = index;
    desc.simulations = simulations;
    return factory_create_fontface(&desc, (IDWriteFontFace7 **)fontface);
}

static HRESULT WINAPI dwritefactory_CreateRenderingParams(IDWriteFactory7 *iface, IDWriteRenderingParams **params)
{
    TRACE("%p, %p.\n", iface, params);

    return IDWriteFactory7_CreateMonitorRenderingParams(iface, NULL, params);
}

static DWORD monitor_rendering_value(HKEY root, const WCHAR *key, const WCHAR *name,
        DWORD fallback, DWORD min_value, DWORD max_value)
{
    DWORD value, size = sizeof(value);
    if (RegGetValueW(root, key, name, RRF_RT_REG_DWORD, NULL, &value, &size) ||
        value < min_value || value > max_value)
        return fallback;
    return value;
}

static HRESULT WINAPI dwritefactory_CreateMonitorRenderingParams(IDWriteFactory7 *iface, HMONITOR monitor,
    IDWriteRenderingParams **params)
{
    MONITORINFOEXW info = { sizeof(info) };
    WCHAR key[128];
    const WCHAR *device;
    IDWriteRenderingParams3 *params3 = NULL;
    DWORD gamma = 0, contrast = 50, cleartype = 100, geometry = DWRITE_PIXEL_GEOMETRY_RGB;
    UINT orientation;
    HRESULT hr;

    TRACE("%p, %p, %p.\n", iface, monitor, params);
    if (!params) return E_INVALIDARG;
    *params = NULL;

    if (SystemParametersInfoW(SPI_GETFONTSMOOTHINGORIENTATION, 0, &orientation, 0) &&
            orientation == FE_FONTSMOOTHINGORIENTATIONBGR)
        geometry = DWRITE_PIXEL_GEOMETRY_BGR;

    if (!monitor) monitor = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    if (GetMonitorInfoW(monitor, (MONITORINFO *)&info))
    {
        device = info.szDevice;
        if (!wcsncmp(device, L"\\\\.\\", 4)) device += 4;
        wcscpy(key, L"Software\\Microsoft\\Avalon.Graphics\\");
        wcscat(key, device);
        gamma = monitor_rendering_value(HKEY_LOCAL_MACHINE, key, L"GammaLevel", gamma, 1000, 2200);
        gamma = monitor_rendering_value(HKEY_CURRENT_USER, key, L"GammaLevel", gamma, 1000, 2200);
        geometry = monitor_rendering_value(HKEY_LOCAL_MACHINE, key, L"PixelStructure", geometry, 0, 2);
        geometry = monitor_rendering_value(HKEY_CURRENT_USER, key, L"PixelStructure", geometry, 0, 2);
        contrast = monitor_rendering_value(HKEY_CURRENT_USER, key, L"EnhancedContrastLevel", contrast, 0, 400);
        cleartype = monitor_rendering_value(HKEY_CURRENT_USER, key, L"ClearTypeLevel", cleartype, 0, 100);
    }

    hr = IDWriteFactory7_CreateCustomRenderingParams(iface, gamma ? gamma * 0.001f : 1.8f, contrast * 0.01f,
        1.0f, cleartype * 0.01f, geometry, DWRITE_RENDERING_MODE1_DEFAULT,
        DWRITE_GRID_FIT_MODE_DEFAULT, &params3);
    if (SUCCEEDED(hr)) *params = (IDWriteRenderingParams *)params3;
    return hr;
}

static HRESULT WINAPI dwritefactory_CreateCustomRenderingParams(IDWriteFactory7 *iface, FLOAT gamma,
        FLOAT enhancedContrast, FLOAT cleartype_level, DWRITE_PIXEL_GEOMETRY geometry, DWRITE_RENDERING_MODE mode,
        IDWriteRenderingParams **params)
{
    IDWriteRenderingParams3 *params3;
    HRESULT hr;

    TRACE("%p, %.8e, %.8e, %.8e, %d, %d, %p.\n", iface, gamma, enhancedContrast, cleartype_level, geometry, mode, params);

    if ((UINT32)mode > DWRITE_RENDERING_MODE_OUTLINE) {
        *params = NULL;
        return E_INVALIDARG;
    }

    hr = IDWriteFactory7_CreateCustomRenderingParams(iface, gamma, enhancedContrast, 1.0f, cleartype_level, geometry,
            (DWRITE_RENDERING_MODE1)mode, DWRITE_GRID_FIT_MODE_DEFAULT, &params3);
    *params = (IDWriteRenderingParams*)params3;
    return hr;
}

static HRESULT WINAPI dwritefactory_RegisterFontFileLoader(IDWriteFactory7 *iface, IDWriteFontFileLoader *loader)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    struct fileloader *entry;
    BOOL registered;

    TRACE("%p, %p.\n", iface, loader);

    if (!loader)
        return E_INVALIDARG;

    if (!(entry = malloc(sizeof(*entry))))
        return E_OUTOFMEMORY;

    entry->loader = loader;
    list_init(&entry->fontfaces);
    IDWriteFontFileLoader_AddRef(loader);

    EnterCriticalSection(&factory->cs);
    registered = !!factory_get_file_loader(factory, loader);
    if (!registered)
        list_add_tail(&factory->file_loaders, &entry->entry);
    LeaveCriticalSection(&factory->cs);

    if (registered)
    {
        IDWriteFontFileLoader_Release(loader);
        free(entry);
        return DWRITE_E_ALREADYREGISTERED;
    }

    return S_OK;
}

static HRESULT WINAPI dwritefactory_UnregisterFontFileLoader(IDWriteFactory7 *iface, IDWriteFontFileLoader *loader)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    struct fileloader *found;

    TRACE("%p, %p.\n", iface, loader);

    if (!loader)
        return E_INVALIDARG;

    EnterCriticalSection(&factory->cs);
    if ((found = factory_get_file_loader(factory, loader)))
    {
        list_remove(&found->entry);
        release_fontface_cache(&found->fontfaces);
    }
    LeaveCriticalSection(&factory->cs);
    if (!found)
        return E_INVALIDARG;

    IDWriteFontFileLoader_Release(found->loader);
    free(found);
    return S_OK;
}

static HRESULT WINAPI dwritefactory_CreateTextFormat(IDWriteFactory7 *iface, WCHAR const* family_name,
    IDWriteFontCollection *collection, DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STYLE style,
    DWRITE_FONT_STRETCH stretch, FLOAT size, WCHAR const *locale, IDWriteTextFormat **format)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    HRESULT hr;

    TRACE("%p, %s, %p, %d, %d, %d, %.8e, %s, %p.\n", iface, debugstr_w(family_name), collection, weight, style, stretch,
        size, debugstr_w(locale), format);

    *format = NULL;

    if (collection)
    {
        IDWriteFontCollection_AddRef(collection);
    }
    else if (FAILED(hr = factory_get_system_collection(factory, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE,
                &IID_IDWriteFontCollection, (void **)&collection)))
    {
        return hr;
    }

    hr = create_text_format(family_name, collection, weight, style, stretch, size, locale,
            &IID_IDWriteTextFormat, (void **)format);
    IDWriteFontCollection_Release(collection);
    return hr;
}

static HRESULT WINAPI dwritefactory_CreateTypography(IDWriteFactory7 *iface, IDWriteTypography **typography)
{
    TRACE("%p, %p.\n", iface, typography);

    return create_typography(typography);
}

static HRESULT WINAPI dwritefactory_GetGdiInterop(IDWriteFactory7 *iface, IDWriteGdiInterop **gdi_interop)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    IDWriteGdiInterop1 *interop;
    HRESULT hr = S_OK;

    TRACE("%p, %p.\n", iface, gdi_interop);

    EnterCriticalSection(&factory->cs);
    interop = factory->gdiinterop;
    if (!interop || !gdiinterop_addref_if_alive(interop))
    {
        hr = create_gdiinterop(iface, &interop);
        if (SUCCEEDED(hr))
            factory->gdiinterop = interop;
    }
    LeaveCriticalSection(&factory->cs);

    *gdi_interop = (IDWriteGdiInterop *)interop;

    return hr;
}

static HRESULT WINAPI dwritefactory_CreateTextLayout(IDWriteFactory7 *iface, WCHAR const* string,
    UINT32 length, IDWriteTextFormat *format, FLOAT max_width, FLOAT max_height, IDWriteTextLayout **layout)
{
    struct textlayout_desc desc;

    TRACE("%p, %s:%u, %p, %.8e, %.8e, %p.\n", iface, debugstr_wn(string, length), length, format, max_width, max_height, layout);

    desc.factory = iface;
    desc.string = string;
    desc.length = length;
    desc.format = format;
    desc.max_width = max_width;
    desc.max_height = max_height;
    desc.is_gdi_compatible = FALSE;
    desc.ppdip = 1.0f;
    desc.transform = NULL;
    desc.use_gdi_natural = FALSE;
    return create_textlayout(&desc, layout);
}

static HRESULT WINAPI dwritefactory_CreateGdiCompatibleTextLayout(IDWriteFactory7 *iface, WCHAR const* string,
    UINT32 length, IDWriteTextFormat *format, FLOAT max_width, FLOAT max_height, FLOAT pixels_per_dip,
    DWRITE_MATRIX const* transform, BOOL use_gdi_natural, IDWriteTextLayout **layout)
{
    struct textlayout_desc desc;

    TRACE("%p, %s:%u, %p, %.8e, %.8e, %.8e, %p, %d, %p.\n", iface, debugstr_wn(string, length), length, format,
            max_width, max_height, pixels_per_dip, transform, use_gdi_natural, layout);

    desc.factory = iface;
    desc.string = string;
    desc.length = length;
    desc.format = format;
    desc.max_width = max_width;
    desc.max_height = max_height;
    desc.is_gdi_compatible = TRUE;
    desc.ppdip = pixels_per_dip;
    desc.transform = transform;
    desc.use_gdi_natural = use_gdi_natural;
    return create_textlayout(&desc, layout);
}

static HRESULT WINAPI dwritefactory_CreateEllipsisTrimmingSign(IDWriteFactory7 *iface, IDWriteTextFormat *format,
    IDWriteInlineObject **trimming_sign)
{
    TRACE("%p, %p, %p.\n", iface, format, trimming_sign);

    return create_trimmingsign(iface, format, trimming_sign);
}

static HRESULT WINAPI dwritefactory_CreateTextAnalyzer(IDWriteFactory7 *iface, IDWriteTextAnalyzer **analyzer)
{
    TRACE("%p, %p.\n", iface, analyzer);

    *analyzer = (IDWriteTextAnalyzer *)get_text_analyzer();

    return S_OK;
}

static HRESULT WINAPI dwritefactory_CreateNumberSubstitution(IDWriteFactory7 *iface,
        DWRITE_NUMBER_SUBSTITUTION_METHOD method, WCHAR const* locale, BOOL ignore_user_override,
        IDWriteNumberSubstitution **substitution)
{
    TRACE("%p, %d, %s, %d, %p.\n", iface, method, debugstr_w(locale), ignore_user_override, substitution);

    return create_numbersubstitution(method, locale, ignore_user_override, substitution);
}

static HRESULT WINAPI dwritefactory_CreateGlyphRunAnalysis(IDWriteFactory7 *iface, DWRITE_GLYPH_RUN const *run,
    FLOAT ppdip, DWRITE_MATRIX const* transform, DWRITE_RENDERING_MODE rendering_mode,
    DWRITE_MEASURING_MODE measuring_mode, FLOAT originX, FLOAT originY, IDWriteGlyphRunAnalysis **analysis)
{
    struct glyphrunanalysis_desc desc;
    DWRITE_MATRIX m, scale = { 0 };

    TRACE("%p, %p, %.8e, %p, %d, %d, %.8e, %.8e, %p.\n", iface, run, ppdip, transform, rendering_mode,
        measuring_mode, originX, originY, analysis);

    if (ppdip <= 0.0f) {
        *analysis = NULL;
        return E_INVALIDARG;
    }

    m = transform ? *transform : identity;
    scale.m11 = ppdip;
    scale.m22 = ppdip;
    dwrite_matrix_multiply(&m, &scale);
    desc.run = run;
    desc.transform = &m;
    desc.rendering_mode = (DWRITE_RENDERING_MODE1)rendering_mode;
    desc.measuring_mode = measuring_mode;
    desc.gridfit_mode = DWRITE_GRID_FIT_MODE_DEFAULT;
    desc.aa_mode = DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE;
    desc.origin.x = originX;
    desc.origin.y = originY;
    return create_glyphrunanalysis(&desc, analysis);
}

static HRESULT WINAPI dwritefactory1_GetEudcFontCollection(IDWriteFactory7 *iface, IDWriteFontCollection **collection,
    BOOL check_for_updates)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    HRESULT hr = S_OK;

    TRACE("%p, %p, %d.\n", iface, collection, check_for_updates);

    if (check_for_updates)
        FIXME("checking for eudc updates not implemented\n");

    if (factory->eudc_collection)
        IDWriteFontCollection1_AddRef(factory->eudc_collection);
    else {
        IDWriteFontCollection3 *eudc_collection;

        if (FAILED(hr = get_eudc_fontcollection(iface, &eudc_collection)))
        {
            *collection = NULL;
            WARN("Failed to get EUDC collection, hr %#lx.\n", hr);
            return hr;
        }

        if (InterlockedCompareExchangePointer((void **)&factory->eudc_collection, eudc_collection, NULL))
            IDWriteFontCollection3_Release(eudc_collection);
    }

    *collection = (IDWriteFontCollection *)factory->eudc_collection;

    return hr;
}

static HRESULT WINAPI dwritefactory1_CreateCustomRenderingParams(IDWriteFactory7 *iface, FLOAT gamma,
    FLOAT enhcontrast, FLOAT enhcontrast_grayscale, FLOAT cleartype_level, DWRITE_PIXEL_GEOMETRY geometry,
    DWRITE_RENDERING_MODE mode, IDWriteRenderingParams1** params)
{
    IDWriteRenderingParams3 *params3;
    HRESULT hr;

    TRACE("%p, %.8e, %.8e, %.8e, %.8e, %d, %d, %p.\n", iface, gamma, enhcontrast, enhcontrast_grayscale,
        cleartype_level, geometry, mode, params);

    if ((UINT32)mode > DWRITE_RENDERING_MODE_OUTLINE) {
        *params = NULL;
        return E_INVALIDARG;
    }

    hr = IDWriteFactory7_CreateCustomRenderingParams(iface, gamma, enhcontrast, enhcontrast_grayscale,
        cleartype_level, geometry, (DWRITE_RENDERING_MODE1)mode, DWRITE_GRID_FIT_MODE_DEFAULT, &params3);
    *params = (IDWriteRenderingParams1*)params3;
    return hr;
}

static HRESULT WINAPI dwritefactory2_GetSystemFontFallback(IDWriteFactory7 *iface, IDWriteFontFallback **fallback)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);

    TRACE("%p, %p.\n", iface, fallback);

    *fallback = NULL;

    if (!factory->fallback)
    {
        HRESULT hr = create_system_fontfallback(iface, &factory->fallback);
        if (FAILED(hr))
            return hr;
    }

    *fallback = (IDWriteFontFallback *)factory->fallback;
    IDWriteFontFallback_AddRef(*fallback);
    return S_OK;
}

static HRESULT WINAPI dwritefactory2_CreateFontFallbackBuilder(IDWriteFactory7 *iface,
        IDWriteFontFallbackBuilder **fallbackbuilder)
{
    TRACE("%p, %p.\n", iface, fallbackbuilder);

    return create_fontfallback_builder(iface, fallbackbuilder);
}

static HRESULT WINAPI dwritefactory2_TranslateColorGlyphRun(IDWriteFactory7 *iface, FLOAT originX, FLOAT originY,
    const DWRITE_GLYPH_RUN *run, const DWRITE_GLYPH_RUN_DESCRIPTION *run_desc, DWRITE_MEASURING_MODE measuring_mode,
    const DWRITE_MATRIX *transform, UINT32 palette, IDWriteColorGlyphRunEnumerator **layers)
{
    D2D1_POINT_2F origin = { originX, originY };

    TRACE("%p, %.8e, %.8e, %p, %p, %d, %p, %u, %p.\n", iface, originX, originY, run, run_desc, measuring_mode,
            transform, palette, layers);

    return create_colorglyphenum(origin, run, run_desc, DWRITE_GLYPH_IMAGE_FORMATS_TRUETYPE
            | DWRITE_GLYPH_IMAGE_FORMATS_CFF | DWRITE_GLYPH_IMAGE_FORMATS_COLR,
            measuring_mode, transform, palette, (IDWriteColorGlyphRunEnumerator1 **)layers);
}

static HRESULT WINAPI dwritefactory2_CreateCustomRenderingParams(IDWriteFactory7 *iface, FLOAT gamma, FLOAT contrast,
    FLOAT grayscalecontrast, FLOAT cleartype_level, DWRITE_PIXEL_GEOMETRY geometry, DWRITE_RENDERING_MODE mode,
    DWRITE_GRID_FIT_MODE gridfit, IDWriteRenderingParams2 **params)
{
    IDWriteRenderingParams3 *params3;
    HRESULT hr;

    TRACE("%p, %.8e, %.8e, %.8e, %.8e, %d, %d, %d, %p.\n", iface, gamma, contrast, grayscalecontrast, cleartype_level,
        geometry, mode, gridfit, params);

    if ((UINT32)mode > DWRITE_RENDERING_MODE_OUTLINE) {
        *params = NULL;
        return E_INVALIDARG;
    }

    hr = IDWriteFactory7_CreateCustomRenderingParams(iface, gamma, contrast, grayscalecontrast,
        cleartype_level, geometry, (DWRITE_RENDERING_MODE1)mode, gridfit, &params3);
    *params = (IDWriteRenderingParams2*)params3;
    return hr;
}

static HRESULT factory_create_glyphrun_analysis(const DWRITE_GLYPH_RUN *run, const DWRITE_MATRIX *transform,
    DWRITE_RENDERING_MODE1 rendering_mode, DWRITE_MEASURING_MODE measuring_mode, DWRITE_GRID_FIT_MODE gridfit_mode,
    DWRITE_TEXT_ANTIALIAS_MODE aa_mode, FLOAT originX, FLOAT originY, IDWriteGlyphRunAnalysis **analysis)
{
    struct glyphrunanalysis_desc desc;

    desc.run = run;
    desc.transform = transform;
    desc.rendering_mode = rendering_mode;
    desc.measuring_mode = measuring_mode;
    desc.gridfit_mode = gridfit_mode;
    desc.aa_mode = aa_mode;
    desc.origin.x = originX;
    desc.origin.y = originY;
    return create_glyphrunanalysis(&desc, analysis);
}

static HRESULT WINAPI dwritefactory2_CreateGlyphRunAnalysis(IDWriteFactory7 *iface, const DWRITE_GLYPH_RUN *run,
    const DWRITE_MATRIX *transform, DWRITE_RENDERING_MODE rendering_mode, DWRITE_MEASURING_MODE measuring_mode,
    DWRITE_GRID_FIT_MODE gridfit_mode, DWRITE_TEXT_ANTIALIAS_MODE aa_mode, FLOAT originX, FLOAT originY,
    IDWriteGlyphRunAnalysis **analysis)
{
    TRACE("%p, %p, %p, %d, %d, %d, %d, %.8e, %.8e, %p.\n", iface, run, transform, rendering_mode, measuring_mode,
        gridfit_mode, aa_mode, originX, originY, analysis);

    if ((UINT32)rendering_mode > DWRITE_RENDERING_MODE_OUTLINE)
    {
        *analysis = NULL;
        return E_INVALIDARG;
    }

    return factory_create_glyphrun_analysis(run, transform, (DWRITE_RENDERING_MODE1)rendering_mode, measuring_mode,
        gridfit_mode, aa_mode, originX, originY, analysis);
}

static HRESULT WINAPI dwritefactory3_CreateGlyphRunAnalysis(IDWriteFactory7 *iface, DWRITE_GLYPH_RUN const *run,
    DWRITE_MATRIX const *transform, DWRITE_RENDERING_MODE1 rendering_mode, DWRITE_MEASURING_MODE measuring_mode,
    DWRITE_GRID_FIT_MODE gridfit_mode, DWRITE_TEXT_ANTIALIAS_MODE aa_mode, FLOAT originX, FLOAT originY,
    IDWriteGlyphRunAnalysis **analysis)
{
    TRACE("%p, %p, %p, %d, %d, %d, %d, %.8e, %.8e, %p.\n", iface, run, transform, rendering_mode, measuring_mode,
        gridfit_mode, aa_mode, originX, originY, analysis);

    if (rendering_mode == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC_DOWNSAMPLED &&
            aa_mode == DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE)
        rendering_mode = DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC;

    return factory_create_glyphrun_analysis(run, transform, rendering_mode, measuring_mode, gridfit_mode,
        aa_mode, originX, originY, analysis);
}

static HRESULT WINAPI dwritefactory3_CreateCustomRenderingParams(IDWriteFactory7 *iface, FLOAT gamma, FLOAT contrast,
        FLOAT grayscale_contrast, FLOAT cleartype_level, DWRITE_PIXEL_GEOMETRY pixel_geometry,
        DWRITE_RENDERING_MODE1 rendering_mode, DWRITE_GRID_FIT_MODE gridfit_mode, IDWriteRenderingParams3 **params)
{
    TRACE("%p, %.8e, %.8e, %.8e, %.8e, %d, %d, %d, %p.\n", iface, gamma, contrast, grayscale_contrast, cleartype_level,
        pixel_geometry, rendering_mode, gridfit_mode, params);

    return create_renderingparams(gamma, contrast, grayscale_contrast, cleartype_level, pixel_geometry, rendering_mode,
        gridfit_mode, params);
}

static HRESULT WINAPI dwritefactory3_CreateFontFaceReference_(IDWriteFactory7 *iface, IDWriteFontFile *file,
        UINT32 index, DWRITE_FONT_SIMULATIONS simulations, IDWriteFontFaceReference **reference)
{
    TRACE("%p, %p, %u, %x, %p.\n", iface, file, index, simulations, reference);

    return create_fontfacereference(iface, file, index, simulations, NULL, 0, (IDWriteFontFaceReference1 **)reference);
}

static HRESULT WINAPI dwritefactory3_CreateFontFaceReference(IDWriteFactory7 *iface, WCHAR const *path,
        FILETIME const *writetime, UINT32 index, DWRITE_FONT_SIMULATIONS simulations,
        IDWriteFontFaceReference **reference)
{
    IDWriteFontFile *file;
    HRESULT hr;

    TRACE("%p, %s, %p, %u, %#x, %p.\n", iface, debugstr_w(path), writetime, index, simulations, reference);

    hr = IDWriteFactory7_CreateFontFileReference(iface, path, writetime, &file);
    if (FAILED(hr))
    {
        *reference = NULL;
        return hr;
    }

    hr = create_fontfacereference(iface, file, index, simulations, NULL, 0, (IDWriteFontFaceReference1 **)reference);
    IDWriteFontFile_Release(file);
    return hr;
}

static const WCHAR system_fonts_key[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts";

static HKEY open_fonts_key(HKEY root)
{
    HKEY hkey = NULL;

    RegOpenKeyExW(root, system_fonts_key, 0, GENERIC_READ | KEY_QUERY_VALUE, &hkey);

    return hkey;
}

static HRESULT create_system_path_list(HKEY root, WCHAR ***ret, unsigned int *ret_count)
{
    unsigned int index = 0, value_size, max_name_count;
    WCHAR **paths = NULL, *name, *value = NULL;
    DWORD name_count, type, data_size;
    size_t capacity = 0, count = 0;
    HKEY hkey;
    LONG r;

    if (!(hkey = open_fonts_key(root)))
        return E_UNEXPECTED;

    value_size = MAX_PATH * sizeof(*value);
    value = malloc(value_size);

    max_name_count = MAX_PATH;
    name = malloc(max_name_count * sizeof(*name));

    for (;;)
    {
        if (!value)
        {
            value_size = MAX_PATH * sizeof(*value);
            value = malloc(value_size);
        }

        do
        {
            name_count = max_name_count;
            data_size = value_size - sizeof(*value);

            r = RegEnumValueW(hkey, index, name, &name_count, NULL, &type, (BYTE *)value, &data_size);
            if (r == ERROR_MORE_DATA)
            {
                if (name_count >= max_name_count)
                {
                    max_name_count *= 2;
                    free(name);
                    name = malloc(max_name_count * sizeof(*name));
                }

                if (data_size > value_size - sizeof(*value))
                {
                    free(value);
                    value_size = max(data_size + sizeof(*value), value_size * 2);
                    value = malloc(value_size);
                }
            }
        } while (r == ERROR_MORE_DATA);

        if (r != ERROR_SUCCESS)
            break;

        value[data_size / sizeof(*value)] = 0;
        if (type == REG_SZ && *name != '@')
        {
            if (root == HKEY_CURRENT_USER)
            {
                DOS_PATHNAME_TYPE path_type = RtlDetermineDosPathNameType_U(value);

                if (path_type != ABSOLUTE_DRIVE_PATH)
                {
                    index++;
                    continue;
                }
            }
            if (dwrite_array_reserve((void **)&paths, &capacity, count + 1, sizeof(*paths)))
            {
                if (root == HKEY_LOCAL_MACHINE && !wcschr(value, '\\'))
                {
                    WCHAR *ptrW;

                    ptrW = malloc((MAX_PATH + wcslen(value)) * sizeof(WCHAR));
#ifdef __LIBERNT__
                    if (!ptrW)
                        RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, NULL);
#endif
                    GetWindowsDirectoryW(ptrW, MAX_PATH);
                    wcscat(ptrW, L"\\fonts\\");
                    wcscat(ptrW, value);

                    free(value);
                    value = ptrW;
                }

                paths[count++] = value;
                value = NULL;
            }
        }
        index++;
    }

    free(value);
    free(name);

    *ret = paths;
    *ret_count = count;

    RegCloseKey(hkey);

    return S_OK;
}

static void get_system_fonts_mtime(HKEY root, FILETIME *mtime)
{
    HKEY hkey;

    memset(mtime, 0, sizeof(*mtime));

    if ((hkey = open_fonts_key(root)))
    {
        RegQueryInfoKeyW(hkey, NULL, NULL, NULL, NULL, NULL, NULL,
                NULL, NULL, NULL, NULL, mtime);
        RegCloseKey(hkey);
    }
}

static void get_system_fonts_timestamp(struct system_fonts_timestamp *timestamp)
{
    get_system_fonts_mtime(HKEY_LOCAL_MACHINE, &timestamp->machine);
    get_system_fonts_mtime(HKEY_CURRENT_USER, &timestamp->user);
}

static BOOL system_fonts_changed(const struct system_fonts_timestamp *current,
        const struct system_fonts_timestamp *previous)
{
    return CompareFileTime(&current->machine, &previous->machine) || CompareFileTime(&current->user, &previous->user);
}

struct font_expiration *addref_font_expiration(struct font_expiration *expiration)
{
    if (expiration)
        InterlockedIncrement(&expiration->refcount);
    return expiration;
}

void release_font_expiration(struct font_expiration *expiration)
{
    if (!expiration || InterlockedDecrement(&expiration->refcount))
        return;
    if (expiration->machine_key)
        RegCloseKey(expiration->machine_key);
    if (expiration->user_key)
        RegCloseKey(expiration->user_key);
    CloseHandle(expiration->event);
    free(expiration);
}

static HKEY watch_fonts_key(HKEY root, HANDLE event)
{
    DWORD filter = REG_NOTIFY_CHANGE_LAST_SET;
    WCHAR path[ARRAY_SIZE(system_fonts_key)], *separator;
    BOOL subtree = FALSE;
    HKEY key;
    LONG status;

    wcscpy(path, system_fonts_key);
    while ((status = RegOpenKeyExW(root, path, 0, KEY_NOTIFY, &key)) == ERROR_FILE_NOT_FOUND ||
            status == ERROR_PATH_NOT_FOUND)
    {
        if (!(separator = wcsrchr(path, '\\')))
            return NULL;
        *separator = 0;
        subtree = filter == REG_NOTIFY_CHANGE_NAME;
        filter = REG_NOTIFY_CHANGE_NAME;
    }
    if (status != ERROR_SUCCESS)
        return NULL;
    if (RegNotifyChangeKeyValue(key, subtree, filter | REG_NOTIFY_THREAD_AGNOSTIC, event, TRUE) == ERROR_SUCCESS)
        return key;
    RegCloseKey(key);
    return NULL;
}

static struct font_expiration *create_font_expiration(const struct system_fonts_timestamp *timestamp)
{
    struct system_fonts_timestamp current;
    struct font_expiration *expiration;

    if (!(expiration = calloc(1, sizeof(*expiration))))
        return NULL;
    if (!(expiration->event = CreateEventW(NULL, TRUE, FALSE, NULL)))
    {
        free(expiration);
        return NULL;
    }
    expiration->refcount = 1;
    expiration->machine_key = watch_fonts_key(HKEY_LOCAL_MACHINE, expiration->event);
    expiration->user_key = watch_fonts_key(HKEY_CURRENT_USER, expiration->event);
    if (!expiration->machine_key && !expiration->user_key)
    {
        release_font_expiration(expiration);
        return NULL;
    }

    get_system_fonts_timestamp(&current);
    if (system_fonts_changed(&current, timestamp))
        SetEvent(expiration->event);

    return expiration;
}

static int __cdecl create_system_fontset_compare(const void *left, const void *right)
{
    const WCHAR *_l = *(WCHAR **)left, *_r = *(WCHAR **)right;
    return wcsicmp(_l, _r);
};

static void fontset_add_registered_fonts(IDWriteFontSetBuilder2 *builder, HKEY root, DWRITE_FONT_SOURCE_TYPE source_type)
{
    unsigned int i, j, count;
    WCHAR **paths;
    HRESULT hr;

    if (FAILED(create_system_path_list(root, &paths, &count)))
        return;
    if (count)
    {
        /* Sort, skip duplicates. */

        qsort(paths, count, sizeof(*paths), create_system_fontset_compare);

        for (i = 0, j = 0; i < count; ++i)
        {
            if (i != j && !wcsicmp(paths[i], paths[j])) continue;

            if (FAILED(hr = fontset_builder_add_font_file(builder, paths[i], source_type)) && hr != DWRITE_E_FILEFORMAT)
                WARN("Failed to add font file, hr %#lx, path %s.\n", hr, debugstr_w(paths[i]));

            j = i;
        }
    }
    for (i = 0; i < count; ++i)
        free(paths[i]);
    free(paths);
}

static HRESULT factory_create_system_fontset(struct dwritefactory *factory, const struct system_fonts_timestamp *timestamp)
{
    IDWriteFontSetBuilder2 *builder;
    struct font_expiration *expiration;
    IDWriteFontSet4 *fontset;
    HRESULT hr;

    if (FAILED(hr = create_fontset_builder(&factory->IDWriteFactory7_iface, TRUE, &builder))) return hr;

    expiration = create_font_expiration(timestamp);
    fontset_add_registered_fonts(builder, HKEY_LOCAL_MACHINE, DWRITE_FONT_SOURCE_TYPE_PER_MACHINE);
    fontset_add_registered_fonts(builder, HKEY_CURRENT_USER, DWRITE_FONT_SOURCE_TYPE_PER_USER);

    hr = fontset_builder_create_cached_set(builder, expiration, &fontset);
    IDWriteFontSetBuilder2_Release(builder);
    if (SUCCEEDED(hr))
    {
        factory_cleanup_fontset(factory);
        memset(factory->system_collections, 0, sizeof(factory->system_collections));
        factory->system_set_timestamp = *timestamp;
        factory->system_expiration = expiration;
        factory->system_sets[SYSTEM_FONTSET_LEGACY] = fontset;
    }
    else
        release_font_expiration(expiration);

    return hr;
}

static HRESULT factory_refresh_system_fontsets(struct dwritefactory *factory)
{
    struct system_fonts_timestamp timestamp;

    get_system_fonts_timestamp(&timestamp);

    if (!factory->system_sets[SYSTEM_FONTSET_LEGACY] ||
            system_fonts_changed(&timestamp, &factory->system_set_timestamp) ||
            (factory->system_expiration && WaitForSingleObject(factory->system_expiration->event, 0) == WAIT_OBJECT_0))
    {
        if (factory->system_expiration)
            SetEvent(factory->system_expiration->event);
        return factory_create_system_fontset(factory, &timestamp);
    }

    return S_OK;
}

static HRESULT get_system_fontset(IDWriteFactory7 *iface, BOOL local_only, REFIID riid, void **obj)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    enum system_fontset_kind kind = local_only ? SYSTEM_FONTSET_LOCAL : SYSTEM_FONTSET_LEGACY;
    HRESULT hr;

    *obj = NULL;

    EnterCriticalSection(&factory->cs);
    hr = factory_refresh_system_fontsets(factory);
    if (SUCCEEDED(hr) && !factory->system_sets[kind])
        hr = fontset_clone_cached_set(factory->system_sets[SYSTEM_FONTSET_LEGACY], &factory->system_sets[kind]);

    if (SUCCEEDED(hr))
        hr = IDWriteFontSet4_QueryInterface(factory->system_sets[kind], riid, obj);

    LeaveCriticalSection(&factory->cs);
    return hr;
}

static HRESULT WINAPI dwritefactory3_GetSystemFontSet(IDWriteFactory7 *iface, IDWriteFontSet **fontset)
{
    TRACE("%p, %p.\n", iface, fontset);

    return get_system_fontset(iface, FALSE, &IID_IDWriteFontSet, (void **)fontset);
}

static HRESULT WINAPI dwritefactory3_CreateFontSetBuilder(IDWriteFactory7 *iface, IDWriteFontSetBuilder **builder)
{
    TRACE("%p, %p.\n", iface, builder);

    return create_fontset_builder(iface, FALSE, (IDWriteFontSetBuilder2 **)builder);
}

static HRESULT WINAPI dwritefactory3_CreateFontCollectionFromFontSet(IDWriteFactory7 *iface, IDWriteFontSet *fontset,
        IDWriteFontCollection1 **collection)
{
    TRACE("%p, %p, %p.\n", iface, fontset, collection);

    return create_font_collection_from_set(iface, fontset, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE, FALSE,
            &IID_IDWriteFontCollection1, (void **)collection);
}

static HRESULT WINAPI dwritefactory3_GetSystemFontCollection(IDWriteFactory7 *iface, BOOL include_downloadable,
    IDWriteFontCollection1 **collection, BOOL check_for_updates)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);

    TRACE("%p, %d, %p, %d.\n", iface, include_downloadable, collection, check_for_updates);

    if (include_downloadable)
        FIXME("remote fonts are not supported\n");

    if (check_for_updates)
        FIXME("checking for system font updates not implemented\n");

    return factory_get_system_collection(factory, DWRITE_FONT_FAMILY_MODEL_WEIGHT_STRETCH_STYLE,
            &IID_IDWriteFontCollection1, (void **)collection);
}

static HRESULT WINAPI dwritefactory3_GetFontDownloadQueue(IDWriteFactory7 *iface, IDWriteFontDownloadQueue **queue)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);

    TRACE("%p, %p.\n", iface, queue);

    *queue = &factory->IDWriteFontDownloadQueue_iface;
    IDWriteFontDownloadQueue_AddRef(*queue);
    return S_OK;
}

static HRESULT WINAPI dwritefactory4_TranslateColorGlyphRun(IDWriteFactory7 *iface, D2D1_POINT_2F origin,
        DWRITE_GLYPH_RUN const *run, DWRITE_GLYPH_RUN_DESCRIPTION const *run_desc,
        DWRITE_GLYPH_IMAGE_FORMATS desired_formats, DWRITE_MEASURING_MODE measuring_mode, DWRITE_MATRIX const *transform,
        UINT32 palette, IDWriteColorGlyphRunEnumerator1 **layers)
{
    TRACE("%p, %.8e, %.8e, %p, %p, %u, %d, %p, %u, %p.\n", iface, origin.x, origin.y, run, run_desc, desired_formats,
            measuring_mode, transform, palette, layers);

    return create_colorglyphenum(origin, run, run_desc, desired_formats, measuring_mode, transform, palette, layers);
}

HRESULT compute_glyph_origins(DWRITE_GLYPH_RUN const *run, DWRITE_MEASURING_MODE measuring_mode,
    D2D1_POINT_2F baseline_origin, DWRITE_MATRIX const *transform, D2D1_POINT_2F *origins)
{
    struct dwrite_fontface *font_obj;
    unsigned int i;
    float advance;

    font_obj = unsafe_impl_from_IDWriteFontFace(run->fontFace);

    for (i = 0; i < run->glyphCount; ++i)
    {
        origins[i] = baseline_origin;

#ifdef __LIBERNT__
        /* A sideways glyph hangs from its vertical origin and advances by its vertical advance */
        if (run->isSideways)
        {
            DWRITE_GLYPH_METRICS glyph_metrics;
            DWRITE_FONT_METRICS font_metrics;
            HRESULT hr;

            IDWriteFontFace_GetMetrics(run->fontFace, &font_metrics);
            if (font_obj && measuring_mode != DWRITE_MEASURING_MODE_NATURAL)
            {
                hr = fontface_get_design_glyph_metrics(font_obj, run->glyphIndices + i, 1, &glyph_metrics, TRUE, NULL);
                glyph_metrics.verticalOriginY = font_obj->typo_metrics.ascent;
            }
            else
                hr = IDWriteFontFace_GetDesignGlyphMetrics(run->fontFace, run->glyphIndices + i, 1, &glyph_metrics, TRUE);
            if (SUCCEEDED(hr) && font_metrics.designUnitsPerEm)
            {
                origins[i].x += glyph_metrics.verticalOriginY * run->fontEmSize / font_metrics.designUnitsPerEm;
                if (measuring_mode == DWRITE_MEASURING_MODE_NATURAL)
                    origins[i].y += glyph_metrics.advanceWidth * run->fontEmSize / (2.0f * font_metrics.designUnitsPerEm);
                else
                    origins[i].y += font_metrics.designUnitsPerEm / (4.0f * run->fontEmSize);
                if (run->bidiLevel & 1)
                {
                    advance = glyph_metrics.advanceHeight * run->fontEmSize / font_metrics.designUnitsPerEm;
                    origins[i].x -= advance;
                    if (run->glyphOffsets)
                    {
                        origins[i].x -= run->glyphOffsets[i].advanceOffset;
                        origins[i].y -= run->glyphOffsets[i].ascenderOffset;
                    }
                    baseline_origin.x -= run->glyphAdvances ? run->glyphAdvances[i] : advance;
                    continue;
                }
            }
        }
#endif

        if (run->bidiLevel & 1)
        {
            advance = fontface_get_scaled_design_advance(font_obj, measuring_mode, run->fontEmSize,
                    1.0f, transform, run->glyphIndices[i], run->isSideways, FALSE);

            origins[i].x -= advance;

            if (run->glyphOffsets)
            {
                origins[i].x -= run->glyphOffsets[i].advanceOffset;
                origins[i].y -= run->glyphOffsets[i].ascenderOffset;
            }

            baseline_origin.x -= run->glyphAdvances ? run->glyphAdvances[i] : advance;
        }
        else
        {
            if (run->glyphOffsets)
            {
                origins[i].x += run->glyphOffsets[i].advanceOffset;
                origins[i].y -= run->glyphOffsets[i].ascenderOffset;
            }

            baseline_origin.x += run->glyphAdvances ? run->glyphAdvances[i] :
                    fontface_get_scaled_design_advance(font_obj, measuring_mode, run->fontEmSize, 1.0f, transform,
                            run->glyphIndices[i], run->isSideways, FALSE);

        }
    }

    return S_OK;
}

static HRESULT WINAPI dwritefactory4_ComputeGlyphOrigins_(IDWriteFactory7 *iface, DWRITE_GLYPH_RUN const *run,
    D2D1_POINT_2F baseline_origin, D2D1_POINT_2F *origins)
{
    TRACE("%p, %p, {%.8e,%.8e}, %p.\n", iface, run, baseline_origin.x, baseline_origin.y, origins);

    return compute_glyph_origins(run, DWRITE_MEASURING_MODE_NATURAL, baseline_origin, NULL, origins);
}

static HRESULT WINAPI dwritefactory4_ComputeGlyphOrigins(IDWriteFactory7 *iface, DWRITE_GLYPH_RUN const *run,
    DWRITE_MEASURING_MODE measuring_mode, D2D1_POINT_2F baseline_origin, DWRITE_MATRIX const *transform,
    D2D1_POINT_2F *origins)
{
    TRACE("%p, %p, %d, {%.8e,%.8e}, %p, %p.\n", iface, run, measuring_mode, baseline_origin.x, baseline_origin.y,
        transform, origins);

    return compute_glyph_origins(run, measuring_mode, baseline_origin, transform, origins);
}

static HRESULT WINAPI dwritefactory5_CreateFontSetBuilder(IDWriteFactory7 *iface, IDWriteFontSetBuilder1 **builder)
{
    TRACE("%p, %p.\n", iface, builder);

    return create_fontset_builder(iface, FALSE, (IDWriteFontSetBuilder2 **)builder);
}

static HRESULT WINAPI dwritefactory5_CreateInMemoryFontFileLoader(IDWriteFactory7 *iface,
        IDWriteInMemoryFontFileLoader **loader)
{
    TRACE("%p, %p.\n", iface, loader);

    return create_inmemory_fileloader(loader);
}

static HRESULT WINAPI dwritefactory5_CreateHttpFontFileLoader(IDWriteFactory7 *iface, WCHAR const *referrer_url,
        WCHAR const *extra_headers, IDWriteRemoteFontFileLoader **loader)
{
    FIXME("%p, %s, %s, %p: stub\n", iface, debugstr_w(referrer_url), wine_dbgstr_w(extra_headers), loader);

    return E_NOTIMPL;
}

static DWRITE_CONTAINER_TYPE WINAPI dwritefactory5_AnalyzeContainerType(IDWriteFactory7 *iface, void const *data,
        UINT32 data_size)
{
    TRACE("%p, %p, %u.\n", iface, data, data_size);

    return opentype_analyze_container_type(data, data_size);
}

static HRESULT WINAPI dwritefactory5_UnpackFontFile(IDWriteFactory7 *iface, DWRITE_CONTAINER_TYPE container_type, void const *data,
        UINT32 data_size, IDWriteFontFileStream **stream)
{
    FIXME("%p, %d, %p, %u, %p: stub\n", iface, container_type, data, data_size, stream);

    return E_NOTIMPL;
}

static HRESULT WINAPI dwritefactory6_CreateFontFaceReference(IDWriteFactory7 *iface, IDWriteFontFile *file,
        UINT32 face_index, DWRITE_FONT_SIMULATIONS simulations, DWRITE_FONT_AXIS_VALUE const *axis_values,
        UINT32 axis_values_count, IDWriteFontFaceReference1 **reference)
{
    TRACE("%p, %p, %u, %#x, %p, %u, %p.\n", iface, file, face_index, simulations, axis_values, axis_values_count,
            reference);

    return create_fontfacereference(iface, file, face_index, simulations, axis_values, axis_values_count, reference);
}

static HRESULT WINAPI dwritefactory6_CreateFontResource(IDWriteFactory7 *iface, IDWriteFontFile *file,
        UINT32 face_index, IDWriteFontResource **resource)
{
    TRACE("%p, %p, %u, %p.\n", iface, file, face_index, resource);

    return create_font_resource(iface, file, face_index, resource);
}

static HRESULT WINAPI dwritefactory6_GetSystemFontSet(IDWriteFactory7 *iface, BOOL include_downloadable,
        IDWriteFontSet1 **fontset)
{
    TRACE("%p, %d, %p.\n", iface, include_downloadable, fontset);

    if (include_downloadable)
        FIXME("Downloadable fonts are not supported.\n");

    return get_system_fontset(iface, !include_downloadable, &IID_IDWriteFontSet1, (void **)fontset);
}

static HRESULT WINAPI dwritefactory6_GetSystemFontCollection(IDWriteFactory7 *iface, BOOL include_downloadable,
        DWRITE_FONT_FAMILY_MODEL family_model, IDWriteFontCollection2 **collection)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);

    TRACE("%p, %d, %d, %p.\n", iface, include_downloadable, family_model, collection);

    if (include_downloadable)
        FIXME("remote fonts are not supported\n");

    return factory_get_system_collection(factory, family_model, &IID_IDWriteFontCollection2, (void **)collection);
}

static HRESULT WINAPI dwritefactory6_CreateFontCollectionFromFontSet(IDWriteFactory7 *iface, IDWriteFontSet *fontset,
        DWRITE_FONT_FAMILY_MODEL family_model, IDWriteFontCollection2 **collection)
{
    TRACE("%p, %p, %d, %p.\n", iface, fontset, family_model, collection);

    return create_font_collection_from_set(iface, fontset, family_model, FALSE,
            &IID_IDWriteFontCollection2, (void **)collection);
}

static HRESULT WINAPI dwritefactory6_CreateFontSetBuilder(IDWriteFactory7 *iface, IDWriteFontSetBuilder2 **builder)
{
    TRACE("%p, %p.\n", iface, builder);

    return create_fontset_builder(iface, FALSE, builder);
}

static HRESULT WINAPI dwritefactory6_CreateTextFormat(IDWriteFactory7 *iface, const WCHAR *family_name,
        IDWriteFontCollection *collection, DWRITE_FONT_AXIS_VALUE const *axis_values, UINT32 num_axis,
        float size, const WCHAR *locale, IDWriteTextFormat3 **format)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    HRESULT hr;

    TRACE("%p, %s, %p, %p, %u, %.8e, %s, %p.\n", iface, debugstr_w(family_name), collection, axis_values, num_axis,
            size, debugstr_w(locale), format);

    *format = NULL;

    if (num_axis && !axis_values) return E_INVALIDARG;

    if (collection)
    {
        IDWriteFontCollection_AddRef(collection);
    }
    else if (FAILED(hr = factory_get_system_collection(factory, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC,
            &IID_IDWriteFontCollection, (void **)&collection)))
    {
        return hr;
    }

    hr = create_text_format(family_name, collection, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, size, locale, &IID_IDWriteTextFormat3, (void **)format);
    IDWriteFontCollection_Release(collection);
    if (SUCCEEDED(hr) && num_axis && FAILED(hr = IDWriteTextFormat3_SetFontAxisValues(*format, axis_values, num_axis)))
    {
        IDWriteTextFormat3_Release(*format);
        *format = NULL;
    }
    return hr;
}

static HRESULT WINAPI dwritefactory7_GetSystemFontSet(IDWriteFactory7 *iface, BOOL include_downloadable,
        IDWriteFontSet2 **fontset)
{
    TRACE("%p, %d, %p.\n", iface, include_downloadable, fontset);

    if (include_downloadable)
        FIXME("Downloadable fonts are not supported.\n");

    return get_system_fontset(iface, !include_downloadable, &IID_IDWriteFontSet2, (void **)fontset);
}

static HRESULT WINAPI dwritefactory7_GetSystemFontCollection(IDWriteFactory7 *iface, BOOL include_downloadable,
        DWRITE_FONT_FAMILY_MODEL family_model, IDWriteFontCollection3 **collection)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);

    TRACE("%p, %d, %d, %p.\n", iface, include_downloadable, family_model, collection);

    if (include_downloadable)
        FIXME("remote fonts are not supported\n");

    return factory_get_system_collection(factory, family_model, &IID_IDWriteFontCollection3, (void **)collection);
}

static const IDWriteFactory7Vtbl dwritefactoryvtbl =
{
    dwritefactory_QueryInterface,
    dwritefactory_AddRef,
    dwritefactory_Release,
    dwritefactory_GetSystemFontCollection,
    dwritefactory_CreateCustomFontCollection,
    dwritefactory_RegisterFontCollectionLoader,
    dwritefactory_UnregisterFontCollectionLoader,
    dwritefactory_CreateFontFileReference,
    dwritefactory_CreateCustomFontFileReference,
    dwritefactory_CreateFontFace,
    dwritefactory_CreateRenderingParams,
    dwritefactory_CreateMonitorRenderingParams,
    dwritefactory_CreateCustomRenderingParams,
    dwritefactory_RegisterFontFileLoader,
    dwritefactory_UnregisterFontFileLoader,
    dwritefactory_CreateTextFormat,
    dwritefactory_CreateTypography,
    dwritefactory_GetGdiInterop,
    dwritefactory_CreateTextLayout,
    dwritefactory_CreateGdiCompatibleTextLayout,
    dwritefactory_CreateEllipsisTrimmingSign,
    dwritefactory_CreateTextAnalyzer,
    dwritefactory_CreateNumberSubstitution,
    dwritefactory_CreateGlyphRunAnalysis,
    dwritefactory1_GetEudcFontCollection,
    dwritefactory1_CreateCustomRenderingParams,
    dwritefactory2_GetSystemFontFallback,
    dwritefactory2_CreateFontFallbackBuilder,
    dwritefactory2_TranslateColorGlyphRun,
    dwritefactory2_CreateCustomRenderingParams,
    dwritefactory2_CreateGlyphRunAnalysis,
    dwritefactory3_CreateGlyphRunAnalysis,
    dwritefactory3_CreateCustomRenderingParams,
    dwritefactory3_CreateFontFaceReference_,
    dwritefactory3_CreateFontFaceReference,
    dwritefactory3_GetSystemFontSet,
    dwritefactory3_CreateFontSetBuilder,
    dwritefactory3_CreateFontCollectionFromFontSet,
    dwritefactory3_GetSystemFontCollection,
    dwritefactory3_GetFontDownloadQueue,
    dwritefactory4_TranslateColorGlyphRun,
    dwritefactory4_ComputeGlyphOrigins_,
    dwritefactory4_ComputeGlyphOrigins,
    dwritefactory5_CreateFontSetBuilder,
    dwritefactory5_CreateInMemoryFontFileLoader,
    dwritefactory5_CreateHttpFontFileLoader,
    dwritefactory5_AnalyzeContainerType,
    dwritefactory5_UnpackFontFile,
    dwritefactory6_CreateFontFaceReference,
    dwritefactory6_CreateFontResource,
    dwritefactory6_GetSystemFontSet,
    dwritefactory6_GetSystemFontCollection,
    dwritefactory6_CreateFontCollectionFromFontSet,
    dwritefactory6_CreateFontSetBuilder,
    dwritefactory6_CreateTextFormat,
    dwritefactory7_GetSystemFontSet,
    dwritefactory7_GetSystemFontCollection,
};

static ULONG WINAPI shareddwritefactory_AddRef(IDWriteFactory7 *iface)
{
    TRACE("%p.\n", iface);

    return 2;
}

static ULONG WINAPI shareddwritefactory_Release(IDWriteFactory7 *iface)
{
    TRACE("%p.\n", iface);

    return 1;
}

static const IDWriteFactory7Vtbl shareddwritefactoryvtbl =
{
    dwritefactory_QueryInterface,
    shareddwritefactory_AddRef,
    shareddwritefactory_Release,
    dwritefactory_GetSystemFontCollection,
    dwritefactory_CreateCustomFontCollection,
    dwritefactory_RegisterFontCollectionLoader,
    dwritefactory_UnregisterFontCollectionLoader,
    dwritefactory_CreateFontFileReference,
    dwritefactory_CreateCustomFontFileReference,
    dwritefactory_CreateFontFace,
    dwritefactory_CreateRenderingParams,
    dwritefactory_CreateMonitorRenderingParams,
    dwritefactory_CreateCustomRenderingParams,
    dwritefactory_RegisterFontFileLoader,
    dwritefactory_UnregisterFontFileLoader,
    dwritefactory_CreateTextFormat,
    dwritefactory_CreateTypography,
    dwritefactory_GetGdiInterop,
    dwritefactory_CreateTextLayout,
    dwritefactory_CreateGdiCompatibleTextLayout,
    dwritefactory_CreateEllipsisTrimmingSign,
    dwritefactory_CreateTextAnalyzer,
    dwritefactory_CreateNumberSubstitution,
    dwritefactory_CreateGlyphRunAnalysis,
    dwritefactory1_GetEudcFontCollection,
    dwritefactory1_CreateCustomRenderingParams,
    dwritefactory2_GetSystemFontFallback,
    dwritefactory2_CreateFontFallbackBuilder,
    dwritefactory2_TranslateColorGlyphRun,
    dwritefactory2_CreateCustomRenderingParams,
    dwritefactory2_CreateGlyphRunAnalysis,
    dwritefactory3_CreateGlyphRunAnalysis,
    dwritefactory3_CreateCustomRenderingParams,
    dwritefactory3_CreateFontFaceReference_,
    dwritefactory3_CreateFontFaceReference,
    dwritefactory3_GetSystemFontSet,
    dwritefactory3_CreateFontSetBuilder,
    dwritefactory3_CreateFontCollectionFromFontSet,
    dwritefactory3_GetSystemFontCollection,
    dwritefactory3_GetFontDownloadQueue,
    dwritefactory4_TranslateColorGlyphRun,
    dwritefactory4_ComputeGlyphOrigins_,
    dwritefactory4_ComputeGlyphOrigins,
    dwritefactory5_CreateFontSetBuilder,
    dwritefactory5_CreateInMemoryFontFileLoader,
    dwritefactory5_CreateHttpFontFileLoader,
    dwritefactory5_AnalyzeContainerType,
    dwritefactory5_UnpackFontFile,
    dwritefactory6_CreateFontFaceReference,
    dwritefactory6_CreateFontResource,
    dwritefactory6_GetSystemFontSet,
    dwritefactory6_GetSystemFontCollection,
    dwritefactory6_CreateFontCollectionFromFontSet,
    dwritefactory6_CreateFontSetBuilder,
    dwritefactory6_CreateTextFormat,
    dwritefactory7_GetSystemFontSet,
    dwritefactory7_GetSystemFontCollection,
};

static inline struct dwritefactory *impl_from_IDWriteFontDownloadQueue(IDWriteFontDownloadQueue *iface)
{
    return CONTAINING_RECORD(iface, struct dwritefactory, IDWriteFontDownloadQueue_iface);
}

static HRESULT WINAPI dwritefontdownloadqueue_QueryInterface(IDWriteFontDownloadQueue *iface,
                                                             REFIID iid, void **out)
{
    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDWriteFontDownloadQueue))
    {
        *out = iface;
        IDWriteFontDownloadQueue_AddRef(iface);
        return S_OK;
    }

    *out = NULL;
    WARN("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
    return E_NOINTERFACE;
}

static ULONG WINAPI dwritefontdownloadqueue_AddRef(IDWriteFontDownloadQueue *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFontDownloadQueue(iface);
    return IDWriteFactory7_AddRef(&factory->IDWriteFactory7_iface);
}

static ULONG WINAPI dwritefontdownloadqueue_Release(IDWriteFontDownloadQueue *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFontDownloadQueue(iface);
    return IDWriteFactory7_Release(&factory->IDWriteFactory7_iface);
}

static HRESULT WINAPI dwritefontdownloadqueue_AddListener(IDWriteFontDownloadQueue *iface,
        IDWriteFontDownloadListener *listener, UINT32 *token)
{
    struct dwritefactory *factory = impl_from_IDWriteFontDownloadQueue(iface);
    HRESULT hr = S_OK;
    UINT32 i;

    TRACE("%p, %p, %p.\n", iface, listener, token);

    if (!listener || !token)
        return E_INVALIDARG;

    IDWriteFontDownloadListener_AddRef(listener);
    EnterCriticalSection(&factory->cs);
    for (i = 0; i < factory->download_listener_count && factory->download_listeners[i]; ++i)
        ;

    if (i == factory->download_listener_count)
    {
        if (i == ~(UINT32)0 || !dwrite_array_reserve((void **)&factory->download_listeners,
                &factory->download_listener_capacity, (size_t)i + 1, sizeof(*factory->download_listeners)))
            hr = E_OUTOFMEMORY;
        else
            ++factory->download_listener_count;
    }
    if (SUCCEEDED(hr))
    {
        factory->download_listeners[i] = listener;
        *token = i + 1;
    }
    LeaveCriticalSection(&factory->cs);
    if (FAILED(hr))
        IDWriteFontDownloadListener_Release(listener);
    return hr;
}

static HRESULT WINAPI dwritefontdownloadqueue_RemoveListener(IDWriteFontDownloadQueue *iface, UINT32 token)
{
    struct dwritefactory *factory = impl_from_IDWriteFontDownloadQueue(iface);
    IDWriteFontDownloadListener *listener = NULL;

    TRACE("%p, %#x.\n", iface, token);

    EnterCriticalSection(&factory->cs);
    if (token && token <= factory->download_listener_count)
    {
        listener = factory->download_listeners[token - 1];
        factory->download_listeners[token - 1] = NULL;
    }
    LeaveCriticalSection(&factory->cs);

    if (!listener)
        return E_INVALIDARG;
    IDWriteFontDownloadListener_Release(listener);
    return S_OK;
}

static BOOL WINAPI dwritefontdownloadqueue_IsEmpty(IDWriteFontDownloadQueue *iface)
{
    TRACE("%p.\n", iface);
    return TRUE;
}

static HRESULT WINAPI dwritefontdownloadqueue_BeginDownload(IDWriteFontDownloadQueue *iface, IUnknown *context)
{
    struct dwritefactory *factory = impl_from_IDWriteFontDownloadQueue(iface);
    IDWriteFontDownloadListener *listener;
    UINT32 count, i;

    TRACE("%p, %p.\n", iface, context);

    IDWriteFontDownloadQueue_AddRef(iface);
    EnterCriticalSection(&factory->cs);
    ++factory->download_generation;
    count = factory->download_listener_count;
    LeaveCriticalSection(&factory->cs);

    if (context && SUCCEEDED(IUnknown_QueryInterface(context, &IID_IDWriteFontDownloadListener, (void **)&listener)))
    {
        IDWriteFontDownloadListener_DownloadCompleted(listener, iface, context, S_OK);
        IDWriteFontDownloadListener_Release(listener);
    }

    for (i = 0; i < count; ++i)
    {
        EnterCriticalSection(&factory->cs);
        listener = factory->download_listeners[i];
        if (listener)
            IDWriteFontDownloadListener_AddRef(listener);
        LeaveCriticalSection(&factory->cs);

        if (listener)
        {
            IDWriteFontDownloadListener_DownloadCompleted(listener, iface, context, S_OK);
            IDWriteFontDownloadListener_Release(listener);
        }
    }

    IDWriteFontDownloadQueue_Release(iface);
    return S_OK;
}

static HRESULT WINAPI dwritefontdownloadqueue_CancelDownload(IDWriteFontDownloadQueue *iface)
{
    TRACE("%p.\n", iface);
    return S_OK;
}

static UINT64 WINAPI dwritefontdownloadqueue_GetGenerationCount(IDWriteFontDownloadQueue *iface)
{
    struct dwritefactory *factory = impl_from_IDWriteFontDownloadQueue(iface);
    UINT64 generation;

    TRACE("%p.\n", iface);

    EnterCriticalSection(&factory->cs);
    generation = factory->download_generation;
    LeaveCriticalSection(&factory->cs);
    return generation;
}

static const struct IDWriteFontDownloadQueueVtbl dwritefontdownloadqueue_vtbl =
{
    dwritefontdownloadqueue_QueryInterface,
    dwritefontdownloadqueue_AddRef,
    dwritefontdownloadqueue_Release,
    /* IDWriteFontDownloadQueue methods */
    dwritefontdownloadqueue_AddListener,
    dwritefontdownloadqueue_RemoveListener,
    dwritefontdownloadqueue_IsEmpty,
    dwritefontdownloadqueue_BeginDownload,
    dwritefontdownloadqueue_CancelDownload,
    dwritefontdownloadqueue_GetGenerationCount,
};

static void init_dwritefactory(struct dwritefactory *factory, DWRITE_FACTORY_TYPE type)
{
    factory->IDWriteFactory7_iface.lpVtbl = type == DWRITE_FACTORY_TYPE_SHARED ?
            &shareddwritefactoryvtbl : &dwritefactoryvtbl;
    factory->IDWriteFontDownloadQueue_iface.lpVtbl = &dwritefontdownloadqueue_vtbl;
    factory->refcount = 1;
#ifdef __LIBERNT__
    factory->lifetime = 1;
#endif
    factory->localfontfileloader = get_local_fontfile_loader();

    list_init(&factory->collection_loaders);
    list_init(&factory->file_loaders);
    list_init(&factory->localfontfaces);

    InitializeCriticalSectionEx(&factory->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    factory->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": dwritefactory.lock");
}

void factory_detach_fontcollection(IDWriteFactory7 *iface, IDWriteFontCollection3 *collection)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(factory->system_collections); ++i)
        InterlockedCompareExchangePointer((void **)&factory->system_collections[i], NULL, collection);
    InterlockedCompareExchangePointer((void **)&factory->eudc_collection, NULL, collection);
}

void factory_detach_gdiinterop(IDWriteFactory7 *iface, IDWriteGdiInterop1 *interop)
{
    struct dwritefactory *factory = impl_from_IDWriteFactory7(iface);

    EnterCriticalSection(&factory->cs);
    if (factory->gdiinterop == interop)
        factory->gdiinterop = NULL;
    LeaveCriticalSection(&factory->cs);
    IDWriteFactory7_Release(iface);
}

HRESULT WINAPI DWriteCreateFactory(DWRITE_FACTORY_TYPE type, REFIID riid, IUnknown **ret)
{
    struct dwritefactory *factory;
    HRESULT hr;

    TRACE("%d, %s, %p.\n", type, debugstr_guid(riid), ret);

    *ret = NULL;

    if (type == DWRITE_FACTORY_TYPE_SHARED && shared_factory)
        return IDWriteFactory7_QueryInterface(shared_factory, riid, (void**)ret);

    if (!(factory = calloc(1, sizeof(*factory))))
        return E_OUTOFMEMORY;

    init_dwritefactory(factory, type);

    if (type == DWRITE_FACTORY_TYPE_SHARED)
        if (InterlockedCompareExchangePointer((void **)&shared_factory, &factory->IDWriteFactory7_iface, NULL))
        {
            release_shared_factory(&factory->IDWriteFactory7_iface);
            return IDWriteFactory7_QueryInterface(shared_factory, riid, (void**)ret);
        }

    hr = IDWriteFactory7_QueryInterface(&factory->IDWriteFactory7_iface, riid, (void**)ret);
    IDWriteFactory7_Release(&factory->IDWriteFactory7_iface);
    return hr;
}
