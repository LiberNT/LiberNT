/*
 * PROJECT:     LiberNT Windows.Globalization
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Decimal, percent and permille formatters and the numeral system translator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "globalization.h"
#include <math.h>
#include <float.h>
#include <stdio.h>

WINE_DEFAULT_DEBUG_CHANNEL(locale);

/* TODO: CurrencyFormatter */

#define SYMBOL_INFINITY 0x221e
#define SYMBOL_PERMILLE 0x2030
#define MAX_GROUPS      8

enum formatter_kind
{
    FORMATTER_DECIMAL,
    FORMATTER_PERCENT,
    FORMATTER_PERMILLE,
};

struct locale_numbers
{
    WCHAR decimal[8];
    WCHAR group[8];
    WCHAR negative[8];
    WCHAR nan[32];
    UINT32 sizes[MAX_GROUPS];
    UINT32 size_count;
    BOOL repeat_last;
    DWORD negative_order;
    DWORD percent_order;
    DWORD negative_percent_order;
};

struct number_formatter
{
    INumberFormatterOptions INumberFormatterOptions_iface;
    INumberFormatter INumberFormatter_iface;
    INumberFormatter2 INumberFormatter2_iface;
    INumberParser INumberParser_iface;
    ISignificantDigitsOption ISignificantDigitsOption_iface;
    INumberRounderOption INumberRounderOption_iface;
    ISignedZeroOption ISignedZeroOption_iface;
    LONG ref;
    enum formatter_kind kind;
    struct language_list *languages;
    const struct numeral_system *numerals;
    HSTRING region;
    INT32 integer_digits;
    INT32 fraction_digits;
    INT32 significant_digits;
    boolean grouped;
    boolean always_point;
    boolean signed_zero;
    SRWLOCK lock;
    INumberRounder *rounder;
    struct locale_numbers info;
};

struct decimal_number
{
    BOOL negative;
    INT32 exponent;
    UINT32 count;
    char digits[24];
};

static const WCHAR *const formatter_names[] =
{
    RuntimeClass_Windows_Globalization_NumberFormatting_DecimalFormatter,
    RuntimeClass_Windows_Globalization_NumberFormatting_PercentFormatter,
    RuntimeClass_Windows_Globalization_NumberFormatting_PermilleFormatter,
};

static DWORD locale_number(const WCHAR *locale, LCTYPE type, DWORD fallback)
{
    DWORD value;

    if (!GetLocaleInfoEx(locale, type | LOCALE_RETURN_NUMBER, (WCHAR *)&value, sizeof(value) / sizeof(WCHAR)))
        return fallback;
    return value;
}

static void locale_string(const WCHAR *locale, LCTYPE type, const WCHAR *fallback, WCHAR *out, UINT32 size)
{
    if (!GetLocaleInfoEx(locale, type, out, size) || !out[0])
    {
        assert(wcslen(fallback) < size);
        wcscpy(out, fallback);
    }
}

static void locale_numbers_init(struct locale_numbers *info, const WCHAR *locale)
{
    WCHAR grouping[32];
    const WCHAR *p;

    memset(info, 0, sizeof(*info));
    locale_string(locale, LOCALE_SDECIMAL, L".", info->decimal, ARRAYSIZE(info->decimal));
    locale_string(locale, LOCALE_STHOUSAND, L",", info->group, ARRAYSIZE(info->group));
    locale_string(locale, LOCALE_SNEGATIVESIGN, L"-", info->negative, ARRAYSIZE(info->negative));
    locale_string(locale, LOCALE_SNAN, L"NaN", info->nan, ARRAYSIZE(info->nan));
    locale_string(locale, LOCALE_SGROUPING, L"3;0", grouping, ARRAYSIZE(grouping));
    info->negative_order = locale_number(locale, LOCALE_INEGNUMBER, 1);
    info->percent_order = locale_number(locale, LOCALE_IPOSITIVEPERCENT, 1);
    info->negative_percent_order = locale_number(locale, LOCALE_INEGATIVEPERCENT, 1);

    for (p = grouping; *p; p++)
    {
        if (*p == '0') info->repeat_last = TRUE;
        else if (*p > '0' && *p <= '9' && info->size_count < MAX_GROUPS) info->sizes[info->size_count++] = *p - '0';
    }
}

static UINT32 group_size(const struct locale_numbers *info, UINT32 index)
{
    if (index < info->size_count) return info->sizes[index];
    return info->repeat_last && info->size_count ? info->sizes[info->size_count - 1] : 0;
}

/* The shortest of 15 digits that reads back as the same value, or 17 digits. */
static void decimal_from_double(struct decimal_number *number, double value)
{
    static const int precisions[] = { 14, 16 };
    char text[40];
    UINT32 i, pass;

    memset(number, 0, sizeof(*number));
    number->negative = _copysign(1.0, value) < 0.0;
    value = fabs(value);
    if (value == 0.0) return;

    for (pass = 0; pass < ARRAYSIZE(precisions); pass++)
    {
        _snprintf(text, sizeof(text) - 1, "%.*e", precisions[pass], value);
        text[sizeof(text) - 1] = 0;
        if (strtod(text, NULL) == value) break;
    }

    for (i = 0; text[i] && text[i] != 'e'; i++)
    {
        if (text[i] < '0' || text[i] > '9') continue;
        assert(number->count < sizeof(number->digits));
        number->digits[number->count++] = text[i];
    }
    number->exponent = text[i] ? atoi(text + i + 1) + 1 : 1;
    while (number->count && number->digits[number->count - 1] == '0') number->count--;
    assert(number->count != 0);
}

