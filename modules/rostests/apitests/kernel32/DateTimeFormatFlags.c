/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the flags GetDateFormat and GetTimeFormat accept and the reading-order marks they add
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define LRM 0x200E
#define RLM 0x200F

static const SYSTEMTIME TestTime = { 2026, 11, 0, 15, 10, 4, 2, 0 };
static const LCID EnUs = MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT);

static BOOL DateFlagValid(DWORD Flags, BOOL HasFormat, BOOL Ansi)
{
    DWORD Reading = Flags & (DATE_LTRREADING | DATE_RTLREADING | DATE_AUTOLAYOUT);
    DWORD Kind = Flags & (DATE_SHORTDATE | DATE_LONGDATE | DATE_YEARMONTH);

    if (Flags & ~(0x7F | LOCALE_USE_CP_ACP | LOCALE_NOUSEROVERRIDE))
        return FALSE;
    if (Reading & (Reading - 1))
        return FALSE;
    if (Kind & (Kind - 1))
        return FALSE;
    if (Ansi && (Flags & (DATE_LTRREADING | DATE_RTLREADING)))
        return FALSE;
    if (HasFormat && (Kind || (Flags & LOCALE_NOUSEROVERRIDE)))
        return FALSE;
    return TRUE;
}

static BOOL TimeFlagValid(DWORD Flags, BOOL HasFormat)
{
    if (Flags & ~(0xF | LOCALE_USE_CP_ACP | LOCALE_NOUSEROVERRIDE))
        return FALSE;
    if (HasFormat && (Flags & LOCALE_NOUSEROVERRIDE))
        return FALSE;
    return TRUE;
}

static void CheckResult(const char *Api, DWORD Flags, BOOL HasFormat, int Ret, DWORD Error, BOOL Valid)
{
    if (Valid)
        ok(Ret > 0, "%s flags 0x%08lx format %d failed with %lu\n", Api, Flags, HasFormat, Error);
    else
        ok(Ret == 0 && Error == ERROR_INVALID_FLAGS, "%s flags 0x%08lx format %d returned %d error %lu, expected ERROR_INVALID_FLAGS\n",
           Api, Flags, HasFormat, Ret, Error);
}

static void TestFlags(DWORD Flags)
{
    WCHAR Buffer[128];
    CHAR AnsiBuffer[128];
    BOOL HasFormat;
    DWORD Error;
    int Ret;

    for (HasFormat = FALSE; HasFormat <= TRUE; HasFormat++)
    {
        SetLastError(0xdeadbeef);
        Ret = GetDateFormatEx(L"en-US", Flags, &TestTime, HasFormat ? L"yyyy'-'MM'-'dd" : NULL, Buffer, ARRAYSIZE(Buffer), NULL);
        Error = GetLastError();
        CheckResult("GetDateFormatEx", Flags, HasFormat, Ret, Error, DateFlagValid(Flags, HasFormat, FALSE));

        SetLastError(0xdeadbeef);
        Ret = GetDateFormatW(EnUs, Flags, &TestTime, HasFormat ? L"yyyy'-'MM'-'dd" : NULL, Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        CheckResult("GetDateFormatW", Flags, HasFormat, Ret, Error, DateFlagValid(Flags, HasFormat, FALSE));

        SetLastError(0xdeadbeef);
        Ret = GetDateFormatA(LOCALE_INVARIANT, Flags, &TestTime, HasFormat ? "yyyy'-'MM'-'dd" : NULL, AnsiBuffer, ARRAYSIZE(AnsiBuffer));
        Error = GetLastError();
        CheckResult("GetDateFormatA", Flags, HasFormat, Ret, Error, DateFlagValid(Flags, HasFormat, TRUE));

        SetLastError(0xdeadbeef);
        Ret = GetTimeFormatEx(L"en-US", Flags, &TestTime, HasFormat ? L"HH'-'mm'-'ss" : NULL, Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        CheckResult("GetTimeFormatEx", Flags, HasFormat, Ret, Error, TimeFlagValid(Flags, HasFormat));

        SetLastError(0xdeadbeef);
        Ret = GetTimeFormatW(EnUs, Flags, &TestTime, HasFormat ? L"HH'-'mm'-'ss" : NULL, Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        CheckResult("GetTimeFormatW", Flags, HasFormat, Ret, Error, TimeFlagValid(Flags, HasFormat));

        SetLastError(0xdeadbeef);
        Ret = GetTimeFormatA(LOCALE_INVARIANT, Flags, &TestTime, HasFormat ? "HH'-'mm'-'ss" : NULL, AnsiBuffer, ARRAYSIZE(AnsiBuffer));
        Error = GetLastError();
        CheckResult("GetTimeFormatA", Flags, HasFormat, Ret, Error, TimeFlagValid(Flags, HasFormat));
    }
}

static void TestFlagValidation(void)
{
    static const DWORD Combinations[] =
    {
        0x3, 0x5, 0x6, 0x9, 0xA, 0xC, 0xF, 0x11, 0x12, 0x14, 0x18, 0x21, 0x30, 0x41, 0x44, 0x50, 0x60, 0x70,
        LOCALE_USE_CP_ACP | LOCALE_NOUSEROVERRIDE, LOCALE_USE_CP_ACP | DATE_LTRREADING, LOCALE_NOUSEROVERRIDE | DATE_SHORTDATE,
    };
    ULONG Bit, Index;

    TestFlags(0);
    for (Bit = 0; Bit < 32; Bit++)
        TestFlags(1UL << Bit);
    for (Index = 0; Index < ARRAYSIZE(Combinations); Index++)
        TestFlags(Combinations[Index]);
}

static void CheckDate(PCWSTR Locale, DWORD Flags, PCWSTR Format, PCWSTR Expected)
{
    WCHAR Buffer[128];
    int Ret, Size;

    SetLastError(0xdeadbeef);
    Size = GetDateFormatEx(Locale, Flags, &TestTime, Format, NULL, 0, NULL);
    Ret = GetDateFormatEx(Locale, Flags, &TestTime, Format, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret == (int)wcslen(Expected) + 1, "%ls 0x%lx %ls: returned %d error %lu, expected %d\n",
       Locale, Flags, Format ? Format : L"(default)", Ret, GetLastError(), (int)wcslen(Expected) + 1);
    ok(Size == Ret, "%ls 0x%lx %ls: size query returned %d, format returned %d\n", Locale, Flags, Format ? Format : L"(default)", Size, Ret);
    if (Ret > 0)
        ok(!wcscmp(Buffer, Expected), "%ls 0x%lx %ls: got %s, expected %s\n",
           Locale, Flags, Format ? Format : L"(default)", wine_dbgstr_w(Buffer), wine_dbgstr_w(Expected));
}

static void CheckLeadingMark(PCWSTR Locale, DWORD Flags, PCWSTR Format, WCHAR Mark)
{
    WCHAR Buffer[128];
    int Ret;

    Ret = GetDateFormatEx(Locale, Flags, &TestTime, Format, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 1, "%ls 0x%lx %ls: returned %d error %lu\n", Locale, Flags, Format ? Format : L"(default)", Ret, GetLastError());
    if (Ret > 1)
        ok(Buffer[0] == Mark, "%ls 0x%lx %ls: got %s, expected a leading U+%04X\n",
           Locale, Flags, Format ? Format : L"(default)", wine_dbgstr_w(Buffer), Mark);
}

static void TestReadingMarks(void)
{
    CheckDate(L"en-US", DATE_LTRREADING, NULL, L"\x200e" L"11/\x200e" L"15/\x200e" L"2026");
    CheckDate(L"en-US", DATE_RTLREADING, NULL, L"\x200f" L"11/\x200f" L"15/\x200f" L"2026");
    CheckDate(L"en-US", DATE_AUTOLAYOUT, NULL, L"\x200e" L"11/\x200e" L"15/\x200e" L"2026");
    CheckDate(L"en-US", DATE_LTRREADING | DATE_LONGDATE, NULL,
              L"\x200e" L"Sunday, \x200e" L"November \x200e" L"15, \x200e" L"2026");
    CheckDate(L"en-US", DATE_LTRREADING | DATE_YEARMONTH, NULL, L"\x200e" L"November \x200e" L"2026");
    CheckDate(L"en-US", DATE_LTRREADING, L"yyyy'-'MM'-'dd",
              L"\x200e" L"2026\x200e" L"-\x200e" L"11\x200e" L"-\x200e" L"15");
    CheckDate(L"en-US", DATE_RTLREADING, L"ddd', 'MMMM d",
              L"\x200f" L"Sun\x200f" L", \x200f" L"November \x200f" L"15");
    CheckDate(L"en-US", DATE_AUTOLAYOUT, L"'Day 'd", L"\x200e" L"Day \x200e" L"15");
    CheckDate(L"en-US", DATE_AUTOLAYOUT, L"yyyy''MM", L"\x200e" L"2026\x200e\x200e" L"11");
    CheckDate(L"en-US", DATE_AUTOLAYOUT | LOCALE_USE_CP_ACP, L"dd/MM/yyyy",
              L"\x200e" L"15/\x200e" L"11/\x200e" L"2026");

    CheckLeadingMark(L"ar-EG", DATE_AUTOLAYOUT, L"d/M/yyyy", RLM);
    CheckLeadingMark(L"ar-SA", DATE_AUTOLAYOUT, NULL, RLM);
    CheckLeadingMark(L"fa-IR", DATE_AUTOLAYOUT, L"yyyy", RLM);
    CheckLeadingMark(L"ur-PK", DATE_AUTOLAYOUT, L"d/M/yyyy", RLM);
    CheckLeadingMark(L"he-IL", DATE_AUTOLAYOUT, L"d/M/yyyy", LRM);
    CheckLeadingMark(L"he-IL", DATE_AUTOLAYOUT, L"yyyy", LRM);
    CheckLeadingMark(L"he-IL", DATE_AUTOLAYOUT, L"d MMM yyyy", RLM);
    CheckLeadingMark(L"he-IL", DATE_AUTOLAYOUT, L"dddd", RLM);
    CheckLeadingMark(L"ar-SA", DATE_LTRREADING, NULL, LRM);
    CheckLeadingMark(L"ja-JP", DATE_AUTOLAYOUT, NULL, LRM);
}

START_TEST(DateTimeFormatFlags)
{
    TestFlagValidation();
    TestReadingMarks();
}

static void TestLongDateOverride(void)
{
    const DWORD Flags = DATE_LONGDATE;
    const DWORD Builtin = Flags | LOCALE_NOUSEROVERRIDE;
    const DWORD Alternate = Flags | DATE_USE_ALT_CALENDAR;
    WCHAR Saved[128], Original[128], OriginalBuiltin[128], OriginalAlternate[128];
    WCHAR Wide[128], Named[128], IgnoreOverride[128], AlternateDate[128];
    CHAR Ansi[128];
    int WideRet, NamedRet, AnsiRet, BuiltinRet, AlternateRet, RestoredRet;
    BOOL Set;

    if (GetUserDefaultLCID() != EnUs)
    {
        skip("The long date override test requires an en-US user locale.\n");
        return;
    }

    if (!GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLONGDATE, Saved, ARRAYSIZE(Saved)) ||
        !GetDateFormatEx(NULL, Flags, &TestTime, NULL, Original, ARRAYSIZE(Original), NULL) ||
        !GetDateFormatW(LOCALE_USER_DEFAULT, Flags, &TestTime, NULL, Wide, ARRAYSIZE(Wide)) ||
        !GetDateFormatEx(NULL, Builtin, &TestTime, NULL, OriginalBuiltin, ARRAYSIZE(OriginalBuiltin), NULL) ||
        !GetDateFormatEx(NULL, Alternate, &TestTime, NULL, OriginalAlternate, ARRAYSIZE(OriginalAlternate), NULL))
    {
        skip("Could not read the original long date picture and output.\n");
        return;
    }

    Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLONGDATE, L"'test' yyyy MM dd");
    ok(Set, "SetLocaleInfoW failed with %lu.\n", GetLastError());
    if (!Set)
        return;

    NamedRet = GetDateFormatEx(NULL, Flags, &TestTime, NULL, Named, ARRAYSIZE(Named), NULL);
    WideRet = GetDateFormatW(LOCALE_USER_DEFAULT, Flags, &TestTime, NULL, Wide, ARRAYSIZE(Wide));
    AnsiRet = GetDateFormatA(EnUs, Flags, &TestTime, NULL, Ansi, ARRAYSIZE(Ansi));
    BuiltinRet = GetDateFormatEx(NULL, Builtin, &TestTime, NULL, IgnoreOverride, ARRAYSIZE(IgnoreOverride), NULL);
    AlternateRet = GetDateFormatEx(NULL, Alternate, &TestTime, NULL, AlternateDate, ARRAYSIZE(AlternateDate), NULL);

    Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLONGDATE, Saved);
    ok(Set, "Restoring LOCALE_SLONGDATE failed with %lu.\n", GetLastError());

    ok(NamedRet == 16 && !wcscmp(Named, L"test 2026 11 15"), "GetDateFormatEx returned %d, %s.\n",
       NamedRet, wine_dbgstr_w(NamedRet > 0 ? Named : NULL));
    ok(WideRet == 16 && !wcscmp(Wide, L"test 2026 11 15"), "GetDateFormatW returned %d, %s.\n",
       WideRet, wine_dbgstr_w(WideRet > 0 ? Wide : NULL));
    ok(AnsiRet == 16 && !strcmp(Ansi, "test 2026 11 15"), "GetDateFormatA returned %d, %s.\n",
       AnsiRet, wine_dbgstr_a(AnsiRet > 0 ? Ansi : NULL));
    ok(BuiltinRet > 0 && !wcscmp(IgnoreOverride, OriginalBuiltin),
       "The built-in date changed to %s, length %d.\n", wine_dbgstr_w(BuiltinRet > 0 ? IgnoreOverride : NULL), BuiltinRet);
    ok(AlternateRet > 0 && !wcscmp(AlternateDate, OriginalAlternate),
       "The alternate date changed to %s, length %d.\n", wine_dbgstr_w(AlternateRet > 0 ? AlternateDate : NULL), AlternateRet);

    RestoredRet = GetDateFormatEx(NULL, Flags, &TestTime, NULL, Named, ARRAYSIZE(Named), NULL);
    ok(RestoredRet > 0 && !wcscmp(Named, Original), "The restored date was %s, length %d.\n",
       wine_dbgstr_w(RestoredRet > 0 ? Named : NULL), RestoredRet);
}

static const WCHAR ThaiGregorianLong[] = L"'" L"\x0e27\x0e31\x0e19" L"'dddd'" L"\x0e17\x0e35\x0e48" L"' d MMMM yyyy";
static const WCHAR ThaiBuddhistLong[] = L"d MMMM yyyy";

static BOOL CALLBACK CheckThaiLongPicture(LPWSTR Picture, CALID Calendar, LPARAM Parameter)
{
    static const struct
    {
        CALID Calendar;
        PCWSTR Picture;
    }
    Expected[] =
    {
        {CAL_GREGORIAN, ThaiGregorianLong},
        {CAL_GREGORIAN, ThaiBuddhistLong},
        {CAL_GREGORIAN, L"ddd d MMMM yyyy"},
        {CAL_THAI, ThaiBuddhistLong},
        {CAL_THAI, L"ddd d MMMM yyyy"},
        {CAL_THAI, L"'" L"\x0e27\x0e31\x0e19" L"'dddd'" L"\x0e17\x0e35\x0e48" L"' d MMMM gg yyyy"},
    };
    unsigned int *Index = (unsigned int *)Parameter;

    if (*Index >= ARRAYSIZE(Expected))
    {
        ok(FALSE, "Unexpected additional Thai date picture %s.\n", wine_dbgstr_w(Picture));
        return FALSE;
    }
    ok(Calendar == Expected[*Index].Calendar && !wcscmp(Picture, Expected[*Index].Picture),
       "Thai picture %u was %s for calendar %lu, expected %s for calendar %lu.\n",
       *Index, wine_dbgstr_w(Picture), Calendar, wine_dbgstr_w(Expected[*Index].Picture), Expected[*Index].Calendar);
    ++*Index;
    return TRUE;
}

static void TestThaiLongDates(void)
{
    static const struct
    {
        SYSTEMTIME Date;
        PCWSTR Buddhist, Gregorian;
    }
    Cases[] =
    {
        {{1940, 12, 2, 31, 0, 0, 0, 0}, L"31 " L"\x0e18\x0e31\x0e19\x0e27\x0e32\x0e04\x0e21" L" 2483", L"\x0e27\x0e31\x0e19\x0e2d\x0e31\x0e07\x0e04\x0e32\x0e23\x0e17\x0e35\x0e48" L" 31 " L"\x0e18\x0e31\x0e19\x0e27\x0e32\x0e04\x0e21" L" 1940"},
        {{2024, 4, 2, 23, 0, 0, 0, 0}, L"23 " L"\x0e40\x0e21\x0e29\x0e32\x0e22\x0e19" L" 2567", L"\x0e27\x0e31\x0e19\x0e2d\x0e31\x0e07\x0e04\x0e32\x0e23\x0e17\x0e35\x0e48" L" 23 " L"\x0e40\x0e21\x0e29\x0e32\x0e22\x0e19" L" 2024"},
    };
    const LCID Thai = MAKELCID(MAKELANGID(LANG_THAI, SUBLANG_DEFAULT), SORT_DEFAULT);
    DWORD Calendar = 0;
    WCHAR Wide[128];
    CHAR Ansi[128], ExpectedAnsi[128];
    unsigned int i, j, Count = 0;
    int Ret, Size, Encoded;
    BOOL Enumerated;

    GetLocaleInfoEx(L"th-TH", LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER,
                    (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        for (j = 0; j < 4; ++j)
        {
            const DWORD Flags = DATE_LONGDATE | ((j & 1) ? DATE_USE_ALT_CALENDAR : 0) |
                                ((j & 2) ? LOCALE_NOUSEROVERRIDE : 0);
            PCWSTR Expected = (Flags & DATE_USE_ALT_CALENDAR) ? Cases[i].Gregorian : Cases[i].Buddhist;

            if (Calendar != CAL_THAI && !(Flags & (DATE_USE_ALT_CALENDAR | LOCALE_NOUSEROVERRIDE)))
            {
                skip("Thai calendar is customized.\n");
                continue;
            }
            winetest_push_context("Thai long date %u, flags %#lx", i, Flags);
            Size = GetDateFormatEx(L"th-TH", Flags, &Cases[i].Date, NULL, NULL, 0, NULL);
            Ret = GetDateFormatEx(L"th-TH", Flags, &Cases[i].Date, NULL, Wide, ARRAYSIZE(Wide), NULL);
            ok(Ret > 0 && Ret == Size && !wcscmp(Wide, Expected), "GetDateFormatEx returned %d, %s.\n",
               Ret, wine_dbgstr_w(Ret > 0 ? Wide : NULL));
            Size = GetDateFormatW(Thai, Flags, &Cases[i].Date, NULL, NULL, 0);
            Ret = GetDateFormatW(Thai, Flags, &Cases[i].Date, NULL, Wide, ARRAYSIZE(Wide));
            ok(Ret > 0 && Ret == Size && !wcscmp(Wide, Expected), "GetDateFormatW returned %d, %s.\n",
               Ret, wine_dbgstr_w(Ret > 0 ? Wide : NULL));
            Encoded = WideCharToMultiByte(874, 0, Expected, -1, ExpectedAnsi, ARRAYSIZE(ExpectedAnsi), NULL, NULL);
            if (Encoded)
            {
                Size = GetDateFormatA(Thai, Flags, &Cases[i].Date, NULL, NULL, 0);
                Ret = GetDateFormatA(Thai, Flags, &Cases[i].Date, NULL, Ansi, ARRAYSIZE(Ansi));
                ok(Ret == Encoded && Ret == Size && !strcmp(Ansi, ExpectedAnsi), "GetDateFormatA returned %d, %s.\n",
                   Ret, wine_dbgstr_a(Ret > 0 ? Ansi : NULL));
            }
            else
                skip("Thai code page is unavailable.\n");
            winetest_pop_context();
        }
    }

    Ret = GetCalendarInfoEx(L"th-TH", CAL_THAI, NULL, CAL_SLONGDATE, Wide, ARRAYSIZE(Wide), NULL);
    ok(Ret > 0 && !wcscmp(Wide, ThaiBuddhistLong), "Buddhist long date picture was %s.\n",
       wine_dbgstr_w(Ret > 0 ? Wide : NULL));
    Ret = GetCalendarInfoEx(L"th-TH", CAL_GREGORIAN, NULL, CAL_SLONGDATE, Wide, ARRAYSIZE(Wide), NULL);
    ok(Ret > 0 && !wcscmp(Wide, ThaiGregorianLong), "Gregorian long date picture was %s.\n",
       wine_dbgstr_w(Ret > 0 ? Wide : NULL));
    Ret = GetLocaleInfoEx(L"th-TH", LOCALE_SDAYNAME2, Wide, ARRAYSIZE(Wide));
    ok(Ret > 0 && !wcscmp(Wide, L"\x0e2d\x0e31\x0e07\x0e04\x0e32\x0e23"), "Thai Tuesday name was %s.\n", wine_dbgstr_w(Ret > 0 ? Wide : NULL));

    if (GetUserDefaultLCID() != Thai)
    {
        Enumerated = EnumDateFormatsExEx(CheckThaiLongPicture, L"th-TH", DATE_LONGDATE, (LPARAM)&Count);
        ok(Enumerated && Count == 6, "EnumDateFormatsExEx returned %d with %u Thai long date pictures.\n", Enumerated, Count);
    }
}

static void TestEnglishAlternateDates(void)
{
    static const SYSTEMTIME Date = {2024, 4, 1, 1, 0, 0, 0, 0};
    static const struct
    {
        DWORD Kind;
        PCWSTR Wide;
        PCSTR Ansi;
    }
    Dates[] =
    {
        {DATE_SHORTDATE, L"4/1/2024", "4/1/2024"},
        {DATE_LONGDATE, L"Monday, April 01, 2024", "Monday, April 01, 2024"},
        {DATE_YEARMONTH, L"April, 2024", "April, 2024"},
    };
    static const struct
    {
        CALTYPE Type;
        PCWSTR Picture;
    }
    CalendarInfo[] =
    {
        {CAL_SCALNAME, L"Gregorian Calendar"},
        {CAL_SSHORTDATE, L"M/d/yyyy"},
        {CAL_SLONGDATE, L"dddd, MMMM dd, yyyy"},
        {CAL_SYEARMONTH, L"MMMM, yyyy"},
        {CAL_SMONTHDAY, L"MMMM dd"},
        {CAL_SERASTRING, L"A.D."},
    };
    const WCHAR Locale[] = L"en-US";
    WCHAR Wide[128];
    CHAR Ansi[128];
    DWORD Alternate = 0;
    unsigned int i, j;
    int Size, Ret;

    Ret = GetLocaleInfoEx(Locale, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                          (WCHAR *)&Alternate, sizeof(Alternate) / sizeof(WCHAR));
    ok(Ret > 0 && Alternate == CAL_GREGORIAN_US, "The optional en-US calendar is %lu.\n", Alternate);
    for (i = 0; i < ARRAYSIZE(CalendarInfo); ++i)
    {
        Ret = GetCalendarInfoEx(Locale, CAL_GREGORIAN_US, NULL, CalendarInfo[i].Type, Wide, ARRAYSIZE(Wide), NULL);
        ok(Ret > 0 && !wcscmp(Wide, CalendarInfo[i].Picture), "Calendar field %#lx returned %d, %s.\n",
           CalendarInfo[i].Type, Ret, wine_dbgstr_w(Ret > 0 ? Wide : NULL));
    }

    for (i = 0; i < ARRAYSIZE(Dates); ++i)
    {
        for (j = 0; j < 2; ++j)
        {
            const DWORD Flags = Dates[i].Kind | DATE_USE_ALT_CALENDAR | (j ? LOCALE_NOUSEROVERRIDE : 0);

            winetest_push_context("en-US alternate calendar flags %#lx", Flags);
            Size = GetDateFormatEx(Locale, Flags, &Date, NULL, NULL, 0, NULL);
            Ret = GetDateFormatEx(Locale, Flags, &Date, NULL, Wide, ARRAYSIZE(Wide), NULL);
            ok(Ret > 0 && Ret == Size && !wcscmp(Wide, Dates[i].Wide), "GetDateFormatEx returned %d, %s.\n",
               Ret, wine_dbgstr_w(Ret > 0 ? Wide : NULL));
            Size = GetDateFormatW(EnUs, Flags, &Date, NULL, NULL, 0);
            Ret = GetDateFormatW(EnUs, Flags, &Date, NULL, Wide, ARRAYSIZE(Wide));
            ok(Ret > 0 && Ret == Size && !wcscmp(Wide, Dates[i].Wide), "GetDateFormatW returned %d, %s.\n",
               Ret, wine_dbgstr_w(Ret > 0 ? Wide : NULL));
            Size = GetDateFormatA(EnUs, Flags, &Date, NULL, NULL, 0);
            Ret = GetDateFormatA(EnUs, Flags, &Date, NULL, Ansi, ARRAYSIZE(Ansi));
            ok(Ret > 0 && Ret == Size && !strcmp(Ansi, Dates[i].Ansi), "GetDateFormatA returned %d, %s.\n",
               Ret, wine_dbgstr_a(Ret > 0 ? Ansi : NULL));
            winetest_pop_context();
        }
    }
}

static BOOL CALLBACK CountThaiPicture(LPWSTR Picture, CALID Calendar, LPARAM Parameter)
{
    unsigned int *Counts = (unsigned int *)Parameter;

    if (Calendar == CAL_GREGORIAN)
        ++Counts[0];
    else if (Calendar == CAL_THAI)
        ++Counts[1];
    else
        ++Counts[2];
    return TRUE;
}

static void TestThaiCalendarPictures(void)
{
    const LCID Thai = MAKELCID(MAKELANGID(LANG_THAI, SUBLANG_DEFAULT), SORT_DEFAULT);
    const WCHAR Locale[] = L"th-TH";
    unsigned int Counts[3] = {0};
    WCHAR Name[80];
    BOOL Enumerated;
    int Ret;

    Ret = GetCalendarInfoEx(Locale, CAL_THAI, NULL, CAL_SCALNAME, Name, ARRAYSIZE(Name), NULL);
    ok(Ret > 0 && !wcscmp(Name, L"\x0e1e\x0e38\x0e17\x0e18\x0e28\x0e31\x0e01\x0e23\x0e32\x0e0a"), "The Thai Buddhist calendar name was %s.\n",
       wine_dbgstr_w(Ret > 0 ? Name : NULL));
    Ret = GetCalendarInfoEx(Locale, CAL_GREGORIAN, NULL, CAL_SCALNAME, Name, ARRAYSIZE(Name), NULL);
    ok(Ret > 0 && !wcscmp(Name, L"\x0e04\x0e23\x0e34\x0e2a\x0e15\x0e4c\x0e28\x0e31\x0e01\x0e23\x0e32\x0e0a"), "The Thai Gregorian calendar name was %s.\n",
       wine_dbgstr_w(Ret > 0 ? Name : NULL));

    if (GetUserDefaultLCID() != Thai)
    {
        Enumerated = EnumDateFormatsExEx(CountThaiPicture, Locale, DATE_SHORTDATE, (LPARAM)Counts);
        ok(Enumerated && Counts[0] == 7 && Counts[1] == 7 && !Counts[2],
           "Thai short pictures returned %d with %u Gregorian, %u Buddhist and %u other entries.\n",
           Enumerated, Counts[0], Counts[1], Counts[2]);

        memset(Counts, 0, sizeof(Counts));
        Enumerated = EnumDateFormatsExEx(CountThaiPicture, Locale, DATE_MONTHDAY, (LPARAM)Counts);
        ok(Enumerated && Counts[0] == 3 && Counts[1] == 1 && !Counts[2],
           "Thai month-day pictures returned %d with %u Gregorian, %u Buddhist and %u other entries.\n",
           Enumerated, Counts[0], Counts[1], Counts[2]);
    }
}

START_TEST(ThaiDateOverrides)
{
    static const struct
    {
        LCTYPE Field;
        DWORD Kind;
        PCWSTR Picture, Custom, Buddhist, Gregorian;
    }
    Cases[] =
    {
        {LOCALE_SSHORTDATE, DATE_SHORTDATE, L"yyyy'-S-'MM'-'dd", L"2569-S-11-15",
         L"15/11/2569", L"15/11/2026"},
        {LOCALE_SLONGDATE, DATE_LONGDATE, L"'Long' yyyy MM dd", L"Long 2569 11 15",
         L"15 " L"\x0e1e\x0e24\x0e28\x0e08\x0e34\x0e01\x0e32\x0e22\x0e19" L" 2569", L"\x0e27\x0e31\x0e19\x0e2d\x0e32\x0e17\x0e34\x0e15\x0e22\x0e4c\x0e17\x0e35\x0e48" L" 15 " L"\x0e1e\x0e24\x0e28\x0e08\x0e34\x0e01\x0e32\x0e22\x0e19" L" 2026"},
        {LOCALE_SYEARMONTH, DATE_YEARMONTH, L"'YearMonth' yyyy MM", L"YearMonth 2569 11",
         L"\x0e1e\x0e24\x0e28\x0e08\x0e34\x0e01\x0e32\x0e22\x0e19" L" 2569", L"\x0e1e\x0e24\x0e28\x0e08\x0e34\x0e01\x0e32\x0e22\x0e19" L" 2026"},
    };
    const LCID Thai = MAKELCID(MAKELANGID(LANG_THAI, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Saved[ARRAYSIZE(Cases)][80];
    BOOL Set, Configured = TRUE;
    DWORD Calendar = 0;
    unsigned int i;

    if (GetUserDefaultLCID() != Thai ||
        !GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER,
                        (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR)) || Calendar != CAL_THAI)
    {
        skip("The user locale must use the Thai Buddhist calendar.\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        if (!GetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Field, Saved[i], ARRAYSIZE(Saved[i])))
        {
            skip("Could not read Thai locale field %#lx.\n", Cases[i].Field);
            return;
        }
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, Cases[i].Kind, &TestTime, NULL, NULL, 0, NULL);
        GetDateFormatEx(L"th-TH", Cases[i].Kind, &TestTime, NULL, NULL, 0, NULL);
    }
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Field, Cases[i].Picture);
        ok(Set, "Setting Thai locale field %#lx failed with %lu.\n", Cases[i].Field, GetLastError());
        Configured &= Set;
    }
    if (Configured)
    {
        for (i = 0; i < ARRAYSIZE(Cases); ++i)
        {
            const DWORD Kind = Cases[i].Kind;

            CheckDate(LOCALE_NAME_USER_DEFAULT, Kind, NULL, Cases[i].Custom);
            CheckDate(L"th-TH", Kind, NULL, Cases[i].Custom);
            CheckDate(L"th-TH", Kind | LOCALE_NOUSEROVERRIDE, NULL, Cases[i].Buddhist);
            CheckDate(L"th-TH", Kind | DATE_USE_ALT_CALENDAR, NULL, Cases[i].Gregorian);
        }
    }
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Field, Saved[i]);
        ok(Set, "Restoring Thai locale field %#lx failed with %lu.\n", Cases[i].Field, GetLastError());
    }
}

START_TEST(DateDefaultCalendar)
{
    static const struct
    {
        const WCHAR *Locale;
        LCID LocaleId;
        DWORD Flags;
        const WCHAR *Picture;
        const CHAR *AnsiPicture;
        const WCHAR *Year;
        const CHAR *AnsiYear;
    }
    Cases[] =
    {
        {L"en-US", 0x0409, DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, NULL, NULL, L"2024", "2024"},
        {L"en-US", 0x0409, 0, L"yyyy'/'MM'/'dd", "yyyy'/'MM'/'dd", L"2024/04/23", "2024/04/23"},
        {L"ja-JP", 0x0411, DATE_LONGDATE | LOCALE_NOUSEROVERRIDE, NULL, NULL, L"2024", "2024"},
        {L"th-TH", 0x041e, DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, NULL, NULL, L"2567", "2567"},
        {L"th-TH", 0x041e, DATE_LONGDATE | LOCALE_NOUSEROVERRIDE, NULL, NULL, L"2567", "2567"},
        {L"th-TH", 0x041e, 0, L"yyyy'/'MM'/'dd", "yyyy'/'MM'/'dd", L"2567/04/23", "2567/04/23"},
        {L"th-TH", 0x041e, 0, L"yy", "yy", L"67", "67"},
        {L"th-TH", 0x041e, 0, L"g yyyy", "g yyyy", L"\x0e1e.\x0e28. 2567", "\xbe.\xc8. 2567"},
        {L"th-TH", 0x041e, 0, L"gg yyyy", "gg yyyy", L"\x0e1e.\x0e28. 2567", "\xbe.\xc8. 2567"},
        {L"th-TH", 0x041e, 0, L"ggg yyyy", "ggg yyyy", L"\x0e1e.\x0e28. 2567", "\xbe.\xc8. 2567"},
        {L"th-TH", 0x041e, DATE_SHORTDATE | DATE_USE_ALT_CALENDAR, NULL, NULL, L"2024", "2024"},
        {L"th-TH", 0x041e, DATE_LONGDATE | DATE_USE_ALT_CALENDAR, NULL, NULL, L"2024", "2024"},
        {L"th-TH", 0x041e, DATE_USE_ALT_CALENDAR, L"g yyyy", "g yyyy", L"\x0e04.\x0e28. 2024", "\xa4.\xc8. 2024"},
        {L"th-TH", 0x041e, DATE_USE_ALT_CALENDAR, L"gg yyyy", "gg yyyy", L"\x0e04.\x0e28. 2024", "\xa4.\xc8. 2024"},
        {L"th-TH", 0x041e, DATE_USE_ALT_CALENDAR, L"ggg yyyy", "ggg yyyy", L"\x0e04.\x0e28. 2024", "\xa4.\xc8. 2024"},
        {L"th-TH", 0x041e, DATE_USE_ALT_CALENDAR, L"g", "g", L"\x0e04.\x0e28.", "\xa4.\xc8."},
    };
    static const SYSTEMTIME Date = {2024, 4, 2, 23, 0, 0, 0, 0};
    WCHAR Buffer[128];
    CHAR Ansi[128];
    DWORD ThaiCalendar = 0;
    unsigned int i;
    int Result, Size;

    GetLocaleInfoEx(L"th-TH", LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER,
                    (WCHAR *)&ThaiCalendar, sizeof(ThaiCalendar) / sizeof(WCHAR));

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        if (Cases[i].LocaleId == 0x041e && Cases[i].Picture && ThaiCalendar != CAL_THAI)
        {
            skip("Thai calendar is customized.\n");
            continue;
        }

        winetest_push_context("calendar %u", i);
        Size = GetDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Date, Cases[i].Picture, NULL, 0, NULL);
        Result = GetDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Date, Cases[i].Picture,
                                 Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Result > 0 && Result == Size, "GetDateFormatEx returned %d, size query returned %d.\n", Result, Size);
        if (Result > 0)
            ok(Cases[i].Picture ? !wcscmp(Buffer, Cases[i].Year) : !!wcsstr(Buffer, Cases[i].Year),
               "GetDateFormatEx got %s, expected year %s.\n", wine_dbgstr_w(Buffer), wine_dbgstr_w(Cases[i].Year));

        Size = GetDateFormatW(Cases[i].LocaleId, Cases[i].Flags, &Date, Cases[i].Picture, NULL, 0);
        Result = GetDateFormatW(Cases[i].LocaleId, Cases[i].Flags, &Date, Cases[i].Picture, Buffer, ARRAYSIZE(Buffer));
        ok(Result > 0 && Result == Size, "GetDateFormatW returned %d, size query returned %d.\n", Result, Size);
        if (Result > 0)
            ok(Cases[i].Picture ? !wcscmp(Buffer, Cases[i].Year) : !!wcsstr(Buffer, Cases[i].Year),
               "GetDateFormatW got %s, expected year %s.\n", wine_dbgstr_w(Buffer), wine_dbgstr_w(Cases[i].Year));

        Size = GetDateFormatA(Cases[i].LocaleId, Cases[i].Flags, &Date, Cases[i].AnsiPicture, NULL, 0);
        Result = GetDateFormatA(Cases[i].LocaleId, Cases[i].Flags, &Date, Cases[i].AnsiPicture, Ansi, ARRAYSIZE(Ansi));
        ok(Result > 0 && Result == Size, "GetDateFormatA returned %d, size query returned %d.\n", Result, Size);
        if (Result > 0)
            ok(Cases[i].AnsiPicture ? !strcmp(Ansi, Cases[i].AnsiYear) : !!strstr(Ansi, Cases[i].AnsiYear),
               "GetDateFormatA got %s, expected year %s.\n", wine_dbgstr_a(Ansi), wine_dbgstr_a(Cases[i].AnsiYear));
        winetest_pop_context();
    }

    TestThaiLongDates();
    TestThaiCalendarPictures();
    TestEnglishAlternateDates();
    TestLongDateOverride();
}

static void TestJapaneseFirstYear(void)
{
    static const SYSTEMTIME ReiwaStart = {2019, 5, 0, 1, 0, 0, 0, 0};
    static const struct
    {
        const WCHAR *Picture, *Expected, *NumericOverride;
    }
    Cases[] =
    {
        {L"y", L"1", NULL},
        {L"yyyy/MM/dd", L"01/05/01", NULL},
        {L"gg y yy yyyy", L"\x4ee4\x548c 1 01 01", NULL},
        {L"y'\x5e74'", L"\x5143\x5e74", L"1\x5e74"},
    };
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Buffer[64];
    CHAR Picture[64], Expected[64], NumericOverride[64], Ansi[64];
    unsigned int i;
    int Size, Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        winetest_push_context("Japanese first year %u", i);
        Size = GetDateFormatEx(L"ja-JP", DATE_USE_ALT_CALENDAR, &ReiwaStart, Cases[i].Picture, NULL, 0, NULL);
        Result = GetDateFormatEx(L"ja-JP", DATE_USE_ALT_CALENDAR, &ReiwaStart, Cases[i].Picture,
                                 Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Result > 0 && Result == Size, "GetDateFormatEx returned %d, size query returned %d.\n", Result, Size);
        if (Result > 0)
            ok(!wcscmp(Buffer, Cases[i].Expected) || (Cases[i].NumericOverride && !wcscmp(Buffer, Cases[i].NumericOverride)),
               "GetDateFormatEx got %s, expected %s.\n", wine_dbgstr_w(Buffer), wine_dbgstr_w(Cases[i].Expected));

        Size = GetDateFormatW(Japanese, DATE_USE_ALT_CALENDAR, &ReiwaStart, Cases[i].Picture, NULL, 0);
        Result = GetDateFormatW(Japanese, DATE_USE_ALT_CALENDAR, &ReiwaStart, Cases[i].Picture, Buffer, ARRAYSIZE(Buffer));
        ok(Result > 0 && Result == Size, "GetDateFormatW returned %d, size query returned %d.\n", Result, Size);
        if (Result > 0)
            ok(!wcscmp(Buffer, Cases[i].Expected) || (Cases[i].NumericOverride && !wcscmp(Buffer, Cases[i].NumericOverride)),
               "GetDateFormatW got %s, expected %s.\n", wine_dbgstr_w(Buffer), wine_dbgstr_w(Cases[i].Expected));

        if (WideCharToMultiByte(932, 0, Cases[i].Picture, -1, Picture, ARRAYSIZE(Picture), NULL, NULL) &&
            WideCharToMultiByte(932, 0, Cases[i].Expected, -1, Expected, ARRAYSIZE(Expected), NULL, NULL) &&
            (!Cases[i].NumericOverride || WideCharToMultiByte(932, 0, Cases[i].NumericOverride, -1,
                                                             NumericOverride, ARRAYSIZE(NumericOverride), NULL, NULL)))
        {
            Size = GetDateFormatA(Japanese, DATE_USE_ALT_CALENDAR, &ReiwaStart, Picture, NULL, 0);
            Result = GetDateFormatA(Japanese, DATE_USE_ALT_CALENDAR, &ReiwaStart, Picture, Ansi, ARRAYSIZE(Ansi));
            ok(Result > 0 && Result == Size, "GetDateFormatA returned %d, size query returned %d.\n", Result, Size);
            if (Result > 0)
                ok(!strcmp(Ansi, Expected) || (Cases[i].NumericOverride && !strcmp(Ansi, NumericOverride)),
                   "GetDateFormatA got %s, expected %s.\n", wine_dbgstr_a(Ansi), wine_dbgstr_a(Expected));
        }
        else
            skip("Japanese code page is unavailable.\n");
        winetest_pop_context();
    }
}

struct japanese_picture_context
{
    const WCHAR *Expected;
    BOOL Found, Matches;
};

static BOOL CALLBACK FindJapanesePicture(LPWSTR Picture, CALID Calendar, LPARAM Param)
{
    struct japanese_picture_context *Context = (void *)Param;

    if (Calendar != CAL_JAPAN)
        return TRUE;
    Context->Found = TRUE;
    Context->Matches = !wcscmp(Picture, Context->Expected);
    return FALSE;
}

static void TestJapaneseAlternatePictures(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 23, 0, 0, 0, 0};
    static const struct
    {
        DWORD Flag;
        CALTYPE Type;
        const WCHAR *Picture, *Expected;
    }
    Cases[] =
    {
        {DATE_SHORTDATE, CAL_SSHORTDATE, L"ggy'\x5e74'M'\x6708'd'\x65e5'",
         L"\x4ee4\x548c" L"6\x5e74" L"4\x6708" L"23\x65e5"},
        {DATE_YEARMONTH, CAL_SYEARMONTH, L"ggy'\x5e74'M'\x6708'",
         L"\x4ee4\x548c" L"6\x5e74" L"4\x6708"},
    };
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Buffer[64];
    CHAR Ansi[64], Expected[64];
    unsigned int i;
    int Result, Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        const DWORD Flags = Cases[i].Flag | DATE_USE_ALT_CALENDAR;
        struct japanese_picture_context Context = {Cases[i].Picture, FALSE, FALSE};

        winetest_push_context("Japanese alternate picture %u", i);
        Result = GetCalendarInfoEx(L"ja-JP", CAL_JAPAN, NULL, Cases[i].Type, Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Result > 0 && !wcscmp(Buffer, Cases[i].Picture), "GetCalendarInfoEx got %s, expected %s.\n",
           Result ? wine_dbgstr_w(Buffer) : "(none)", wine_dbgstr_w(Cases[i].Picture));

        ok(EnumDateFormatsExEx(FindJapanesePicture, L"ja-JP", Cases[i].Flag, (LPARAM)&Context),
           "EnumDateFormatsExEx failed with %lu.\n", GetLastError());
        ok(Context.Found && Context.Matches, "Expected the Japanese calendar picture first among its formats.\n");

        Size = GetDateFormatEx(L"ja-JP", Flags, &Date, NULL, NULL, 0, NULL);
        Result = GetDateFormatEx(L"ja-JP", Flags, &Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Result > 0 && Result == Size && !wcscmp(Buffer, Cases[i].Expected), "GetDateFormatEx got %s, expected %s.\n",
           Result ? wine_dbgstr_w(Buffer) : "(none)", wine_dbgstr_w(Cases[i].Expected));

        Size = GetDateFormatW(Japanese, Flags, &Date, NULL, NULL, 0);
        Result = GetDateFormatW(Japanese, Flags, &Date, NULL, Buffer, ARRAYSIZE(Buffer));
        ok(Result > 0 && Result == Size && !wcscmp(Buffer, Cases[i].Expected), "GetDateFormatW got %s, expected %s.\n",
           Result ? wine_dbgstr_w(Buffer) : "(none)", wine_dbgstr_w(Cases[i].Expected));

        if (WideCharToMultiByte(932, 0, Cases[i].Expected, -1, Expected, ARRAYSIZE(Expected), NULL, NULL))
        {
            Size = GetDateFormatA(Japanese, Flags, &Date, NULL, NULL, 0);
            Result = GetDateFormatA(Japanese, Flags, &Date, NULL, Ansi, ARRAYSIZE(Ansi));
            ok(Result > 0 && Result == Size && !strcmp(Ansi, Expected), "GetDateFormatA got %s, expected %s.\n",
               Result ? wine_dbgstr_a(Ansi) : "(none)", wine_dbgstr_a(Expected));
        }
        else
            skip("Japanese code page is unavailable.\n");
        winetest_pop_context();
    }
}

static void TestJapaneseUserDefault(void)
{
    static const SYSTEMTIME Date = {2024, 4, 2, 23, 0, 0, 0, 0};
    static const WCHAR EraPicture[] = L"gg y yyyy/MM/dd";
    static const CHAR EraPictureAnsi[] = "gg y yyyy/MM/dd";
    static const struct
    {
        DWORD Flags;
        BOOL Custom;
        PCWSTR Expected;
    }
    Cases[] =
    {
        {DATE_SHORTDATE | DATE_USE_ALT_CALENDAR, FALSE, L"\x4ee4\x548c" L"6" L"\x5e74" L"4" L"\x6708" L"23" L"\x65e5"},
        {DATE_LONGDATE | DATE_USE_ALT_CALENDAR, FALSE, L"\x4ee4\x548c" L"6" L"\x5e74" L"4" L"\x6708" L"23" L"\x65e5"},
        {DATE_YEARMONTH | DATE_USE_ALT_CALENDAR, FALSE, L"\x4ee4\x548c" L"6" L"\x5e74" L"4" L"\x6708"},
        {0, TRUE, L"\x897f\x66a6" L" 24 2024/04/23"},
        {DATE_USE_ALT_CALENDAR, TRUE, L"\x4ee4\x548c" L" 6 06/04/23"},
    };
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Wide[80];
    CHAR Ansi[80], ExpectedAnsi[80];
    unsigned int i;
    int Size, Ret, Encoded;

    if (GetUserDefaultLCID() != Japanese)
        return;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        const DWORD Flags = Cases[i].Flags;
        PCWSTR Picture = Cases[i].Custom ? EraPicture : NULL;
        PCSTR PictureAnsi = Cases[i].Custom ? EraPictureAnsi : NULL;

        winetest_push_context("Japanese user default %u", i);
        Size = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, Flags, &Date, Picture, NULL, 0, NULL);
        Ret = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, Flags, &Date, Picture, Wide, ARRAYSIZE(Wide), NULL);
        ok(Ret > 0 && Ret == Size && !wcscmp(Wide, Cases[i].Expected), "GetDateFormatEx returned %d, %s.\n",
           Ret, wine_dbgstr_w(Ret > 0 ? Wide : NULL));
        Size = GetDateFormatW(LOCALE_USER_DEFAULT, Flags, &Date, Picture, NULL, 0);
        Ret = GetDateFormatW(LOCALE_USER_DEFAULT, Flags, &Date, Picture, Wide, ARRAYSIZE(Wide));
        ok(Ret > 0 && Ret == Size && !wcscmp(Wide, Cases[i].Expected), "GetDateFormatW returned %d, %s.\n",
           Ret, wine_dbgstr_w(Ret > 0 ? Wide : NULL));
        Encoded = WideCharToMultiByte(932, 0, Cases[i].Expected, -1, ExpectedAnsi, ARRAYSIZE(ExpectedAnsi), NULL, NULL);
        ok(Encoded > 0, "Could not encode the Japanese date.\n");
        if (Encoded > 0)
        {
            Size = GetDateFormatA(LOCALE_USER_DEFAULT, Flags, &Date, PictureAnsi, NULL, 0);
            Ret = GetDateFormatA(LOCALE_USER_DEFAULT, Flags, &Date, PictureAnsi, Ansi, ARRAYSIZE(Ansi));
            ok(Ret == Encoded && Ret == Size && !strcmp(Ansi, ExpectedAnsi), "GetDateFormatA returned %d, %s.\n",
               Ret, wine_dbgstr_a(Ret > 0 ? Ansi : NULL));
        }
        winetest_pop_context();
    }
}

static const WCHAR JapaneseEraMonthDay[] = L"M'\x6708'd'\x65e5'";

static BOOL CALLBACK CheckJapaneseMonthDay(LPWSTR Picture, CALID Calendar, LPARAM Param)
{
    unsigned int *Count = (void *)Param;

    if (Calendar == CAL_JAPAN)
    {
        if (!*Count)
            ok(!wcscmp(Picture, JapaneseEraMonthDay), "The Japanese era month-day picture was %s.\n",
               wine_dbgstr_w(Picture));
        ++*Count;
    }
    return TRUE;
}

static void TestJapaneseCalendarMetadata(void)
{
    static const struct
    {
        CALID Calendar;
        CALTYPE Type;
        const WCHAR *Expected;
    }
    Cases[] =
    {
        {CAL_GREGORIAN, CAL_SCALNAME, L"\x897f\x66a6 (\x65e5\x672c\x8a9e)"},
        {CAL_JAPAN, CAL_SCALNAME, L"\x548c\x66a6"},
        {CAL_GREGORIAN, CAL_SMONTHDAY, L"M\x6708" L"d\x65e5"},
        {CAL_JAPAN, CAL_SMONTHDAY, JapaneseEraMonthDay},
    };
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Buffer[64];
    unsigned int i, Count = 0;
    int Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALTYPE Type = Cases[i].Type | CAL_NOUSEROVERRIDE;

        Result = GetCalendarInfoEx(L"ja-JP", Cases[i].Calendar, NULL, Type, Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Result > 0 && !wcscmp(Buffer, Cases[i].Expected), "Japanese calendar metadata %u from Ex was %s.\n",
           i, Result ? wine_dbgstr_w(Buffer) : "(none)");
        Result = GetCalendarInfoW(Japanese, Cases[i].Calendar, Type, Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Result > 0 && !wcscmp(Buffer, Cases[i].Expected), "Japanese calendar metadata %u from W was %s.\n",
           i, Result ? wine_dbgstr_w(Buffer) : "(none)");
    }

    ok(EnumDateFormatsExEx(CheckJapaneseMonthDay, L"ja-JP", DATE_MONTHDAY, (LPARAM)&Count),
       "Japanese month-day enumeration failed with %lu.\n", GetLastError());
    ok(Count == 1, "Expected one Japanese era month-day picture, got %u.\n", Count);
}

struct japanese_date_pictures
{
    CALID Calendar;
    const WCHAR *const *Pictures;
    unsigned int Count, Index;
};

static BOOL CALLBACK CheckJapaneseDatePicture(LPWSTR Picture, CALID Calendar, LPARAM Param)
{
    struct japanese_date_pictures *Context = (void *)Param;

    if (Calendar == Context->Calendar)
    {
        if (Context->Index < Context->Count)
            ok(!wcscmp(Picture, Context->Pictures[Context->Index]),
               "Calendar %lu picture %u was %s, expected %s.\n", Calendar, Context->Index,
               wine_dbgstr_w(Picture), wine_dbgstr_w(Context->Pictures[Context->Index]));
        Context->Index++;
    }
    return TRUE;
}

static void TestJapaneseGregorianPictures(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 7, 0, 0, 0, 0};
    static const WCHAR *const ShortDate[] =
    {
        L"yyyy/MM/dd",
        L"yy/MM/dd",
        L"yy/M/d",
        L"yyyy/M/d",
        L"yyyy-MM-dd",
    };
    static const WCHAR *const LongDate[] =
    {
        L"yyyy'\x5e74'M'\x6708'd'\x65e5'",
        L"yyyy'\x5e74'MM'\x6708'dd'\x65e5'",
        L"yyyy'\x5e74'M'\x6708'd'\x65e5 'dddd",
        L"yyyy'\x5e74'MM'\x6708'dd'\x65e5 'dddd",
        L"yyyy'\x5e74'MMM'\x6708'd'\x65e5'",
        L"yyyy'\x5e74'MMM'\x6708'd'\x65e5 'dddd",
        L"yyyy'\x5e74'MMMMd'\x65e5'",
        L"yyyy'\x5e74'MMMMd'\x65e5 'dddd",
    };
    static const WCHAR *const YearMonth[] =
    {
        L"yyyy'\x5e74'M'\x6708'",
        L"yyyy'\x5e74'MMM'\x6708'",
        L"yyyy'\x5e74'MMMM",
    };
    static const WCHAR *const MonthDay[] =
    {
        L"M\x6708" L"d\x65e5",
        L"MMMMd\x65e5",
        L"M/d",
    };
    static const struct
    {
        DWORD Flags;
        CALTYPE CalendarType;
        LCTYPE LocaleType;
        const WCHAR *const *Pictures;
        unsigned int Count;
    }
    Cases[] =
    {
        {DATE_SHORTDATE, CAL_SSHORTDATE, LOCALE_SSHORTDATE, ShortDate, ARRAYSIZE(ShortDate)},
        {DATE_LONGDATE, CAL_SLONGDATE, LOCALE_SLONGDATE, LongDate, ARRAYSIZE(LongDate)},
        {DATE_YEARMONTH, CAL_SYEARMONTH, LOCALE_SYEARMONTH, YearMonth, ARRAYSIZE(YearMonth)},
        {DATE_MONTHDAY, CAL_SMONTHDAY, LOCALE_SMONTHDAY, MonthDay, ARRAYSIZE(MonthDay)},
    };
    WCHAR Buffer[64];
    CHAR Ansi[64];
    unsigned int i;
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    int Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Ret = GetCalendarInfoEx(L"ja-JP", CAL_GREGORIAN, NULL, Cases[i].CalendarType | CAL_NOUSEROVERRIDE,
                                Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Ret > 0 && !wcscmp(Buffer, Cases[i].Pictures[0]), "Gregorian calendar picture %u was %s.\n",
           i, Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
        Ret = GetLocaleInfoEx(L"ja-JP", Cases[i].LocaleType | LOCALE_NOUSEROVERRIDE, Buffer, ARRAYSIZE(Buffer));
        ok(Ret > 0 && !wcscmp(Buffer, Cases[i].Pictures[0]), "Gregorian locale picture %u was %s.\n",
           i, Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");

        if (GetUserDefaultLCID() != Japanese)
        {
            struct japanese_date_pictures Context = {CAL_GREGORIAN, Cases[i].Pictures, Cases[i].Count, 0};
            BOOL Result = EnumDateFormatsExEx(CheckJapaneseDatePicture, L"ja-JP", Cases[i].Flags,
                                             (LPARAM)&Context);
            ok(Result && Context.Index == Cases[i].Count, "Found %u Gregorian pictures for style %#lx, expected %u.\n",
               Context.Index, Cases[i].Flags, Cases[i].Count);
        }
    }

    Ret = GetDateFormatEx(L"ja-JP", DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, &Date, NULL, Buffer,
                          ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, L"2024/04/07"), "GetDateFormatEx gave %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatW(Japanese, DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, &Date, NULL, Buffer, ARRAYSIZE(Buffer));
    ok(Ret > 0 && !wcscmp(Buffer, L"2024/04/07"), "GetDateFormatW gave %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatA(Japanese, DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, &Date, NULL, Ansi, ARRAYSIZE(Ansi));
    ok(Ret > 0 && !strcmp(Ansi, "2024/04/07"), "GetDateFormatA gave %s.\n",
       Ret > 0 ? wine_dbgstr_a(Ansi) : "(none)");
}

static void TestJapaneseEraPictures(void)
{
    static const WCHAR *const ShortDate[] =
    {
        L"ggy'\x5e74'M'\x6708'd'\x65e5'",
        L"ggy/M/d",
        L"ggy'\x5e74'M'\x6708'd'\x65e5('ddd')'",
        L"y/M/d",
        L"ggy/MM/dd",
        L"yyyy/MM/dd",
    };
    static const WCHAR *const LongDate[] =
    {
        L"ggy'\x5e74'M'\x6708'd'\x65e5'",
        L"ggy'\x5e74'M'\x6708'd'\x65e5' dddd",
        L"ggy'\x5e74'MM'\x6708'dd'\x65e5'",
        L"ggy'\x5e74'MM'\x6708'dd'\x65e5' dddd",
        L"ggy'\x5e74'MMM'\x6708'd'\x65e5'",
        L"ggy'\x5e74'MMM'\x6708'd'\x65e5' dddd",
        L"ggy'\x5e74'MMMMd'\x65e5'",
        L"ggy'\x5e74'MMMMd'\x65e5' dddd",
        L"ggy'\x5e74'M'\x6708'd'\x65e5('ddd')'",
        L"y'\x5e74'M'\x6708'd'\x65e5'",
    };
    static const WCHAR *const YearMonth[] =
    {
        L"ggy'\x5e74'M'\x6708'",
    };
    static const struct
    {
        DWORD Flags;
        const WCHAR *const *Pictures;
        unsigned int Count;
    }
    Cases[] =
    {
        {DATE_SHORTDATE, ShortDate, ARRAYSIZE(ShortDate)},
        {DATE_LONGDATE, LongDate, ARRAYSIZE(LongDate)},
        {DATE_YEARMONTH, YearMonth, ARRAYSIZE(YearMonth)},
    };
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    unsigned int i;

    if (GetUserDefaultLCID() == Japanese)
        return;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct japanese_date_pictures Context = {CAL_JAPAN, Cases[i].Pictures, Cases[i].Count, 0};
        BOOL Result = EnumDateFormatsExEx(CheckJapaneseDatePicture, L"ja-JP", Cases[i].Flags, (LPARAM)&Context);

        ok(Result && Context.Index == Cases[i].Count, "Found %u Japanese era pictures for style %#lx, expected %u.\n",
           Context.Index, Cases[i].Flags, Cases[i].Count);
    }
}

static void TestJapaneseOptionalCalendars(void)
{
    static const WCHAR *const Locales[] = {L"ja-JP", L"ja"};
    static const WCHAR *const ShortDate[] = {L"M/d/yyyy", L"M/d/yy", L"MM/dd/yy", L"MM/dd/yyyy"};
    static const WCHAR *const LongDate[] = {L"dddd, MMMM dd, yyyy", L"MMMM dd, yyyy"};
    static const WCHAR *const YearMonth[] = {L"MMMM, yyyy"};
    static const WCHAR *const MonthDay[] = {L"MMMM dd", L"M/d"};
    static const struct
    {
        CALTYPE Type;
        const WCHAR *Text;
    }
    Metadata[] =
    {
        {CAL_SCALNAME, L"\x897f\x66a6 (\x82f1\x8a9e)"},
        {CAL_SSHORTDATE, L"M/d/yyyy"},
        {CAL_SLONGDATE, L"dddd, MMMM dd, yyyy"},
        {CAL_SYEARMONTH, L"MMMM, yyyy"},
        {CAL_SMONTHDAY, L"MMMM dd"},
        {CAL_SERASTRING, L"A.D."},
    },
    NeutralGregorian[] =
    {
        {CAL_SCALNAME, L"\x897f\x66a6 (\x65e5\x672c\x8a9e)"},
        {CAL_SSHORTDATE, L"yyyy/MM/dd"},
        {CAL_SLONGDATE, L"yyyy'\x5e74'M'\x6708'd'\x65e5'"},
        {CAL_SYEARMONTH, L"yyyy'\x5e74'M'\x6708'"},
        {CAL_SMONTHDAY, L"M\x6708" L"d\x65e5"},
    };
    static const struct
    {
        DWORD Flags;
        const WCHAR *const *Pictures;
        unsigned int Count;
    }
    Cases[] =
    {
        {DATE_SHORTDATE, ShortDate, ARRAYSIZE(ShortDate)},
        {DATE_LONGDATE, LongDate, ARRAYSIZE(LongDate)},
        {DATE_YEARMONTH, YearMonth, ARRAYSIZE(YearMonth)},
        {DATE_MONTHDAY, MonthDay, ARRAYSIZE(MonthDay)},
    };
    WCHAR Buffer[64];
    unsigned int i, j;
    int Ret;

    for (i = 0; i < ARRAYSIZE(NeutralGregorian); ++i)
    {
        Ret = GetCalendarInfoEx(L"ja", CAL_GREGORIAN, NULL, NeutralGregorian[i].Type | CAL_NOUSEROVERRIDE,
                                Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Ret > 0 && !wcscmp(Buffer, NeutralGregorian[i].Text), "Neutral Japanese Gregorian field %#lx was %s.\n",
           NeutralGregorian[i].Type, Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    }

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        for (j = 0; j < ARRAYSIZE(Metadata); ++j)
        {
            Ret = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN_US, NULL, Metadata[j].Type | CAL_NOUSEROVERRIDE,
                                    Buffer, ARRAYSIZE(Buffer), NULL);
            ok(Ret > 0 && !wcscmp(Buffer, Metadata[j].Text), "Locale %u U.S. Gregorian field %#lx was %s.\n",
               i, Metadata[j].Type, Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
        }

        for (j = 0; j < ARRAYSIZE(Cases); ++j)
        {
            struct japanese_date_pictures Context = {CAL_GREGORIAN_US, Cases[j].Pictures, Cases[j].Count, 0};
            BOOL Result = EnumDateFormatsExEx(CheckJapaneseDatePicture, Locales[i], Cases[j].Flags, (LPARAM)&Context);

            ok(Result && Context.Index == Cases[j].Count,
               "Locale %u had %u U.S. Gregorian pictures for style %#lx, expected %u.\n",
               i, Context.Index, Cases[j].Flags, Cases[j].Count);
        }
    }
}

struct japanese_user_pictures
{
    const WCHAR *First, *Second;
    CALID FirstCalendar, SecondCalendar;
    unsigned int Count;
    BOOL FirstMatches, SecondMatches;
};

static BOOL CALLBACK CheckJapaneseUserPicture(LPWSTR Picture, CALID Calendar, LPARAM Param)
{
    struct japanese_user_pictures *Context = (void *)Param;

    if (Context->Count == 0)
        Context->FirstMatches = Calendar == Context->FirstCalendar && !wcscmp(Picture, Context->First);
    else if (Context->Count == 1)
        Context->SecondMatches = Calendar == Context->SecondCalendar && !wcscmp(Picture, Context->Second);
    Context->Count++;
    return TRUE;
}

static unsigned int JapaneseShortPictureMatches;

static BOOL CALLBACK CountJapaneseShortPicture(LPWSTR Picture)
{
    if (!wcscmp(Picture, L"yyyy/MM/dd"))
        JapaneseShortPictureMatches++;
    return TRUE;
}

static void CheckJapaneseUserPictures(const WCHAR *Locale, DWORD Flags, CALID FirstCalendar,
                                     const WCHAR *First, const WCHAR *Second, unsigned int Count)
{
    struct japanese_user_pictures Context = {First, Second, FirstCalendar, CAL_GREGORIAN, 0, FALSE, FALSE};
    BOOL Result = EnumDateFormatsExEx(CheckJapaneseUserPicture, Locale, Flags, (LPARAM)&Context);

    ok(Result && Context.Count == Count && Context.FirstMatches && Context.SecondMatches,
       "Japanese user pictures for %#lx and %s gave count %u and matches %d, %d, expected count %u.\n",
       Flags, wine_dbgstr_w(Locale), Context.Count, Context.FirstMatches, Context.SecondMatches, Count);
}

static void TestJapaneseUserPictureSelection(void)
{
    static const struct
    {
        DWORD Flags;
        LCTYPE Type;
        const WCHAR *Builtin, *Next, *Distinct, *Known;
        unsigned int Count;
    }
    Cases[] =
    {
        {DATE_SHORTDATE, LOCALE_SSHORTDATE, L"yyyy/MM/dd", L"yy/MM/dd",
         L"yyyy'-Probe-'MM'-'dd", L"yy/MM/dd", 15},
        {DATE_LONGDATE, LOCALE_SLONGDATE, L"yyyy'\x5e74'M'\x6708'd'\x65e5'", L"yyyy'\x5e74'MM'\x6708'dd'\x65e5'",
         L"yyyy'-Long-'MM'-'dd", L"yyyy'\x5e74'MM'\x6708'dd'\x65e5'", 20},
        {DATE_YEARMONTH, LOCALE_SYEARMONTH, L"yyyy'\x5e74'M'\x6708'", L"yyyy'\x5e74'MMM'\x6708'",
         L"yyyy'-Month-'MM", L"yyyy'\x5e74'MMM'\x6708'", 5},
    };
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Saved[ARRAYSIZE(Cases)][128], Calendar[8];
    unsigned int i;

    if (GetUserDefaultLCID() != Japanese)
        return;

    if (!GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, Calendar, ARRAYSIZE(Calendar)))
    {
        skip("The Japanese user calendar is unavailable.\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
        if (!GetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Type, Saved[i], ARRAYSIZE(Saved[i])))
        {
            skip("The Japanese user date picture for %#lx is unavailable.\n", Cases[i].Type);
            return;
        }

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, L"1"), "Could not select Gregorian dates.\n");
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Type, Cases[i].Distinct), "Could not set a distinct picture.\n");
        CheckJapaneseUserPictures(L"ja-JP", Cases[i].Flags, CAL_GREGORIAN, Cases[i].Distinct, Cases[i].Builtin,
                                  Cases[i].Count + 1);
        CheckJapaneseUserPictures(L"ja", Cases[i].Flags, CAL_GREGORIAN, Cases[i].Builtin, Cases[i].Next,
                                  Cases[i].Count);
        ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Type, Cases[i].Known), "Could not set a built-in picture.\n");
        CheckJapaneseUserPictures(NULL, Cases[i].Flags, CAL_GREGORIAN, Cases[i].Known, Cases[i].Builtin,
                                  Cases[i].Count);
        ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Type, Cases[i].Builtin), "Could not set the default picture.\n");
    }

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, L"3"), "Could not select Japanese era dates.\n");
    CheckJapaneseUserPictures(NULL, DATE_SHORTDATE, CAL_JAPAN, Cases[0].Builtin, Cases[0].Builtin, Cases[0].Count);
    CheckJapaneseUserPictures(L"ja-JP", DATE_LONGDATE, CAL_JAPAN, Cases[1].Builtin, Cases[1].Builtin, Cases[1].Count + 1);
    CheckJapaneseUserPictures(NULL, DATE_YEARMONTH, CAL_JAPAN, Cases[2].Builtin, Cases[2].Builtin, Cases[2].Count + 1);
    CheckJapaneseUserPictures(NULL, DATE_MONTHDAY, CAL_GREGORIAN, L"M\x6708" L"d\x65e5", L"MMMMd\x65e5", 6);

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, L"2"), "Could not select U.S. Gregorian dates.\n");
    CheckJapaneseUserPictures(NULL, DATE_SHORTDATE, CAL_GREGORIAN_US, Cases[0].Builtin, Cases[0].Builtin,
                              Cases[0].Count + 1);
    JapaneseShortPictureMatches = 0;
    ok(EnumDateFormatsW(CountJapaneseShortPicture, LOCALE_USER_DEFAULT, DATE_SHORTDATE),
       "EnumDateFormatsW failed with %lu.\n", GetLastError());
    ok(JapaneseShortPictureMatches == 1, "The legacy callback received the selected short picture %u times.\n",
       JapaneseShortPictureMatches);

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, Calendar), "Could not restore the user calendar.\n");
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
        ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[i].Type, Saved[i]), "Could not restore the user date picture.\n");
}

static void TestJapaneseSelectedDateFormat(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 7, 0, 0, 0, 0};
    static const SYSTEMTIME Historical = {1704, 1, 0, 1, 0, 0, 0, 0};
    static const WCHAR Gregorian[] = L"2024/04/07";
    static const WCHAR Era[] = L"\x4ee4\x548c 06/04/07";
    static const WCHAR Alternate[] = L"\x4ee4\x548c" L"6\x5e74" L"4\x6708" L"7\x65e5";
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Calendar[8], Saved[128], Buffer[64];
    CHAR Ansi[64], ExpectedAnsi[64];
    int Ret;

    if (GetUserDefaultLCID() != Japanese)
        return;
    if (!GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, Calendar, ARRAYSIZE(Calendar)) ||
        !GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Saved, ARRAYSIZE(Saved)))
    {
        skip("The Japanese user calendar or date picture is unavailable.\n");
        return;
    }

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, L"3"), "Could not select Japanese era dates.\n");
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, L"yyyy/MM/dd"), "Could not set the short picture.\n");
    Ret = GetDateFormatEx(L"ja-JP", DATE_SHORTDATE, &Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, L"06/04/07"), "The selected Japanese calendar produced %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &Date, NULL, Buffer, ARRAYSIZE(Buffer));
    ok(Ret > 0 && !wcscmp(Buffer, L"06/04/07"), "The Japanese user locale alias produced %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatA(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &Date, NULL, Ansi, ARRAYSIZE(Ansi));
    ok(Ret > 0 && !strcmp(Ansi, "06/04/07"), "The ANSI Japanese user locale alias produced %s.\n",
       Ret > 0 ? wine_dbgstr_a(Ansi) : "(none)");

    Ret = GetDateFormatEx(NULL, 0, &Date, L"gg yy/MM/dd", Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, Era), "The selected calendar with a custom era picture produced %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    if (WideCharToMultiByte(932, 0, Era, -1, ExpectedAnsi, ARRAYSIZE(ExpectedAnsi), NULL, NULL))
    {
        Ret = GetDateFormatA(Japanese, 0, &Date, "gg yy/MM/dd", Ansi, ARRAYSIZE(Ansi));
        ok(Ret > 0 && !strcmp(Ansi, ExpectedAnsi), "The ANSI custom era picture produced %s.\n",
           Ret > 0 ? wine_dbgstr_a(Ansi) : "(none)");
    }
    else
        skip("Japanese code page is unavailable.\n");

    Ret = GetDateFormatEx(L"ja-JP", DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, &Date, NULL,
                          Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, Gregorian), "The Japanese built-in Gregorian date was %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatEx(L"ja", DATE_SHORTDATE, &Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, Gregorian), "The neutral Japanese date was %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatEx(L"ja", DATE_SHORTDATE | DATE_USE_ALT_CALENDAR, &Date, NULL,
                          Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, Alternate), "The neutral Japanese alternate date was %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, L"yyyy'-Probe-'MM'-'dd"),
       "Could not set the custom Japanese picture.\n");
    Ret = GetDateFormatEx(L"ja", DATE_SHORTDATE, &Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, Gregorian), "The neutral Japanese date with a user picture was %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatEx(NULL, DATE_SHORTDATE, &Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, L"06-Probe-04-07"), "The Japanese user date with a custom picture was %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");

    Ret = GetDateFormatEx(NULL, 0, &Historical, L"yyyy/MM/dd gg", Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, L"1704/01/01 \x660e\x6cbb"), "The Japanese date before the first era was %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");
    Ret = GetDateFormatEx(NULL, DATE_SHORTDATE | DATE_USE_ALT_CALENDAR, &Historical, NULL,
                          Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, L"\x660e\x6cbb" L"4\x5e74" L"1\x6708" L"1\x65e5"),
       "The Japanese alternate date before the first era was %s.\n", Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, L"2"), "Could not select the U.S. Gregorian calendar.\n");
    Ret = GetDateFormatEx(L"ja-JP", 0, &Date, L"gg yy/MM/dd", Buffer, ARRAYSIZE(Buffer), NULL);
    ok(Ret > 0 && !wcscmp(Buffer, L"A.D. 24/04/07"), "The U.S. Gregorian era picture produced %s.\n",
       Ret > 0 ? wine_dbgstr_w(Buffer) : "(none)");

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, Calendar), "Could not restore the user calendar.\n");
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Saved), "Could not restore the user date picture.\n");
}

struct calendar_picture_count
{
    unsigned int Total;
    unsigned int Limit;
};

static BOOL CALLBACK CountCalendarPicture(LPWSTR Picture, CALID Calendar, LPWSTR Reserved, LPARAM Param)
{
    struct calendar_picture_count *Context = (void *)Param;

    Context->Total++;
    return !Context->Limit || Context->Total < Context->Limit;
}

static BOOL CALLBACK StopCalendarPictureA(LPSTR Picture)
{
    return FALSE;
}

static BOOL CALLBACK StopCalendarPictureExA(LPSTR Picture, CALID Calendar)
{
    return FALSE;
}

static void TestCalendarPictureEnumeration(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        CALTYPE Type;
        unsigned int Count;
    }
    Cases[] =
    {
        {L"ja-JP", ENUM_ALL_CALENDARS, CAL_SCALNAME, 3},
        {L"ja-JP", ENUM_ALL_CALENDARS, CAL_SSHORTDATE, 15},
        {L"ja-JP", ENUM_ALL_CALENDARS, CAL_SLONGDATE, 20},
        {L"ja-JP", ENUM_ALL_CALENDARS, CAL_SYEARMONTH, 5},
        {L"ja-JP", ENUM_ALL_CALENDARS, CAL_SMONTHDAY, 6},
        {L"ja", CAL_JAPAN, CAL_SSHORTDATE, 6},
        {L"ja", CAL_JAPAN, CAL_SLONGDATE, 10},
        {L"ja", CAL_GREGORIAN, CAL_SYEARMONTH, 3},
        {L"en-US", CAL_GREGORIAN_US, CAL_SLONGDATE, 2},
        {L"en-US", ENUM_ALL_CALENDARS, CAL_SMONTHDAY, 5},
        {L"th-TH", CAL_THAI, CAL_SSHORTDATE, 7},
        {L"th-TH", ENUM_ALL_CALENDARS, CAL_SLONGDATE, 6},
    };
    struct calendar_picture_count Stop = {0, 2};
    unsigned int i;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct calendar_picture_count Context = {0};
        Result = EnumCalendarInfoExEx(CountCalendarPicture, Cases[i].Locale, Cases[i].Calendar, NULL,
                                      Cases[i].Type, (LPARAM)&Context);
        ok(Result && Context.Total == Cases[i].Count, "Calendar info case %u returned %d with %u pictures, expected %u.\n",
           i, Result, Context.Total, Cases[i].Count);
    }

    Result = EnumCalendarInfoExEx(CountCalendarPicture, L"ja-JP", CAL_JAPAN, NULL, CAL_SLONGDATE, (LPARAM)&Stop);
    ok(Result && Stop.Total == Stop.Limit, "An early callback stop returned %d with %u pictures.\n", Result, Stop.Total);

    SetLastError(0xdeadbeef);
    Result = EnumCalendarInfoA(StopCalendarPictureA, 0x0409, CAL_GREGORIAN, CAL_SMONTHDAY);
    ok(!Result && GetLastError() == ERROR_INVALID_FLAGS, "The ANSI month-day request returned %d and error %lu.\n",
       Result, GetLastError());
    SetLastError(0xdeadbeef);
    Result = EnumCalendarInfoExA(StopCalendarPictureExA, 0x0411, ENUM_ALL_CALENDARS, CAL_SMONTHDAY);
    ok(!Result && GetLastError() == ERROR_INVALID_FLAGS, "The extended ANSI month-day request returned %d and error %lu.\n",
       Result, GetLastError());
}

static unsigned int EnglishShortPictureMatches;

static BOOL CALLBACK CountEnglishShortPicture(LPWSTR Picture)
{
    if (!wcscmp(Picture, L"M/d/yyyy"))
        EnglishShortPictureMatches++;
    return TRUE;
}

static void TestEnglishPicturesForAnotherUserLocale(void)
{
    const LCID English = MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT);

    if (GetUserDefaultLCID() == English)
        return;

    EnglishShortPictureMatches = 0;
    ok(EnumDateFormatsW(CountEnglishShortPicture, English, DATE_SHORTDATE),
       "EnumDateFormatsW failed with %lu.\n", GetLastError());
    ok(EnglishShortPictureMatches == 2, "The named English calendars returned the short picture %u times.\n",
       EnglishShortPictureMatches);
}

struct era_sequence
{
    const WCHAR *const *Values;
    unsigned int Count;
    unsigned int Index;
    BOOL Match;
};

static BOOL CALLBACK CheckCalendarEra(LPWSTR Value, CALID Calendar, LPWSTR Reserved, LPARAM Param)
{
    struct era_sequence *Context = (void *)Param;

    if (Calendar != CAL_JAPAN || Context->Index >= Context->Count ||
        wcscmp(Value, Context->Values[Context->Index]))
        Context->Match = FALSE;
    Context->Index++;
    return TRUE;
}

static void TestCalendarEraEnumeration(void)
{
    static const WCHAR *const EraNames[] =
    {
        L"\x4ee4\x548c", L"\x5e73\x6210", L"\x662d\x548c", L"\x5927\x6b63", L"\x660e\x6cbb",
    };
    static const WCHAR *const EraAbbreviations[] =
    {
        L"\x4ee4", L"\x5e73", L"\x662d", L"\x5927", L"\x660e",
    };
    static const WCHAR *const EraYears[] = {L"2019", L"1989", L"1926", L"1912", L"1868"};
    struct era_sequence Names = {EraNames, ARRAYSIZE(EraNames), 0, TRUE};
    struct era_sequence Abbreviations = {EraAbbreviations, ARRAYSIZE(EraAbbreviations), 0, TRUE};
    struct era_sequence Years = {EraYears, ARRAYSIZE(EraYears), 0, TRUE};
    struct calendar_picture_count Stop = {0, 2}, Gregorian = {0}, Thai = {0};
    BOOL Result;

    Result = EnumCalendarInfoExEx(CheckCalendarEra, L"ja-JP", CAL_JAPAN, NULL,
                                  CAL_SERASTRING, (LPARAM)&Names);
    ok(Result && Names.Match && Names.Index == Names.Count, "Enumerating Japanese era names returned %d with %u values.\n",
       Result, Names.Index);
    Result = EnumCalendarInfoExEx(CheckCalendarEra, L"ja", CAL_JAPAN, NULL,
                                  CAL_SABBREVERASTRING, (LPARAM)&Abbreviations);
    ok(Result && Abbreviations.Match && Abbreviations.Index == Abbreviations.Count,
       "Enumerating Japanese era abbreviations returned %d with %u values.\n", Result, Abbreviations.Index);
    Result = EnumCalendarInfoExEx(CheckCalendarEra, L"ja-JP", ENUM_ALL_CALENDARS, NULL,
                                  CAL_IYEAROFFSETRANGE, (LPARAM)&Years);
    ok(Result && Years.Match && Years.Index == Years.Count, "Enumerating Japanese era years returned %d with %u values.\n",
       Result, Years.Index);
    Result = EnumCalendarInfoExEx(CountCalendarPicture, L"ja-JP", CAL_JAPAN, NULL,
                                  CAL_SERASTRING, (LPARAM)&Stop);
    ok(Result && Stop.Total == Stop.Limit, "An early era callback stop returned %d with %u values.\n", Result, Stop.Total);
    Result = EnumCalendarInfoExEx(CountCalendarPicture, L"en-US", CAL_GREGORIAN, NULL,
                                  CAL_IYEAROFFSETRANGE, (LPARAM)&Gregorian);
    ok(Result && !Gregorian.Total, "Enumerating Gregorian offsets returned %d with %u values.\n", Result, Gregorian.Total);
    Result = EnumCalendarInfoExEx(CountCalendarPicture, L"th-TH", ENUM_ALL_CALENDARS, NULL,
                                  CAL_IYEAROFFSETRANGE, (LPARAM)&Thai);
    ok(Result && Thai.Total == 1, "Enumerating Thai offsets returned %d with %u values.\n", Result, Thai.Total);
    SetLastError(0xdeadbeef);
    Result = EnumCalendarInfoExA(StopCalendarPictureExA, 0x0411, CAL_JAPAN, CAL_SABBREVERASTRING);
    ok(!Result && GetLastError() == ERROR_INVALID_FLAGS, "The ANSI abbreviation request returned %d and error %lu.\n",
       Result, GetLastError());
}

static void TestCalendarEraLabels(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        CALTYPE Field;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"en-US", CAL_GREGORIAN, CAL_SERASTRING, L"A.D."},
        {L"en", CAL_GREGORIAN, CAL_SERASTRING, L"A.D."},
        {L"en-GB", CAL_GREGORIAN, CAL_SERASTRING, L"A.D."},
        {L"th-TH", CAL_THAI, CAL_SABBREVERASTRING, L"\x0e1e.\x0e28."},
        {L"th", CAL_THAI, CAL_SABBREVERASTRING, L"\x0e1e.\x0e28."},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, Cases[i].Calendar, NULL,
                                 Cases[i].Field, Value, ARRAYSIZE(Value), NULL);
        ok(Size > 0 && !wcscmp(Value, Cases[i].Expected), "Calendar era name %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestEnglishGregorianEraPictures(void)
{
    static const struct
    {
        const WCHAR *Name;
        LCID Id;
    } Locales[] = {{L"en-US", 0x0409}, {L"en", 0x0009}, {L"en-GB", 0x0809}};
    static const struct
    {
        const WCHAR *Wide;
        const CHAR *Ansi;
        const WCHAR *ExpectedWide;
        const CHAR *ExpectedAnsi;
    } Pictures[] =
    {
        {L"g yyyy/MM/dd", "g yyyy/MM/dd", L"A.D. 2024/04/07", "A.D. 2024/04/07"},
        {L"gg yyyy/MM/dd", "gg yyyy/MM/dd", L"A.D. 2024/04/07", "A.D. 2024/04/07"},
        {L"'g' yyyy/MM/dd", "'g' yyyy/MM/dd", L"g 2024/04/07", "g 2024/04/07"},
        {L"yyyy/MM/dd", "yyyy/MM/dd", L"2024/04/07", "2024/04/07"},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    WCHAR Wide[32];
    CHAR Ansi[32];
    unsigned int i, j;
    INT Ret;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    for (j = 0; j < ARRAYSIZE(Pictures); ++j)
    {
        INT WideSize = wcslen(Pictures[j].ExpectedWide) + 1;
        INT AnsiSize = strlen(Pictures[j].ExpectedAnsi) + 1;

        Ret = GetDateFormatEx(Locales[i].Name, 0, &Date, Pictures[j].Wide, Wide, ARRAYSIZE(Wide), NULL);
        ok(Ret == WideSize && !wcscmp(Wide, Pictures[j].ExpectedWide),
           "Named English picture %u/%u returned %d and %s.\n", i, j, Ret, Ret > 0 ? wine_dbgstr_w(Wide) : "(none)");
        Ret = GetDateFormatW(Locales[i].Id, 0, &Date, Pictures[j].Wide, Wide, ARRAYSIZE(Wide));
        ok(Ret == WideSize && !wcscmp(Wide, Pictures[j].ExpectedWide),
           "Wide English picture %u/%u returned %d and %s.\n", i, j, Ret, Ret > 0 ? wine_dbgstr_w(Wide) : "(none)");
        Ret = GetDateFormatA(Locales[i].Id, 0, &Date, Pictures[j].Ansi, Ansi, ARRAYSIZE(Ansi));
        ok(Ret == AnsiSize && !strcmp(Ansi, Pictures[j].ExpectedAnsi),
           "ANSI English picture %u/%u returned %d and %s.\n", i, j, Ret, Ret > 0 ? Ansi : "(none)");
    }
}

static void TestEnglishGregorianEraLabels(void)
{
    static const WCHAR *const Locales[] = {L"en-AU", L"en-CA", L"en-IN"};
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    WCHAR Value[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN, NULL, CAL_SERASTRING, Value, ARRAYSIZE(Value), NULL);
        ok(Size == 5 && !wcscmp(Value, L"A.D."), "English Gregorian label %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Locales[i], 0, &Date, L"g yyyy/MM/dd", Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(L"A.D. 2024/04/07") && !wcscmp(Value, L"A.D. 2024/04/07"), "English Gregorian date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestLocalizedGregorianEraLabels(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ko-KR", CAL_SERASTRING, L"\xc11c\xae30"},
        {L"ko-KR", CAL_SABBREVERASTRING, L"\xc11c\xae30"},
        {L"ru-RU", CAL_SERASTRING, L"\x043d\x0430\x0448\x0430 \x044d\x0440\x0430"},
    };
    unsigned int i;
    WCHAR Value[32];
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_GREGORIAN, NULL, Cases[i].Type,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Localized Gregorian label %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestLocalizedGregorianEraPictures(void)
{
    static const struct
    {
        const WCHAR *Name;
        const WCHAR *Era;
    } Locales[] =
    {
        {L"de-DE", L"n. Chr."},
        {L"fr-FR", L"ap. J.-C."},
        {L"ko-KR", L"\xc11c\xae30"},
        {L"ru-RU", L"\x043d\x0430\x0448\x0430 \x044d\x0440\x0430"},
        {L"zh-TW", L"\x897f\x5143"},
    };
    static const WCHAR *const Pictures[] = {L"g yyyy/MM/dd", L"gg yyyy/MM/dd"};
    static const WCHAR Suffix[] = L" 2024/04/07";
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    WCHAR Value[64];
    unsigned int i, j;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    for (j = 0; j < ARRAYSIZE(Pictures); ++j)
    {
        INT EraSize = wcslen(Locales[i].Era);

        Size = GetDateFormatEx(Locales[i].Name, 0, &Date, Pictures[j], Value, ARRAYSIZE(Value), NULL);
        ok(Size == EraSize + ARRAYSIZE(Suffix) && !wcsncmp(Value, Locales[i].Era, EraSize) &&
           !wcscmp(Value + EraSize, Suffix), "Localized Gregorian date picture %u/%u returned %d and %s.\n",
           i, j, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestKoreanGregorianCalendarPictures(void)
{
    static const WCHAR *const Locales[] = {L"ko-KR", L"ko", L"ko-KP"};
    static const WCHAR *const Pictures[][4] =
    {
        {L"yyyy-MM-dd", L"yyyy'\xb144' M'\xc6d4' d'\xc77c' dddd", L"yyyy'\xb144' M'\xc6d4'", L"M\xc6d4 d\xc77c"},
        {L"yyyy-MM-dd", L"yyyy'\xb144' M'\xc6d4' d'\xc77c' dddd", L"yyyy'\xb144' M'\xc6d4'", L"M\xc6d4 d\xc77c"},
        {L"yyyy. M. d.", L"yyyy\xb144 M\xc6d4 d\xc77c dddd", L"yyyy\xb144 MMMM", L"MMMM d\xc77c"},
    };
    static const CALTYPE Fields[] = {CAL_SSHORTDATE, CAL_SLONGDATE, CAL_SYEARMONTH, CAL_SMONTHDAY};
    WCHAR Value[128];
    unsigned int i, j;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    for (j = 0; j < ARRAYSIZE(Fields); ++j)
    {
        Size = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN, NULL, Fields[j], Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Pictures[i][j]) + 1 && !wcscmp(Value, Pictures[i][j]),
           "Korean Gregorian picture %u/%u returned %d and %s.\n", i, j, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestKoreanDangiCalendarData(void)
{
    static const WCHAR *const Locales[] = {L"ko-KR", L"ko"};
    static const struct
    {
        CALTYPE Field;
        const WCHAR *Expected;
    } Dangi[] =
    {
        {CAL_SERASTRING, L"\xb2e8\xae30"},
        {CAL_SABBREVERASTRING, L"\xb2e8\xae30"},
        {CAL_SCALNAME, L"\xb2e8\xae30"},
        {CAL_SSHORTDATE, L"gg yyyy-MM-dd"},
        {CAL_SLONGDATE, L"gg yyyy'\xb144' M'\xc6d4' d'\xc77c' dddd"},
        {CAL_SYEARMONTH, L"gg yyyy'\xb144' M'\xc6d4'"},
        {CAL_SMONTHDAY, L"M'\xc6d4' d'\xc77c'"},
    };
    WCHAR Value[128];
    unsigned int i, j;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN, NULL, CAL_SCALNAME, Value, ARRAYSIZE(Value), NULL);
        ok(Size > 0 && !wcscmp(Value, L"\xc11c\xae30(\xd55c\xae00)"),
           "Korean Gregorian calendar name %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        for (j = 0; j < ARRAYSIZE(Dangi); ++j)
        {
            Size = GetCalendarInfoEx(Locales[i], CAL_KOREA, NULL, Dangi[j].Field, Value, ARRAYSIZE(Value), NULL);
            ok(Size == wcslen(Dangi[j].Expected) + 1 && !wcscmp(Value, Dangi[j].Expected),
               "Dangi field %u/%u returned %d and %s.\n", i, j, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        }
    }
}

static void TestKoreanUSGregorianCalendar(void)
{
    static const WCHAR *const Locales[] = {L"ko-KR", L"ko"};
    WCHAR Label[32];
    unsigned int i;
    INT Size;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        struct calendar_picture_count Names = {0};
        Size = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN_US, NULL, CAL_SCALNAME, Label, ARRAYSIZE(Label), NULL);
        ok(Size > 0 && !wcscmp(Label, L"\xc11c\xae30 (\xc601\xc5b4)"),
           "Korean U.S. Gregorian name %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Label) : "(none)");
        Result = EnumCalendarInfoExEx(CountCalendarPicture, Locales[i], ENUM_ALL_CALENDARS, NULL, CAL_SCALNAME, (LPARAM)&Names);
        ok(Result && Names.Total == 3, "Korean calendar list %u returned %d with %u names.\n", i, Result, Names.Total);
    }
}

static void TestKoreanAlternateDateFormat(void)
{
    static const WCHAR *const Locales[] = {L"ko-KR", L"ko"};
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    static const SYSTEMTIME LastDate = {9999, 12, 0, 31};
    static const struct
    {
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {DATE_USE_ALT_CALENDAR, L"g yyyy/MM/dd", L"\xb2e8\xae30 4357/04/07"},
        {DATE_USE_ALT_CALENDAR, L"gg yy/MM/dd", L"\xb2e8\xae30 57/04/07"},
        {DATE_USE_ALT_CALENDAR, NULL, L"\xb2e8\xae30 4357-04-07"},
        {DATE_USE_ALT_CALENDAR | DATE_LONGDATE, NULL, L"\xb2e8\xae30 4357\xb144 4\xc6d4 7\xc77c \xc77c\xc694\xc77c"},
        {DATE_USE_ALT_CALENDAR | DATE_YEARMONTH, NULL, L"\xb2e8\xae30 4357\xb144 4\xc6d4"},
        {0, L"g yyyy/MM/dd", L"\xc11c\xae30 2024/04/07"},
    };
    WCHAR Value[128];
    unsigned int i, j;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    for (j = 0; j < ARRAYSIZE(Cases); ++j)
    {
        Size = GetDateFormatEx(Locales[i], Cases[j].Flags, &Date, Cases[j].Picture, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[j].Expected) + 1 && !wcscmp(Value, Cases[j].Expected),
           "Korean date %u/%u returned %d and %s.\n", i, j, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    Size = GetDateFormatW(0x0412, DATE_USE_ALT_CALENDAR, &LastDate, L"yyyy", Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(L"12332") && !wcscmp(Value, L"12332"),
       "The last supported Korean year returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ko-KP", DATE_USE_ALT_CALENDAR, &Date, L"g yyyy/MM/dd", Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(L"AD 2024/04/07") && !wcscmp(Value, L"AD 2024/04/07"),
       "The North Korean alternate date returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
}

static void TestMalaysianEnglishHijriCalendar(void)
{
    static const struct
    {
        CALTYPE Field;
        const WCHAR *Expected;
    } Cases[] =
    {
        {CAL_SCALNAME, L"Islamic Calendar"},
        {CAL_SERASTRING, L"Hijrah"},
        {CAL_SABBREVERASTRING, L"H"},
        {CAL_SSHORTDATE, L"dd/MM/yyyy"},
        {CAL_SLONGDATE, L"dd MMMM yyyy"},
        {CAL_SYEARMONTH, L"MMMM yyyy"},
        {CAL_SMONTHDAY, L"dd MMMM"},
    };
    WCHAR Value[128];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(L"en-MY", CAL_HIJRI, NULL, Cases[i].Field, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Malaysian English Hijri field %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }

    SetLastError(0xdeadbeef);
    Size = GetCalendarInfoEx(L"en-MY", CAL_UMALQURA + 2, NULL, CAL_ITWODIGITYEARMAX, Value, ARRAYSIZE(Value), NULL);
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
       "Internal calendar record is visible, size %d and error %lu.\n", Size, GetLastError());
}

static void TestMalaysianEnglishHijriMonths(void)
{
    static const struct
    {
        unsigned int Month;
        const WCHAR *Name;
        const WCHAR *Abbreviation;
    } Months[] =
    {
        {1, L"Muharram", L"Muh"},
        {2, L"Safar", L"Sfr"},
        {7, L"Rejab", L"Rjb"},
        {9, L"Ramadhan", L"Ram"},
        {12, L"Zulhijjah", L"Zhj"},
        {13, L"", L""},
    };
    WCHAR Value[128];
    char Narrow[128], ExpectedNarrow[128];
    LCID Locale = LocaleNameToLCID(L"en-MY", 0);
    unsigned int i, Abbreviated;

    for (i = 0; i < ARRAYSIZE(Months); ++i)
    for (Abbreviated = 0; Abbreviated < 2; ++Abbreviated)
    {
        const WCHAR *Expected = Abbreviated ? Months[i].Abbreviation : Months[i].Name;
        CALTYPE Type = (Abbreviated ? CAL_SABBREVMONTHNAME1 : CAL_SMONTHNAME1) + Months[i].Month - 1;
        INT ExpectedSize = wcslen(Expected) + 1;
        INT Size;

        Size = GetCalendarInfoEx(L"en-MY", CAL_HIJRI, NULL, Type, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ExpectedSize && !wcscmp(Value, Expected),
           "GetCalendarInfoEx month %u/%u returned %d and %s.\n", Months[i].Month, Abbreviated,
           Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetCalendarInfoW(Locale, CAL_HIJRI, Type, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ExpectedSize && !wcscmp(Value, Expected),
           "GetCalendarInfoW month %u/%u returned %d and %s.\n", Months[i].Month, Abbreviated,
           Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        WideCharToMultiByte(CP_ACP, 0, Expected, -1, ExpectedNarrow, ARRAYSIZE(ExpectedNarrow), NULL, NULL);
        Size = GetCalendarInfoA(Locale, CAL_HIJRI, Type, Narrow, ARRAYSIZE(Narrow), NULL);
        ok(Size == ExpectedSize && !strcmp(Narrow, ExpectedNarrow),
           "GetCalendarInfoA month %u/%u returned %d and %s.\n", Months[i].Month, Abbreviated,
           Size, Size > 0 ? Narrow : "(none)");
    }
}

static void TestMalaysianEnglishHijriFormatting(void)
{
    static const struct
    {
        SYSTEMTIME Date;
        DWORD Flags;
        const char *Picture;
        const char *Expected;
    } Cases[] =
    {
        {{2024, 4, 0, 7}, DATE_USE_ALT_CALENDAR | DATE_SHORTDATE, NULL, "29/09/1445"},
        {{2024, 4, 0, 7}, DATE_USE_ALT_CALENDAR | DATE_LONGDATE, NULL, "29 Ramadhan 1445"},
        {{2024, 4, 0, 7}, DATE_USE_ALT_CALENDAR | DATE_YEARMONTH, NULL, "Ramadhan 1445"},
        {{2024, 4, 0, 7}, DATE_USE_ALT_CALENDAR, "dd MMMM yyyy g", "29 Ramadhan 1445 Hijrah"},
        {{2024, 4, 0, 7}, DATE_USE_ALT_CALENDAR, "dddd g yyyy", "Sunday Hijrah 1445"},
        {{2024, 4, 0, 10}, DATE_USE_ALT_CALENDAR, "gg yy/MM/dd", "Hijrah 45/10/02"},
        {{2024, 7, 0, 7}, DATE_USE_ALT_CALENDAR, "g yyyy/MM/dd", "Hijrah 1446/01/01"},
        {{1601, 1, 0, 1}, DATE_USE_ALT_CALENDAR | DATE_SHORTDATE, NULL, "26/06/1009"},
        {{9999, 12, 0, 31}, DATE_USE_ALT_CALENDAR, "g yyyy/MM/dd", "Hijrah 9666/04/03"},
        {{2024, 4, 0, 7}, 0, "yyyy/MM/dd", "2024/04/07"},
    };
    const LCID Locale = LocaleNameToLCID(L"en-MY", 0);
    char Narrow[128];
    WCHAR Value[128], Picture[128], Expected[128];
    const WCHAR *WidePicture;
    INT Size, ExpectedSize;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        WidePicture = NULL;
        if (Cases[i].Picture)
        {
            MultiByteToWideChar(CP_ACP, 0, Cases[i].Picture, -1, Picture, ARRAYSIZE(Picture));
            WidePicture = Picture;
        }
        ExpectedSize = MultiByteToWideChar(CP_ACP, 0, Cases[i].Expected, -1, Expected, ARRAYSIZE(Expected));
        Size = GetDateFormatEx(L"en-MY", Cases[i].Flags, &Cases[i].Date, WidePicture, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ExpectedSize && !wcscmp(Value, Expected), "GetDateFormatEx case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatW(Locale, Cases[i].Flags, &Cases[i].Date, WidePicture, Value, ARRAYSIZE(Value));
        ok(Size == ExpectedSize && !wcscmp(Value, Expected), "GetDateFormatW case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatA(Locale, Cases[i].Flags, &Cases[i].Date, Cases[i].Picture, Narrow, ARRAYSIZE(Narrow));
        ok(Size == ExpectedSize && !strcmp(Narrow, Cases[i].Expected), "GetDateFormatA case %u returned %d and %s.\n",
           i, Size, Size > 0 ? Narrow : "(none)");
    }
}

static void TestMalaysianEnglishGregorianEra(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    const LCID Locale = LocaleNameToLCID(L"en-MY", 0);
    WCHAR Value[80];
    char Narrow[80];
    INT Size;

    Size = GetCalendarInfoEx(L"en-MY", CAL_GREGORIAN, NULL, CAL_SERASTRING, Value, ARRAYSIZE(Value), NULL);
    ok(Size == 5 && !wcscmp(Value, L"A.D."), "GetCalendarInfoEx returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoW(Locale, CAL_GREGORIAN, CAL_SERASTRING, Value, ARRAYSIZE(Value), NULL);
    ok(Size == 5 && !wcscmp(Value, L"A.D."), "GetCalendarInfoW returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoA(Locale, CAL_GREGORIAN, CAL_SERASTRING, Narrow, ARRAYSIZE(Narrow), NULL);
    ok(Size == 5 && !strcmp(Narrow, "A.D."), "GetCalendarInfoA returned %d and %s.\n",
       Size, Size > 0 ? Narrow : "(none)");
    Size = GetDateFormatEx(L"en-MY", 0, &Date, L"g yyyy/MM/dd", Value, ARRAYSIZE(Value), NULL);
    ok(Size == 16 && !wcscmp(Value, L"A.D. 2024/04/07"), "GetDateFormatEx returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatW(Locale, 0, &Date, L"g yyyy/MM/dd", Value, ARRAYSIZE(Value));
    ok(Size == 16 && !wcscmp(Value, L"A.D. 2024/04/07"), "GetDateFormatW returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatA(Locale, 0, &Date, "g yyyy/MM/dd", Narrow, ARRAYSIZE(Narrow));
    ok(Size == 16 && !strcmp(Narrow, "A.D. 2024/04/07"), "GetDateFormatA returned %d and %s.\n",
       Size, Size > 0 ? Narrow : "(none)");
    Size = GetDateFormatEx(L"en-MY", DATE_USE_ALT_CALENDAR, &Date, L"g yyyy/MM/dd", Value, ARRAYSIZE(Value), NULL);
    ok(Size == 18 && !wcscmp(Value, L"Hijrah 1445/09/29"), "Hijri control returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
}

static void TestMalayHijriCalendar(void)
{
    static const struct
    {
        CALTYPE Field;
        const WCHAR *Expected;
    } Cases[] =
    {
        {CAL_SCALNAME, L"Kalendar Islam"},
        {CAL_SERASTRING, L"\x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629"},
        {CAL_SABBREVERASTRING, L"\x0647\x0640"},
        {CAL_SSHORTDATE, L"dd/MM/yyyy"},
        {CAL_SLONGDATE, L"dd MMMM yyyy"},
        {CAL_SYEARMONTH, L"MMMM yyyy"},
        {CAL_SMONTHDAY, L"dd MMMM"},
        {CAL_SMONTHNAME9, L"Ramadhan"},
        {CAL_SABBREVMONTHNAME2, L"Saf"},
        {CAL_SABBREVMONTHNAME7, L"Rej"},
        {CAL_SABBREVMONTHNAME13, L""},
    };
    LCID Locale = LocaleNameToLCID(L"ms-MY", 0);
    WCHAR Value[128];
    char Narrow[128];
    INT Size;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(L"ms-MY", CAL_HIJRI, NULL, Cases[i].Field, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Malay Hijri field %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }

    Size = GetCalendarInfoW(Locale, CAL_HIJRI, CAL_SMONTHNAME9, Value, ARRAYSIZE(Value), NULL);
    ok(Size == 9 && !wcscmp(Value, L"Ramadhan"), "GetCalendarInfoW returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoA(Locale, CAL_HIJRI, CAL_SABBREVMONTHNAME2, Narrow, ARRAYSIZE(Narrow), NULL);
    ok(Size == 4 && !strcmp(Narrow, "Saf"), "GetCalendarInfoA returned %d and %s.\n",
       Size, Size > 0 ? Narrow : "(none)");
    Size = GetCalendarInfoA(Locale, CAL_HIJRI, CAL_SABBREVMONTHNAME7, Narrow, ARRAYSIZE(Narrow), NULL);
    ok(Size == 4 && !strcmp(Narrow, "Rej"), "GetCalendarInfoA returned %d and %s.\n",
       Size, Size > 0 ? Narrow : "(none)");
}

static void TestMalayHijriFormatting(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    static const struct
    {
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {DATE_USE_ALT_CALENDAR | DATE_SHORTDATE, NULL, L"29/09/1445"},
        {DATE_USE_ALT_CALENDAR | DATE_LONGDATE, NULL, L"29 Ramadhan 1445"},
        {DATE_USE_ALT_CALENDAR | DATE_YEARMONTH, NULL, L"Ramadhan 1445"},
        {DATE_USE_ALT_CALENDAR, L"yyyy/MM/dd", L"1445/09/29"},
        {DATE_USE_ALT_CALENDAR, L"dd MMMM yyyy g",
          L"29 Ramadhan 1445 \x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629"},
        {DATE_USE_ALT_CALENDAR, L"dddd g yyyy",
          L"Ahad \x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629 1445"},
        {DATE_USE_ALT_CALENDAR, L"ddd dddd d M", L"Ahd Ahad 29 9"},
        {DATE_USE_ALT_CALENDAR, L"y|'g'|M/d", L"45|g|9/29"},
        {0, L"yyyy/MM/dd", L"2024/04/07"},
        {DATE_USE_ALT_CALENDAR, L"MMMM", L"Ramadhan"},
    };
    static const char *const Formats[] = {"yyyy/MM/dd", "ddd dddd d M", "y|'g'|M/d", "MMMM"};
    static const char *const Strings[] = {"1445/09/29", "Ahd Ahad 29 9", "45|g|9/29", "Ramadhan"};
    const LCID Locale = LocaleNameToLCID(L"ms-MY", 0);
    WCHAR Value[128];
    char Narrow[128];
    INT Size, Expected;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetDateFormatEx(L"ms-MY", Cases[i].Flags, &Date, Cases[i].Picture, Value, ARRAYSIZE(Value), NULL);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected), "GetDateFormatEx case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatW(Locale, Cases[i].Flags, &Date, Cases[i].Picture, Value, ARRAYSIZE(Value));
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected), "GetDateFormatW case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }

    for (i = 0; i < ARRAYSIZE(Formats); ++i)
    {
        Size = GetDateFormatA(Locale, DATE_USE_ALT_CALENDAR, &Date, Formats[i], Narrow, ARRAYSIZE(Narrow));
        ok(Size == strlen(Strings[i]) + 1 && !strcmp(Narrow, Strings[i]),
           "GetDateFormatA case %u returned %d and %s.\n", i, Size, Size > 0 ? Narrow : "(none)");
    }
}

static void TestThirteenthCalendarMonthEnumeration(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        CALTYPE Field;
        unsigned int Count;
    } Cases[] =
    {
        {L"en-MY", CAL_HIJRI, CAL_SMONTHNAME13, 0},
        {L"en-MY", CAL_HIJRI, CAL_SABBREVMONTHNAME13, 0},
        {L"en-US", ENUM_ALL_CALENDARS, CAL_SMONTHNAME13, 0},
        {L"en-US", CAL_GREGORIAN, CAL_SABBREVMONTHNAME13, 0},
        {L"en-MY", CAL_HIJRI, CAL_SMONTHNAME12, 1},
        {L"he-IL", CAL_HEBREW, CAL_SMONTHNAME13, 1},
        {L"he-IL", CAL_HEBREW, CAL_SABBREVMONTHNAME13, 1},
    };
    unsigned int i;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct calendar_picture_count Count = {0};
        Result = EnumCalendarInfoExEx(CountCalendarPicture, Cases[i].Locale, Cases[i].Calendar, NULL,
                                      Cases[i].Field, (LPARAM)&Count);
        ok(Result && Count.Total == Cases[i].Count, "Month enumeration case %u returned %d with %u names.\n",
           i, Result, Count.Total);
    }
}

static void TestMalaysianGregorianPictures(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Field;
        const WCHAR *Expected;
    } Pictures[] =
    {
        {L"en-MY", CAL_SSHORTDATE, L"d/M/yyyy"},
        {L"en-MY", CAL_SLONGDATE, L"dddd, d MMMM, yyyy"},
        {L"en-MY", CAL_SYEARMONTH, L"MMMM, yyyy"},
        {L"en-MY", CAL_SMONTHDAY, L"d MMMM"},
        {L"ms-MY", CAL_SSHORTDATE, L"d/MM/yyyy"},
        {L"ms-MY", CAL_SLONGDATE, L"dddd, d MMMM yyyy"},
        {L"ms-MY", CAL_SYEARMONTH, L"MMMM yyyy"},
        {L"ms-MY", CAL_SMONTHDAY, L"d MMMM"},
    };
    static const struct
    {
        const WCHAR *Locale;
        DWORD Flags;
        const WCHAR *Expected;
    } Formats[] =
    {
        {L"en-MY", DATE_SHORTDATE, L"7/4/2024"},
        {L"en-MY", DATE_LONGDATE, L"Sunday, 7 April, 2024"},
        {L"en-MY", DATE_YEARMONTH, L"April, 2024"},
        {L"ms-MY", DATE_SHORTDATE, L"7/04/2024"},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    WCHAR Value[80];
    INT Size;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Pictures); ++i)
    {
        Size = GetCalendarInfoEx(Pictures[i].Locale, CAL_GREGORIAN, NULL,
                                 Pictures[i].Field | CAL_NOUSEROVERRIDE, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Pictures[i].Expected) + 1 && !wcscmp(Value, Pictures[i].Expected),
           "Gregorian picture %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }

    for (i = 0; i < ARRAYSIZE(Formats); ++i)
    {
        Size = GetDateFormatEx(Formats[i].Locale, Formats[i].Flags | LOCALE_NOUSEROVERRIDE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Formats[i].Expected) + 1 && !wcscmp(Value, Formats[i].Expected),
           "Gregorian date %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestUserSelectedMalaysianHijri(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    static const WCHAR Picture[] = L"yyyy'-Probe-'MM'-'dd";
    static const WCHAR Expected[] = L"1445-Probe-09-29";
    LCID User = GetUserDefaultLCID();
    const WCHAR *Gregorian;
    WCHAR Calendar[12], Saved[80], Value[80];
    INT Size;
    BOOL Set;

    if (User == MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_MALAYSIA), SORT_DEFAULT))
        Gregorian = L"7/4/2024";
    else if (User == MAKELCID(MAKELANGID(LANG_MALAY, SUBLANG_MALAY_MALAYSIA), SORT_DEFAULT))
        Gregorian = L"7/04/2024";
    else
        return;

    Size = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, Calendar, ARRAYSIZE(Calendar));
    ok(Size > 0, "Could not save the user calendar.\n");
    if (!Size)
        return;
    Size = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Saved, ARRAYSIZE(Saved));
    ok(Size > 0, "Could not save the user short date picture.\n");
    if (!Size)
        return;

    Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, L"6");
    ok(Set, "Could not select the Hijri calendar, error %lu.\n", GetLastError());
    if (!Set)
        return;
    Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Picture);
    ok(Set, "Could not set the user short date picture, error %lu.\n", GetLastError());
    if (Set)
    {
        Size = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &Date, NULL,
                               Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(Expected) && !wcscmp(Value, Expected),
           "Selected Hijri date returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatW(User, DATE_SHORTDATE, &Date, NULL, Value, ARRAYSIZE(Value));
        ok(Size == ARRAYSIZE(Expected) && !wcscmp(Value, Expected),
           "Selected Hijri GetDateFormatW returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Gregorian) + 1 && !wcscmp(Value, Gregorian),
           "Gregorian date without overrides returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, Calendar), "Could not restore the user calendar.\n");
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Saved), "Could not restore the user short date picture.\n");
}

static void TestTwoDigitYearCalendarAvailability(void)
{
    const LCID English = MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT);
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    const CALTYPE Numeric = CAL_ITWODIGITYEARMAX | CAL_RETURN_NUMBER | CAL_NOUSEROVERRIDE;
    WCHAR Value[16];
    CHAR Ansi[16];
    DWORD Year = 0;
    INT Size;

    Size = GetCalendarInfoEx(L"en-US", CAL_HIJRI, NULL, Numeric, NULL, 0, &Year);
    ok(Size == 2 && Year == 1451, "GetCalendarInfoEx returned %d with Hijri year %lu.\n", Size, Year);
    Size = GetCalendarInfoW(English, CAL_PERSIAN, Numeric, NULL, 0, &Year);
    ok(Size == 2 && Year == 1429, "GetCalendarInfoW returned %d with Persian year %lu.\n", Size, Year);
    Size = GetCalendarInfoA(Japanese, CAL_UMALQURA, Numeric, NULL, 0, &Year);
    ok(Size == 4 && Year == 1451, "GetCalendarInfoA returned %d with Um Al Qura year %lu.\n", Size, Year);
    Size = GetCalendarInfoEx(L"en-MY", CAL_JAPAN, NULL, Numeric, NULL, 0, &Year);
    ok(Size == 2 && Year == 99, "GetCalendarInfoEx returned %d with Japanese year %lu.\n", Size, Year);
    Size = GetCalendarInfoW(English, CAL_HIJRI, CAL_ITWODIGITYEARMAX | CAL_NOUSEROVERRIDE,
                            Value, ARRAYSIZE(Value), NULL);
    ok(Size == 5 && !wcscmp(Value, L"1451"), "Wide Hijri year returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoA(English, CAL_PERSIAN, CAL_ITWODIGITYEARMAX | CAL_NOUSEROVERRIDE,
                            Ansi, ARRAYSIZE(Ansi), NULL);
    ok(Size == 5 && !strcmp(Ansi, "1429"), "ANSI Persian year returned %d and %s.\n",
       Size, Size > 0 ? Ansi : "(none)");
    Size = GetCalendarInfoEx(L"en-US", CAL_HIJRI, NULL, CAL_SCALNAME, Value, ARRAYSIZE(Value), NULL);
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
       "Unsupported Hijri name returned %d, error %lu.\n", Size, GetLastError());
    Size = GetCalendarInfoEx(L"en-US", 26, NULL, Numeric, NULL, 0, &Year);
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
       "Unknown calendar returned %d, error %lu.\n", Size, GetLastError());
}

struct malaysian_calendar_ids
{
    CALID First, Second;
    unsigned int Count;
};

static BOOL CALLBACK CaptureMalaysianCalendar(LPWSTR Text, CALID Calendar, LPWSTR Reserved, LPARAM Param)
{
    struct malaysian_calendar_ids *IDs = (void *)Param;

    if (IDs->Count == 0)
        IDs->First = Calendar;
    else if (IDs->Count == 1)
        IDs->Second = Calendar;
    IDs->Count++;
    return TRUE;
}

static void TestMalaysianEnglishCalendarList(void)
{
    struct malaysian_calendar_ids IDs = {0};
    const LCID English = MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_MALAYSIA), SORT_DEFAULT);
    struct calendar_picture_count Calls = {0};
    WCHAR Value[80];
    CHAR Ansi[80];
    DWORD Year = 0;
    BOOL Result;
    INT Size;

    Result = EnumCalendarInfoExEx(CaptureMalaysianCalendar, L"en-MY", ENUM_ALL_CALENDARS,
                                  NULL, CAL_SCALNAME, (LPARAM)&IDs);
    ok(Result && IDs.Count == 2 && IDs.First == CAL_GREGORIAN && IDs.Second == CAL_HIJRI,
       "Calendar names returned %d, %u calendars and IDs %lu, %lu.\n", Result, IDs.Count, IDs.First, IDs.Second);
    Result = EnumCalendarInfoExEx(CountCalendarPicture, L"en-MY", CAL_UMALQURA,
                                  NULL, CAL_SSHORTDATE, (LPARAM)&Calls);
    ok(!Result && Calls.Total == 0 && GetLastError() == ERROR_INVALID_PARAMETER,
       "Um Al Qura short pictures returned %d, %u callbacks and error %lu.\n", Result, Calls.Total, GetLastError());
    Size = GetCalendarInfoEx(L"en-MY", CAL_UMALQURA, NULL, CAL_SCALNAME, Value, ARRAYSIZE(Value), NULL);
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
       "Um Al Qura name returned %d and error %lu.\n", Size, GetLastError());
    Size = GetCalendarInfoW(English, CAL_UMALQURA, CAL_SSHORTDATE, Value, ARRAYSIZE(Value), NULL);
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
       "Um Al Qura wide short picture returned %d and error %lu.\n", Size, GetLastError());
    Size = GetCalendarInfoA(English, CAL_UMALQURA, CAL_SSHORTDATE, Ansi, ARRAYSIZE(Ansi), NULL);
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
       "Um Al Qura ANSI short picture returned %d and error %lu.\n", Size, GetLastError());
    Size = GetCalendarInfoEx(L"en-MY", CAL_UMALQURA, NULL, CAL_ITWODIGITYEARMAX | CAL_RETURN_NUMBER,
                            NULL, 0, &Year);
    ok(Size == 2 && Year == 1451, "Um Al Qura two-digit year returned %d and %lu.\n", Size, Year);
    Size = GetCalendarInfoEx(L"en-MY", CAL_HIJRI, NULL, CAL_SSHORTDATE, Value, ARRAYSIZE(Value), NULL);
    ok(Size == 11 && !wcscmp(Value, L"dd/MM/yyyy"), "Hijri short picture returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoEx(L"ms-MY", CAL_UMALQURA, NULL, CAL_SCALNAME, Value, ARRAYSIZE(Value), NULL);
    ok(Size > 1, "Um Al Qura name for Malay returned %d.\n", Size);
}

static BOOL CALLBACK CaptureFirstMalaysianDateCalendar(LPWSTR Picture, CALID Calendar, LPARAM Param)
{
    CALID *First = (void *)Param;

    *First = Calendar;
    return FALSE;
}

static void TestMalaysianSelectedDateEnumeration(void)
{
    LCID User = GetUserDefaultLCID();
    WCHAR SavedCalendar[12];
    CALID First = 0;
    BOOL Set, Result;

    if (User != MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_MALAYSIA), SORT_DEFAULT) &&
        User != MAKELCID(MAKELANGID(LANG_MALAY, SUBLANG_MALAY_MALAYSIA), SORT_DEFAULT))
        return;
    if (!GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, SavedCalendar, ARRAYSIZE(SavedCalendar)))
    {
        skip("The user calendar is unavailable.\n");
        return;
    }
    Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, L"6");
    ok(Set, "Could not select the Hijri calendar, error %lu.\n", GetLastError());
    if (!Set)
        return;

    Result = EnumDateFormatsExEx(CaptureFirstMalaysianDateCalendar, LOCALE_NAME_USER_DEFAULT,
                                 DATE_SHORTDATE, (LPARAM)&First);
    ok(Result && First == CAL_HIJRI, "Short date enumeration returned %d with first calendar %lu.\n",
       Result, First);
    First = 0;
    Result = EnumDateFormatsExEx(CaptureFirstMalaysianDateCalendar, LOCALE_NAME_USER_DEFAULT,
                                 DATE_MONTHDAY, (LPARAM)&First);
    ok(Result && First == CAL_GREGORIAN, "Month-day enumeration returned %d with first calendar %lu.\n",
       Result, First);
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_ICALENDARTYPE, SavedCalendar),
       "Could not restore the user calendar.\n");
}

static void TestArabicCalendarNames(void)
{
    static const WCHAR GregorianEnglishLabels[] =
        L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627"
        L"\x0644\x0645\x064a\x0644\x0627\x062f\x064a\x00a0("
        L"\x062a\x0633\x0645\x064a\x0629\x00a0\x0625\x0646\x062c"
        L"\x0644\x064a\x0632\x064a\x0629)\x200f";
    static const WCHAR Hijri[] =
        L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627"
        L"\x0644\x0647\x062c\x0631\x064a";
    static const WCHAR UmAlQura[] =
        L"\x062a\x0642\x0648\x064a\x0645 \x0627\x0645 "
        L"\x0627\x0644\x0642\x0631\x0649";
    static const WCHAR GregorianFrenchLabels[] =
        L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627"
        L"\x0644\x0645\x064a\x0644\x0627\x062f\x064a\x00a0("
        L"\x062a\x0633\x0645\x064a\x0629\x00a0\x0641\x0631\x0646"
        L"\x0633\x064a\x0629)\x200f";
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ar", CAL_GREGORIAN, GregorianEnglishLabels},
        {L"ar", CAL_HIJRI, Hijri},
        {L"ar", CAL_UMALQURA, UmAlQura},
        {L"ar-SA", CAL_GREGORIAN, GregorianEnglishLabels},
        {L"ar-SA", CAL_HIJRI, Hijri},
        {L"ar-SA", CAL_UMALQURA, UmAlQura},
        {L"ar-EH", CAL_GREGORIAN, GregorianEnglishLabels},
        {L"ar-EH", CAL_HIJRI, Hijri},
        {L"ar-EH", CAL_UMALQURA, UmAlQura},
        {L"ar-MA", CAL_GREGORIAN, GregorianFrenchLabels},
        {L"ar-MA", CAL_HIJRI, Hijri},
        {L"ar-MA", CAL_UMALQURA, UmAlQura},
    };
    WCHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, Cases[i].Calendar, NULL, CAL_SCALNAME,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Arabic calendar name %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestArabicOptionalCalendar(void)
{
    static const struct
    {
        const WCHAR *Name;
        DWORD Optional;
    } Cases[] =
    {
        {L"ar-EG", CAL_UMALQURA},
        {L"ar-IQ", CAL_UMALQURA},
        {L"ar-JO", CAL_UMALQURA},
        {L"ar-YE", CAL_UMALQURA},
        {L"ar-KW", CAL_HIJRI},
        {L"ar-AE", CAL_UMALQURA},
        {L"ar-MA", CAL_HIJRI},
        {L"ar-SD", CAL_HIJRI},
    };
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        DWORD Calendar = 0;
        INT Size = GetLocaleInfoEx(Cases[i].Name, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                                   (LPWSTR)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == Cases[i].Optional, "Optional calendar %u returned %d and %lu.\n",
           i, Size, Calendar);
        Size = GetLocaleInfoEx(Cases[i].Name, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                               (LPWSTR)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_GREGORIAN, "Default calendar %u returned %d and %lu.\n",
           i, Size, Calendar);
    }
}

static void TestUmAlQuraMetadata(void)
{
    static const struct
    {
        CALTYPE Field;
        const WCHAR *Expected;
    } Fields[] =
    {
        {CAL_SSHORTDATE, L"dd/MM/yy"},
        {CAL_SLONGDATE, L"dd/MMMM/yyyy"},
        {CAL_SYEARMONTH, L"MMMM, yyyy"},
        {CAL_SMONTHDAY, L"dd MMMM"},
        {CAL_SERASTRING, L"\x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629"},
        {CAL_SABBREVERASTRING, L"\x0647\x0640"},
        {CAL_SMONTHNAME9, L"\x0631\x0645\x0636\x0627\x0646"},
    };
    static const WCHAR *const Locales[] = {L"ar-SA", L"ms-MY"};
    const LCID Saudi = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_SAUDI_ARABIA), SORT_DEFAULT);
    WCHAR Value[80];
    CHAR Ansi[80];
    unsigned int i, j;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
        for (j = 0; j < ARRAYSIZE(Fields); ++j)
        {
            Size = GetCalendarInfoEx(Locales[i], CAL_UMALQURA, NULL, Fields[j].Field,
                                     Value, ARRAYSIZE(Value), NULL);
            ok(Size == wcslen(Fields[j].Expected) + 1 && !wcscmp(Value, Fields[j].Expected),
               "Um Al Qura locale %u field %u returned %d and %s.\n", i, j, Size,
               Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        }

    Size = GetCalendarInfoW(Saudi, CAL_UMALQURA, CAL_SLONGDATE, Value, ARRAYSIZE(Value), NULL);
    ok(Size == 13 && !wcscmp(Value, L"dd/MMMM/yyyy"),
       "Um Al Qura GetCalendarInfoW returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoA(Saudi, CAL_UMALQURA, CAL_SSHORTDATE, Ansi, ARRAYSIZE(Ansi), NULL);
    ok(Size == 9 && !strcmp(Ansi, "dd/MM/yy"),
       "Um Al Qura GetCalendarInfoA returned %d and %s.\n", Size, Size > 0 ? Ansi : "(none)");
    Size = GetCalendarInfoEx(L"en-MY", CAL_UMALQURA, NULL, CAL_SSHORTDATE, Value, ARRAYSIZE(Value), NULL);
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
       "Unavailable Um Al Qura returned %d and error %lu.\n", Size, GetLastError());
    Size = GetCalendarInfoEx(L"ar-SA", CAL_HIJRI, NULL, CAL_SMONTHNAME9, Value, ARRAYSIZE(Value), NULL);
    ok(Size == 6 && !wcscmp(Value, L"\x0631\x0645\x0636\x0627\x0646"),
       "Hijri month returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
}

static BOOL CALLBACK CountUmAlQuraCalendar(LPWSTR Picture, CALID Calendar, LPWSTR Reserved, LPARAM Param)
{
    unsigned int *Count = (void *)Param;

    if (Calendar == CAL_UMALQURA)
        ++*Count;
    return TRUE;
}

static void TestGulfOptionalCalendarEnumeration(void)
{
    static const WCHAR *const Locales[] = {L"ar-AE", L"ar-BH", L"ar-QA"};
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        unsigned int Count = 0;
        DWORD Calendar = 0;
        BOOL Result;
        INT Size;

        Result = EnumCalendarInfoExEx(CountUmAlQuraCalendar, Locales[i], ENUM_ALL_CALENDARS,
                                      NULL, CAL_SCALNAME, (LPARAM)&Count);
        ok(Result && Count == 1, "Locale %u enumerated Um Al Qura %u times, status %d.\n", i, Count, Result);
        Size = GetLocaleInfoEx(Locales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (LPWSTR)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_UMALQURA, "Locale %u returned optional calendar %lu, size %d.\n",
           i, Calendar, Size);
    }
}

static void TestArabicHijriCalendarMetadata(void)
{
    static const struct
    {
        const WCHAR *Name;
        const WCHAR *Short;
        const WCHAR *Long;
    } Cases[] =
    {
        {L"ar", L"dd/MM/yy", L"dd/MM/yyyy"},
        {L"ar-SA", L"dd/MM/yy", L"dd/MM/yyyy"},
        {L"ar-EH", L"dd/MM/yy", L"dd/MM/yyyy"},
        {L"ar-SD", L"dd/MM/yy", L"dd/MM/yyyy"},
        {L"ar-EG", L"dd/MM/yyyy", L"dd MMMM, yyyy"},
        {L"ar-KW", L"dd/MM/yyyy", L"dd MMMM, yyyy"},
        {L"ar-AE", L"dd/MM/yyyy", L"dd MMMM, yyyy"},
        {L"ar-JO", L"dd/MM/yyyy", L"dd MMMM, yyyy"},
        {L"ar-MA", L"dd-MM-yyyy", L"dd MMMM, yyyy"},
        {L"ar-TN", L"dd-MM-yyyy", L"dd MMMM, yyyy"},
    };
    static const struct
    {
        const WCHAR *Name;
        CALTYPE Field;
        const WCHAR *Expected;
    } Controls[] =
    {
        {L"ar-SA", CAL_SYEARMONTH, L"MMMM, yyyy"},
        {L"ar-MA", CAL_SMONTHDAY, L"dd MMMM"},
        {L"ar-EG", CAL_SERASTRING, L"\x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629"},
        {L"ar-SD", CAL_SABBREVERASTRING, L"\x0647\x0640"},
        {L"ms-MY", CAL_SMONTHNAME9, L"Ramadhan"},
        {L"en-MY", CAL_SERASTRING, L"Hijrah"},
    };
    WCHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Name, CAL_HIJRI, NULL, CAL_SSHORTDATE, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Short) + 1 && !wcscmp(Value, Cases[i].Short),
           "Arabic Hijri short picture %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetCalendarInfoEx(Cases[i].Name, CAL_HIJRI, NULL, CAL_SLONGDATE, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Long) + 1 && !wcscmp(Value, Cases[i].Long),
           "Arabic Hijri long picture %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }

    for (i = 0; i < ARRAYSIZE(Controls); ++i)
    {
        Size = GetCalendarInfoEx(Controls[i].Name, CAL_HIJRI, NULL, Controls[i].Field, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Controls[i].Expected) + 1 && !wcscmp(Value, Controls[i].Expected),
           "Hijri calendar field %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestArabicUmAlQuraAlternate(void)
{
    static const WCHAR *const Locales[] =
    {
        L"ar-AE", L"ar-BH", L"ar-EG", L"ar-IQ", L"ar-QA", L"ar-JO", L"ar-YE",
    };
    static const struct
    {
        SYSTEMTIME Date;
        const WCHAR *Expected;
    } Bounds[] =
    {
        {{1900, 4, 0, 29}, NULL},
        {{1900, 4, 0, 30}, L"01/01/18"},
        {{2077, 11, 0, 16}, L"30/12/00"},
        {{2077, 11, 0, 17}, NULL},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    static const WCHAR Era[] = L"\x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629 1445/09/28";
    static const WCHAR Long[] = L"28/\x0631\x0645\x0636\x0627\x0646/1445";
    static const WCHAR YearMonth[] = L"\x0631\x0645\x0636\x0627\x0646, 1445";
    static const WCHAR *const DefaultLocales[] = {L"ar", L"ar-SA", L"ar-EH"};
    const LCID Emirati = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_UAE), SORT_DEFAULT);
    const LCID Egyptian = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_EGYPT), SORT_DEFAULT);
    DWORD Calendar;
    WCHAR Value[80];
    CHAR Ansi[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == 9 && !wcscmp(Value, L"28/09/45"), "Arabic Um Al Qura date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    for (i = 0; i < ARRAYSIZE(DefaultLocales); ++i)
    {
        Size = GetLocaleInfoEx(DefaultLocales[i], LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_UMALQURA, "Default Arabic calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
        Size = GetLocaleInfoEx(DefaultLocales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_HIJRI, "Optional Arabic calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
        Size = GetDateFormatEx(DefaultLocales[i], DATE_SHORTDATE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == 9 && !wcscmp(Value, L"28/09/45"), "Default Saudi-style date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    Size = GetDateFormatW(Emirati, DATE_USE_ALT_CALENDAR, &Date, NULL, Value, ARRAYSIZE(Value));
    ok(Size == 9 && !wcscmp(Value, L"28/09/45"), "Wide Um Al Qura date returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatA(Egyptian, DATE_USE_ALT_CALENDAR, &Date, NULL, Ansi, ARRAYSIZE(Ansi));
    ok(Size == 9 && !strcmp(Ansi, "28/09/45"), "ANSI Um Al Qura date returned %d and %s.\n",
       Size, Size > 0 ? Ansi : "(none)");

    Size = GetDateFormatEx(L"ar-AE", DATE_USE_ALT_CALENDAR | DATE_LONGDATE, &Date,
                           NULL, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Long) && !wcscmp(Value, Long), "Long Um Al Qura date returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-AE", DATE_USE_ALT_CALENDAR | DATE_YEARMONTH, &Date,
                           NULL, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(YearMonth) && !wcscmp(Value, YearMonth), "Um Al Qura year-month returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-AE", DATE_USE_ALT_CALENDAR, &Date,
                           L"g yyyy/MM/dd", Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Era) && !wcscmp(Value, Era), "Um Al Qura era date returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");

    for (i = 0; i < ARRAYSIZE(Bounds); ++i)
    {
        Size = GetDateFormatEx(L"ar-AE", DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                               &Bounds[i].Date, NULL, Value, ARRAYSIZE(Value), NULL);
        if (Bounds[i].Expected)
            ok(Size == 9 && !wcscmp(Value, Bounds[i].Expected), "Valid Um Al Qura bounds %u returned %d and %s.\n",
               i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        else
            ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER, "Um Al Qura bounds %u returned %d and error %lu.\n",
               i, Size, GetLastError());
    }

    Size = GetDateFormatEx(L"ar-EG", DATE_USE_ALT_CALENDAR | DATE_SHORTDATE | DATE_RTLREADING,
                           &Date, NULL, Value, ARRAYSIZE(Value), NULL);
    ok(Size == 12 && !wcscmp(Value, L"\x200f" L"28/\x200f" L"09/\x200f" L"45"),
       "RTL Um Al Qura date returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-AE", DATE_USE_ALT_CALENDAR | DATE_MONTHDAY, &Date,
                           NULL, Value, ARRAYSIZE(Value), NULL);
    ok(!Size && GetLastError() == ERROR_INVALID_FLAGS, "Um Al Qura month-day returned %d and error %lu.\n",
       Size, GetLastError());
}

static void TestArabicHijriAlternate(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Short;
    } Cases[] =
    {
        {L"ar", L"29/09/45"},
        {L"ar-SA", L"29/09/45"},
        {L"ar-EH", L"29/09/45"},
        {L"ar-MA", L"29-09-1445"},
        {L"ar-TN", L"29-09-1445"},
        {L"ar-KW", L"29/09/1445"},
        {L"ar-SD", L"29/09/45"},
    };
    static const struct
    {
        SYSTEMTIME Date;
        const WCHAR *Expected;
    } OutsideUmAlQura[] =
    {
        {{1601, 1, 0, 1}, L"26/06/09"},
        {{2077, 11, 0, 17}, L"02/01/01"},
        {{9999, 12, 0, 31}, L"03/04/66"},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    static const WCHAR Era[] = L"\x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629 1445/09/29";
    static const WCHAR Long[] = L"29 \x0631\x0645\x0636\x0627\x0646, 1445";
    const LCID Saudi = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_SAUDI_ARABIA), SORT_DEFAULT);
    const LCID Moroccan = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_MOROCCO), SORT_DEFAULT);
    WCHAR Value[80];
    CHAR Ansi[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Short) + 1 && !wcscmp(Value, Cases[i].Short),
           "Arabic Hijri date %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    for (i = 0; i < ARRAYSIZE(OutsideUmAlQura); ++i)
    {
        Size = GetDateFormatEx(L"ar-SA", DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                               &OutsideUmAlQura[i].Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == 9 && !wcscmp(Value, OutsideUmAlQura[i].Expected),
           "Arabic Hijri range %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    Size = GetDateFormatW(Saudi, DATE_USE_ALT_CALENDAR, &Date, NULL, Value, ARRAYSIZE(Value));
    ok(Size == 9 && !wcscmp(Value, L"29/09/45"), "Wide Arabic Hijri date returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatA(Moroccan, DATE_USE_ALT_CALENDAR, &Date, NULL, Ansi, ARRAYSIZE(Ansi));
    ok(Size == 11 && !strcmp(Ansi, "29-09-1445"), "ANSI Arabic Hijri date returned %d and %s.\n",
       Size, Size > 0 ? Ansi : "(none)");

    Size = GetDateFormatEx(L"ar-MA", DATE_USE_ALT_CALENDAR | DATE_LONGDATE, &Date,
                           NULL, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Long) && !wcscmp(Value, Long), "Long Arabic Hijri date returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-SA", DATE_USE_ALT_CALENDAR, &Date,
                           L"g yyyy/MM/dd", Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Era) && !wcscmp(Value, Era), "Arabic Hijri era date returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
}

static void TestAnsiDateReadingDirection(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    static const SYSTEMTIME BeforeUmAlQura = {1900, 4, 0, 29};
    static const CHAR RightToLeft[] = "\xfe" "2024/\xfe" "04/\xfe" "07";
    static const CHAR LeftToRight[] = "\xfd" "2024/\xfd" "04/\xfd" "07";
    const LCID Egyptian = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_EGYPT), SORT_DEFAULT);
    const LCID Hebrew = MAKELCID(MAKELANGID(LANG_HEBREW, SUBLANG_DEFAULT), SORT_DEFAULT);
    const LCID English = MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT);
    const LCID Locales[] = {Egyptian, Hebrew};
    CHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetDateFormatA(Locales[i], DATE_RTLREADING, &Date, "yyyy/MM/dd", Value, ARRAYSIZE(Value));
        ok(Size == ARRAYSIZE(RightToLeft) && !strcmp(Value, RightToLeft),
           "ANSI RTL locale %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_a(Value) : "(none)");
        Size = GetDateFormatA(Locales[i], DATE_LTRREADING, &Date, "yyyy/MM/dd", Value, ARRAYSIZE(Value));
        ok(Size == ARRAYSIZE(LeftToRight) && !strcmp(Value, LeftToRight),
           "ANSI LTR locale %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_a(Value) : "(none)");
    }
    Size = GetDateFormatA(English, DATE_RTLREADING, &Date, "yyyy/MM/dd", Value, ARRAYSIZE(Value));
    ok(!Size && GetLastError() == ERROR_INVALID_FLAGS, "ANSI RTL English date returned %d and error %lu.\n",
       Size, GetLastError());
    Size = GetDateFormatA(Egyptian, DATE_RTLREADING | DATE_LTRREADING, &Date, "yyyy/MM/dd", Value, ARRAYSIZE(Value));
    ok(!Size && GetLastError() == ERROR_INVALID_FLAGS, "Conflicting ANSI flags returned %d and error %lu.\n",
       Size, GetLastError());
    Size = GetDateFormatA(Egyptian, DATE_RTLREADING | DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                          &BeforeUmAlQura, NULL, Value, ARRAYSIZE(Value));
    ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER, "ANSI Um Al Qura bound returned %d and error %lu.\n",
       Size, GetLastError());
}

static void TestArabicGregorianPictures(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Short;
    } Cases[] =
    {
        {L"ar-MA", L"07-04-2024"}, {L"ar-AE", L"07/04/2024"},
        {L"ar-BH", L"07/04/2024"}, {L"ar-EG", L"07/04/2024"},
        {L"ar-TN", L"07-04-2024"}, {L"ar-IQ", L"07/04/2024"},
        {L"ar-QA", L"07/04/2024"}, {L"ar-KW", L"07/04/2024"},
        {L"ar-JO", L"07/04/2024"}, {L"ar-SD", L"7/4/2024"},
        {L"ar-YE", L"07/04/2024"},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    static const WCHAR EgyptianLong[] = L"07 \x0623\x0628\x0631\x064a\x0644, 2024";
    static const WCHAR IraqiYearMonth[] = L"\x0646\x064a\x0633\x0627\x0646, 2024";
    static const WCHAR SudaneseYearMonth[] = L"\x0623\x0628\x0631\x064a\x0644 2024";
    static const WCHAR IraqiPicture[] = L"MMMM, yyyy";
    const LCID Moroccan = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_MOROCCO), SORT_DEFAULT);
    WCHAR Value[80];
    CHAR Ansi[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, DATE_SHORTDATE, &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Short) + 1 && !wcscmp(Value, Cases[i].Short),
           "Arabic Gregorian date %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    Size = GetDateFormatA(Moroccan, DATE_SHORTDATE, &Date, NULL, Ansi, ARRAYSIZE(Ansi));
    ok(Size == 11 && !strcmp(Ansi, "07-04-2024"), "ANSI Moroccan date returned %d and %s.\n",
       Size, Size > 0 ? Ansi : "(none)");
    Size = GetDateFormatEx(L"ar-EG", DATE_LONGDATE, &Date, NULL, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(EgyptianLong) && !wcscmp(Value, EgyptianLong), "Egyptian long date returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-IQ", DATE_YEARMONTH, &Date, NULL, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(IraqiYearMonth) && !wcscmp(Value, IraqiYearMonth), "Iraqi year-month returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-SD", DATE_YEARMONTH, &Date, NULL, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(SudaneseYearMonth) && !wcscmp(Value, SudaneseYearMonth), "Sudanese year-month returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoEx(L"ar-IQ", CAL_GREGORIAN, NULL, CAL_SYEARMONTH, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(IraqiPicture) && !wcscmp(Value, IraqiPicture), "Iraqi Gregorian picture returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
}

static void TestArabicGregorianEra(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Era;
    } Cases[] =
    {
        {L"ar-MA", L"A.D."}, {L"ar-AE", L"\x0645"},
        {L"ar-BH", L"A.D."}, {L"ar-EG", L"A.D."},
        {L"ar-TN", L"A.D."}, {L"ar-IQ", L"A.D."},
        {L"ar-QA", L"A.D."}, {L"ar-KW", L"A.D."},
        {L"ar-JO", L"A.D."}, {L"ar-SD", L"\x0645"},
        {L"ar-YE", L"A.D."},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    const LCID Moroccan = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_MOROCCO), SORT_DEFAULT);
    const LCID Egyptian = MAKELCID(MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_EGYPT), SORT_DEFAULT);
    WCHAR Value[80];
    CHAR Ansi[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, 0, &Date, L"g", Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Era) + 1 && !wcscmp(Value, Cases[i].Era),
           "Arabic Gregorian era %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    Size = GetDateFormatW(Egyptian, 0, &Date, L"g yyyy", Value, ARRAYSIZE(Value));
    ok(Size == 10 && !wcscmp(Value, L"A.D. 2024"), "Wide Egyptian era returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatA(Moroccan, 0, &Date, "g yyyy", Ansi, ARRAYSIZE(Ansi));
    ok(Size == 10 && !strcmp(Ansi, "A.D. 2024"), "ANSI Moroccan era returned %d and %s.\n",
       Size, Size > 0 ? Ansi : "(none)");
}

static void TestUmAlQuraAvailability(void)
{
    static const WCHAR *const Unavailable[] =
    {
        L"az-Cyrl-AZ", L"dv-MV", L"en-AE", L"fa-IR", L"he-IL", L"tg-Cyrl-TJ", L"ur-PK",
    };
    static const WCHAR *const Available[] = {L"ar-SA", L"ar-AE", L"ms-MY"};
    DWORD Calendar;
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Unavailable); ++i)
    {
        SetLastError(0xdeadbeef);
        Size = GetCalendarInfoEx(Unavailable[i], CAL_UMALQURA, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                                 NULL, 0, &Calendar);
        ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
           "Unavailable Um Al Qura calendar %u returned %d and error %lu.\n", i, Size, GetLastError());
    }
    for (i = 0; i < ARRAYSIZE(Available); ++i)
    {
        Size = GetCalendarInfoEx(Available[i], CAL_UMALQURA, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                                 NULL, 0, &Calendar);
        ok(Size == 2 && Calendar == CAL_UMALQURA, "Available Um Al Qura calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
    }
}

static void TestArabicRegionalCalendarLabels(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ar-AE", CAL_UMALQURA,
         L"\x062a\x0642\x0648\x064a\x0645 \x0627\x0645 \x0627\x0644\x0642\x0631\x0649"},
        {L"ar-BH", CAL_GREGORIAN,
         L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645 \x0627\x0644\x0645\x064a\x0644\x0627\x062f\x064a (\x062a\x0633\x0645\x064a\x0629 \x0625\x0646\x062c\x0644\x064a\x0632\x064a\x0629)\x200f"},
        {L"ar-SD", CAL_UMALQURA,
         L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645 \x0627\x0644\x0625\x0633\x0644\x0627\x0645\x064a \x0627\x0644\x0645\x062f\x0646\x064a"},
        {L"ar-TN", CAL_HIJRI,
         L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0647\x062c\x0631\x064a"},
    };
    WCHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, Cases[i].Calendar, NULL, CAL_SCALNAME,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Arabic regional calendar label %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestLevantArabicCalendarSelection(void)
{
    static const WCHAR *const Locales[] = {L"ar-LB", L"ar-SY"};
    static const SYSTEMTIME Date = {2024, 4, 0, 7};
    DWORD Calendar;
    WCHAR Value[40];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetLocaleInfoEx(Locales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_UMALQURA, "Levant Arabic optional calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == 9 && !wcscmp(Value, L"28/09/45"), "Levant Arabic alternate date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestArabicGregorianMonths(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Field;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ar-TN", CAL_SMONTHNAME1,
         L"\x062c\x0627\x0646\x0641\x064a\x064a\x0647"},
        {L"ar-TN", CAL_SABBREVMONTHNAME5,
         L"\x0645\x064a"},
        {L"ar-IQ", CAL_SMONTHNAME10 | CAL_RETURN_GENITIVE_NAMES,
         L"\x062a\x0634\x0631\x064a\x0646\x00a0\x0627\x0644\x0623\x0648\x0644"},
        {L"ar-JO", CAL_SABBREVMONTHNAME12 | CAL_RETURN_GENITIVE_NAMES,
         L"\x0643\x0627\x0646\x0648\x0646\x00a0\x0627\x0644\x0623\x0648\x0644"},
    };
    WCHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_GREGORIAN, NULL, Cases[i].Field,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Gregorian Arabic month %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestArabicMondayLabels(void)
{
    static const SYSTEMTIME Monday = {2024, 4, 0, 8};
    static const WCHAR Label[] = L"\x0627\x0644\x0625\x062b\x0646\x064a\x0646";
    static const WCHAR Control[] = L"\x0627\x0644\x0627\x062b\x0646\x064a\x0646";
    WCHAR Value[32];
    INT Size;

    Size = GetLocaleInfoEx(L"ar-EG", LOCALE_SDAYNAME1, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(Label) && !wcscmp(Value, Label),
       "Egyptian Monday name returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetLocaleInfoEx(L"ar-TN", LOCALE_SABBREVDAYNAME1, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(Label) && !wcscmp(Value, Label),
       "Tunisian short Monday name returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoEx(L"ar-SA", CAL_GREGORIAN, NULL, CAL_SDAYNAME1, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Label) && !wcscmp(Value, Label),
       "Saudi Gregorian Monday name returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetCalendarInfoEx(L"ar-MA", CAL_GREGORIAN, NULL, CAL_SABBREVDAYNAME1, Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Label) && !wcscmp(Value, Label),
       "Moroccan Gregorian short Monday name returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-EG", 0, &Monday, L"dddd", Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Label) && !wcscmp(Value, Label),
       "Egyptian formatted Monday returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetDateFormatEx(L"ar-AE", DATE_USE_ALT_CALENDAR, &Monday, L"ddd", Value, ARRAYSIZE(Value), NULL);
    ok(Size == ARRAYSIZE(Label) && !wcscmp(Value, Label),
       "Emirati alternate formatted short Monday returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetLocaleInfoEx(L"ar-SD", LOCALE_SDAYNAME1, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(Control) && !wcscmp(Value, Control),
       "Sudanese Monday name returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
}

static void TestHijriLocaleAvailability(void)
{
    static const WCHAR *const Supported[] = {L"az-Cyrl-AZ", L"dv-MV", L"tg-Cyrl-TJ"};
    static const WCHAR *const Unsupported[] = {L"he-IL", L"syr-SY", L"zh-Hant-MY"};
    DWORD Calendar;
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Supported); ++i)
    {
        Size = GetCalendarInfoEx(Supported[i], CAL_HIJRI, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                                 NULL, 0, &Calendar);
        ok(Size == 2 && Calendar == CAL_HIJRI, "Available Hijri calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
    }
    for (i = 0; i < ARRAYSIZE(Unsupported); ++i)
    {
        Size = GetCalendarInfoEx(Unsupported[i], CAL_HIJRI, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                                 NULL, 0, &Calendar);
        ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER, "Unavailable Hijri calendar %u returned %d and error %lu.\n",
           i, Size, GetLastError());
    }
    Size = GetLocaleInfoEx(L"az-Cyrl-AZ", LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
    ok(Size == 2 && Calendar == CAL_HIJRI, "Azerbaijani alternative returned %d and %lu.\n",
       Size, Size > 0 ? Calendar : 0);
    Size = GetLocaleInfoEx(L"he-IL", LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
    ok(Size == 2 && Calendar == CAL_HEBREW, "Hebrew alternative returned %d and %lu.\n",
       Size, Size > 0 ? Calendar : 0);
}

static void TestLunarWeekdayLabels(void)
{
    static const WCHAR ArabicMonday[] = L"\x0627\x0644\x0625\x062b\x0646\x064a\x0646";
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        CALTYPE Field;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ar-AE", CAL_HIJRI, CAL_SDAYNAME1, ArabicMonday},
        {L"ar-SD", CAL_HIJRI, CAL_SABBREVDAYNAME1, ArabicMonday},
        {L"en-MY", CAL_HIJRI, CAL_SDAYNAME1, L"Monday"},
        {L"en-MY", CAL_HIJRI, CAL_SABBREVDAYNAME7, L"Sun"},
        {L"ms-MY", CAL_HIJRI, CAL_SDAYNAME1, L"Isnin"},
        {L"ms-MY", CAL_HIJRI, CAL_SABBREVDAYNAME5, L"Jum"},
        {L"ar-SA", CAL_UMALQURA, CAL_SDAYNAME1, ArabicMonday},
        {L"ms-MY", CAL_UMALQURA, CAL_SABBREVDAYNAME1, ArabicMonday},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, Cases[i].Calendar, NULL, Cases[i].Field,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Lunar weekday name %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestKurdishPersianCalendarAvailability(void)
{
    static const WCHAR *const Locales[] = {L"ckb-IQ", L"ku-Arab-IQ", L"ku-Latn-TR"};
    DWORD Calendar;
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetCalendarInfoEx(Locales[i], CAL_PERSIAN, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                                 NULL, 0, &Calendar);
        ok(Size == 2 && Calendar == CAL_PERSIAN, "Persian calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
        Size = GetLocaleInfoEx(Locales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_HIJRI, "Kurdish alternate calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
    }
}

static void TestUSGregorianAlternateLocales(void)
{
    static const WCHAR *const Locales[] = {L"en-GB", L"en-CA", L"sd-Arab-PK"};
    static const WCHAR LongDate[] = L"Monday, April 08, 2024";
    static const WCHAR ShortWithMarks[] = L"\x200e" L"4/\x200e" L"8/\x200e" L"2024";
    const SYSTEMTIME Date = {2024, 4, 0, 8};
    WCHAR Text[96];
    CHAR AnsiText[96];
    DWORD Calendar;
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetLocaleInfoEx(Locales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_GREGORIAN_US, "U.S. Gregorian alternate %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | DATE_LONGDATE, &Date,
                               NULL, Text, ARRAYSIZE(Text), NULL);
        ok(Size == ARRAYSIZE(LongDate) && !lstrcmpW(Text, LongDate),
           "U.S. Gregorian long date %u returned %d and %ls.\n", i, Size, Size > 0 ? Text : L"");
    }
    Size = GetDateFormatEx(L"en-PH", DATE_USE_ALT_CALENDAR, &Date, L"g yyyy/MM/dd ddd", Text, ARRAYSIZE(Text), NULL);
    ok(Size == 20 && !lstrcmpW(Text, L"A.D. 2024/04/08 Mon"),
       "Philippine English alternate era returned %d and %ls.\n", Size, Size > 0 ? Text : L"");
    Size = GetCalendarInfoEx(L"ur-PK", CAL_GREGORIAN_US, NULL, CAL_SCALNAME, Text, ARRAYSIZE(Text), NULL);
    ok(Size == 19 && !lstrcmpW(Text, L"Christian Calendar"),
       "Urdu U.S. Gregorian name returned %d and %ls.\n", Size, Size > 0 ? Text : L"");
    Size = GetDateFormatEx(L"sd-Arab-PK", DATE_USE_ALT_CALENDAR | DATE_SHORTDATE | DATE_AUTOLAYOUT,
                           &Date, NULL, Text, ARRAYSIZE(Text), NULL);
    ok(Size == ARRAYSIZE(ShortWithMarks) && !lstrcmpW(Text, ShortWithMarks),
       "Sindhi U.S. Gregorian layout returned %d and %ls.\n", Size, Size > 0 ? Text : L"");
    Size = GetDateFormatA(LocaleNameToLCID(L"ur-PK", 0), DATE_USE_ALT_CALENDAR | DATE_LONGDATE,
                          &Date, NULL, AnsiText, ARRAYSIZE(AnsiText));
    ok(Size == sizeof("Monday, April 08, 2024") && !lstrcmpA(AnsiText, "Monday, April 08, 2024"),
       "Urdu U.S. Gregorian ANSI date returned %d and %s.\n", Size, Size > 0 ? AnsiText : "");
}

static void TestNewHijriCalendarMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Value;
    } Cases[] =
    {
        {L"az-Cyrl-AZ", CAL_SCALNAME, L"\x04ba\x0438\x04b9\x0440\x0438 \x0442\x04d9\x0433\x0432\x0438\x043c\x0438"},
        {L"az-Cyrl-AZ", CAL_SSHORTDATE, L"dd.MM.yyyy"},
        {L"dv-MV", CAL_SCALNAME, L"\x0780\x07a8\x0796\x07b0\x0783\x07a9 \x0786\x07a6\x078d\x07a6\x0782\x07b0\x0791\x07a6\x0783\x07aa"},
        {L"dv-MV", CAL_SSHORTDATE, L"dd/MM/yy"},
        {L"ku-Latn-TR", CAL_SCALNAME, L"Hijri Calendar"},
        {L"ku-Latn-TR", CAL_SSHORTDATE, L"yyyy/MM/dd"},
        {L"tg-Cyrl-TJ", CAL_SCALNAME, L"\x0422\x0430\x049b\x0432\x0438\x043c\x0438 \x04b3\x0438\x04b7\x0440\x04e3"},
        {L"tg-Cyrl-TJ", CAL_SSHORTDATE, L"dd.MM.yy"},
    };
    WCHAR Text[96];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_HIJRI, NULL, Cases[i].Type, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Value) + 1 && !lstrcmpW(Text, Cases[i].Value),
           "Hijri metadata case %u returned %d and %ls.\n", i, Size, Size > 0 ? Text : L"");
    }
}

static void TestSudaneseAlternateWeekdays(void)
{
    static const SYSTEMTIME Date = {1900, 4, 0, 30};
    static const WCHAR LunarMonday[] = L"\x0627\x0644\x0625\x062b\x0646\x064a\x0646";
    static const WCHAR GregorianMonday[] = L"\x0627\x0644\x0627\x062b\x0646\x064a\x0646";
    static const WCHAR *const Pictures[] = {L"ddd", L"dddd"};
    WCHAR Text[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Pictures); ++i)
    {
        Size = GetDateFormatEx(L"ar-SD", DATE_USE_ALT_CALENDAR, &Date, Pictures[i], Text, ARRAYSIZE(Text), NULL);
        ok(Size == ARRAYSIZE(LunarMonday) && !lstrcmpW(Text, LunarMonday),
           "Sudanese alternate weekday %u returned %d and %ls.\n", i, Size, Size > 0 ? Text : L"");
        Size = GetDateFormatEx(L"ar-SD", 0, &Date, Pictures[i], Text, ARRAYSIZE(Text), NULL);
        ok(Size == ARRAYSIZE(GregorianMonday) && !lstrcmpW(Text, GregorianMonday),
           "Sudanese Gregorian weekday %u returned %d and %ls.\n", i, Size, Size > 0 ? Text : L"");
    }
}

static void TestPersianCalendarMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Value;
    } Cases[] =
    {
        {L"fa-IR", CAL_SSHORTDATE, L"dd/MM/yyyy"},
        {L"fa-IR", CAL_SERASTRING, L"\x0647\x002e\x0634"},
        {L"prs-AF", CAL_SSHORTDATE, L"yyyy/M/d"},
        {L"prs-AF", CAL_SMONTHNAME1, L"\x062d\x0645\x0644"},
        {L"ps-AF", CAL_SMONTHNAME1, L"\x0648\x0631\x06cc"},
        {L"lrc-IR", CAL_SCALNAME, L"Persian Calendar"},
        {L"uz-Arab-AF", CAL_SSHORTDATE, L"dd/MM yyyy"},
    };
    WCHAR Text[96];
    LCID Locale;
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_PERSIAN, NULL, Cases[i].Type, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Value) + 1 && !lstrcmpW(Text, Cases[i].Value),
           "Persian metadata case %u returned %d and %ls.\n", i, Size, Size > 0 ? Text : L"");
    }
    Locale = LocaleNameToLCID(L"prs", LOCALE_ALLOW_NEUTRAL_NAMES);
    ok(Locale == 0x0029, "Neutral Dari returned LCID %#lx.\n", Locale);
    Locale = LocaleNameToLCID(L"prs", 0);
    ok(Locale == 0x0429, "Dari with a specific LCID returned %#lx.\n", Locale);
}

static void TestRestoredHijriWeekdays(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Value;
    } Cases[] =
    {
        {L"az-Cyrl-AZ", CAL_SDAYNAME1, L"\x0411\x0430\x0437\x0430\x0440\x00a0\x0435\x0440\x0442\x04d9\x0441\x0438"},
        {L"az-Cyrl-AZ", CAL_SABBREVDAYNAME1, L"\x0411\x0435"},
        {L"dv-MV", CAL_SDAYNAME1, L"\x0780\x07af\x0789\x07a6"},
        {L"dv-MV", CAL_SABBREVDAYNAME1, L"\x0780\x07af\x0789\x07a6"},
        {L"ku-Latn-TR", CAL_SDAYNAME1, L"\x062f\x0648\x0648\x0634\x06d5\x0645\x0645\x06d5"},
        {L"ku-Latn-TR", CAL_SABBREVDAYNAME1, L"\x062f\x0648\x0648\x0634\x06d5\x0645\x0645\x06d5"},
        {L"tg-Cyrl-TJ", CAL_SDAYNAME1, L"\x0414\x0443\x0448\x0430\x043d\x0431\x0435"},
        {L"tg-Cyrl-TJ", CAL_SABBREVDAYNAME1, L"\x0414\x0448"},
    };
    WCHAR Text[64];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_HIJRI, NULL, Cases[i].Type, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Value) + 1 && !lstrcmpW(Text, Cases[i].Value),
           "Hijri weekday case %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestBakhtiariGregorianDates(void)
{
    static const WCHAR *const Locales[] = {L"bqi", L"bqi-IR"};
    static const SYSTEMTIME Date = {2024, 3, 0, 20};
    WCHAR Text[64];
    DWORD Calendar;
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetLocaleInfoEx(Locales[i], LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_GREGORIAN, "Bakhtiari calendar %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
        Size = GetLocaleInfoEx(Locales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == 0, "Bakhtiari alternate %u returned %d and %lu.\n",
           i, Size, Size > 0 ? Calendar : 0);
        Size = GetCalendarInfoEx(Locales[i], CAL_PERSIAN, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                                 NULL, 0, &Calendar);
        ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
           "Bakhtiari Persian query %u returned %d and error %lu.\n", i, Size, GetLastError());
        Size = GetDateFormatEx(Locales[i], DATE_SHORTDATE, &Date, NULL, Text, ARRAYSIZE(Text), NULL);
        ok(Size == 11 && !lstrcmpW(Text, L"03/20/2024"), "Bakhtiari short date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestPersianDefaultDates(void)
{
    static const struct
    {
        const WCHAR *Locale;
        SYSTEMTIME Date;
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Value;
    } Cases[] =
    {
        {L"fa-IR", {2024, 3, 0, 20}, DATE_SHORTDATE, NULL, L"01/01/1403"},
        {L"fa-IR", {2025, 3, 0, 21}, DATE_SHORTDATE, NULL, L"01/01/1404"},
        {L"fa-IR", {1601, 1, 0, 1}, DATE_SHORTDATE, NULL, L"11/10/979"},
        {L"fa-IR", {9999, 12, 0, 31}, DATE_SHORTDATE, NULL, L"13/10/9378"},
        {L"fa-IR", {2024, 3, 0, 20}, DATE_LONGDATE, NULL,
         L"\x0686\x0647\x0627\x0631\x0634\x0646\x0628\x0647, 1 \x0641\x0631\x0648\x0631\x062f\x06cc\x0646 1403"},
        {L"fa-IR-x-lab", {2025, 3, 0, 21}, 0, L"g yyyy/MM/dd ddd",
         L"\x0647.\x0634 1404/01/01 \x062c\x0645\x0639\x0647"},
        {L"prs", {2024, 3, 0, 20}, 0, NULL, L"01/01/1403"},
        {L"prs-AF", {2024, 3, 0, 20}, 0, NULL, L"1403/1/1"},
        {L"ps-AF", {2024, 3, 0, 20}, DATE_LONGDATE, NULL, L"1 \x0648\x0631\x06cc 1403"},
        {L"uz-Arab-AF", {2024, 3, 0, 20}, 0, NULL, L"01/01 1403"},
    };
    static const SYSTEMTIME NewYear = {2024, 3, 0, 20};
    WCHAR Text[128];
    CHAR AnsiText[32];
    unsigned int i;
    INT Size;
    LCID Persian = LocaleNameToLCID(L"fa-IR", 0);

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Cases[i].Date, Cases[i].Picture,
                               Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Value) + 1 && !lstrcmpW(Text, Cases[i].Value),
           "Persian date case %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
    Size = GetDateFormatW(Persian, DATE_SHORTDATE, &NewYear, NULL, Text, ARRAYSIZE(Text));
    ok(Size == 11 && !lstrcmpW(Text, L"01/01/1403"),
       "Persian LCID date returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    Size = GetDateFormatA(Persian, DATE_SHORTDATE, &NewYear, NULL, AnsiText, ARRAYSIZE(AnsiText));
    ok(Size == 11 && !lstrcmpA(AnsiText, "01/01/1403"),
       "Persian ANSI date returned %d and %s.\n", Size, Size > 0 ? AnsiText : "");
}

static void TestHijriAlternateMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Value;
    } Cases[] =
    {
        {L"bn-BD", CAL_SSHORTDATE, L"dd/MM/yy"},
        {L"fr-DZ", CAL_SCALNAME, L"calendrier musulman"},
        {L"id-ID", CAL_SMONTHNAME1, L"Muharam"},
        {L"pa-Arab-PK", CAL_SERASTRING, L"\x0628\x0639\x062f\x0020\x0627\x0644\x0647\x062c\x0631\x0629"},
        {L"en-AE", CAL_SDAYNAME1, L"Monday"},
        {L"jv-Latn-ID", CAL_SABBREVMONTHNAME1, L"Sur"},
        {L"tzm-Latn-DZ", CAL_SABBREVDAYNAME1, L"Ari"},
        {L"ms-ID", CAL_SSHORTESTDAYNAME1, L"\x0646"},
    };
    WCHAR Text[128];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_HIJRI, NULL, Cases[i].Type, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Value) + 1 && !lstrcmpW(Text, Cases[i].Value),
           "Hijri alternate metadata case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestHijriAlternateDates(void)
{
    static const SYSTEMTIME Date = {2024, 4, 0, 8};
    static const struct
    {
        const WCHAR *Locale;
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Value;
    } Cases[] =
    {
        {L"az-Cyrl-AZ-x-lab", DATE_LONGDATE, NULL, L"\x0033\x0030\x0020\x0420\x0430\x043c\x0430\x0437\x0430\x043d\x0020\x0031\x0034\x0034\x0035"},
        {L"dv-MV", DATE_SHORTDATE, NULL, L"30/09/45"},
        {L"ku-Latn-TR", 0, L"dddd, d MMMM yyyy", L"\x062f\x0648\x0648\x0634\x06d5\x0645\x0645\x06d5\x002c\x0020\x0033\x0030\x0020\x0695\x06d5\x0645\x06d5\x0632\x0627\x0646\x0020\x0031\x0034\x0034\x0035"},
        {L"tg-Cyrl-TJ", DATE_LONGDATE, NULL, L"\x0033\x0030\x0020\x0420\x0430\x043c\x0430\x0437\x043e\x043d\x0031\x0034\x0034\x0035"},
        {L"ckb-IQ", 0, L"g yyyy/MM/dd ddd", L"\x0628\x0639\x062f\x0020\x0627\x0644\x0647\x062c\x0631\x0629\x0020\x0031\x0034\x0034\x0035\x002f\x0030\x0039\x002f\x0033\x0030\x0020\x062f\x0648\x0648\x0634\x06d5\x0645\x0645\x06d5"},
        {L"fr-DZ", DATE_YEARMONTH, NULL, L"\x0631\x0645\x0636\x0627\x0646\x002c\x0020\x0031\x0034\x0034\x0035"},
    };
    WCHAR Text[128];
    CHAR AnsiText[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, DATE_USE_ALT_CALENDAR | Cases[i].Flags, &Date,
                               Cases[i].Picture, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Value) + 1 && !lstrcmpW(Text, Cases[i].Value),
           "Alternate Hijri date case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
    Size = GetDateFormatW(LocaleNameToLCID(L"az-Cyrl-AZ", 0), DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                          &Date, NULL, Text, ARRAYSIZE(Text));
    ok(Size == 11 && !lstrcmpW(Text, L"30.09.1445"),
       "Azerbaijani Hijri LCID date returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    Size = GetDateFormatA(LocaleNameToLCID(L"tg-Cyrl-TJ", 0), DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                          &Date, NULL, AnsiText, ARRAYSIZE(AnsiText));
    ok(Size == 9 && !lstrcmpA(AnsiText, "30.09.45"),
       "Tajik Hijri ANSI date returned %d and %s.\n", Size, Size > 0 ? AnsiText : "");
}

static void TestPersianGregorianCalendarMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"fa-IR", CAL_SERASTRING, L"\x0628\x0639\x062f \x0627\x0632 \x0645\x06cc\x0644\x0627\x062f \x0645\x0633\x06cc\x062d"},
        {L"fa-IR", CAL_SMONTHNAME1, L"\x0698\x0627\x0646\x0648\x064a\x0647"},
        {L"fa-IR", CAL_SCALNAME, L"\x0645\x06cc\x0644\x0627\x062f\x06cc (\x0645\x062d\x0644\x06cc \x0634\x062f\x0647)\x200f"},
        {L"ckb-IR", CAL_SSHORTDATE, L"yyyy-MM-dd"},
        {L"ps-AF", CAL_SABBREVMONTHNAME2, L"\x0641\x0628\x0631\x0648\x0631\x064a"},
        {L"uz-Arab-AF", CAL_SSHORTDATE, L"yyyy/M/d"},
    };
    WCHAR Text[96];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_GREGORIAN, NULL, Cases[i].Type,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Gregorian metadata case %u returned %d and %ls.\n", i, Size, Size > 0 ? Text : L"");
    }
}
static void TestPersianGregorianAlternateDates(void)
{
    static const struct
    {
        const WCHAR *Locale;
        SYSTEMTIME Date;
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"fa-IR", {1601, 1, 0, 1}, DATE_SHORTDATE, NULL,
         L"01/01/1601"},
        {L"fa-IR", {1601, 1, 0, 1}, DATE_LONGDATE, NULL,
         L"\x062f\x0648\x0634\x0646\x0628\x0647, 01 \x0698\x0627\x0646\x0648\x064a\x0647 1601"},
        {L"fa-IR", {1601, 1, 0, 1}, DATE_YEARMONTH, NULL,
         L"\x0698\x0627\x0646\x0648\x064a\x0647, 1601"},
        {L"fa-IR-x-lab", {1601, 1, 0, 1}, 0, L"g yyyy/MM/dd ddd",
         L"\x0628\x0639\x062f \x0627\x0632 \x0645\x06cc\x0644\x0627\x062f \x0645\x0633\x06cc\x062d 1601/01/01 \x062f\x0648\x0634\x0646\x0628\x0647"},
        {L"prs", {2025, 3, 0, 21}, 0, L"g yyyy/MM/dd ddd",
         L"\x0628\x0639\x062f \x0627\x0632 \x0645\x06cc\x0644\x0627\x062f \x0645\x0633\x06cc\x062d 2025/03/21 \x062c\x0645\x0639\x0647"},
        {L"ckb-IR", {2025, 3, 0, 21}, DATE_SHORTDATE, NULL,
         L"2025-03-21"},
        {L"ps-AF", {2025, 3, 0, 21}, 0, L"g yyyy/MM/dd ddd",
         L"\x0645. 2025/03/21 \x062c\x0645\x0639\x0647"},
        {L"uz-Arab-AF", {2025, 3, 0, 21}, DATE_SHORTDATE, NULL,
         L"2025/3/21"},
    };
    static const SYSTEMTIME Date = {2025, 3, 0, 21};
    const LCID Locale = LocaleNameToLCID(L"fa-IR", 0);
    WCHAR Text[128];
    CHAR AnsiText[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, Cases[i].Flags | DATE_USE_ALT_CALENDAR, &Cases[i].Date,
                               Cases[i].Picture, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Gregorian date case %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
    Size = GetDateFormatW(Locale, DATE_USE_ALT_CALENDAR, &Date, NULL, Text, ARRAYSIZE(Text));
    ok(Size == 11 && !lstrcmpW(Text, L"21/03/2025"),
       "Gregorian LCID date returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    Size = GetDateFormatA(Locale, DATE_USE_ALT_CALENDAR, &Date, NULL, AnsiText, ARRAYSIZE(AnsiText));
    ok(Size == 11 && !lstrcmpA(AnsiText, "21/03/2025"),
       "Gregorian ANSI date returned %d and %s.\n", Size, Size > 0 ? AnsiText : "");
}
static void TestGregorianEraWithoutAlternate(void)
{
    static const struct
    {
        const WCHAR *Locale;
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"bqi", DATE_USE_ALT_CALENDAR, L"g yyyy/MM/dd ddd", L"A.D. 2024/04/08 Mon"},
        {L"bqi-IR-x-lab", 0, L"g yyyy/MM/dd ddd", L"A.D. 2024/04/08 Mon"},
        {L"bqi-IR-x-lab", DATE_USE_ALT_CALENDAR, L"g yyyy/MM/dd ddd", L"A.D. 2024/04/08 Mon"},
        {L"fr-FR", DATE_USE_ALT_CALENDAR, L"g yyyy/MM/dd ddd", L"ap. J.-C. 2024/04/08 lun."},
        {L"de-DE", DATE_USE_ALT_CALENDAR, L"gg yyyy", L"n. Chr. 2024"},
        {L"ru-RU", DATE_USE_ALT_CALENDAR, L"ggg yyyy", L"\x043d\x0430\x0448\x0430 \x044d\x0440\x0430 2024"},
        {L"am-ET", DATE_USE_ALT_CALENDAR, L"g yyyy/MM/dd ddd", L"\x12d3/\x121d 2024/04/08 \x1230\x129e"},
        {L"en-US-x-lab", 0, L"g yyyy/MM/dd ddd", L"A.D. 2024/04/08 Mon"},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 8};
    WCHAR Text[96];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Date, Cases[i].Picture,
                               Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Gregorian fallback case %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}
static void TestAdlamDateReadingDirection(void)
{
    static const struct
    {
        const WCHAR *Locale;
        DWORD Layout;
    } Locales[] =
    {
        {L"ff-Adlm", 0},
        {L"ff-Adlm-MR", 0},
        {L"ff-Adlm-SN", 0},
        {L"ff-Adlm-MR-x-lab", 1},
        {L"ff-Adlm-ZZ", 1},
        {L"zz-Arab-ZZ", 1},
        {L"zz-Hebr-ZZ", 1},
        {L"prs-AF-x-lab", 0},
        {L"prs-Arab-AF-x-lab", 1},
        {L"fa-Latn-IR", 0},
        {L"ur-PK-x-lab", 1},
        {L"nqo-ZZ", 1},
        {L"ks-x-lab", 0},
        {L"ks-Arab-IN-x-lab", 1},
        {L"sd-Arab-PK-x-lab", 1},
        {L"ug-CN-x-lab", 0},
        {L"ja-JP-x-lab", 0},
        {L"zh-Hant-x-lab", 0},
        {L"zh-TW-x-lab", 0},
        {L"mn-Mong-CN-x-lab", 3},
        {L"mn-MN-x-lab", 0},
    };
    static const struct
    {
        const WCHAR *Locale;
        DWORD Flags;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ff-Adlm-MR", DATE_SHORTDATE, L"\x200e" L"8-\x200e" L"4-\x200e" L"2024"},
        {L"ff-Adlm-MR", DATE_SHORTDATE | DATE_USE_ALT_CALENDAR, L"\x200e" L"30/\x200e" L"09/\x200e" L"45"},
        {L"ff-Adlm-NE", DATE_LONGDATE | DATE_USE_ALT_CALENDAR, L"\x200e" L"30/\x200e" L"09/\x200e" L"1445"},
        {L"ff-Adlm-MR-x-lab", DATE_SHORTDATE | DATE_USE_ALT_CALENDAR, L"\x200f" L"30/\x200f" L"09/\x200f" L"45"},
        {L"ff-Latn-MR", DATE_SHORTDATE | DATE_USE_ALT_CALENDAR, L"\x200e" L"30/\x200e" L"09/\x200e" L"45"},
        {L"prs-AF-x-lab", DATE_SHORTDATE, L"\x200e" L"1403/\x200e" L"1/\x200e" L"20"},
        {L"fa-Latn-IR", DATE_SHORTDATE, L"\x200e" L"20/\x200e" L"01/\x200e" L"1403"},
    };
    static const SYSTEMTIME Date = {2024, 4, 0, 8};
    WCHAR Text[96];
    DWORD Layout;
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Layout = 0xdeadbeef;
        Size = GetLocaleInfoEx(Locales[i].Locale, LOCALE_IREADINGLAYOUT | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Layout, sizeof(Layout) / sizeof(WCHAR));
        ok(Size == 2 && Layout == Locales[i].Layout, "Adlam locale case %u returned %d and %lu.\n",
           i, Size, Layout);
    }
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetDateFormatEx(Cases[i].Locale, DATE_AUTOLAYOUT | Cases[i].Flags, &Date, NULL,
                               Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Adlam date case %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}
static void TestFulaHijriMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ff", CAL_SCALNAME, L"Lebbi \x0253" L"alee\x0253" L"e"},
        {L"ff-Latn", CAL_SMONTHNAME1, L"haaraana"},
        {L"ff-Latn-SN", CAL_SERASTRING, L"Fergo"},
        {L"ff-Latn-SN", CAL_SSHORTDATE, L"dd/MM/yyyy"},
        {L"ff-Latn", CAL_SLONGDATE, L"dddd d MMMM yyyy"},
        {L"ff-Latn-SN", CAL_SSHORTESTDAYNAME1, L"Te"},
    };
    WCHAR Text[64];
    unsigned int i;
    DWORD Calendar;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_HIJRI, NULL, Cases[i].Type,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Fula Hijri metadata case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }

    Calendar = 0;
    Size = GetLocaleInfoEx(L"ff", LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
    ok(Size == 2 && Calendar == CAL_HIJRI, "Neutral Fula alternate returned %d and %lu.\n", Size, Calendar);
    Calendar = 0;
    Size = GetLocaleInfoEx(L"ff-Latn-SN", LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                           (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
    ok(Size == 2 && Calendar == CAL_HIJRI, "Senegal Fula alternate returned %d and %lu.\n", Size, Calendar);
}

static void TestUmAlQuraCalendarMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"tr-TR", CAL_SCALNAME, L"Arap Takvimi"},
        {L"aa-DJ", CAL_SCALNAME, L"Islamic Calendar (tabular, civil epoch)"},
        {L"az-Latn-AZ", CAL_SCALNAME, L"Ivrit t\x0259qvimi"},
        {L"ms-MY", CAL_SCALNAME, L"Kalendar Sivil Islam"},
        {L"ar-SA", CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"ar-AE", CAL_SSHORTESTDAYNAME7, L"\x062d"},
        {L"tr-TR", CAL_SSHORTESTDAYNAME6, L"\x0633"},
        {L"ms-MY", CAL_SSHORTESTDAYNAME2, L"\x062b"},
    };
    WCHAR Text[80];
    INT Size;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_UMALQURA, NULL, Cases[i].Type,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Um Al Qura metadata case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestUmAlQuraAlternateDates(void)
{
    static const struct
    {
        const WCHAR *Locale;
        SYSTEMTIME Date;
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"tr-TR", {2024, 4, 0, 8}, DATE_SHORTDATE, NULL, L"29/09/45"},
        {L"tr-TR", {2024, 4, 0, 8}, DATE_LONGDATE, NULL, L"29/\x0631\x0645\x0636\x0627\x0646/1445"},
        {L"az-Latn-AZ-x-lab", {1900, 4, 0, 30}, 0, L"g yyyy/MM/dd ddd", L"\x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629 1318/01/01 \x0627\x0644\x0625\x062b\x0646\x064a\x0646"},
        {L"sq-XK", {2077, 11, 0, 16}, DATE_SHORTDATE, NULL, L"30/12/00"},
        {L"uz-Cyrl-UZ", {2025, 3, 0, 21}, 0, L"g yyyy/MM/dd ddd", L"\x0628\x0639\x062f \x0627\x0644\x0647\x062c\x0631\x0629 1446/09/21 \x0627\x0644\x062c\x0645\x0639\x0629"},
        {L"tk-TM", {1900, 4, 0, 29}, DATE_SHORTDATE, NULL, NULL},
        {L"tk-TM-x-lab", {2077, 11, 0, 17}, DATE_SHORTDATE, NULL, NULL},
        {L"tr", {1601, 1, 0, 1}, DATE_SHORTDATE, NULL, NULL},
    };
    WCHAR Text[128];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(0xdeadbeef);
        Size = GetDateFormatEx(Cases[i].Locale, DATE_USE_ALT_CALENDAR | Cases[i].Flags,
                               &Cases[i].Date, Cases[i].Picture, Text, ARRAYSIZE(Text), NULL);
        if (Cases[i].Expected)
            ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
               "Um Al Qura date case %u returned %d and %s.\n",
               i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
        else
            ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
               "Um Al Qura range case %u returned %d, error %lu.\n", i, Size, GetLastError());
    }
}
static struct
{
    const WCHAR *Locale;
    DWORD Flags;
    const WCHAR *Picture;
    const WCHAR *Expected;
    INT Size;
    WCHAR Text[96];
} QuotedMonthCases[] =
{
    {L"pl-PL", 0, L"MMMM 'on' d, yyyy", L"stycznia on 1, 1601"},
    {L"pl-PL", 0, L"MMMM 'year' yyyy", L"stycze\x0144 year 1601"},
    {L"pl-PL", 0, L"MMMM 'month ''on''' d yyyy", L"stycznia month 'on' 1 1601"},
    {L"pl-PL", 0, L"MMMM 'month ' dddd yyyy", L"stycze\x0144 month  poniedzia\x0142" L"ek 1601"},
    {L"ru-RU", 0, L"MMMM 'on' d, yyyy", L"\x044f\x043d\x0432\x0430\x0440\x044f on 1, 1601"},
    {L"en-US", 0, L"MMMM 'year' yyyy", L"January year 1601"},
    {L"vi-VN", DATE_YEARMONTH, NULL, NULL},
};

static DWORD WINAPI FormatQuotedMonths(void *Unused)
{
    static const SYSTEMTIME Date = {1601, 1, 0, 1};
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(QuotedMonthCases); ++i)
        QuotedMonthCases[i].Size = GetDateFormatEx(QuotedMonthCases[i].Locale,
            QuotedMonthCases[i].Flags, &Date, QuotedMonthCases[i].Picture, QuotedMonthCases[i].Text,
            ARRAYSIZE(QuotedMonthCases[i].Text), NULL);
    return 0;
}

static void TestQuotedMonthLookahead(void)
{
    HANDLE Thread;
    DWORD Wait;
    unsigned int i;
    BOOL Matches;

    Thread = CreateThread(NULL, 0, FormatQuotedMonths, NULL, 0, NULL);
    ok(Thread != NULL, "Could not start the date test thread, error %lu.\n", GetLastError());
    if (!Thread)
        return;
    Wait = WaitForSingleObject(Thread, 10000);
    CloseHandle(Thread);
    ok(Wait == WAIT_OBJECT_0, "Quoted month formatting wait returned %lu.\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        return;

    for (i = 0; i < ARRAYSIZE(QuotedMonthCases); ++i)
    {
        const WCHAR *Expected = QuotedMonthCases[i].Expected;
        const WCHAR *Text = QuotedMonthCases[i].Text;
        INT Size = QuotedMonthCases[i].Size;

        if (Expected)
            Matches = Size == lstrlenW(Expected) + 1 && !lstrcmpW(Text, Expected);
        else
            Matches = Size > 5 && !lstrcmpW(Text + Size - 5, L"1601");
        ok(Matches, "Quoted month case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestSyntheticCalendarMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"en-US-x-lab", CAL_GREGORIAN, CAL_SSHORTDATE, L"M/d/yyyy"},
        {L"de-DE-x-lab", CAL_GREGORIAN, CAL_SMONTHNAME1, L"Januar"},
        {L"fa-IR-x-lab", CAL_PERSIAN, CAL_SSHORTDATE, L"dd/MM/yyyy"},
        {L"prs-AF-x-lab", CAL_PERSIAN, CAL_SSHORTDATE, L"yyyy/M/d"},
        {L"ff-Latn-SN-x-lab", CAL_HIJRI, CAL_SCALNAME, L"Lebbi \x0253" L"alee\x0253" L"e"},
        {L"tr-TR-x-lab", CAL_UMALQURA, CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"ja-JP-x-lab", CAL_JAPAN, CAL_ICALINTVALUE, L"3"},
        {L"th-TH-x-lab", CAL_THAI, CAL_SSHORTDATE, L"d/M/yyyy"},
        {L"zz-ZZ", CAL_GREGORIAN, CAL_SSHORTDATE, L"MM/dd/yyyy"},
        {L"en-US--x-lab", CAL_GREGORIAN, CAL_SSHORTDATE, NULL},
        {L"en-US-x-lab", 24, CAL_SSHORTDATE, NULL},
        {L"ff-Adlm-SN-x-lab", CAL_HIJRI, CAL_SSHORTDATE, NULL},
    };
    WCHAR Text[64];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(0xdeadbeef);
        Size = GetCalendarInfoEx(Cases[i].Locale, Cases[i].Calendar, NULL, Cases[i].Type,
                                 Text, ARRAYSIZE(Text), NULL);
        if (Cases[i].Expected)
            ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
               "Synthetic calendar metadata case %u returned %d and %s.\n",
               i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
        else
            ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
               "Synthetic calendar metadata case %u returned %d, error %lu.\n", i, Size, GetLastError());
    }
}

static void TestHebrewAlternateMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"he", CAL_SSHORTDATE, L"dd MMMM yyyy"},
        {L"ar-IL", CAL_SLONGDATE, L"dddd dd MMMM yyyy"},
        {L"en-IL", CAL_SERASTRING, L"C.E."},
        {L"he-IL", CAL_SMONTHNAME7, L"\x05d0\x05d3\x05e8 \x05d1"},
        {L"he-IL", CAL_SDAYNAME1, L"\x05d9\x05d5\x05dd\x00a0\x05e9\x05e0\x05d9"},
        {L"he-IL", CAL_SABBREVDAYNAME1, L"\x05d1"},
        {L"he-IL", CAL_SSHORTESTDAYNAME1, L"\x05d1"},
        {L"he-IL", CAL_SCALNAME, L"\x05dc\x05d5\x05d7\x00a0\x05e9\x05e0\x05d4\x00a0\x05e2\x05d1\x05e8\x05d9"},
    };
    WCHAR Text[64];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_HEBREW, NULL, Cases[i].Type,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Hebrew alternate metadata case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestHebrewAlternateDates(void)
{
    static const struct
    {
        const WCHAR *Locale;
        SYSTEMTIME Date;
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"he-IL", {2024, 4, 0, 8}, DATE_SHORTDATE, NULL,
         L"\x05db" L"\"" L"\x05d8" L" " L"\x05d0\x05d3\x05e8" L" " L"\x05d1" L" " L"\x05ea\x05e9\x05e4" L"\"" L"\x05d3"},
        {L"he", {2025, 3, 0, 21}, 0, L"M MM MMM MMMM",
         L"\x05d5" L"' " L"\x05d5" L"' " L"\x05d0\x05d3\x05e8" L" " L"\x05d0\x05d3\x05e8"},
        {L"he-IL-x-lab", {2024, 4, 0, 9}, 0, L"g yyyy/MM/dd ddd",
         L"C.E. " L"\x05ea\x05e9\x05e4" L"\"" L"\x05d3" L"/" L"\x05d7" L"'/" L"\x05d0" L"' " L"\x05d2"},
        {L"he-Latn-IL", {2024, 4, 0, 8}, DATE_AUTOLAYOUT, L"g yyyy/MM/dd ddd",
         L"\x200f" L"C.E. " L"\x200f\x05ea\x05e9\x05e4" L"\"" L"\x05d3" L"/" L"\x200f\x05d6" L"'/" L"\x200f\x05db" L"\"" L"\x05d8" L" " L"\x200f\x05d1"},
        {L"en-IL", {2024, 4, 0, 23}, 0, L"d dd ddd dddd",
         L"\x05d8" L"\"" L"\x05d5" L" " L"\x05d8" L"\"" L"\x05d5" L" " L"\x05d2" L" " L"\x05d9\x05d5\x05dd\x00a0\x05e9\x05dc\x05d9\x05e9\x05d9"},
        {L"ar-IL-x-lab", {2024, 4, 0, 24}, DATE_SHORTDATE, NULL,
         L"\x05d8" L"\"" L"\x05d6" L" " L"\x05e0\x05d9\x05e1\x05df" L" " L"\x05ea\x05e9\x05e4" L"\"" L"\x05d3"},
        {L"he-IL", {1601, 1, 0, 1}, 0, L"y yy yyy yyyy yyyyy",
         L"\x05e9\x05e1" L"\"" L"\x05d0" L" " L"\x05e9\x05e1" L"\"" L"\x05d0" L" " L"\x05e9\x05e1" L"\"" L"\x05d0" L" " L"\x05e9\x05e1" L"\"" L"\x05d0" L" " L"\x05e9\x05e1" L"\"" L"\x05d0"},
        {L"he-IL", {2239, 9, 0, 29}, DATE_SHORTDATE, NULL,
         L"\x05db" L"\"" L"\x05d8" L" " L"\x05d0\x05dc\x05d5\x05dc" L" " L"\x05ea\x05ea\x05e7\x05e6" L"\"" L"\x05d8"},
        {L"he-IL", {2239, 9, 0, 30}, DATE_SHORTDATE, NULL,
         NULL},
        {L"en-IL-x-lab", {2239, 9, 0, 29}, DATE_AUTOLAYOUT, L"g yyyy/MM/dd ddd",
         L"\x200f" L"C.E. " L"\x200f\x05ea\x05ea\x05e7\x05e6" L"\"" L"\x05d8" L"/" L"\x200f\x05d9" L"\"" L"\x05d2" L"/" L"\x200f\x05db" L"\"" L"\x05d8" L" " L"\x200f\x05d0"},
    };
    WCHAR Text[96];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(0xdeadbeef);
        Size = GetDateFormatEx(Cases[i].Locale, DATE_USE_ALT_CALENDAR | Cases[i].Flags,
                               &Cases[i].Date, Cases[i].Picture, Text, ARRAYSIZE(Text), NULL);
        if (Cases[i].Expected)
            ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
               "Hebrew alternate date case %u returned %d and %s.\n",
               i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
        else
            ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
               "Hebrew alternate date case %u returned %d, error %lu.\n", i, Size, GetLastError());
    }
}

static void TestVietnameseGregorianMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"vi", CAL_SSHORTDATE, L"dd/MM/yyyy"},
        {L"vi-VN", CAL_SLONGDATE, L"dd MMMM yyyy"},
        {L"vi-VN", CAL_SCALNAME, L"D\x01b0\x01a1" L"ng\x00a0" L"Li\x0323" L"ch"},
        {L"vi-VN", CAL_SDAYNAME1, L"Th\x01b0\x0301 Hai"},
        {L"vi-VN", CAL_SABBREVDAYNAME1, L"T2"},
        {L"vi-VN-x-lab", CAL_SMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, L"Tha\x0301ng Gi\x00ea" L"ng"},
    };
    static const SYSTEMTIME Date = {2024, 1, 0, 15};
    static const WCHAR LongDate[] = L"15 Tha\x0301ng Gi\x00ea" L"ng 2024";
    static const WCHAR YearMonth[] = L"Tha\x0301ng Gi\x00ea" L"ng 2024";
    WCHAR Text[96];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_GREGORIAN, NULL, Cases[i].Type,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[i].Expected) + 1 && !lstrcmpW(Text, Cases[i].Expected),
           "Vietnamese calendar metadata case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
    Size = GetDateFormatEx(L"vi-VN-x-lab", DATE_LONGDATE, &Date, NULL, Text, ARRAYSIZE(Text), NULL);
    ok(Size == ARRAYSIZE(LongDate) && !lstrcmpW(Text, LongDate),
       "Vietnamese long date returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
    Size = GetDateFormatEx(L"vi", DATE_YEARMONTH, &Date, NULL, Text, ARRAYSIZE(Text), NULL);
    ok(Size == ARRAYSIZE(YearMonth) && !lstrcmpW(Text, YearMonth),
       "Vietnamese year-month returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Text) : "(none)");
}

static void TestTaiwanUsGregorianCalendar(void)
{
    static const WCHAR *const Locales[] = {L"zh-TW", L"zh-TW-x-lab", L"zh-Hant-TW-x-lab"};
    static const WCHAR Name[] = L"\x897f\x66c6 (\x82f1\x6587)";
    static const WCHAR ShortDate[] = L"4/8/2024";
    static const WCHAR LongDate[] = L"Monday, April 08, 2024";
    static const SYSTEMTIME Date = {2024, 4, 0, 8};
    WCHAR Value[64];
    DWORD Calendar;
    INT Size;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Calendar = 0;
        Size = GetLocaleInfoEx(Locales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == CAL_GREGORIAN_US,
           "Taiwan alternate calendar %u returned %d and %lu.\n", i, Size, Calendar);
        Size = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN_US, NULL, CAL_SCALNAME,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(Name) && !wcscmp(Value, Name), "Taiwan calendar name %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | DATE_SHORTDATE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(ShortDate) && !wcscmp(Value, ShortDate),
           "Taiwan alternate short date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | DATE_LONGDATE,
                               &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(LongDate) && !wcscmp(Value, LongDate),
           "Taiwan alternate long date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestChineseGregorianOnlyCalendarList(void)
{
    static const WCHAR *const Locales[] = {L"zh-CN", L"zh-Hant", L"zh-HK-x-lab", L"yue-Hant-HK"};
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        struct calendar_picture_count Context = {0};
        DWORD Calendar = ~0u;
        INT Size;
        BOOL Result;

        Size = GetLocaleInfoEx(Locales[i], LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Calendar, sizeof(Calendar) / sizeof(WCHAR));
        ok(Size == 2 && Calendar == 0, "Chinese locale %u returned %d and optional calendar %lu.\n",
           i, Size, Calendar);
        Result = EnumCalendarInfoExEx(CountCalendarPicture, Locales[i], ENUM_ALL_CALENDARS,
                                      NULL, CAL_ICALINTVALUE, (LPARAM)&Context);
        ok(Result && Context.Total == 1, "Chinese locale %u enumerated %u calendars, status %d.\n",
           i, Context.Total, Result);
        Size = GetCalendarInfoEx(Locales[i], CAL_TAIWAN, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                                 NULL, 0, &Calendar);
        ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER,
           "Chinese locale %u returned %d for Taiwan calendar metadata, error %lu.\n",
           i, Size, GetLastError());
    }
}

static void TestChineseGregorianMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Month;
    } Cases[] =
    {
        {L"zh-CN", L"1\x6708"},
        {L"zh-HK", L"\x4e00\x6708"},
        {L"zh-SG", L"\x4e00\x6708"},
        {L"zh-TW", L"\x4e00\x6708"},
    };
    static const WCHAR Picture[] = L"yyyy'\x5e74'M'\x6708'd'\x65e5'";
    static const WCHAR LongDate[] = L"2024\x5e74" L"4\x6708" L"8\x65e5";
    static const SYSTEMTIME Date = {2024, 4, 0, 8};
    WCHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_GREGORIAN, NULL, CAL_SLONGDATE,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(Picture) && !wcscmp(Value, Picture),
           "Chinese Gregorian picture %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetCalendarInfoEx(Cases[i].Locale, CAL_GREGORIAN, NULL, CAL_SABBREVMONTHNAME1,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == wcslen(Cases[i].Month) + 1 && !wcscmp(Value, Cases[i].Month),
           "Chinese Gregorian month %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Cases[i].Locale, DATE_LONGDATE, &Date, NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(LongDate) && !wcscmp(Value, LongDate), "Chinese Gregorian date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestKoreanGregorianAbbreviatedMonths(void)
{
    static const WCHAR *const Locales[] = {L"ko", L"ko-KR", L"ko-KR-x-lab", L"ko-Hang-KR-x-lab"};
    static const SYSTEMTIME Date = {2024, 4, 0, 8};
    WCHAR Value[32];
    INT Size;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN, NULL, CAL_SABBREVMONTHNAME12,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == 3 && !wcscmp(Value, L"12"),
           "Korean abbreviated December %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Locales[i], 0, &Date, L"d MMM", Value, ARRAYSIZE(Value), NULL);
        ok(Size == 4 && !wcscmp(Value, L"8 4"), "Korean abbreviated April %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestJapaneseGregorianAbbreviatedMonths(void)
{
    static const WCHAR *const Locales[] = {L"ja", L"ja-JP", L"ja-JP-x-lab", L"ja-Jpan-JP-x-lab"};
    static const SYSTEMTIME Date = {2024, 4, 0, 8};
    WCHAR Value[32];
    INT Size;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetCalendarInfoEx(Locales[i], CAL_GREGORIAN, NULL, CAL_SABBREVMONTHNAME12,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == 3 && !wcscmp(Value, L"12"),
           "Japanese abbreviated December %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Locales[i], 0, &Date, L"d MMM", Value, ARRAYSIZE(Value), NULL);
        ok(Size == 4 && !wcscmp(Value, L"8 4"), "Japanese abbreviated April %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestEraCalendarAbbreviatedMonths(void)
{
    static const struct
    {
        const WCHAR *Name;
        CALID Calendar;
        const WCHAR *FullMonth;
    } Cases[] =
    {
        {L"ja-JP", CAL_JAPAN, L"1\x6708"},
        {L"ja-Jpan-JP-x-lab", CAL_JAPAN, L"1\x6708"},
        {L"ko-KR", CAL_KOREA, L"1\xc6d4"},
        {L"ko-Hang-KR-x-lab", CAL_KOREA, L"1\xc6d4"},
    };
    WCHAR Value[32];
    INT Size;
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetCalendarInfoEx(Cases[i].Name, Cases[i].Calendar, NULL, CAL_SABBREVMONTHNAME1,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == 2 && !wcscmp(Value, L"1"), "Era calendar %u abbreviated January returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetCalendarInfoEx(Cases[i].Name, Cases[i].Calendar, NULL,
                                 CAL_SABBREVMONTHNAME12 | CAL_RETURN_GENITIVE_NAMES,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == 3 && !wcscmp(Value, L"12"), "Era calendar %u abbreviated December returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetCalendarInfoEx(Cases[i].Name, Cases[i].Calendar, NULL, CAL_SMONTHNAME1,
                                 Value, ARRAYSIZE(Value), NULL);
        ok(Size == 3 && !wcscmp(Value, Cases[i].FullMonth), "Era calendar %u full January returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestSyntheticJapaneseAlternateDates(void)
{
    static const WCHAR *const Locales[] = {L"ja-JP-x-lab", L"ja-Jpan-JP-x-lab", L"ja-Jpan-x-lab", L"ja-Latn-JP"};
    static const SYSTEMTIME April = {2024, 4, 0, 8};
    static const SYSTEMTIME Reiwa = {2019, 5, 0, 1};
    static const WCHAR Short[] = L"\x4ee4\x548c" L"6\x5e74" L"4\x6708" L"8\x65e5";
    static const WCHAR First[] = L"\x4ee4\x548c\x5143\x5e74" L"5\x6708" L"1\x65e5";
    static const WCHAR Picture[] = L"\x4ee4\x548c 06 \x4ee4\x548c 4 8";
    WCHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Locales); ++i)
    {
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | DATE_SHORTDATE, &April,
                               NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(Short) && !wcscmp(Value, Short),
           "Synthetic Japanese short date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR | DATE_LONGDATE, &Reiwa,
                               NULL, Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(First) && !wcscmp(Value, First),
           "Synthetic Japanese first-year date %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetDateFormatEx(Locales[i], DATE_USE_ALT_CALENDAR, &April,
                               L"g yyy ggg MMM d", Value, ARRAYSIZE(Value), NULL);
        ok(Size == ARRAYSIZE(Picture) && !wcscmp(Value, Picture),
           "Synthetic Japanese custom picture %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

struct time_picture_sequence
{
    const WCHAR *const *Pictures;
    unsigned int Count, Index;
    BOOL Match;
};

static BOOL CALLBACK CaptureTimePicture(LPWSTR Picture, LPARAM Parameter)
{
    struct time_picture_sequence *Sequence = (void *)Parameter;

    if (Sequence->Index >= Sequence->Count || wcscmp(Picture, Sequence->Pictures[Sequence->Index]))
        Sequence->Match = FALSE;
    ++Sequence->Index;
    return TRUE;
}

static void TestLocaleTimeMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE Type;
        const WCHAR *Expected;
    } Fields[] =
    {
        {L"en-GB", LOCALE_S2359, L"PM"},
        {L"fr-FR", LOCALE_S1159, L""},
        {L"ko-KR", LOCALE_S2359, L"\xc624\xd6c4"},
        {L"zh-TW", LOCALE_STIMEFORMAT, L"tt hh:mm:ss"},
        {L"he-IL", LOCALE_STIMEFORMAT, L"HH:mm:ss"},
        {L"ar-SA", LOCALE_SSHORTTIME, L"hh:mm tt"},
        {L"fa-IR", LOCALE_S2359, L"\x0628.\x0638"},
    };
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Expected;
    } Defaults[] =
    {
        {L"ko-KR", L"\xc624\xd6c4 2:07:03"},
        {L"zh-TW", L"\x4e0b\x5348 02:07:03"},
        {L"fa-IR", L"02:07:03 \x0628.\x0638"},
    };
    static const WCHAR *const LongPictures[] = {L"h:mm:ss tt", L"hh:mm:ss tt", L"H:mm:ss", L"HH:mm:ss"};
    static const WCHAR *const ShortPictures[] = {L"H:mm", L"HH:mm", L"tt h:mm", L"tt hh:mm"};
    static const SYSTEMTIME Time = {2024, 4, 0, 8, 14, 7, 3};
    struct time_picture_sequence Long = {LongPictures, ARRAYSIZE(LongPictures), 0, TRUE};
    struct time_picture_sequence Short = {ShortPictures, ARRAYSIZE(ShortPictures), 0, TRUE};
    WCHAR Value[80];
    unsigned int i;
    INT Size;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Fields); ++i)
    {
        Size = GetLocaleInfoEx(Fields[i].Locale, Fields[i].Type | LOCALE_NOUSEROVERRIDE,
                               Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Fields[i].Expected) + 1 && !wcscmp(Value, Fields[i].Expected),
           "Locale time field %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    for (i = 0; i < ARRAYSIZE(Defaults); ++i)
    {
        Size = GetTimeFormatEx(Defaults[i].Locale, 0, &Time, NULL, Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Defaults[i].Expected) + 1 && !wcscmp(Value, Defaults[i].Expected),
           "Default time %u returned %d and %s.\n", i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
    Result = EnumTimeFormatsEx(CaptureTimePicture, L"en-US", 0, (LPARAM)&Long);
    ok(Result && Long.Match && Long.Index == Long.Count, "English long time enumeration returned %d, %u, %d.\n",
       Result, Long.Index, Long.Match);
    Result = EnumTimeFormatsEx(CaptureTimePicture, L"ja-JP", TIME_NOSECONDS, (LPARAM)&Short);
    ok(Result && Short.Match && Short.Index == Short.Count, "Japanese short time enumeration returned %d, %u, %d.\n",
       Result, Short.Index, Short.Match);
}

static void TestTimeSuppressionBufferSizes(void)
{
    static const struct
    {
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {TIME_NOSECONDS | TIME_NOTIMEMARKER, L"'prefix 'tt' after 'HH:mm:ss' suffix'", L"14:07"},
        {TIME_NOSECONDS, L"tt-mm-ss-HH", L"PM-0714"},
        {TIME_NOTIMEMARKER, L"HH:mm:ss 'a''b' tt", L"14:07:03"},
    };
    static const SYSTEMTIME Time = {2024, 4, 0, 8, 14, 7, 3};
    WCHAR Value[48];
    unsigned int i;
    INT Expected, Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Time, Cases[i].Picture, NULL, 0);
        ok(Size == Expected, "Suppressed time %u returned size %d, expected %d.\n", i, Size, Expected);
        Value[Expected] = 0xa5a5;
        Size = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Time, Cases[i].Picture, Value, Expected);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected),
           "Suppressed time %u returned %d and %s in the exact buffer.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        ok(Value[Expected] == 0xa5a5, "Suppressed time %u overwrote the buffer sentinel.\n", i);
        SetLastError(0xdeadbeef);
        Size = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Time, Cases[i].Picture, Value, Expected - 1);
        ok(!Size && GetLastError() == ERROR_INSUFFICIENT_BUFFER,
           "Suppressed time %u returned %d and error %lu for a short buffer.\n", i, Size, GetLastError());
    }
}

static void TestTimeSuppressionWhitespace(void)
{
    static const struct
    {
        DWORD Flags;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {TIME_NOTIMEMARKER, L"tt HH:mm:ss", L"14:07:03"},
        {TIME_NOSECONDS, L"HH:mm:ss 'UTC'", L"14:07"},
        {TIME_NOTIMEMARKER, L"HH tt mm ss tt HH", L"1407 0314"},
        {TIME_NOMINUTESORSECONDS, L"HH:mm:ss 'end' ", L"14"},
    };
    static const SYSTEMTIME Time = {2024, 4, 0, 8, 14, 7, 3};
    WCHAR Value[32];
    unsigned int i;
    INT Size, Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Time, Cases[i].Picture, NULL, 0);
        ok(Size == Expected, "Suppressed time whitespace %u returned size %d, expected %d.\n",
           i, Size, Expected);
        Size = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Time, Cases[i].Picture, Value, Expected);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected),
           "Suppressed time whitespace %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestEmptyTimeMarker(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
        WORD Hour;
    } Cases[] =
    {
        {L"fr-FR", L"HH:mm:ss tt", L"14:07:03", 14},
        {L"fr-FR", L"'prefix 'tt' after 'HH:mm:ss' suffix'", L" after 14:07:03 suffix", 14},
        {L"fr-FR-x-lab", L"HH 'before' tt 'after' mm", L"14 after 07", 14},
        {L"fr-FR", L"HH:mm:ss 'left' t 'right'", L"02:07:03 right", 2},
    };
    SYSTEMTIME Time = {2024, 4, 0, 8, 14, 7, 3};
    WCHAR Value[40];
    unsigned int i;
    INT Size, Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Time.wHour = Cases[i].Hour;
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetTimeFormatEx(Cases[i].Locale, 0, &Time, Cases[i].Picture, NULL, 0);
        ok(Size == Expected, "Empty time marker %u returned size %d, expected %d.\n",
           i, Size, Expected);
        Value[Expected] = 0xa5a5;
        Size = GetTimeFormatEx(Cases[i].Locale, 0, &Time, Cases[i].Picture, Value, Expected);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected),
           "Empty time marker %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        ok(Value[Expected] == 0xa5a5, "Empty time marker %u wrote past the terminator.\n", i);
    }
}

static void TestThreeLetterDateYear(void)
{
    static const struct
    {
        const WCHAR *Locale;
        DWORD Flags;
        SYSTEMTIME Date;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ja-JP", DATE_USE_ALT_CALENDAR, {1601, 1, 0, 1}, L"\x660e\x6cbb 1601 \x660e\x6cbb 1 1"},
        {L"ja-Jpan-JP-x-lab", 0, {2024, 4, 0, 8}, L"\x897f\x66a6 2024 \x897f\x66a6 4 8"},
        {L"en-US", 0, {2024, 4, 0, 8}, L"A.D. 2024 A.D. Apr 8"},
        {L"ja-JP-x-lab", DATE_USE_ALT_CALENDAR, {2024, 4, 0, 8}, L"\x4ee4\x548c 06 \x4ee4\x548c 4 8"},
    };
    WCHAR Value[80];
    unsigned int i;
    INT Size, Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Cases[i].Date,
                               L"g yyy ggg MMM d", Value, ARRAYSIZE(Value), NULL);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected),
           "Three-letter date year %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestRegionalTimeMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE Field;
        const WCHAR *Expected;
    } Fields[] =
    {
        {L"de-DE", LOCALE_S1159, L""},
        {L"ru-RU", LOCALE_STIMEFORMAT, L"H:mm:ss"},
        {L"es-MX", LOCALE_S2359, L"p. m."},
        {L"vi-VN", LOCALE_STIMEFORMAT, L"h:mm:ss tt"},
        {L"nl-NL", LOCALE_S1159, L""},
        {L"hi-IN", LOCALE_SSHORTTIME, L"HH:mm"},
    };
    static const SYSTEMTIME Morning = {2024, 4, 0, 8, 0, 5, 9};
    static const SYSTEMTIME Afternoon = {2024, 4, 0, 8, 14, 7, 3};
    WCHAR Value[80];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Fields); ++i)
    {
        Size = GetLocaleInfoEx(Fields[i].Locale, Fields[i].Field | LOCALE_NOUSEROVERRIDE,
                               Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Fields[i].Expected) + 1 && !wcscmp(Value, Fields[i].Expected),
           "Regional time field %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }

    Size = GetTimeFormatEx(L"es-MX", 0, &Morning, NULL, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(L"12:05:09 a. m.") && !wcscmp(Value, L"12:05:09 a. m."),
       "Mexican Spanish default time returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetTimeFormatEx(L"vi-VN", 0, &Afternoon, NULL, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(L"2:07:03 CH") && !wcscmp(Value, L"2:07:03 CH"),
       "Vietnamese default time returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
}

static void TestUserTimePicture(void)
{
    static const SYSTEMTIME Time = {2024, 4, 0, 8, 14, 7, 3};
    static const WCHAR Long[] = L"probe 14:07:03";
    static const WCHAR Short[] = L"short 14-07";
    static const WCHAR Hour[] = L"short 14";
    WCHAR SavedLong[80], SavedShort[80], OldShort[80], Default[80], Value[80];
    INT Size, LongSize, ShortSize, OldShortSize, DefaultSize;

    LongSize = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STIMEFORMAT, SavedLong, ARRAYSIZE(SavedLong));
    ShortSize = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTTIME, SavedShort, ARRAYSIZE(SavedShort));
    ok(LongSize > 0 && ShortSize > 0, "Could not read the user time pictures.\n");
    if (!LongSize || !ShortSize) return;

    Size = GetTimeFormatEx(NULL, 0, &Time, NULL, Value, ARRAYSIZE(Value));
    ok(Size > 0, "Could not read the original default time.\n");
    OldShortSize = GetTimeFormatEx(NULL, TIME_NOSECONDS, &Time, NULL, OldShort, ARRAYSIZE(OldShort));
    ok(OldShortSize > 0, "Could not read the original short time.\n");
    DefaultSize = GetTimeFormatEx(NULL, TIME_NOSECONDS | LOCALE_NOUSEROVERRIDE,
                                  &Time, NULL, Default, ARRAYSIZE(Default));
    ok(DefaultSize > 0, "Could not read the short time without user overrides.\n");

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STIMEFORMAT, L"'probe' HH:mm:ss"),
       "Could not change the long time picture.\n");
    Size = GetTimeFormatEx(NULL, 0, &Time, NULL, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(Long) && !wcscmp(Value, Long),
       "Updated long time returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetTimeFormatEx(NULL, TIME_NOTIMEMARKER, &Time, NULL, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(Long) && !wcscmp(Value, Long),
       "Updated long time without a marker returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetTimeFormatEx(NULL, TIME_NOSECONDS, &Time, NULL, Value, ARRAYSIZE(Value));
    ok(Size == OldShortSize && Size > 0 && !wcscmp(Value, OldShort),
       "Short time changed after setting the long picture.\n");

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTTIME, L"'short' HH-mm"),
       "Could not change the short time picture.\n");
    Size = GetTimeFormatEx(NULL, TIME_NOSECONDS, &Time, NULL, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(Short) && !wcscmp(Value, Short),
       "Updated short time returned %d and %s.\n", Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetTimeFormatEx(NULL, TIME_NOMINUTESORSECONDS, &Time, NULL, Value, ARRAYSIZE(Value));
    ok(Size == ARRAYSIZE(Hour) && !wcscmp(Value, Hour),
       "Updated short time without minutes returned %d and %s.\n",
       Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    Size = GetTimeFormatEx(NULL, TIME_NOSECONDS | LOCALE_NOUSEROVERRIDE, &Time, NULL, Value, ARRAYSIZE(Value));
    ok(Size == DefaultSize && Size > 0 && !wcscmp(Value, Default),
       "Short time without user overrides changed.\n");

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STIMEFORMAT, SavedLong), "Could not restore the long time picture.\n");
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTTIME, SavedShort), "Could not restore the short time picture.\n");
}

static void TestUserTimeMarkers(void)
{
    static const SYSTEMTIME Morning = {2024, 4, 0, 8, 2, 7, 3};
    static const SYSTEMTIME Afternoon = {2024, 4, 0, 8, 14, 7, 3};
    static const WCHAR *const AM[] = {L"early", L"sun"};
    static const WCHAR *const PM[] = {L"late", L"eve"};
    WCHAR SavedAM[80], SavedPM[80], Default[80], Value[80];
    INT Size, SavedAMSize, SavedPMSize, DefaultSize;
    BOOL SetAM, SetPM;
    unsigned int i;

    SavedAMSize = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_S1159, SavedAM, ARRAYSIZE(SavedAM));
    SavedPMSize = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_S2359, SavedPM, ARRAYSIZE(SavedPM));
    ok(SavedAMSize > 0 && SavedPMSize > 0, "Could not read the user time markers.\n");
    if (!SavedAMSize || !SavedPMSize) return;

    DefaultSize = GetTimeFormatEx(NULL, LOCALE_NOUSEROVERRIDE, &Afternoon,
                                  NULL, Default, ARRAYSIZE(Default));
    ok(DefaultSize > 0, "Could not read the time without user overrides.\n");
    Size = GetTimeFormatEx(NULL, 0, &Afternoon, L"tt", Value, ARRAYSIZE(Value));
    ok(Size > 0, "Could not read the original PM marker.\n");

    for (i = 0; i < ARRAYSIZE(AM); ++i)
    {
        SetAM = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_S1159, AM[i]);
        SetPM = SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_S2359, PM[i]);
        ok(SetAM && SetPM, "Could not set the user time markers for step %u.\n", i);
        if (!SetAM || !SetPM) break;

        Size = GetTimeFormatEx(NULL, 0, &Morning, L"t", Value, ARRAYSIZE(Value));
        ok(Size == 2 && Value[0] == AM[i][0] && Value[1] == 0,
           "User AM marker %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetTimeFormatEx(NULL, 0, &Afternoon, L"tt", Value, ARRAYSIZE(Value));
        ok(Size == wcslen(PM[i]) + 1 && !wcscmp(Value, PM[i]),
           "User PM marker %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        Size = GetTimeFormatEx(NULL, LOCALE_NOUSEROVERRIDE, &Afternoon, NULL, Value, ARRAYSIZE(Value));
        ok(Size > 0 && Size == DefaultSize && !wcscmp(Value, Default),
           "Time without user overrides changed at step %u.\n", i);
    }

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_S1159, SavedAM), "Could not restore the AM marker.\n");
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_S2359, SavedPM), "Could not restore the PM marker.\n");
}

static void TestShortestTimeMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE Field;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"fr-FR", LOCALE_SSHORTESTAM, L"AM"},
        {L"ja-JP", LOCALE_SSHORTESTPM, L"\x5348\x5f8c"},
        {L"ko-KR", LOCALE_SSHORTESTPM, L"\xc624\xd6c4"},
        {L"ar-SA", LOCALE_SSHORTESTAM, L"\x0635"},
        {L"zh-CN", LOCALE_SSHORTESTPM, L"\x4e0b\x5348"},
        {L"hi-IN", LOCALE_SSHORTESTAM, L"am"},
        {L"ru-RU", LOCALE_SSHORTESTPM, L"PM"},
        {L"es-MX", LOCALE_SSHORTESTPM, L"p"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetLocaleInfoEx(Cases[i].Locale, Cases[i].Field | LOCALE_NOUSEROVERRIDE,
                               Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Shortest time marker field %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestThreeLetterTimeMarker(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
        DWORD Flags;
    } Cases[] =
    {
        {L"en-US", L"HH:mm ttt", L"14:07 p", 0},
        {L"fr-FR", L"HH:mm ttt", L"14:07 PM", 0},
        {L"es-ES", L"ttt", L"p", 0},
        {L"fa-IR", L"ttt", L"\x0628", 0},
        {L"en-US", L"tttt", L"PM", 0},
        {L"en-US", L"HH:mm ttt", L"14:07", TIME_NOTIMEMARKER},
    };
    static const SYSTEMTIME Time = {2024, 4, 0, 8, 14, 7, 3};
    WCHAR Value[24];
    unsigned int i;
    INT Size, Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetTimeFormatEx(Cases[i].Locale, Cases[i].Flags, &Time, Cases[i].Picture, NULL, 0);
        ok(Size == Expected, "Time marker picture %u returned size %d, expected %d.\n",
           i, Size, Expected);
        Size = GetTimeFormatEx(Cases[i].Locale, Cases[i].Flags, &Time, Cases[i].Picture, Value, Expected);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected),
           "Time marker picture %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestRegionalShortestMarkers(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE Field;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"fr-CH", LOCALE_SSHORTESTPM, L"PM"},
        {L"sv-SE", LOCALE_SSHORTESTAM, L"fm"},
        {L"uk-UA", LOCALE_SSHORTESTPM, L"\x043f\x043f"},
        {L"ar-MA", LOCALE_SSHORTESTAM, L"\x0635"},
        {L"ps-AF", LOCALE_SSHORTESTAM, L"a"},
        {L"te-IN", LOCALE_SSHORTESTPM, L"\x0c38\x0c3e"},
        {L"my-MM", LOCALE_SSHORTESTPM, L"\x100a\x1014\x1031"},
        {L"zh-TW", LOCALE_SSHORTESTPM, L"\x4e0b\x5348"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Size = GetLocaleInfoEx(Cases[i].Locale, Cases[i].Field | LOCALE_NOUSEROVERRIDE,
                               Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Regional shortest marker %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestTimeComponentBounds(void)
{
    static const struct
    {
        SYSTEMTIME Time;
        DWORD Flags;
        const WCHAR *Expected;
    } Cases[] =
    {
        {{2024, 4, 0, 8,  0,  0,  0,    0}, 0, L"00:00:00"},
        {{2024, 4, 0, 8, 23, 59, 59,  999}, 0, L"23:59:59"},
        {{2024, 4, 0, 8, 24,  0,  0,    0}, 0, NULL},
        {{2024, 4, 0, 8, 24, 59, 59,  999}, 0, NULL},
        {{2024, 4, 0, 8, 25,  0,  0,    0}, 0, NULL},
        {{2024, 4, 0, 8, 12, 60,  0,    0}, TIME_NOMINUTESORSECONDS, NULL},
        {{2024, 4, 0, 8, 12,  0, 60,    0}, 0, L"12:00:60"},
        {{2024, 4, 0, 8, 12,  0, 60,    0}, TIME_NOSECONDS, L"12:00"},
        {{2024, 4, 0, 8, 12,  0, 61,    0}, TIME_NOSECONDS, NULL},
        {{2024, 4, 0, 8, 12,  0,  0, 1000}, 0, NULL},
        {{   0, 0, 9, 0, 12,  7,  3,    0}, 0, L"12:07:03"},
    };
    static const SYSTEMTIME LeapSecond = {2024, 4, 0, 8, 23, 59, 60, 999};
    WCHAR Wide[9];
    CHAR Ansi[9];
    DWORD Error;
    unsigned int i;
    INT Result, Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = Cases[i].Expected ? wcslen(Cases[i].Expected) + 1 : 0;
        SetLastError(0xdeadbeef);
        Result = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Cases[i].Time, L"HH:mm:ss", NULL, 0);
        Error = GetLastError();
        ok(Result == Expected && Error == (Expected ? 0xdeadbeef : ERROR_INVALID_PARAMETER),
           "Time component case %u returned size %d (error %lu), expected %d.\n",
           i, Result, Error, Expected);

        SetLastError(0xdeadbeef);
        Result = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Cases[i].Time, L"HH:mm:ss",
                                 Wide, Expected ? Expected : ARRAYSIZE(Wide));
        Error = GetLastError();
        ok(Result == Expected && (Expected ? !wcscmp(Wide, Cases[i].Expected) :
                                             Error == ERROR_INVALID_PARAMETER),
           "Time component case %u returned %d and %s (error %lu).\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Wide) : "(none)", Error);
    }

    Result = GetTimeFormatW(0x0409, 0, &LeapSecond, L"HH:mm:ss", Wide, ARRAYSIZE(Wide));
    ok(Result == ARRAYSIZE(Wide) && !wcscmp(Wide, L"23:59:60"),
       "GetTimeFormatW returned %d and %s for second 60.\n",
       Result, Result > 0 ? wine_dbgstr_w(Wide) : "(none)");
    Result = GetTimeFormatA(0x0409, 0, &LeapSecond, "HH:mm:ss", Ansi, ARRAYSIZE(Ansi));
    ok(Result == ARRAYSIZE(Ansi) && !strcmp(Ansi, "23:59:60"),
       "GetTimeFormatA returned %d and %s for second 60.\n",
       Result, Result > 0 ? wine_dbgstr_a(Ansi) : "(none)");
}

static void TestQuotedTerminalTimeField(void)
{
    static const struct
    {
        const WCHAR *Picture;
        const WCHAR *Expected;
        DWORD Flags;
    } Cases[] =
    {
        {L"HH ':' mm", L"14:", TIME_NOMINUTESORSECONDS},
        {L"HH:mm':'ss'!'", L"14:07:", TIME_NOSECONDS},
        {L"'prefix 'mm", L"prefix ", TIME_NOMINUTESORSECONDS},
        {L"HH'foo''bar'mm", L"14foobar", TIME_NOMINUTESORSECONDS},
        {L"H'\x6642' m'\x5206's", L"14\x6642 7\x5206", TIME_NOSECONDS},
        {L"HH'foo'...mm", L"14foo", TIME_NOMINUTESORSECONDS},
        {L"HH'foo''bar'mm", L"14foo'bar07", 0},
        {L"HH mm", L"14", TIME_NOMINUTESORSECONDS},
    };
    static const SYSTEMTIME Time = {2024, 4, 0, 8, 14, 7, 3};
    WCHAR Value[24];
    unsigned int i;
    INT Size, Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Time, Cases[i].Picture, NULL, 0);
        ok(Size == Expected, "Quoted time case %u returned size %d, expected %d.\n",
           i, Size, Expected);
        Size = GetTimeFormatEx(L"en-US", Cases[i].Flags, &Time, Cases[i].Picture, Value, Expected);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected),
           "Quoted time case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestExpandedRegionalTimeMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE Field;
        const WCHAR *Expected;
    } Fields[] =
    {
        {L"en-AU", LOCALE_S1159, L"AM"},
        {L"en-IN", LOCALE_STIMEFORMAT, L"HH:mm:ss"},
        {L"es-419", LOCALE_S2359, L"p.\x202fm."},
        {L"da-DK", LOCALE_SSHORTTIME, L"HH:mm"},
        {L"zh-HK", LOCALE_STIMEFORMAT, L"H:mm:ss"},
        {L"nl-BE", LOCALE_SSHORTTIME, L"H:mm"},
    };
    static const struct
    {
        const WCHAR *Locale;
        DWORD Flags;
        WORD Hour;
        const WCHAR *Expected;
    } Times[] =
    {
        {L"fr-CA", 0, 14, L"14:07:03"},
        {L"ar-IQ", 0, 14, L"02:07:03 \x0645"},
        {L"en-AU", TIME_NOSECONDS, 14, L"2:07 PM"},
        {L"nl-BE", TIME_NOSECONDS, 0, L"0:07"},
        {L"km-KH", TIME_NOSECONDS, 0, L"0:07"},
        {L"da-DK", 0, 0, L"00:07:03"},
    };
    SYSTEMTIME Time = {2024, 4, 0, 8, 0, 7, 3};
    WCHAR Value[48];
    unsigned int i;
    INT Size;

    for (i = 0; i < ARRAYSIZE(Fields); ++i)
    {
        Size = GetLocaleInfoEx(Fields[i].Locale, Fields[i].Field | LOCALE_NOUSEROVERRIDE,
                               Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Fields[i].Expected) + 1 && !wcscmp(Value, Fields[i].Expected),
           "Regional time metadata case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }

    for (i = 0; i < ARRAYSIZE(Times); ++i)
    {
        Time.wHour = Times[i].Hour;
        Size = GetTimeFormatEx(Times[i].Locale, Times[i].Flags, &Time, NULL, Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Times[i].Expected) + 1 && !wcscmp(Value, Times[i].Expected),
           "Regional default time case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestDurationFieldFormatting(void)
{
    static const struct
    {
        ULONGLONG Ticks;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {0, L"ddd:hhh:mmm:sss", L"000:000:000:000"},
        {3450000000ULL, L"hhhh:ssss", L"0000:0045"},
        {12195122470000ULL, L"d:mm:ss", L"14:45:12"},
        {12195122470000ULL, L"ss", L"1219512"},
        {123, L"fffffff", L"0000123"},
        {123, L"ffffffffff", L"000012300"},
        {51234567, L"s.ffffffffffff", L"5.123456700"},
    };
    WCHAR Value[40];
    unsigned int i;
    INT Size, Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = wcslen(Cases[i].Expected) + 1;
        Size = GetDurationFormatEx(L"en-US", 0, NULL, Cases[i].Ticks, Cases[i].Picture, NULL, 0);
        ok(Size == Expected, "Duration field case %u returned size %d, expected %d.\n",
           i, Size, Expected);
        Size = GetDurationFormatEx(L"en-US", 0, NULL, Cases[i].Ticks, Cases[i].Picture, Value, Expected);
        ok(Size == Expected && !wcscmp(Value, Cases[i].Expected),
           "Duration field case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestRegionalDurationPictures(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"en-US", L"h:mm:ss", L"0:05:45"},
        {L"fr-CA", L"hh:mm:ss", L"00:05:45"},
        {L"id-ID", L"h.mm.ss", L"0.05.45"},
        {L"da-DK", L"hh:mm:ss", L"00:05:45"},
        {L"he-IL", L"hh:mm:ss", L"00:05:45"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Result = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SDURATION | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Picture) + 1 && !wcscmp(Value, Cases[i].Picture),
           "Duration picture case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL,
                                     NULL, Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Default duration case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestDurationParentPictures(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"zu-ZA", L"h:mm:ss", L"0:05:45"},
        {L"prs-AF", L"h:mm:ss", L"0:05:45"},
        {L"bn-IN", L"hh.mm.ss", L"00.05.45"},
        {L"ko-KR", L"h:mm:ss", L"0:05:45"},
        {L"fa-IR", L"hh:mm:ss", L"00:05:45"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Result = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SDURATION | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Picture) + 1 && !wcscmp(Value, Cases[i].Picture),
           "Duration picture case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL,
                                     NULL, Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Default duration case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestSyntheticDurationLocales(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"en-US-x-lab", NULL, L"0:05:45"},
        {L"id-ID-x-lab", NULL, L"0.05.45"},
        {L"prs-AF-x-lab", NULL, L"0:05:45"},
        {L"zz-ZZ", NULL, L"00:05:45"},
        {L"fr-FR-x-demo", L"ss", L"345"},
        {L"xx-invalid", L"hh:mm:ss", NULL},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Size, Expected;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Expected = Cases[i].Expected ? wcslen(Cases[i].Expected) + 1 : 0;
        SetLastError(0xdeadbeef);
        Size = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL, Cases[i].Picture, NULL, 0);
        Error = GetLastError();
        ok(Size == Expected && Error == (Expected ? 0xdeadbeef : ERROR_INVALID_PARAMETER),
           "Synthetic duration case %u returned size %d (error %lu), expected %d.\n",
           i, Size, Error, Expected);

        SetLastError(0xdeadbeef);
        Size = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL, Cases[i].Picture,
                                   Value, Expected ? Expected : ARRAYSIZE(Value));
        Error = GetLastError();
        ok(Size == Expected && (Expected ? !wcscmp(Value, Cases[i].Expected) : Error == ERROR_INVALID_PARAMETER),
           "Synthetic duration case %u returned %d and %s (error %lu).\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)", Error);
    }
}

static void TestDurationNeutralHours(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"aa", L"h:mm:ss", L"0:05:45"},
        {L"agq", L"h:mm:ss", L"0:05:45"},
        {L"fil", L"h:mm:ss", L"0:05:45"},
        {L"ii", L"h:mm:ss", L"0:05:45"},
        {L"mg", L"h:mm:ss", L"0:05:45"},
        {L"twq", L"h:mm:ss", L"0:05:45"},
        {L"en-US", L"h:mm:ss", L"0:05:45"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Result = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SDURATION | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Picture) + 1 && !wcscmp(Value, Cases[i].Picture),
           "Duration picture case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL,
                                     NULL, Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Default duration case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestDurationPicturePunctuation(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"bew", L"hh:mm:ss", L"00:05:45"},
        {L"bg", L"hh:mm:ss", L"00:05:45"},
        {L"da", L"hh:mm:ss", L"00:05:45"},
        {L"he", L"hh:mm:ss", L"00:05:45"},
        {L"hy", L"hh:mm:ss", L"00:05:45"},
        {L"id", L"h.mm.ss", L"0.05.45"},
        {L"jv", L"h.mm.ss", L"0.05.45"},
        {L"kl", L"hh:mm:ss:fff", L"00:05:45:000"},
        {L"mr", L"hh:mm:ss", L"00:05:45"},
        {L"nds", L"h:mm:ss", L"0:05:45"},
        {L"oc", L"h'h'mm'h'ss", L"0h05h45"},
        {L"si", L"h.mm.ss", L"0.05.45"},
        {L"smn", L"h:mm:ss", L"0:05:45"},
        {L"su", L"h.mm.ss", L"0.05.45"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Result = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SDURATION | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Picture) + 1 && !wcscmp(Value, Cases[i].Picture),
           "Duration picture case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL,
                                     NULL, Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Default duration case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestDurationRegionHours(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"aa-DJ", L"h:mm:ss", L"0:05:45"},
        {L"de-LI", L"h:mm:ss", L"0:05:45"},
        {L"en-KY", L"h:mm:ss", L"0:05:45"},
        {L"es-CR", L"h:mm:ss", L"0:05:45"},
        {L"fr-GP", L"h:mm:ss", L"0:05:45"},
        {L"kgp-BR", L"h:mm:ss", L"0:05:45"},
        {L"nb-SJ", L"h:mm:ss", L"0:05:45"},
        {L"sd-Deva", L"h:mm:ss", L"0:05:45"},
        {L"tzm-Latn-DZ", L"h:mm:ss", L"0:05:45"},
        {L"en-US", L"h:mm:ss", L"0:05:45"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Result = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SDURATION | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Picture) + 1 && !wcscmp(Value, Cases[i].Picture),
           "Duration picture case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL,
                                     NULL, Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Default duration case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestDurationRegionLiterals(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"bew-ID", L"hh:mm:ss", L"00:05:45"},
        {L"da-GL", L"h.mm.ss", L"0.05.45"},
        {L"en-DK", L"h.mm.ss", L"0.05.45"},
        {L"en-ID", L"h:mm:ss", L"0:05:45"},
        {L"iu-Cans", L"h:mm:ss:ff", L"0:05:45:00"},
        {L"iu-Cans-CA", L"h:mm:ss:ff", L"0:05:45:00"},
        {L"jv-Latn", L"h.mm.ss", L"0.05.45"},
        {L"jv-Latn-ID", L"h.mm.ss", L"0.05.45"},
        {L"kl-GL", L"hh:mm:ss:fff", L"00:05:45:000"},
        {L"ko-KP", L"h:mm:ss", L"0:05:45"},
        {L"ms-ID", L"h.mm.ss", L"0.05.45"},
        {L"nds-DE", L"h:mm:ss", L"0:05:45"},
        {L"nds-NL", L"h:mm:ss", L"0:05:45"},
        {L"oc-FR", L"h'h'mm'h'ss", L"0h05h45"},
        {L"smn-FI", L"h:mm:ss", L"0:05:45"},
        {L"su-Latn", L"h.mm.ss", L"0.05.45"},
        {L"su-Latn-ID", L"h.mm.ss", L"0.05.45"},
        {L"sv-FI", L"h.mm.ss", L"0.05.45"},
    };
    WCHAR Value[32];
    unsigned int i;
    INT Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Result = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SDURATION | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Picture) + 1 && !wcscmp(Value, Cases[i].Picture),
           "Duration picture case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetDurationFormatEx(Cases[i].Locale, 0, NULL, 3450000000ULL,
                                     NULL, Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Cases[i].Expected) + 1 && !wcscmp(Value, Cases[i].Expected),
           "Default duration case %u returned %d and %s.\n",
           i, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestRegionalShortestLabelsWide(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Am;
        const WCHAR *Pm;
    } Cases[] =
    {
        {L"ar-DJ", L"\x0635", L"\x0645"},
        {L"ko-KP", L"\xc624\xc804", L"\xc624\xd6c4"},
        {L"mi", L"AM", L"PM"},
        {L"sah", L"\x042d\x0418", L"\x042d\x041a"},
        {L"uz-Cyrl", L"\x0422\x041e", L"\x0422\x041a"},
        {L"zh-MO", L"\x4e0a\x5348", L"\x4e0b\x5348"},
        {L"fr-FR", L"AM", L"PM"},
    };
    static const LCTYPE Kinds[] = { LOCALE_SSHORTESTAM, LOCALE_SSHORTESTPM };
    SYSTEMTIME Time = {2026, 1, 0, 1, 1, 4, 59, 0};
    WCHAR Value[32];
    unsigned int i, j;
    INT Result;
    const WCHAR *Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    for (j = 0; j < ARRAYSIZE(Kinds); ++j)
    {
        Expected = j ? Cases[i].Pm : Cases[i].Am;
        Time.wHour = j ? 17 : 1;
        Result = GetLocaleInfoEx(Cases[i].Locale, Kinds[j] | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
           "Shortest marker metadata case %u,%u returned %d and %s.\n",
           i, j, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetTimeFormatEx(Cases[i].Locale, 0, &Time, L"ttt", Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
           "Shortest time marker case %u,%u returned %d and %s.\n",
           i, j, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestRegionalRegularLabelsWide(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Am;
        const WCHAR *Pm;
    } Cases[] =
    {
        {L"arn", L"", L""},
        {L"ko-KP", L"\xc624\xc804", L"\xc624\xd6c4"},
        {L"tt", L"", L""},
        {L"quc", L"a.m.", L"p.m."},
        {L"mi", L"AM", L"PM"},
        {L"en-ZM", L"am", L"pm"},
        {L"en-US", L"AM", L"PM"},
    };
    static const LCTYPE Kinds[] = { LOCALE_S1159, LOCALE_S2359 };
    SYSTEMTIME Time = {2026, 1, 0, 1, 1, 4, 59, 0};
    WCHAR Value[32];
    unsigned int i, j;
    INT Result;
    const WCHAR *Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    for (j = 0; j < ARRAYSIZE(Kinds); ++j)
    {
        Expected = j ? Cases[i].Pm : Cases[i].Am;
        Time.wHour = j ? 17 : 1;
        Result = GetLocaleInfoEx(Cases[i].Locale, Kinds[j] | LOCALE_NOUSEROVERRIDE,
                                 Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
           "Regular marker metadata case %u,%u returned %d and %s.\n",
           i, j, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
        Result = GetTimeFormatEx(Cases[i].Locale, 0, &Time, L"tt", Value, ARRAYSIZE(Value));
        ok(Result == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
           "Regular time marker case %u,%u returned %d and %s.\n",
           i, j, Result, Result > 0 ? wine_dbgstr_w(Value) : "(none)");
    }
}

static void TestRegionalLongTimeSequences(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Am;
        const WCHAR *Pm;
        unsigned int Count;
        const WCHAR *Pictures[6];
    } Cases[] =
    {
        {L"aa", L"\x0031\x003a\x0030\x0034\x003a\x0035\x0039\x202f\x0073\x0061\x0061\x006b\x0075", L"\x0035\x003a\x0030\x0034\x003a\x0035\x0039\x202f\x0063\x0061\x0072\x0072\x0061", 2, {L"\x0068\x003a\x006d\x006d\x003a\x0073\x0073\x202f\x0074\x0074", L"HH:mm:ss"}},
        {L"csw", L"01:04:59", L"17:04:59", 1, {L"HH:mm:ss"}},
        {L"ff-Latn-SN", L"01:04:59", L"17:04:59", 2, {L"HH:mm:ss", L"H:mm:ss"}},
        {L"kok-Latn-IN", L"01:04:59", L"17:04:59", 4, {L"HH:mm:ss", L"H:mm:ss", L"tt hh:mm:ss", L"tt h:mm:ss"}},
        {L"or", L"01:04:59", L"17:04:59", 4, {L"HH:mm:ss", L"H:mm:ss", L"tt hh:mm:ss", L"tt h:mm:ss"}},
        {L"st-LS", L"\x0031\x003a\x0030\x0034\x003a\x0035\x0039\x202f\x0041\x004d", L"\x0035\x003a\x0030\x0034\x003a\x0035\x0039\x202f\x0050\x004d", 2, {L"\x0068\x003a\x006d\x006d\x003a\x0073\x0073\x202f\x0074\x0074", L"HH:mm:ss"}},
        {L"en-US", L"1:04:59 AM", L"5:04:59 PM", 4, {L"h:mm:ss tt", L"hh:mm:ss tt", L"H:mm:ss", L"HH:mm:ss"}},
    };
    SYSTEMTIME Time = {2026, 1, 0, 1, 1, 4, 59, 0};
    WCHAR Value[160];
    unsigned int i, j;
    INT Size;
    BOOL Result;
    const WCHAR *Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct time_picture_sequence Sequence = {Cases[i].Pictures, Cases[i].Count, 0, TRUE};

        Expected = Cases[i].Pictures[0];
        Size = GetLocaleInfoEx(Cases[i].Locale, LOCALE_STIMEFORMAT | LOCALE_NOUSEROVERRIDE,
                               Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
           "Time picture case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        for (j = 0; j < 2; ++j)
        {
            Time.wHour = j ? 17 : 1;
            Expected = j ? Cases[i].Pm : Cases[i].Am;
            Size = GetTimeFormatEx(Cases[i].Locale, 0, &Time, NULL, Value, ARRAYSIZE(Value));
            ok(Size == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
               "Default time case %u,%u returned %d and %s.\n",
               i, j, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        }
        Result = EnumTimeFormatsEx(CaptureTimePicture, Cases[i].Locale, 0, (LPARAM)&Sequence);
        ok(Result && Sequence.Match && Sequence.Index == Sequence.Count,
           "Time picture sequence %u returned %d, %u entries and match %d.\n",
           i, Result, Sequence.Index, Sequence.Match);
    }
}

static void TestRegionalShortTimeSequences(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Am;
        const WCHAR *Pm;
        unsigned int Count;
        const WCHAR *Pictures[6];
    } Cases[] =
    {
        {L"aa", L"\x0031\x003a\x0030\x0034\x202f\x0073\x0061\x0061\x006b\x0075", L"\x0035\x003a\x0030\x0034\x202f\x0063\x0061\x0072\x0072\x0061", 2, {L"\x0068\x003a\x006d\x006d\x202f\x0074\x0074", L"HH:mm"}},
        {L"cop-EG", L"01:04", L"17:04", 4, {L"HH:mm", L"hh:mm tt", L"H:mm", L"h:mm tt"}},
        {L"fr-TD", L"\x0031\x003a\x0030\x0034\x202f\x0041\x004d", L"\x0035\x003a\x0030\x0034\x202f\x0050\x004d", 2, {L"\x0068\x003a\x006d\x006d\x202f\x0074\x0074", L"HH:mm"}},
        {L"ku-Latn-IQ", L"\x0030\x0031\x003a\x0030\x0034\x0020\x067e\x002e\x0646", L"\x0030\x0035\x003a\x0030\x0034\x0020\x062f\x002e\x0646", 2, {L"hh:mm tt", L"HH:mm"}},
        {L"pa-IN", L"\x0a38\x0a35\x0a47\x0a30\x0020\x0030\x0031\x003a\x0030\x0034", L"\x0a36\x0a3e\x0a2e\x0020\x0030\x0035\x003a\x0030\x0034", 4, {L"tt hh:mm", L"tt h:mm", L"H:mm", L"HH:mm"}},
        {L"sv-AX", L"01:04", L"17:04", 2, {L"HH:mm", L"HH.mm"}},
        {L"en-US", L"1:04 AM", L"5:04 PM", 4, {L"h:mm tt", L"hh:mm tt", L"H:mm", L"HH:mm"}},
    };
    SYSTEMTIME Time = {2026, 1, 0, 1, 1, 4, 59, 0};
    WCHAR Value[160];
    unsigned int i, j;
    INT Size;
    BOOL Result;
    const WCHAR *Expected;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct time_picture_sequence Sequence = {Cases[i].Pictures, Cases[i].Count, 0, TRUE};

        Expected = Cases[i].Pictures[0];
        Size = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SSHORTTIME | LOCALE_NOUSEROVERRIDE,
                               Value, ARRAYSIZE(Value));
        ok(Size == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
           "Time picture case %u returned %d and %s.\n",
           i, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        for (j = 0; j < 2; ++j)
        {
            Time.wHour = j ? 17 : 1;
            Expected = j ? Cases[i].Pm : Cases[i].Am;
            Size = GetTimeFormatEx(Cases[i].Locale, TIME_NOSECONDS, &Time, NULL, Value, ARRAYSIZE(Value));
            ok(Size == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
               "Default time case %u,%u returned %d and %s.\n",
               i, j, Size, Size > 0 ? wine_dbgstr_w(Value) : "(none)");
        }
        Result = EnumTimeFormatsEx(CaptureTimePicture, Cases[i].Locale, TIME_NOSECONDS, (LPARAM)&Sequence);
        ok(Result && Sequence.Match && Sequence.Index == Sequence.Count,
           "Time picture sequence %u returned %d, %u entries and match %d.\n",
           i, Result, Sequence.Index, Sequence.Match);
    }
}

struct gregorian_date_picture_sequence
{
    const WCHAR *const *Pictures;
    unsigned int Count;
    unsigned int Index;
    BOOL Match;
};

static BOOL CALLBACK CaptureRegionalDatePicture(WCHAR *Picture, CALID Calendar, LPARAM Parameter)
{
    struct gregorian_date_picture_sequence *Sequence = (struct gregorian_date_picture_sequence *)Parameter;

    if (Calendar != CAL_GREGORIAN)
        return TRUE;
    if (Sequence->Index >= Sequence->Count || wcscmp(Picture, Sequence->Pictures[Sequence->Index]))
        Sequence->Match = FALSE;
    ++Sequence->Index;
    return TRUE;
}

static void TestRegionalGregorianShortDates(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *ExpectedDate;
        unsigned int Count;
        const WCHAR *Pictures[7];
    } Cases[] =
    {
        {L"az", L"17.04.2026", 3, {L"dd.MM.yyyy", L"dd.MM.yy", L"d MMM yyyy"}},
        {L"bn", L"17/4/2026", 3, {L"d/M/yyyy", L"d/M/yy", L"d MMM, yyyy"}},
        {L"ccp", L"17/4/2026", 3, {L"d/M/yyyy", L"d/M/yy", L"d MMM, yyyy"}},
        {L"dje", L"17/4/2026", 2, {L"d/M/yyyy", L"d MMM, yyyy"}},
        {L"en", L"4/17/2026", 7, {L"M/d/yyyy", L"M/d/yy", L"MM/dd/yy", L"MM/dd/yyyy", L"yy/MM/dd", L"yyyy-MM-dd", L"dd-MMM-yy"}},
        {L"kk", L"17.04.2026", 3, {L"dd.MM.yyyy", L"dd.MM.yy", L"\x0079\x0079\x0079\x0079\x202f\x0027\x0436\x0027\x002e\x0020\x0064\x0064\x0020\x004d\x004d\x004d"}},
        {L"pt-MO", L"17/04/2026", 2, {L"dd/MM/yyyy", L"dd/MM/yy"}},
        {L"ak-GH", L"2026/04/17", 3, {L"yyyy/MM/dd", L"yy/MM/dd", L"yyyy MMM d"}},
        {L"am-ET", L"17/04/2026", 2, {L"dd/MM/yyyy", L"d MMM yyyy"}},
        {L"ba-RU", L"17.04.26", 2, {L"dd.MM.yy", L"yyyy-MM-dd"}},
        {L"it-CH", L"17.04.2026", 3, {L"dd.MM.yyyy", L"dd.MM.yy", L"d MMM yyyy"}},
        {L"wa-BE", L"04/17/2026", 2, {L"MM/dd/yyyy", L"yyyy-MM-dd"}},
        {L"bem-ZM", L"17/04/2026", 2, {L"dd/MM/yyyy", L"d MMM yyyy"}},
        {L"de-DE", L"17.04.2026", 4, {L"dd.MM.yyyy", L"dd.MM.yy", L"yyyy-MM-dd", L"dd. MMM. yyyy"}},
        {L"af-ZA", L"2026-04-17", 2, {L"yyyy-MM-dd", L"dd MMM yyyy"}},
        {L"fr-FR", L"17/04/2026", 5, {L"dd/MM/yyyy", L"dd/MM/yy", L"dd.MM.yy", L"dd-MM-yy", L"yyyy-MM-dd"}},
        {L"ast-ES", L"17/4/2026", 3, {L"d/M/yyyy", L"d/M/yy", L"d MMM yyyy"}},
        {L"agq-CM", L"17/4/2026", 2, {L"d/M/yyyy", L"d MMM, yyyy"}},
        {L"as-IN", L"17-04-2026", 1, {L"dd-MM-yyyy"}},
        {L"ee-GH", L"4/17/2026", 3, {L"M/d/yyyy", L"M/d/yy", L"MMM d 'lia', yyyy"}},
        {L"pt-AO", L"17/04/2026", 2, {L"dd/MM/yyyy", L"dd/MM/yy"}},
        {L"aa", L"17/04/2026", 3, {L"dd/MM/yyyy", L"dd/MM/yy", L"dd-MMM-yyyy"}},
        {L"am", L"17/04/2026", 2, {L"dd/MM/yyyy", L"d MMM yyyy"}},
        {L"bew", L"04/17/2026", 2, {L"MM/dd/yyyy", L"yyyy-MM-dd"}},
        {L"cgg", L"17/04/2026", 2, {L"dd/MM/yyyy", L"d MMM yyyy"}},
        {L"ha-Latn", L"17/4/2026", 3, {L"d/M/yyyy", L"d/M/yy", L"d MMM, yyyy"}},
        {L"iu-Latn", L"17/04/2026", 6, {L"d/MM/yyyy", L"d/M/yy", L"dd/MM/yyyy", L"yy-MM-dd", L"yyyy-MM-dd", L"dd-MMM-yy"}},
        {L"be", L"17.04.26", 1, {L"dd.MM.yy"}},
        {L"cs-CZ", L"17.04.2026", 3, {L"dd.MM.yyyy", L"dd.MM.yy", L"d. M. yyyy"}},
        {L"ar-001", L"17/4/2026", 2, {L"d/M/yyyy", L"dd/MM/yyyy"}},
        {L"ltg-LV", L"04/17/2026", 2, {L"MM/dd/yyyy", L"yyyy-MM-dd"}},
        {L"lv-LV", L"17.04.2026", 3, {L"dd.MM.yyyy", L"dd.MM.yy", L"yyyy. 'gada' d. MMM"}},
        {L"mk-MK", L"17.4.2026", 2, {L"d.M.yyyy", L"d.M.yy"}},
        {L"zh-Hans-MO", L"17/4/2026", 3, {L"d/M/yyyy", L"d/M/yy", L"\x0079\x0079\x0079\x0079\x5e74\x004d\x6708\x0064\x65e5"}},
        {L"ar-SS", L"17/4/2026", 2, {L"d/M/yyyy", L"dd/MM/yyyy"}},
        {L"bg-BG", L"\x0031\x0037\x002e\x0034\x002e\x0032\x0030\x0032\x0036\x0020\x0433\x002e", 4, {L"\x0064\x002e\x004d\x002e\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0064\x002e\x004d\x002e\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x002e\x004d\x004d\x002e\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0064\x002e\x004d\x004d\x002e\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027"}},
        {L"sr-Cyrl-RS", L"17.04.2026.", 1, {L"dd.MM.yyyy."}},
        {L"dsb-DE", L"17. 4. 2026", 5, {L"d. M. yyyy", L"d. M. yy", L"dd.MM.yyyy", L"dd.MM.yy", L"yyyy-MM-dd"}},
        {L"ksh-DE", L"17. 4. 2026", 2, {L"d. M. yyyy", L"d. MMM. yyyy"}},
        {L"la-VA", L"17 4 2026 p.C.n.", 2, {L"d M yyyy gg", L"'die' d MMM yyyy gg"}},
        {L"sl-SI", L"17. 04. 2026", 3, {L"d. MM. yyyy", L"d. MM. yy", L"d. MMM yyyy"}},
        {L"sr-Latn-RS", L"17.4.2026.", 3, {L"d.M.yyyy.", L"d.M.yy.", L"d. M. yyyy."}},
        {L"aa-DJ", L"17/04/2026", 3, {L"dd/MM/yyyy", L"dd/MM/yy", L"dd-MMM-yyyy"}},
        {L"byn-ER", L"17/04/2026", 3, {L"dd/MM/yyyy", L"dd/MM/yy", L"dd-MMM-yyyy"}},
        {L"ckb-IQ", L"2026/04/17", 1, {L"yyyy/MM/dd"}},
        {L"dv-MV", L"17/04/26", 1, {L"dd/MM/yy"}},
        {L"en-029", L"17/04/2026", 7, {L"dd/MM/yyyy", L"dd/MM/yy", L"d/MM/yy", L"d/M/yyyy", L"dd/M/yy", L"d/MM/yyyy", L"d/M/yy"}},
        {L"es-US", L"4/17/2026", 7, {L"M/d/yyyy", L"M/d/yy", L"MM/dd/yy", L"MM/dd/yyyy", L"yy/MM/dd", L"yyyy-MM-dd", L"dd-MMM-yy"}},
        {L"ff-Latn-MR", L"17/4/2026", 2, {L"d/M/yyyy", L"d MMM, yyyy"}},
        {L"byn", L"17/04/2026", 3, {L"dd/MM/yyyy", L"dd/MM/yy", L"dd-MMM-yyyy"}},
        {L"ckb", L"2026/04/17", 1, {L"yyyy/MM/dd"}},
        {L"dv", L"17/04/26", 1, {L"dd/MM/yy"}},
        {L"ff", L"17/04/2026", 5, {L"dd/MM/yyyy", L"dd/MM/yy", L"dd.MM.yy", L"dd-MM-yy", L"yyyy-MM-dd"}},
        {L"id", L"17/04/2026", 3, {L"dd/MM/yyyy", L"dd/MM/yy", L"d MMM yyyy"}},
        {L"ii", L"2026/4/17", 6, {L"yyyy/M/d", L"yyyy-M-d", L"yyyy.M.d", L"yyyy.MM.dd", L"yyyy-MM-dd", L"yyyy/MM/dd"}},
        {L"jv", L"17/04/2026", 2, {L"dd/MM/yyyy", L"dd/MM/yy"}},
        {L"ar-DJ", L"17/4/2026", 2, {L"d/M/yyyy", L"dd/MM/yyyy"}},
        {L"ar-DZ", L"17-04-2026", 3, {L"dd-MM-yyyy", L"dd-MM-yy", L"yyyy-MM-dd"}},
        {L"ar-IL", L"17/4/2026", 2, {L"d/M/yyyy", L"dd/MM/yyyy"}},
        {L"nqo-GN", L"17/04/2026", 3, {L"dd/MM/yyyy", L"dd/MM/yy", L"yyyy-MM-dd"}},
        {L"sr-Cyrl-XK", L"17.4.2026.", 3, {L"d.M.yyyy.", L"d.M.yy.", L"d. M. yyyy."}},
        {L"sr-Latn-XK", L"17.4.2026.", 3, {L"d.M.yyyy.", L"d.M.yy.", L"d. M. yyyy."}},
        {L"tk-TM", L"\x0031\x0037\x002e\x0030\x0034\x002e\x0032\x0036\x0020\x00fd\x002e", 2, {L"\x0064\x0064\x002e\x004d\x004d\x002e\x0079\x0079\x0020\x0027\x00fd\x002e\x0027", L"dd.MM.yyyy"}},
        {L"en-US", L"4/17/2026", 7, {L"M/d/yyyy", L"M/d/yy", L"MM/dd/yy", L"MM/dd/yyyy", L"yy/MM/dd", L"yyyy-MM-dd", L"dd-MMM-yy"}},
    };
    const SYSTEMTIME Date = {2026, 4, 0, 17};
    WCHAR Output[80];
    unsigned int i;
    INT Size;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct gregorian_date_picture_sequence Sequence = {Cases[i].Pictures, Cases[i].Count, 0, TRUE};

        Size = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SSHORTDATE | LOCALE_NOUSEROVERRIDE,
                               Output, ARRAYSIZE(Output));
        ok(Size == wcslen(Cases[i].Pictures[0]) + 1 && !wcscmp(Output, Cases[i].Pictures[0]),
           "Locale %ls returned short date picture %s.\n",
           Cases[i].Locale, Size > 0 ? wine_dbgstr_w(Output) : "(none)");
        Size = GetDateFormatEx(Cases[i].Locale, DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE,
                               &Date, NULL, Output, ARRAYSIZE(Output), NULL);
        ok(Size == wcslen(Cases[i].ExpectedDate) + 1 && !wcscmp(Output, Cases[i].ExpectedDate),
           "Locale %ls formatted short date as %s.\n",
           Cases[i].Locale, Size > 0 ? wine_dbgstr_w(Output) : "(none)");
        Result = EnumDateFormatsExEx(CaptureRegionalDatePicture, Cases[i].Locale,
                                     DATE_SHORTDATE, (LPARAM)&Sequence);
        ok(Result && Sequence.Match && Sequence.Index == Sequence.Count,
           "Locale %ls returned %d with %u Gregorian short date pictures and match %d.\n",
           Cases[i].Locale, Result, Sequence.Index, Sequence.Match);
    }
}

static void TestRegionalGregorianLongDateOrder(void)
{
    static const struct
    {
        const WCHAR *Locale;
        unsigned int Count;
        const WCHAR *Pictures[4];
    } Cases[] =
    {
        {L"az-Cyrl", 3, {L"d MMMM yyyy", L"dd MMMM yyyy", L"d MMMM yyyy, dddd"}},
        {L"bo", 4, {L"\x0079\x0079\x0079\x0079\x0027\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0027\x0020\x004d\x0027\x0f5a\x0f7a\x0f66\x0027\x0020\x0064", L"\x0079\x0079\x0079\x0079\x0027\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0027\x0020\x004d\x0027\x0f5a\x0f7a\x0f66\x0027\x0020\x0064\x0020\x0064\x0064\x0064\x0064", L"\x0079\x0079\x0079\x0079\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0020\x004d\x004d\x004d\x0020\x0064", L"\x0079\x0079\x0079\x0079\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0020\x004d\x004d\x004d\x0020\x0064\x0020\x0064\x0064\x0064\x0064"}},
        {L"ckb", 1, {L"dddd, dd MMMM, yyyy"}},
        {L"dv", 2, {L"ddd, yyyy MMMM dd", L"dddd, yyyy MMMM dd"}},
        {L"jv", 2, {L"dd MMMM yyyy", L"dddd, dd MMMM yyyy"}},
        {L"km", 3, {L"d MMMM yyyy", L"ddd d MMMM yyyy", L"dddd d MMMM yyyy"}},
        {L"sd", 2, {L"dddd, dd MMMM, yyyy", L"dd MMMM yyyy"}},
        {L"ar-DZ", 2, {L"dd MMMM, yyyy", L"dddd, dd MMMM, yyyy"}},
        {L"az-Cyrl-AZ", 3, {L"d MMMM yyyy", L"dd MMMM yyyy", L"d MMMM yyyy, dddd"}},
        {L"bo-CN", 4, {L"\x0079\x0079\x0079\x0079\x0027\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0027\x0020\x004d\x0027\x0f5a\x0f7a\x0f66\x0027\x0020\x0064", L"\x0079\x0079\x0079\x0079\x0027\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0027\x0020\x004d\x0027\x0f5a\x0f7a\x0f66\x0027\x0020\x0064\x0020\x0064\x0064\x0064\x0064", L"\x0079\x0079\x0079\x0079\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0020\x004d\x004d\x004d\x0020\x0064", L"\x0079\x0079\x0079\x0079\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0020\x004d\x004d\x004d\x0020\x0064\x0020\x0064\x0064\x0064\x0064"}},
        {L"ckb-IQ", 1, {L"dddd, dd MMMM, yyyy"}},
        {L"dv-MV", 2, {L"ddd, yyyy MMMM dd", L"dddd, yyyy MMMM dd"}},
        {L"en-GB", 4, {L"dd MMMM yyyy", L"d MMMM yyyy", L"dddd, d MMMM yyyy", L"dddd, dd MMMM yyyy"}},
        {L"km-KH", 3, {L"d MMMM yyyy", L"ddd d MMMM yyyy", L"dddd d MMMM yyyy"}},
        {L"en", 4, {L"dddd, MMMM d, yyyy", L"MMMM d, yyyy", L"dddd, d MMMM, yyyy", L"d MMMM, yyyy"}},
        {L"ff", 3, {L"dddd d MMMM yyyy", L"d MMM yy", L"d MMMM yyyy"}},
        {L"ff-Latn", 3, {L"dddd d MMMM yyyy", L"d MMM yy", L"d MMMM yyyy"}},
        {L"ff-Latn-SN", 3, {L"dddd d MMMM yyyy", L"d MMM yy", L"d MMMM yyyy"}},
        {L"ps-PK", 2, {L"\x0064\x0064\x0064\x0064\x0020\x062f\x0020\x0079\x0079\x0079\x0079\x0020\x062f\x0020\x004d\x004d\x004d\x004d\x0020\x0064", L"\x062f\x0020\x0079\x0079\x0079\x0079\x0020\x062f\x0020\x004d\x004d\x004d\x004d\x0020\x0064"}},
        {L"ti", 2, {L"\x0064\x0064\x0064\x0064\x1363\x0020\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079", L"d MMMM yyyy"}},
        {L"ti-ER", 2, {L"\x0064\x0064\x0064\x0064\x1363\x0020\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079", L"d MMMM yyyy"}},
        {L"ak", 2, {L"dddd, yyyy MMMM dd", L"yyyy MMMM d"}},
        {L"am", 2, {L"yyyy MMMM d, dddd", L"d MMMM yyyy"}},
        {L"arn", 3, {L"dddd, dd' de 'MMMM' de 'yyyy", L"dddd d' de 'MMMM' de 'yyyy", L"d' de 'MMMM' de 'yyyy"}},
        {L"as", 1, {L"yyyy,MMMM dd, dddd"}},
        {L"ba", 2, {L"\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0439\x0027", L"\x0064\x0064\x0064\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0439\x0027"}},
        {L"be", 2, {L"d MMMM yyyy", L"\x0064\x0064\x0064\x0064\x002c\x0020\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x0027\x002e"}},
        {L"bg", 4, {L"\x0064\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0064\x0064\x0064\x002c\x0020\x0064\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0064\x0064\x0064\x002c\x0020\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027"}},
        {L"ak-GH", 2, {L"dddd, yyyy MMMM dd", L"yyyy MMMM d"}},
        {L"am-ET", 2, {L"yyyy MMMM d, dddd", L"d MMMM yyyy"}},
        {L"arn-CL", 3, {L"dddd, dd' de 'MMMM' de 'yyyy", L"dddd d' de 'MMMM' de 'yyyy", L"d' de 'MMMM' de 'yyyy"}},
        {L"as-IN", 1, {L"yyyy,MMMM dd, dddd"}},
        {L"bg-BG", 4, {L"\x0064\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0064\x0064\x0064\x002c\x0020\x0064\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027", L"\x0064\x0064\x0064\x0064\x002c\x0020\x0064\x0020\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027"}},
        {L"co-FR", 3, {L"dddd d MMMM yyyy", L"d MMM yy", L"d MMMM yyyy"}},
        {L"da-DK", 2, {L"d. MMMM yyyy", L"dddd 'den' d. MMMM yyyy"}},
        {L"de-DE", 3, {L"dddd, d. MMMM yyyy", L"d. MMMM yyyy", L"d. MMM. yyyy"}},
        {L"fr-FR", 3, {L"dddd d MMMM yyyy", L"d MMMM yyyy", L"d MMM yy"}},
        {L"it-IT", 3, {L"dddd d MMMM yyyy", L"d-MMM-yy", L"d MMMM yyyy"}},
        {L"nl-BE", 4, {L"dddd d MMMM yyyy", L"dd-MMM-yy", L"d MMMM yyyy", L"dd MMM yy"}},
        {L"om", 2, {L"dddd, MMMM d, yyyy", L"dd MMMM yyyy"}},
        {L"quz-PE", 1, {L"dddd, d MMMM, yyyy"}},
        {L"ti-ET", 2, {L"dddd\x1363 d MMMM yyyy", L"d MMMM yyyy"}},
    };
    WCHAR Output[80];
    unsigned int i;
    INT Size;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct gregorian_date_picture_sequence Sequence = {Cases[i].Pictures, Cases[i].Count, 0, TRUE};

        Size = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SLONGDATE | LOCALE_NOUSEROVERRIDE,
                               Output, ARRAYSIZE(Output));
        ok(Size == wcslen(Cases[i].Pictures[0]) + 1 && !wcscmp(Output, Cases[i].Pictures[0]),
           "Locale %ls returned long date picture %s.\n",
           Cases[i].Locale, Size > 0 ? wine_dbgstr_w(Output) : "(none)");
        Result = EnumDateFormatsExEx(CaptureRegionalDatePicture, Cases[i].Locale,
                                     DATE_LONGDATE, (LPARAM)&Sequence);
        ok(Result && Sequence.Match && Sequence.Index == Sequence.Count,
           "Locale %ls returned %d with %u Gregorian long date pictures and match %d.\n",
           Cases[i].Locale, Result, Sequence.Index, Sequence.Match);
    }
}

static void TestRegionalGregorianYearMonth(void)
{
    static const struct
    {
        const WCHAR *Locale;
        unsigned int Count;
        const WCHAR *Pictures[4];
    } Cases[] =
    {
        {L"az-Cyrl", 1, {L"MMMM yyyy"}},
        {L"bo", 2, {L"\x0079\x0079\x0079\x0079\x0027\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0f0b\x0027\x0020\x004d", L"yyyy.M"}},
        {L"ckb", 1, {L"MMMM, yyyy"}},
        {L"dv", 1, {L"yyyy, MMMM"}},
        {L"ii", 2, {L"\x0079\x0079\x0079\x0079\x0027\xa20e\x0027\x0020\x004d\x0027\xa1aa\x0027", L"yyyy.M"}},
        {L"km", 1, {L"\x0027\x1781\x17c2\x0027\x0020\x004d\x004d\x0020\x0027\x1786\x17d2\x1793\x17b6\x17c6\x0027\x0020\x0079\x0079\x0079\x0079"}},
        {L"tk", 1, {L"\x0079\x0079\x0079\x0079\x0020\x0027\x00fd\x002e\x0027\x0020\x004d\x004d\x004d\x004d"}},
        {L"ar-DZ", 1, {L"MMMM, yyyy"}},
        {L"az-Cyrl-AZ", 1, {L"MMMM yyyy"}},
        {L"bo-CN", 2, {L"\x0079\x0079\x0079\x0079\x0027\x0f63\x0f7c\x0f60\x0f72\x0f0b\x0f5f\x0fb3\x0f0b\x0027\x0020\x004d", L"yyyy.M"}},
        {L"ckb-IQ", 1, {L"MMMM, yyyy"}},
        {L"dv-MV", 1, {L"yyyy, MMMM"}},
        {L"ii-CN", 2, {L"\x0079\x0079\x0079\x0079\x0027\xa20e\x0027\x0020\x004d\x0027\xa1aa\x0027", L"yyyy.M"}},
        {L"km-KH", 1, {L"\x0027\x1781\x17c2\x0027\x0020\x004d\x004d\x0020\x0027\x1786\x17d2\x1793\x17b6\x17c6\x0027\x0020\x0079\x0079\x0079\x0079"}},
        {L"arn", 1, {L"MMMM' de 'yyyy"}},
        {L"as", 2, {L"MMMM,yy", L"MMMM,yyyy"}},
        {L"bg", 1, {L"\x004d\x004d\x004d\x004d\x0020\x0079\x0079\x0079\x0079\x0020\x0027\x0433\x002e\x0027"}},
        {L"chr", 1, {L"MMMM, yyyy"}},
        {L"co", 1, {L"MMMM' di u 'yyyy"}},
        {L"iu", 1, {L"MMMM, yyyy"}},
        {L"gu", 1, {L"MMMM, yyyy"}},
        {L"es-MX", 1, {L"MMMM' de 'yyyy"}},
        {L"iu-Latn-CA", 1, {L"MMMM, yyyy"}},
        {L"hr-HR", 1, {L"MMMM, yyyy"}},
        {L"ba-RU", 1, {L"MMMM yyyy"}},
        {L"as-IN", 2, {L"MMMM,yy", L"MMMM,yyyy"}},
        {L"fr-CA", 1, {L"MMMM, yyyy"}},
        {L"gu-IN", 1, {L"MMMM, yyyy"}},
    };
    WCHAR Output[80];
    unsigned int i;
    INT Size;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct gregorian_date_picture_sequence Sequence = {Cases[i].Pictures, Cases[i].Count, 0, TRUE};

        Size = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SYEARMONTH | LOCALE_NOUSEROVERRIDE,
                               Output, ARRAYSIZE(Output));
        ok(Size == wcslen(Cases[i].Pictures[0]) + 1 && !wcscmp(Output, Cases[i].Pictures[0]),
           "Locale %ls returned year-month picture %s.\n",
           Cases[i].Locale, Size > 0 ? wine_dbgstr_w(Output) : "(none)");
        Result = EnumDateFormatsExEx(CaptureRegionalDatePicture, Cases[i].Locale,
                                     DATE_YEARMONTH, (LPARAM)&Sequence);
        ok(Result && Sequence.Match && Sequence.Index == Sequence.Count,
           "Locale %ls returned %d with %u Gregorian year-month pictures and match %d.\n",
           Cases[i].Locale, Result, Sequence.Index, Sequence.Match);
    }
}

static void TestRegionalGregorianMonthDay(void)
{
    static const struct
    {
        const WCHAR *Locale;
        unsigned int Count;
        const WCHAR *Pictures[4];
    } Cases[] =
    {
        {L"ar", 4, {L"dd MMMM", L"d MMMM", L"d/M", L"d MMM"}},
        {L"bo", 4, {L"\x0f5f\x0fb3\x0f0b\x004d\x0f5a\x0f7a\x0f66\x0f0b\x0064", L"MMMM d", L"MM-dd", L"MMM d"}},
        {L"ckb", 1, {L"d MMMM"}},
        {L"dv", 1, {L"MMMM dd"}},
        {L"en-029", 1, {L"d MMMM"}},
        {L"es-US", 4, {L"MMMM d", L"d 'de' MMMM", L"d/M", L"d 'de' MMM"}},
        {L"ff", 4, {L"dd MMMM", L"d MMMM", L"d/M", L"d MMM"}},
        {L"ar-DJ", 3, {L"d MMMM", L"d/M", L"d MMM"}},
        {L"en-IN", 4, {L"d MMMM", L"MMMM d", L"M/d", L"MMM d"}},
        {L"km", 3, {L"d MMMM", L"d-M", L"d MMM"}},
        {L"tk", 1, {L"d MMMM"}},
        {L"tt", 1, {L"d MMMM"}},
        {L"ug", 4, {L"d-MMMM", L"MMMM d", L"M/d", L"MMM d"}},
        {L"ar-ER", 3, {L"d MMMM", L"d/M", L"d MMM"}},
        {L"arn", 1, {L"d 'de' MMMM"}},
        {L"bew", 4, {L"MMMM dd", L"MMMM d", L"M/d", L"MMM d"}},
        {L"bin", 3, {L"MMMM dd", L"M/d", L"MMM dd"}},
        {L"blo", 4, {L"MMMM dd", L"MMMM d", L"M/d", L"MMM d"}},
        {L"bs-Cyrl", 4, {L"MMMM dd", L"dd. MMMM", L"dd.MM.", L"dd. MMM"}},
        {L"bua", 4, {L"MMMM dd", L"MMMM d", L"M/d", L"MMM d"}},
        {L"co", 1, {L"d' di 'MMMM"}},
        {L"arn-CL", 1, {L"d 'de' MMMM"}},
        {L"bew-ID", 4, {L"MMMM dd", L"MMMM d", L"M/d", L"MMM d"}},
        {L"bin-NG", 3, {L"MMMM dd", L"M/d", L"MMM dd"}},
        {L"blo-BJ", 4, {L"MMMM dd", L"MMMM d", L"M/d", L"MMM d"}},
        {L"bs-Cyrl-BA", 4, {L"MMMM dd", L"dd. MMMM", L"dd.MM.", L"dd. MMM"}},
        {L"bua-RU", 4, {L"MMMM dd", L"MMMM d", L"M/d", L"MMM d"}},
        {L"co-FR", 1, {L"d' di 'MMMM"}},
        {L"am", 3, {L"MMMM d", L"M/d", L"MMM d"}},
        {L"ar-001", 3, {L"d MMMM", L"d/M", L"d MMM"}},
        {L"as", 4, {L"d MMMM", L"MMMM d", L"MM-dd", L"MMM d"}},
        {L"ba", 1, {L"d MMMM"}},
        {L"bs", 3, {L"d. MMMM", L"d.M.", L"d. MMM"}},
        {L"cs", 2, {L"d. MMMM", L"d. M."}},
        {L"da", 4, {L"d. MMMM", L"dd/MMMM", L"d/M", L"d. MMM"}},
    };
    WCHAR Output[80];
    unsigned int i;
    INT Size;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        struct gregorian_date_picture_sequence Sequence = {Cases[i].Pictures, Cases[i].Count, 0, TRUE};

        Size = GetLocaleInfoEx(Cases[i].Locale, LOCALE_SMONTHDAY | LOCALE_NOUSEROVERRIDE,
                               Output, ARRAYSIZE(Output));
        ok(Size == wcslen(Cases[i].Pictures[0]) + 1 && !wcscmp(Output, Cases[i].Pictures[0]),
           "Locale %ls returned month-day picture %s.\n",
           Cases[i].Locale, Size > 0 ? wine_dbgstr_w(Output) : "(none)");
        Result = EnumDateFormatsExEx(CaptureRegionalDatePicture, Cases[i].Locale,
                                     DATE_MONTHDAY, (LPARAM)&Sequence);
        ok(Result && Sequence.Match && Sequence.Index == Sequence.Count,
           "Locale %ls returned %d with %u Gregorian month-day pictures and match %d.\n",
           Cases[i].Locale, Result, Sequence.Index, Sequence.Match);
    }
}

static void TestRegionalGregorianFullWeekdays(void)
{
    static const struct
    {
        const WCHAR *Locale;
        WORD Day;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"uk-UA", 4, L"\x043f\x0027\x044f\x0442\x043d\x0438\x0446\x044f"},
        {L"as-IN", 4, L"\x09b6\x09c1\x0995\x09cd\x09b0\x09ac\x09be\x09f0"},
        {L"gn-PY", 0, L"\x0061\x0072\x0061\x006b\x00f5\x0069"},
        {L"iu-Cans-CA", 1, L"\x140a\x1403\x1449\x1431\x1585"},
        {L"kok-Latn-IN", 0, L"\x0938\x094b\x092e\x093e\x0930"},
        {L"or-IN", 0, L"\x0b38\x0b47\x0b3e\x0b2e\x0b2c\x0b3e\x0b30"},
        {L"sms-FI", 0, L"\x0076\x0075\x00f5\x0073\x0073\x0061\x0072\x0067\x0067"},
    };
    WCHAR Text[80];
    SYSTEMTIME Date = {2026, 1};
    unsigned int Index;
    int Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetLocaleInfoEx(Cases[Index].Locale, LOCALE_SDAYNAME1 + Cases[Index].Day,
                               Text, ARRAYSIZE(Text));
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s locale weekday %u: got %s (%d)\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Day, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);

        Size = GetCalendarInfoEx(Cases[Index].Locale, CAL_GREGORIAN, NULL,
                                 CAL_SDAYNAME1 + Cases[Index].Day, Text, ARRAYSIZE(Text), NULL);
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s calendar weekday %u: got %s (%d)\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Day, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);

        Date.wDay = 4 + (Cases[Index].Day + 1) % 7;
        Size = GetDateFormatEx(Cases[Index].Locale, 0, &Date, L"dddd", Text, ARRAYSIZE(Text), NULL);
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s formatted weekday %u: got %s (%d)\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Day, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}
static void TestGregorianGenitiveMonthContext(void)
{
    static const struct
    {
        const WCHAR *Picture;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"MMM", L"\x043c\x0430\x0439"},
        {L"d MMM", L"\x0031\x0037\x0020\x043c\x0430\x044f"},
        {L"dd MMM", L"\x0031\x0037\x0020\x043c\x0430\x044f"},
        {L"MMM d", L"\x043c\x0430\x044f\x0020\x0031\x0037"},
        {L"MMM dd", L"\x043c\x0430\x044f\x0020\x0031\x0037"},
        {L"MMM, d", L"\x043c\x0430\x044f\x002c\x0020\x0031\x0037"},
        {L"MMM/d", L"\x043c\x0430\x044f\x002f\x0031\x0037"},
        {L"MMM' a '' b 'd", L"\x043c\x0430\x044f\x0020\x0061\x0020\x0027\x0020\x0062\x0020\x0031\x0037"},
        {L"MMM 'd' yyyy", L"\x043c\x0430\x0439\x0020\x0064\x0020\x0032\x0030\x0032\x0036"},
        {L"'d' MMM", L"\x0064\x0020\x043c\x0430\x0439"},
        {L"MMM y d", L"\x043c\x0430\x0439\x0020\x0032\x0036\x0020\x0031\x0037"},
        {L"d, MMM", L"\x0031\x0037\x002c\x0020\x043c\x0430\x044f"},
        {L"MMM M dd", L"\x043c\x0430\x044f\x0020\x0035\x0020\x0031\x0037"},
        {L"\x004d\x004d\x004d\x0009\x0064", L"\x043c\x0430\x044f\x0009\x0031\x0037"},
        {L"MMMd", L"\x043c\x0430\x044f\x0031\x0037"},
        {L"dMMM", L"\x0031\x0037\x043c\x0430\x044f"},
        {L"d MMM 'dangling", L"\x0031\x0037\x0020\x043c\x0430\x044f\x0020\x0064\x0061\x006e\x0067\x006c\x0069\x006e\x0067"},
        {L"MMMM, d", L"\x043c\x0430\x044f\x002c\x0020\x0031\x0037"},
        {L"MMMM/d", L"\x043c\x0430\x044f\x002f\x0031\x0037"},
        {L"MMM MMM d", L"\x043c\x0430\x044f\x0020\x043c\x0430\x044f\x0020\x0031\x0037"},
        {L"d MMM MMM", L"\x0031\x0037\x0020\x043c\x0430\x044f\x0020\x043c\x0430\x0439"},
        {L"d MMMM MMM", L"\x0031\x0037\x0020\x043c\x0430\x044f\x0020\x043c\x0430\x0439"},
        {L"d M MMM", L"\x0031\x0037\x0020\x0035\x0020\x043c\x0430\x0439"},
        {L"d 'x' MMM", L"\x0031\x0037\x0020\x0078\x0020\x043c\x0430\x044f"},
        {L"MMM 'y' d", L"\x043c\x0430\x044f\x0020\x0079\x0020\x0031\x0037"},
        {L"MMM''d", L"\x043c\x0430\x044f\x0031\x0037"},
        {L"MMM dd 'x' MMM", L"\x043c\x0430\x044f\x0020\x0031\x0037\x0020\x0078\x0020\x043c\x0430\x044f"},
        {L"MMMM MM d", L"\x043c\x0430\x044f\x0020\x0030\x0035\x0020\x0031\x0037"},
    };
    const SYSTEMTIME Date = {2026, 5, 0, 17};
    WCHAR Text[80];
    unsigned int Index;
    int Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetDateFormatEx(L"ru-RU", 0, &Date, Cases[Index].Picture,
                               Text, ARRAYSIZE(Text), NULL);
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s: got %s (%d), expected %s\n", wine_dbgstr_w(Cases[Index].Picture),
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size, wine_dbgstr_w(Cases[Index].Expected));
    }
}
static void TestRegionalGregorianWeekdayMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE LocaleType;
        CALTYPE CalendarType;
        WORD Day;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ak", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 6, L"Kwe"},
        {L"ar", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0646"},
        {L"az-Cyrl", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0411\x0435"},
        {L"ba", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0414\x0448"},
        {L"bo", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0f5f\x0fb3\x0f0d"},
        {L"bs-Cyrl", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x043f"},
        {L"ckb", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x062f"},
        {L"ak-GH", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 6, L"Kwe"},
        {L"ar-AE", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0646"},
        {L"az-Cyrl-AZ", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0411\x0435"},
        {L"ba-RU", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0414\x0448"},
        {L"bn-IN", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x09b8"},
        {L"bo-CN", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x0f5f\x0fb3\x0f0d"},
        {L"bs-Cyrl-BA", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x043f"},
        {L"ak", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 6, L"Kwe"},
        {L"az", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"B.E."},
        {L"ba", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0414\x0448"},
        {L"be", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 1, L"\x0430\x045e\x0442"},
        {L"bg", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x043f\x043e\x043d"},
        {L"bo", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0f5f\x0fb3\x0f0b\x0f56\x0f0d"},
        {L"bs-Cyrl", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 2, L"\x0441\x0440\x0435"},
        {L"ak-GH", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 6, L"Kwe"},
        {L"az-Cyrl-AZ", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0411\x0435"},
        {L"ba-RU", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0414\x0448"},
        {L"be-BY", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 1, L"\x0430\x045e\x0442"},
        {L"bg-BG", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x043f\x043e\x043d"},
        {L"bn-IN", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x09b8\x09cb\x09ae\x002e"},
        {L"bo-CN", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0f5f\x0fb3\x0f0b\x0f56\x0f0d"},
        {L"ak", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"Dwowda"},
        {L"az-Cyrl", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0431\x0430\x0437\x0430\x0440\x00a0\x0435\x0440\x0442\x04d9\x0441\x0438"},
        {L"ba", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0414\x04af\x0448\x04d9\x043c\x0431\x0435"},
        {L"bo", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0f42\x0f5f\x0f60\x0f0b\x0f5f\x0fb3\x0f0b\x0f56\x0f0d"},
        {L"dsb", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0070\x006f\x006e\x006a\x0065\x017a\x0065\x006c\x0065"},
        {L"dv", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0780\x07af\x0789\x07a6"},
        {L"ff", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"altine"},
        {L"ak-GH", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"Dwowda"},
        {L"az-Cyrl-AZ", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0431\x0430\x0437\x0430\x0440\x00a0\x0435\x0440\x0442\x04d9\x0441\x0438"},
        {L"ba-RU", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0414\x04af\x0448\x04d9\x043c\x0431\x0435"},
        {L"bo-CN", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0f42\x0f5f\x0f60\x0f0b\x0f5f\x0fb3\x0f0b\x0f56\x0f0d"},
        {L"dsb-DE", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0070\x006f\x006e\x006a\x0065\x017a\x0065\x006c\x0065"},
        {L"dv-MV", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0780\x07af\x0789\x07a6"},
        {L"ff-Latn-SN", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"altine"},
        {L"de-DE", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"Mo"},
        {L"ru-RU", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x041f\x043d"},
        {L"uk-UA", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x041f\x043d"},
        {L"arn", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"ep"},
        {L"as", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x09b8\x09cb"},
        {L"chr", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"\x13c9\x13c5"},
        {L"gn", LOCALE_SSHORTESTDAYNAME1, CAL_SSHORTESTDAYNAME1, 0, L"A2"},
        {L"arn", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"Epu"},
        {L"as", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x09b8\x09cb\x09ae\x002e"},
        {L"gn", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x006b\x00f5\x0069"},
        {L"iu", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"Nag"},
        {L"kn", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0cb8\x0ccb\x0cae\x002e"},
        {L"kok-Latn", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0938\x094b\x092e\x002e"},
        {L"or", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x0b38\x0b47\x0b3e\x0b2e\x002e"},
        {L"de-DE", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"Mo"},
        {L"ru-RU", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x041f\x043d"},
        {L"uk-UA", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x041f\x043d"},
        {L"arn-CL", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"Epu"},
        {L"as-IN", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x09b8\x09cb\x09ae\x002e"},
        {L"gn-PY", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x006b\x00f5\x0069"},
        {L"iu-Cans-CA", LOCALE_SABBREVDAYNAME1, CAL_SABBREVDAYNAME1, 0, L"\x14c7\x14a1\x1490"},
        {L"arn", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"Epu Ante"},
        {L"as", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 4, L"\x09b6\x09c1\x0995\x09cd\x09b0\x09ac\x09be\x09f0"},
        {L"gn", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0061\x0072\x0061\x006b\x00f5\x0069"},
        {L"iu", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"Naggajjau"},
        {L"kok-Latn", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0938\x094b\x092e\x093e\x0930"},
        {L"moh", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0041\x0077\x0065\x006e\x0074\x0061\x0074\x0061\x00f3\x006e\x0027\x006b\x0065"},
        {L"or", LOCALE_SDAYNAME1, CAL_SDAYNAME1, 0, L"\x0b38\x0b47\x0b3e\x0b2e\x0b2c\x0b3e\x0b30"},
    };
    WCHAR Text[80];
    unsigned int Index;
    int Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetLocaleInfoEx(Cases[Index].Locale, Cases[Index].LocaleType + Cases[Index].Day,
                               Text, ARRAYSIZE(Text));
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s locale weekday %u: got %s (%d)\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Day, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);

        Size = GetCalendarInfoEx(Cases[Index].Locale, CAL_GREGORIAN, NULL,
                                 Cases[Index].CalendarType + Cases[Index].Day,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s calendar weekday %u: got %s (%d)\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Day, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}
static void TestRegionalGregorianMonthMetadata(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE LocaleType;
        CALTYPE CalendarType;
        WORD Month;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ak", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0053\x002d\x0186"},
        {L"am", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x1303\x1295\x12e9"},
        {L"az-Cyrl", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0408\x0430\x043d"},
        {L"ba", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0493\x0438\x043d"},
        {L"be", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0441\x0442\x0443\x0434\x0437"},
        {L"bg", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 2, L"\x043c\x0430\x0440"},
        {L"dsb", LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SABBREVMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 0, L"jan"},
        {L"kok-Deva-IN", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 3, L"\x090f\x092a\x094d\x0930\x093f\x0932"},
        {L"ks-Arab-IN", LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SABBREVMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 6, L"\x062c\x0648\x0657\x0644\x0627\x06cc\x06cc"},
        {L"ku-Arab-IQ", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x06a9\x0627\x0646\x0648\x0648\x0646\x06cc\x0020\x062f\x0648\x0648\x06d5\x0645"},
        {L"lb-LU", LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SABBREVMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 0, L"Jan"},
        {L"mi-NZ", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 5, L"Hune"},
        {L"mk-MK", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 8, L"\x0441\x0435\x043f\x0442\x002e"},
        {L"mn-Mong-CN", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x1828\x1822\x182d\x1821\x1833\x1826\x182d\x1821\x1837\x0020\x1830\x1820\x1837\x180e\x1820"},
        {L"ak-GH", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0053\x002d\x0186"},
        {L"am-ET", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x1303\x1295\x12e9"},
        {L"ar-BH", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 3, L"\x0627\x0628\x0631\x064a\x0644"},
        {L"az-Cyrl-AZ", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0408\x0430\x043d"},
        {L"ba-RU", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0493\x0438\x043d"},
        {L"be-BY", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0441\x0442\x0443\x0434\x0437"},
        {L"dsb-DE", LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SABBREVMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 0, L"jan"},
        {L"ak", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x0053\x0061\x006e\x0064\x0061\x002d\x0186\x0070\x025b\x0070\x0254\x006e"},
        {L"am", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x1303\x1295\x12e9\x12c8\x122a"},
        {L"az-Cyrl", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x006a\x0430\x043d\x0432\x0430\x0440"},
        {L"bn", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x099c\x09be\x09a8\x09c1\x09af\x09bc\x09be\x09b0\x09c0"},
        {L"bo", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x0f66\x0fa4\x0fb1\x0f72\x0f0b\x0f5f\x0fb3\x0f0b\x0f51\x0f44\x0f0b\x0f54\x0f7c\x0f0d"},
        {L"bs-Cyrl", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 5, L"\x0458\x0443\x043d"},
        {L"hr", LOCALE_SMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 10, L"studenog"},
        {L"ak-GH", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x0053\x0061\x006e\x0064\x0061\x002d\x0186\x0070\x025b\x0070\x0254\x006e"},
        {L"am-ET", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x1303\x1295\x12e9\x12c8\x122a"},
        {L"ar-DZ", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x062c\x0627\x0646\x0641\x064a\x064a\x0647"},
        {L"az-Cyrl-AZ", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x006a\x0430\x043d\x0432\x0430\x0440"},
        {L"bn-BD", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x099c\x09be\x09a8\x09c1\x09af\x09bc\x09be\x09b0\x09c0"},
        {L"bo-CN", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x0f66\x0fa4\x0fb1\x0f72\x0f0b\x0f5f\x0fb3\x0f0b\x0f51\x0f44\x0f0b\x0f54\x0f7c\x0f0d"},
        {L"hr-HR", LOCALE_SMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 10, L"studenog"},
        {L"arn", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x004b\x0069\x00f1\x0065\x0020\x0054\x0072\x0069\x0070\x0061\x006e\x0074\x0075"},
        {L"as", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 1, L"\x09ab\x09c7\x09ac\x09cd\x09b0\x09c1"},
        {L"chr", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x13a4\x13c3\x13b8"},
        {L"gn", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x006a\x0074\x0065\x0129"},
        {L"iu", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"Jan"},
        {L"kn", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x0c9c\x0ca8\x0cb5\x0cb0\x0cbf"},
        {L"sms", LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SABBREVMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 0, L"\x006f\x0111\x0111\x0065\x0065\x00b4\x006a\x006a\x006d\x0061\x006e\x006e\x0075"},
        {L"en-GB", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 8, L"Sep"},
        {L"de-DE", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 2, L"Mrz"},
        {L"ru-RU", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x044f\x043d\x0432"},
        {L"uk-UA", LOCALE_SABBREVMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SABBREVMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 0, L"\x0441\x0456\x0447"},
        {L"arn-CL", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x004b\x0069\x00f1\x0065\x0020\x0054\x0072\x0069\x0070\x0061\x006e\x0074\x0075"},
        {L"as-IN", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 1, L"\x09ab\x09c7\x09ac\x09cd\x09b0\x09c1"},
        {L"chr-Cher-US", LOCALE_SABBREVMONTHNAME1, CAL_SABBREVMONTHNAME1, 0, L"\x13a4\x13c3\x13b8"},
        {L"arn", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x004b\x0069\x00f1\x0065\x0020\x0054\x0072\x0069\x0070\x0061\x006e\x0074\x0075"},
        {L"as", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 1, L"\x09ab\x09c7\x09ac\x09cd\x09b0\x09c1\x09f1\x09be\x09f0\x09c0"},
        {L"chr", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 3, L"\x13dd\x13ec\x13c2"},
        {L"gn", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x006a\x0061\x0073\x0079\x0074\x0065\x0129"},
        {L"iu", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"Jaannuari"},
        {L"kn", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 3, L"\x0c8f\x0caa\x0ccd\x0cb0\x0cc0\x0cb2\x0ccd"},
        {L"sma", LOCALE_SMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 0, L"\x0074\x0073\x00ef\x0065\x006e\x0067\x0065\x006c\x0065\x006e"},
        {L"ru-RU", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x042f\x043d\x0432\x0430\x0440\x044c"},
        {L"arn-CL", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x004b\x0069\x00f1\x0065\x0020\x0054\x0072\x0069\x0070\x0061\x006e\x0074\x0075"},
        {L"as-IN", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 1, L"\x09ab\x09c7\x09ac\x09cd\x09b0\x09c1\x09f1\x09be\x09f0\x09c0"},
        {L"chr-Cher-US", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 3, L"\x13dd\x13ec\x13c2"},
        {L"gn-PY", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x006a\x0061\x0073\x0079\x0074\x0065\x0129"},
        {L"iu-Cans-CA", LOCALE_SMONTHNAME1, CAL_SMONTHNAME1, 0, L"\x152e\x14d0\x14c4\x140a\x1546"},
        {L"sma-NO", LOCALE_SMONTHNAME1 | LOCALE_RETURN_GENITIVE_NAMES, CAL_SMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES, 0, L"\x0074\x0073\x00ef\x0065\x006e\x0067\x0065\x006c\x0065\x006e"},
    };
    WCHAR Text[80];
    unsigned int Index;
    int Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetLocaleInfoEx(Cases[Index].Locale, Cases[Index].LocaleType + Cases[Index].Month,
                               Text, ARRAYSIZE(Text));
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s locale month %u: got %s (%d)\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Month, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);

        Size = GetCalendarInfoEx(Cases[Index].Locale, CAL_GREGORIAN, NULL,
                                 Cases[Index].CalendarType + Cases[Index].Month,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size > 0 && !lstrcmpW(Text, Cases[Index].Expected),
           "%s calendar month %u: got %s (%d)\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Month, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}
static void TestRegionalWeekSettings(void)
{
    static const struct
    {
        const WCHAR *Locale;
        LCTYPE Type;
        DWORD Number;
        const WCHAR *Text;
    } Cases[] =
    {
        {L"bua", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"co", LOCALE_IFIRSTWEEKOFYEAR, 1, L"1"},
        {L"ie", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"lld", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"mhn", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"pi", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"pms", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"bua-RU", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"co-FR", LOCALE_IFIRSTWEEKOFYEAR, 1, L"1"},
        {L"en-EE", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"es-EA", LOCALE_IFIRSTWEEKOFYEAR, 2, L"2"},
        {L"ie-EE", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"lld-IT", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"mhn-IT", LOCALE_IFIRSTWEEKOFYEAR, 0, L"0"},
        {L"arn", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"blo", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"bqi", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"bua", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"ckb", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"cop", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"dv", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"ar-AE", LOCALE_IFIRSTDAYOFWEEK, 5, L"5"},
        {L"arn-CL", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"blo-BJ", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"bqi-IR", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"bua-RU", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"ckb-IQ", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
        {L"cop-EG", LOCALE_IFIRSTDAYOFWEEK, 6, L"6"},
    };
    WCHAR Text[8];
    DWORD Number;
    unsigned int Index;
    int Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetLocaleInfoEx(Cases[Index].Locale, Cases[Index].Type | LOCALE_NOUSEROVERRIDE,
                               Text, ARRAYSIZE(Text));
        ok(Size == 2 && !lstrcmpW(Text, Cases[Index].Text),
           "%s field %#lx returned %s (%d), expected %s\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Type, wine_dbgstr_w(Size > 0 ? Text : NULL), Size, wine_dbgstr_w(Cases[Index].Text));

        Number = 0xdeadbeef;
        Size = GetLocaleInfoEx(Cases[Index].Locale,
                               Cases[Index].Type | LOCALE_NOUSEROVERRIDE | LOCALE_RETURN_NUMBER,
                               (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Size == sizeof(Number) / sizeof(WCHAR) && Number == Cases[Index].Number,
           "%s field %#lx returned %lu (%d), expected %lu\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Type, Number, Size, Cases[Index].Number);
    }
}
static void TestArabicGregorianDatePictures(void)
{
    static const WCHAR *const Locales[] = {L"ar", L"ar-EH", L"ar-SA"};
    static const struct
    {
        LCTYPE LocaleType;
        CALTYPE CalendarType;
        const WCHAR *Value;
    } Pictures[] =
    {
        {LOCALE_SSHORTDATE, CAL_SSHORTDATE, L"dd/MM/yyyy"},
        {LOCALE_SLONGDATE, CAL_SLONGDATE, L"dd MMMM, yyyy"},
        {LOCALE_SYEARMONTH, CAL_SYEARMONTH, L"MMMM, yyyy"}
    };
    static const LCTYPE Numeric[] = {LOCALE_ICALENDARTYPE, LOCALE_IDAYLZERO, LOCALE_IMONLZERO};
    static const DWORD Expected[] = {CAL_UMALQURA, 1, 1};
    WCHAR Text[80];
    unsigned int Locale, Field;
    DWORD Number;
    INT Size;

    for (Locale = 0; Locale < ARRAYSIZE(Locales); ++Locale)
    {
        for (Field = 0; Field < ARRAYSIZE(Pictures); ++Field)
        {
            Size = GetLocaleInfoEx(Locales[Locale], Pictures[Field].LocaleType | LOCALE_NOUSEROVERRIDE,
                                   Text, ARRAYSIZE(Text));
            ok(Size == lstrlenW(Pictures[Field].Value) + 1 && !wcscmp(Text, Pictures[Field].Value),
               "%s field %#lx returned %s (%d).\n", wine_dbgstr_w(Locales[Locale]), Pictures[Field].LocaleType,
               wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
            Size = GetCalendarInfoEx(Locales[Locale], CAL_GREGORIAN, NULL,
                                     Pictures[Field].CalendarType | CAL_NOUSEROVERRIDE, Text, ARRAYSIZE(Text), NULL);
            ok(Size == lstrlenW(Pictures[Field].Value) + 1 && !wcscmp(Text, Pictures[Field].Value),
               "%s Gregorian field %#lx returned %s (%d).\n", wine_dbgstr_w(Locales[Locale]),
               Pictures[Field].CalendarType, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        }

        Size = GetLocaleInfoEx(Locales[Locale], LOCALE_SDATE | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text));
        ok(Size == 2 && !wcscmp(Text, L"/"), "%s date separator returned %s (%d).\n",
           wine_dbgstr_w(Locales[Locale]), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        for (Field = 0; Field < ARRAYSIZE(Numeric); ++Field)
        {
            Number = 0xdeadbeef;
            Size = GetLocaleInfoEx(Locales[Locale], Numeric[Field] | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                                   (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
            ok(Size == sizeof(Number) / sizeof(WCHAR) && Number == Expected[Field],
               "%s field %#lx returned %lu (%d), expected %lu.\n", wine_dbgstr_w(Locales[Locale]),
               Numeric[Field], Number, Size, Expected[Field]);
        }
    }
}

static void TestQuotedLocaleSeparators(void)
{
    static const struct
    {
        LCTYPE PictureType;
        LCTYPE SeparatorType;
        const WCHAR *Picture;
        const WCHAR *Separator;
    } Cases[] =
    {
        {LOCALE_STIMEFORMAT, LOCALE_STIME, L"HH':'mm':'ss", L":"},
        {LOCALE_STIMEFORMAT, LOCALE_STIME, L"HH 'h' mm:ss", L" h "},
        {LOCALE_STIMEFORMAT, LOCALE_STIME, L"HH'one''two'mm:ss", L"one'two"},
        {LOCALE_STIMEFORMAT, LOCALE_STIME, L"HH''mm:ss", L""},
        {LOCALE_SSHORTDATE, LOCALE_SDATE, L"MM'/'dd'/'yyyy", L"/"},
        {LOCALE_SSHORTDATE, LOCALE_SDATE, L"MM 'd' dd/yyyy", L" d "},
        {LOCALE_SSHORTDATE, LOCALE_SDATE, L"MM'one''two'dd/yyyy", L"one'two"},
        {LOCALE_SSHORTDATE, LOCALE_SDATE, L"MM''dd/yyyy", L""}
    };
    static const WCHAR *const Occitan[] = {L"oc", L"oc-FR"};
    WCHAR SavedTime[80], SavedDate[80], Value[80];
    unsigned int Index;
    INT Size, TimeSize, DateSize;
    BOOL Set;

    for (Index = 0; Index < ARRAYSIZE(Occitan); ++Index)
    {
        Size = GetLocaleInfoEx(Occitan[Index], LOCALE_STIME | LOCALE_NOUSEROVERRIDE, Value, ARRAYSIZE(Value));
        ok(Size == 2 && !wcscmp(Value, L"h"), "%s: unexpected time separator %s (%d).\n",
           wine_dbgstr_w(Occitan[Index]), wine_dbgstr_w(Size > 0 ? Value : NULL), Size);
    }

    TimeSize = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STIMEFORMAT, SavedTime, ARRAYSIZE(SavedTime));
    DateSize = GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, SavedDate, ARRAYSIZE(SavedDate));
    ok(TimeSize > 0 && DateSize > 0, "Could not read the user date and time pictures.\n");
    if (!TimeSize || !DateSize)
        return;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Set = SetLocaleInfoW(LOCALE_USER_DEFAULT, Cases[Index].PictureType, Cases[Index].Picture);
        ok(Set, "Could not set picture %s.\n", wine_dbgstr_w(Cases[Index].Picture));
        if (!Set)
            continue;
        Size = GetLocaleInfoEx(NULL, Cases[Index].SeparatorType, Value, ARRAYSIZE(Value));
        ok(Size == lstrlenW(Cases[Index].Separator) + 1 && !wcscmp(Value, Cases[Index].Separator),
           "%s: expected separator %s, got %s (%d).\n", wine_dbgstr_w(Cases[Index].Picture),
           wine_dbgstr_w(Cases[Index].Separator), wine_dbgstr_w(Size > 0 ? Value : NULL), Size);
        Size = GetLocaleInfoEx(NULL, Cases[Index].SeparatorType, NULL, 0);
        ok(Size == lstrlenW(Cases[Index].Separator) + 1,
           "%s: unexpected separator size %d.\n", wine_dbgstr_w(Cases[Index].Picture), Size);
    }

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STIMEFORMAT, SavedTime), "Could not restore the user time picture.\n");
    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, SavedDate), "Could not restore the user date picture.\n");
}

struct regional_calendar_ids
{
    CALID Values[8];
    unsigned int Count;
};

static BOOL CALLBACK CaptureRegionalCalendarId(WCHAR *Value, CALID Calendar, WCHAR *Unused, LPARAM Param)
{
    struct regional_calendar_ids *Ids = (void *)Param;

    if (Ids->Count == ARRAYSIZE(Ids->Values))
        return FALSE;
    Ids->Values[Ids->Count++] = Calendar;
    return TRUE;
}

static void TestEnglishGregorianAlternateRegistration(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Label;
    } Cases[] =
    {
        {L"en", L"Gregorian Calendar"},
        {L"en-001", L"Gregorian Calendar (English)"},
        {L"en-AU", L"Gregorian Calendar"},
        {L"en-HK", L"Gregorian Calendar (English)"},
        {L"en-IE", L"Gregorian Calendar (English)"},
        {L"en-NZ", L"Gregorian Calendar (English)"},
        {L"en-SG", L"Gregorian Calendar (English)"},
    };
    static const WCHAR *const TaiwanControls[] = {L"en-HK", L"en-SG"};
    static const SYSTEMTIME Date = {2026, 4, 0, 3};
    WCHAR Text[80];
    DWORD Number;
    unsigned int Index;
    INT Size;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        struct regional_calendar_ids Ids = {{0}, 0};
        const WCHAR *Locale = Cases[Index].Locale;

        Result = EnumCalendarInfoExEx(CaptureRegionalCalendarId, Locale, ENUM_ALL_CALENDARS, NULL,
                                       CAL_ICALINTVALUE, (LPARAM)&Ids);
        ok(Result && Ids.Count == 2 && Ids.Values[0] == CAL_GREGORIAN && Ids.Values[1] == CAL_GREGORIAN_US,
           "%s returned %u calendars, first %lu and second %lu.\n",
           wine_dbgstr_w(Locale), Ids.Count, Ids.Values[0], Ids.Values[1]);
        Number = 0xdeadbeef;
        Size = GetLocaleInfoEx(Locale, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                               (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Size == 2 && Number == CAL_GREGORIAN_US, "%s optional calendar returned %lu (%d).\n",
           wine_dbgstr_w(Locale), Number, Size);
        Size = GetCalendarInfoEx(Locale, CAL_GREGORIAN_US, NULL, CAL_SCALNAME | CAL_NOUSEROVERRIDE,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Label) + 1 && !wcscmp(Text, Cases[Index].Label),
           "%s calendar name returned %s (%d).\n", wine_dbgstr_w(Locale),
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetDateFormatEx(Locale, DATE_SHORTDATE | DATE_USE_ALT_CALENDAR,
                               &Date, NULL, Text, ARRAYSIZE(Text), NULL);
        ok(Size == 9 && !wcscmp(Text, L"4/3/2026"), "%s alternate short date returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }

    for (Index = 0; Index < ARRAYSIZE(TaiwanControls); ++Index)
    {
        SetLastError(0xdeadbeef);
        Size = GetCalendarInfoEx(TaiwanControls[Index], CAL_TAIWAN, NULL, CAL_ICALINTVALUE | CAL_NOUSEROVERRIDE,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER, "%s Taiwan calendar returned %d, error %lu.\n",
           wine_dbgstr_w(TaiwanControls[Index]), Size, GetLastError());
    }
}

static void TestRegionalGregorianOnlyRegistration(void)
{
    static const WCHAR *const Locales[] = {L"bo", L"ii-CN", L"mn-Mong-CN", L"pt-MO", L"ta-SG", L"za-CN"};
    unsigned int Index;
    DWORD Number;
    INT Size;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(Locales); ++Index)
    {
        struct regional_calendar_ids Ids = {{0}, 0};
        const WCHAR *Locale = Locales[Index];

        Result = EnumCalendarInfoExEx(CaptureRegionalCalendarId, Locale, ENUM_ALL_CALENDARS, NULL,
                                       CAL_ICALINTVALUE, (LPARAM)&Ids);
        ok(Result && Ids.Count == 1 && Ids.Values[0] == CAL_GREGORIAN,
           "%s returned %u calendars, first %lu.\n", wine_dbgstr_w(Locale), Ids.Count, Ids.Values[0]);
        Number = 0xdeadbeef;
        Size = GetLocaleInfoEx(Locale, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                               (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Size == 2 && Number == 0, "%s optional calendar returned %lu (%d).\n",
           wine_dbgstr_w(Locale), Number, Size);
        SetLastError(0xdeadbeef);
        Size = GetCalendarInfoEx(Locale, CAL_TAIWAN, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER | CAL_NOUSEROVERRIDE,
                                 NULL, 0, &Number);
        ok(!Size && GetLastError() == ERROR_INVALID_PARAMETER, "%s Taiwan calendar returned %d, error %lu.\n",
           wine_dbgstr_w(Locale), Size, GetLastError());
    }
}

static void TestRegionalSecondaryHijriRegistration(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Label;
        const WCHAR *ShortDate;
    } Cases[] =
    {
        {L"az-Latn-AZ", L"\x0130\x0073\x006c\x0061\x006d\x0020\x0074\x0259\x0071\x0076\x0069\x006d\x0069", L"dd.MM.yyyy"},
        {L"sq-AL", L"kalendar islamik", L"d.M.yyyy"},
        {L"tk-TM", L"Hijri-kamary senenamasy", L"dd.MM.yy"},
        {L"tr-TR", L"Hicri Takvim", L"dd.MM.yyyy"},
        {L"uz-Latn-UZ", L"islomiy taqvim", L"dd/MM yyyy"},
        {L"uz-Cyrl-UZ", L"Islamic Calendar", L"dd.MM.yyyy"},
    };
    WCHAR Text[96];
    DWORD Number;
    unsigned int Index;
    INT Size;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        struct regional_calendar_ids Ids = {{0}, 0};
        const WCHAR *Locale = Cases[Index].Locale;

        Result = EnumCalendarInfoExEx(CaptureRegionalCalendarId, Locale, ENUM_ALL_CALENDARS, NULL,
                                       CAL_ICALINTVALUE, (LPARAM)&Ids);
        ok(Result && Ids.Count == 3 && Ids.Values[0] == CAL_GREGORIAN &&
           Ids.Values[1] == CAL_UMALQURA && Ids.Values[2] == CAL_HIJRI,
           "%s returned %u calendars, first %lu, second %lu and third %lu.\n",
           wine_dbgstr_w(Locale), Ids.Count, Ids.Values[0], Ids.Values[1], Ids.Values[2]);
        Number = 0xdeadbeef;
        Size = GetLocaleInfoEx(Locale, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                               (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Size == 2 && Number == CAL_UMALQURA, "%s optional calendar returned %lu (%d).\n",
           wine_dbgstr_w(Locale), Number, Size);
        Size = GetCalendarInfoEx(Locale, CAL_HIJRI, NULL, CAL_SCALNAME, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Label) + 1 && !wcscmp(Text, Cases[Index].Label),
           "%s Hijri label returned %s (%d).\n", wine_dbgstr_w(Locale),
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetCalendarInfoEx(Locale, CAL_HIJRI, NULL, CAL_SSHORTDATE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].ShortDate) + 1 && !wcscmp(Text, Cases[Index].ShortDate),
           "%s Hijri short picture returned %s (%d).\n", wine_dbgstr_w(Locale),
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestSpanishAndQuechuaGregorianRegistration(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Label;
    } Cases[] =
    {
        {L"es-US", L"\x0063\x0061\x006c\x0065\x006e\x0064\x0061\x0072\x0069\x006f\x0020\x0067\x0072\x0065\x0067\x006f\x0072\x0069\x0061\x006e\x006f\x0020\x0065\x006e\x0020\x0069\x006e\x0067\x006c\x00e9\x0073"},
        {L"quz-EC", L"\x0047\x0072\x0065\x0067\x006f\x0072\x0069\x0061\x006e\x0020\x0043\x0061\x006c\x0065\x006e\x0064\x0061\x0072\x0020\x0028\x0055\x0053\x0029"},
    };
    static const SYSTEMTIME Date = {2026, 4, 0, 3};
    WCHAR Text[80];
    DWORD Number;
    unsigned int Index;
    INT Size;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        struct regional_calendar_ids Ids = {{0}, 0};
        const WCHAR *Locale = Cases[Index].Locale;

        Result = EnumCalendarInfoExEx(CaptureRegionalCalendarId, Locale, ENUM_ALL_CALENDARS, NULL,
                                       CAL_ICALINTVALUE, (LPARAM)&Ids);
        ok(Result && Ids.Count == 2 && Ids.Values[0] == CAL_GREGORIAN && Ids.Values[1] == CAL_GREGORIAN_US,
           "%s returned %u calendars, first %lu and second %lu.\n",
           wine_dbgstr_w(Locale), Ids.Count, Ids.Values[0], Ids.Values[1]);
        Number = 0xdeadbeef;
        Size = GetLocaleInfoEx(Locale, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                               (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Size == 2 && Number == CAL_GREGORIAN_US, "%s optional calendar returned %lu (%d).\n",
           wine_dbgstr_w(Locale), Number, Size);
        Size = GetCalendarInfoEx(Locale, CAL_GREGORIAN_US, NULL, CAL_SCALNAME | CAL_NOUSEROVERRIDE,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Label) + 1 && !wcscmp(Text, Cases[Index].Label),
           "%s calendar name returned %s (%d).\n", wine_dbgstr_w(Locale),
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetDateFormatEx(Locale, DATE_SHORTDATE | DATE_USE_ALT_CALENDAR,
                               &Date, NULL, Text, ARRAYSIZE(Text), NULL);
        ok(Size == 9 && !wcscmp(Text, L"4/3/2026"), "%s alternate short date returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestRegionalFirstChoiceHijriRegistration(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Label;
        const WCHAR *ShortDate;
        const WCHAR *RenderedDate;
    } Cases[] =
    {
        {L"kk-Arab-CN", L"\x0418\x0441\x043b\x0430\x043c\x0020\x043a\x04af\x043d\x0442\x0456\x0437\x0431\x0435\x0441\x0456", L"dd.MM.yyyy", L"\x0031\x0036\x0020\x049a\x0430\x0437\x0430\x043d\x0020\x0031\x0034\x0034\x0037\x0020\x0436\x002e"},
        {L"kk-KZ", L"\x0418\x0441\x043b\x0430\x043c\x0020\x043a\x04af\x043d\x0442\x0456\x0437\x0431\x0435\x0441\x0456", L"dd.MM.yyyy", L"\x0031\x0036\x0020\x049a\x0430\x0437\x0430\x043d\x0020\x0031\x0034\x0034\x0037\x0020\x0436\x002e"},
        {L"ky-KG", L"\x0418\x0441\x043b\x0430\x043c\x0020\x0436\x044b\x043b\x043d\x0430\x0430\x043c\x0430\x0441\x044b", L"dd.MM.yy", L"\x0031\x0036\x002d\x0442\x043e\x0433\x0443\x0437\x0434\x0443\x043d\x0020\x0430\x0439\x044b\x0020\x0031\x0034\x0034\x0037\x002d\x0436\x002e"},
        {L"ms-BN", L"Kalendar Islam", L"dd/MM/yyyy", L"16 Syawal 1447"},
        {L"nqo-GN", L"\x07dd\x07ce\x07f2\x07d8\x07cc\x0020\x07db\x07ca\x07ec\x07f2\x07de\x07ce\x07f2", L"dd/MM/yyyy", L"\x07db\x07cc\x07ec\x07e3\x07cc\x07ec\x07f2\x07df\x07cf\x07f2\x002c\x0020\x07e1\x07cc\x07ec\x07f2\x07de\x07ca\x07d9\x07cf\x0020\x0031\x0036\x002c\x0020\x0031\x0034\x0034\x0037"},
        {L"tt-RU", L"\x04ba\x0438\x0497\x0440\x0438\x0020\x043a\x0430\x043b\x0435\x043d\x0434\x0430\x0440\x044c", L"dd.MM.yyyy", L"\x0031\x0036\x0020\x0428\x04d9\x04af\x0432\x04d9\x043b\x0020\x0031\x0034\x0034\x0037"},
        {L"ug-CN", L"\x06be\x0649\x062c\x0631\x0649\x064a\x06d5\x0020\x0643\x0627\x0644\x06d0\x0646\x062f\x0627\x0631\x0649", L"yyyy-M-d", L"\x0031\x0034\x0034\x0037\x002d\x064a\x0649\x0644\x0020\x0031\x0036\x002d\x0634\x06d5\x06cb\x06cb\x0627\x0644"},
        {L"ur-IN", L"\x06c1\x062c\x0631\x06cc\x00a0\x062a\x0642\x0648\x06cc\x0645", L"dd/MM/yyyy", L"\x0031\x0036\x0020\x0634\x0648\x0627\x0644\x002c\x0020\x0031\x0034\x0034\x0037"},
        {L"wo-SN", L"Islamic Calendar", L"dd/MM/yyyy", L"\x00c0\x006a\x006a\x0075\x006d\x0061\x0020\x0031\x0036\x0020\x004b\x006f\x0072\x0069\x0020\x0031\x0034\x0034\x0037"},
        {L"yo-NG", L"\x004b\x00e0\x006c\x1eb9\x0301\x0144\x0064\x00e0\x0020\x004c\x00e1\x0072\x00fa\x0062\x00e1\x0077\x00e1", L"d/M/yyyy", L"\x1eb8\x0074\x00ec\x002c\x0020\x0031\x0036\x0020\x004f\x1e63\x0075\x0020\x0053\x0068\x0061\x0077\x0077\x0061\x006c\x002c\x0020\x0031\x0034\x0034\x0037"},
    };
    const SYSTEMTIME Date = {2026, 4, 0, 3};
    WCHAR Text[160];
    DWORD Number;
    unsigned int Index;
    INT Size;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        struct regional_calendar_ids Ids = {{0}, 0};
        const WCHAR *Locale = Cases[Index].Locale;

        Result = EnumCalendarInfoExEx(CaptureRegionalCalendarId, Locale, ENUM_ALL_CALENDARS, NULL,
                                       CAL_ICALINTVALUE, (LPARAM)&Ids);
        ok(Result && Ids.Count == 2 && Ids.Values[0] == CAL_GREGORIAN && Ids.Values[1] == CAL_HIJRI,
           "%s returned %u calendars, first %lu and second %lu.\n",
           wine_dbgstr_w(Locale), Ids.Count, Ids.Values[0], Ids.Values[1]);
        Number = 0xdeadbeef;
        Size = GetLocaleInfoEx(Locale, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                               (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Size == 2 && Number == CAL_HIJRI, "%s optional calendar returned %lu (%d).\n",
           wine_dbgstr_w(Locale), Number, Size);
        Size = GetCalendarInfoEx(Locale, CAL_HIJRI, NULL, CAL_SCALNAME, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Label) + 1 && !wcscmp(Text, Cases[Index].Label),
           "%s Hijri label returned %s (%d).\n", wine_dbgstr_w(Locale),
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetCalendarInfoEx(Locale, CAL_HIJRI, NULL, CAL_SSHORTDATE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].ShortDate) + 1 && !wcscmp(Text, Cases[Index].ShortDate),
           "%s Hijri short picture returned %s (%d).\n", wine_dbgstr_w(Locale),
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetDateFormatEx(Locale, DATE_LONGDATE | DATE_USE_ALT_CALENDAR, &Date,
                               NULL, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].RenderedDate) + 1 && !wcscmp(Text, Cases[Index].RenderedDate),
           "%s Hijri date returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestRegionalLegacyGregorianRegistration(void)
{
    static const struct
    {
        const WCHAR *Locale;
        UINT Count;
        CALID Calendars[8];
        CALID Optional;
        CALID Calendar;
        const WCHAR *UsLabel;
        const WCHAR *Label;
        const WCHAR *Picture;
    } Cases[] =
    {
        {
            L"ar", 7,
            {CAL_UMALQURA, CAL_HIJRI, CAL_GREGORIAN_US, CAL_GREGORIAN_ME_FRENCH,
             CAL_GREGORIAN_ARABIC, CAL_GREGORIAN, CAL_GREGORIAN_XLIT_FRENCH},
            CAL_HIJRI, CAL_GREGORIAN_ARABIC,
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x00a0\x0028\x0625\x0646\x062c\x0644\x064a\x0632\x064a\x0029\x200f",
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x00a0\x0028\x0639\x0631\x0628\x064a\x0029\x200f",
            L"MM/dd/yyyy",
        },
        {
            L"ar-AE", 7,
            {CAL_GREGORIAN, CAL_UMALQURA, CAL_HIJRI, CAL_GREGORIAN_US,
             CAL_GREGORIAN_ME_FRENCH, CAL_GREGORIAN_ARABIC, CAL_GREGORIAN_XLIT_FRENCH},
            CAL_UMALQURA, CAL_GREGORIAN_ME_FRENCH,
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x00a0\x0028\x0625\x0646\x062c\x0644\x064a\x0632\x064a\x0029\x200f",
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x0020\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x0020\x0028\x0641\x0631\x0646\x0633\x064a\x0029\x200f",
            L"MM/dd/yyyy",
        },
        {
            L"ar-DZ", 7,
            {CAL_GREGORIAN, CAL_HIJRI, CAL_UMALQURA, CAL_GREGORIAN_US,
             CAL_GREGORIAN_ME_FRENCH, CAL_GREGORIAN_ARABIC, CAL_GREGORIAN_XLIT_ENGLISH},
            CAL_HIJRI, CAL_GREGORIAN_XLIT_ENGLISH,
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x00a0\x0028\x0625\x0646\x062c\x0644\x064a\x0632\x064a\x0029\x200f",
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x0020\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x0020\x0028\x062a\x0633\x0645\x064a\x0629\x0020\x0625\x0646\x062c\x0644\x064a\x0632"
            L"\x064a\x0629\x0020\x0635\x0648\x062a\x064a\x0629\x0029\x200f",
            L"MM/dd/yyyy",
        },
        {
            L"ar-EG", 8,
            {CAL_GREGORIAN, CAL_UMALQURA, CAL_GREGORIAN_XLIT_ENGLISH, CAL_HIJRI,
             CAL_GREGORIAN_US, CAL_GREGORIAN_ME_FRENCH, CAL_GREGORIAN_ARABIC, CAL_GREGORIAN_XLIT_FRENCH},
            CAL_UMALQURA, CAL_GREGORIAN_XLIT_FRENCH,
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x0020\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x0020\x0028\x0625\x0646\x062c\x0644\x064a\x0632\x064a\x0029\x200f",
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x0020\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x0020\x0028\x062a\x0633\x0645\x064a\x0629\x0020\x0641\x0631\x0646\x0633\x064a\x0629"
            L"\x0029\x200f",
            L"MM/dd/yyyy",
        },
        {
            L"ar-IQ", 7,
            {CAL_GREGORIAN, CAL_UMALQURA, CAL_HIJRI, CAL_GREGORIAN_US,
             CAL_GREGORIAN_ME_FRENCH, CAL_GREGORIAN_XLIT_ENGLISH, CAL_GREGORIAN_XLIT_FRENCH},
            CAL_UMALQURA, CAL_GREGORIAN_ME_FRENCH,
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x00a0\x0020\x0028\x0625\x0646\x062c\x0644\x064a\x0632\x064a\x0029\x200f",
            L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0645\x064a\x0644\x0627\x062f"
            L"\x064a\x00a0\x0028\x0641\x0631\x0646\x0633\x064a\x0029\x200f",
            L"MM/dd/yyyy",
        },
        {
            L"en-ZW", 3,
            {CAL_GREGORIAN, CAL_GREGORIAN_US, CAL_HIJRI},
            CAL_GREGORIAN_US, CAL_HIJRI,
            L"Gregorian Calendar (English)",
            L"Islamic Calendar",
            L"dd/MM/yyyy",
        },
        {
            L"fa-IR", 6,
            {CAL_PERSIAN, CAL_GREGORIAN, CAL_HIJRI, CAL_GREGORIAN_US,
             CAL_GREGORIAN_XLIT_FRENCH, CAL_GREGORIAN_XLIT_ENGLISH},
            CAL_GREGORIAN, CAL_GREGORIAN_XLIT_FRENCH,
            L"\x0645\x06cc\x0644\x0627\x062f\x06cc\x0020\x0028\x0627\x0646\x06af\x0644\x06cc\x0633\x06cc"
            L"\x0029\x200f",
            L"\x062a\x0642\x0648\x064a\x0645\x00a0\x0645\x064a\x0644\x0627\x062f\x0649\x00a0\x0028\x0628"
            L"\x0631\x06af\x0631\x062f\x0627\x0646\x00a0\x0641\x0631\x0627\x0646\x0633\x0647\x0029\x200f",
            L"MM/dd/yyyy",
        },
        {
            L"km-KH", 3,
            {CAL_GREGORIAN, CAL_GREGORIAN_US, CAL_GREGORIAN_XLIT_ENGLISH},
            CAL_GREGORIAN_US, CAL_GREGORIAN_XLIT_ENGLISH,
            L"Soriyeakitek",
            L"\x1782\x17d2\x179a\x17c1\x1780\x17a0\x17d2\x1782\x17d0\x179a\x17b8\x1799\x17b6\x1793",
            L"MM/dd/yyyy",
        },
        {
            L"prs", 6,
            {CAL_PERSIAN, CAL_GREGORIAN, CAL_HIJRI, CAL_GREGORIAN_US,
             CAL_GREGORIAN_XLIT_FRENCH, CAL_GREGORIAN_XLIT_ENGLISH},
            CAL_GREGORIAN, CAL_GREGORIAN_XLIT_ENGLISH,
            L"\x0645\x06cc\x0644\x0627\x062f\x06cc\x0020\x0028\x0627\x0646\x06af\x0644\x06cc\x0633\x06cc"
            L"\x0029\x200f",
            L"\x062a\x0642\x0648\x064a\x0645\x0020\x0645\x064a\x0644\x0627\x062f\x064a\x0028\x062a\x0642"
            L"\x0648\x06cc\x0645\x0020\x0627\x0646\x06af\x0644\x06cc\x0633\x06cc\x0020\x0635\x0648\x062a"
            L"\x06cc\x0029\x200f",
            L"MM/dd/yyyy",
        },
    };
    unsigned int Index;
    WCHAR Text[128];
    DWORD Number;
    BOOL Result;
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        struct regional_calendar_ids Ids = {{0}, 0};
        const WCHAR *Locale = Cases[Index].Locale;
        const CALID Calendar = Cases[Index].Calendar;

        Result = EnumCalendarInfoExEx(CaptureRegionalCalendarId, Locale, ENUM_ALL_CALENDARS, NULL,
                                       CAL_ICALINTVALUE, (LPARAM)&Ids);
        ok(Result && Ids.Count == Cases[Index].Count &&
           !memcmp(Ids.Values, Cases[Index].Calendars, Ids.Count * sizeof(CALID)),
           "%s returned %u calendars or an unexpected order.\n", wine_dbgstr_w(Locale), Ids.Count);
        Number = 0xdeadbeef;
        Size = GetLocaleInfoEx(Locale, LOCALE_IOPTIONALCALENDAR | LOCALE_RETURN_NUMBER | LOCALE_NOUSEROVERRIDE,
                               (WCHAR *)&Number, sizeof(Number) / sizeof(WCHAR));
        ok(Size == 2 && Number == Cases[Index].Optional, "%s optional calendar returned %lu (%d).\n",
           wine_dbgstr_w(Locale), Number, Size);
        Size = GetCalendarInfoEx(Locale, CAL_GREGORIAN_US, NULL, CAL_SCALNAME, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].UsLabel) + 1 && !wcscmp(Text, Cases[Index].UsLabel),
           "%s U.S. Gregorian calendar name returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetCalendarInfoEx(Locale, Calendar, NULL, CAL_SCALNAME, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Label) + 1 && !wcscmp(Text, Cases[Index].Label),
           "%s calendar %lu name returned %s (%d).\n",
           wine_dbgstr_w(Locale), Calendar, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetCalendarInfoEx(Locale, Calendar, NULL, CAL_SSHORTDATE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Picture) + 1 && !wcscmp(Text, Cases[Index].Picture),
           "%s calendar %lu short picture returned %s (%d).\n",
           wine_dbgstr_w(Locale), Calendar, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestArabicHijriCalendarProfiles(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ar", CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"ar-AE", CAL_SSHORTESTDAYNAME3, L"\x0631"},
        {L"ar-BH", CAL_SYEARMONTH, L"MMMM, yyyy"},
        {L"ar-DZ", CAL_SSHORTDATE, L"dd-MM-yyyy"},
        {L"ar-EG", CAL_SSHORTESTDAYNAME4, L"\x062e"},
        {L"ar-IQ", CAL_SERASTRING, L"\x0628\x0639\x062f\x0020\x0627\x0644\x0647\x062c\x0631\x0629"},
        {L"ar-LY", CAL_SLONGDATE, L"dd MMMM, yyyy"},
        {L"ar-OM", CAL_SABBREVERASTRING, L"\x0647\x0640"},
        {L"ar-SA", CAL_SSHORTESTDAYNAME6, L"\x0633"},
        {L"ar-SD", CAL_SSHORTESTDAYNAME7, L"\x062d"},
        {L"ar-SY", CAL_SYEARMONTH, L"MMMM, yyyy"},
        {L"ar-YE", CAL_SMONTHDAY, L"dd MMMM"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetCalendarInfoEx(Cases[Index].Locale, CAL_HIJRI, NULL,
                                 Cases[Index].Type | CAL_NOUSEROVERRIDE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Expected) + 1 && !wcscmp(Text, Cases[Index].Expected),
           "%s Hijri field %lu returned %s (%d).\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Type, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestCommonRegionalHijriCalendarProfiles(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ar-DJ", CAL_SLONGDATE, L"dd/MM/yyyy"},
        {L"ar-DJ", CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"ar-PS", CAL_SLONGDATE, L"dd/MM/yyyy"},
        {L"ar-PS", CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"ckb-IR", CAL_SLONGDATE, L"dd/MM/yyyy"},
        {L"ckb-IR", CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"ku-Arab-IR", CAL_SLONGDATE, L"dd/MM/yyyy"},
        {L"ku-Arab-IR", CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"lrc-IR", CAL_SLONGDATE, L"dd/MM/yyyy"},
        {L"lrc-IR", CAL_SSHORTESTDAYNAME1, L"\x0646"},
        {L"mzn-IR", CAL_SLONGDATE, L"dd/MM/yyyy"},
        {L"mzn-IR", CAL_SSHORTESTDAYNAME1, L"\x0646"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetCalendarInfoEx(Cases[Index].Locale, CAL_HIJRI, NULL,
                                 Cases[Index].Type | CAL_NOUSEROVERRIDE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Expected) + 1 && !wcscmp(Text, Cases[Index].Expected),
           "%s Hijri field %lu returned %s (%d).\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Type, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestLocalizedRegionalHijriCalendarProfiles(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"en-IL", CAL_SLONGDATE, L"dd MMMM yyyy"},
        {L"en-IL", CAL_SSHORTESTDAYNAME1, L"M"},
        {L"fa-IR", CAL_SLONGDATE, L"dddd, dd MMMM yyyy"},
        {L"fa-IR", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"prs", CAL_SLONGDATE, L"dddd, dd MMMM yyyy"},
        {L"prs", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"prs-AF", CAL_SLONGDATE, L"yyyy, dd, MMMM, dddd"},
        {L"prs-AF", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"sd-Arab-PK", CAL_SLONGDATE, L"dddd, dd MMMM, yyyy"},
        {L"sd-Arab-PK", CAL_SSHORTESTDAYNAME1, L"\x0627\x06b1"},
        {L"ps-AF", CAL_SLONGDATE, L"yyyy, dd, MMMM, dddd"},
        {L"ps-AF", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"ur-PK", CAL_SLONGDATE, L"dd MMMM, yyyy"},
        {L"ur-PK", CAL_SSHORTESTDAYNAME1, L"\x067e"},
        {L"uz-Arab-AF", CAL_SLONGDATE, L"d MMMM yyyy"},
        {L"uz-Arab-AF", CAL_SSHORTESTDAYNAME1, L"\x062f\x0648\x0634"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetCalendarInfoEx(Cases[Index].Locale, CAL_HIJRI, NULL,
                                 Cases[Index].Type | CAL_NOUSEROVERRIDE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Expected) + 1 && !wcscmp(Text, Cases[Index].Expected),
           "%s Hijri field %lu returned %s (%d).\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Type, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestRelativeDateMonthWidth(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
    } Cases[] =
    {
        {L"en-US", L"dddd, MMMM d"},
        {L"aa-DJ", L"MMMM d, dddd"},
        {L"agq-CM", L"dddd d MMMM"},
        {L"ga-IE", L"dddd d MMMM"},
        {L"fr-FR", L"dddd d MMMM"},
        {L"ru-RU", L"dddd, d MMMM"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        const WCHAR *Locale = Cases[Index].Locale;
        const WCHAR *Picture = Cases[Index].Picture;

        Size = GetLocaleInfoEx(Locale, LOCALE_SRELATIVELONGDATE | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text));
        ok(Size == lstrlenW(Picture) + 1 && !wcscmp(Text, Picture),
           "%s locale relative picture returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetCalendarInfoEx(Locale, CAL_GREGORIAN, NULL, CAL_SRELATIVELONGDATE | CAL_NOUSEROVERRIDE,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Picture) + 1 && !wcscmp(Text, Picture),
           "%s Gregorian relative picture returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestRegionalRelativeDatePictures(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Picture;
    } Cases[] =
    {
        {L"ar-EG", L"\x0064\x0064\x0064\x0064\x060c\x0020\x0064\x0064\x0020\x004d\x004d\x004d\x004d"},
        {L"es-ES", L"dddd, d' de 'MMMM"},
        {L"es-US", L"dddd, MMMM d"},
        {L"ja-JP", L"\x004d\x0027\x6708\x0027\x0064\x0027\x65e5\x0020\x0028\x0027\x0064\x0064\x0064\x0027\x0029\x0027"},
        {L"zh-TW", L"\x004d\x0027\x6708\x0027\x0064\x0027\x65e5\x0027\x0064\x0064\x0064\x0064"},
        {L"ko-KR", L"\x004d\x0027\xc6d4\x0027\x0020\x0064\x0027\xc77c\x0027\x0020\x0064\x0064\x0064\x0064"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        const WCHAR *Locale = Cases[Index].Locale;
        const WCHAR *Picture = Cases[Index].Picture;

        Size = GetLocaleInfoEx(Locale, LOCALE_SRELATIVELONGDATE | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text));
        ok(Size == lstrlenW(Picture) + 1 && !wcscmp(Text, Picture),
           "%s locale relative picture returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
        Size = GetCalendarInfoEx(Locale, CAL_GREGORIAN, NULL, CAL_SRELATIVELONGDATE | CAL_NOUSEROVERRIDE,
                                 Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Picture) + 1 && !wcscmp(Text, Picture),
           "%s Gregorian relative picture returned %s (%d).\n",
           wine_dbgstr_w(Locale), wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestSharedCalendarRelativeDatePictures(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        const WCHAR *Picture;
    } Cases[] =
    {
        {L"en-US", CAL_GREGORIAN_US, L"dddd, MMMM dd"},
        {L"ja-JP", CAL_JAPAN, L"\x004d\x0027\x6708\x0027\x0064\x0027\x65e5\x0027\x0064\x0064\x0064\x0064"},
        {L"ko-KR", CAL_KOREA, L"\x004d\x0027\xc6d4\x0027\x0020\x0064\x0027\xc77c\x0027\x0020\x0064\x0064\x0064\x0064"},
        {L"th-TH", CAL_THAI, L"\x0027\x0e27\x0e31\x0e19\x0027\x0064\x0064\x0064\x0064\x0027\x0e17\x0e35\x0e48\x0027\x0020\x0064\x0020\x004d\x004d\x004d\x004d"},
        {L"he-IL", CAL_HEBREW, L"dddd dd MMMM"},
        {L"ar-AE", CAL_GREGORIAN_ME_FRENCH, L"dddd, dd MMMM"},
        {L"ar-AE", CAL_GREGORIAN_ARABIC, L"dddd, dd MMMM"},
        {L"ar-DZ", CAL_GREGORIAN_XLIT_ENGLISH, L"dddd, dd MMMM"},
        {L"ar-AE", CAL_GREGORIAN_XLIT_FRENCH, L"dddd, dd MMMM"},
        {L"ar-SA", CAL_UMALQURA, L"dddd, dd MMMM"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        const WCHAR *Picture = Cases[Index].Picture;

        Size = GetCalendarInfoEx(Cases[Index].Locale, Cases[Index].Calendar, NULL,
                                 CAL_SRELATIVELONGDATE | CAL_NOUSEROVERRIDE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Picture) + 1 && !wcscmp(Text, Picture),
           "%s calendar %lu relative picture returned %s (%d).\n",
           wine_dbgstr_w(Cases[Index].Locale), Cases[Index].Calendar,
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestRegionalIslamicRelativeDatePictures(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        const WCHAR *Picture;
    } Cases[] =
    {
        {L"aa-DJ", CAL_HIJRI, L"dddd, dd MMMM"},
        {L"az", CAL_HIJRI, L"d MMMM, dddd"},
        {L"ckb", CAL_HIJRI, L"ddd, d MMMM"},
        {L"ckb", CAL_PERSIAN, L"ddd, d MMMM"},
        {L"ckb-IR", CAL_PERSIAN, L"dddd, d MMMM"},
        {L"dv", CAL_HIJRI, L"'('dddd')' MMMM dd"},
        {L"fa", CAL_HIJRI, L"dddd, d MMMM"},
        {L"ff", CAL_HIJRI, L"dddd d MMMM"},
        {L"nqo", CAL_HIJRI, L"dddd, MMMM d"},
        {L"pa-Arab", CAL_HIJRI, L"dddd dd MMMM"},
        {L"tr", CAL_HIJRI, L"d MMMM dddd"},
        {L"ug", CAL_HIJRI, L"\x0027\x064a\x0649\x0644\x0027\x0020\x0064\x002d\x004d\x004d\x004d\x004d\x0020\x0064\x0064\x0064\x0064"},
        {L"uz", CAL_HIJRI, L"dddd, d-MMMM"},
        {L"uz-Arab", CAL_PERSIAN, L"dddd, d-MMMM"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        const WCHAR *Picture = Cases[Index].Picture;

        Size = GetCalendarInfoEx(Cases[Index].Locale, Cases[Index].Calendar, NULL,
                                 CAL_SRELATIVELONGDATE | CAL_NOUSEROVERRIDE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Picture) + 1 && !wcscmp(Text, Picture),
           "%s calendar %lu relative picture returned %s (%d).\n",
           wine_dbgstr_w(Cases[Index].Locale), Cases[Index].Calendar,
           wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestRegionalPersianCalendarProfiles(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALTYPE Type;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"ckb-IQ", CAL_SSHORTDATE, L"yyyy/MM/dd"},
        {L"ckb-IQ", CAL_SLONGDATE, L"dddd, d MMMM, yyyy"},
        {L"ku-Latn-IQ", CAL_SYEARMONTH, L"MMMM, yyyy"},
        {L"ku-Latn-SY", CAL_SMONTHDAY, L"d MMMM"},
        {L"ku-Arab-IQ", CAL_SERASTRING, L"\x0647\x0640"},
        {L"ku-Latn-TR", CAL_SABBREVERASTRING, L"\x0647\x0640"},
        {L"fa-IR", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"ckb-IR", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"lrc-IR", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"prs-AF", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"ps-AF", CAL_SSHORTESTDAYNAME1, L"\x062f"},
        {L"uz-Arab-AF", CAL_SSHORTESTDAYNAME1, L"\x062f\x002e"},
    };
    unsigned int Index;
    WCHAR Text[128];
    INT Size;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Size = GetCalendarInfoEx(Cases[Index].Locale, CAL_PERSIAN, NULL,
                                 Cases[Index].Type | CAL_NOUSEROVERRIDE, Text, ARRAYSIZE(Text), NULL);
        ok(Size == lstrlenW(Cases[Index].Expected) + 1 && !wcscmp(Text, Cases[Index].Expected),
           "%s Persian field %lu returned %s (%d).\n", wine_dbgstr_w(Cases[Index].Locale),
           Cases[Index].Type, wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    }
}

static void TestNeutralThaiDatePictures(void)
{
    static const WCHAR Locale[] = L"th";
    static const WCHAR LongPicture[] = L"'\x0e27\x0e31\x0e19'dddd'\x0e17\x0e35\x0e48' d MMMM yyyy";
    WCHAR Text[128];
    unsigned int ShortCounts[3] = {0}, LongCounts[3] = {0};
    INT Size;
    BOOL Result;

    Size = GetLocaleInfoEx(Locale, LOCALE_SLONGDATE | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text));
    ok(Size == ARRAYSIZE(LongPicture) && !wcscmp(Text, LongPicture),
       "Neutral Thai long date picture returned %s (%d).\n", wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    Size = GetCalendarInfoEx(Locale, CAL_GREGORIAN, NULL, CAL_SLONGDATE | CAL_NOUSEROVERRIDE,
                             Text, ARRAYSIZE(Text), NULL);
    ok(Size == ARRAYSIZE(LongPicture) && !wcscmp(Text, LongPicture),
       "Neutral Thai Gregorian long picture returned %s (%d).\n", wine_dbgstr_w(Size > 0 ? Text : NULL), Size);
    Result = EnumDateFormatsExEx(CountThaiPicture, Locale, DATE_SHORTDATE, (LPARAM)ShortCounts);
    ok(Result && ShortCounts[0] == 7 && ShortCounts[1] == 7 && !ShortCounts[2],
       "Neutral Thai short picture counts were %u, %u, %u.\n", ShortCounts[0], ShortCounts[1], ShortCounts[2]);
    Result = EnumDateFormatsExEx(CountThaiPicture, Locale, DATE_LONGDATE, (LPARAM)LongCounts);
    ok(Result && LongCounts[0] == 3 && LongCounts[1] == 3 && !LongCounts[2],
       "Neutral Thai long picture counts were %u, %u, %u.\n", LongCounts[0], LongCounts[1], LongCounts[2]);
}

static void TestArabicGregorianEraAbbreviations(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Era;
    } Cases[] =
    {
        {L"ar", L"AD"},
        {L"ar-EH", L"AD"},
        {L"ar-SA", L"AD"},
        {L"ar-AE", L"\x0645"},
    };
    WCHAR Text[48];
    unsigned int Index;
    INT Length;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Length = GetCalendarInfoEx(Cases[Index].Locale, CAL_GREGORIAN, NULL,
                                   CAL_SABBREVERASTRING | CAL_NOUSEROVERRIDE,
                                   Text, ARRAYSIZE(Text), NULL);
        ok(Length == wcslen(Cases[Index].Era) + 1 && !wcscmp(Text, Cases[Index].Era),
           "Gregorian era abbreviation for %ls returned %d and %s.\n",
           Cases[Index].Locale, Length, Length > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestArabicGregorianFullEraNames(void)
{
    static const struct
    {
        const WCHAR *Locale;
        const WCHAR *Era;
    } Cases[] =
    {
        {L"ar", L"A.D."},
        {L"ar-EH", L"A.D."},
        {L"ar-SA", L"A.D."},
        {L"ar-AE", L"\x0645"},
    };
    WCHAR Text[48];
    unsigned int Index;
    INT Length;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Length = GetCalendarInfoEx(Cases[Index].Locale, CAL_GREGORIAN, NULL,
                                   CAL_SERASTRING | CAL_NOUSEROVERRIDE,
                                   Text, ARRAYSIZE(Text), NULL);
        ok(Length == wcslen(Cases[Index].Era) + 1 && !wcscmp(Text, Cases[Index].Era),
           "Gregorian era name for %ls returned %d and %s.\n",
           Cases[Index].Locale, Length, Length > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestRegionalCalendarDisplayNames(void)
{
    static const struct
    {
        const WCHAR *Locale;
        CALID Calendar;
        const WCHAR *Name;
    } Cases[] =
    {
        {L"\x0061\x0072\x002d\x0044\x005a", CAL_GREGORIAN, L"\x0627\x0644\x062a\x0642\x0648\x064a\x0645\x00a0\x0627\x0644\x0645\x064a\x0644\x0627\x062f\x064a\x00a0\x0028\x062a\x0633\x0645\x064a\x0629\x00a0\x0641\x0631\x0646\x0633\x064a\x0629\x0029\x200f"},
        {L"\x0061\x0073\x002d\x0049\x004e", CAL_GREGORIAN, L"\x0987\x0982\x09f0\x09be\x099c\x09c0\x0020\x0995\x09c7\x09b2\x09c7\x09a3\x09cd\x09a1\x09be\x09f0"},
        {L"\x0061\x007a\x002d\x004c\x0061\x0074\x006e\x002d\x0041\x005a", CAL_GREGORIAN, L"\x0051\x0072\x0065\x0071\x006f\x0072\x0069\x0061\x006e\x0020\x0074\x0259\x0071\x0076\x0069\x006d\x0069"},
        {L"\x0062\x0061\x002d\x0052\x0055", CAL_GREGORIAN, L"\x0413\x0440\x0438\x0433\x043e\x0440\x0438\x0430\x043d\x043a\x0430\x043b\x0435\x043d\x0434\x0430\x0440\x044b"},
        {L"\x0062\x0067\x002d\x0042\x0047", CAL_GREGORIAN, L"\x0413\x0440\x0435\x0433\x043e\x0440\x0438\x0430\x043d\x0441\x043a\x0438\x0020\x043a\x0430\x043b\x0435\x043d\x0434\x0430\x0440"},
        {L"\x0062\x006e\x002d\x0049\x004e", CAL_GREGORIAN, L"\x0987\x0982\x09b0\x09c7\x099c\x09c0\x0020\x0995\x09cd\x09af\x09be\x09b2\x09c7\x09a8\x09cd\x09a1\x09be\x09b0"},
        {L"\x0074\x0068", CAL_THAI, L"\x0e1e\x0e38\x0e17\x0e18\x0e28\x0e31\x0e01\x0e23\x0e32\x0e0a"},
        {L"\x0061\x0073", CAL_GREGORIAN, L"\x0987\x0982\x09f0\x09be\x099c\x09c0\x0020\x0995\x09c7\x09b2\x09c7\x09a3\x09cd\x09a1\x09be\x09f0"},
        {L"\x0061\x007a", CAL_GREGORIAN, L"\x0051\x0072\x0065\x0071\x006f\x0072\x0069\x0061\x006e\x0020\x0074\x0259\x0071\x0076\x0069\x006d\x0069"},
        {L"\x0062\x0061", CAL_GREGORIAN, L"\x0413\x0440\x0438\x0433\x043e\x0440\x0438\x0430\x043d\x043a\x0430\x043b\x0435\x043d\x0434\x0430\x0440\x044b"},
        {L"\x0062\x0067", CAL_GREGORIAN, L"\x0413\x0440\x0435\x0433\x043e\x0440\x0438\x0430\x043d\x0441\x043a\x0438\x0020\x043a\x0430\x043b\x0435\x043d\x0434\x0430\x0440"},
        {L"\x0063\x0068\x0072", CAL_GREGORIAN, L"\x13a6\x13b4\x13aa\x13b5\x13ef\x13c2\x0020\x13c5\x13d9\x0020\x13d7\x13ce\x13cd\x13d7"},
        {L"\x0061\x0061", CAL_GREGORIAN, L"\x0047\x0072\x0065\x0067\x006f\x0072\x0069\x0061\x006e\x0020\x0043\x0061\x006c\x0065\x006e\x0064\x0061\x0072"},
        {L"\x0061\x0067\x0071", CAL_GREGORIAN, L"\x0047\x0072\x0065\x0067\x006f\x0072\x0069\x0061\x006e\x0020\x0043\x0061\x006c\x0065\x006e\x0064\x0061\x0072"},
        {L"\x0061\x0072\x006e", CAL_GREGORIAN, L"\x0063\x0061\x006c\x0065\x006e\x0064\x0061\x0072\x0069\x006f\x0020\x0067\x0072\x0065\x0067\x006f\x0072\x0069\x0061\x006e\x006f"},
        {L"\x0061\x0073\x0061", CAL_GREGORIAN, L"\x0047\x0072\x0065\x0067\x006f\x0072\x0069\x0061\x006e\x0020\x0043\x0061\x006c\x0065\x006e\x0064\x0061\x0072"},
        {L"\x0061\x007a\x002d\x0043\x0079\x0072\x006c", CAL_GREGORIAN, L"\x0413\x0440\x0438\x0443\x043e\x0440\x0438\x0430\x043d"},
        {L"\x0062\x0061\x0073", CAL_GREGORIAN, L"\x0047\x0072\x0065\x0067\x006f\x0072\x0069\x0061\x006e\x0020\x0043\x0061\x006c\x0065\x006e\x0064\x0061\x0072"},
    };
    WCHAR Text[96];
    unsigned int Index;
    INT Length;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Length = GetCalendarInfoEx(Cases[Index].Locale, Cases[Index].Calendar, NULL,
                                   CAL_SCALNAME | CAL_NOUSEROVERRIDE,
                                   Text, ARRAYSIZE(Text), NULL);
        ok(Length == wcslen(Cases[Index].Name) + 1 && !wcscmp(Text, Cases[Index].Name),
           "Calendar name for %ls and calendar %lu returned %d and %s.\n",
           Cases[Index].Locale, Cases[Index].Calendar, Length,
           Length > 0 ? wine_dbgstr_w(Text) : "(none)");
    }
}

static void TestCalendarYearOverrideBounds(CALID Calendar)
{
    static const struct
    {
        const WCHAR *Wide;
        const char *Ansi;
        const WCHAR *Expected;
    } Cases[] =
    {
        {L"98", "98", NULL},
        {L"99", "99", L"99"},
        {L"0099", "0099", L"0099"},
        {L"00099", "00099", NULL},
        {L"9999", "9999", L"9999"},
        {L"10000", "10000", NULL},
    };
    WCHAR Saved[32], Value[32];
    const WCHAR *Expected;
    DWORD Error, Year;
    INT Length;
    int Set;
    unsigned int Index, Ansi;
    BOOL Restored = TRUE;

    Length = GetCalendarInfoW(LOCALE_USER_DEFAULT, Calendar, CAL_ITWODIGITYEARMAX,
                              Saved, ARRAYSIZE(Saved), NULL);
    ok(Length > 0, "Reading the original calendar year override failed.\n");
    if (Length <= 0)
        return;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Expected = Cases[Index].Expected ? Cases[Index].Expected : Saved;
        for (Ansi = 0; Ansi < 2; ++Ansi)
        {
            SetLastError(0xdeadbeef);
            Set = Ansi
                ? SetCalendarInfoA(LOCALE_USER_DEFAULT, Calendar, CAL_ITWODIGITYEARMAX, Cases[Index].Ansi)
                : SetCalendarInfoW(LOCALE_USER_DEFAULT, Calendar, CAL_ITWODIGITYEARMAX, Cases[Index].Wide);
            Error = GetLastError();
            ok(Cases[Index].Expected ? Set != 0 : Set == 0 && Error == ERROR_INVALID_PARAMETER,
               "Calendar override %ls mode %u returned %d, error %lu.\n", Cases[Index].Wide, Ansi, Set, Error);
            Length = GetCalendarInfoW(LOCALE_USER_DEFAULT, Calendar, CAL_ITWODIGITYEARMAX,
                                      Value, ARRAYSIZE(Value), NULL);
            ok(Length == wcslen(Expected) + 1 && !wcscmp(Value, Expected),
               "Reading the Calendar override %ls mode %u returned %d and %s.\n",
               Cases[Index].Wide, Ansi, Length, Length > 0 ? wine_dbgstr_w(Value) : "(none)");
            if (Cases[Index].Expected)
            {
                Year = 0;
                Length = GetCalendarInfoW(LOCALE_USER_DEFAULT, Calendar,
                                          CAL_ITWODIGITYEARMAX | CAL_RETURN_NUMBER, NULL, 0, &Year);
                ok(Length == 2 && Year == wcstoul(Expected, NULL, 10),
                   "Numeric Calendar override %ls mode %u returned %lu (%d).\n",
                   Cases[Index].Wide, Ansi, Year, Length);
            }
            if (Set && !SetCalendarInfoW(LOCALE_USER_DEFAULT, Calendar, CAL_ITWODIGITYEARMAX, Saved))
                Restored = FALSE;
        }
    }
    ok(Restored, "Restoring the original calendar year override failed.\n");
}

static BOOL CALLBACK CountCalendarInfoForUnknownFlags(LPWSTR Text, CALID Calendar,
                                                    LPWSTR Reserved, LPARAM Parameter)
{
    ++*(unsigned int *)Parameter;
    return FALSE;
}

static void TestUnknownCalendarInformationFlags(void)
{
    static const CALTYPE Flags[] = {0x00010000, 0x02000000, 0x08000000};
    WCHAR Wide[48];
    CHAR Ansi[48];
    unsigned int Index, Count;
    DWORD Error;
    CALTYPE Type;
    INT Result;

    for (Index = 0; Index < ARRAYSIZE(Flags); ++Index)
    {
        Type = CAL_SSHORTDATE | Flags[Index];
        Result = GetCalendarInfoEx(L"en-US", CAL_GREGORIAN, NULL, Type,
                                   Wide, ARRAYSIZE(Wide), NULL);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "GetCalendarInfoEx unknown flag %#lx returned %d, error %lu.\n", Flags[Index], Result, Error);

        Result = GetCalendarInfoW(0x0409, CAL_GREGORIAN, Type, Wide, ARRAYSIZE(Wide), NULL);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "GetCalendarInfoW unknown flag %#lx returned %d, error %lu.\n", Flags[Index], Result, Error);

        Result = GetCalendarInfoA(0x0409, CAL_GREGORIAN, Type, Ansi, ARRAYSIZE(Ansi), NULL);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "GetCalendarInfoA unknown flag %#lx returned %d, error %lu.\n", Flags[Index], Result, Error);

        Count = 0;
        Result = EnumCalendarInfoExEx(CountCalendarInfoForUnknownFlags, L"en-US",
                                     CAL_GREGORIAN, NULL, Type, (LPARAM)&Count);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS && !Count,
           "EnumCalendarInfoExEx unknown flag %#lx returned %d, error %lu and %u callbacks.\n",
           Flags[Index], Result, Error, Count);
    }
}

static unsigned int AnsiGenitiveCallbacks;

static BOOL CALLBACK CountAnsiGenitiveCalendar(LPSTR Text)
{
    ++AnsiGenitiveCallbacks;
    return FALSE;
}

static BOOL CALLBACK CountAnsiGenitiveCalendarEx(LPSTR Text, CALID Calendar)
{
    ++AnsiGenitiveCallbacks;
    return FALSE;
}

static void TestAnsiCalendarGenitiveOption(void)
{
    static const CALTYPE Flags[] = {0, CAL_USE_CP_ACP, CAL_NOUSEROVERRIDE};
    WCHAR Wide[64];
    CHAR Ansi[64];
    unsigned int Index;
    CALTYPE Type;
    DWORD Error;
    INT Result;

    for (Index = 0; Index < ARRAYSIZE(Flags); ++Index)
    {
        Type = CAL_SMONTHNAME1 | CAL_RETURN_GENITIVE_NAMES | Flags[Index];
        Result = GetCalendarInfoA(0x0409, CAL_GREGORIAN, Type, Ansi, ARRAYSIZE(Ansi), NULL);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "ANSI genitive month query %#lx returned %d, error %lu.\n", Type, Result, Error);

        AnsiGenitiveCallbacks = 0;
        Result = EnumCalendarInfoA(CountAnsiGenitiveCalendar, 0x0409, CAL_GREGORIAN, Type);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS && !AnsiGenitiveCallbacks,
           "ANSI genitive enumeration %#lx returned %d, error %lu, %u callbacks.\n",
           Type, Result, Error, AnsiGenitiveCallbacks);

        AnsiGenitiveCallbacks = 0;
        Result = EnumCalendarInfoExA(CountAnsiGenitiveCalendarEx, 0x0409, CAL_GREGORIAN, Type);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS && !AnsiGenitiveCallbacks,
           "ANSI genitive enumeration Ex %#lx returned %d, error %lu, %u callbacks.\n",
           Type, Result, Error, AnsiGenitiveCallbacks);

        Result = GetCalendarInfoW(0x0409, CAL_GREGORIAN, Type, Wide, ARRAYSIZE(Wide), NULL);
        ok(Result == 8 && !wcscmp(Wide, L"January"),
           "Unicode genitive month query %#lx returned %d and %s.\n",
           Type, Result, Result > 0 ? wine_dbgstr_w(Wide) : "(none)");
    }
}

static void TestAnsiCalendarWideFields(void)
{
    static const CALTYPE Fields[] = {CAL_SMONTHDAY, CAL_SABBREVERASTRING, CAL_SRELATIVELONGDATE};
    WCHAR Wide[80];
    CHAR Ansi[80];
    unsigned int Index;
    INT Result;
    DWORD Error;

    for (Index = 0; Index < ARRAYSIZE(Fields); ++Index)
    {
        Result = GetCalendarInfoA(0x0409, CAL_GREGORIAN, Fields[Index], Ansi, ARRAYSIZE(Ansi), NULL);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "ANSI calendar field %#lx returned %d, error %lu.\n", Fields[Index], Result, Error);
        Result = EnumCalendarInfoExA(StopCalendarPictureExA, 0x0409, CAL_GREGORIAN, Fields[Index]);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "ANSI calendar enumeration field %#lx returned %d, error %lu.\n",
           Fields[Index], Result, Error);
        Result = GetCalendarInfoW(0x0409, CAL_GREGORIAN, Fields[Index], Wide, ARRAYSIZE(Wide), NULL);
        ok(Result > 0, "Unicode calendar field %#lx failed, error %lu.\n", Fields[Index], GetLastError());
    }
    Result = GetCalendarInfoA(0x0409, CAL_GREGORIAN, CAL_SSHORTESTDAYNAME1, Ansi, ARRAYSIZE(Ansi), NULL);
    ok(Result > 0, "ANSI shortest weekday field failed, error %lu.\n", GetLastError());
}

struct english_era_sequence
{
    const WCHAR *const *Names;
    unsigned int Count;
    BOOL Match;
};

static struct english_era_sequence *ActiveEnglishEraSequence;

static BOOL CALLBACK CaptureEnglishJapaneseEra(WCHAR *Text, CALID Calendar, LPWSTR Reserved, LPARAM Data)
{
    struct english_era_sequence *Sequence = (struct english_era_sequence *)Data;
    if (Calendar != CAL_JAPAN || Reserved || Sequence->Count >= 5 ||
        wcscmp(Text, Sequence->Names[Sequence->Count]))
        Sequence->Match = FALSE;
    ++Sequence->Count;
    return TRUE;
}

static BOOL CALLBACK CaptureLegacyEnglishJapaneseEra(WCHAR *Text)
{
    return CaptureEnglishJapaneseEra(Text, CAL_JAPAN, NULL, (LPARAM)ActiveEnglishEraSequence);
}

static BOOL CALLBACK CaptureLegacyEnglishJapaneseEraEx(WCHAR *Text, CALID Calendar)
{
    return CaptureEnglishJapaneseEra(Text, Calendar, NULL, (LPARAM)ActiveEnglishEraSequence);
}

static void TestJapaneseEnglishEraEnumeration(void)
{
    static const WCHAR *const Locales[] = {L"ja", L"ja-JP", L"ja-Latn-JP"};
    static const WCHAR *const Names[] = {L"Reiwa", L"Heisei", L"Showa", L"Taisho", L"Meiji"};
    static const WCHAR *const Abbreviations[] = {L"R", L"H", L"S", L"T", L"M"};
    static const CALTYPE Fields[] = {CAL_SENGLISHERANAME, CAL_SENGLISHABBREVERANAME};
    WCHAR Text[64];
    unsigned int Locale, Field;
    DWORD Error;
    INT Length;
    BOOL Result;

    for (Field = 0; Field < ARRAYSIZE(Fields); ++Field)
    {
        const WCHAR *const *Expected = Field ? Abbreviations : Names;
        struct english_era_sequence Sequence = {Expected, 0, TRUE};

        for (Locale = 0; Locale < ARRAYSIZE(Locales); ++Locale)
        {
            Sequence.Count = 0;
            Sequence.Match = TRUE;
            Result = EnumCalendarInfoExEx(CaptureEnglishJapaneseEra, Locales[Locale], CAL_JAPAN,
                                         NULL, Fields[Field], (LPARAM)&Sequence);
            ok(Result && Sequence.Match && Sequence.Count == ARRAYSIZE(Names),
               "English Japanese era field %#lx for %ls returned %d and %u callbacks.\n",
               Fields[Field], Locales[Locale], Result, Sequence.Count);
            Length = GetCalendarInfoEx(Locales[Locale], CAL_JAPAN, NULL, Fields[Field],
                                       Text, ARRAYSIZE(Text), NULL);
            Error = GetLastError();
            ok(!Length && Error == ERROR_INVALID_FLAGS,
               "English Japanese era query %#lx for %ls returned %d and error %lu.\n",
               Fields[Field], Locales[Locale], Length, Error);
        }

        ActiveEnglishEraSequence = &Sequence;
        Sequence.Count = 0;
        Sequence.Match = TRUE;
        Result = EnumCalendarInfoW(CaptureLegacyEnglishJapaneseEra, 0x0411, CAL_JAPAN, Fields[Field]);
        ok(Result && Sequence.Match && Sequence.Count == ARRAYSIZE(Names),
           "Legacy English Japanese era field %#lx returned %d and %u callbacks.\n",
           Fields[Field], Result, Sequence.Count);
        Sequence.Count = 0;
        Sequence.Match = TRUE;
        Result = EnumCalendarInfoExW(CaptureLegacyEnglishJapaneseEraEx, 0x0411, CAL_JAPAN, Fields[Field]);
        ok(Result && Sequence.Match && Sequence.Count == ARRAYSIZE(Names),
           "Legacy Ex English Japanese era field %#lx returned %d and %u callbacks.\n",
           Fields[Field], Result, Sequence.Count);
        ActiveEnglishEraSequence = NULL;
    }
}

static unsigned int CalendarYearEnumerationCount;

static BOOL CALLBACK CountCalendarYearExEx(WCHAR *Text, CALID Calendar, LPWSTR Reserved, LPARAM Data)
{
    ++CalendarYearEnumerationCount;
    return TRUE;
}

static BOOL CALLBACK CountCalendarYearW(WCHAR *Text)
{
    ++CalendarYearEnumerationCount;
    return TRUE;
}

static BOOL CALLBACK CountCalendarYearA(char *Text)
{
    ++CalendarYearEnumerationCount;
    return TRUE;
}

static void TestCalendarYearEnumerationAvailability(void)
{
    static const struct
    {
        const WCHAR *Name;
        LCID Locale;
        CALID Calendar;
        BOOL Registered;
    } Cases[] =
    {
        {L"en-US", 0x0409, CAL_JAPAN, FALSE},
        {L"ja-JP", 0x0411, CAL_JAPAN, TRUE},
        {L"th-TH", 0x041e, CAL_GREGORIAN_US, FALSE},
        {L"ar-SA", 0x0401, CAL_HIJRI, TRUE},
    };
    const CALTYPE Type = CAL_ITWODIGITYEARMAX | CAL_NOUSEROVERRIDE;
    WCHAR Text[16];
    unsigned int Index, Api;
    BOOL Result;
    DWORD Error;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Result = GetCalendarInfoEx(Cases[Index].Name, Cases[Index].Calendar, NULL,
                                   Type, Text, ARRAYSIZE(Text), NULL);
        ok(Result > 1, "Calendar year query %u returned %d.\n", Index, Result);

        for (Api = 0; Api < 3; ++Api)
        {
            CalendarYearEnumerationCount = 0;
            if (Api == 0)
                Result = EnumCalendarInfoExEx(CountCalendarYearExEx, Cases[Index].Name,
                                             Cases[Index].Calendar, NULL, Type, 0);
            else if (Api == 1)
                Result = EnumCalendarInfoW(CountCalendarYearW, Cases[Index].Locale,
                                           Cases[Index].Calendar, Type);
            else
                Result = EnumCalendarInfoA(CountCalendarYearA, Cases[Index].Locale,
                                           Cases[Index].Calendar, Type);
            Error = GetLastError();
            if (Cases[Index].Registered)
                ok(Result && CalendarYearEnumerationCount == 1,
                   "Registered calendar %u API %u returned %d with %u callbacks.\n",
                   Index, Api, Result, CalendarYearEnumerationCount);
            else
                ok(!Result && Error == ERROR_INVALID_PARAMETER && !CalendarYearEnumerationCount,
                   "Unregistered calendar %u API %u returned %d, error %lu and %u callbacks.\n",
                   Index, Api, Result, Error, CalendarYearEnumerationCount);
        }
    }
}

static void TestEraCalendarYearOverrides(void)
{
    static const struct
    {
        LCID Locale;
        CALID Calendar;
    } Cases[] =
    {
        {LOCALE_USER_DEFAULT, CAL_JAPAN},
        {LOCALE_USER_DEFAULT, CAL_TAIWAN},
        {0x0411, CAL_JAPAN},
        {0x0404, CAL_TAIWAN},
    };
    const CALTYPE Type = CAL_ITWODIGITYEARMAX;
    WCHAR Original[16], Current[16];
    unsigned int Index, Mode;
    int Length, Readback, Result;
    DWORD Error;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        LCID Locale = Cases[Index].Locale;
        CALID Calendar = Cases[Index].Calendar;
        Length = GetCalendarInfoW(Locale, Calendar, Type, Original, ARRAYSIZE(Original), NULL);
        if (!Length)
        {
            skip("Calendar %lu year limit unavailable for locale %#lx.\n", Calendar, Locale);
            continue;
        }
        for (Mode = 0; Mode < 2; ++Mode)
        {
            BOOL OriginalIs2049 = !wcscmp(Original, L"2049");
            SetLastError(0xdeadbeef);
            Result = Mode ? SetCalendarInfoA(Locale, Calendar, Type, OriginalIs2049 ? "2050" : "2049")
                          : SetCalendarInfoW(Locale, Calendar, Type, OriginalIs2049 ? L"2050" : L"2049");
            Error = GetLastError();
            Readback = GetCalendarInfoW(Locale, Calendar, Type, Current, ARRAYSIZE(Current), NULL);
            if (Result && !SetCalendarInfoW(Locale, Calendar, Type, Original))
                trace("Could not restore calendar %lu year limit for locale %#lx.\n", Calendar, Locale);
            ok(!Result && Error == ERROR_INVALID_PARAMETER,
               "Calendar %lu year write for locale %#lx mode %u returned %d with error %lu.\n",
               Calendar, Locale, Mode, Result, Error);
            ok(Readback == Length && !wcscmp(Current, Original),
               "Calendar %lu year limit for locale %#lx mode %u changed after a write.\n",
               Calendar, Locale, Mode);
        }
    }
}

static void TestAnsiEnglishEraValidation(void)
{
    static const CALTYPE Fields[] = {CAL_SENGLISHERANAME, CAL_SENGLISHABBREVERANAME};
    CHAR Ansi[80];
    unsigned int Index;
    INT Result;
    DWORD Error;

    for (Index = 0; Index < ARRAYSIZE(Fields); ++Index)
    {
        Result = GetCalendarInfoA(0x0404, CAL_TAIWAN, Fields[Index], Ansi, ARRAYSIZE(Ansi), NULL);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "ANSI English era field %#lx returned %d, error %lu.\n", Fields[Index], Result, Error);

        Result = GetCalendarInfoA(0x0411, 0, Fields[Index] | CAL_USE_CP_ACP, Ansi, ARRAYSIZE(Ansi), NULL);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "ANSI English era field %#lx with calendar zero returned %d, error %lu.\n",
           Fields[Index], Result, Error);

        Result = EnumCalendarInfoExA(StopCalendarPictureExA, 0x0404, CAL_TAIWAN, Fields[Index]);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "ANSI English era enumeration %#lx returned %d, error %lu.\n", Fields[Index], Result, Error);

        Result = EnumCalendarInfoA(StopCalendarPictureA, 0x0411, ENUM_ALL_CALENDARS, Fields[Index]);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INVALID_FLAGS,
           "ANSI all-calendar English era enumeration %#lx returned %d, error %lu.\n",
           Fields[Index], Result, Error);
    }
}

START_TEST(DateJapaneseAlternate)
{
    static const struct
    {
        SYSTEMTIME Date;
        PCWSTR Gregorian, Alternate;
    }
    Cases[] =
    {
        {{2019, 4, 2, 30, 0, 0, 0, 0}, L"2019\x5e74" L"4\x6708" L"30\x65e5", L"\x5e73\x6210" L"31\x5e74" L"4\x6708" L"30\x65e5"},
        {{2024, 4, 2, 23, 0, 0, 0, 0}, L"2024\x5e74" L"4\x6708" L"23\x65e5", L"\x4ee4\x548c" L"6\x5e74" L"4\x6708" L"23\x65e5"},
    };
    static const DWORD Flags[] =
    {
        DATE_LONGDATE | LOCALE_NOUSEROVERRIDE,
        DATE_LONGDATE | DATE_USE_ALT_CALENDAR,
        DATE_LONGDATE | DATE_USE_ALT_CALENDAR | LOCALE_NOUSEROVERRIDE,
    };
    const LCID Japanese = MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT);
    WCHAR Buffer[128];
    CHAR Ansi[128], ExpectedAnsi[32];
    unsigned int i, j;
    int Size, Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        for (j = 0; j < ARRAYSIZE(Flags); ++j)
        {
            PCWSTR Expected = (Flags[j] & DATE_USE_ALT_CALENDAR) ? Cases[i].Alternate : Cases[i].Gregorian;

            Result = WideCharToMultiByte(932, 0, Expected, -1, ExpectedAnsi, ARRAYSIZE(ExpectedAnsi), NULL, NULL);
            ok(Result > 0, "Could not encode the Japanese date.\n");
            if (!Result)
                continue;
            winetest_push_context("Japanese long date %u, flags %#lx", i, Flags[j]);
            Size = GetDateFormatEx(L"ja-JP", Flags[j], &Cases[i].Date, NULL, NULL, 0, NULL);
            Result = GetDateFormatEx(L"ja-JP", Flags[j], &Cases[i].Date, NULL, Buffer, ARRAYSIZE(Buffer), NULL);
            ok(Result > 0 && Result == Size, "GetDateFormatEx returned %d, size query returned %d.\n", Result, Size);
            if (Result > 0)
                ok(!wcscmp(Buffer, Expected),
                   "GetDateFormatEx got %s, expected %s.\n", wine_dbgstr_w(Buffer), wine_dbgstr_w(Expected));

            Size = GetDateFormatW(Japanese, Flags[j], &Cases[i].Date, NULL, NULL, 0);
            Result = GetDateFormatW(Japanese, Flags[j], &Cases[i].Date, NULL, Buffer, ARRAYSIZE(Buffer));
            ok(Result > 0 && Result == Size, "GetDateFormatW returned %d, size query returned %d.\n", Result, Size);
            if (Result > 0)
                ok(!wcscmp(Buffer, Expected),
                   "GetDateFormatW got %s, expected %s.\n", wine_dbgstr_w(Buffer), wine_dbgstr_w(Expected));

            Size = GetDateFormatA(Japanese, Flags[j], &Cases[i].Date, NULL, NULL, 0);
            Result = GetDateFormatA(Japanese, Flags[j], &Cases[i].Date, NULL, Ansi, ARRAYSIZE(Ansi));
            ok(Result > 0 && Result == Size, "GetDateFormatA returned %d, size query returned %d.\n", Result, Size);
            if (Result > 0)
                ok(!strcmp(Ansi, ExpectedAnsi),
                   "GetDateFormatA got %s, expected %s.\n", wine_dbgstr_a(Ansi), wine_dbgstr_a(ExpectedAnsi));
            winetest_pop_context();
        }
    }
    TestJapaneseFirstYear();
    TestJapaneseAlternatePictures();
    TestJapaneseUserDefault();
    TestJapaneseCalendarMetadata();
    TestAnsiEnglishEraValidation();
    TestEraCalendarYearOverrides();
    TestCalendarYearEnumerationAvailability();
    TestJapaneseEnglishEraEnumeration();
    TestAnsiCalendarWideFields();
    TestAnsiCalendarGenitiveOption();
    TestUnknownCalendarInformationFlags();
    TestCalendarYearOverrideBounds(CAL_GREGORIAN);
    TestCalendarYearOverrideBounds(CAL_THAI);
    TestCalendarYearOverrideBounds(CAL_HIJRI);
    TestRegionalCalendarDisplayNames();
    TestArabicGregorianFullEraNames();
    TestArabicGregorianEraAbbreviations();
    TestNeutralThaiDatePictures();
    TestRegionalPersianCalendarProfiles();
    TestRegionalIslamicRelativeDatePictures();
    TestSharedCalendarRelativeDatePictures();
    TestRegionalRelativeDatePictures();
    TestRelativeDateMonthWidth();
    TestLocalizedRegionalHijriCalendarProfiles();
    TestCommonRegionalHijriCalendarProfiles();
    TestArabicHijriCalendarProfiles();
    TestRegionalLegacyGregorianRegistration();
    TestRegionalFirstChoiceHijriRegistration();
    TestSpanishAndQuechuaGregorianRegistration();
    TestRegionalSecondaryHijriRegistration();
    TestRegionalGregorianOnlyRegistration();
    TestEnglishGregorianAlternateRegistration();
    TestQuotedLocaleSeparators();
    TestArabicGregorianDatePictures();
    TestRegionalWeekSettings();
    TestRegionalGregorianMonthMetadata();
    TestRegionalGregorianWeekdayMetadata();
    TestGregorianGenitiveMonthContext();
    TestRegionalGregorianFullWeekdays();
    TestRegionalGregorianMonthDay();
    TestRegionalGregorianYearMonth();
    TestRegionalGregorianLongDateOrder();
    TestRegionalGregorianShortDates();
    TestRegionalShortTimeSequences();
    TestRegionalLongTimeSequences();
    TestRegionalRegularLabelsWide();
    TestRegionalShortestLabelsWide();
    TestDurationRegionLiterals();
    TestDurationRegionHours();
    TestDurationPicturePunctuation();
    TestDurationNeutralHours();
    TestSyntheticDurationLocales();
    TestDurationParentPictures();
    TestRegionalDurationPictures();
    TestDurationFieldFormatting();
    TestExpandedRegionalTimeMetadata();
    TestQuotedTerminalTimeField();
    TestTimeComponentBounds();
    TestRegionalShortestMarkers();
    TestThreeLetterTimeMarker();
    TestShortestTimeMetadata();
    TestUserTimeMarkers();
    TestUserTimePicture();
    TestRegionalTimeMetadata();
    TestThreeLetterDateYear();
    TestEmptyTimeMarker();
    TestTimeSuppressionWhitespace();
    TestTimeSuppressionBufferSizes();
    TestLocaleTimeMetadata();
    TestSyntheticJapaneseAlternateDates();
    TestEraCalendarAbbreviatedMonths();
    TestJapaneseGregorianAbbreviatedMonths();
    TestKoreanGregorianAbbreviatedMonths();
    TestChineseGregorianMetadata();
    TestChineseGregorianOnlyCalendarList();
    TestTaiwanUsGregorianCalendar();
    TestVietnameseGregorianMetadata();
    TestHebrewAlternateDates();
    TestHebrewAlternateMetadata();
    TestSyntheticCalendarMetadata();
    TestUmAlQuraAlternateDates();
    TestUmAlQuraCalendarMetadata();
    TestFulaHijriMetadata();
    TestAdlamDateReadingDirection();
    TestGregorianEraWithoutAlternate();
    TestPersianGregorianAlternateDates();
    TestPersianGregorianCalendarMetadata();
    TestHijriAlternateDates();
    TestHijriAlternateMetadata();
    TestPersianDefaultDates();
    TestBakhtiariGregorianDates();
    TestRestoredHijriWeekdays();
    TestPersianCalendarMetadata();
    TestSudaneseAlternateWeekdays();
    TestNewHijriCalendarMetadata();
    TestUSGregorianAlternateLocales();
    TestKurdishPersianCalendarAvailability();
    TestLunarWeekdayLabels();
    TestHijriLocaleAvailability();
    TestArabicMondayLabels();
    TestArabicGregorianMonths();
    TestLevantArabicCalendarSelection();
    TestArabicRegionalCalendarLabels();
    TestUmAlQuraAvailability();
    TestArabicGregorianEra();
    TestArabicGregorianPictures();
    TestAnsiDateReadingDirection();
    TestArabicHijriAlternate();
    TestArabicUmAlQuraAlternate();
    TestArabicHijriCalendarMetadata();
    TestGulfOptionalCalendarEnumeration();
    TestUmAlQuraMetadata();
    TestArabicOptionalCalendar();
    TestArabicCalendarNames();
    TestMalaysianSelectedDateEnumeration();
    TestMalaysianEnglishCalendarList();
    TestTwoDigitYearCalendarAvailability();
    TestUserSelectedMalaysianHijri();
    TestMalaysianGregorianPictures();
    TestThirteenthCalendarMonthEnumeration();
    TestMalayHijriFormatting();
    TestMalayHijriCalendar();
    TestMalaysianEnglishGregorianEra();
    TestMalaysianEnglishHijriFormatting();
    TestMalaysianEnglishHijriMonths();
    TestMalaysianEnglishHijriCalendar();
    TestKoreanAlternateDateFormat();
    TestKoreanUSGregorianCalendar();
    TestKoreanDangiCalendarData();
    TestKoreanGregorianCalendarPictures();
    TestLocalizedGregorianEraPictures();
    TestLocalizedGregorianEraLabels();
    TestEnglishGregorianEraLabels();
    TestEnglishGregorianEraPictures();
    TestCalendarEraLabels();
    TestCalendarEraEnumeration();
    TestEnglishPicturesForAnotherUserLocale();
    TestCalendarPictureEnumeration();
    TestJapaneseSelectedDateFormat();
    TestJapaneseUserPictureSelection();
    TestJapaneseOptionalCalendars();
    TestJapaneseEraPictures();
    TestJapaneseGregorianPictures();
    TestQuotedMonthLookahead();
}

static void TestDateFormatBufferSize(void)
{
    static const SYSTEMTIME Date = {2024, 2, 0, 29, 0, 0, 0, 0};
    static const WCHAR Format[] = L"yyyy'-'MM'-'dd '\x8a18\x9332'";
    static const WCHAR Expected[] = L"2024-02-29 \x8a18\x9332";
    WCHAR Buffer[ARRAYSIZE(Expected) + 1] = {0};
    INT Result;
    DWORD Error;

    Result = GetDateFormatEx(L"en-US", 0, &Date, Format, NULL, 0, NULL);
    ok_int(Result, ARRAYSIZE(Expected));

    Buffer[ARRAYSIZE(Expected)] = 0xa5a5;
    Result = GetDateFormatEx(L"en-US", 0, &Date, Format, Buffer, ARRAYSIZE(Expected), NULL);
    ok_int(Result, ARRAYSIZE(Expected));
    ok(!memcmp(Buffer, Expected, sizeof(Expected)), "Incorrect output for an exact buffer\n");
    ok_hex(Buffer[ARRAYSIZE(Expected)], 0xa5a5);

    SetLastError(0xdeadbeef);
    Result = GetDateFormatEx(L"en-US", 0, &Date, Format, Buffer, ARRAYSIZE(Expected) - 1, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "Short buffer returned %d, error %lu\n", Result, Error);
}

static void TestTimeFormatBufferSize(void)
{
    static const SYSTEMTIME Time = {2024, 2, 0, 29, 5, 7, 9, 0};
    static const WCHAR Format[] = L"HH':'mm':'ss '\x6642'";
    static const WCHAR Expected[] = L"05:07:09 \x6642";
    WCHAR Buffer[ARRAYSIZE(Expected) + 1] = {0};
    INT Result;
    DWORD Error;

    Result = GetTimeFormatEx(L"en-US", 0, &Time, Format, NULL, 0);
    ok_int(Result, ARRAYSIZE(Expected));

    Buffer[ARRAYSIZE(Expected)] = 0xa5a5;
    Result = GetTimeFormatEx(L"en-US", 0, &Time, Format, Buffer, ARRAYSIZE(Expected));
    ok_int(Result, ARRAYSIZE(Expected));
    ok(!memcmp(Buffer, Expected, sizeof(Expected)), "Incorrect output for an exact buffer\n");
    ok_hex(Buffer[ARRAYSIZE(Expected)], 0xa5a5);

    SetLastError(0xdeadbeef);
    Result = GetTimeFormatEx(L"en-US", 0, &Time, Format, Buffer, ARRAYSIZE(Expected) - 1);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "Short buffer returned %d, error %lu\n", Result, Error);
}

static void TestDurationFormatBufferSize(void)
{
    static const WCHAR Format[] = L"s.fffffff '\x79d2'";
    static const WCHAR Expected[] = L"1.9999999 \x79d2";
    WCHAR Buffer[ARRAYSIZE(Expected) + 1] = {0};
    INT Result;
    DWORD Error;

    Result = GetDurationFormatEx(L"en-US", 0, NULL, 19999999, Format, NULL, 0);
    ok_int(Result, ARRAYSIZE(Expected));

    Buffer[ARRAYSIZE(Expected)] = 0xa5a5;
    Result = GetDurationFormatEx(L"en-US", 0, NULL, 19999999, Format, Buffer, ARRAYSIZE(Expected));
    ok_int(Result, ARRAYSIZE(Expected));
    ok(!memcmp(Buffer, Expected, sizeof(Expected)), "Incorrect output for an exact buffer\n");
    ok_hex(Buffer[ARRAYSIZE(Expected)], 0xa5a5);

    SetLastError(0xdeadbeef);
    Result = GetDurationFormatEx(L"en-US", 0, NULL, 19999999, Format, Buffer, ARRAYSIZE(Expected) - 1);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "Short buffer returned %d, error %lu\n", Result, Error);
}

START_TEST(DateTimeBufferSizes)
{
    TestDateFormatBufferSize();
    TestTimeFormatBufferSize();
    TestDurationFormatBufferSize();
}
