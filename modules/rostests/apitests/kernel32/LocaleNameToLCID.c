/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for LocaleNameToLCID
 * PROGRAMMER:      Timo Kreuzer <timo.kreuzer@reactos.org>
 */

#include "precomp.h"

typedef
LCID
WINAPI
FN_LocaleNameToLCID(
    _In_ LPCWSTR lpName,
    _In_ DWORD dwFlags);

FN_LocaleNameToLCID* pLocaleNameToLCID = NULL;

START_TEST(LocaleNameToLCID)
{
    HMODULE hmodKernel32;
    LCID lcid;

    hmodKernel32 = GetModuleHandleW(L"kernel32.dll");
    pLocaleNameToLCID = (FN_LocaleNameToLCID*)GetProcAddress(hmodKernel32, "LocaleNameToLCID");
    if (pLocaleNameToLCID == NULL)
    {
        skip("LocaleNameToLCID not found in kernel32.dll\n");
        return;
    }

    lcid = pLocaleNameToLCID(L"en-US", 0);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT));

    lcid = pLocaleNameToLCID(L"en", 0);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_DEFAULT), SORT_DEFAULT));

    lcid = pLocaleNameToLCID(L"en", LOCALE_ALLOW_NEUTRAL_NAMES);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_NEUTRAL), SORT_DEFAULT));

    // SUBLANG_SPANISH_US is 0x15
    lcid = pLocaleNameToLCID(L"es-US", LOCALE_ALLOW_NEUTRAL_NAMES);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_SPANISH, SUBLANG_SPANISH_US), SORT_DEFAULT));
    lcid = pLocaleNameToLCID(L"es-US", 0);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_SPANISH, SUBLANG_SPANISH_US), SORT_DEFAULT));

    lcid = pLocaleNameToLCID(L"es-419", LOCALE_ALLOW_NEUTRAL_NAMES);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_SPANISH, 0x16), SORT_DEFAULT));
    lcid = pLocaleNameToLCID(L"es-419", 0);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_SPANISH, 0x16), SORT_DEFAULT));

    lcid = pLocaleNameToLCID(L"es-CU", LOCALE_ALLOW_NEUTRAL_NAMES);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_SPANISH, 0x17), SORT_DEFAULT));
    lcid = pLocaleNameToLCID(L"es-CU", 0);
    ok_eq_hex(lcid, MAKELCID(MAKELANGID(LANG_SPANISH, 0x17), SORT_DEFAULT));

    // Special neutral languages:
    static const struct
    {
        const wchar_t* Name;
        LCID Neutral;
        LCID Default;
    } SpecialCases[] =
    {
        { L"az-Cyrl",  0x0742C, 0x0082C }, // -> "az-Cyrl-AZ"
        { L"az-Latn",  0x0782C, 0x0042C }, // -> "az-Latn-AZ"
        { L"ff-Latn",  0x07C67, 0x00867 }, // -> "ff-Latn-SN"
        { L"bs",       0x0781A, 0x0141A }, // -> "bs-Latn-BA"
        { L"bs-Cyrl",  0x0641A, 0x0201A }, // -> "bs-Cyrl-BA"
        { L"bs-Latn",  0x0681A, 0x0141A }, // -> "bs-Latn-BA"
        { L"chr-Cher", 0x07C5C, 0x0045C }, // -> "chr-Cher-US"
        { L"dsb",      0x07C2E, 0x0082E }, // -> "dsb-DE"
        { L"ha-Latn",  0x07C68, 0x00468 }, // -> "ha-Latn-NG"
        { L"iu-Cans",  0x0785D, 0x0045D }, // -> "iu-Cans-CA"
        { L"iu-Latn",  0x07C5D, 0x0085D }, // -> "iu-Latn-CA"
        { L"ku-Arab",  0x07C92, 0x00492 }, // -> "ku-Arab-IQ"
        { L"mn-Cyrl",  0x07850, 0x00450 }, // -> "mn-MN"
        { L"mn-Mong",  0x07C50, 0x00850 }, // -> "mn-Mong-CN"
        { L"nb",       0x07C14, 0x00414 }, // -> "nb-NO"
        { L"nn",       0x07814, 0x00814 }, // -> "nn-NO"
        { L"pa-Arab",  0x07C46, 0x00846 }, // -> "pa-Arab-PK"
        { L"smn",      0x0703B, 0x0243B }, // -> "smn-FI"
        { L"sd-Arab",  0x07C59, 0x00859 }, // -> "sd-Arab-PK"
        { L"sma",      0x0783B, 0x01C3B }, // -> "sma-SE"
        { L"smj",      0x07C3B, 0x0143B }, // -> "smj-SE"
        { L"sms",      0x0743B, 0x0203B }, // -> "sms-FI"
        { L"sr-Cyrl",  0x06C1A, 0x0281A }, // -> "sr-Cyrl-RS"
        { L"sr-Latn",  0x0701A, 0x0241A }, // -> "sr-Latn-RS"
        { L"tg-Cyrl",  0x07C28, 0x00428 }, // -> "tg-Cyrl-TJ"
        { L"tzm-Latn", 0x07C5F, 0x0085F }, // -> "tzm-Latn-DZ"
        { L"tzm-Tfng", 0x0785F, 0x0105F }, // -> "tzm-Tfng-MA"
        { L"uz-Cyrl",  0x07843, 0x00843 }, // -> "uz-Cyrl-UZ"
        { L"uz-Latn",  0x07C43, 0x00443 }, // -> "uz-Latn-UZ"
        { L"zh",       0x07804, 0x00804 }, // -> "zh-CN"
        { L"zh-Hant",  0x07C04, 0x00C04 }, // -> "zh-HK"
    };

    for (ULONG i = 0; i < ARRAYSIZE(SpecialCases); i++)
    {
        lcid = pLocaleNameToLCID(SpecialCases[i].Name, LOCALE_ALLOW_NEUTRAL_NAMES);
        todo_if(is_reactos() && !wcscmp(SpecialCases[i].Name, L"tzm-Tfng"))
        ok(lcid == SpecialCases[i].Neutral,
           "Wrong neutral lcid for '%S': expected 0x%lx, got 0x%lx\n",
           SpecialCases[i].Name, SpecialCases[i].Neutral, lcid);
        lcid = pLocaleNameToLCID(SpecialCases[i].Name, 0);
        todo_if(is_reactos() && !wcscmp(SpecialCases[i].Name, L"tzm-Tfng"))
        ok(lcid == SpecialCases[i].Default,
           "Wrong default lcid for '%S': expected 0x%lx, got 0x%lx\n",
           SpecialCases[i].Name, SpecialCases[i].Default, lcid);
    }

    SetLastError(0xdeadbeef);
    lcid = pLocaleNameToLCID(L"en-", 0);
    ok_eq_hex(lcid, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    lcid = pLocaleNameToLCID(L"american", 0);
    ok_eq_hex(lcid, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    // Test NULL aka LOCALE_NAME_USER_DEFAULT
    lcid = pLocaleNameToLCID(NULL, 0);
    ok_eq_hex(lcid, GetUserDefaultLCID());

    // Test empty string aka LOCALE_NAME_INVARIANT
    lcid = pLocaleNameToLCID(L"", 0);
    ok_eq_hex(lcid, LOCALE_INVARIANT);

    // Test LOCALE_NAME_SYSTEM_DEFAULT
    SetLastError(0xdeadbeef);
    lcid = pLocaleNameToLCID(L"!sys-default-locale", 0);
    ok_eq_hex(lcid, 0);
    ok_err(ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    lcid = pLocaleNameToLCID(L"en-US", 1);
    ok_eq_hex(lcid, 0);
    ok_err(ERROR_INVALID_PARAMETER);

}

START_TEST(LocaleNameAliasToLCID)
{
    static const struct
    {
        const WCHAR *Name;
        LCID Default;
        LCID Neutral;
    } Cases[] =
    {
        { L"chr-US", 0x045c, 0x045c },
        { L"chr-us", 0x045c, 0x045c },
        { L"chr-Cher-US", 0x045c, 0x045c },
        { L"chr-Cher", 0x045c, 0x7c5c },
        { L"de-DE_phoneb", 0x10407, 0x10407 },
    };
    FN_LocaleNameToLCID *Convert;
    UINT i;

    Convert = (FN_LocaleNameToLCID *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                   "LocaleNameToLCID");
    if (!Convert)
    {
        skip("LocaleNameToLCID not found in kernel32.dll\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        LCID Lcid;

        SetLastError(0xdeadbeef);
        Lcid = Convert(Cases[i].Name, 0);
        ok(Lcid == Cases[i].Default, "%ls returned %#lx without flags, expected %#lx\n",
           Cases[i].Name, Lcid, Cases[i].Default);
        ok_err(0xdeadbeef);

        SetLastError(0xdeadbeef);
        Lcid = Convert(Cases[i].Name, LOCALE_ALLOW_NEUTRAL_NAMES);
        ok(Lcid == Cases[i].Neutral, "%ls returned %#lx with neutral names, expected %#lx\n",
           Cases[i].Name, Lcid, Cases[i].Neutral);
        ok_err(0xdeadbeef);
    }
}

START_TEST(LocaleIdToNameFlags)
{
    static const struct
    {
        LCID Id;
        const WCHAR *Specific;
        const WCHAR *Neutral;
    } Cases[] =
    {
        { 0x0009, L"en-US", L"en" },
        { 0x0409, L"en-US", L"en-US" },
    };
    WCHAR Name[LOCALE_NAME_MAX_LENGTH];
    INT Length;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(0xdeadbeef);
        Length = LCIDToLocaleName(Cases[i].Id, Name, ARRAYSIZE(Name), 1);
        ok_eq_int(Length, 0);
        ok_err(ERROR_INVALID_PARAMETER);

        SetLastError(0xdeadbeef);
        Length = LCIDToLocaleName(Cases[i].Id, Name, ARRAYSIZE(Name),
                                  LOCALE_ALLOW_NEUTRAL_NAMES | 1);
        ok_eq_int(Length, 0);
        ok_err(ERROR_INVALID_PARAMETER);

        Name[0] = 0;
        SetLastError(0xdeadbeef);
        Length = LCIDToLocaleName(Cases[i].Id, Name, ARRAYSIZE(Name), 0);
        ok_eq_int(Length, lstrlenW(Cases[i].Specific) + 1);
        ok_err(0xdeadbeef);
        ok_eq_wstr(Name, Cases[i].Specific);

        Name[0] = 0;
        SetLastError(0xdeadbeef);
        Length = LCIDToLocaleName(Cases[i].Id, Name, ARRAYSIZE(Name), LOCALE_ALLOW_NEUTRAL_NAMES);
        ok_eq_int(Length, lstrlenW(Cases[i].Neutral) + 1);
        ok_err(0xdeadbeef);
        ok_eq_wstr(Name, Cases[i].Neutral);
    }

    SetLastError(0xdeadbeef);
    Length = LCIDToLocaleName(0x0409, NULL, 0, 0);
    ok_eq_int(Length, 6);
    ok_err(0xdeadbeef);

    SetLastError(0xdeadbeef);
    Length = LCIDToLocaleName(0x0409, Name, 1, 0);
    ok_eq_int(Length, 0);
    ok_err(ERROR_INSUFFICIENT_BUFFER);
}

START_TEST(LocaleIdToNameBuffer)
{
    static const struct
    {
        LCID Id;
        DWORD Flags;
        INT Count;
        INT ExpectedLength;
        const WCHAR *ExpectedName;
    } Cases[] =
    {
        { 0x0409, 0, 0, 6, L"XXXXXXXX" },
        { 0x0409, 0, 1, 0, L"" },
        { 0x0409, 0, 2, 0, L"e" },
        { 0x0409, 0, 3, 0, L"en" },
        { 0x0409, 0, 5, 0, L"en-U" },
        { 0x0409, 0, 6, 6, L"en-US" },
        { 0x0009, LOCALE_ALLOW_NEUTRAL_NAMES, 2, 0, L"e" },
        { 0x0009, LOCALE_ALLOW_NEUTRAL_NAMES, 3, 3, L"en" },
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        WCHAR Name[] = L"XXXXXXXX";
        INT Length;

        SetLastError(0xdeadbeef);
        Length = LCIDToLocaleName(Cases[i].Id, Name, Cases[i].Count, Cases[i].Flags);
        ok_eq_int(Length, Cases[i].ExpectedLength);
        ok_err(Cases[i].ExpectedLength ? 0xdeadbeef : ERROR_INSUFFICIENT_BUFFER);
        ok_eq_wstr(Name, Cases[i].ExpectedName);
        ok_eq_int(Name[Cases[i].Count], L'X');
    }
}

static void CheckSyntheticLocaleInfo(LPCWSTR Locale, LCTYPE Type, LPCWSTR Expected)
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
    INT Length;

    SetLastError(0xdeadbeef);
    Length = GetLocaleInfoEx(Locale, Type, Name, ARRAYSIZE(Name));
    ok_err(0xdeadbeef);
    ok_eq_int(Length, lstrlenW(Expected) + 1);
    ok_eq_wstr(Name, Expected);
}

static void CheckUnspecifiedLocaleName(LPCWSTR Expected)
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
    INT Length;

    SetLastError(0xdeadbeef);
    Length = LCIDToLocaleName(LOCALE_CUSTOM_UNSPECIFIED, Name, ARRAYSIZE(Name), 0);
    ok_err(0xdeadbeef);
    ok_eq_int(Length, lstrlenW(Expected) + 1);
    ok_eq_wstr(Name, Expected);
}

