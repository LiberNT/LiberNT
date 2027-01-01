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
    ok(GetLastError() == ERROR_CANNOT_COPY, "GetUserDefaultLocaleName with 1 character error %lu\n", GetLastError());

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

START_TEST(DefaultLocaleNameBuffers)
{
    WCHAR Expected[LOCALE_NAME_MAX_LENGTH];
    WCHAR Prefix[LOCALE_NAME_MAX_LENGTH];
    WCHAR Name[LOCALE_NAME_MAX_LENGTH + 1];
    INT Counts[3];
    INT FullLength, Length;
    UINT i;

    FullLength = GetUserDefaultLocaleName(Expected, ARRAYSIZE(Expected));
    ok(FullLength > 2 && FullLength <= (INT)ARRAYSIZE(Expected),
       "GetUserDefaultLocaleName returned %d\n", FullLength);
    if (FullLength <= 2 || FullLength > (INT)ARRAYSIZE(Expected)) return;
    ok_eq_int(FullLength, lstrlenW(Expected) + 1);

    Name[0] = L'X';
    SetLastError(0xdeadbeef);
    Length = GetUserDefaultLocaleName(Name, 0);
    ok_eq_int(Length, 0);
    ok_err(ERROR_CANNOT_COPY);
    ok_eq_int(Name[0], L'X');

    SetLastError(0xdeadbeef);
    Length = GetUserDefaultLocaleName(NULL, 0);
    ok_eq_int(Length, 0);
    ok_err(ERROR_CANNOT_COPY);

    Counts[0] = 1;
    Counts[1] = 2;
    Counts[2] = FullLength - 1;
    for (i = 0; i < ARRAYSIZE(Counts); ++i)
    {
        INT Count = Counts[i];

        lstrcpynW(Prefix, Expected, Count);
        lstrcpyW(Name, Expected);
        Name[Count] = L'X';
        Name[Count + 1] = 0;
        SetLastError(0xdeadbeef);
        Length = GetUserDefaultLocaleName(Name, Count);
        ok_eq_int(Length, 0);
        ok_err(ERROR_CANNOT_COPY);
        ok_eq_wstr(Name, Prefix);
        ok_eq_int(Name[Count], L'X');
    }

    Name[0] = 0;
    Name[FullLength] = L'X';
    SetLastError(0xdeadbeef);
    Length = GetUserDefaultLocaleName(Name, FullLength);
    ok_eq_int(Length, FullLength);
    ok_err(0xdeadbeef);
    ok_eq_wstr(Name, Expected);
    ok_eq_int(Name[FullLength], L'X');

    FullLength = GetSystemDefaultLocaleName(Expected, ARRAYSIZE(Expected));
    ok(FullLength > 1 && FullLength <= (INT)ARRAYSIZE(Expected),
       "GetSystemDefaultLocaleName returned %d\n", FullLength);
    if (FullLength <= 1 || FullLength > (INT)ARRAYSIZE(Expected)) return;
    ok_eq_int(FullLength, lstrlenW(Expected) + 1);

    Name[0] = L'X';
    SetLastError(0xdeadbeef);
    Length = GetSystemDefaultLocaleName(Name, 0);
    ok_eq_int(Length, 0);
    ok_err(ERROR_INSUFFICIENT_BUFFER);
    ok_eq_int(Name[0], L'X');

    SetLastError(0xdeadbeef);
    Length = GetSystemDefaultLocaleName(NULL, 0);
    ok_eq_int(Length, 0);
    ok_err(ERROR_INSUFFICIENT_BUFFER);

    Name[0] = 0;
    Name[FullLength] = L'X';
    SetLastError(0xdeadbeef);
    Length = GetSystemDefaultLocaleName(Name, FullLength);
    ok_eq_int(Length, FullLength);
    ok_err(0xdeadbeef);
    ok_eq_wstr(Name, Expected);
    ok_eq_int(Name[FullLength], L'X');

    Counts[0] = 1;
    Counts[1] = FullLength - 2;
    Counts[2] = FullLength - 1;
    for (i = 0; i < ARRAYSIZE(Counts); ++i)
    {
        INT Count = Counts[i];

        if (Count < 1 || (i == 1 && Count == Counts[0])) continue;
        memset(Name, 'X', sizeof(Name));
        memset(Prefix, 'X', sizeof(Prefix));
        if (Count == FullLength - 1) lstrcpynW(Prefix, Expected, Count);
        SetLastError(0xdeadbeef);
        Length = GetSystemDefaultLocaleName(Name, Count);
        ok_eq_int(Length, 0);
        ok_err(ERROR_INSUFFICIENT_BUFFER);
        ok(!memcmp(Name, Prefix, sizeof(Prefix)), "Unexpected buffer contents at length %d\n", Count);
        ok_eq_int(Name[ARRAYSIZE(Prefix)], 0x5858);
    }
}

