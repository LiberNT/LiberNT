/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the locale functions with well-formed names of languages that Windows has no data for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _UNKNOWN_LOCALE
{
    PCWSTR Input;
    PCWSTR Name;
    PCWSTR Parent;
    PCWSTR Language;
    PCWSTR Language3;
    PCWSTR Region;
    PCWSTR Region3;
    PCWSTR LanguageLabel;
    PCWSTR Scripts;
    PCWSTR DefaultLanguage;
    PCWSTR Symbol;
    PCWSTR Currency;
    DWORD GeoId;
    DWORD Country;
    DWORD AnsiCodePage;
    BOOL RightToLeft;
} UNKNOWN_LOCALE;

static const UNKNOWN_LOCALE Locales[] =
{
    { L"zz", L"zz", L"", L"zz", L"zz", NULL, L"ZZZ", L"zz", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"XXX", L"xxx", L"", L"xxx", L"xxx", NULL, L"ZZZ", L"xxx", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"und", L"und", L"", L"und", L"und", NULL, L"ZZZ", L"und", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"i_foo", L"i-foo", L"", L"und", L"und", NULL, L"ZZZ", L"i-foo", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"x_Foo", L"x-Foo", L"", L"und", L"und", NULL, L"ZZZ", L"x-Foo", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"x-non", L"x-non", L"", L"und", L"und", NULL, L"ZZZ", L"x-non", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"x-none-x", L"x-none-x", L"", L"und", L"und", NULL, L"ZZZ", L"x-none-x", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"i-none", L"i-none", L"", L"und", L"und", NULL, L"ZZZ", L"i-none", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"xx-GB", L"xx-GB", L"xx", L"xx", L"xx", L"GB", L"ZZZ", L"xx", L"Latn;", L"0409", L"\xa3", L"GBP", 242, 44, 1252, FALSE },
    { L"xx-US", L"xx-US", L"xx", L"xx", L"xx", L"US", L"ZZZ", L"xx", L"Latn;", L"0409", L"$", L"USD", 244, 1, 1252, FALSE },
    { L"xx-IL", L"xx-IL", L"xx", L"xx", L"xx", L"IL", L"ZZZ", L"xx", L"Latn;", L"0409", L"\x20aa", L"ILS", 117, 972, 1252, FALSE },
    { L"XX-arab", L"xx-Arab", L"xx", L"xx", L"xx", NULL, L"ZZZ", L"xx-Arab", L"Arab;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, TRUE },
    { L"xx-Syrc", L"xx-Syrc", L"xx", L"xx", L"xx", NULL, L"ZZZ", L"xx-Syrc", L"Syrc;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, TRUE },
    { L"xx-Thaa", L"xx-Thaa", L"xx", L"xx", L"xx", NULL, L"ZZZ", L"xx-Thaa", L"Thaa;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, TRUE },
    { L"xx-Deva", L"xx-Deva", L"xx", L"xx", L"xx", NULL, L"ZZZ", L"xx-Deva", L"Deva;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"xx-Rohg", L"xx-Rohg", L"xx", L"xx", L"xx", NULL, L"ZZZ", L"xx-Rohg", L"Rohg;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"xx-a-b", L"xx-a-b", L"xx", L"xx", L"xx", NULL, L"ZZZ", L"xx-a-b", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"xx-u-co-x-y", L"xx-u-co-x-y", L"xx", L"xx", L"xx", NULL, L"ZZZ", L"xx-u-co-x-y", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"xx-YY-aa-u-co", L"xx-YY-aa-u-co", L"xx-YY-aa", L"xx", L"xx", L"YY", L"ZZZ", L"xx-YY-aa", L"Latn;", L"0409", L"\xa4", L"XDR", 39070, 1, 1252, FALSE },
    { L"xx-YY-x_y", L"xx-YY-x-y", L"xx-YY", L"xx", L"xx", L"YY", L"ZZZ", L"xx-YY", L"Latn;", L"0409", L"\xa4", L"XDR", 39070, 1, 1252, FALSE },
    { L"en-Latn", L"en-Latn", L"en", L"en", L"eng", NULL, L"ZZZ", L"en-Latn", L"Latn;", L"0409", L"\xa4", L"XDR", 244, 1, 1252, FALSE },
    { L"en-Latn-XX", L"en-Latn-XX", L"en-Latn", L"en", L"eng", L"XX", L"ZZZ", L"en-Latn", L"Latn;", L"0409", L"\xa4", L"XDR", 39070, 1, 1252, FALSE },
    { L"en-us-FOO", L"en-US-foo", L"en-US", L"en", L"eng", L"US", L"USA", L"en-US", L"Latn;", L"0409", L"$", L"USD", 244, 1, 1252, FALSE },
    { L"de-DE-1996", L"de-DE-1996", L"de-DE", L"de", L"deu", L"DE", L"DEU", L"de-DE", L"Latn;", L"0407", L"\x20ac", L"EUR", 94, 49, 1252, FALSE },
    { L"he-Hebr", L"he-Hebr", L"he", L"he", L"heb", NULL, L"ZZZ", L"he-Hebr", L"Hebr;", L"040d", L"\xa4", L"XDR", 244, 1, 1255, TRUE },
    { L"he-Hebr-IL", L"he-Hebr-IL", L"he-Hebr", L"he", L"heb", L"IL", L"ISR", L"he-Hebr", L"Hebr;", L"040d", L"\x20aa", L"ILS", 117, 972, 1255, TRUE },
    { L"he-Latn", L"he-Latn", L"he", L"he", L"heb", NULL, L"ZZZ", L"he-Latn", L"Latn;", L"040d", L"\xa4", L"XDR", 244, 1, 1255, FALSE },
    { L"he-US", L"he-US", L"he", L"he", L"heb", L"US", L"ZZZ", L"he", L"Hebr;", L"040d", L"$", L"USD", 244, 1, 1255, TRUE },
    { L"ar-XX", L"ar-XX", L"ar", L"ar", L"ara", L"XX", L"ZZZ", L"ar", L"Arab;", L"0401", L"\xa4", L"XDR", 39070, 1, 1256, TRUE },
    { L"sr-Cyrl-XX", L"sr-Cyrl-XX", L"sr-Cyrl", L"sr", L"srp", L"XX", L"ZZZ", L"sr-Cyrl", L"Cyrl;", L"281a", L"\xa4", L"XDR", 39070, 1, 1251, FALSE },
    { L"zh-Hans-US", L"zh-Hans-US", L"zh-Hans", L"zh", L"zho", L"US", L"ZZZ", L"zh-Hans", L"Hans;", L"0804", L"$", L"USD", 244, 1, 936, FALSE },
};

typedef struct _LOCALE_FORMAT
{
    PCWSTR Name;
    PCWSTR Closest;
    PCWSTR ShortDate;
    PCWSTR Time;
    PCWSTR Number;
    PCWSTR Currency;
    DWORD ClosestLayout;
} LOCALE_FORMAT;

static const LOCALE_FORMAT Formats[] =
{
    { L"en-US", NULL, L"12/21/2026", L"1:05:09 PM", L"1,234,567.50", L"$1,234.50", DATE_AUTOLAYOUT },
    { L"de-DE", NULL, L"21.12.2026", L"13:05:09", L"1.234.567,50", L"1.234,50 \x20ac", DATE_AUTOLAYOUT },
    { L"sv-SE", NULL, L"2026-12-21", L"13:05:09", L"1\xa0" L"234\xa0" L"567,50", L"1\xa0" L"234,50 kr", DATE_AUTOLAYOUT },
    { L"tr-TR", NULL, L"21.12.2026", L"13:05:09", L"1.234.567,50", L"\x20ba" L"1.234,50", DATE_AUTOLAYOUT },
    { L"en-SE", NULL, L"2026-12-21", L"13:05:09", L"1\xa0" L"234\xa0" L"567,50", L"1\xa0" L"234,50 kr", DATE_AUTOLAYOUT },
    { L"", NULL, L"12/21/2026", L"13:05:09", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"zz", L"", L"12/21/2026", L"13:05:09", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"i-foo", L"", L"12/21/2026", L"13:05:09", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"xx-YY", L"", L"12/21/2026", L"13:05:09", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"xx-GB", L"", L"12/21/2026", L"13:05:09", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"xx-US", L"", L"12/21/2026", L"13:05:09", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"xx-Arab", L"", L"12/21/2026", L"13:05:09", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_RTLREADING },
    { L"en-XX", L"en-US", L"12/21/2026", L"1:05:09 PM", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"en-Latn", L"en-US", L"12/21/2026", L"1:05:09 PM", L"1,234,567.50", L"\xa4" L"1,234.50", DATE_AUTOLAYOUT },
    { L"en-us-foo", L"en-US", L"12/21/2026", L"1:05:09 PM", L"1,234,567.50", L"$1,234.50", DATE_AUTOLAYOUT },
    { L"de-XX", L"de-DE", L"21.12.2026", L"13:05:09", L"1.234.567,50", L"1.234,50 \xa4", DATE_AUTOLAYOUT },
    { L"de-US", L"de-DE", L"21.12.2026", L"13:05:09", L"1.234.567,50", L"1.234,50 \xa4", DATE_AUTOLAYOUT },
    { L"de-DE-1996", L"de-DE", L"21.12.2026", L"13:05:09", L"1.234.567,50", L"1.234,50 \x20ac", DATE_AUTOLAYOUT },
    { L"sv-XX", L"sv-SE", L"2026-12-21", L"13:05:09", L"1\xa0" L"234\xa0" L"567,50", L"1\xa0" L"234,50 \xa4", DATE_AUTOLAYOUT },
    { L"sv-Latn-SE", L"sv-SE", L"2026-12-21", L"13:05:09", L"1\xa0" L"234\xa0" L"567,50", L"1\xa0" L"234,50 kr", DATE_AUTOLAYOUT },
    { L"tr-XX", L"tr-TR", L"21.12.2026", L"13:05:09", L"1.234.567,50", L"\xa4" L"1.234,50", DATE_AUTOLAYOUT },
    { L"he-US", L"he-IL", NULL, L"13:05:09", L"1,234,567.50", NULL, DATE_AUTOLAYOUT },
    { L"ja-XX", L"ja-JP", L"2026/12/21", L"13:05:09", L"1,234,567.50", NULL, DATE_AUTOLAYOUT },
    { L"zh-Hans-US", L"zh-CN", L"2026/12/21", L"13:05:09", L"1,234,567.50", NULL, DATE_AUTOLAYOUT },
};

typedef struct _LOCALE_COLLATION
{
    PCWSTR Name;
    PCWSTR Closest;
    int Umlaut;
    PCWSTR UpperI;
} LOCALE_COLLATION;

static const LOCALE_COLLATION Collations[] =
{
    { L"en-US", NULL, CSTR_LESS_THAN, L"I" },
    { L"de-DE", NULL, CSTR_LESS_THAN, L"I" },
    { L"sv-SE", NULL, CSTR_GREATER_THAN, L"I" },
    { L"tr-TR", NULL, CSTR_LESS_THAN, L"\x130" },
    { L"zz", L"", CSTR_LESS_THAN, L"I" },
    { L"xx-SE", L"", CSTR_LESS_THAN, L"I" },
    { L"de-XX", L"de-DE", CSTR_LESS_THAN, L"I" },
    { L"de-SE", L"de-DE", CSTR_LESS_THAN, L"I" },
    { L"sv-XX", L"sv-SE", CSTR_GREATER_THAN, L"I" },
    { L"sv-Latn-SE", L"sv-SE", CSTR_GREATER_THAN, L"I" },
    { L"tr-XX", L"tr-TR", CSTR_LESS_THAN, L"\x130" },
};

typedef struct _LOCALE_LIST
{
    PCWSTR Name;
    PCWSTR Closest;
    PCWSTR YearMonth;
    PCWSTR FirstDay;
    PCWSTR LastMonth;
    DWORD SortVersion;
} LOCALE_LIST;

static const LOCALE_LIST Lists[] =
{
    { L"en-US", NULL, L"MMMM yyyy", L"Monday", L"December", 0x01 },
    { L"de-DE", NULL, L"MMMM yyyy", L"Montag", L"Dezember", 0x01 },
    { L"sv-SE", NULL, L"MMMM yyyy", L"m\xe5ndag", L"december", 0x1a },
    { L"tr-TR", NULL, L"MMMM yyyy", L"Pazartesi", L"Aral\x131k", 0x22 },
    { L"", NULL, L"yyyy MMMM", L"Monday", L"December", 0x01 },
    { L"zz", L"", L"yyyy MMMM", L"Monday", L"December", 0x01 },
    { L"i-foo", L"", L"yyyy MMMM", L"Monday", L"December", 0x01 },
    { L"xx-GB", L"", L"yyyy MMMM", L"Monday", L"December", 0x01 },
    { L"en-XX", L"en-US", L"MMMM yyyy", L"Monday", L"December", 0x01 },
    { L"en-Latn", L"en-US", L"MMMM yyyy", L"Monday", L"December", 0x01 },
    { L"de-XX", L"de-DE", L"MMMM yyyy", L"Montag", L"Dezember", 0x01 },
    { L"de-DE-1996", L"de-DE", L"MMMM yyyy", L"Montag", L"Dezember", 0x01 },
    { L"sv-XX", L"sv-SE", L"MMMM yyyy", L"m\xe5ndag", L"december", 0x1a },
    { L"tr-XX", L"tr-TR", L"MMMM yyyy", L"Pazartesi", L"Aral\x131k", 0x22 },
    { L"he-US", L"he-IL", NULL, NULL, NULL, 0x01 },
    { L"ar-XX", L"ar-SA", NULL, NULL, NULL, 0x01 },
    { L"ja-XX", L"ja-JP", NULL, NULL, NULL, 0x46 },
    { L"th-XX", L"th-TH", NULL, NULL, NULL, 0x2f },
    { L"zh-Hans-US", L"zh-CN", NULL, NULL, NULL, 0x3a },
};

typedef enum _LIST_KIND
{
    ListShortDates,
    ListLongDates,
    ListYearMonths,
    ListTimes,
    ListShortTimes,
    ListCalendarNames,
    ListFirstDay,
    ListCalendarDates,
    ListKinds
} LIST_KIND;

static const PCSTR ListNames[ListKinds] =
{
    "short dates", "long dates", "year and month", "times", "short times", "calendars", "first day", "calendar dates"
};

typedef struct _LIST_STATE
{
    ULONG Count;
    CALID Calendar[32];
    WCHAR Text[32][80];
} LIST_STATE;

static const SYSTEMTIME FormatTime = { 2026, 12, 1, 21, 13, 5, 9, 0 };

static const PCWSTR Malformed[] =
{
    L"x-none", L"X-NONE", L"x_none", L"1-foo", L"xxxx", L"xx-yyy-YY", L"xx-YY-ABCDEFGHI", L"xx-YY-x-", L"xx-Latn-foo", L"xx-Latn-abcde", L"xx-1ab",
    L"xx-12", L"xx-12a", L"xx-1abc", L"xx-Y1", L"xx-Lat1", L"zh-min-nan", L"i-", L"i", L"i-abcdefghi", L"x-", L"xx-",
    L"xx--YY", L"-xx", L"_xx", L"xx_", L"xx_YYYY_ZZ", L"xx_qq", L"xx_QQ", L"root", L"C", L"POSIX", L"english", L"en_US.UTF-8", L"en-US@x",
    L"xx\\YY", L"xx/YY", L"xx*", L"xx-\x5d0\x5d0",
    L"xx-YY-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh-abcdefgh",
};

static
VOID
CheckString(
    _In_ PCWSTR Locale,
    _In_ LCTYPE Type,
    _In_ PCWSTR Expected)
{
    WCHAR Buffer[128];
    int Length = (int)wcslen(Expected) + 1;
    int Result;

    memset(Buffer, 0xcc, sizeof(Buffer));
    Result = GetLocaleInfoEx(Locale, Type, Buffer, ARRAYSIZE(Buffer));
    ok(Result == Length, "%S type %lx: length %d, expected %d\n", Locale, Type, Result, Length);
    if (!Result)
        return;
    ok(!wcscmp(Buffer, Expected), "%S type %lx: %s, expected %s\n", Locale, Type, wine_dbgstr_w(Buffer), wine_dbgstr_w(Expected));
    Result = GetLocaleInfoEx(Locale, Type, NULL, 0);
    ok(Result == Length, "%S type %lx: needed %d, expected %d\n", Locale, Type, Result, Length);
    if (Length > 1)
    {
        SetLastError(0xdeadbeef);
        Result = GetLocaleInfoEx(Locale, Type, Buffer, Length - 1);
        ok(Result == 0, "%S type %lx: a short buffer gave %d\n", Locale, Type, Result);
        ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "%S type %lx: error %lu\n", Locale, Type, GetLastError());
    }
}

static
VOID
CheckNumber(
    _In_ PCWSTR Locale,
    _In_ LCTYPE Type,
    _In_ DWORD Expected)
{
    DWORD Value = 0xdeadbeef;
    int Result;

    Result = GetLocaleInfoEx(Locale, Type | LOCALE_RETURN_NUMBER, (PWSTR)&Value, sizeof(Value) / sizeof(WCHAR));
    ok(Result == sizeof(Value) / sizeof(WCHAR), "%S type %lx: length %d\n", Locale, Type, Result);
    ok(Value == Expected, "%S type %lx: %lu, expected %lu\n", Locale, Type, Value, Expected);
}

static
VOID
CheckLocale(
    _In_ const UNKNOWN_LOCALE *Locale)
{
    static const LCTYPE NameTypes[] = { LOCALE_SENGLISHDISPLAYNAME, LOCALE_SNATIVEDISPLAYNAME, LOCALE_SLOCALIZEDDISPLAYNAME };
    static const LCTYPE LanguageTypes[] = { LOCALE_SENGLISHLANGUAGENAME, LOCALE_SNATIVELANGNAME, LOCALE_SLOCALIZEDLANGUAGENAME };
    static const LCTYPE RegionTypes[] = { LOCALE_SENGLISHCOUNTRYNAME, LOCALE_SNATIVECTRYNAME, LOCALE_SLOCALIZEDCOUNTRYNAME };
    WCHAR Label[128], Buffer[128];
    SYSTEMTIME Time = { 2026, 12, 1, 21, 13, 5, 9, 0 };
    LCID Lcid;
    ULONG i;
    int Result;

    ok(IsValidLocaleName(Locale->Input), "%S is not valid\n", Locale->Input);
    Lcid = LocaleNameToLCID(Locale->Input, 0);
    ok(Lcid == LOCALE_CUSTOM_UNSPECIFIED, "%S: id %lx\n", Locale->Input, Lcid);
    Lcid = LocaleNameToLCID(Locale->Input, LOCALE_ALLOW_NEUTRAL_NAMES);
    ok(Lcid == LOCALE_CUSTOM_UNSPECIFIED, "%S: neutral id %lx\n", Locale->Input, Lcid);

    CheckString(Locale->Input, LOCALE_SNAME, Locale->Name);
    CheckString(Locale->Input, LOCALE_SSORTLOCALE, Locale->Name);
    CheckString(Locale->Input, LOCALE_SPARENT, Locale->Parent);
    CheckString(Locale->Input, LOCALE_SISO639LANGNAME, Locale->Language);
    CheckString(Locale->Input, LOCALE_SISO639LANGNAME2, Locale->Language3);
    CheckString(Locale->Input, LOCALE_SISO3166CTRYNAME, Locale->Region ? Locale->Region : L"ZZ");
    CheckString(Locale->Input, LOCALE_SISO3166CTRYNAME2, Locale->Region3);
    CheckString(Locale->Input, LOCALE_SABBREVCTRYNAME, Locale->Region3);
    CheckString(Locale->Input, LOCALE_SSCRIPTS, Locale->Scripts);
    CheckString(Locale->Input, LOCALE_ILANGUAGE, L"1000");
    CheckString(Locale->Input, LOCALE_IDEFAULTLANGUAGE, Locale->DefaultLanguage);
    CheckString(Locale->Input, LOCALE_SCURRENCY, Locale->Symbol);
    CheckString(Locale->Input, LOCALE_SINTLSYMBOL, Locale->Currency);

    swprintf(Label, ARRAYSIZE(Label), L"Unknown Locale (%ls)", Locale->Name);
    for (i = 0; i < ARRAYSIZE(NameTypes); i++)
        CheckString(Locale->Input, NameTypes[i], Label);
    swprintf(Label, ARRAYSIZE(Label), L"Unknown Language (%ls)", Locale->LanguageLabel);
    for (i = 0; i < ARRAYSIZE(LanguageTypes); i++)
        CheckString(Locale->Input, LanguageTypes[i], Label);
    if (Locale->Region)
        swprintf(Label, ARRAYSIZE(Label), L"Unknown Region (%ls)", Locale->Region);
    else
        wcscpy(Label, L"Unknown Region (");
    for (i = 0; i < ARRAYSIZE(RegionTypes); i++)
        CheckString(Locale->Input, RegionTypes[i], Label);

    CheckNumber(Locale->Input, LOCALE_INEUTRAL, !Locale->Region);
    CheckNumber(Locale->Input, LOCALE_IREADINGLAYOUT, Locale->RightToLeft);
    CheckNumber(Locale->Input, LOCALE_IGEOID, Locale->GeoId);
    CheckNumber(Locale->Input, LOCALE_ICOUNTRY, Locale->Country);
    CheckNumber(Locale->Input, LOCALE_IDEFAULTANSICODEPAGE, Locale->AnsiCodePage);
    CheckNumber(Locale->Input, LOCALE_ILANGUAGE, LOCALE_CUSTOM_UNSPECIFIED);

    Result = GetDateFormatEx(Locale->Input, DATE_SHORTDATE, &Time, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Result != 0, "%S: no date, error %lu\n", Locale->Input, GetLastError());
    Result = GetNumberFormatEx(Locale->Input, 0, L"1234.5", NULL, Buffer, ARRAYSIZE(Buffer));
    ok(Result != 0, "%S: no number, error %lu\n", Locale->Input, GetLastError());
    Result = CompareStringEx(Locale->Input, 0, L"a", -1, L"B", -1, NULL, NULL, 0);
    ok(Result == CSTR_LESS_THAN, "%S: comparison %d, error %lu\n", Locale->Input, Result, GetLastError());
    Result = LCMapStringEx(Locale->Input, LCMAP_UPPERCASE, L"abc", -1, Buffer, ARRAYSIZE(Buffer), NULL, NULL, 0);
    ok(Result == 4, "%S: mapping %d, error %lu\n", Locale->Input, Result, GetLastError());
    ok(!wcscmp(Buffer, L"ABC"), "%S: mapped to %S\n", Locale->Input, Buffer);
}

static
VOID
CheckFormatted(
    _In_ PCWSTR Name,
    _In_ PCSTR What,
    _In_ int Result,
    _In_ PCWSTR Buffer,
    _In_opt_ PCWSTR Expected)
{
    ok(Result != 0, "%s: no %s, error %lu\n", wine_dbgstr_w(Name), What, GetLastError());
    if (!Result || !Expected)
        return;
    ok(Result == (int)wcslen(Expected) + 1, "%s: %s length %d\n", wine_dbgstr_w(Name), What, Result);
    ok(!wcscmp(Buffer, Expected), "%s: %s %s, expected %s\n",
       wine_dbgstr_w(Name), What, wine_dbgstr_w(Buffer), wine_dbgstr_w(Expected));
}

static
VOID
CheckFormat(
    _In_ const LOCALE_FORMAT *Format)
{
    static const DWORD DateFlags[] = { DATE_SHORTDATE, DATE_LONGDATE, DATE_YEARMONTH, DATE_SHORTDATE | DATE_AUTOLAYOUT };
    static const DWORD TimeFlags[] = { 0, TIME_NOSECONDS, TIME_FORCE24HOURFORMAT };
    static const DWORD PictureFlags[] = { 0, DATE_AUTOLAYOUT };
    WCHAR Buffer[128], Other[128];
    DWORD Flags;
    int Result;
    ULONG i;

    Buffer[0] = UNICODE_NULL;
    Result = GetDateFormatEx(Format->Name, DATE_SHORTDATE, &FormatTime, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    CheckFormatted(Format->Name, "short date", Result, Buffer, Format->ShortDate);
    Buffer[0] = UNICODE_NULL;
    Result = GetTimeFormatEx(Format->Name, 0, &FormatTime, NULL, Buffer, ARRAYSIZE(Buffer));
    CheckFormatted(Format->Name, "time", Result, Buffer, Format->Time);
    Buffer[0] = UNICODE_NULL;
    Result = GetNumberFormatEx(Format->Name, 0, L"1234567.5", NULL, Buffer, ARRAYSIZE(Buffer));
    CheckFormatted(Format->Name, "number", Result, Buffer, Format->Number);
    Buffer[0] = UNICODE_NULL;
    Result = GetCurrencyFormatEx(Format->Name, 0, L"1234.5", NULL, Buffer, ARRAYSIZE(Buffer));
    CheckFormatted(Format->Name, "currency", Result, Buffer, Format->Currency);

    if (!Format->Closest)
        return;

    for (i = 0; i < ARRAYSIZE(DateFlags); i++)
    {
        Flags = DateFlags[i];
        if (Flags & DATE_AUTOLAYOUT)
            Flags = (Flags & ~DATE_AUTOLAYOUT) | Format->ClosestLayout;
        Buffer[0] = Other[0] = UNICODE_NULL;
        Result = GetDateFormatEx(Format->Closest, Flags, &FormatTime, NULL, Other, ARRAYSIZE(Other), NULL);
        ok(Result != 0, "%s: no date %lx, error %lu\n", wine_dbgstr_w(Format->Closest), Flags, GetLastError());
        Result = GetDateFormatEx(Format->Name, DateFlags[i], &FormatTime, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
        CheckFormatted(Format->Name, "date like the closest locale", Result, Buffer, Other);
    }
    for (i = 0; i < ARRAYSIZE(PictureFlags); i++)
    {
        Flags = PictureFlags[i];
        if (Flags & DATE_AUTOLAYOUT)
            Flags = (Flags & ~DATE_AUTOLAYOUT) | Format->ClosestLayout;
        Buffer[0] = Other[0] = UNICODE_NULL;
        Result = GetDateFormatEx(Format->Closest, Flags, &FormatTime, L"dddd ddd d MMMM MMM yyyy", Other, ARRAYSIZE(Other), NULL);
        ok(Result != 0, "%s: no picture %lx, error %lu\n", wine_dbgstr_w(Format->Closest), Flags, GetLastError());
        Result = GetDateFormatEx(Format->Name, PictureFlags[i], &FormatTime, L"dddd ddd d MMMM MMM yyyy", Buffer, ARRAYSIZE(Buffer), NULL);
        CheckFormatted(Format->Name, "picture like the closest locale", Result, Buffer, Other);
    }
    for (i = 0; i < ARRAYSIZE(TimeFlags); i++)
    {
        Buffer[0] = Other[0] = UNICODE_NULL;
        Result = GetTimeFormatEx(Format->Closest, TimeFlags[i], &FormatTime, NULL, Other, ARRAYSIZE(Other));
        ok(Result != 0, "%s: no time %lx, error %lu\n", wine_dbgstr_w(Format->Closest), TimeFlags[i], GetLastError());
        Result = GetTimeFormatEx(Format->Name, TimeFlags[i], &FormatTime, NULL, Buffer, ARRAYSIZE(Buffer));
        CheckFormatted(Format->Name, "time like the closest locale", Result, Buffer, Other);
    }
    Buffer[0] = Other[0] = UNICODE_NULL;
    Result = GetNumberFormatEx(Format->Closest, LOCALE_NOUSEROVERRIDE, L"-1234567.5", NULL, Other, ARRAYSIZE(Other));
    ok(Result != 0, "%s: no number, error %lu\n", wine_dbgstr_w(Format->Closest), GetLastError());
    Result = GetNumberFormatEx(Format->Name, LOCALE_NOUSEROVERRIDE, L"-1234567.5", NULL, Buffer, ARRAYSIZE(Buffer));
    CheckFormatted(Format->Name, "number like the closest locale", Result, Buffer, Other);
}

static
VOID
CheckCollation(
    _In_ const LOCALE_COLLATION *Collation)
{
    static const PCWSTR Words[] = { L"\xe4", L"\xf6", L"i", L"z" };
    WCHAR Buffer[16];
    BYTE Key[64], Other[64];
    int Result, Length;
    ULONG i;

    SetLastError(0xdeadbeef);
    Result = CompareStringEx(Collation->Name, 0, L"\xe4", -1, L"z", -1, NULL, NULL, 0);
    ok(Result == Collation->Umlaut, "%s: comparison %d, expected %d, error %lu\n",
       wine_dbgstr_w(Collation->Name), Result, Collation->Umlaut, GetLastError());
    Buffer[0] = UNICODE_NULL;
    Result = LCMapStringEx(Collation->Name, LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING, L"i", -1,
                           Buffer, ARRAYSIZE(Buffer), NULL, NULL, 0);
    CheckFormatted(Collation->Name, "uppercase letter", Result, Buffer, Collation->UpperI);

    if (!Collation->Closest)
        return;

    for (i = 0; i < ARRAYSIZE(Words); i++)
    {
        Length = LCMapStringEx(Collation->Closest, LCMAP_SORTKEY, Words[i], -1, (PWSTR)Other, sizeof(Other), NULL, NULL, 0);
        ok(Length != 0, "%s: no sort key, error %lu\n", wine_dbgstr_w(Collation->Closest), GetLastError());
        Result = LCMapStringEx(Collation->Name, LCMAP_SORTKEY, Words[i], -1, (PWSTR)Key, sizeof(Key), NULL, NULL, 0);
        ok(Result == Length, "%s: sort key length %d, expected %d\n", wine_dbgstr_w(Collation->Name), Result, Length);
        if (Result && Result == Length)
            ok(!memcmp(Key, Other, Length), "%s: the sort key of %s differs\n", wine_dbgstr_w(Collation->Name), wine_dbgstr_w(Words[i]));
    }
}

static
BOOL
CALLBACK
CollectDate(
    _In_ LPWSTR Text,
    _In_ CALID Calendar,
    _In_ LPARAM Parameter)
{
    LIST_STATE *List = (LIST_STATE *)Parameter;

    if (List->Count < ARRAYSIZE(List->Text))
    {
        List->Calendar[List->Count] = Calendar;
        lstrcpynW(List->Text[List->Count], Text, ARRAYSIZE(List->Text[0]));
    }
    List->Count++;
    return TRUE;
}

static
BOOL
CALLBACK
CollectCalendar(
    _In_ LPWSTR Text,
    _In_ CALID Calendar,
    _In_opt_ LPWSTR Reserved,
    _In_ LPARAM Parameter)
{
    ok(Reserved == NULL, "reserved %p\n", Reserved);
    return CollectDate(Text, Calendar, Parameter);
}

static
BOOL
CALLBACK
CollectTime(
    _In_ LPWSTR Text,
    _In_ LPARAM Parameter)
{
    return CollectDate(Text, 0, Parameter);
}

static
BOOL
CollectList(
    _In_ PCWSTR Name,
    _In_ LIST_KIND Kind,
    _Out_ LIST_STATE *List)
{
    LPARAM Parameter = (LPARAM)List;

    memset(List, 0, sizeof(*List));
    SetLastError(0xdeadbeef);
    switch (Kind)
    {
        case ListShortDates:
            return EnumDateFormatsExEx(CollectDate, Name, DATE_SHORTDATE, Parameter);
        case ListLongDates:
            return EnumDateFormatsExEx(CollectDate, Name, DATE_LONGDATE, Parameter);
        case ListYearMonths:
            return EnumDateFormatsExEx(CollectDate, Name, DATE_YEARMONTH, Parameter);
        case ListTimes:
            return EnumTimeFormatsEx(CollectTime, Name, 0, Parameter);
        case ListShortTimes:
            return EnumTimeFormatsEx(CollectTime, Name, TIME_NOSECONDS, Parameter);
        case ListCalendarNames:
            return EnumCalendarInfoExEx(CollectCalendar, Name, ENUM_ALL_CALENDARS, NULL, CAL_SCALNAME, Parameter);
        case ListFirstDay:
            return EnumCalendarInfoExEx(CollectCalendar, Name, CAL_GREGORIAN, NULL, CAL_SDAYNAME1, Parameter);
        case ListCalendarDates:
            return EnumCalendarInfoExEx(CollectCalendar, Name, CAL_GREGORIAN, NULL, CAL_SSHORTDATE, Parameter);
        default:
            return FALSE;
    }
}

static
VOID
CheckLists(
    _In_ const LOCALE_LIST *Locale)
{
    static LIST_STATE List, Other;
    LIST_KIND Kind;
    ULONG i;

    for (Kind = 0; Kind < ListKinds; Kind++)
    {
        ok(CollectList(Locale->Name, Kind, &List), "%s: no %s, error %lu\n",
           wine_dbgstr_w(Locale->Name), ListNames[Kind], GetLastError());
        ok(List.Count >= 1, "%s: %s has no entry\n", wine_dbgstr_w(Locale->Name), ListNames[Kind]);
        ok(List.Count <= ARRAYSIZE(List.Text), "%s: %s has %lu entries\n",
           wine_dbgstr_w(Locale->Name), ListNames[Kind], List.Count);
        if (Kind == ListYearMonths && Locale->YearMonth)
            ok(!wcscmp(List.Text[0], Locale->YearMonth), "%s: year and month %s, expected %s\n",
               wine_dbgstr_w(Locale->Name), wine_dbgstr_w(List.Text[0]), wine_dbgstr_w(Locale->YearMonth));
        if (Kind == ListFirstDay && Locale->FirstDay)
            ok(!wcscmp(List.Text[0], Locale->FirstDay), "%s: first day %s, expected %s\n",
               wine_dbgstr_w(Locale->Name), wine_dbgstr_w(List.Text[0]), wine_dbgstr_w(Locale->FirstDay));
        if (!Locale->Closest)
            continue;
        ok(CollectList(Locale->Closest, Kind, &Other), "%s: no %s, error %lu\n",
           wine_dbgstr_w(Locale->Closest), ListNames[Kind], GetLastError());
        ok(List.Count == Other.Count, "%s: %s has %lu entries, expected %lu\n",
           wine_dbgstr_w(Locale->Name), ListNames[Kind], List.Count, Other.Count);
        for (i = 0; i < min(min(List.Count, Other.Count), ARRAYSIZE(List.Text)); i++)
        {
            ok(List.Calendar[i] == Other.Calendar[i], "%s: %s entry %lu is of calendar %lu, expected %lu\n",
               wine_dbgstr_w(Locale->Name), ListNames[Kind], i, List.Calendar[i], Other.Calendar[i]);
            ok(!wcscmp(List.Text[i], Other.Text[i]), "%s: %s entry %lu is %s, expected %s\n",
               wine_dbgstr_w(Locale->Name), ListNames[Kind], i, wine_dbgstr_w(List.Text[i]), wine_dbgstr_w(Other.Text[i]));
        }
    }
}

static
VOID
CheckCalendar(
    _In_ const LOCALE_LIST *Locale)
{
    static const CALTYPE Types[] =
    {
        CAL_SCALNAME, CAL_SSHORTDATE, CAL_SLONGDATE, CAL_SYEARMONTH, CAL_SMONTHDAY, CAL_SERASTRING, CAL_SABBREVERASTRING,
        CAL_SDAYNAME1, CAL_SABBREVDAYNAME1, CAL_SSHORTESTDAYNAME1, CAL_SMONTHNAME12, CAL_SABBREVMONTHNAME12
    };
    WCHAR Buffer[128], Other[128];
    DWORD Value = 0;
    int Result, Length;
    ULONG i;

    Buffer[0] = UNICODE_NULL;
    Result = GetCalendarInfoEx(Locale->Name, CAL_GREGORIAN, NULL, CAL_SDAYNAME1, Buffer, ARRAYSIZE(Buffer), NULL);
    CheckFormatted(Locale->Name, "calendar day", Result, Buffer, Locale->FirstDay);
    Buffer[0] = UNICODE_NULL;
    Result = GetCalendarInfoEx(Locale->Name, CAL_GREGORIAN, NULL, CAL_SMONTHNAME12, Buffer, ARRAYSIZE(Buffer), NULL);
    CheckFormatted(Locale->Name, "calendar month", Result, Buffer, Locale->LastMonth);
    Result = GetCalendarInfoEx(Locale->Name, CAL_GREGORIAN, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER, NULL, 0, &Value);
    ok(Result == sizeof(Value) / sizeof(WCHAR), "%s: calendar number length %d, error %lu\n",
       wine_dbgstr_w(Locale->Name), Result, GetLastError());
    ok(Value == CAL_GREGORIAN, "%s: calendar number %lu\n", wine_dbgstr_w(Locale->Name), Value);

    if (!Locale->Closest)
        return;

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        Buffer[0] = Other[0] = UNICODE_NULL;
        Length = GetCalendarInfoEx(Locale->Closest, CAL_GREGORIAN, NULL, Types[i], Other, ARRAYSIZE(Other), NULL);
        ok(Length != 0, "%s: no calendar type %lx, error %lu\n", wine_dbgstr_w(Locale->Closest), Types[i], GetLastError());
        Result = GetCalendarInfoEx(Locale->Name, CAL_GREGORIAN, NULL, Types[i], Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Result == Length, "%s: calendar type %lx length %d, expected %d\n", wine_dbgstr_w(Locale->Name), Types[i], Result, Length);
        ok(!wcscmp(Buffer, Other), "%s: calendar type %lx %s, expected %s\n",
           wine_dbgstr_w(Locale->Name), Types[i], wine_dbgstr_w(Buffer), wine_dbgstr_w(Other));
    }
}

static
VOID
CheckNameUsers(
    _In_ const LOCALE_LIST *Locale)
{
    static const ULONGLONG Duration = 37230000000;
    NLSVERSIONINFOEX Version;
    WCHAR Buffer[64], Other[64];
    int Result, Found;

    Buffer[0] = UNICODE_NULL;
    Result = GetDurationFormatEx(Locale->Name, 0, NULL, Duration, L"h:mm:ss", Buffer, ARRAYSIZE(Buffer));
    CheckFormatted(Locale->Name, "duration", Result, Buffer, L"1:02:03");
    if (Locale->Closest)
    {
        Other[0] = UNICODE_NULL;
        Result = GetDurationFormatEx(Locale->Closest, 0, NULL, Duration, NULL, Other, ARRAYSIZE(Other));
        ok(Result != 0, "%s: no duration, error %lu\n", wine_dbgstr_w(Locale->Closest), GetLastError());
        Buffer[0] = UNICODE_NULL;
        Result = GetDurationFormatEx(Locale->Name, 0, NULL, Duration, NULL, Buffer, ARRAYSIZE(Buffer));
        CheckFormatted(Locale->Name, "duration like the closest locale", Result, Buffer, Other);
    }

    Found = -1;
    SetLastError(0xdeadbeef);
    Result = FindNLSStringEx(Locale->Name, FIND_FROMSTART | LINGUISTIC_IGNORECASE, L"abZ", 3, L"z", 1, &Found, NULL, NULL, 0);
    ok(Result == 2, "%s: found at %d, error %lu\n", wine_dbgstr_w(Locale->Name), Result, GetLastError());
    ok(Found == 1, "%s: found length %d\n", wine_dbgstr_w(Locale->Name), Found);

    memset(&Version, 0xcc, sizeof(Version));
    Version.dwNLSVersionInfoSize = sizeof(Version);
    SetLastError(0xdeadbeef);
    Result = GetNLSVersionEx(COMPARE_STRING, Locale->Name, &Version);
    ok(Result, "%s: no sort version, error %lu\n", wine_dbgstr_w(Locale->Name), GetLastError());
    if (!Result)
        return;
    ok(Version.dwEffectiveId == (Locale->Closest ? LOCALE_CUSTOM_UNSPECIFIED : LocaleNameToLCID(Locale->Name, 0)),
       "%s: sort version id %lx\n", wine_dbgstr_w(Locale->Name), Version.dwEffectiveId);
    ok(Version.guidCustomVersion.Data1 == Locale->SortVersion, "%s: sort version %lx, expected %lx\n",
       wine_dbgstr_w(Locale->Name), Version.guidCustomVersion.Data1, Locale->SortVersion);
    ok(IsValidNLSVersion(COMPARE_STRING, Locale->Name, &Version), "%s: the sort version is not valid, error %lu\n",
       wine_dbgstr_w(Locale->Name), GetLastError());
}

static
VOID
CheckMalformedLists(
    _In_ PCWSTR Name)
{
    static LIST_STATE List;
    NLSVERSIONINFOEX Version;
    WCHAR Buffer[64];
    LIST_KIND Kind;
    int Result;

    for (Kind = 0; Kind < ListKinds; Kind++)
    {
        ok(!CollectList(Name, Kind, &List), "%s: %s succeeded\n", wine_dbgstr_w(Name), ListNames[Kind]);
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: %s error %lu\n", wine_dbgstr_w(Name), ListNames[Kind], GetLastError());
        ok(List.Count == 0, "%s: %s has %lu entries\n", wine_dbgstr_w(Name), ListNames[Kind], List.Count);
    }
    SetLastError(0xdeadbeef);
    Result = GetCalendarInfoEx(Name, CAL_GREGORIAN, NULL, CAL_SDAYNAME1, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Result == 0, "%s: calendar length %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: calendar error %lu\n", wine_dbgstr_w(Name), GetLastError());
    SetLastError(0xdeadbeef);
    Result = GetDurationFormatEx(Name, 0, NULL, 10000000, L"h:mm:ss", Buffer, ARRAYSIZE(Buffer));
    ok(Result == 0, "%s: duration length %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: duration error %lu\n", wine_dbgstr_w(Name), GetLastError());
    SetLastError(0xdeadbeef);
    Result = FindNLSStringEx(Name, FIND_FROMSTART, L"abc", 3, L"b", 1, NULL, NULL, NULL, 0);
    ok(Result == -1, "%s: found at %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: find error %lu\n", wine_dbgstr_w(Name), GetLastError());
    memset(&Version, 0, sizeof(Version));
    Version.dwNLSVersionInfoSize = sizeof(Version);
    SetLastError(0xdeadbeef);
    ok(!GetNLSVersionEx(COMPARE_STRING, Name, &Version), "%s: has a sort version\n", wine_dbgstr_w(Name));
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: sort version error %lu\n", wine_dbgstr_w(Name), GetLastError());
}

static
VOID
CheckMalformed(
    _In_ PCWSTR Name)
{
    WCHAR Buffer[128];
    LCID Lcid;
    int Result;

    ok(!IsValidLocaleName(Name), "%s is valid\n", wine_dbgstr_w(Name));
    SetLastError(0xdeadbeef);
    Lcid = LocaleNameToLCID(Name, 0);
    ok(Lcid == 0, "%s: id %lx\n", wine_dbgstr_w(Name), Lcid);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: error %lu\n", wine_dbgstr_w(Name), GetLastError());
    SetLastError(0xdeadbeef);
    Result = GetLocaleInfoEx(Name, LOCALE_SNAME, Buffer, ARRAYSIZE(Buffer));
    ok(Result == 0, "%s: length %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: error %lu\n", wine_dbgstr_w(Name), GetLastError());

    SetLastError(0xdeadbeef);
    Result = GetDateFormatEx(Name, DATE_SHORTDATE, &FormatTime, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Result == 0, "%s: date length %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: date error %lu\n", wine_dbgstr_w(Name), GetLastError());
    SetLastError(0xdeadbeef);
    Result = GetTimeFormatEx(Name, 0, &FormatTime, NULL, Buffer, ARRAYSIZE(Buffer));
    ok(Result == 0, "%s: time length %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: time error %lu\n", wine_dbgstr_w(Name), GetLastError());
    SetLastError(0xdeadbeef);
    Result = GetNumberFormatEx(Name, 0, L"1234.5", NULL, Buffer, ARRAYSIZE(Buffer));
    ok(Result == 0, "%s: number length %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: number error %lu\n", wine_dbgstr_w(Name), GetLastError());
    SetLastError(0xdeadbeef);
    Result = GetCurrencyFormatEx(Name, 0, L"1234.5", NULL, Buffer, ARRAYSIZE(Buffer));
    ok(Result == 0, "%s: currency length %d\n", wine_dbgstr_w(Name), Result);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%s: currency error %lu\n", wine_dbgstr_w(Name), GetLastError());
}

START_TEST(UnknownLocale)
{
    WCHAR Buffer[128];
    DWORD Value;
    ULONG i;
    int Result;

    for (i = 0; i < ARRAYSIZE(Locales); i++)
        CheckLocale(&Locales[i]);
    for (i = 0; i < ARRAYSIZE(Formats); i++)
        CheckFormat(&Formats[i]);
    for (i = 0; i < ARRAYSIZE(Collations); i++)
        CheckCollation(&Collations[i]);
    for (i = 0; i < ARRAYSIZE(Lists); i++)
    {
        CheckLists(&Lists[i]);
        CheckCalendar(&Lists[i]);
        CheckNameUsers(&Lists[i]);
    }
    for (i = 0; i < ARRAYSIZE(Malformed); i++)
    {
        CheckMalformed(Malformed[i]);
        CheckMalformedLists(Malformed[i]);
    }

    Result = ResolveLocaleName(L"xx-YY", Buffer, ARRAYSIZE(Buffer));
    ok(Result == 1, "xx-YY resolved with length %d\n", Result);
    ok(Buffer[0] == UNICODE_NULL, "xx-YY resolved to %S\n", Buffer);
    Result = ResolveLocaleName(L"he-US", Buffer, ARRAYSIZE(Buffer));
    ok(Result == 6, "he-US resolved with length %d\n", Result);
    ok(!wcscmp(Buffer, L"he-IL"), "he-US resolved to %S\n", Buffer);

    CheckString(L"he-IL", LOCALE_SENGLISHDISPLAYNAME, L"Hebrew (Israel)");
    Value = LocaleNameToLCID(L"he-IL", 0);
    ok(Value == 0x40d, "he-IL: id %lx\n", Value);
    CheckString(LOCALE_NAME_INVARIANT, LOCALE_SISO639LANGNAME, L"iv");
}