START_TEST(SyntheticLocaleContext)
{
    WCHAR User[LOCALE_NAME_MAX_LENGTH] = {0};
    WCHAR Alias[LOCALE_NAME_MAX_LENGTH];
    WCHAR Format[128] = {0};
    LCID Lcid;
    BOOL Valid;

    ok(GetUserDefaultLocaleName(User, ARRAYSIZE(User)) > 1,
       "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    CheckUnspecifiedLocaleName(User);

    SetLastError(0xdeadbeef);
    Lcid = LocaleNameToLCID(L"en-XA", 0);
    ok_err(0xdeadbeef);
    ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);
    CheckUnspecifiedLocaleName(L"en-XA");

    SetLastError(0xdeadbeef);
    Lcid = LocaleNameToLCID(L"ZZ_zz", 0);
    ok_err(ERROR_INVALID_PARAMETER);
    ok_eq_hex(Lcid, 0);
    SetLastError(0xdeadbeef);
    Valid = IsValidLocaleName(L"zz_ZZ");
    ok_err(0xdeadbeef);
    ok(!Valid, "IsValidLocaleName accepted an unregistered alias\n");
    SetLastError(0xdeadbeef);
    ok_eq_int(GetLocaleInfoEx(L"zz_ZZ", LOCALE_SNAME, Alias, ARRAYSIZE(Alias)), 0);
    ok_err(ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    Valid = IsValidLocaleName(L"zz-ZZ");
    ok_err(0xdeadbeef);
    ok(Valid, "IsValidLocaleName rejected zz-ZZ\n");
    SetLastError(0xdeadbeef);
    Lcid = LocaleNameToLCID(L"zz_ZZ", 0);
    ok_err(0xdeadbeef);
    ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);
    CheckSyntheticLocaleInfo(L"ZZ_zz", LOCALE_SNAME, L"zz-ZZ");
    CheckSyntheticLocaleInfo(L"zz-ZZ", LOCALE_SPARENT, L"zz");
    CheckSyntheticLocaleInfo(L"en-US-x-fabricam", LOCALE_SPARENT, L"en-US");
    CheckSyntheticLocaleInfo(L"x-private", LOCALE_SPARENT, LOCALE_NAME_INVARIANT);

    ok(GetLocaleInfoEx(LOCALE_NAME_INVARIANT, LOCALE_STIMEFORMAT, Format, ARRAYSIZE(Format)) > 1,
       "GetLocaleInfoEx could not read the invariant time format\n");
    CheckSyntheticLocaleInfo(L"zz-ZZ", LOCALE_STIMEFORMAT, Format);
    ok(GetLocaleInfoEx(L"en-US", LOCALE_STIMEFORMAT, Format, ARRAYSIZE(Format)) > 1,
       "GetLocaleInfoEx could not read the en-US time format\n");
    CheckSyntheticLocaleInfo(L"en-XA", LOCALE_STIMEFORMAT, Format);

    SetLastError(0xdeadbeef);
    Lcid = LocaleNameToLCID(L"en-", 0);
    ok_err(ERROR_INVALID_PARAMETER);
    ok_eq_hex(Lcid, 0);
    CheckUnspecifiedLocaleName(L"en-XA");
}

