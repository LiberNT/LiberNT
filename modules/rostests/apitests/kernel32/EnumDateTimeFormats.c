/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the date and time format enumerations of a locale
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef BOOL (WINAPI *FN_EnumDateFormatsExEx)(DATEFMT_ENUMPROCEXEX, LPCWSTR, DWORD, LPARAM);
typedef BOOL (WINAPI *FN_EnumTimeFormatsEx)(TIMEFMT_ENUMPROCEX, LPCWSTR, DWORD, LPARAM);

#define ENUM_LCID_EN_US MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT)
#define ENUM_LCID_JA_JP MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_JAPANESE_JAPAN), SORT_DEFAULT)

static struct
{
    unsigned int count;
    unsigned int stop_after;
    unsigned int japanese;
    unsigned int gregorian_us;
    unsigned int other_calendar;
    LPARAM lparam;
    BOOL lparam_ok;
    WCHAR first[128];
    char firstA[128];
} enum_state;

static void reset_state(unsigned int stop_after, LPARAM lparam)
{
    memset(&enum_state, 0, sizeof(enum_state));
    enum_state.stop_after = stop_after;
    enum_state.lparam = lparam;
    enum_state.lparam_ok = TRUE;
}

static BOOL record_w(const WCHAR *format)
{
    if (!enum_state.count++)
        StringCchCopyW(enum_state.first, ARRAYSIZE(enum_state.first), format);
    return !enum_state.stop_after || enum_state.count < enum_state.stop_after;
}

static void record_calendar(CALID calendar)
{
    if (calendar == CAL_JAPAN)
        enum_state.japanese++;
    else if (calendar == CAL_GREGORIAN_US)
        enum_state.gregorian_us++;
    else if (calendar != CAL_GREGORIAN)
        enum_state.other_calendar++;
}

static BOOL CALLBACK date_proc_w(LPWSTR format)
{
    return record_w(format);
}

static BOOL CALLBACK date_proc_a(LPSTR format)
{
    if (!enum_state.count++)
        StringCchCopyA(enum_state.firstA, ARRAYSIZE(enum_state.firstA), format);
    return !enum_state.stop_after || enum_state.count < enum_state.stop_after;
}

static BOOL CALLBACK date_proc_ex_a(LPSTR format, CALID calendar)
{
    record_calendar(calendar);
    return date_proc_a(format);
}

static BOOL CALLBACK date_proc_ex_w(LPWSTR format, CALID calendar)
{
    record_calendar(calendar);
    return record_w(format);
}

static BOOL CALLBACK date_proc_exex(LPWSTR format, CALID calendar, LPARAM lparam)
{
    if (lparam != enum_state.lparam)
        enum_state.lparam_ok = FALSE;
    record_calendar(calendar);
    return record_w(format);
}

static BOOL CALLBACK time_proc_ex(LPWSTR format, LPARAM lparam)
{
    if (lparam != enum_state.lparam)
        enum_state.lparam_ok = FALSE;
    return record_w(format);
}

static void expect_first_w(LCID lcid, LCTYPE type, const char *what)
{
    WCHAR expected[128];
    int ret;

    ret = GetLocaleInfoW(lcid, type, expected, ARRAYSIZE(expected));
    ok(ret > 0, "%s: GetLocaleInfoW(%04lx) failed, error %lu\n", what, type, GetLastError());
    ok(!lstrcmpW(enum_state.first, expected), "%s: first format %S, expected %S\n", what, enum_state.first, expected);
}

