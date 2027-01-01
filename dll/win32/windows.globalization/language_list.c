/*
 * PROJECT:     LiberNT Windows.Globalization
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Language lists, numeral systems and string building
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "globalization.h"

#define ZERO_HANIDEC 0x3007

static const struct numeral_system numeral_systems[] =
{
    { L"Arab",     NULL,        0x0660 },
    { L"ArabExt",  NULL,        0x06f0 },
    { L"Bali",     NULL,        0x1b50 },
    { L"Beng",     NULL,        0x09e6 },
    { L"Cham",     NULL,        0xaa50 },
    { L"Deva",     NULL,        0x0966 },
    { L"FullWide", NULL,        0xff10 },
    { L"Gujr",     NULL,        0x0ae6 },
    { L"Guru",     NULL,        0x0a66 },
    { L"HaniDec",  NULL,        ZERO_HANIDEC },
    { L"Java",     NULL,        0xa9d0 },
    { L"Kali",     NULL,        0xa900 },
    { L"Khmr",     NULL,        0x17e0 },
    { L"Knda",     NULL,        0x0ce6 },
    { L"Lana",     NULL,        0x1a80 },
    { L"LanaTham", NULL,        0x1a90 },
    { L"Laoo",     NULL,        0x0ed0 },
    { L"Latn",     NULL,        0x0030 },
    { L"Lepc",     NULL,        0x1c40 },
    { L"Limb",     NULL,        0x1946 },
    { L"MathBold", L"ZmthBold", 0x1d7ce },
    { L"MathDbl",  L"ZmthDbl",  0x1d7d8 },
    { L"MathMono", L"ZmthMono", 0x1d7f6 },
    { L"MathSanb", L"ZmthSanb", 0x1d7ec },
    { L"MathSans", L"ZmthSans", 0x1d7e2 },
    { L"Mlym",     NULL,        0x0d66 },
    { L"Mong",     NULL,        0x1810 },
    { L"Mtei",     NULL,        0xabf0 },
    { L"Mymr",     NULL,        0x1040 },
    { L"MymrShan", NULL,        0x1090 },
    { L"Nkoo",     NULL,        0x07c0 },
    { L"Olck",     NULL,        0x1c50 },
    { L"Orya",     NULL,        0x0b66 },
    { L"Osma",     NULL,        0x104a0 },
    { L"Saur",     NULL,        0xa8d0 },
    { L"Sund",     NULL,        0x1bb0 },
    { L"Talu",     NULL,        0x19d0 },
    { L"TamlDec",  NULL,        0x0be6 },
    { L"Telu",     NULL,        0x0c66 },
    { L"Thai",     NULL,        0x0e50 },
    { L"Tibt",     NULL,        0x0f20 },
    { L"Vaii",     NULL,        0xa620 },
};

static const WCHAR hanidec_digits[] =
{
    0x3007, 0x4e00, 0x4e8c, 0x4e09, 0x56db, 0x4e94, 0x516d, 0x4e03, 0x516b, 0x4e5d
};

static const struct numeral_system *numeral_system_latin(void)
{
    static const struct numeral_system *latin;
    UINT32 i;

    for (i = 0; !latin && i < ARRAYSIZE(numeral_systems); i++)
        if (numeral_systems[i].zero == '0') latin = &numeral_systems[i];
    assert(latin != NULL);
    return latin;
}

void buffer_append(struct string_buffer *buffer, const WCHAR *text, SIZE_T length)
{
    SIZE_T capacity;
    WCHAR *grown;

    if (FAILED(buffer->hr)) return;
    if (length > buffer->capacity - buffer->length)
    {
        capacity = max(buffer->capacity * 2, buffer->length + length + 32);
        if (!(grown = realloc(buffer->text, capacity * sizeof(WCHAR))))
        {
            buffer->hr = E_OUTOFMEMORY;
            return;
        }
        buffer->text = grown;
        buffer->capacity = capacity;
    }
    assert(buffer->length + length <= buffer->capacity);
    if (length) memcpy(buffer->text + buffer->length, text, length * sizeof(WCHAR));
    buffer->length += length;
}

void buffer_append_string(struct string_buffer *buffer, const WCHAR *text)
{
    buffer_append(buffer, text, wcslen(text));
}

void buffer_append_char(struct string_buffer *buffer, WCHAR ch)
{
    buffer_append(buffer, &ch, 1);
}

void buffer_append_number(struct string_buffer *buffer, UINT64 value, UINT32 min_digits)
{
    WCHAR digits[20];
    UINT32 count = 0;

    do
    {
        assert(count < ARRAYSIZE(digits));
        digits[ARRAYSIZE(digits) - ++count] = '0' + (WCHAR)(value % 10);
        value /= 10;
    } while (value);

    for (; min_digits > count; min_digits--) buffer_append_char(buffer, '0');
    buffer_append(buffer, digits + ARRAYSIZE(digits) - count, count);
}

HRESULT buffer_to_hstring(struct string_buffer *buffer, HSTRING *out)
{
    HRESULT hr = buffer->hr;

    *out = NULL;
    if (SUCCEEDED(hr) && buffer->length > MAXUINT32) hr = E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) hr = WindowsCreateString(buffer->text, (UINT32)buffer->length, out);
    free(buffer->text);
    memset(buffer, 0, sizeof(*buffer));
    return hr;
}

HRESULT string_to_hstring(const WCHAR *text, HSTRING *out)
{
    return WindowsCreateString(text, (UINT32)wcslen(text), out);
}

BOOL hstring_to_string(HSTRING string, const WCHAR **text, UINT32 *length)
{
    BOOL embedded = TRUE;

    *text = WindowsGetStringRawBuffer(string, length);
    return SUCCEEDED(WindowsStringHasEmbeddedNull(string, &embedded)) && !embedded;
}

static const struct numeral_system *numeral_system_find_name(const WCHAR *name)
{
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(numeral_systems); i++)
    {
        if (!_wcsicmp(numeral_systems[i].name, name) ||
            (numeral_systems[i].alias && !_wcsicmp(numeral_systems[i].alias, name)))
            return &numeral_systems[i];
    }
    return NULL;
}

const struct numeral_system *numeral_system_find(HSTRING name)
{
    const WCHAR *text;
    UINT32 length;

    if (!hstring_to_string(name, &text, &length)) return NULL;
    return numeral_system_find_name(text);
}

static const struct numeral_system *numeral_system_default(const WCHAR *locale)
{
    WCHAR digits[16];
    DWORD substitution;
    UINT32 i;

    if (!GetLocaleInfoEx(locale, LOCALE_IDIGITSUBSTITUTION | LOCALE_RETURN_NUMBER, (WCHAR *)&substitution,
                         sizeof(substitution) / sizeof(WCHAR)) || substitution == 1)
        return numeral_system_latin();
    if (!GetLocaleInfoEx(locale, LOCALE_SNATIVEDIGITS, digits, ARRAYSIZE(digits)))
        return numeral_system_latin();

    for (i = 0; i < ARRAYSIZE(numeral_systems); i++)
        if (numeral_systems[i].zero == digits[0]) return &numeral_systems[i];
    return numeral_system_latin();
}

static void append_digit(struct string_buffer *out, const struct numeral_system *system, UINT32 digit)
{
    UINT32 ch;

    assert(digit <= 9);
    ch = system->zero == ZERO_HANIDEC ? hanidec_digits[digit] : system->zero + digit;
    if (ch >= 0x10000)
    {
        buffer_append_char(out, (WCHAR)(0xd800 + ((ch - 0x10000) >> 10)));
        buffer_append_char(out, (WCHAR)(0xdc00 + ((ch - 0x10000) & 0x3ff)));
    }
    else buffer_append_char(out, (WCHAR)ch);
}

void numeral_system_translate(const struct numeral_system *system, const WCHAR *text, SIZE_T length, WCHAR decimal,
                              struct string_buffer *out)
{
    BOOL arabic = system->zero == 0x0660 || system->zero == 0x06f0;
    SIZE_T i;

    for (i = 0; i < length; i++)
    {
        if (text[i] >= '0' && text[i] <= '9') append_digit(out, system, text[i] - '0');
        else if (arabic && text[i] == decimal) buffer_append_char(out, 0x066b);
        else if (arabic && text[i] == ',') buffer_append_char(out, 0x066c);
        else if (arabic && text[i] == '%') buffer_append_char(out, 0x066a);
        else if (arabic && text[i] == 0x2030) buffer_append_char(out, 0x0609);
        else buffer_append_char(out, text[i]);
    }
}

static BOOL digit_value(UINT32 ch, WCHAR *digit)
{
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(numeral_systems); i++)
    {
        if (numeral_systems[i].zero == ZERO_HANIDEC) continue;
        if (ch >= numeral_systems[i].zero && ch - numeral_systems[i].zero <= 9)
        {
            *digit = (WCHAR)('0' + ch - numeral_systems[i].zero);
            return TRUE;
        }
    }
    for (i = 0; i < ARRAYSIZE(hanidec_digits); i++)
    {
        if (ch == hanidec_digits[i])
        {
            *digit = (WCHAR)('0' + i);
            return TRUE;
        }
    }
    return FALSE;
}

void numeral_system_normalize(const WCHAR *text, SIZE_T length, WCHAR decimal, struct string_buffer *out)
{
    SIZE_T i, units;
    WCHAR digit;
    UINT32 ch;

    for (i = 0; i < length; i += units)
    {
        ch = text[i];
        units = 1;
        if (i + 1 < length && IS_SURROGATE_PAIR(text[i], text[i + 1]))
        {
            ch = 0x10000 + ((text[i] - 0xd800) << 10) + (text[i + 1] - 0xdc00);
            units = 2;
        }

        if (digit_value(ch, &digit)) buffer_append_char(out, digit);
        else if (ch == 0x066b) buffer_append_char(out, decimal);
        else if (ch == 0x066c) buffer_append_char(out, ',');
        else if (ch == 0x066a) buffer_append_char(out, '%');
        else if (ch == 0x0609) buffer_append_char(out, 0x2030);
        else buffer_append(out, text + i, units);
    }
}

static BOOL language_tag_is_valid(const WCHAR *tag)
{
    UINT32 length = 0, index = 0;
    BOOL alpha = TRUE;

    for (;; tag++)
    {
        if (*tag && *tag != '-')
        {
            if ((*tag | 0x20) < 'a' || (*tag | 0x20) > 'z')
            {
                if (*tag < '0' || *tag > '9') return FALSE;
                alpha = FALSE;
            }
            length++;
            continue;
        }
        if (!length || length > 8) return FALSE;
        if (!index && (!alpha || length == 1 || length == 4)) return FALSE;
        if (!*tag) return TRUE;
        index++;
        length = 0;
        alpha = TRUE;
    }
}

static const WCHAR *find_unicode_extension(const WCHAR *tag)
{
    for (; *tag; tag++)
        if (tag[0] == '-' && (tag[1] | 0x20) == 'u' && tag[2] == '-') return tag;
    return NULL;
}

static const struct numeral_system *extension_numerals(const WCHAR *extension)
{
    WCHAR name[9];
    UINT32 i;

    for (; *extension; extension++)
    {
        if (extension[0] != '-' || (extension[1] | 0x20) != 'n' || (extension[2] | 0x20) != 'u' || extension[3] != '-')
            continue;
        extension += 4;
        for (i = 0; i < ARRAYSIZE(name) - 1 && extension[i] && extension[i] != '-'; i++) name[i] = extension[i];
        name[i] = 0;
        return numeral_system_find_name(name);
    }
    return NULL;
}

/* A language with regional variants of its own keeps the region in its resolved name. */
static BOOL language_keeps_region(const WCHAR *name)
{
    static const WCHAR languages[][4] =
    {
        L"ar", L"bn", L"de", L"en", L"es", L"fr", L"hr", L"it", L"ms", L"ne",
        L"nl", L"pt", L"ro", L"sv", L"ta", L"ti", L"tn", L"ur"
    };
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(languages); i++)
        if (!wcscmp(languages[i], name)) return TRUE;
    return FALSE;
}