static void decimal_from_integer(struct decimal_number *number, UINT64 value, BOOL negative)
{
    UINT32 i;
    char ch;

    memset(number, 0, sizeof(*number));
    number->negative = negative;
    for (; value; value /= 10) number->digits[number->count++] = (char)('0' + value % 10);
    assert(number->count <= sizeof(number->digits));
    number->exponent = number->count;
    for (i = 0; i < number->count / 2; i++)
    {
        ch = number->digits[i];
        number->digits[i] = number->digits[number->count - 1 - i];
        number->digits[number->count - 1 - i] = ch;
    }
    while (number->count && number->digits[number->count - 1] == '0') number->count--;
}

static char decimal_digit(const struct decimal_number *number, INT32 position)
{
    if (position < 0 || (UINT32)position >= number->count) return '0';
    return number->digits[position];
}

static void append_body(const struct number_formatter *impl, const struct decimal_number *number,
                        struct string_buffer *out)
{
    INT32 integers, fractions, significant, i, remaining, size;
    const struct locale_numbers *info = &impl->info;
    UINT32 group, boundary;

    integers = number->count ? max(number->exponent, 0) : 0;
    fractions = number->count ? max((INT32)number->count - number->exponent, 0) : 0;
    significant = number->count ? max((INT32)number->count, number->exponent) : 1;
    if (impl->significant_digits > significant) fractions = max(fractions, 0) + impl->significant_digits - significant;
    fractions = max(fractions, impl->fraction_digits);
    integers = max(integers, impl->integer_digits);
    if (!integers && !fractions) integers = 1;

    for (i = 0; i < integers; i++)
    {
        buffer_append_char(out, (WCHAR)decimal_digit(number, number->exponent - integers + i));
        remaining = integers - i - 1;
        if (!impl->grouped || !remaining) continue;
        for (group = 0, boundary = 0; (size = group_size(info, group)) && boundary < (UINT32)remaining; group++)
            boundary += size;
        if (boundary == (UINT32)remaining) buffer_append_string(out, info->group);
    }

    if (fractions || impl->always_point) buffer_append_string(out, info->decimal);
    for (i = 0; i < fractions; i++)
        buffer_append_char(out, (WCHAR)decimal_digit(number, (number->count ? number->exponent : 0) + i));
}

static const WCHAR *number_pattern(const struct locale_numbers *info, BOOL negative)
{
    static const WCHAR *const patterns[] = { L"(n)", L"-n", L"- n", L"n-", L"n -" };

    if (!negative) return L"n";
    return patterns[info->negative_order < ARRAYSIZE(patterns) ? info->negative_order : 1];
}

static const WCHAR *percent_pattern(const struct locale_numbers *info, BOOL negative)
{
    static const WCHAR *const positives[] = { L"n %", L"n%", L"%n", L"% n" };
    static const WCHAR *const negatives[] =
    {
        L"-n %", L"-n%", L"-%n", L"%-n", L"%n-", L"n-%", L"n%-", L"-% n", L"n %-", L"% n-", L"% -n", L"n- %"
    };

    if (negative) return negatives[info->negative_percent_order < ARRAYSIZE(negatives) ? info->negative_percent_order : 1];
    return positives[info->percent_order < ARRAYSIZE(positives) ? info->percent_order : 1];
}

static const WCHAR *formatter_pattern(const struct number_formatter *impl, BOOL negative)
{
    return impl->kind == FORMATTER_DECIMAL ? number_pattern(&impl->info, negative) : percent_pattern(&impl->info, negative);
}

/* The character that Arabic digits turn into their own decimal separator. Any other one, such as the slash of Persian, stays. */
static WCHAR decimal_point(const struct locale_numbers *info)
{
    return info->decimal[0] == ',' ? ',' : '.';
}

static HRESULT format_decimal(const struct number_formatter *impl, struct decimal_number *number, HSTRING *result)
{
    struct string_buffer plain = {0}, out = {0};
    const struct numeral_system *numerals = impl->numerals;
    const WCHAR *p;

    if (number->count && impl->kind != FORMATTER_DECIMAL) number->exponent += impl->kind == FORMATTER_PERCENT ? 2 : 3;
    if (!number->count && !impl->signed_zero) number->negative = FALSE;

    for (p = formatter_pattern(impl, number->negative); *p; p++)
    {
        if (*p == 'n') append_body(impl, number, &plain);
        else if (*p == '-') buffer_append_string(&plain, impl->info.negative);
        else if (*p == '%') buffer_append_char(&plain, impl->kind == FORMATTER_PERCENT ? '%' : SYMBOL_PERMILLE);
        else if (*p == ' ' && impl->kind != FORMATTER_DECIMAL) buffer_append_char(&plain, 0x00a0);
        else buffer_append_char(&plain, *p);
    }

    if (SUCCEEDED(plain.hr)) numeral_system_translate(numerals, plain.text, plain.length, decimal_point(&impl->info), &out);
    if (FAILED(plain.hr)) out.hr = plain.hr;
    free(plain.text);
    return buffer_to_hstring(&out, result);
}

static INumberRounder *get_rounder(struct number_formatter *impl)
{
    INumberRounder *rounder;

    AcquireSRWLockShared(&impl->lock);
    if ((rounder = impl->rounder)) INumberRounder_AddRef(rounder);
    ReleaseSRWLockShared(&impl->lock);
    return rounder;
}