static void Test_DateFormatsW(void)
{
    BOOL ret;

    reset_state(0, 0);
    ret = EnumDateFormatsW(date_proc_w, ENUM_LCID_EN_US, DATE_SHORTDATE);
    ok(ret, "EnumDateFormatsW(DATE_SHORTDATE) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumDateFormatsW(DATE_SHORTDATE) gave %u formats\n", enum_state.count);
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SSHORTDATE, "EnumDateFormatsW(DATE_SHORTDATE)");

    reset_state(0, 0);
    ret = EnumDateFormatsW(date_proc_w, ENUM_LCID_EN_US, 0);
    ok(ret, "EnumDateFormatsW(0) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumDateFormatsW(0) gave %u formats\n", enum_state.count);
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SSHORTDATE, "EnumDateFormatsW(0)");

    reset_state(0, 0);
    ret = EnumDateFormatsW(date_proc_w, ENUM_LCID_EN_US, DATE_LONGDATE);
    ok(ret, "EnumDateFormatsW(DATE_LONGDATE) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumDateFormatsW(DATE_LONGDATE) gave %u formats\n", enum_state.count);
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SLONGDATE, "EnumDateFormatsW(DATE_LONGDATE)");

    reset_state(0, 0);
    ret = EnumDateFormatsW(date_proc_w, ENUM_LCID_EN_US, DATE_YEARMONTH);
    ok(ret, "EnumDateFormatsW(DATE_YEARMONTH) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 1, "EnumDateFormatsW(DATE_YEARMONTH) gave %u formats\n", enum_state.count);
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SYEARMONTH, "EnumDateFormatsW(DATE_YEARMONTH)");

    reset_state(1, 0);
    ret = EnumDateFormatsW(date_proc_w, ENUM_LCID_EN_US, DATE_SHORTDATE);
    ok(ret, "EnumDateFormatsW with a stopping callback failed, error %lu\n", GetLastError());
    ok(enum_state.count == 1, "EnumDateFormatsW called the stopping callback %u times\n", enum_state.count);

    SetLastError(0xdeadbeef);
    ret = EnumDateFormatsW(NULL, ENUM_LCID_EN_US, DATE_SHORTDATE);
    ok(!ret, "EnumDateFormatsW(NULL) succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "EnumDateFormatsW(NULL) error %lu\n", GetLastError());

}

static void Test_DateFormatsA(void)
{
    char expected[128];
    BOOL ret;

    reset_state(0, 0);
    ret = EnumDateFormatsA(date_proc_a, ENUM_LCID_EN_US, DATE_LONGDATE);
    ok(ret, "EnumDateFormatsA(DATE_LONGDATE) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumDateFormatsA(DATE_LONGDATE) gave %u formats\n", enum_state.count);
    ok(GetLocaleInfoA(ENUM_LCID_EN_US, LOCALE_SLONGDATE, expected, sizeof(expected)) > 0,
       "GetLocaleInfoA(LOCALE_SLONGDATE) failed, error %lu\n", GetLastError());
    ok(!lstrcmpA(enum_state.firstA, expected), "EnumDateFormatsA first format %s, expected %s\n",
       enum_state.firstA, expected);

    reset_state(0, 0);
    ret = EnumDateFormatsExA(date_proc_ex_a, ENUM_LCID_EN_US, DATE_SHORTDATE);
    ok(ret, "EnumDateFormatsExA(DATE_SHORTDATE) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumDateFormatsExA(DATE_SHORTDATE) gave %u formats\n", enum_state.count);
    ok(enum_state.gregorian_us == 4 && !enum_state.japanese && !enum_state.other_calendar,
       "EnumDateFormatsExA en-US reported %u U.S. Gregorian pictures and %u/%u unexpected calendars.\n",
       enum_state.gregorian_us, enum_state.japanese, enum_state.other_calendar);
}