static void CheckCustomLocaleName(const WCHAR *Expected)
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
    INT Length = GetLocaleInfoW(LOCALE_CUSTOM_UNSPECIFIED, LOCALE_SNAME,
                                Name, ARRAYSIZE(Name));

    ok(Length == lstrlenW(Expected) + 1 && !lstrcmpW(Name, Expected),
       "GetLocaleInfoW returned %d, %ls, expected %ls\n", Length, Name, Expected);
}

static void CheckCustomLocaleInfo(const WCHAR *Expected, const char *ExpectedAnsi)
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
    CHAR AnsiName[LOCALE_NAME_MAX_LENGTH] = {0};
    INT Length;

    CheckCustomLocaleName(Expected);
    Length = LCIDToLocaleName(LOCALE_CUSTOM_UNSPECIFIED, Name, ARRAYSIZE(Name), 0);
    ok(Length == lstrlenW(Expected) + 1 && !lstrcmpW(Name, Expected),
       "LCIDToLocaleName returned %d, %ls, expected %ls\n", Length, Name, Expected);
    Length = GetLocaleInfoA(LOCALE_CUSTOM_UNSPECIFIED, LOCALE_SNAME,
                            AnsiName, ARRAYSIZE(AnsiName));
    ok(Length == lstrlenA(ExpectedAnsi) + 1 && !lstrcmpA(AnsiName, ExpectedAnsi),
       "GetLocaleInfoA returned %d, %s, expected %s\n", Length, AnsiName, ExpectedAnsi);
}

