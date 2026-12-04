/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for GetLocaleInfo(Ex)
 * PROGRAMMER:      Timo Kreuzer <timo.kreuzer@reactos.org>
 */

#include "precomp.h"

typedef
int
WINAPI
FN_GetLocaleInfoEx(
    _In_opt_ LPCWSTR lpLocaleName,
    _In_ LCTYPE  LCType,
    _Out_opt_ LPWSTR lpLCData,
    _In_ int cchData);

FN_GetLocaleInfoEx* pGetLocaleInfoEx = NULL;

static void Test_GetLocaleInfoW_ErrorClassification(void)
{
    static const struct
    {
        LCID locale;
        const WCHAR *language;
        const WCHAR *country;
        BOOL valid;
    } locales[] =
    {
        {0x0409, L"en", L"US", TRUE},
        {0x0007, L"de", L"DE", TRUE},
        {0x007f, L"iv", L"IV", TRUE},
        {0, NULL, NULL, TRUE},
        {0xffff, NULL, NULL, FALSE},
        {0xffffffff, NULL, NULL, FALSE}
    };
    static const LCTYPE types[] = {LOCALE_SISO639LANGNAME, LOCALE_SISO3166CTRYNAME, 0xffff};
    struct
    {
        BYTE before[8];
        WCHAR value[32];
        BYTE after[8];
    } output, initial;
    unsigned int i, j, repeat;
    const WCHAR *expected;
    DWORD error, expected_error;
    int ret;

    memset(&initial, 0xa5, sizeof(initial));
    for (i = 0; i < sizeof(locales) / sizeof(locales[0]); ++i)
    {
        for (j = 0; j < sizeof(types) / sizeof(types[0]); ++j)
        {
            for (repeat = 0; repeat < 2; ++repeat)
            {
                output = initial;
                SetLastError(0xdeadbeef);
                ret = GetLocaleInfoW(locales[i].locale, types[j], output.value,
                                     sizeof(output.value) / sizeof(output.value[0]));
                error = GetLastError();
                ok(!memcmp(output.before, initial.before, sizeof(output.before)),
                   "locale %lx type %lx repeat %u changed prefix\n", locales[i].locale, types[j], repeat);
                ok(!memcmp(output.after, initial.after, sizeof(output.after)),
                   "locale %lx type %lx repeat %u changed suffix\n", locales[i].locale, types[j], repeat);
                if (!locales[i].valid || j == 2)
                {
                    expected_error = locales[i].valid ? ERROR_INVALID_FLAGS : ERROR_INVALID_PARAMETER;
                    ok(ret == 0, "locale %lx type %lx repeat %u returned %d\n",
                       locales[i].locale, types[j], repeat, ret);
                    ok(error == expected_error, "locale %lx type %lx repeat %u error %lu expected %lu\n",
                       locales[i].locale, types[j], repeat, error, expected_error);
                    ok(!memcmp(output.value, initial.value, sizeof(output.value)),
                       "locale %lx type %lx repeat %u changed failed output\n", locales[i].locale, types[j], repeat);
                    continue;
                }
                expected = j ? locales[i].country : locales[i].language;
                ok(ret > 0 && ret <= (int)(sizeof(output.value) / sizeof(output.value[0])),
                   "locale %lx type %lx repeat %u returned %d\n", locales[i].locale, types[j], repeat, ret);
                ok(error == 0xdeadbeef, "locale %lx type %lx repeat %u error %lu\n",
                   locales[i].locale, types[j], repeat, error);
                if (ret <= 0 || ret > (int)(sizeof(output.value) / sizeof(output.value[0]))) continue;
                ok(output.value[ret - 1] == 0, "locale %lx type %lx repeat %u missing terminator\n",
                   locales[i].locale, types[j], repeat);
                ok(!memcmp(output.value + ret, initial.value + ret, sizeof(output.value) - ret * sizeof(WCHAR)),
                   "locale %lx type %lx repeat %u changed tail\n", locales[i].locale, types[j], repeat);
                if (expected)
                {
                    ok(ret == lstrlenW(expected) + 1, "locale %lx type %lx repeat %u count %d\n",
                       locales[i].locale, types[j], repeat, ret);
                    ok(!memcmp(output.value, expected, (lstrlenW(expected) + 1) * sizeof(WCHAR)),
                       "locale %lx type %lx repeat %u wrong text\n", locales[i].locale, types[j], repeat);
                }
            }
        }
    }
}

static void Test_GetLocaleInfoEx(void)
{
    HMODULE hmodKernel32;
    int Ret;
    ULONG CodePage;

    hmodKernel32 = GetModuleHandleW(L"kernel32.dll");
    pGetLocaleInfoEx = (FN_GetLocaleInfoEx*)GetProcAddress(hmodKernel32, "GetLocaleInfoEx");
    if (pGetLocaleInfoEx == NULL)
    {
        skip("GetLocaleInfoEx not found in kernel32.dll\n");
        return;
    }

    // Test normal usage
    Ret = pGetLocaleInfoEx(L"en-US",
                           LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                           (WCHAR*)&CodePage,
                           sizeof(DWORD) / sizeof(WCHAR));
    ok_eq_int(Ret, 2);
    ok_eq_long(CodePage, 1252ul);

    // Test with neutral locale
    Ret = pGetLocaleInfoEx(L"en",
                           LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                           NULL,
                           0);
    ok_eq_int(Ret, 2);
    ok_eq_long(CodePage, 1252ul);

    // Test with NULL locale name
    CodePage = 0xdeadbeef;
    Ret = pGetLocaleInfoEx(NULL,
                           LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&CodePage,
                           sizeof(DWORD) /sizeof(WCHAR));
    ok_eq_int(Ret, 2);
    ok_eq_long(CodePage, 1252ul);

    // Test with empty locale name
    CodePage = 0xdeadbeef;
    Ret = pGetLocaleInfoEx(L"",
                           LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&CodePage,
                           sizeof(DWORD) /sizeof(WCHAR));
    ok_eq_int(Ret, 2);
    ok_eq_long(CodePage, 1252ul);

    // Test with invalid locale name
    CodePage = 0xdeadbeef;
    Ret = pGetLocaleInfoEx(L"invalid",
                           LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&CodePage,
                           sizeof(DWORD) /sizeof(WCHAR));
    ok_eq_int(Ret, 0);
    ok_eq_long(GetLastError(), (ULONG)ERROR_INVALID_PARAMETER);
    ok(CodePage == 0xdeadbeef, "CodePage should not have been modified: %lx\n", CodePage);

}