static void Test_DateFormatsEx(void)
{
    FN_EnumDateFormatsExEx pEnumDateFormatsExEx;
    BOOL ret;

    reset_state(0, 0);
    ret = EnumDateFormatsExW(date_proc_ex_w, ENUM_LCID_EN_US, DATE_SHORTDATE);
    ok(ret, "EnumDateFormatsExW(DATE_SHORTDATE) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumDateFormatsExW(DATE_SHORTDATE) gave %u formats\n", enum_state.count);
    ok(enum_state.gregorian_us == 4 && !enum_state.japanese && !enum_state.other_calendar,
       "EnumDateFormatsExW en-US reported %u U.S. Gregorian pictures and %u/%u unexpected calendars.\n",
       enum_state.gregorian_us, enum_state.japanese, enum_state.other_calendar);

    reset_state(0, 0);
    ret = EnumDateFormatsExW(date_proc_ex_w, ENUM_LCID_JA_JP, DATE_SHORTDATE);
    ok(ret, "EnumDateFormatsExW(ja-JP) failed, error %lu\n", GetLastError());
    ok(enum_state.japanese >= 1, "EnumDateFormatsExW(ja-JP) reported %u Japanese era formats\n", enum_state.japanese);

    pEnumDateFormatsExEx = (FN_EnumDateFormatsExEx)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "EnumDateFormatsExEx");
    if (!pEnumDateFormatsExEx)
    {
        skip("EnumDateFormatsExEx not found\n");
        return;
    }

    reset_state(0, 0x1234);
    ret = pEnumDateFormatsExEx(date_proc_exex, L"en-US", DATE_LONGDATE, 0x1234);
    ok(ret, "EnumDateFormatsExEx(en-US) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumDateFormatsExEx(en-US) gave %u formats\n", enum_state.count);
    ok(enum_state.lparam_ok, "EnumDateFormatsExEx did not pass the lParam through\n");
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SLONGDATE, "EnumDateFormatsExEx(en-US)");

    reset_state(0, 0);
    SetLastError(0xdeadbeef);
    ret = pEnumDateFormatsExEx(date_proc_exex, L"deadbeef", DATE_SHORTDATE, 0);
    ok(!ret, "EnumDateFormatsExEx(deadbeef) succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "EnumDateFormatsExEx(deadbeef) error %lu\n", GetLastError());
    ok(enum_state.count == 0, "EnumDateFormatsExEx(deadbeef) called the callback %u times\n", enum_state.count);
}

static void Test_TimeFormats(void)
{
    FN_EnumTimeFormatsEx pEnumTimeFormatsEx;
    BOOL ret;

    reset_state(0, 0);
    ret = EnumTimeFormatsW(date_proc_w, ENUM_LCID_EN_US, 0);
    ok(ret, "EnumTimeFormatsW(0) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumTimeFormatsW(0) gave %u formats\n", enum_state.count);
    expect_first_w(ENUM_LCID_EN_US, LOCALE_STIMEFORMAT, "EnumTimeFormatsW(0)");

    reset_state(0, 0);
    ret = EnumTimeFormatsW(date_proc_w, ENUM_LCID_EN_US, TIME_NOSECONDS);
    ok(ret, "EnumTimeFormatsW(TIME_NOSECONDS) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumTimeFormatsW(TIME_NOSECONDS) gave %u formats\n", enum_state.count);
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SSHORTTIME, "EnumTimeFormatsW(TIME_NOSECONDS)");

    reset_state(1, 0);
    ret = EnumTimeFormatsW(date_proc_w, ENUM_LCID_EN_US, 0);
    ok(ret, "EnumTimeFormatsW with a stopping callback failed, error %lu\n", GetLastError());
    ok(enum_state.count == 1, "EnumTimeFormatsW called the stopping callback %u times\n", enum_state.count);

    reset_state(0, 0);
    ret = EnumTimeFormatsA((TIMEFMT_ENUMPROCA)date_proc_a, ENUM_LCID_EN_US, 0);
    ok(ret, "EnumTimeFormatsA(0) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumTimeFormatsA(0) gave %u formats\n", enum_state.count);

    pEnumTimeFormatsEx = (FN_EnumTimeFormatsEx)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "EnumTimeFormatsEx");
    if (!pEnumTimeFormatsEx)
    {
        skip("EnumTimeFormatsEx not found\n");
        return;
    }

    reset_state(0, 0x5678);
    ret = pEnumTimeFormatsEx(time_proc_ex, L"en-US", TIME_NOSECONDS, 0x5678);
    ok(ret, "EnumTimeFormatsEx(en-US) failed, error %lu\n", GetLastError());
    ok(enum_state.count >= 2, "EnumTimeFormatsEx(en-US) gave %u formats\n", enum_state.count);
    ok(enum_state.lparam_ok, "EnumTimeFormatsEx did not pass the lParam through\n");
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SSHORTTIME, "EnumTimeFormatsEx(en-US)");

    reset_state(0, 0);
    SetLastError(0xdeadbeef);
    ret = pEnumTimeFormatsEx(time_proc_ex, L"deadbeef", 0, 0);
    ok(!ret, "EnumTimeFormatsEx(deadbeef) succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "EnumTimeFormatsEx(deadbeef) error %lu\n", GetLastError());
    ok(enum_state.count == 0, "EnumTimeFormatsEx(deadbeef) called the callback %u times\n", enum_state.count);
}