START_TEST(CustomLocaleConversionContext)
{
    WCHAR UserName[LOCALE_NAME_MAX_LENGTH] = {0};
    LCID Lcid;

    ok(GetUserDefaultLocaleName(UserName, ARRAYSIZE(UserName)) != 0,
       "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    CheckCustomLocaleName(UserName);
    SetLastError(0xdeadbeef);
    Lcid = LocaleNameToLCID(L"fr-TN", 1);
    ok_eq_hex(Lcid, 0);
    ok_err(ERROR_INVALID_PARAMETER);
    CheckCustomLocaleName(UserName);

    Lcid = LocaleNameToLCID(L"fr-DZ", 0);
    ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);
    CheckCustomLocaleInfo(L"fr-DZ", "fr-DZ");
    Lcid = LocaleNameToLCID(L"fr-TN", 0);
    ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);
    CheckCustomLocaleName(L"fr-DZ");
    Lcid = LocaleNameToLCID(L"fr-SN", 0);
    ok_eq_hex(Lcid, 0x280c);
    CheckCustomLocaleInfo(L"fr-DZ", "fr-DZ");
}

static DWORD WINAPI QueryCustomLocale(void *Parameter)
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
    INT Length;

    UNREFERENCED_PARAMETER(Parameter);
    SetLastError(0xdeadbeef);
    Length = GetLocaleInfoEx(L"fr-TN", LOCALE_SNAME, NULL, 1);
    ok_eq_int(Length, 0);
    ok_err(ERROR_INVALID_PARAMETER);
    CheckCustomLocaleName(L"fr-TN");
    Length = GetLocaleInfoEx(L"fr-DZ", LOCALE_SNAME, Name, ARRAYSIZE(Name));
    ok(Length == 6 && !lstrcmpW(Name, L"fr-DZ"),
       "Named query returned %d, %ls, expected fr-DZ\n", Length, Name);
    CheckCustomLocaleName(L"fr-TN");
    return 0;
}

