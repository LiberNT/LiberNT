/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the enumeration of language groups, UI languages and code pages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

static const PCWSTR Groups[] =
{
    L"Western Europe and United States", L"Central Europe", L"Baltic", L"Greek", L"Cyrillic", L"Turkic", L"Japanese", L"Korean",
    L"Traditional Chinese", L"Simplified Chinese", L"Thai", L"Hebrew", L"Arabic", L"Vietnamese", L"Indic", L"Georgian", L"Armenian"
};
/* The locales of each language group, in order, each group closed by 0 */
static const ULONG GroupLocales[] =
{
    0x403, 0x406, 0x407, 0x409, 0x40a, 0x40b, 0x40c, 0x40f, 0x410, 0x413, 0x414, 0x416,
    0x417, 0x41d, 0x421, 0x42d, 0x42e, 0x430, 0x431, 0x432, 0x433, 0x434, 0x435, 0x436,
    0x438, 0x43a, 0x43b, 0x43d, 0x43e, 0x441, 0x452, 0x455, 0x456, 0x458, 0x45c, 0x45d,
    0x45e, 0x462, 0x464, 0x466, 0x467, 0x468, 0x469, 0x46a, 0x46b, 0x46c, 0x46e, 0x46f,
    0x470, 0x471, 0x472, 0x473, 0x474, 0x475, 0x476, 0x477, 0x479, 0x47a, 0x47c, 0x47e,
    0x481, 0x482, 0x483, 0x484, 0x486, 0x487, 0x488, 0x491, 0x803, 0x807, 0x809, 0x80a,
    0x80c, 0x810, 0x813, 0x814, 0x816, 0x818, 0x819, 0x81d, 0x820, 0x82e, 0x832, 0x83b,
    0x83c, 0x83e, 0x85d, 0x85f, 0x861, 0x867, 0x86b, 0x873, 0xc07, 0xc09, 0xc0a, 0xc0c,
    0xc3b, 0xc51, 0xc6b, 0x1007, 0x1009, 0x100a, 0x100c, 0x103b, 0x105f, 0x1407, 0x1409, 0x140a,
    0x140c, 0x143b, 0x1809, 0x180a, 0x180c, 0x183b, 0x1c09, 0x1c0a, 0x1c0c, 0x1c3b, 0x2009, 0x200a,
    0x200c, 0x203b, 0x2409, 0x240a, 0x240c, 0x243b, 0x2809, 0x280a, 0x280c, 0x2c09, 0x2c0a, 0x2c0c,
    0x3009, 0x300a, 0x300c, 0x3409, 0x340a, 0x340c, 0x3809, 0x380a, 0x380c, 0x3c09, 0x3c0a, 0x3c0c,
    0x4009, 0x400a, 0x4409, 0x440a, 0x4809, 0x480a, 0x4c09, 0x4c0a, 0x500a, 0x540a, 0x580a, 0x5c0a,
    0x40a, 0x1007f, 0x10407, 0,
    0x405, 0x40e, 0x415, 0x418, 0x41a, 0x41b, 0x41c, 0x424, 0x42c, 0x442, 0x443, 0x81a,
    0x101a, 0x141a, 0x181a, 0x241a, 0x2c1a, 0x1040e, 0,
    0x425, 0x426, 0x427, 0,
    0x408, 0,
    0x402, 0x419, 0x422, 0x423, 0x428, 0x42f, 0x43f, 0x440, 0x444, 0x450, 0x46d, 0x485,
    0x82c, 0x843, 0xc1a, 0x1c1a, 0x201a, 0x281a, 0x301a, 0,
    0x41f, 0,
    0x411, 0x40411, 0,
    0x412, 0,
    0x404, 0x478, 0xc04, 0x1404, 0x21404, 0x30404, 0x40404, 0x40c04, 0x41404, 0,
    0x804, 0x1004, 0x20804, 0x21004, 0x50804, 0x51004, 0,
    0x41e, 0,
    0x40d, 0,
    0x401, 0x420, 0x429, 0x45a, 0x45f, 0x463, 0x465, 0x480, 0x48c, 0x492, 0x801, 0x846,
    0x859, 0xc01, 0x1001, 0x1401, 0x1801, 0x1c01, 0x2001, 0x2401, 0x2801, 0x2c01, 0x3001, 0x3401,
    0x3801, 0x3c01, 0x4001, 0,
    0x42a, 0,
    0x439, 0x445, 0x446, 0x447, 0x448, 0x449, 0x44a, 0x44b, 0x44c, 0x44d, 0x44e, 0x44f,
    0x451, 0x453, 0x454, 0x457, 0x459, 0x45b, 0x461, 0x845, 0x849, 0x850, 0x860, 0xc50,
    0,
    0x437, 0x10437, 0,
    0x42b, 0,
};
static const ULONG *NextLocale;
static ULONG Count, Stop;

static BOOL CALLBACK
OnGroup(LGRPID Group, PWSTR Number, PWSTR Name, DWORD Flags, LONG_PTR Param)
{
    WCHAR Expected[8];

    Count++;
    ok_long(Group, Count);
    StringCchPrintfW(Expected, RTL_NUMBER_OF(Expected), L"%lx", Group);
    ok(!wcscmp(Number, Expected), "group %lu: number %S\n", Group, Number);
    ok(Group <= RTL_NUMBER_OF(Groups) && !wcscmp(Name, Groups[Group - 1]), "group %lu: name %S\n", Group, Name);
    ok_long(Flags, LGRPID_INSTALLED);
    ok(Param == 123, "parameter %Id\n", (ptrdiff_t)Param);
    return Count != Stop;
}