static HRESULT format_double(struct number_formatter *impl, double value, HSTRING *result)
{
    struct decimal_number number;
    INumberRounder *rounder;
    HRESULT hr;

    *result = NULL;
    if ((rounder = get_rounder(impl)))
    {
        hr = INumberRounder_RoundDouble(rounder, value, &value);
        INumberRounder_Release(rounder);
        if (FAILED(hr)) return hr;
    }

    if (_isnan(value)) return string_to_hstring(impl->info.nan, result);
    if (!_finite(value)) return string_to_hstring(value < 0 ? L"-\x221e" : L"\x221e", result);

    decimal_from_double(&number, value);
    return format_decimal(impl, &number, result);
}

static HRESULT format_int(struct number_formatter *impl, INT64 value, HSTRING *result)
{
    struct decimal_number number;
    INumberRounder *rounder;
    HRESULT hr;

    *result = NULL;
    if ((rounder = get_rounder(impl)))
    {
        hr = INumberRounder_RoundInt64(rounder, value, &value);
        INumberRounder_Release(rounder);
        if (FAILED(hr)) return hr;
    }
    decimal_from_integer(&number, value < 0 ? 0 - (UINT64)value : (UINT64)value, value < 0);
    return format_decimal(impl, &number, result);
}

static HRESULT format_uint(struct number_formatter *impl, UINT64 value, HSTRING *result)
{
    struct decimal_number number;
    INumberRounder *rounder;
    HRESULT hr;

    *result = NULL;
    if ((rounder = get_rounder(impl)))
    {
        hr = INumberRounder_RoundUInt64(rounder, value, &value);
        INumberRounder_Release(rounder);
        if (FAILED(hr)) return hr;
    }
    decimal_from_integer(&number, value, FALSE);
    return format_decimal(impl, &number, result);
}

static BOOL match_prefix(const WCHAR **text, const WCHAR *end, const WCHAR *prefix)
{
    SIZE_T length = wcslen(prefix);

    if (!length || (SIZE_T)(end - *text) < length || wcsncmp(*text, prefix, length)) return FALSE;
    *text += length;
    return TRUE;
}

static BOOL match_suffix(const WCHAR *text, const WCHAR **end, const WCHAR *suffix)
{
    SIZE_T length = wcslen(suffix);

    if (!length || (SIZE_T)(*end - text) < length || wcsncmp(*end - length, suffix, length)) return FALSE;
    *end -= length;
    return TRUE;
}

static const WCHAR *pattern_token(const struct number_formatter *impl, WCHAR ch, WCHAR storage[2])
{
    if (ch == '-') return impl->info.negative;
    if (ch == '%') storage[0] = impl->kind == FORMATTER_PERCENT ? '%' : SYMBOL_PERMILLE;
    else if (ch == ' ' && impl->kind != FORMATTER_DECIMAL) storage[0] = 0x00a0;
    else storage[0] = ch;
    storage[1] = 0;
    return storage;
}

static BOOL match_pattern(const struct number_formatter *impl, const WCHAR *pattern, const WCHAR **text, const WCHAR **end)
{
    const WCHAR *start = *text, *stop = *end, *middle = wcschr(pattern, 'n'), *p;
    WCHAR storage[2];

    assert(middle != NULL);
    for (p = pattern; p < middle; p++)
        if (!match_prefix(&start, stop, pattern_token(impl, *p, storage))) return FALSE;
    for (p = pattern + wcslen(pattern) - 1; p > middle; p--)
        if (!match_suffix(start, &stop, pattern_token(impl, *p, storage))) return FALSE;
    *text = start;
    *end = stop;
    return TRUE;
}

static BOOL groups_are_valid(const struct locale_numbers *info, const UINT32 *groups, UINT32 count)
{
    UINT32 i, size;

    for (i = 0; i < count; i++)
    {
        size = group_size(info, i);
        if (i + 1 < count ? groups[count - 1 - i] != size : (size && groups[0] > size)) return FALSE;
    }
    return TRUE;
}

/* Reads a locale number into plain ASCII digits with an optional '.'. */
static BOOL parse_body(const struct locale_numbers *info, const WCHAR *text, const WCHAR *end, char *out, UINT32 *fraction_start)
{
    UINT32 groups[64] = {0}, count = 1, digits = 0;
    BOOL separators = FALSE;

    for (;;)
    {
        if (text < end && *text >= '0' && *text <= '9')
        {
            *out++ = (char)*text++;
            groups[count - 1]++;
            digits++;
        }
        else if (digits && match_prefix(&text, end, info->group))
        {
            if (text == end) break;
            if (count == ARRAYSIZE(groups)) return FALSE;
            separators = TRUE;
            count++;
        }
        else break;
    }
    if (separators && !groups_are_valid(info, groups, count)) return FALSE;

    *fraction_start = digits;
    if (match_prefix(&text, end, info->decimal))
    {
        *out++ = '.';
        for (; text < end && *text >= '0' && *text <= '9'; digits++) *out++ = (char)*text++;
    }
    *out = 0;
    return text == end && digits;
}

struct parsed_number
{
    BOOL negative;
    BOOL infinite;
    BOOL nan;
    UINT32 integers;
    char *text;
};