START_TEST(CustomLocaleQueryContext)
{
    WCHAR UserName[LOCALE_NAME_MAX_LENGTH] = {0};
    HANDLE Thread;
    DWORD Wait;
    LCID Lcid;

    ok(GetUserDefaultLocaleName(UserName, ARRAYSIZE(UserName)) != 0,
       "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    CheckCustomLocaleName(UserName);

    Thread = CreateThread(NULL, 0, QueryCustomLocale, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    Wait = WaitForSingleObject(Thread, 15000);
    CloseHandle(Thread);
    ok_eq_hex(Wait, WAIT_OBJECT_0);
    if (Wait == WAIT_OBJECT_0)
    {
        CheckCustomLocaleInfo(L"fr-TN", "fr-TN");
        Lcid = LocaleNameToLCID(L"fr-DZ", 0);
        ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);
        CheckCustomLocaleName(L"fr-TN");
    }
}

START_TEST(CustomLocaleValidationContext)
{
    WCHAR UserName[LOCALE_NAME_MAX_LENGTH] = {0};
    BOOL Result;

    ok(GetUserDefaultLocaleName(UserName, ARRAYSIZE(UserName)) != 0,
       "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    CheckCustomLocaleName(UserName);

    SetLastError(0xdeadbeef);
    Result = IsValidLocaleName(L"fr-TN");
    ok(Result, "IsValidLocaleName rejected fr-TN\n");
    ok_err(0xdeadbeef);
    CheckCustomLocaleName(L"fr-TN");

    SetLastError(0xdeadbeef);
    Result = IsValidLocaleName(L"zz-Unknown");
    ok(!Result, "IsValidLocaleName accepted zz-Unknown\n");
    ok_err(0xdeadbeef);
    CheckCustomLocaleName(L"fr-TN");
}

START_TEST(CustomLocaleResolutionContext)
{
    WCHAR UserName[LOCALE_NAME_MAX_LENGTH] = {0};
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
    INT Length;

    ok(GetUserDefaultLocaleName(UserName, ARRAYSIZE(UserName)) != 0,
       "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    CheckCustomLocaleName(UserName);

    SetLastError(0xdeadbeef);
    Length = ResolveLocaleName(L"fr-DZ", NULL, 0);
    ok_eq_int(Length, 6);
    ok_err(0xdeadbeef);
    CheckCustomLocaleName(L"fr-DZ");

    Length = ResolveLocaleName(L"fr-TN", Name, ARRAYSIZE(Name));
    ok(Length == 6 && !lstrcmpW(Name, L"fr-TN"),
       "ResolveLocaleName returned %d, %ls, expected fr-TN\n", Length, Name);
    CheckCustomLocaleName(L"fr-DZ");
}

START_TEST(CustomLocaleFallbackContext)
{
    WCHAR UserName[LOCALE_NAME_MAX_LENGTH] = {0};
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = {0};
    INT Length;

    ok(GetUserDefaultLocaleName(UserName, ARRAYSIZE(UserName)) != 0,
       "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    CheckCustomLocaleName(UserName);

    SetLastError(0xdeadbeef);
    Length = ResolveLocaleName(L"fr-DZ-x-libernt", Name, ARRAYSIZE(Name));
    ok(Length == 6 && !lstrcmpW(Name, L"fr-DZ"),
       "ResolveLocaleName fallback returned %d, %ls, expected fr-DZ\n", Length, Name);
    ok_err(0xdeadbeef);
    CheckCustomLocaleName(L"fr-DZ");
}

START_TEST(CustomLocaleShortBufferContext)
{
    WCHAR UserName[LOCALE_NAME_MAX_LENGTH] = {0};
    WCHAR Name[1];
    INT Length;

    ok(GetUserDefaultLocaleName(UserName, ARRAYSIZE(UserName)) != 0,
       "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    CheckCustomLocaleName(UserName);

    SetLastError(0xdeadbeef);
    Length = ResolveLocaleName(L"fr-TN", Name, ARRAYSIZE(Name));
    ok_eq_int(Length, 0);
    ok_err(ERROR_INSUFFICIENT_BUFFER);
    CheckCustomLocaleName(L"fr-TN");
}

static const SYSTEMTIME CustomLocaleFormatTime = {2026, 4, 5, 17, 17, 6, 7, 0};

static void FormatCustomLocale(LCID Lcid, WCHAR Values[3][64], INT Lengths[3])
{
    Lengths[0] = GetDateFormatW(Lcid, 0, &CustomLocaleFormatTime, L"dddd MMMM",
                                Values[0], ARRAYSIZE(Values[0]));
    Lengths[1] = GetTimeFormatW(Lcid, 0, &CustomLocaleFormatTime, NULL,
                                Values[1], ARRAYSIZE(Values[1]));
    Lengths[2] = GetNumberFormatW(Lcid, 0, L"1234.5", NULL,
                                  Values[2], ARRAYSIZE(Values[2]));
}

START_TEST(CustomLocaleFormattingContext)
{
    static const char *const Formatters[] = {"GetDateFormatW", "GetTimeFormatW", "GetNumberFormatW"};
    static const WCHAR *const Belgian[] = {L"Freitag April", L"17:06:07", L"1.234,50"};
    WCHAR Initial[3][64] = {{0}}, User[3][64] = {{0}}, Custom[3][64] = {{0}};
    WCHAR Other[64] = {0}, Separator[2] = {0};
    CHAR Ansi[64] = {0};
    INT InitialLengths[3], UserLengths[3], CustomLengths[3], Length;
    LCID Lcid;
    unsigned int i;

    FormatCustomLocale(LOCALE_CUSTOM_UNSPECIFIED, Initial, InitialLengths);
    Lcid = LocaleNameToLCID(L"de-BE", 0);
    ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);

    FormatCustomLocale(LOCALE_CUSTOM_UNSPECIFIED, Custom, CustomLengths);
    FormatCustomLocale(LOCALE_USER_DEFAULT, User, UserLengths);
    for (i = 0; i < ARRAYSIZE(Formatters); ++i)
    {
        ok(InitialLengths[i] > 0 && UserLengths[i] == InitialLengths[i] && !lstrcmpW(User[i], Initial[i]),
           "%s user default returned %d, %ls, expected %d, %ls\n",
           Formatters[i], UserLengths[i], User[i], InitialLengths[i], Initial[i]);
        ok(CustomLengths[i] == lstrlenW(Belgian[i]) + 1 && !lstrcmpW(Custom[i], Belgian[i]),
           "%s custom locale returned %d, %ls, expected %ls\n",
           Formatters[i], CustomLengths[i], Custom[i], Belgian[i]);
    }

    Length = GetDateFormatA(LOCALE_CUSTOM_UNSPECIFIED, 0, &CustomLocaleFormatTime, "dddd MMMM",
                             Ansi, ARRAYSIZE(Ansi));
    ok(Length == 14 && !lstrcmpA(Ansi, "Freitag April"),
       "GetDateFormatA custom locale returned %d, %s\n", Length, Ansi);

    Length = GetDateFormatEx(L"fr-DZ", 0, &CustomLocaleFormatTime, L"dddd MMMM",
                             Other, ARRAYSIZE(Other), NULL);
    ok(Length == 15 && !lstrcmpW(Other, L"vendredi avril"),
       "GetDateFormatEx fr-DZ returned %d, %ls\n", Length, Other);
    Other[0] = 0;
    Length = GetTimeFormatEx(L"fr-DZ", 0, &CustomLocaleFormatTime, NULL,
                             Other, ARRAYSIZE(Other));
    ok(Length >= 3 && Length <= ARRAYSIZE(Other) && lstrcmpW(Other, Belgian[1]) && !lstrcmpW(Other + Length - 3, L"PM"),
       "GetTimeFormatEx fr-DZ returned %d, %ls\n", Length, Other);
    Other[0] = 0;
    Length = GetLocaleInfoEx(L"fr-DZ", LOCALE_STHOUSAND, Separator, ARRAYSIZE(Separator));
    ok_eq_int(Length, 2);
    Length = GetNumberFormatEx(L"fr-DZ", 0, L"1234.5", NULL, Other, ARRAYSIZE(Other));
    ok(Length == 9 && Other[0] == L'1' && Other[1] == Separator[0] && !lstrcmpW(Other + 2, L"234,50"),
       "GetNumberFormatEx fr-DZ returned %d, %ls\n", Length, Other);

    CheckCustomLocaleName(L"de-BE");
}

static void CheckThreadLocaleName(LCID Lcid, LPCWSTR Expected)
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH];
    INT Length;

    Length = GetLocaleInfoW(Lcid, LOCALE_SNAME, Name, ARRAYSIZE(Name));
    ok(Length > 0 && !lstrcmpW(Name, Expected),
       "GetLocaleInfoW for %#lx returned %ls, expected %ls\n",
       Lcid, Length > 0 ? Name : L"", Expected);

    Length = LCIDToLocaleName(Lcid, Name, ARRAYSIZE(Name), 0);
    ok(Length > 0 && !lstrcmpW(Name, Expected),
       "LCIDToLocaleName for %#lx returned %ls, expected %ls\n",
       Lcid, Length > 0 ? Name : L"", Expected);
}

START_TEST(CustomLocaleThreadContext)
{
    static const WCHAR Name[] = L"de-BE";
    WCHAR UserName[LOCALE_NAME_MAX_LENGTH] = {0};
    LCID Original = GetThreadLocale();
    LCID User = GetUserDefaultLCID();
    LCID Current;
    DWORD Error;
    BOOL Result;
    INT Length;

    Length = GetUserDefaultLocaleName(UserName, ARRAYSIZE(UserName));
    ok(Length > 1, "GetUserDefaultLocaleName failed with %lu\n", GetLastError());
    ok_eq_hex(ConvertDefaultLocale(LOCALE_CUSTOM_UNSPECIFIED), User);

    SetLastError(0xdeadbeef);
    Result = SetThreadLocale(LOCALE_CUSTOM_UNSPECIFIED);
    Error = GetLastError();
    ok(Result, "SetThreadLocale before name selection failed with %lu\n", Error);
    ok_eq_hex(Error, 0xdeadbeef);
    Current = GetThreadLocale();
    ok_eq_hex(Current, User);
    CheckThreadLocaleName(Current, UserName);
    ok(SetThreadLocale(Original), "Could not restore the initial thread locale\n");

    ok_eq_hex(LocaleNameToLCID(Name, 0), LOCALE_CUSTOM_UNSPECIFIED);
    ok_eq_hex(ConvertDefaultLocale(LOCALE_CUSTOM_UNSPECIFIED), LOCALE_CUSTOM_DEFAULT);

    SetLastError(0xdeadbeef);
    Result = SetThreadLocale(LOCALE_CUSTOM_UNSPECIFIED);
    Error = GetLastError();
    ok(Result, "SetThreadLocale after name selection failed with %lu\n", Error);
    ok_eq_hex(Error, 0xdeadbeef);
    Current = GetThreadLocale();
    ok_eq_hex(Current, LOCALE_CUSTOM_DEFAULT);
    CheckThreadLocaleName(LOCALE_CUSTOM_DEFAULT, UserName);
    CheckThreadLocaleName(LOCALE_CUSTOM_UNSPECIFIED, Name);
    CheckThreadLocaleName(Current, UserName);

    ok(SetThreadLocale(Original), "Could not restore the selected thread locale\n");
    ok_eq_hex(GetThreadLocale(), Original);
}

static void CheckRegionalNativeDigits(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Digits;
        DWORD Mode;
    } Cases[] =
    {
        {L"bn-BD", L"\x09e6\x09e7\x09e8\x09e9\x09ea\x09eb\x09ec\x09ed\x09ee\x09ef", 2},
        {L"kok-Latn-IN", L"\x0966\x0967\x0968\x0969\x096a\x096b\x096c\x096d\x096e\x096f", 1},
        {L"ks-Deva-IN", L"\x0966\x0967\x0968\x0969\x096a\x096b\x096c\x096d\x096e\x096f", 1},
        {L"ku-Arab-IQ", L"\x0660\x0661\x0662\x0663\x0664\x0665\x0666\x0667\x0668\x0669", 0},
        {L"nqo-GN", L"\x07c0\x07c1\x07c2\x07c3\x07c4\x07c5\x07c6\x07c7\x07c8\x07c9", 2},
        {L"prs-AF", L"\x06f0\x06f1\x06f2\x06f3\x06f4\x06f5\x06f6\x06f7\x06f8\x06f9", 2},
        {L"my-MM", L"\x1040\x1041\x1042\x1043\x1044\x1045\x1046\x1047\x1048\x1049", 2},
        {L"ar-SA", L"\x0660\x0661\x0662\x0663\x0664\x0665\x0666\x0667\x0668\x0669", 0},
        {L"en-US", L"0123456789", 1},
    };
    WCHAR Digits[24];
    DWORD Mode;
    unsigned int i;
    INT Length;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Length = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SNATIVEDIGITS | LOCALE_NOUSEROVERRIDE,
                                 Digits, ARRAYSIZE(Digits));
        ok(Length == lstrlenW(Cases[i].Digits) + 1 && !lstrcmpW(Digits, Cases[i].Digits),
           "%ls native digits returned %d and %ls, expected %ls\n",
           Cases[i].Locale, Length, Length > 0 ? Digits : L"", Cases[i].Digits);
        Mode = 0xdeadbeef;
        Length = GetLocaleInfoEx(Cases[i].Locale,
                                 LOCALE_IDIGITSUBSTITUTION | LOCALE_NOUSEROVERRIDE | LOCALE_RETURN_NUMBER,
                                 (WCHAR *)&Mode, sizeof(Mode) / sizeof(WCHAR));
        ok(Length == sizeof(Mode) / sizeof(WCHAR) && Mode == Cases[i].Mode,
           "%ls digit substitution returned %d and %lu, expected %lu\n",
           Cases[i].Locale, Length, Mode, Cases[i].Mode);
    }
}