static VOID
SkipMissing(VOID)
{
    while (*NextLocale && !IsValidLocale(*NextLocale, LCID_SUPPORTED))
        trace("the system has no locale %lx\n", *NextLocale++);
}

static BOOL CALLBACK
OnOneLocale(LGRPID Group, LCID Locale, PWSTR Name, LONG_PTR Param)
{
    ok(Locale == (Count++ ? 0x40a : 0x403), "locale %lu: %lx\n", Count, Locale);
    return FALSE;
}

static BOOL CALLBACK
OnGroupLocale(LGRPID Group, LCID Locale, PWSTR Name, LONG_PTR Param)
{
    Count++;
    SkipMissing();
    ok(Param == (LONG_PTR)Group, "group %lu, parameter %Id\n", Group, (ptrdiff_t)Param);
    ok(Locale == *NextLocale, "group %lu, locale %lu: %lx, expected %lx\n", Group, Count, Locale, *NextLocale);
    if (*NextLocale)
        NextLocale++;
    ok(Name && Name[0], "group %lu, locale %lx: no name\n", Group, Locale);
    return TRUE;
}

static BOOL CALLBACK
OnUiLanguage(PWSTR Language, LONG_PTR Param)
{
    Count++;
    if (!_wcsicmp(Language, (PCWSTR)Param))
        Stop++;
    ok(_wcsicmp(Language, L"am-ET") && _wcsicmp(Language, L"045e"), "language %S\n", Language);
    return TRUE;
}

static BOOL CALLBACK
OnCodePage(PWSTR Number)
{
    Count++;
    ok(wcsspn(Number, L"0123456789") == wcslen(Number), "code page %S\n", Number);
    return TRUE;
}

START_TEST(NlsEnumerations)
{
    static const DWORD GroupFlags[] = { 0, LGRPID_INSTALLED, LGRPID_SUPPORTED };
    static const DWORD UiFlags[] = { 0, MUI_LANGUAGE_ID, MUI_LANGUAGE_NAME, 0x10, 0x20, 0x40 };
    ULONG i, All = 0;

    for (i = 0; i < RTL_NUMBER_OF(GroupFlags); i++)
    {
        Count = Stop = 0;
        ok_int(EnumSystemLanguageGroupsW(OnGroup, GroupFlags[i], 123), TRUE);
        ok_long(Count, RTL_NUMBER_OF(Groups));
    }
    Count = 0;
    Stop = 3;
    ok_int(EnumSystemLanguageGroupsW(OnGroup, 0, 123), TRUE);
    ok_long(Count, 3);
    SetLastError(KEPT);
    ok_int(EnumSystemLanguageGroupsW(OnGroup, 3, 123), FALSE);
    ok_long(GetLastError(), ERROR_INVALID_FLAGS);
    for (i = 0; i < 20; i++)
        ok_int(IsValidLanguageGroup(i, LGRPID_INSTALLED), i >= 1 && i <= 17);

    NextLocale = GroupLocales;
    Stop = 0;
    for (i = 1; i <= RTL_NUMBER_OF(Groups); i++)
    {
        Count = 0;
        ok_int(EnumLanguageGroupLocalesW(OnGroupLocale, i, 0, i), TRUE);
        SkipMissing();
        ok(*NextLocale == 0, "group %lu ends before locale %lx\n", i, *NextLocale);
        while (*NextLocale)
            NextLocale++;
        NextLocale++;
    }
    /* The answer of the callback only ends the list that it is called for: the locales, then their other sorts */
    Count = 0;
    ok_int(EnumLanguageGroupLocalesW(OnOneLocale, 1, 0, 1), TRUE);
    ok_long(Count, 2);
    for (i = 1; i; i <<= 1)
    {
        SetLastError(KEPT);
        ok_int(EnumLanguageGroupLocalesW(OnGroupLocale, 1, i, 1), FALSE);
        ok_long(GetLastError(), ERROR_INVALID_FLAGS);
        SetLastError(KEPT);
        ok_int(EnumLanguageGroupLocalesW(OnGroupLocale, 0, i, 1), FALSE);
        ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
    }

    for (i = 0; i < RTL_NUMBER_OF(UiFlags); i++)
    {
        winetest_push_context("flags %lx", UiFlags[i]);
        Count = Stop = 0;
        SetLastError(KEPT);
        ok_int(EnumUILanguagesW(OnUiLanguage, UiFlags[i], (LONG_PTR)(UiFlags[i] == MUI_LANGUAGE_NAME ? L"en-US" : L"0409")), TRUE);
        ok_long(GetLastError(), KEPT);
        ok(Count != 0, "no language\n");
        ok_long(Stop, 1);
        winetest_pop_context();
    }
    SetLastError(KEPT);
    ok_int(EnumUILanguagesW(OnUiLanguage, 1, 0), FALSE);
    ok_long(GetLastError(), ERROR_INVALID_FLAGS);

    for (i = 0; i < 5; i++)
    {
        Count = 0;
        SetLastError(KEPT);
        ok_int(EnumSystemCodePagesW(OnCodePage, i), i < 3);
        ok_long(GetLastError(), i < 3 ? KEPT : ERROR_INVALID_FLAGS);
        if (i == CP_SUPPORTED)
            All = Count;
        else if (i == CP_INSTALLED)
            ok(Count != 0, "no code page\n");
    }
    ok(All != 0, "no code page\n");
}