static void resolve_language(const WCHAR *locale, WCHAR resolved[LOCALE_NAME_MAX_LENGTH])
{
    static const WCHAR *const chinese[][2] =
    {
        { L"zh-CN", L"zh-Hans-CN" }, { L"zh-SG", L"zh-Hans-SG" }, { L"zh-TW", L"zh-Hant-TW" },
        { L"zh-HK", L"zh-Hant-HK" }, { L"zh-MO", L"zh-Hant-MO" },
    };
    WCHAR parent[LOCALE_NAME_MAX_LENGTH], specific[LOCALE_NAME_MAX_LENGTH];
    UINT32 i;

    wcscpy(resolved, locale);
    for (i = 0; i < ARRAYSIZE(chinese); i++)
    {
        if (wcscmp(locale, chinese[i][0])) continue;
        wcscpy(resolved, chinese[i][1]);
        return;
    }
    if (!GetLocaleInfoEx(locale, LOCALE_SPARENT, parent, ARRAYSIZE(parent)) || !parent[0]) return;
    if (language_keeps_region(parent)) return;
    if (!ResolveLocaleName(parent, specific, ARRAYSIZE(specific)) || wcscmp(specific, locale)) return;
    wcscpy(resolved, parent);
}

static BOOL language_list_resolve(struct language_list *list, const WCHAR *tag)
{
    const WCHAR *extension = find_unicode_extension(tag);
    WCHAR base[LOCALE_NAME_MAX_LENGTH];
    DWORD constructed = 0;
    SIZE_T length = extension ? (SIZE_T)(extension - tag) : wcslen(tag);

    if (length >= ARRAYSIZE(base)) return FALSE;
    memcpy(base, tag, length * sizeof(WCHAR));
    base[length] = 0;
    if (!IsValidLocaleName(base) || !GetLocaleInfoEx(base, LOCALE_SNAME, list->locale, ARRAYSIZE(list->locale)))
        return FALSE;
    GetLocaleInfoEx(base, LOCALE_ICONSTRUCTEDLOCALE | LOCALE_RETURN_NUMBER, (WCHAR *)&constructed,
                    sizeof(constructed) / sizeof(WCHAR));
    if (constructed) return FALSE;

    resolve_language(list->locale, list->resolved);
    list->numerals = extension ? extension_numerals(extension) : NULL;
    if (!list->numerals) list->numerals = numeral_system_default(list->locale);
    if (extension && wcslen(list->resolved) + wcslen(extension) < ARRAYSIZE(list->resolved))
        wcscat(list->resolved, extension);
    return TRUE;
}