START_TEST(RegionalNumberFormatting)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE Field;
        const WCHAR *Expected;
    } Fields[] =
    {
        {L"ar-DZ", LOCALE_SDECIMAL, L"."},
        {L"ar-DZ", LOCALE_STHOUSAND, L","},
        {L"fr-FR", LOCALE_STHOUSAND, L"\x202f"},
        {L"fr-CA", LOCALE_STHOUSAND, L"\x00a0"},
        {L"gsw-CH", LOCALE_STHOUSAND, L"\x2019"},
        {L"az-Cyrl-AZ", LOCALE_STHOUSAND, L"\x00a0"},
        {L"dv-MV", LOCALE_SGROUPING, L"3;0"},
        {L"kok-Deva-IN", LOCALE_SGROUPING, L"3;0"},
        {L"dz-BT", LOCALE_SGROUPING, L"3;2;0"},
        {L"nqo-GN", LOCALE_IDIGITS, L"2"},
        {L"hr-HR", LOCALE_INEGNUMBER, L"1"},
        {L"prs-AF", LOCALE_INEGNUMBER, L"1"},
    };
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Input;
        const WCHAR *Expected;
    } Formats[] =
    {
        {L"ar-DZ", L"1234.5", L"1,234.50"},
        {L"ar-DZ", L".056", L"0.06"},
        {L"fr-FR", L"1234.5", L"1\x202f" L"234,50"},
        {L"fr-CA", L"1234.5", L"1\x00a0" L"234,50"},
        {L"gsw-CH", L"1234.5", L"1\x2019" L"234.50"},
        {L"az-Cyrl-AZ", L"1234.5", L"1\x00a0" L"234,50"},
        {L"dv-MV", L"-1234567.125", L"-1,234,567.13"},
        {L"kok-Deva-IN", L"-1234567.125", L"-1,234,567.13"},
        {L"dz-BT", L"-1234567.125", L"-12,34,567.13"},
        {L"nqo-GN", L"1234.5", L"1,234.50"},
        {L"hr-HR", L"-1234567.125", L"-1.234.567,13"},
        {L"prs-AF", L"-1234567.125", L"-1,234,567.13"},
    };
    WCHAR Value[48];
    unsigned int i;
    INT Length, Expected;

    for (i = 0; i < ARRAYSIZE(Fields); ++i)
    {
        Expected = lstrlenW(Fields[i].Expected) + 1;
        Length = GetLocaleInfoEx(Fields[i].Locale, Fields[i].Field | LOCALE_NOUSEROVERRIDE, NULL, 0);
        ok_eq_int(Length, Expected);
        Length = GetLocaleInfoEx(Fields[i].Locale, Fields[i].Field | LOCALE_NOUSEROVERRIDE, Value, ARRAYSIZE(Value));
        ok(Length == Expected && !lstrcmpW(Value, Fields[i].Expected),
           "%ls field %#lx returned %d and %ls, expected %ls\n",
           Fields[i].Locale, Fields[i].Field, Length, Length > 0 ? Value : L"", Fields[i].Expected);
    }

    for (i = 0; i < ARRAYSIZE(Formats); ++i)
    {
        Expected = lstrlenW(Formats[i].Expected) + 1;
        Length = GetNumberFormatEx(Formats[i].Locale, LOCALE_NOUSEROVERRIDE, Formats[i].Input, NULL, NULL, 0);
        ok_eq_int(Length, Expected);
        Length = GetNumberFormatEx(Formats[i].Locale, LOCALE_NOUSEROVERRIDE,
                                   Formats[i].Input, NULL, Value, ARRAYSIZE(Value));
        ok(Length == Expected && !lstrcmpW(Value, Formats[i].Expected),
           "%ls number %ls returned %d and %ls, expected %ls\n",
           Formats[i].Locale, Formats[i].Input, Length, Length > 0 ? Value : L"", Formats[i].Expected);
    }

    CheckRegionalNativeDigits();
}