static HRESULT parse_number(const struct number_formatter *impl, HSTRING string, struct parsed_number *number)
{
    struct string_buffer plain = {0};
    const WCHAR *raw, *text, *end;
    UINT32 length;
    BOOL valid;

    memset(number, 0, sizeof(*number));
    if (!hstring_to_string(string, &raw, &length) || !length) return S_FALSE;
    if (!wcscmp(raw, impl->info.nan))
    {
        number->nan = TRUE;
        return S_OK;
    }

    numeral_system_normalize(raw, length, decimal_point(&impl->info), &plain);
    if (SUCCEEDED(plain.hr) && !(number->text = malloc(plain.length + 2))) plain.hr = E_OUTOFMEMORY;
    if (FAILED(plain.hr))
    {
        free(plain.text);
        return plain.hr;
    }

    text = plain.text;
    end = plain.text + plain.length;
    if (length == 1 && *raw == SYMBOL_INFINITY)
    {
        number->infinite = TRUE;
        free(plain.text);
        return S_OK;
    }
    if (!(number->negative = match_pattern(impl, formatter_pattern(impl, TRUE), &text, &end)))
        valid = match_pattern(impl, formatter_pattern(impl, FALSE), &text, &end);
    else valid = TRUE;

    if (valid && end - text == 1 && *text == SYMBOL_INFINITY) number->infinite = TRUE;
    else if (valid) valid = parse_body(&impl->info, text, end, number->text, &number->integers);

    free(plain.text);
    if (valid) return S_OK;
    free(number->text);
    number->text = NULL;
    return S_FALSE;
}

static BOOL parsed_to_integer(const struct number_formatter *impl, const struct parsed_number *number, UINT64 *value)
{
    UINT32 shift = impl->kind == FORMATTER_DECIMAL ? 0 : impl->kind == FORMATTER_PERCENT ? 2 : 3;
    UINT32 integers = number->integers, i;
    const char *p;

    *value = 0;
    if (number->nan || number->infinite) return FALSE;
    for (p = number->text + integers; *p; p++)
        if (*p != '.' && *p != '0') return FALSE;
    for (i = integers > shift ? integers - shift : 0; i < integers; i++)
        if (number->text[i] != '0') return FALSE;
    for (i = 0; i + shift < integers; i++)
    {
        if (*value > (~(UINT64)0 - (number->text[i] - '0')) / 10) return FALSE;
        *value = *value * 10 + (number->text[i] - '0');
    }
    return TRUE;
}

static HRESULT property_statics(IPropertyValueStatics **statics)
{
    static const WCHAR name[] = L"Windows.Foundation.PropertyValue";
    HSTRING_HEADER header;
    HSTRING string;
    HRESULT hr;

    if (FAILED(hr = WindowsCreateStringReference(name, ARRAYSIZE(name) - 1, &header, &string))) return hr;
    return RoGetActivationFactory(string, &IID_IPropertyValueStatics, (void **)statics);
}

static HRESULT property_to_reference(IInspectable *property, REFIID iid, void **out)
{
    HRESULT hr = IInspectable_QueryInterface(property, iid, out);

    IInspectable_Release(property);
    return hr;
}

static inline struct number_formatter *impl_from_INumberFormatterOptions(INumberFormatterOptions *iface)
{
    return CONTAINING_RECORD(iface, struct number_formatter, INumberFormatterOptions_iface);
}

static HRESULT WINAPI options_QueryInterface(INumberFormatterOptions *iface, REFIID iid, void **out)
{
    struct number_formatter *impl = impl_from_INumberFormatterOptions(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_INumberFormatterOptions))
        *out = &impl->INumberFormatterOptions_iface;
    else if (IsEqualGUID(iid, &IID_INumberFormatter)) *out = &impl->INumberFormatter_iface;
    else if (IsEqualGUID(iid, &IID_INumberFormatter2)) *out = &impl->INumberFormatter2_iface;
    else if (IsEqualGUID(iid, &IID_INumberParser)) *out = &impl->INumberParser_iface;
    else if (IsEqualGUID(iid, &IID_ISignificantDigitsOption)) *out = &impl->ISignificantDigitsOption_iface;
    else if (IsEqualGUID(iid, &IID_INumberRounderOption)) *out = &impl->INumberRounderOption_iface;
    else if (IsEqualGUID(iid, &IID_ISignedZeroOption)) *out = &impl->ISignedZeroOption_iface;
    else
    {
        FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&impl->ref);
    return S_OK;
}