typedef int (WINAPI *FN_LocaleNameFunc)(LPWSTR, int);
typedef int (WINAPI *FN_LCIDToLocaleName)(LCID, LPWSTR, int, DWORD);

static void Test_ConsoleFallbackName(void)
{
    static const struct
    {
        const WCHAR *locale;
        const WCHAR *fallback;
    } tests[] =
    {
        { L"ar-SA", L"en" },
        { L"hi-IN", L"en" },
        { L"he-IL", L"en" },
        { L"th-TH", L"en" },
        { L"fa-IR", L"en" },
        { L"ar-MA", L"fr" },
        { L"en-US", L"en-US" },
        { L"fr-FR", L"fr-FR" },
        { L"de-DE", L"de-DE" },
        { L"ja-JP", L"ja-JP" },
        { L"ru-RU", L"ru-RU" },
    };
    WCHAR buffer[86];
    char bufferA[86];
    unsigned int i;
    int ret;

    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
    {
        memset(buffer, 0xcc, sizeof(buffer));
        SetLastError(0xdeadbeef);
        ret = pGetLocaleInfoEx(tests[i].locale, LOCALE_SCONSOLEFALLBACKNAME, buffer, sizeof(buffer) / sizeof(buffer[0]));
        ok(ret == lstrlenW(tests[i].fallback) + 1, "%S: console fallback returned %d, error %lu\n",
           tests[i].locale, ret, GetLastError());
        ok(ret && !lstrcmpW(buffer, tests[i].fallback), "%S: console fallback %S, expected %S\n",
           tests[i].locale, ret ? buffer : L"(none)", tests[i].fallback);
    }

    SetLastError(0xdeadbeef);
    ret = pGetLocaleInfoEx(L"ar-SA", LOCALE_SCONSOLEFALLBACKNAME, NULL, 0);
    ok(ret == 3, "ar-SA console fallback size query returned %d, error %lu\n", ret, GetLastError());
    ok(GetLastError() == 0xdeadbeef, "ar-SA console fallback size query changed the error to %lu\n", GetLastError());

    memset(buffer, 0xcc, sizeof(buffer));
    SetLastError(0xdeadbeef);
    ret = pGetLocaleInfoEx(L"ar-SA", LOCALE_SCONSOLEFALLBACKNAME, buffer, 2);
    ok(ret == 0, "ar-SA console fallback with 2 characters returned %d\n", ret);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "ar-SA console fallback with 2 characters error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ret = pGetLocaleInfoEx(L"ar-SA", LOCALE_SCONSOLEFALLBACKNAME, NULL, 4);
    ok(ret == 0, "ar-SA console fallback into NULL returned %d\n", ret);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "ar-SA console fallback into NULL error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ret = pGetLocaleInfoEx(L"ar-SA", LOCALE_SCONSOLEFALLBACKNAME, buffer, -1);
    ok(ret == 0, "ar-SA console fallback with -1 characters returned %d\n", ret);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "ar-SA console fallback with -1 characters error %lu\n", GetLastError());

    memset(buffer, 0xcc, sizeof(buffer));
    ret = GetLocaleInfoW(MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_SAUDI_ARABIA), SORT_DEFAULT),
                         LOCALE_SCONSOLEFALLBACKNAME, buffer, sizeof(buffer) / sizeof(buffer[0]));
    ok(ret == 3 && !lstrcmpW(buffer, L"en"), "GetLocaleInfoW 0401 console fallback returned %d %S\n",
       ret, ret ? buffer : L"(none)");

    memset(bufferA, 0xcc, sizeof(bufferA));
    ret = GetLocaleInfoA(MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_SAUDI_ARABIA), SORT_DEFAULT),
                         LOCALE_SCONSOLEFALLBACKNAME, bufferA, sizeof(bufferA));
    ok(ret == 3 && !lstrcmpA(bufferA, "en"), "GetLocaleInfoA 0401 console fallback returned %d %s\n",
       ret, ret ? bufferA : "(none)");

    memset(buffer, 0xcc, sizeof(buffer));
    ret = GetLocaleInfoW(MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT),
                         LOCALE_SCONSOLEFALLBACKNAME, buffer, sizeof(buffer) / sizeof(buffer[0]));
    ok(ret == 6 && !lstrcmpW(buffer, L"en-US"), "GetLocaleInfoW 0409 console fallback returned %d %S\n",
       ret, ret ? buffer : L"(none)");

}