static UINT SystemLocaleCalls;

static BOOL CALLBACK StopSystemLocaleA(LPSTR Name)
{
    ++SystemLocaleCalls;
    ok_eq_int(lstrlenA(Name), 8);
    return FALSE;
}

static BOOL CALLBACK StopSystemLocaleW(LPWSTR Name)
{
    ++SystemLocaleCalls;
    ok_eq_int(lstrlenW(Name), 8);
    return FALSE;
}

static BOOL CALLBACK StopSystemLocaleEx(LPWSTR Name, DWORD Flags, LPARAM Param)
{
    ++SystemLocaleCalls;
    ok(!!Name, "Expected a locale name\n");
    ok(Param == (LPARAM)&SystemLocaleCalls, "Unexpected callback parameter %p\n", (void *)Param);
    return FALSE;
}

START_TEST(SystemLocaleEnumerationFlags)
{
    static const DWORD InvalidLegacyFlags[] =
    {
        LCID_INSTALLED | LCID_SUPPORTED,
        LCID_INSTALLED | LCID_SUPPORTED | LCID_ALTERNATE_SORTS,
        0x80000000,
        LCID_SUPPORTED | 0x80000000
    };
    static const DWORD ValidLegacyFlags[] =
    {
        0, LCID_INSTALLED, LCID_SUPPORTED, LCID_ALTERNATE_SORTS,
        LCID_INSTALLED | LCID_ALTERNATE_SORTS, LCID_SUPPORTED | LCID_ALTERNATE_SORTS
    };
    static const DWORD InvalidNameFlags[] = {LOCALE_REPLACEMENT, 0x80000000, LOCALE_WINDOWS | 0x80000000};
    static const DWORD ValidNameFlags[] =
    {
        LOCALE_ALL, LOCALE_WINDOWS, LOCALE_ALTERNATE_SORTS, LOCALE_NEUTRALDATA, LOCALE_SPECIFICDATA,
        LOCALE_NEUTRALDATA | LOCALE_SPECIFICDATA
    };
    BOOL Result;
    UINT i;

    for (i = 0; i < ARRAYSIZE(InvalidLegacyFlags); ++i)
    {
        SystemLocaleCalls = 0;
        SetLastError(0xdeadbeef);
        Result = EnumSystemLocalesA(StopSystemLocaleA, InvalidLegacyFlags[i]);
        ok_eq_int(Result, FALSE);
        ok_err(ERROR_INVALID_FLAGS);
        ok_eq_int(SystemLocaleCalls, 0);

        SetLastError(0xdeadbeef);
        Result = EnumSystemLocalesW(StopSystemLocaleW, InvalidLegacyFlags[i]);
        ok_eq_int(Result, FALSE);
        ok_err(ERROR_INVALID_FLAGS);
        ok_eq_int(SystemLocaleCalls, 0);
    }

    for (i = 0; i < ARRAYSIZE(ValidLegacyFlags); ++i)
    {
        SystemLocaleCalls = 0;
        SetLastError(0xdeadbeef);
        Result = EnumSystemLocalesA(StopSystemLocaleA, ValidLegacyFlags[i]);
        ok_eq_int(Result, TRUE);
        ok_err(0xdeadbeef);
        ok_eq_int(SystemLocaleCalls, 1);

        SystemLocaleCalls = 0;
        SetLastError(0xdeadbeef);
        Result = EnumSystemLocalesW(StopSystemLocaleW, ValidLegacyFlags[i]);
        ok_eq_int(Result, TRUE);
        ok_err(0xdeadbeef);
        ok_eq_int(SystemLocaleCalls, 1);
    }

    for (i = 0; i < ARRAYSIZE(InvalidNameFlags); ++i)
    {
        SystemLocaleCalls = 0;
        SetLastError(0xdeadbeef);
        Result = EnumSystemLocalesEx(StopSystemLocaleEx, InvalidNameFlags[i], (LPARAM)&SystemLocaleCalls, NULL);
        ok_eq_int(Result, FALSE);
        ok_err(ERROR_INVALID_FLAGS);
        ok_eq_int(SystemLocaleCalls, 0);
    }

    for (i = 0; i < ARRAYSIZE(ValidNameFlags); ++i)
    {
        SystemLocaleCalls = 0;
        SetLastError(0xdeadbeef);
        Result = EnumSystemLocalesEx(StopSystemLocaleEx, ValidNameFlags[i], (LPARAM)&SystemLocaleCalls, NULL);
        ok_eq_int(Result, TRUE);
        ok_err(0xdeadbeef);
        ok_eq_int(SystemLocaleCalls, 1);
    }

    SystemLocaleCalls = 0;
    SetLastError(0xdeadbeef);
    Result = EnumSystemLocalesEx(StopSystemLocaleEx, LOCALE_REPLACEMENT, (LPARAM)&SystemLocaleCalls, &SystemLocaleCalls);
    ok_eq_int(Result, FALSE);
    ok_err(ERROR_INVALID_PARAMETER);
    ok_eq_int(SystemLocaleCalls, 0);
}