static ULONG WINAPI options_AddRef(INumberFormatterOptions *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_INumberFormatterOptions(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI options_Release(INumberFormatterOptions *iface)
{
    struct number_formatter *impl = impl_from_INumberFormatterOptions(iface);
    LONG ref = InterlockedDecrement(&impl->ref);

    assert(ref >= 0);
    if (!ref)
    {
        if (impl->rounder) INumberRounder_Release(impl->rounder);
        language_list_release(impl->languages);
        WindowsDeleteString(impl->region);
        free(impl);
    }
    return ref;
}

DEFINE_INSPECTABLE_INFO(options, INumberFormatterOptions, formatter_names[impl_from_INumberFormatterOptions(iface)->kind])

static HRESULT WINAPI options_get_Languages(INumberFormatterOptions *iface, IVectorView_HSTRING **value)
{
    return language_list_get_view(impl_from_INumberFormatterOptions(iface)->languages, value);
}

static HRESULT WINAPI options_get_GeographicRegion(INumberFormatterOptions *iface, HSTRING *value)
{
    return WindowsDuplicateString(impl_from_INumberFormatterOptions(iface)->region, value);
}

static HRESULT WINAPI options_get_IntegerDigits(INumberFormatterOptions *iface, INT32 *value)
{
    *value = impl_from_INumberFormatterOptions(iface)->integer_digits;
    return S_OK;
}

static HRESULT WINAPI options_put_IntegerDigits(INumberFormatterOptions *iface, INT32 value)
{
    if (value < 0) return E_INVALIDARG;
    impl_from_INumberFormatterOptions(iface)->integer_digits = value;
    return S_OK;
}

static HRESULT WINAPI options_get_FractionDigits(INumberFormatterOptions *iface, INT32 *value)
{
    *value = impl_from_INumberFormatterOptions(iface)->fraction_digits;
    return S_OK;
}

static HRESULT WINAPI options_put_FractionDigits(INumberFormatterOptions *iface, INT32 value)
{
    if (value < 0) return E_INVALIDARG;
    impl_from_INumberFormatterOptions(iface)->fraction_digits = value;
    return S_OK;
}

static HRESULT WINAPI options_get_IsGrouped(INumberFormatterOptions *iface, boolean *value)
{
    *value = impl_from_INumberFormatterOptions(iface)->grouped;
    return S_OK;
}

static HRESULT WINAPI options_put_IsGrouped(INumberFormatterOptions *iface, boolean value)
{
    impl_from_INumberFormatterOptions(iface)->grouped = !!value;
    return S_OK;
}

static HRESULT WINAPI options_get_IsDecimalPointAlwaysDisplayed(INumberFormatterOptions *iface, boolean *value)
{
    *value = impl_from_INumberFormatterOptions(iface)->always_point;
    return S_OK;
}

static HRESULT WINAPI options_put_IsDecimalPointAlwaysDisplayed(INumberFormatterOptions *iface, boolean value)
{
    impl_from_INumberFormatterOptions(iface)->always_point = !!value;
    return S_OK;
}

static HRESULT WINAPI options_get_NumeralSystem(INumberFormatterOptions *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_INumberFormatterOptions(iface)->numerals->name, value);
}

static HRESULT WINAPI options_put_NumeralSystem(INumberFormatterOptions *iface, HSTRING value)
{
    const struct numeral_system *numerals = numeral_system_find(value);

    if (!numerals) return E_INVALIDARG;
    impl_from_INumberFormatterOptions(iface)->numerals = numerals;
    return S_OK;
}

static HRESULT WINAPI options_get_ResolvedLanguage(INumberFormatterOptions *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_INumberFormatterOptions(iface)->languages->resolved, value);
}

static HRESULT WINAPI options_get_ResolvedGeographicRegion(INumberFormatterOptions *iface, HSTRING *value)
{
    return string_to_hstring(L"ZZ", value);
}

static const struct INumberFormatterOptionsVtbl options_vtbl =
{
    options_QueryInterface, options_AddRef, options_Release,
    options_GetIids, options_GetRuntimeClassName, options_GetTrustLevel,
    options_get_Languages, options_get_GeographicRegion,
    options_get_IntegerDigits, options_put_IntegerDigits,
    options_get_FractionDigits, options_put_FractionDigits,
    options_get_IsGrouped, options_put_IsGrouped,
    options_get_IsDecimalPointAlwaysDisplayed, options_put_IsDecimalPointAlwaysDisplayed,
    options_get_NumeralSystem, options_put_NumeralSystem,
    options_get_ResolvedLanguage, options_get_ResolvedGeographicRegion,
};

DEFINE_IINSPECTABLE(formatter, INumberFormatter, struct number_formatter, INumberFormatterOptions_iface)

static HRESULT WINAPI formatter_FormatInt(INumberFormatter *iface, INT64 value, HSTRING *result)
{
    return format_int(impl_from_INumberFormatter(iface), value, result);
}

static HRESULT WINAPI formatter_FormatUInt(INumberFormatter *iface, UINT64 value, HSTRING *result)
{
    return format_uint(impl_from_INumberFormatter(iface), value, result);
}

static HRESULT WINAPI formatter_FormatDouble(INumberFormatter *iface, DOUBLE value, HSTRING *result)
{
    return format_double(impl_from_INumberFormatter(iface), value, result);
}

static const struct INumberFormatterVtbl formatter_vtbl =
{
    formatter_QueryInterface, formatter_AddRef, formatter_Release,
    formatter_GetIids, formatter_GetRuntimeClassName, formatter_GetTrustLevel,
    formatter_FormatInt, formatter_FormatUInt, formatter_FormatDouble,
};

DEFINE_IINSPECTABLE(formatter2, INumberFormatter2, struct number_formatter, INumberFormatterOptions_iface)

static HRESULT WINAPI formatter2_FormatInt(INumberFormatter2 *iface, INT64 value, HSTRING *result)
{
    return format_int(impl_from_INumberFormatter2(iface), value, result);
}

static HRESULT WINAPI formatter2_FormatUInt(INumberFormatter2 *iface, UINT64 value, HSTRING *result)
{
    return format_uint(impl_from_INumberFormatter2(iface), value, result);
}

static HRESULT WINAPI formatter2_FormatDouble(INumberFormatter2 *iface, DOUBLE value, HSTRING *result)
{
    return format_double(impl_from_INumberFormatter2(iface), value, result);
}

static const struct INumberFormatter2Vtbl formatter2_vtbl =
{
    formatter2_QueryInterface, formatter2_AddRef, formatter2_Release,
    formatter2_GetIids, formatter2_GetRuntimeClassName, formatter2_GetTrustLevel,
    formatter2_FormatInt, formatter2_FormatUInt, formatter2_FormatDouble,
};

