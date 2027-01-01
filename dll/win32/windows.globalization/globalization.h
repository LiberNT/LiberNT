/*
 * PROJECT:     LiberNT Windows.Globalization
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Definitions shared by the number and calendar classes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "private.h"
#include "winnls.h"
#include "roapi.h"
#include <assert.h>

#define WIDL_using_Windows_Globalization_NumberFormatting
#include "windows.globalization.numberformatting.h"
#define WIDL_using_Windows_Globalization_DateTimeFormatting
#include "windows.globalization.datetimeformatting.h"

#define CALENDAR_SYSTEM_GREGORIAN L"GregorianCalendar"

struct numeral_system
{
    const WCHAR *name;
    const WCHAR *alias;
    UINT32 zero;
};

struct language_list
{
    LONG ref;
    UINT32 count;
    const struct numeral_system *numerals;
    WCHAR locale[LOCALE_NAME_MAX_LENGTH];
    WCHAR resolved[LOCALE_NAME_MAX_LENGTH];
    HSTRING tags[ANYSIZE_ARRAY];
};

struct string_buffer
{
    WCHAR *text;
    SIZE_T length;
    SIZE_T capacity;
    HRESULT hr;
};

HRESULT hstring_vector_create(HSTRING *values, SIZE_T count, IVectorView_HSTRING **out);
HRESULT hstring_vector_create_copy(const HSTRING *values, UINT32 count, IVectorView_HSTRING **out);

void buffer_append(struct string_buffer *buffer, const WCHAR *text, SIZE_T length);
void buffer_append_string(struct string_buffer *buffer, const WCHAR *text);
void buffer_append_char(struct string_buffer *buffer, WCHAR ch);
void buffer_append_number(struct string_buffer *buffer, UINT64 value, UINT32 min_digits);
HRESULT buffer_to_hstring(struct string_buffer *buffer, HSTRING *out);
HRESULT string_to_hstring(const WCHAR *text, HSTRING *out);
BOOL hstring_to_string(HSTRING string, const WCHAR **text, UINT32 *length);

const struct numeral_system *numeral_system_find(HSTRING name);
void numeral_system_translate(const struct numeral_system *system, const WCHAR *text, SIZE_T length, WCHAR decimal,
                              struct string_buffer *out);
void numeral_system_normalize(const WCHAR *text, SIZE_T length, WCHAR decimal, struct string_buffer *out);

HRESULT language_list_create(IIterable_HSTRING *languages, struct language_list **out);
HRESULT language_list_create_default(struct language_list **out);
struct language_list *language_list_addref(struct language_list *list);
void language_list_release(struct language_list *list);
HRESULT language_list_get_view(const struct language_list *list, IVectorView_HSTRING **out);
BOOL geographic_region_is_valid(HSTRING region);
HRESULT get_default_region(HSTRING *region);

HRESULT calendar_create(struct language_list *languages, const struct numeral_system *numerals,
                        const WCHAR *system, const WCHAR *clock, const WCHAR *zone, ICalendar **out);
HRESULT calendar_default_system(const WCHAR *locale, const WCHAR **system);
const WCHAR *calendar_default_clock(const WCHAR *locale);
BOOL calendar_get_names(const WCHAR *system, const WCHAR *locale, WCHAR names_locale[LOCALE_NAME_MAX_LENGTH], CALID *id);

enum calendar_name_kind
{
    CALENDAR_ERA,
    CALENDAR_MONTH,
    CALENDAR_SOLO_MONTH,
    CALENDAR_WEEKDAY,
    CALENDAR_PERIOD,
};

#define CALENDAR_NAME_FULL        0
#define CALENDAR_NAME_ABBREVIATED MININT32

HRESULT calendar_digits(ICalendar *calendar, UINT32 value, UINT32 min_digits, HSTRING *out);
HRESULT calendar_name(ICalendar *calendar, enum calendar_name_kind kind, INT32 ideal, HSTRING *out);

extern IActivationFactory *decimal_formatter_factory;
extern IActivationFactory *percent_formatter_factory;
extern IActivationFactory *permille_formatter_factory;
extern IActivationFactory *increment_rounder_factory;
extern IActivationFactory *significant_digits_rounder_factory;
extern IActivationFactory *numeral_translator_factory;
extern IActivationFactory *calendar_factory;
extern IActivationFactory *datetime_formatter_factory;

#define DEFINE_INSPECTABLE_INFO(pfx, iface_type, class_name)                                        \
    static HRESULT WINAPI pfx##_GetIids(iface_type *iface, ULONG *count, IID **iids)                \
    {                                                                                               \
        FIXME("iface %p, count %p, iids %p stub!\n", iface, count, iids);                           \
        return E_NOTIMPL;                                                                           \
    }                                                                                               \
    static HRESULT WINAPI pfx##_GetRuntimeClassName(iface_type *iface, HSTRING *name)               \
    {                                                                                               \
        return string_to_hstring(class_name, name);                                                 \
    }                                                                                               \
    static HRESULT WINAPI pfx##_GetTrustLevel(iface_type *iface, TrustLevel *level)                 \
    {                                                                                               \
        *level = BaseTrust;                                                                         \
        return S_OK;                                                                                \
    }

#define DEFINE_STATIC_FACTORY(pfx, class_name, query)                                               \
    static HRESULT WINAPI pfx##_QueryInterface(IActivationFactory *iface, REFIID iid, void **out)   \
    {                                                                                               \
        if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||               \
            IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_IActivationFactory))       \
            *out = iface;                                                                           \
        else                                                                                        \
            *out = query(iid);                                                                      \
        if (!*out)                                                                                  \
        {                                                                                           \
            FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));            \
            return E_NOINTERFACE;                                                                   \
        }                                                                                           \
        IUnknown_AddRef((IUnknown *)*out);                                                          \
        return S_OK;                                                                                \
    }                                                                                               \
    static ULONG WINAPI pfx##_AddRef(IActivationFactory *iface)                                     \
    {                                                                                               \
        return 2;                                                                                   \
    }                                                                                               \
    static ULONG WINAPI pfx##_Release(IActivationFactory *iface)                                    \
    {                                                                                               \
        return 1;                                                                                   \
    }                                                                                               \
    DEFINE_INSPECTABLE_INFO(pfx, IActivationFactory, class_name)

#define FACTORY_VTBL(pfx) pfx##_QueryInterface, pfx##_AddRef, pfx##_Release, pfx##_GetIids,         \
    pfx##_GetRuntimeClassName, pfx##_GetTrustLevel

#define DEFINE_FACTORY_INTERFACE(pfx, iface_type, factory)                                          \
    static HRESULT WINAPI pfx##_QueryInterface(iface_type *iface, REFIID iid, void **out)           \
    {                                                                                               \
        return IActivationFactory_QueryInterface(factory, iid, out);                                \
    }                                                                                               \
    static ULONG WINAPI pfx##_AddRef(iface_type *iface)                                             \
    {                                                                                               \
        return 2;                                                                                   \
    }                                                                                               \
    static ULONG WINAPI pfx##_Release(iface_type *iface)                                            \
    {                                                                                               \
        return 1;                                                                                   \
    }                                                                                               \
    static HRESULT WINAPI pfx##_GetIids(iface_type *iface, ULONG *count, IID **iids)                \
    {                                                                                               \
        return IActivationFactory_GetIids(factory, count, iids);                                    \
    }                                                                                               \
    static HRESULT WINAPI pfx##_GetRuntimeClassName(iface_type *iface, HSTRING *name)               \
    {                                                                                               \
        return IActivationFactory_GetRuntimeClassName(factory, name);                               \
    }                                                                                               \
    static HRESULT WINAPI pfx##_GetTrustLevel(iface_type *iface, TrustLevel *level)                 \
    {                                                                                               \
        return IActivationFactory_GetTrustLevel(factory, level);                                    \
    }