static void Test_PersianCalendarType(void)
{
    WCHAR buffer[16];
    DWORD value;
    int ret;

    memset(buffer, 0xcc, sizeof(buffer));
    SetLastError(0xdeadbeef);
    ret = pGetLocaleInfoEx(L"fa-IR", LOCALE_ICALENDARTYPE | LOCALE_NOUSEROVERRIDE, buffer, sizeof(buffer) / sizeof(buffer[0]));
    ok(ret == 3 && !lstrcmpW(buffer, L"22"), "fa-IR calendar type returned %d %S, error %lu\n",
       ret, ret ? buffer : L"(none)", GetLastError());

    value = 0xdeadbeef;
    ret = pGetLocaleInfoEx(L"fa-IR", LOCALE_ICALENDARTYPE | LOCALE_NOUSEROVERRIDE | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&value, sizeof(value) / sizeof(WCHAR));
    ok(ret == 2, "fa-IR calendar type number returned %d\n", ret);
    ok(value == CAL_PERSIAN, "fa-IR calendar type number %lu, expected %u\n", value, CAL_PERSIAN);

    value = 0xdeadbeef;
    ret = GetLocaleInfoW(MAKELCID(MAKELANGID(LANG_PERSIAN, SUBLANG_PERSIAN_IRAN), SORT_DEFAULT),
                         LOCALE_ICALENDARTYPE | LOCALE_NOUSEROVERRIDE | LOCALE_RETURN_NUMBER,
                         (WCHAR *)&value, sizeof(value) / sizeof(WCHAR));
    ok(ret == 2 && value == CAL_PERSIAN, "GetLocaleInfoW 0429 calendar type returned %d %lu\n", ret, value);

    value = 0xdeadbeef;
    ret = GetLocaleInfoA(MAKELCID(MAKELANGID(LANG_PERSIAN, SUBLANG_PERSIAN_IRAN), SORT_DEFAULT),
                         LOCALE_ICALENDARTYPE | LOCALE_NOUSEROVERRIDE | LOCALE_RETURN_NUMBER,
                         (char *)&value, sizeof(value));
    ok(ret == sizeof(value) && value == CAL_PERSIAN, "GetLocaleInfoA 0429 calendar type returned %d %lu\n", ret, value);
}

static void Test_InvalidLCType(void)
{
    static const LCTYPE types[] = { 0x0000, 0x005f, 0x01b0, 0x0e70, 0x1000 };
    WCHAR buffer[64];
    unsigned int i;
    int ret;

    for (i = 0; i < sizeof(types) / sizeof(types[0]); i++)
    {
        SetLastError(0xdeadbeef);
        ret = GetLocaleInfoW(MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT), types[i],
                             buffer, sizeof(buffer) / sizeof(buffer[0]));
        ok(ret == 0, "GetLocaleInfoW type %04lx returned %d\n", types[i], ret);
        ok(GetLastError() == ERROR_INVALID_FLAGS, "GetLocaleInfoW type %04lx error %lu\n", types[i], GetLastError());

        SetLastError(0xdeadbeef);
        ret = pGetLocaleInfoEx(L"en-US", types[i], buffer, sizeof(buffer) / sizeof(buffer[0]));
        ok(ret == 0, "GetLocaleInfoEx type %04lx returned %d\n", types[i], ret);
        ok(GetLastError() == ERROR_INVALID_FLAGS, "GetLocaleInfoEx type %04lx error %lu\n", types[i], GetLastError());
    }
}

static void Test_DefaultLocaleNames(void)
{
    HMODULE hmodKernel32 = GetModuleHandleW(L"kernel32.dll");
    FN_LocaleNameFunc pGetUserDefaultLocaleName = (FN_LocaleNameFunc)GetProcAddress(hmodKernel32, "GetUserDefaultLocaleName");
    FN_LocaleNameFunc pGetSystemDefaultLocaleName = (FN_LocaleNameFunc)GetProcAddress(hmodKernel32, "GetSystemDefaultLocaleName");
    FN_LCIDToLocaleName pLCIDToLocaleName = (FN_LCIDToLocaleName)GetProcAddress(hmodKernel32, "LCIDToLocaleName");
    WCHAR name[86], expected[86];
    int ret, expected_ret;

    if (!pGetUserDefaultLocaleName || !pGetSystemDefaultLocaleName || !pLCIDToLocaleName)
    {
        skip("default locale name functions not found in kernel32.dll\n");
        return;
    }

    expected_ret = pLCIDToLocaleName(GetUserDefaultLCID(), expected, sizeof(expected) / sizeof(expected[0]), 0);
    ok(expected_ret > 1, "LCIDToLocaleName(user default) returned %d\n", expected_ret);
    memset(name, 0xcc, sizeof(name));
    SetLastError(0xdeadbeef);
    ret = pGetUserDefaultLocaleName(name, sizeof(name) / sizeof(name[0]));
    ok(ret == expected_ret, "GetUserDefaultLocaleName returned %d, expected %d\n", ret, expected_ret);
    ok(ret == lstrlenW(name) + 1, "GetUserDefaultLocaleName returned %d for %S\n", ret, name);
    ok(!lstrcmpW(name, expected), "GetUserDefaultLocaleName %S, expected %S\n", name, expected);
    ok(GetLastError() == 0xdeadbeef, "GetUserDefaultLocaleName changed the error to %lu\n", GetLastError());

    memset(name, 0xcc, sizeof(name));
    SetLastError(0xdeadbeef);
    ret = pGetUserDefaultLocaleName(name, 1);
    ok(ret == 0, "GetUserDefaultLocaleName with 1 character returned %d\n", ret);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "GetUserDefaultLocaleName with 1 character error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ret = pGetUserDefaultLocaleName(NULL, sizeof(name) / sizeof(name[0]));
    ok(ret == 0, "GetUserDefaultLocaleName(NULL) returned %d\n", ret);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "GetUserDefaultLocaleName(NULL) error %lu\n", GetLastError());

    expected_ret = pLCIDToLocaleName(GetSystemDefaultLCID(), expected, sizeof(expected) / sizeof(expected[0]), 0);
    ok(expected_ret > 1, "LCIDToLocaleName(system default) returned %d\n", expected_ret);
    memset(name, 0xcc, sizeof(name));
    SetLastError(0xdeadbeef);
    ret = pGetSystemDefaultLocaleName(name, sizeof(name) / sizeof(name[0]));
    ok(ret == expected_ret, "GetSystemDefaultLocaleName returned %d, expected %d\n", ret, expected_ret);
    ok(ret == lstrlenW(name) + 1, "GetSystemDefaultLocaleName returned %d for %S\n", ret, name);
    ok(!lstrcmpW(name, expected), "GetSystemDefaultLocaleName %S, expected %S\n", name, expected);

    memset(name, 0xcc, sizeof(name));
    SetLastError(0xdeadbeef);
    ret = pGetSystemDefaultLocaleName(name, 1);
    ok(ret == 0, "GetSystemDefaultLocaleName with 1 character returned %d\n", ret);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "GetSystemDefaultLocaleName with 1 character error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ret = pGetSystemDefaultLocaleName(NULL, sizeof(name) / sizeof(name[0]));
    ok(ret == 0, "GetSystemDefaultLocaleName(NULL) returned %d\n", ret);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "GetSystemDefaultLocaleName(NULL) error %lu\n", GetLastError());
}