static void language_list_resolve_any(struct language_list *list)
{
    WCHAR locale[LOCALE_NAME_MAX_LENGTH];
    UINT32 i;

    for (i = 0; i < list->count; i++)
        if (language_list_resolve(list, WindowsGetStringRawBuffer(list->tags[i], NULL))) return;
    if (GetUserDefaultLocaleName(locale, ARRAYSIZE(locale)) && language_list_resolve(list, locale)) return;
    if (language_list_resolve(list, L"en-US")) return;
    wcscpy(list->locale, L"en-US");
    wcscpy(list->resolved, L"en-US");
    list->numerals = numeral_system_latin();
}

static HRESULT language_list_add(struct language_list **list, HSTRING tag)
{
    struct language_list *grown;
    const WCHAR *text;
    UINT32 length;
    HRESULT hr;

    if (!hstring_to_string(tag, &text, &length) || !language_tag_is_valid(text)) return E_INVALIDARG;
    if (!(grown = realloc(*list, offsetof(struct language_list, tags[(*list)->count + 1])))) return E_OUTOFMEMORY;
    *list = grown;
    if (FAILED(hr = WindowsDuplicateString(tag, &grown->tags[grown->count]))) return hr;
    grown->count++;
    return S_OK;
}

static HRESULT language_list_collect(struct language_list **list, IIterable_HSTRING *languages)
{
    IIterator_HSTRING *iterator;
    boolean current;
    HSTRING tag;
    HRESULT hr;

    if (FAILED(hr = IIterable_HSTRING_First(languages, &iterator))) return hr;
    hr = IIterator_HSTRING_get_HasCurrent(iterator, &current);
    while (SUCCEEDED(hr) && current)
    {
        if (FAILED(hr = IIterator_HSTRING_get_Current(iterator, &tag))) break;
        hr = language_list_add(list, tag);
        WindowsDeleteString(tag);
        if (SUCCEEDED(hr)) hr = IIterator_HSTRING_MoveNext(iterator, &current);
    }
    IIterator_HSTRING_Release(iterator);
    return hr;
}