typedef struct
{
    UINT Calls;
    DWORD Flags;
} INVARIANT_ENUM_CONTEXT;

static BOOL CALLBACK FindInvariantLocale(LPWSTR Name, DWORD Flags, LPARAM Param)
{
    INVARIANT_ENUM_CONTEXT *Context = (INVARIANT_ENUM_CONTEXT *)Param;

    if (*Name) return TRUE;
    ++Context->Calls;
    Context->Flags = Flags;
    return FALSE;
}

START_TEST(SystemLocaleInvariantEnumeration)
{
    static const struct
    {
        DWORD Filter;
        BOOL IncludesInvariant;
    } Cases[] =
    {
        {LOCALE_ALL, TRUE},
        {LOCALE_WINDOWS, TRUE},
        {LOCALE_NEUTRALDATA, TRUE},
        {LOCALE_SPECIFICDATA, FALSE},
        {LOCALE_ALTERNATE_SORTS, FALSE},
        {LOCALE_SUPPLEMENTAL, FALSE},
        {LOCALE_NEUTRALDATA | LOCALE_SPECIFICDATA, TRUE}
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        INVARIANT_ENUM_CONTEXT Context = {0};
        BOOL Result;

        SetLastError(0xdeadbeef);
        Result = EnumSystemLocalesEx(FindInvariantLocale, Cases[i].Filter, (LPARAM)&Context, NULL);
        ok_eq_int(Result, TRUE);
        ok_err(0xdeadbeef);
        ok_eq_int(Context.Calls, Cases[i].IncludesInvariant);
        ok_eq_hex(Context.Flags, Cases[i].IncludesInvariant ? LOCALE_WINDOWS | LOCALE_SPECIFICDATA : 0);
    }
}

typedef struct
{
    WCHAR Expected[LOCALE_NAME_MAX_LENGTH];
    UINT Calls;
    BOOL Found;
} UI_LANGUAGE_ENUM_CONTEXT;

static BOOL CALLBACK FindUILanguageA(LPSTR Name, LONG_PTR Param)
{
    UI_LANGUAGE_ENUM_CONTEXT *Context = (UI_LANGUAGE_ENUM_CONTEXT *)Param;
    WCHAR WideName[LOCALE_NAME_MAX_LENGTH];
    DWORD Error = GetLastError();
    INT Length;

    ++Context->Calls;
    Length = MultiByteToWideChar(CP_ACP, 0, Name, -1, WideName, ARRAYSIZE(WideName));
    ok(Length > 0, "Could not convert UI language %s\n", Name);
    Context->Found = Length > 0 && !lstrcmpiW(WideName, Context->Expected);
    SetLastError(Error);
    return !Context->Found;
}

static BOOL CALLBACK FindUILanguageW(LPWSTR Name, LONG_PTR Param)
{
    UI_LANGUAGE_ENUM_CONTEXT *Context = (UI_LANGUAGE_ENUM_CONTEXT *)Param;
    DWORD Error = GetLastError();

    ++Context->Calls;
    Context->Found = !lstrcmpiW(Name, Context->Expected);
    SetLastError(Error);
    return !Context->Found;
}