START_TEST(EnumDateTimeFormats)
{
    Test_DateFormatsW();
    Test_DateFormatsA();
    Test_DateFormatsEx();
    Test_TimeFormats();
}

static void CheckMonthDayW(BOOL Result, LPCWSTR Expected, const char *Api)
{
    ok(Result, "%s(DATE_MONTHDAY) failed with %lu\n", Api, GetLastError());
    ok(enum_state.count == 1, "%s called back %u times\n", Api, enum_state.count);
    ok(!lstrcmpW(enum_state.first, Expected), "%s returned %ls, expected %ls\n",
       Api, enum_state.first, Expected);
}

static void CheckMonthDayA(BOOL Result, LPCSTR Expected, const char *Api)
{
    ok(Result, "%s(DATE_MONTHDAY) failed with %lu\n", Api, GetLastError());
    ok(enum_state.count == 1, "%s called back %u times\n", Api, enum_state.count);
    ok(!lstrcmpA(enum_state.firstA, Expected), "%s returned %s, expected %s\n",
       Api, enum_state.firstA, Expected);
}

static void CheckInvalidEnumerationFlags(BOOL Result, const char *Api)
{
    DWORD Error = GetLastError();

    ok(!Result, "%s accepted invalid format flags\n", Api);
    ok_eq_hex(Error, ERROR_INVALID_FLAGS);
    ok(enum_state.count == 0, "%s called back %u times for invalid flags\n",
       Api, enum_state.count);
}

START_TEST(DateMonthDayEnumeration)
{
    static const WCHAR Name[] = L"en-US";
    static const DWORD InvalidFlags = DATE_SHORTDATE | DATE_LONGDATE;
    WCHAR Wide[128] = {0};
    CHAR Ansi[128] = {0};
    INT Length;

    Length = GetLocaleInfoW(ENUM_LCID_EN_US, LOCALE_SMONTHDAY, Wide, ARRAYSIZE(Wide));
    ok(Length > 1, "GetLocaleInfoW(LOCALE_SMONTHDAY) failed with %lu\n", GetLastError());
    Length = WideCharToMultiByte(CP_ACP, 0, Wide, -1, Ansi, ARRAYSIZE(Ansi), NULL, NULL);
    ok(Length > 1, "WideCharToMultiByte failed with %lu\n", GetLastError());

    reset_state(1, 0);
    CheckMonthDayW(EnumDateFormatsW(date_proc_w, ENUM_LCID_EN_US, DATE_MONTHDAY),
                   Wide, "EnumDateFormatsW");
    reset_state(1, 0);
    CheckMonthDayA(EnumDateFormatsA(date_proc_a, ENUM_LCID_EN_US,
                                   DATE_MONTHDAY | LOCALE_USE_CP_ACP),
                   Ansi, "EnumDateFormatsA");
    reset_state(1, 0);
    CheckMonthDayW(EnumDateFormatsExW(date_proc_ex_w, ENUM_LCID_EN_US, DATE_MONTHDAY),
                   Wide, "EnumDateFormatsExW");
    ok(!enum_state.japanese && !enum_state.other_calendar, "Expected a Gregorian format\n");
    reset_state(1, 0);
    CheckMonthDayA(EnumDateFormatsExA(date_proc_ex_a, ENUM_LCID_EN_US,
                                     DATE_MONTHDAY | LOCALE_USE_CP_ACP),
                   Ansi, "EnumDateFormatsExA");
    ok(!enum_state.japanese && !enum_state.other_calendar, "Expected a Gregorian format\n");
    reset_state(1, 0x1234);
    CheckMonthDayW(EnumDateFormatsExEx(date_proc_exex, Name, DATE_MONTHDAY, 0x1234),
                   Wide, "EnumDateFormatsExEx");
    ok(!enum_state.japanese && !enum_state.other_calendar, "Expected a Gregorian format\n");
    ok(enum_state.lparam_ok, "EnumDateFormatsExEx did not pass the callback parameter\n");

    reset_state(1, 0);
    SetLastError(0xdeadbeef);
    CheckInvalidEnumerationFlags(EnumDateFormatsW(date_proc_w, ENUM_LCID_EN_US, InvalidFlags),
                          "EnumDateFormatsW");
    reset_state(1, 0);
    SetLastError(0xdeadbeef);
    CheckInvalidEnumerationFlags(EnumDateFormatsA(date_proc_a, ENUM_LCID_EN_US, InvalidFlags),
                          "EnumDateFormatsA");
    reset_state(1, 0);
    SetLastError(0xdeadbeef);
    CheckInvalidEnumerationFlags(EnumDateFormatsExW(date_proc_ex_w, ENUM_LCID_EN_US, InvalidFlags),
                          "EnumDateFormatsExW");
    reset_state(1, 0);
    SetLastError(0xdeadbeef);
    CheckInvalidEnumerationFlags(EnumDateFormatsExA(date_proc_ex_a, ENUM_LCID_EN_US, InvalidFlags),
                          "EnumDateFormatsExA");
    reset_state(1, 0);
    SetLastError(0xdeadbeef);
    CheckInvalidEnumerationFlags(EnumDateFormatsExEx(date_proc_exex, Name, InvalidFlags, 0),
                          "EnumDateFormatsExEx");
}

