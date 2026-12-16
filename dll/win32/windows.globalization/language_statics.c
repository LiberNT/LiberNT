/*
 * PROJECT:     LiberNT Windows.Globalization
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Static methods of Windows.Globalization.Language
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "private.h"
#include "winnls.h"
#include "winuser.h"

WINE_DEFAULT_DEBUG_CHANNEL(locale);

#define MAX_SUBTAGS 64

struct subtag
{
    const WCHAR *text;
    UINT32 length;
};

static BOOL is_alpha(WCHAR c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static BOOL is_digit(WCHAR c)
{
    return c >= '0' && c <= '9';
}

static BOOL subtag_is(const struct subtag *tag, UINT32 low, UINT32 high, BOOL (*check)(WCHAR))
{
    UINT32 i;

    if (tag->length < low || tag->length > high)
        return FALSE;
    for (i = 0; i < tag->length; ++i)
    {
        if (check && !check(tag->text[i]))
            return FALSE;
    }
    return TRUE;
}

static BOOL is_private_use(const struct subtag *tag)
{
    return tag->length == 1 && (tag->text[0] == 'x' || tag->text[0] == 'X');
}

/* The irregular tags of RFC 5646 that its grammar does not cover */
static BOOL is_irregular(const WCHAR *text, UINT32 length)
{
    static const WCHAR *const tags[] =
    {
        L"en-GB-oed", L"i-ami", L"i-bnn", L"i-default", L"i-enochian", L"i-hak", L"i-klingon", L"i-lux", L"i-mingo",
        L"i-navajo", L"i-pwn", L"i-tao", L"i-tay", L"i-tsu", L"sgn-BE-FR", L"sgn-BE-NL", L"sgn-CH-DE", L"zh-min-nan",
    };
    UINT32 i;

    for (i = 0; i < ARRAY_SIZE(tags); ++i)
    {
        if (CompareStringOrdinal(text, length, tags[i], -1, TRUE) == CSTR_EQUAL)
            return TRUE;
    }
    return FALSE;
}

/* Windows takes at most one extended language and no primary language of more than three letters */
static BOOL is_well_formed(const WCHAR *text, UINT32 length)
{
    struct subtag tags[MAX_SUBTAGS];
    UINT32 count = 0, start = 0, i, n, singletons = 0;

    if (is_irregular(text, length))
        return TRUE;

    for (i = 0; i <= length; ++i)
    {
        if (i < length && text[i] != '-')
        {
            if (!is_alpha(text[i]) && !is_digit(text[i]))
                return FALSE;
            continue;
        }
        if (i == start || i - start > 8 || count == ARRAY_SIZE(tags))
            return FALSE;
        tags[count].text = text + start;
        tags[count++].length = i - start;
        start = i + 1;
    }

    i = 0;
    if (!is_private_use(&tags[0]))
    {
        if (!subtag_is(&tags[i++], 2, 3, is_alpha))
            return FALSE;
        if (i < count && subtag_is(&tags[i], 3, 3, is_alpha))
            ++i;
        if (i < count && subtag_is(&tags[i], 4, 4, is_alpha))
            ++i;
        if (i < count && (subtag_is(&tags[i], 2, 2, is_alpha) || subtag_is(&tags[i], 3, 3, is_digit)))
            ++i;
        while (i < count && (subtag_is(&tags[i], 5, 8, NULL) || (tags[i].length == 4 && is_digit(tags[i].text[0]))))
            ++i;
        while (i < count && tags[i].length == 1 && !is_private_use(&tags[i]))
        {
            WCHAR c = tags[i].text[0];

            if (is_alpha(c))
            {
                if (singletons & (1u << (c & 0x1f)))
                    return FALSE;
                singletons |= 1u << (c & 0x1f);
            }
            for (n = 0, ++i; i < count && tags[i].length >= 2; ++i)
                ++n;
            if (!n)
                return FALSE;
        }
        if (i == count)
            return TRUE;
    }
    return is_private_use(&tags[i]) && i + 1 < count;
}

struct language_statics
{
    ILanguageStatics ILanguageStatics_iface;
    ILanguageStatics2 ILanguageStatics2_iface;
};

static struct language_statics statics;

static HRESULT WINAPI language_statics_QueryInterface(ILanguageStatics *iface, REFIID iid, void **out)
{
    return IActivationFactory_QueryInterface(language_activation_factory, iid, out);
}

static ULONG WINAPI language_statics_AddRef(ILanguageStatics *iface)
{
    return IActivationFactory_AddRef(language_activation_factory);
}

static ULONG WINAPI language_statics_Release(ILanguageStatics *iface)
{
    return IActivationFactory_Release(language_activation_factory);
}

static HRESULT WINAPI language_statics_GetIids(ILanguageStatics *iface, ULONG *count, IID **iids)
{
    return IActivationFactory_GetIids(language_activation_factory, count, iids);
}