START_TEST(InstalledUILanguageEnumeration)
{
    static const DWORD Flags[] = {0, MUI_LANGUAGE_ID, MUI_LANGUAGE_NAME, MUI_LANGUAGE_ID | MUI_LANGUAGE_NAME, 0x80000000};
    UI_LANGUAGE_ENUM_CONTEXT Context;
    LANGID Language = GetSystemDefaultUILanguage();
    UINT i;
    BOOL Valid, Result;

    for (i = 0; i < ARRAYSIZE(Flags); ++i)
    {
        Valid = i < 3;
        if (Flags[i] == MUI_LANGUAGE_NAME)
        {
            INT Length = LCIDToLocaleName(MAKELCID(Language, SORT_DEFAULT), Context.Expected,
                                          ARRAYSIZE(Context.Expected), LOCALE_ALLOW_NEUTRAL_NAMES);
            ok(Length > 1, "Could not find name for installed UI language %04x\n", Language);
            if (Length <= 1) continue;
        }
        else
        {
            swprintf(Context.Expected, ARRAYSIZE(Context.Expected), L"%04x", (UINT)Language);
        }

        Context.Calls = 0;
        Context.Found = FALSE;
        SetLastError(0xdeadbeef);
        Result = EnumUILanguagesA(FindUILanguageA, Flags[i], (LONG_PTR)&Context);
        ok_eq_int(Result, Valid);
        ok_err(Valid ? 0xdeadbeef : ERROR_INVALID_FLAGS);
        ok_eq_int(Context.Calls > 0, Valid);
        ok_eq_int(Context.Found, Valid);

        Context.Calls = 0;
        Context.Found = FALSE;
        SetLastError(0xdeadbeef);
        Result = EnumUILanguagesW(FindUILanguageW, Flags[i], (LONG_PTR)&Context);
        ok_eq_int(Result, Valid);
        ok_err(Valid ? 0xdeadbeef : ERROR_INVALID_FLAGS);
        ok_eq_int(Context.Calls > 0, Valid);
        ok_eq_int(Context.Found, Valid);
    }
}

static UINT LanguageGroupCalls;

static BOOL CALLBACK CheckLanguageGroupA(LGRPID Group, LPSTR Number, LPSTR Name, DWORD Flags, LONG_PTR Param)
{
    DWORD Expected = IsValidLanguageGroup(Group, LGRPID_INSTALLED) ? LGRPID_INSTALLED : LGRPID_SUPPORTED;

    ++LanguageGroupCalls;
    ok_eq_hex(Flags, Expected);
    ok(Param == (LONG_PTR)&LanguageGroupCalls, "Unexpected callback parameter %p\n", (void *)Param);
    return FALSE;
}

static BOOL CALLBACK CheckLanguageGroupW(LGRPID Group, LPWSTR Number, LPWSTR Name, DWORD Flags, LONG_PTR Param)
{
    DWORD Expected = IsValidLanguageGroup(Group, LGRPID_INSTALLED) ? LGRPID_INSTALLED : LGRPID_SUPPORTED;

    ++LanguageGroupCalls;
    ok_eq_hex(Flags, Expected);
    ok(Param == (LONG_PTR)&LanguageGroupCalls, "Unexpected callback parameter %p\n", (void *)Param);
    return FALSE;
}

START_TEST(LanguageGroupStatus)
{
    const LONG_PTR Param = (LONG_PTR)&LanguageGroupCalls;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = IsValidLanguageGroup(LGRPID_WESTERN_EUROPE, 0);
    ok_eq_int(Result, TRUE);
    ok_err(0xdeadbeef);

    SetLastError(0xdeadbeef);
    Result = IsValidLanguageGroup(0, 0);
    ok_eq_int(Result, FALSE);
    ok_err(0xdeadbeef);

    SetLastError(0xdeadbeef);
    Result = IsValidLanguageGroup(LGRPID_WESTERN_EUROPE, LGRPID_INSTALLED | LGRPID_SUPPORTED);
    ok_eq_int(Result, FALSE);
    ok_err(0xdeadbeef);

    LanguageGroupCalls = 0;
    Result = EnumSystemLanguageGroupsA(CheckLanguageGroupA, LGRPID_SUPPORTED, Param);
    ok_eq_int(Result, TRUE);
    ok_eq_int(LanguageGroupCalls, 1);

    LanguageGroupCalls = 0;
    Result = EnumSystemLanguageGroupsW(CheckLanguageGroupW, LGRPID_SUPPORTED, Param);
    ok_eq_int(Result, TRUE);
    ok_eq_int(LanguageGroupCalls, 1);
}