DEFINE_IINSPECTABLE(parser, INumberParser, struct number_formatter, INumberFormatterOptions_iface)

static HRESULT WINAPI parser_ParseInt(INumberParser *iface, HSTRING text, IReference_INT64 **result)
{
    struct number_formatter *impl = impl_from_INumberParser(iface);
    IPropertyValueStatics *statics;
    struct parsed_number number;
    IInspectable *property;
    UINT64 value;
    HRESULT hr;
    BOOL valid;

    *result = NULL;
    if ((hr = parse_number(impl, text, &number)) != S_OK) return FAILED(hr) ? hr : S_OK;
    valid = parsed_to_integer(impl, &number, &value) && value <= (UINT64)MAXINT64 + (number.negative ? 1 : 0);
    free(number.text);
    if (!valid) return S_OK;

    if (FAILED(hr = property_statics(&statics))) return hr;
    hr = IPropertyValueStatics_CreateInt64(statics, (INT64)(number.negative ? 0 - value : value), &property);
    IPropertyValueStatics_Release(statics);
    if (FAILED(hr)) return hr;
    return property_to_reference(property, &IID_IReference_INT64, (void **)result);
}

static HRESULT WINAPI parser_ParseUInt(INumberParser *iface, HSTRING text, IReference_UINT64 **result)
{
    struct number_formatter *impl = impl_from_INumberParser(iface);
    IPropertyValueStatics *statics;
    struct parsed_number number;
    IInspectable *property;
    UINT64 value;
    HRESULT hr;
    BOOL valid;

    *result = NULL;
    if ((hr = parse_number(impl, text, &number)) != S_OK) return FAILED(hr) ? hr : S_OK;
    valid = !number.negative && parsed_to_integer(impl, &number, &value);
    free(number.text);
    if (!valid) return S_OK;

    if (FAILED(hr = property_statics(&statics))) return hr;
    hr = IPropertyValueStatics_CreateUInt64(statics, value, &property);
    IPropertyValueStatics_Release(statics);
    if (FAILED(hr)) return hr;
    return property_to_reference(property, &IID_IReference_UINT64, (void **)result);
}

static HRESULT WINAPI parser_ParseDouble(INumberParser *iface, HSTRING text, IReference_DOUBLE **result)
{
    struct number_formatter *impl = impl_from_INumberParser(iface);
    IPropertyValueStatics *statics;
    struct parsed_number number;
    IInspectable *property;
    double value;
    HRESULT hr;

    *result = NULL;
    if ((hr = parse_number(impl, text, &number)) != S_OK) return FAILED(hr) ? hr : S_OK;
    if (number.nan) value = NAN;
    else if (number.infinite) value = INFINITY;
    else value = strtod(number.text, NULL);
    free(number.text);
    if (impl->kind == FORMATTER_PERCENT) value /= 100;
    else if (impl->kind == FORMATTER_PERMILLE) value /= 1000;
    if (number.negative) value = -value;

    if (FAILED(hr = property_statics(&statics))) return hr;
    hr = IPropertyValueStatics_CreateDouble(statics, value, &property);
    IPropertyValueStatics_Release(statics);
    if (FAILED(hr)) return hr;
    return property_to_reference(property, &IID_IReference_DOUBLE, (void **)result);
}

static const struct INumberParserVtbl parser_vtbl =
{
    parser_QueryInterface, parser_AddRef, parser_Release,
    parser_GetIids, parser_GetRuntimeClassName, parser_GetTrustLevel,
    parser_ParseInt, parser_ParseUInt, parser_ParseDouble,
};

DEFINE_IINSPECTABLE(significant, ISignificantDigitsOption, struct number_formatter, INumberFormatterOptions_iface)

static HRESULT WINAPI significant_get_SignificantDigits(ISignificantDigitsOption *iface, INT32 *value)
{
    *value = impl_from_ISignificantDigitsOption(iface)->significant_digits;
    return S_OK;
}

static HRESULT WINAPI significant_put_SignificantDigits(ISignificantDigitsOption *iface, INT32 value)
{
    if (value < 0) return E_INVALIDARG;
    impl_from_ISignificantDigitsOption(iface)->significant_digits = value;
    return S_OK;
}

static const struct ISignificantDigitsOptionVtbl significant_vtbl =
{
    significant_QueryInterface, significant_AddRef, significant_Release,
    significant_GetIids, significant_GetRuntimeClassName, significant_GetTrustLevel,
    significant_get_SignificantDigits, significant_put_SignificantDigits,
};

DEFINE_IINSPECTABLE(rounder_option, INumberRounderOption, struct number_formatter, INumberFormatterOptions_iface)

static HRESULT WINAPI rounder_option_get_NumberRounder(INumberRounderOption *iface, INumberRounder **value)
{
    *value = get_rounder(impl_from_INumberRounderOption(iface));
    return S_OK;
}

static HRESULT WINAPI rounder_option_put_NumberRounder(INumberRounderOption *iface, INumberRounder *value)
{
    struct number_formatter *impl = impl_from_INumberRounderOption(iface);
    INumberRounder *previous;

    if (value) INumberRounder_AddRef(value);
    AcquireSRWLockExclusive(&impl->lock);
    previous = impl->rounder;
    impl->rounder = value;
    ReleaseSRWLockExclusive(&impl->lock);
    if (previous) INumberRounder_Release(previous);
    return S_OK;
}