HRESULT language_list_create(IIterable_HSTRING *languages, struct language_list **out)
{
    struct language_list *list;
    HRESULT hr;

    *out = NULL;
    if (!languages) return E_POINTER;
    if (!(list = calloc(1, sizeof(*list)))) return E_OUTOFMEMORY;
    list->ref = 1;

    hr = language_list_collect(&list, languages);
    if (SUCCEEDED(hr) && !list->count) hr = E_INVALIDARG;
    if (FAILED(hr))
    {
        language_list_release(list);
        return hr;
    }
    language_list_resolve_any(list);
    *out = list;
    return S_OK;
}

HRESULT language_list_create_default(struct language_list **out)
{
    WCHAR locale[LOCALE_NAME_MAX_LENGTH];
    struct language_list *list;
    HSTRING tag;
    HRESULT hr;

    *out = NULL;
    if (!GetUserDefaultLocaleName(locale, ARRAYSIZE(locale))) wcscpy(locale, L"en-US");
    if (!(list = calloc(1, sizeof(*list)))) return E_OUTOFMEMORY;
    list->ref = 1;

    if (SUCCEEDED(hr = string_to_hstring(locale, &tag)))
    {
        hr = language_list_add(&list, tag);
        WindowsDeleteString(tag);
    }
    if (FAILED(hr))
    {
        language_list_release(list);
        return hr;
    }
    language_list_resolve_any(list);
    *out = list;
    return S_OK;
}