typedef struct
{
    LGRPID Group;
    UINT Calls;
    UINT Matches;
    LCID Last;
} GROUP_LOCALE_CONTEXT;

static BOOL CALLBACK StopGroupLocaleA(LGRPID Group, LCID Locale, LPSTR Number, LONG_PTR Param)
{
    GROUP_LOCALE_CONTEXT *Context = (GROUP_LOCALE_CONTEXT *)Param;

    ++Context->Calls;
    if (Group == Context->Group && lstrlenA(Number) == 8) ++Context->Matches;
    Context->Last = Locale;
    return FALSE;
}

static BOOL CALLBACK StopGroupLocaleW(LGRPID Group, LCID Locale, LPWSTR Number, LONG_PTR Param)
{
    GROUP_LOCALE_CONTEXT *Context = (GROUP_LOCALE_CONTEXT *)Param;

    ++Context->Calls;
    if (Group == Context->Group && lstrlenW(Number) == 8) ++Context->Matches;
    Context->Last = Locale;
    return FALSE;
}

START_TEST(LanguageGroupLocaleCallbackStop)
{
    const LCID HungarianTechnical = MAKELCID(MAKELANGID(LANG_HUNGARIAN, SUBLANG_DEFAULT), 1);
    const LCID SpanishTraditional = MAKELCID(MAKELANGID(LANG_SPANISH, SUBLANG_SPANISH), SORT_DEFAULT);
    GROUP_LOCALE_CONTEXT Context;
    BOOL Result;

    Context = (GROUP_LOCALE_CONTEXT){.Group = LGRPID_CENTRAL_EUROPE};
    Result = EnumLanguageGroupLocalesA(StopGroupLocaleA, Context.Group, 0, (LONG_PTR)&Context);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Context.Calls, 2);
    ok_eq_int(Context.Matches, 2);
    ok_eq_hex(Context.Last, HungarianTechnical);

    Context = (GROUP_LOCALE_CONTEXT){.Group = LGRPID_CENTRAL_EUROPE};
    Result = EnumLanguageGroupLocalesW(StopGroupLocaleW, Context.Group, 0, (LONG_PTR)&Context);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Context.Calls, 2);
    ok_eq_int(Context.Matches, 2);
    ok_eq_hex(Context.Last, HungarianTechnical);

    Context = (GROUP_LOCALE_CONTEXT){.Group = LGRPID_WESTERN_EUROPE};
    Result = EnumLanguageGroupLocalesA(StopGroupLocaleA, Context.Group, 0, (LONG_PTR)&Context);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Context.Calls, 2);
    ok_eq_int(Context.Matches, 2);
    ok_eq_hex(Context.Last, SpanishTraditional);

    Context = (GROUP_LOCALE_CONTEXT){.Group = LGRPID_WESTERN_EUROPE};
    Result = EnumLanguageGroupLocalesW(StopGroupLocaleW, Context.Group, 0, (LONG_PTR)&Context);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Context.Calls, 2);
    ok_eq_int(Context.Matches, 2);
    ok_eq_hex(Context.Last, SpanishTraditional);

    Context = (GROUP_LOCALE_CONTEXT){.Group = LGRPID_CYRILLIC};
    Result = EnumLanguageGroupLocalesA(StopGroupLocaleA, Context.Group, 0, (LONG_PTR)&Context);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Context.Calls, 1);
    ok_eq_int(Context.Matches, 1);

    Context = (GROUP_LOCALE_CONTEXT){.Group = LGRPID_CYRILLIC};
    Result = EnumLanguageGroupLocalesW(StopGroupLocaleW, Context.Group, 0, (LONG_PTR)&Context);
    ok_eq_int(Result, TRUE);
    ok_eq_int(Context.Calls, 1);
    ok_eq_int(Context.Matches, 1);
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
        {L"fr-FR", 0x040c, L"040c:0000040c"},
        {L"fr-CA", 0x0c0c, L"0c0c:00001009;1009:00001009"},
        {L"fr-CH", 0x100c, L"100c:0000100c;0807:00000807"},
        {L"fr-CM", 0x2c0c, L"2c0c:0000040c"},
    };
    const char *api = get_locale_info_ex ? "GetLocaleInfoEx" : "GetLocaleInfoW";
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR buffer[32];
        int expected = lstrlenW(cases[i].profiles) + 1;
        int ret;
        DWORD error;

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