typedef struct
{
    UINT Count;
    CALID Calendar;
    WCHAR Format[128];
} CALENDAR_ENUMERATION_RESULT;

static BOOL CALLBACK CaptureEnumeratedCalendar(LPWSTR Format, CALID Calendar,
                                               LPWSTR Reserved, LPARAM Context)
{
    CALENDAR_ENUMERATION_RESULT *Result = (CALENDAR_ENUMERATION_RESULT *)Context;

    UNREFERENCED_PARAMETER(Reserved);
    ++Result->Count;
    Result->Calendar = Calendar;
    lstrcpynW(Result->Format, Format, ARRAYSIZE(Result->Format));
    return FALSE;
}

START_TEST(CalendarEnumerationArguments)
{
    static const WCHAR Name[] = L"en-US";
    static const WCHAR Reserved[] = L"reserved";
    static const struct
    {
        CALID Calendar;
        LPCWSTR Reserved;
    } Cases[] = {
        {0, NULL},
        {CAL_HIJRI, NULL},
        {CAL_GREGORIAN, Reserved},
    };
    CALENDAR_ENUMERATION_RESULT Result = {0};
    WCHAR Expected[128] = {0};
    DWORD Error;
    UINT Index;
    BOOL Success;
    INT Length;

    Length = GetCalendarInfoEx(Name, CAL_GREGORIAN, NULL, CAL_SDAYNAME1,
                               Expected, ARRAYSIZE(Expected), NULL);
    ok(Length > 1, "GetCalendarInfoEx failed with %lu\n", GetLastError());
    Success = EnumCalendarInfoExEx(CaptureEnumeratedCalendar, Name, CAL_GREGORIAN,
                                   NULL, CAL_SDAYNAME1, (LPARAM)&Result);
    ok(Success && Result.Count == 1, "The Gregorian enumeration returned %d with %u callbacks\n",
       Success, Result.Count);
    ok_eq_hex(Result.Calendar, CAL_GREGORIAN);
    ok(!lstrcmpW(Result.Format, Expected), "The enumerated day was %ls, expected %ls\n",
       Result.Format, Expected);

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Result.Count = 0;
        SetLastError(0xdeadbeef);
        Success = EnumCalendarInfoExEx(CaptureEnumeratedCalendar, Name, Cases[Index].Calendar,
                                       Cases[Index].Reserved, CAL_SDAYNAME1, (LPARAM)&Result);
        Error = GetLastError();
        ok(!Success, "EnumCalendarInfoExEx accepted invalid arguments in case %u\n", Index);
        ok_eq_hex(Error, ERROR_INVALID_PARAMETER);
        ok(Result.Count == 0, "EnumCalendarInfoExEx case %u called back %u times\n",
           Index, Result.Count);
    }
}