static const struct INumberRounderOptionVtbl rounder_option_vtbl =
{
    rounder_option_QueryInterface, rounder_option_AddRef, rounder_option_Release,
    rounder_option_GetIids, rounder_option_GetRuntimeClassName, rounder_option_GetTrustLevel,
    rounder_option_get_NumberRounder, rounder_option_put_NumberRounder,
};

DEFINE_IINSPECTABLE(signed_zero, ISignedZeroOption, struct number_formatter, INumberFormatterOptions_iface)

static HRESULT WINAPI signed_zero_get_IsZeroSigned(ISignedZeroOption *iface, boolean *value)
{
    *value = impl_from_ISignedZeroOption(iface)->signed_zero;
    return S_OK;
}

static HRESULT WINAPI signed_zero_put_IsZeroSigned(ISignedZeroOption *iface, boolean value)
{
    impl_from_ISignedZeroOption(iface)->signed_zero = !!value;
    return S_OK;
}

static const struct ISignedZeroOptionVtbl signed_zero_vtbl =
{
    signed_zero_QueryInterface, signed_zero_AddRef, signed_zero_Release,
    signed_zero_GetIids, signed_zero_GetRuntimeClassName, signed_zero_GetTrustLevel,
    signed_zero_get_IsZeroSigned, signed_zero_put_IsZeroSigned,
};

static HRESULT number_formatter_create(enum formatter_kind kind, struct language_list *languages, HSTRING region,
                                       INumberFormatter **out)
{
    struct number_formatter *impl;
    HRESULT hr;

    if (!(impl = calloc(1, sizeof(*impl)))) return E_OUTOFMEMORY;
    if (FAILED(hr = WindowsDuplicateString(region, &impl->region)))
    {
        free(impl);
        return hr;
    }
    impl->INumberFormatterOptions_iface.lpVtbl = &options_vtbl;
    impl->INumberFormatter_iface.lpVtbl = &formatter_vtbl;
    impl->INumberFormatter2_iface.lpVtbl = &formatter2_vtbl;
    impl->INumberParser_iface.lpVtbl = &parser_vtbl;
    impl->ISignificantDigitsOption_iface.lpVtbl = &significant_vtbl;
    impl->INumberRounderOption_iface.lpVtbl = &rounder_option_vtbl;
    impl->ISignedZeroOption_iface.lpVtbl = &signed_zero_vtbl;
    impl->ref = 1;
    impl->kind = kind;
    impl->languages = language_list_addref(languages);
    impl->numerals = languages->numerals;
    impl->integer_digits = 1;
    impl->fraction_digits = 2;
    InitializeSRWLock(&impl->lock);
    locale_numbers_init(&impl->info, languages->locale);
    *out = &impl->INumberFormatter_iface;
    return S_OK;
}

static HRESULT number_formatter_activate(enum formatter_kind kind, IInspectable **out)
{
    struct language_list *languages;
    HSTRING region;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = language_list_create_default(&languages))) return hr;
    if (SUCCEEDED(hr = get_default_region(&region)))
    {
        hr = number_formatter_create(kind, languages, region, (INumberFormatter **)out);
        WindowsDeleteString(region);
    }
    language_list_release(languages);
    return hr;
}

static HRESULT number_formatter_create_context(enum formatter_kind kind, IIterable_HSTRING *tags, HSTRING region,
                                               INumberFormatter **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (!tags) return E_POINTER;
    if (!geographic_region_is_valid(region)) return E_INVALIDARG;
    if (FAILED(hr = language_list_create(tags, &languages))) return hr;
    hr = number_formatter_create(kind, languages, region, out);
    language_list_release(languages);
    return hr;
}