static HRESULT WINAPI language_statics_GetRuntimeClassName(ILanguageStatics *iface, HSTRING *name)
{
    return IActivationFactory_GetRuntimeClassName(language_activation_factory, name);
}

static HRESULT WINAPI language_statics_GetTrustLevel(ILanguageStatics *iface, TrustLevel *level)
{
    return IActivationFactory_GetTrustLevel(language_activation_factory, level);
}

static HRESULT WINAPI language_statics_IsWellFormed(ILanguageStatics *iface, HSTRING tag, BOOLEAN *result)
{
    const WCHAR *text;
    UINT32 length;

    TRACE("iface %p, tag %s, result %p.\n", iface, debugstr_hstring(tag), result);

    text = WindowsGetStringRawBuffer(tag, &length);
    *result = is_well_formed(text, length);
    return S_OK;
}

static HRESULT WINAPI language_statics_get_CurrentInputMethodLanguageTag(ILanguageStatics *iface, HSTRING *value)
{
    WCHAR name[LOCALE_NAME_MAX_LENGTH];

    TRACE("iface %p, value %p.\n", iface, value);

    *value = NULL;
    if (!LCIDToLocaleName(LOWORD(GetKeyboardLayout(0)), name, ARRAY_SIZE(name), 0))
        return HRESULT_FROM_WIN32(GetLastError());
    return WindowsCreateString(name, wcslen(name), value);
}

static const struct ILanguageStaticsVtbl language_statics_vtbl =
{
    language_statics_QueryInterface,
    language_statics_AddRef,
    language_statics_Release,
    language_statics_GetIids,
    language_statics_GetRuntimeClassName,
    language_statics_GetTrustLevel,
    language_statics_IsWellFormed,
    language_statics_get_CurrentInputMethodLanguageTag,
};

static HRESULT WINAPI language_statics2_QueryInterface(ILanguageStatics2 *iface, REFIID iid, void **out)
{
    return IActivationFactory_QueryInterface(language_activation_factory, iid, out);
}

static ULONG WINAPI language_statics2_AddRef(ILanguageStatics2 *iface)
{
    return IActivationFactory_AddRef(language_activation_factory);
}

static ULONG WINAPI language_statics2_Release(ILanguageStatics2 *iface)
{
    return IActivationFactory_Release(language_activation_factory);
}

static HRESULT WINAPI language_statics2_GetIids(ILanguageStatics2 *iface, ULONG *count, IID **iids)
{
    return IActivationFactory_GetIids(language_activation_factory, count, iids);
}

static HRESULT WINAPI language_statics2_GetRuntimeClassName(ILanguageStatics2 *iface, HSTRING *name)
{
    return IActivationFactory_GetRuntimeClassName(language_activation_factory, name);
}

static HRESULT WINAPI language_statics2_GetTrustLevel(ILanguageStatics2 *iface, TrustLevel *level)
{
    return IActivationFactory_GetTrustLevel(language_activation_factory, level);
}

static HRESULT WINAPI language_statics2_TrySetInputMethodLanguageTag(ILanguageStatics2 *iface, HSTRING tag,
        BOOLEAN *result)
{
    const WCHAR *text = WindowsGetStringRawBuffer(tag, NULL);
    HKL layouts[64];
    LANGID langid;
    int count, i;

    TRACE("iface %p, tag %s, result %p.\n", iface, debugstr_hstring(tag), result);

    *result = FALSE;
    if (!(langid = LANGIDFROMLCID(LocaleNameToLCID(text, 0))))
        return S_OK;
    count = GetKeyboardLayoutList(ARRAY_SIZE(layouts), layouts);
    for (i = 0; i < count; ++i)
    {
        if (LOWORD(layouts[i]) == langid)
        {
            *result = ActivateKeyboardLayout(layouts[i], 0) != NULL;
            break;
        }
    }
    return S_OK;
}

static const struct ILanguageStatics2Vtbl language_statics2_vtbl =
{
    language_statics2_QueryInterface,
    language_statics2_AddRef,
    language_statics2_Release,
    language_statics2_GetIids,
    language_statics2_GetRuntimeClassName,
    language_statics2_GetTrustLevel,
    language_statics2_TrySetInputMethodLanguageTag,
};

static struct language_statics statics =
{
    {&language_statics_vtbl},
    {&language_statics2_vtbl},
};

/* TODO: ILanguageStatics3 */
void *language_statics_query(REFIID iid)
{
    if (IsEqualGUID(iid, &IID_ILanguageStatics))
        return &statics.ILanguageStatics_iface;
    if (IsEqualGUID(iid, &IID_ILanguageStatics2))
        return &statics.ILanguageStatics2_iface;
    return NULL;
}