START_TEST(TimeEnumerationInvalidFlags)
{
    static const WCHAR Name[] = L"en-US";
    static const DWORD Unsupported[] = {
        TIME_NOMINUTESORSECONDS, TIME_NOTIMEMARKER,
        TIME_FORCE24HOURFORMAT, LOCALE_NOUSEROVERRIDE,
    };
    UINT Index;
    BOOL Result;

    reset_state(1, 0);
    Result = EnumTimeFormatsW(date_proc_w, ENUM_LCID_EN_US, TIME_NOSECONDS | LOCALE_USE_CP_ACP);
    ok(Result, "EnumTimeFormatsW failed with %lu\n", GetLastError());
    ok(enum_state.count == 1, "EnumTimeFormatsW called back %u times\n", enum_state.count);
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SSHORTTIME, "EnumTimeFormatsW");

    reset_state(1, 0x1234);
    Result = EnumTimeFormatsEx(time_proc_ex, Name, TIME_NOSECONDS | LOCALE_USE_CP_ACP, 0x1234);
    ok(Result, "EnumTimeFormatsEx failed with %lu\n", GetLastError());
    ok(enum_state.count == 1, "EnumTimeFormatsEx called back %u times\n", enum_state.count);
    ok(enum_state.lparam_ok, "EnumTimeFormatsEx did not pass the callback parameter\n");
    expect_first_w(ENUM_LCID_EN_US, LOCALE_SSHORTTIME, "EnumTimeFormatsEx");

    reset_state(1, 0);
    Result = EnumTimeFormatsA(date_proc_a, ENUM_LCID_EN_US, LOCALE_USE_CP_ACP);
    ok(Result, "EnumTimeFormatsA failed with %lu\n", GetLastError());
    ok(enum_state.count == 1, "EnumTimeFormatsA called back %u times\n", enum_state.count);
    reset_state(1, 0);
    SetLastError(0xdeadbeef);
    CheckInvalidEnumerationFlags(EnumTimeFormatsA(date_proc_a, ENUM_LCID_EN_US, TIME_NOSECONDS),
                                 "EnumTimeFormatsA");

    for (Index = 0; Index < ARRAYSIZE(Unsupported); ++Index)
    {
        reset_state(1, 0);
        SetLastError(0xdeadbeef);
        CheckInvalidEnumerationFlags(EnumTimeFormatsW(date_proc_w, ENUM_LCID_EN_US,
                                                       Unsupported[Index]), "EnumTimeFormatsW");
        reset_state(1, 0);
        SetLastError(0xdeadbeef);
        CheckInvalidEnumerationFlags(EnumTimeFormatsA(date_proc_a, ENUM_LCID_EN_US,
                                                       Unsupported[Index]), "EnumTimeFormatsA");
        reset_state(1, 0x1234);
        SetLastError(0xdeadbeef);
        CheckInvalidEnumerationFlags(EnumTimeFormatsEx(time_proc_ex, Name, Unsupported[Index],
                                                        0x1234), "EnumTimeFormatsEx");
    }
}

static void CheckNamedFormat(BOOL Success, LPCWSTR Name, LPCWSTR Expected, const char *Api)
{
    ok(Success, "%s(%ls) failed with %lu\n", Api, Name, GetLastError());
    ok(enum_state.count == 1 && enum_state.lparam_ok,
       "%s(%ls) returned %u callbacks, parameter match %d\n",
       Api, Name, enum_state.count, enum_state.lparam_ok);
    ok(!lstrcmpW(enum_state.first, Expected), "%s(%ls) returned %ls, expected %ls\n",
       Api, Name, enum_state.first, Expected);
}