struct language_list *language_list_addref(struct language_list *list)
{
    LONG ref = InterlockedIncrement(&list->ref);

    assert(ref > 1);
    return list;
}

void language_list_release(struct language_list *list)
{
    LONG ref = InterlockedDecrement(&list->ref);
    UINT32 i;

    assert(ref >= 0);
    if (ref) return;
    for (i = 0; i < list->count; i++) WindowsDeleteString(list->tags[i]);
    free(list);
}

HRESULT hstring_vector_create_copy(const HSTRING *values, UINT32 count, IVectorView_HSTRING **out)
{
    HSTRING *copies;
    HRESULT hr = S_OK;
    UINT32 i;

    assert(count != 0);
    *out = NULL;
    if (!(copies = calloc(count, sizeof(*copies)))) return E_OUTOFMEMORY;
    for (i = 0; SUCCEEDED(hr) && i < count; i++) hr = WindowsDuplicateString(values[i], &copies[i]);
    if (SUCCEEDED(hr)) hr = hstring_vector_create(copies, count, out);
    if (FAILED(hr)) for (i = 0; i < count; i++) WindowsDeleteString(copies[i]);
    free(copies);
    return hr;
}

HRESULT language_list_get_view(const struct language_list *list, IVectorView_HSTRING **out)
{
    return hstring_vector_create_copy(list->tags, list->count, out);
}

BOOL geographic_region_is_valid(HSTRING region)
{
    UINT32 length, letters = 0, digits = 0, i;
    const WCHAR *text;

    if (!hstring_to_string(region, &text, &length)) return FALSE;
    for (i = 0; i < length; i++)
    {
        if (text[i] >= 'A' && text[i] <= 'Z') letters++;
        else if (text[i] >= '0' && text[i] <= '9') digits++;
    }
    return (letters == length && (length == 2 || length == 3)) || (digits == length && length == 3);
}

HRESULT get_default_region(HSTRING *region)
{
    WCHAR name[8];

    if (!GetUserDefaultGeoName(name, ARRAYSIZE(name)) || !name[0]) wcscpy(name, L"ZZ");
    return string_to_hstring(name, region);
}