static void Test_SetLocaleInfoVisible(void)
{
    WCHAR saved[16], value[16];
    char valueA[16];
    int ret;
    BOOL set;

    ret = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLIST, saved, sizeof(saved) / sizeof(saved[0]));
    ok(ret > 0, "GetLocaleInfoW(LOCALE_SLIST) returned %d, error %lu\n", ret, GetLastError());
    if (ret <= 0)
        return;

    set = SetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_SLIST, "|");
    ok(set, "SetLocaleInfoA(LOCALE_SLIST) failed, error %lu\n", GetLastError());
    if (set)
    {
        ret = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLIST, value, sizeof(value) / sizeof(value[0]));
        ok(ret == 2 && !lstrcmpW(value, L"|"), "GetLocaleInfoW after SetLocaleInfoA returned %d %S\n",
           ret, ret ? value : L"(none)");
        ret = GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_SLIST, valueA, sizeof(valueA));
        ok(ret == 2 && !lstrcmpA(valueA, "|"), "GetLocaleInfoA after SetLocaleInfoA returned %d %s\n",
           ret, ret ? valueA : "(none)");
        ret = pGetLocaleInfoEx(NULL, LOCALE_SLIST, value, sizeof(value) / sizeof(value[0]));
        ok(ret == 2 && !lstrcmpW(value, L"|"), "GetLocaleInfoEx after SetLocaleInfoA returned %d %S\n",
           ret, ret ? value : L"(none)");
    }

    set = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLIST, saved);
    ok(set, "SetLocaleInfoW(LOCALE_SLIST) restore failed, error %lu\n", GetLastError());
    ret = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLIST, value, sizeof(value) / sizeof(value[0]));
    ok(ret == lstrlenW(saved) + 1 && !lstrcmpW(value, saved), "GetLocaleInfoW after restore returned %d %S\n",
       ret, ret ? value : L"(none)");
}

typedef struct _DATE_FORMAT_LIST
{
    UINT Count;
    WCHAR Formats[16][80];
} DATE_FORMAT_LIST;

static BOOL CALLBACK CollectGregorianFormat(LPWSTR Format, CALID Calendar, LPARAM Param)
{
    DATE_FORMAT_LIST *List = (DATE_FORMAT_LIST *)Param;

    if (Calendar == CAL_GREGORIAN && List->Count < ARRAYSIZE(List->Formats))
        wcscpy_s(List->Formats[List->Count++], ARRAYSIZE(List->Formats[0]), Format);
    return TRUE;
}

static void CheckJapaneseFormats(LPCWSTR Locale, DWORD Flags, LCTYPE Type, const LPCWSTR *Expected, UINT Count)
{
    DATE_FORMAT_LIST List = { 0 };
    WCHAR Value[80];
    UINT i;

    Value[0] = UNICODE_NULL;
    pGetLocaleInfoEx(Locale, Type | LOCALE_NOUSEROVERRIDE, Value, ARRAYSIZE(Value));
    ok(!wcscmp(Value, Expected[0]), "%ls %#lx: %s\n", Locale, Type, wine_dbgstr_w(Value));

    ok(EnumDateFormatsExEx(CollectGregorianFormat, Locale, Flags, (LPARAM)&List),
       "EnumDateFormatsExEx(%ls, %#lx) failed with %lu\n", Locale, Flags, GetLastError());
    ok(List.Count == Count, "%ls %#lx: %u Gregorian formats\n", Locale, Flags, List.Count);
    for (i = 0; i < min(List.Count, Count); i++)
    {
        ok(!wcscmp(List.Formats[i], Expected[i]), "%ls %#lx format %u: %s\n",
           Locale, Flags, i, wine_dbgstr_w(List.Formats[i]));
    }
}