#define DEFINE_FORMATTER_FACTORY(pfx, name, formatter_kind)                                          \
    static I##name##Factory pfx##_iface;                                                            \
    static void *pfx##_query(REFIID iid)                                                            \
    {                                                                                               \
        return IsEqualGUID(iid, &IID_I##name##Factory) ? &pfx##_iface : NULL;                       \
    }                                                                                               \
    DEFINE_STATIC_FACTORY(pfx##_activation, formatter_names[formatter_kind], pfx##_query)           \
    static HRESULT WINAPI pfx##_ActivateInstance(IActivationFactory *iface, IInspectable **out)     \
    {                                                                                               \
        return number_formatter_activate(formatter_kind, out);                                      \
    }                                                                                               \
    static const struct IActivationFactoryVtbl pfx##_activation_vtbl =                              \
    {                                                                                               \
        FACTORY_VTBL(pfx##_activation), pfx##_ActivateInstance                                      \
    };                                                                                              \
    static IActivationFactory pfx##_activation_iface = { &pfx##_activation_vtbl };                  \
    IActivationFactory *pfx##_factory = &pfx##_activation_iface;                                    \
    DEFINE_FACTORY_INTERFACE(pfx, I##name##Factory, &pfx##_activation_iface)                        \
    static HRESULT WINAPI pfx##_Create(I##name##Factory *iface, IIterable_HSTRING *languages,       \
                                       HSTRING region, INumberFormatter **out)                      \
    {                                                                                               \
        return number_formatter_create_context(formatter_kind, languages, region, out);            \
    }                                                                                               \
    static const struct I##name##FactoryVtbl pfx##_vtbl = { FACTORY_VTBL(pfx), pfx##_Create };      \
    static I##name##Factory pfx##_iface = { &pfx##_vtbl };

DEFINE_FORMATTER_FACTORY(decimal_formatter, DecimalFormatter, FORMATTER_DECIMAL)
DEFINE_FORMATTER_FACTORY(percent_formatter, PercentFormatter, FORMATTER_PERCENT)
DEFINE_FORMATTER_FACTORY(permille_formatter, PermilleFormatter, FORMATTER_PERMILLE)

struct numeral_translator
{
    INumeralSystemTranslator INumeralSystemTranslator_iface;
    LONG ref;
    struct language_list *languages;
    const struct numeral_system *numerals;
};

static inline struct numeral_translator *impl_from_INumeralSystemTranslator(INumeralSystemTranslator *iface)
{
    return CONTAINING_RECORD(iface, struct numeral_translator, INumeralSystemTranslator_iface);
}

static HRESULT WINAPI translator_QueryInterface(INumeralSystemTranslator *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_INumeralSystemTranslator))
    {
        INumeralSystemTranslator_AddRef(iface);
        *out = iface;
        return S_OK;
    }
    FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI translator_AddRef(INumeralSystemTranslator *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_INumeralSystemTranslator(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI translator_Release(INumeralSystemTranslator *iface)
{
    struct numeral_translator *impl = impl_from_INumeralSystemTranslator(iface);
    LONG ref = InterlockedDecrement(&impl->ref);

    assert(ref >= 0);
    if (!ref)
    {
        language_list_release(impl->languages);
        free(impl);
    }
    return ref;
}

DEFINE_INSPECTABLE_INFO(translator, INumeralSystemTranslator,
                        RuntimeClass_Windows_Globalization_NumberFormatting_NumeralSystemTranslator)

static HRESULT WINAPI translator_get_Languages(INumeralSystemTranslator *iface, IVectorView_HSTRING **value)
{
    return language_list_get_view(impl_from_INumeralSystemTranslator(iface)->languages, value);
}

static HRESULT WINAPI translator_get_ResolvedLanguage(INumeralSystemTranslator *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_INumeralSystemTranslator(iface)->languages->resolved, value);
}

static HRESULT WINAPI translator_get_NumeralSystem(INumeralSystemTranslator *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_INumeralSystemTranslator(iface)->numerals->name, value);
}

static HRESULT WINAPI translator_put_NumeralSystem(INumeralSystemTranslator *iface, HSTRING value)
{
    const struct numeral_system *numerals = numeral_system_find(value);

    if (!numerals) return E_INVALIDARG;
    impl_from_INumeralSystemTranslator(iface)->numerals = numerals;
    return S_OK;
}

static HRESULT WINAPI translator_TranslateNumerals(INumeralSystemTranslator *iface, HSTRING value, HSTRING *result)
{
    struct string_buffer out = {0};
    const WCHAR *text;
    UINT32 length;

    text = WindowsGetStringRawBuffer(value, &length);
    numeral_system_translate(impl_from_INumeralSystemTranslator(iface)->numerals, text, length, '.', &out);
    return buffer_to_hstring(&out, result);
}

static const struct INumeralSystemTranslatorVtbl translator_vtbl =
{
    translator_QueryInterface, translator_AddRef, translator_Release,
    translator_GetIids, translator_GetRuntimeClassName, translator_GetTrustLevel,
    translator_get_Languages, translator_get_ResolvedLanguage,
    translator_get_NumeralSystem, translator_put_NumeralSystem,
    translator_TranslateNumerals,
};

static HRESULT numeral_translator_create(struct language_list *languages, INumeralSystemTranslator **out)
{
    struct numeral_translator *impl;

    if (!(impl = calloc(1, sizeof(*impl)))) return E_OUTOFMEMORY;
    impl->INumeralSystemTranslator_iface.lpVtbl = &translator_vtbl;
    impl->ref = 1;
    impl->languages = language_list_addref(languages);
    impl->numerals = languages->numerals;
    *out = &impl->INumeralSystemTranslator_iface;
    return S_OK;
}

static INumeralSystemTranslatorFactory translator_factory_iface;

static void *translator_factory_query(REFIID iid)
{
    return IsEqualGUID(iid, &IID_INumeralSystemTranslatorFactory) ? &translator_factory_iface : NULL;
}

DEFINE_STATIC_FACTORY(translator_activation, RuntimeClass_Windows_Globalization_NumberFormatting_NumeralSystemTranslator,
                      translator_factory_query)

static HRESULT WINAPI translator_ActivateInstance(IActivationFactory *iface, IInspectable **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = language_list_create_default(&languages))) return hr;
    hr = numeral_translator_create(languages, (INumeralSystemTranslator **)out);
    language_list_release(languages);
    return hr;
}

static const struct IActivationFactoryVtbl translator_activation_vtbl =
{
    FACTORY_VTBL(translator_activation), translator_ActivateInstance
};

static IActivationFactory translator_activation_iface = { &translator_activation_vtbl };
IActivationFactory *numeral_translator_factory = &translator_activation_iface;

DEFINE_FACTORY_INTERFACE(translator_factory, INumeralSystemTranslatorFactory, &translator_activation_iface)

static HRESULT WINAPI translator_factory_Create(INumeralSystemTranslatorFactory *iface, IIterable_HSTRING *tags,
                                                INumeralSystemTranslator **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = language_list_create(tags, &languages))) return hr;
    hr = numeral_translator_create(languages, out);
    language_list_release(languages);
    return hr;
}

static const struct INumeralSystemTranslatorFactoryVtbl translator_factory_vtbl =
{
    FACTORY_VTBL(translator_factory), translator_factory_Create
};

static INumeralSystemTranslatorFactory translator_factory_iface = { &translator_factory_vtbl };