START_TEST(NamedFormatFallback)
{
    static const struct
    {
        LPCWSTR Name;
        LPCWSTR Fallback;
    } Cases[] =
    {
        { L"en-XA", L"en-US" },
        { L"pt-XY", L"pt-BR" },
        { L"en-US-x-fabricam", L"en-US" },
        { L"zz-ZZ", LOCALE_NAME_INVARIANT },
        { L"zzz", LOCALE_NAME_INVARIANT },
        { L"not-a-real-locale", LOCALE_NAME_INVARIANT },
        { L"x-private", LOCALE_NAME_INVARIANT },
        { L"zz_ZZ", LOCALE_NAME_INVARIANT },
        { L"i-default", LOCALE_NAME_INVARIANT },
        { L"a-long", LOCALE_NAME_INVARIANT },
        { L"en-u-ca-gregory", L"en-US" },
        { L"en-a-b", L"en-US" },
        { L"zz-ZZ_sorttest", LOCALE_NAME_INVARIANT },
    };
    static const WCHAR *const Invalid[] =
    {
        L"en-", L"en--US", L"0n-US", L"zz-abcdefghi", L"a",
        L"en-x", L"en-u", L"en-1-abc", L"en-abc", L"ab-cdefghij",
        L"testname", L"zh-12", L"zz-foo!", L"en-US.utf8",
    };
    WCHAR Expected[128];
    CALENDAR_ENUMERATION_RESULT Calendar;
    INT Length;
    UINT i;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        LPCWSTR Name = Cases[i].Name;
        LPCWSTR Fallback = Cases[i].Fallback;

        Expected[0] = 0;
        Length = GetLocaleInfoEx(Fallback, LOCALE_STIMEFORMAT, Expected, ARRAYSIZE(Expected));
        ok(Length > 1, "GetLocaleInfoEx(%ls) returned %d\n", Fallback, Length);
        reset_state(1, 0x1234);
        Result = EnumTimeFormatsEx(time_proc_ex, Name, 0, 0x1234);
        CheckNamedFormat(Result, Name, Expected, "EnumTimeFormatsEx");

        Expected[0] = 0;
        Length = GetLocaleInfoEx(Fallback, LOCALE_SSHORTDATE, Expected, ARRAYSIZE(Expected));
        ok(Length > 1, "GetLocaleInfoEx(%ls) returned %d\n", Fallback, Length);
        reset_state(1, 0x1234);
        Result = EnumDateFormatsExEx(date_proc_exex, Name, DATE_SHORTDATE, 0x1234);
        CheckNamedFormat(Result, Name, Expected, "EnumDateFormatsExEx");

        Expected[0] = 0;
        Length = GetCalendarInfoEx(Fallback, CAL_GREGORIAN, NULL, CAL_SSHORTDATE,
                                   Expected, ARRAYSIZE(Expected), NULL);
        ok(Length > 1, "GetCalendarInfoEx(%ls) returned %d\n", Fallback, Length);
        memset(&Calendar, 0, sizeof(Calendar));
        Result = EnumCalendarInfoExEx(CaptureEnumeratedCalendar, Name, CAL_GREGORIAN,
                                     NULL, CAL_SSHORTDATE, (LPARAM)&Calendar);
        ok(Result, "EnumCalendarInfoExEx(%ls) failed with %lu\n", Name, GetLastError());
        ok(Calendar.Count == 1 && Calendar.Calendar == CAL_GREGORIAN,
           "EnumCalendarInfoExEx(%ls) returned %u callbacks, calendar %lu\n",
           Name, Calendar.Count, Calendar.Calendar);
        ok(!lstrcmpW(Calendar.Format, Expected), "EnumCalendarInfoExEx(%ls) returned %ls, expected %ls\n",
           Name, Calendar.Format, Expected);
    }

    for (i = 0; i < ARRAYSIZE(Invalid); ++i)
    {
        LPCWSTR Name = Invalid[i];

        reset_state(1, 0x1234);
        SetLastError(0xdeadbeef);
        Result = EnumTimeFormatsEx(time_proc_ex, Name, 0, 0x1234);
        ok(!Result, "EnumTimeFormatsEx(%ls) succeeded\n", Name);
        ok_err(ERROR_INVALID_PARAMETER);
        ok_eq_uint(enum_state.count, 0);

        reset_state(1, 0x1234);
        SetLastError(0xdeadbeef);
        Result = EnumDateFormatsExEx(date_proc_exex, Name, DATE_SHORTDATE, 0x1234);
        ok(!Result, "EnumDateFormatsExEx(%ls) succeeded\n", Name);
        ok_err(ERROR_INVALID_PARAMETER);
        ok_eq_uint(enum_state.count, 0);

        Calendar.Count = 0;
        SetLastError(0xdeadbeef);
        Result = EnumCalendarInfoExEx(CaptureEnumeratedCalendar, Name, CAL_GREGORIAN,
                                     NULL, CAL_SSHORTDATE, (LPARAM)&Calendar);
        ok(!Result, "EnumCalendarInfoExEx(%ls) succeeded\n", Name);
        ok_err(ERROR_INVALID_PARAMETER);
        ok_eq_uint(Calendar.Count, 0);
    }
}