static void Test_JapaneseDateFormats(void)
{
    static const LPCWSTR ShortDates[] =
    {
        L"yyyy/MM/dd", L"yy/MM/dd", L"yy/M/d", L"yyyy/M/d", L"yyyy-MM-dd"
    };
    static const LPCWSTR LongDates[] =
    {
        L"yyyy'\x5e74'M'\x6708'd'\x65e5'", L"yyyy'\x5e74'MM'\x6708'dd'\x65e5'",
        L"yyyy'\x5e74'M'\x6708'd'\x65e5 'dddd", L"yyyy'\x5e74'MM'\x6708'dd'\x65e5 'dddd",
        L"yyyy'\x5e74'MMM'\x6708'd'\x65e5'", L"yyyy'\x5e74'MMM'\x6708'd'\x65e5 'dddd",
        L"yyyy'\x5e74'MMMMd'\x65e5'", L"yyyy'\x5e74'MMMMd'\x65e5 'dddd"
    };
    static const LPCWSTR YearMonths[] =
    {
        L"yyyy'\x5e74'M'\x6708'", L"yyyy'\x5e74'MMM'\x6708'", L"yyyy'\x5e74'MMMM"
    };
    static const LPCWSTR Locales[] = { L"ja-JP", L"ja" };
    static const SYSTEMTIME Date = { 2026, 11, 0, 5, 0, 0, 0, 0 };
    WCHAR Buffer[80];
    UINT i;

    for (i = 0; i < ARRAYSIZE(Locales); i++)
    {
        CheckJapaneseFormats(Locales[i], DATE_SHORTDATE, LOCALE_SSHORTDATE, ShortDates, ARRAYSIZE(ShortDates));
        CheckJapaneseFormats(Locales[i], DATE_LONGDATE, LOCALE_SLONGDATE, LongDates, ARRAYSIZE(LongDates));
        CheckJapaneseFormats(Locales[i], DATE_YEARMONTH, LOCALE_SYEARMONTH, YearMonths, ARRAYSIZE(YearMonths));
    }

    Buffer[0] = UNICODE_NULL;
    GetDateFormatEx(L"ja-JP", DATE_LONGDATE | LOCALE_NOUSEROVERRIDE, &Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(!wcscmp(Buffer, L"2026\x5e74" L"11\x6708" L"5\x65e5"), "Long date %s\n", wine_dbgstr_w(Buffer));
    Buffer[0] = UNICODE_NULL;
    GetDateFormatEx(L"ja-JP", DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, &Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(!wcscmp(Buffer, L"2026/11/05"), "Short date %s\n", wine_dbgstr_w(Buffer));
}

#undef GetLocaleInfo
START_TEST(GetLocaleInfo)
{
    Test_GetLocaleInfoW_ErrorClassification();
    Test_GetLocaleInfoEx();
    if (!pGetLocaleInfoEx)
        return;
    Test_ConsoleFallbackName();
    Test_PersianCalendarType();
    Test_InvalidLCType();
    Test_DefaultLocaleNames();
    Test_SetLocaleInfoVisible();
}

static void Test_GetLocaleKeyboardProfiles(FN_GetLocaleInfoEx *get_locale_info_ex)
{
    static const struct
    {
        const WCHAR *name;
        LCID lcid;
        const WCHAR *profiles;
    } cases[] =
    {
        {L"en-US", 0x0409, L"0409:00000409"},
        {L"en-AU", 0x0c09, L"0c09:00000409"},
        {L"en-CA", 0x1009, L"1009:00000409"},
        {L"en-GB", 0x0809, L"0809:00000809"},
        {L"en-IE", 0x1809, L"1809:00001809"},
        {L"en-NZ", 0x1409, L"1409:00001409"},
        {L"fr-FR", 0x040c, L"040c:0000040c"},
        {L"fr-CA", 0x0c0c, L"0c0c:00001009;1009:00001009"},
        {L"fr-CH", 0x100c, L"100c:0000100c;0807:00000807"},
        {L"fr-CM", 0x2c0c, L"2c0c:0000040c"},
        {L"fr-LU", 0x140c, L"140c:0000100C;140c:0000040c"},
        {L"fr-MC", 0x180c, L"180c:0000040c"},
        {L"fr-RE", 0x200c, L"200c:0000040c"},
        {L"fr-CD", 0x240c, L"240c:0000040c"},
        {L"fr-SN", 0x280c, L"280c:0000040c"},
        {L"fr-CI", 0x300c, L"300c:0000040c"},
        {L"fr-ML", 0x340c, L"340c:0000040c"},
        {L"fr-MA", 0x380c, L"380c:0000040c"},
        {L"fr-HT", 0x3c0c, L"3c0c:0000040c"},
        {L"fr-DZ", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-TN", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-BF", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-BJ", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-NE", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-TG", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-GA", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-CG", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-GN", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-GP", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-MQ", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-YT", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-PF", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"fr-NC", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"de-DE", 0x0407, L"0407:00000407"},
        {L"fi-FI", 0x040b, L"040b:0000040b"},
        {L"es-ES", 0x0c0a, L"0c0a:0000040a"},
        {L"pl-PL", 0x0415, L"0415:00000415"},
        {L"da-DK", 0x0406, L"0406:00000406;0409:00000406"},
        {L"it-IT", 0x0410, L"0410:00000410"},
        {L"sv-SE", 0x041d, L"041d:0000041d"},
        {L"de-CH", 0x0807, L"0807:00000807;100C:0000100C"},
        {L"de-AT", 0x0c07, L"0c07:00000407"},
        {L"cs-CZ", 0x0405, L"0405:00000405"},
        {L"sk-SK", 0x041b, L"041b:0000041b"},
        {L"hu-HU", 0x040e, L"040e:0000040e"},
        {L"pt-BR", 0x0416, L"0416:00000416"},
        {L"pt-PT", 0x0816, L"0816:00000816"},
        {L"tr-TR", 0x041f, L"041f:0000041f"},
        {L"el-GR", 0x0408, L"0408:00000408;0409:00000409"},
        {L"ro-RO", 0x0418, L"0418:00010418"},
        {L"uk-UA", 0x0422, L"0422:00020422;0409:00000409"},
        {L"nb-NO", 0x0414, L"0414:00000414"},
        {L"fo-FO", 0x0438, L"0438:00000406"},
        {L"kl-GL", 0x046f, L"046f:00000406"},
        {L"nn-NO", 0x0814, L"0814:00000414"},
        {L"sv-FI", 0x081d, L"081d:0000041d"},
        {L"se-FI", 0x0c3b, L"0c3b:0001083b"},
        {L"se-NO", 0x043b, L"043b:0000043b"},
        {L"se-SE", 0x083b, L"083b:0000083b"},
        {L"sma-NO", 0x183b, L"183b:0000043b"},
        {L"sma-SE", 0x1c3b, L"1c3b:0000083b"},
        {L"smj-NO", 0x103b, L"103b:0000043b"},
        {L"smj-SE", 0x143b, L"143b:0000083b"},
        {L"smn-FI", 0x243b, L"243b:0001083b"},
        {L"sms-FI", 0x203b, L"203b:0001083b"},
        {L"is-IS", 0x040f, L"040f:0000040f"},
        {L"sl-SI", 0x0424, L"0424:00000424"},
        {L"hr-HR", 0x041a, L"041a:0000041a"},
        {L"et-EE", 0x0425, L"0425:00000425"},
        {L"es-MX", 0x080a, L"080a:0000080a"},
        {L"ru-RU", 0x0419, L"0419:00000419;0409:00000409"},
        {L"bg-BG", 0x0402, L"0402:00030402;0409:00020409"},
        {L"sq-AL", 0x041c, L"041c:0000041c"},
        {L"be-BY", 0x0423, L"0423:00000423;0409:00000409;0419:00000419"},
        {L"lt-LT", 0x0427, L"0427:00010427"},
        {L"nl-NL", 0x0413, L"0413:00020409"},
        {L"nl-BE", 0x0813, L"0813:00000813"},
        {L"lb-LU", 0x046e, L"046e:0000046e"},
        {L"de-LI", 0x1407, L"1407:00000807"},
        {L"de-LU", 0x1007, L"1007:00000407"},
        {L"de-BE", LOCALE_CUSTOM_UNSPECIFIED, L"080c:0000080c"},
        {L"it-CH", 0x0810, L"0810:0000100c;0810:00000410"},
        {L"it-SM", LOCALE_CUSTOM_UNSPECIFIED, L"0410:00000410"},
        {L"rm-CH", 0x0417, L"0417:00000807"},
        {L"gsw-CH", LOCALE_CUSTOM_UNSPECIFIED, L"0807:00000807"},
        {L"gsw-FR", 0x0484, L"0484:0000040c"},
        {L"gsw-LI", LOCALE_CUSTOM_UNSPECIFIED, L"0807:00000807"},
        {L"nl-SR", LOCALE_CUSTOM_UNSPECIFIED, L"0409:00020409"},
        {L"nl-AW", LOCALE_CUSTOM_UNSPECIFIED, L"0409:00020409"},
        {L"nl-CW", LOCALE_CUSTOM_UNSPECIFIED, L"0409:00020409"},
        {L"nl-SX", LOCALE_CUSTOM_UNSPECIFIED, L"0409:00020409"},
        {L"nl-BQ", LOCALE_CUSTOM_UNSPECIFIED, L"0409:00020409"},
        {L"fy-NL", 0x0462, L"0462:00020409"},
        {L"fr-BE", 0x080c, L"080c:0000080c"},
        {L"ar-SA", 0x0401, L"0401:00000401;0409:00000409"},
        {L"th-TH", 0x041e, L"041e:0000041e;0409:00000409"},
        {L"es-AR", 0x2c0a, L"2c0a:0000080a"},
        {L"es-CL", 0x340a, L"340a:0000080a"},
        {L"es-CO", 0x240a, L"240a:0000080a"},
        {L"es-PE", 0x280a, L"280a:0000080a"},
        {L"es-UY", 0x380a, L"380a:0000080a"},
        {L"es-EC", 0x300a, L"300a:0000080a"},
        {L"es-VE", 0x200a, L"200a:0000080a"},
        {L"es-BO", 0x400a, L"400a:0000080a"},
        {L"es-PY", 0x3c0a, L"3c0a:0000080a"},
        {L"es-GT", 0x100a, L"100a:0000080a"},
        {L"es-CR", 0x140a, L"140a:0000080a"},
        {L"es-PA", 0x180a, L"180a:0000080a"},
        {L"es-HN", 0x480a, L"480a:0000080a"},
        {L"es-SV", 0x440a, L"440a:0000080a"},
        {L"es-NI", 0x4c0a, L"4c0a:0000080a"},
        {L"es-DO", 0x1c0a, L"1c0a:0000080a"},
        {L"chr-Cher-US", 0x045c, L"045c:0000045c;045c:0001045c;0409:00000409"},
        {L"iu-Cans-CA", 0x045d, L"045d:0001045d;1009:00000409"},
        {L"iu-Latn-CA", 0x085d, L"085d:0000085d;1009:00000409"},
        {L"haw-US", 0x0475, L"0475:00000475;0409:00000409"},
        {L"quz-BO", 0x046b, L"046b:0000080a"},
        {L"quz-EC", 0x086b, L"086b:0000080a"},
        {L"quz-PE", 0x0c6b, L"0c6b:0000080a"},
        {L"quc-Latn-GT", 0x0486, L"0486:0000080a"},
        {L"arn-CL", 0x047a, L"047a:0000080a"},
        {L"moh-CA", 0x047c, L"047c:00000409"},
        {L"ca-ES", 0x0403, L"0403:0000040a"},
        {L"ca-ES-valencia", 0x0803, L"0803:0000040a"},
        {L"ca-AD", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"ca-FR", LOCALE_CUSTOM_UNSPECIFIED, L"040c:0000040c"},
        {L"ca-IT", LOCALE_CUSTOM_UNSPECIFIED, L"0410:00000410"},
        {L"eu-ES", 0x042d, L"042d:0000040a"},
        {L"gl-ES", 0x0456, L"0456:0000040a"},
        {L"ast-ES", LOCALE_CUSTOM_UNSPECIFIED, L"040a:0000040a"},
        {L"oc-FR", 0x0482, L"0482:0000040c"},
        {L"co-FR", 0x0483, L"0483:0000040c"},
        {L"es-CU", 0x5c0a, L"080a:0000080a"},
        {L"es-GQ", LOCALE_CUSTOM_UNSPECIFIED, L"080a:0000080a"},
        {L"es-PR", 0x500a, L"500a:0000080a"},
        {L"es-US", 0x540a, L"540a:0000080a;0409:00000409"},
        {L"es-419", 0x580a, L"580a:0000080a"},
        {L"pt-AO", LOCALE_CUSTOM_UNSPECIFIED, L"0816:00000816"},
        {L"pt-CV", LOCALE_CUSTOM_UNSPECIFIED, L"0816:00000816"},
        {L"pt-GW", LOCALE_CUSTOM_UNSPECIFIED, L"0816:00000816"},
        {L"pt-MO", LOCALE_CUSTOM_UNSPECIFIED, L"0816:00000816"},
        {L"pt-MZ", LOCALE_CUSTOM_UNSPECIFIED, L"0816:00000816"},
        {L"pt-ST", LOCALE_CUSTOM_UNSPECIFIED, L"0816:00000816"},
        {L"pt-TL", LOCALE_CUSTOM_UNSPECIFIED, L"0816:00000816"},
        {L"lv-LV", 0x0426, L"0426:00020426"},
        {L"mk-MK", 0x042f, L"042f:0001042f;0409:00000409"},
        {L"ka-GE", 0x0437, L"0437:00010437;0409:00000409"},
        {L"hy-AM", 0x042b, L"042b:0002042b;042b:0003042b;0419:00000419"},
        {L"fa-IR", 0x0429, L"0429:00000429;0429:00050429;0409:00000409"},
        {L"az-Latn-AZ", 0x042c, L"042c:0000042c;082c:0000082c;0409:00000409"},
        {L"az-Cyrl-AZ", 0x082c, L"082c:0000082c;042c:0000042c;0409:00000409"},
        {L"kk-KZ", 0x043f, L"043f:0000043f;0409:00000409"},
        {L"uz-Latn-UZ", 0x0443, L"0443:00000409"},
        {L"uz-Cyrl-UZ", 0x0843, L"0843:00000843;0443:00000409"},
        {L"tt-RU", 0x0444, L"0444:00010444;0409:00000409;0419:00000419"},
        {L"ky-KG", 0x0440, L"0440:00000440;0409:00000409"},
        {L"mn-MN", 0x0450, L"0450:00000450;0409:00000409"},
        {L"tg-Cyrl-TJ", 0x0428, L"0428:00000428;0409:00000409"},
        {L"tk-TM", 0x0442, L"0442:00000442;0409:00000409"},
        {L"ba-RU", 0x046d, L"046d:0000046d;0419:00000419;0409:00000409"},
        {L"sah-RU", 0x0485, L"0485:00000485;0419:00000419;0409:00000409"},
        {L"bs-Latn-BA", 0x141a, L"141a:0000041a"},
        {L"bs-Cyrl-BA", 0x201a, L"201a:0000201a;141a:0000041a"},
        {L"hr-BA", 0x101a, L"101a:0000041a"},
        {L"sr-Latn-BA", 0x181a, L"181a:0000081a"},
        {L"sr-Cyrl-BA", 0x1c1a, L"1c1a:00000c1a;0409:00000409"},
        {L"sr-Latn-ME", 0x2c1a, L"2c1a:0000081a"},
        {L"sr-Cyrl-ME", 0x301a, L"301a:00000c1a;0409:00020409"},
        {L"sr-Latn-RS", 0x241a, L"241a:0000081a"},
        {L"sr-Cyrl-RS", 0x281a, L"281a:00000c1a;0409:00020409"},
        {L"ar-AE", 0x3801, L"3801:00000401;0409:00000409"},
        {L"ar-BH", 0x3c01, L"3c01:00000401;0409:00000409"},
        {L"ar-DZ", 0x1401, L"1401:00020401;040c:0000040c"},
        {L"ar-EG", 0x0c01, L"0c01:00000401;0409:00000409"},
        {L"ar-IQ", 0x0801, L"0801:00000401;0409:00000409"},
        {L"ar-JO", 0x2c01, L"2c01:00000401;0409:00000409"},
        {L"ar-KW", 0x3401, L"3401:00000401;0409:00000409"},
        {L"ar-LB", 0x3001, L"3001:00000401;0409:00000409"},
        {L"ar-LY", 0x1001, L"1001:00000401;0409:00000409"},
        {L"ar-MA", 0x1801, L"1801:00020401;040c:0000040c"},
        {L"ar-OM", 0x2001, L"2001:00000401;0409:00000409"},
        {L"ar-QA", 0x4001, L"4001:00000401;0409:00000409"},
        {L"ar-SY", 0x2801, L"2801:00000401;0409:00000409"},
        {L"ar-TN", 0x1c01, L"1c01:00020401;040c:0000040c"},
        {L"ar-YE", 0x2401, L"2401:00000401;0409:00000409"},
    };
    const char *api = get_locale_info_ex ? "GetLocaleInfoEx" : "GetLocaleInfoW";
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR buffer[64];
        int expected = lstrlenW(cases[i].profiles) + 1;
        int ret;
        DWORD error;

        if (!get_locale_info_ex && cases[i].lcid == LOCALE_CUSTOM_UNSPECIFIED)
            continue;

        ret = get_locale_info_ex ? get_locale_info_ex(cases[i].name, LOCALE_SKEYBOARDSTOINSTALL, NULL, 0)
                                 : GetLocaleInfoW(cases[i].lcid, LOCALE_SKEYBOARDSTOINSTALL, NULL, 0);
        ok(ret == expected, "%s %S size query returned %d, expected %d\n", api, cases[i].name, ret, expected);

        memset(buffer, 0xcc, sizeof(buffer));
        ret = get_locale_info_ex ? get_locale_info_ex(cases[i].name, LOCALE_SKEYBOARDSTOINSTALL, buffer, expected)
                                 : GetLocaleInfoW(cases[i].lcid, LOCALE_SKEYBOARDSTOINSTALL, buffer, expected);
        ok(ret == expected, "%s %S exact buffer returned %d, expected %d\n", api, cases[i].name, ret, expected);
        ok(ret != expected || !memcmp(buffer, cases[i].profiles, expected * sizeof(WCHAR)),
           "%s %S returned the wrong keyboard profiles\n", api, cases[i].name);
        ok(buffer[expected] == 0xcccc, "%s %S wrote beyond capacity\n", api, cases[i].name);

        SetLastError(0xdeadbeef);
        ret = get_locale_info_ex ? get_locale_info_ex(cases[i].name, LOCALE_SKEYBOARDSTOINSTALL, buffer, expected - 1)
                                 : GetLocaleInfoW(cases[i].lcid, LOCALE_SKEYBOARDSTOINSTALL, buffer, expected - 1);
        error = GetLastError();
        ok(ret == 0 && error == ERROR_INSUFFICIENT_BUFFER, "%s %S short buffer returned %d, error %lu\n",
           api, cases[i].name, ret, error);
    }
}

START_TEST(GetLocaleKeyboardProfiles)
{
    FN_GetLocaleInfoEx *get_locale_info_ex;

    Test_GetLocaleKeyboardProfiles(NULL);
    get_locale_info_ex = (FN_GetLocaleInfoEx *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetLocaleInfoEx");
    if (get_locale_info_ex)
        Test_GetLocaleKeyboardProfiles(get_locale_info_ex);
    else
        skip("GetLocaleInfoEx not found in kernel32.dll\n");
}

START_TEST(GetLocaleDateFormats)
{
    pGetLocaleInfoEx = (FN_GetLocaleInfoEx*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetLocaleInfoEx");
    if (!pGetLocaleInfoEx)
    {
        skip("GetLocaleInfoEx is not available\n");
        return;
    }
    Test_JapaneseDateFormats();
}

START_TEST(GetCherokeeLatinLocaleInfo)
{
    const struct
    {
        const WCHAR *Name;
        const WCHAR *Parent;
        const WCHAR *Region;
        DWORD Neutral;
    } Cases[] =
    {
        {L"chr-Latn", L"chr", L"ZZ", 1},
        {L"chr-Latn-US", L"chr-Latn", L"US", 0},
    };
    unsigned int i, j;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        const struct
        {
            LCTYPE Type;
            const WCHAR *Expected;
        } Fields[] =
        {
            {LOCALE_SNAME, Cases[i].Name},
            {LOCALE_SPARENT, Cases[i].Parent},
            {LOCALE_SSCRIPTS, L"Latn;"},
            {LOCALE_SISO3166CTRYNAME, Cases[i].Region},
            {LOCALE_SSHORTDATE, L"M/d/yyyy"},
            {LOCALE_SLONGDATE, L"dddd, MMMM dd,yyyy"},
            {LOCALE_SKEYBOARDSTOINSTALL, L"045c:0000045c;045c:0001045c;0409:00000409"},
        };
        WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
        LCID Lcid;
        DWORD Number;
        INT Length;

        ok(IsValidLocaleName(Cases[i].Name), "%ls was rejected\n", Cases[i].Name);
        Lcid = LocaleNameToLCID(Cases[i].Name, 0);
        ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);
        Lcid = LocaleNameToLCID(Cases[i].Name, LOCALE_ALLOW_NEUTRAL_NAMES);
        ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);

        for (j = 0; j < ARRAYSIZE(Fields); ++j)
        {
            Name[0] = 0;
            Length = GetLocaleInfoEx(Cases[i].Name, Fields[j].Type, Name, ARRAYSIZE(Name));
            ok(Length == lstrlenW(Fields[j].Expected) + 1 && !lstrcmpiW(Name, Fields[j].Expected),
               "%ls returned %d, %ls for field %#lx, expected %ls\n",
               Cases[i].Name, Length, Name, Fields[j].Type, Fields[j].Expected);
        }

        Number = 0xdeadbeef;
        Length = GetLocaleInfoEx(Cases[i].Name, LOCALE_IDEFAULTLANGUAGE | LOCALE_RETURN_NUMBER,
                                 (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Length == 2 && Number == 0x045c,
           "%ls returned %d, %#lx for the default language\n", Cases[i].Name, Length, Number);
        Number = 0xdeadbeef;
        Length = GetLocaleInfoEx(Cases[i].Name, LOCALE_INEUTRAL | LOCALE_RETURN_NUMBER,
                                 (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Length == 2 && Number == Cases[i].Neutral,
           "%ls returned %d, %lu for neutrality\n", Cases[i].Name, Length, Number);

        Name[0] = 0;
        Length = ResolveLocaleName(Cases[i].Name, Name, ARRAYSIZE(Name));
        ok(Length == 12 && !lstrcmpW(Name, L"chr-Cher-US"),
           "%ls resolved to %d, %ls\n", Cases[i].Name, Length, Name);
    }
}
