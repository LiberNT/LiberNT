/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-specific time formatting
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

typedef struct
{
    int TimeIndex;
    const char *Format;
    const wchar_t *WideFormat;
    const char *Expected;
    const wchar_t *WideExpected;
} STRFTIME_ROW;

#define FORMAT_ROW(Index, Format, Expected) { Index, Format, L##Format, Expected, L##Expected }

static const struct tm Times[] =
{
    { 5, 4, 23, 29, 1, 120, 6, 59, 0 },
    { 5, 4, 23, 5, 1, 120, 3, 35, 0 },
};

static const STRFTIME_ROW FormatRows[] =
{
    FORMAT_ROW(0, "%Y-%m-%d %H:%M:%S", "2020-02-29 23:04:05"),
    FORMAT_ROW(0, "%a|%A|%b|%B", "Sat|Saturday|Feb|February"),
    FORMAT_ROW(1, "%c", "Wed Feb  5 23:04:05 2020"),
    FORMAT_ROW(0, "%D|%F", "02/29/20|2020-02-29"),
    FORMAT_ROW(1, "%e", " 5"),
    FORMAT_ROW(0, "%R|%T|%r", "23:04|23:04:05|11:04:05 PM"),
    FORMAT_ROW(0, "%H|%I|%M|%S|%p", "23|11|04|05|PM"),
    FORMAT_ROW(0, "%j|%m|%y|%C|%Y", "060|02|20|20|2020"),
    FORMAT_ROW(0, "%u|%w|%U|%W|%V|%g|%G", "6|6|08|08|09|20|2020"),
    FORMAT_ROW(0, "%x|%X", "02/29/20|23:04:05"),
    FORMAT_ROW(0, "%%|%n|%t", "%|\n|\t"),
    FORMAT_ROW(0, "plain text", "plain text"),
    FORMAT_ROW(1, "%Od|%Oe", "05| 5"),
    FORMAT_ROW(0, "%#d|%#m|%#Y", "29|2|2020"),
};

static int WideTextMatches(const wchar_t *Text, const wchar_t *Expected, size_t Length)
{
    size_t Index;

    if (Text[Length] != 0)
        return 0;
    for (Index = 0; Index < Length; ++Index)
    {
        if (Text[Index] != Expected[Index])
            return 0;
    }
    return 1;
}

static void RunFormatRows(_locale_t Locale)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(FormatRows); ++Index)
    {
        char Narrow[128];
        wchar_t Wide[128];
        size_t NarrowResult;
        size_t WideResult;
        size_t ExpectedLength = strlen(FormatRows[Index].Expected);
        int NarrowError;
        int WideError;
        int NarrowTerminator;
        int NarrowMatches;
        int WideMatches;

        memset(Narrow, 0x55, sizeof(Narrow));
        errno = 7;
        InvalidParameters = 0;
        NarrowResult = _strftime_l(Narrow, sizeof(Narrow), FormatRows[Index].Format,
                                   &Times[FormatRows[Index].TimeIndex], Locale);
        NarrowError = errno;
        NarrowTerminator = Narrow[ExpectedLength] == 0;
        NarrowMatches = NarrowTerminator && memcmp(Narrow, FormatRows[Index].Expected, ExpectedLength) == 0;
        ok(NarrowResult == ExpectedLength &&
           NarrowError == 7 && InvalidParameters == 0 &&
           NarrowMatches &&
           (unsigned char)Narrow[ExpectedLength + 1] == 0x55,
           "format row %Iu narrow result %Iu error %d handler %u text %.*s\n",
           Index, NarrowResult, NarrowError, InvalidParameters, (int)ExpectedLength, Narrow);

        memset(Wide, 0x55, sizeof(Wide));
        errno = 7;
        InvalidParameters = 0;
        WideResult = _wcsftime_l(Wide, ARRAYSIZE(Wide), FormatRows[Index].WideFormat,
                                 &Times[FormatRows[Index].TimeIndex], Locale);
        WideError = errno;
        WideMatches = WideTextMatches(Wide, FormatRows[Index].WideExpected, ExpectedLength);
        ok(WideResult == ExpectedLength &&
           WideError == 7 && InvalidParameters == 0 &&
           WideMatches &&
           Wide[ExpectedLength + 1] == 0x5555,
           "format row %Iu wide result %Iu error %d handler %u\n",
           Index, WideResult, WideError, InvalidParameters);
    }
}

static void CheckInvalidPair(const char *Label, const char *Format, const wchar_t *WideFormat,
                             struct tm *Time, _locale_t Locale, unsigned ExpectedHandlers)
{
    char Narrow[32];
    wchar_t Wide[32];
    size_t NarrowResult;
    size_t WideResult;
    int NarrowError;
    int WideError;
    unsigned NarrowHandlers;
    unsigned WideHandlers;

    memset(Narrow, 0x55, sizeof(Narrow));
    errno = 7;
    InvalidParameters = 0;
    NarrowResult = _strftime_l(Narrow, sizeof(Narrow), Format, Time, Locale);
    NarrowError = errno;
    NarrowHandlers = InvalidParameters;

    memset(Wide, 0x55, sizeof(Wide));
    errno = 7;
    InvalidParameters = 0;
    WideResult = _wcsftime_l(Wide, ARRAYSIZE(Wide), WideFormat, Time, Locale);
    WideError = errno;
    WideHandlers = InvalidParameters;

    ok(NarrowResult == 0 && NarrowError == EINVAL && NarrowHandlers == ExpectedHandlers &&
       Narrow[0] == 0 && (unsigned char)Narrow[1] == 0x55,
       "%s narrow result %Iu error %d handler %u first %u\n",
       Label, NarrowResult, NarrowError, NarrowHandlers, (unsigned char)Narrow[0]);
    ok(WideResult == 0 && WideError == EINVAL && WideHandlers == ExpectedHandlers &&
       Wide[0] == 0 && Wide[1] == 0x5555,
       "%s wide result %Iu error %d handler %u first %u\n",
       Label, WideResult, WideError, WideHandlers, Wide[0]);
}

static void RunInvalidRows(_locale_t Locale)
{
    struct tm Time;
    char Narrow[32];
    wchar_t Wide[32];
    size_t Result;
    int Error;

    Time = Times[0];

    errno = 7;
    InvalidParameters = 0;
    ok(_strftime_l(NULL, 10, "%Y", &Time, Locale) == 0 && errno == EINVAL && InvalidParameters == 1,
       "null narrow output error %d handler %u\n", errno, InvalidParameters);
    errno = 7;
    InvalidParameters = 0;
    ok(_wcsftime_l(NULL, 10, L"%Y", &Time, Locale) == 0 && errno == EINVAL && InvalidParameters == 1,
       "null wide output error %d handler %u\n", errno, InvalidParameters);

    memset(Narrow, 0x55, sizeof(Narrow));
    errno = 7;
    InvalidParameters = 0;
    ok(_strftime_l(Narrow, 0, "%Y", &Time, Locale) == 0 && errno == EINVAL && InvalidParameters == 1,
       "zero narrow size error %d handler %u\n", errno, InvalidParameters);
    memset(Wide, 0x55, sizeof(Wide));
    errno = 7;
    InvalidParameters = 0;
    ok(_wcsftime_l(Wide, 0, L"%Y", &Time, Locale) == 0 && errno == EINVAL && InvalidParameters == 1,
       "zero wide size error %d handler %u\n", errno, InvalidParameters);

    CheckInvalidPair("null-format", NULL, NULL, &Time, Locale, 1);
    CheckInvalidPair("null-time", "%Y", L"%Y", NULL, Locale, 1);
    CheckInvalidPair("unknown-directive", "%Q", L"%Q", &Time, Locale, 1);
    CheckInvalidPair("trailing-percent", "%", L"%", &Time, Locale, 1);

    Time.tm_mon = 12;
    CheckInvalidPair("invalid-month", "%B", L"%B", &Time, Locale, 2);
    Time = Times[0];
    Time.tm_mday = 0;
    CheckInvalidPair("invalid-mday", "%d", L"%d", &Time, Locale, 2);
    Time = Times[0];
    Time.tm_sec = 61;
    CheckInvalidPair("invalid-second", "%S", L"%S", &Time, Locale, 2);
    Time = Times[0];
    Time.tm_year = -1901;
    CheckInvalidPair("invalid-year", "%Y", L"%Y", &Time, Locale, 2);
    Time = Times[0];
    Time.tm_wday = 7;
    CheckInvalidPair("invalid-weekday", "%a", L"%a", &Time, Locale, 2);
    Time = Times[0];
    Time.tm_yday = 366;
    CheckInvalidPair("invalid-yearday", "%U", L"%U", &Time, Locale, 2);

    memset(Narrow, 0x55, sizeof(Narrow));
    errno = 7;
    InvalidParameters = 0;
    Result = _strftime_l(Narrow, 4, "%Y", &Times[0], Locale);
    Error = errno;
    ok(Result == 0 && Error == ERANGE && InvalidParameters == 0 && Narrow[0] == 0,
       "small narrow result %Iu error %d handler %u\n", Result, Error, InvalidParameters);

    memset(Wide, 0x55, sizeof(Wide));
    errno = 7;
    InvalidParameters = 0;
    Result = _wcsftime_l(Wide, 4, L"%Y", &Times[0], Locale);
    Error = errno;
    ok(Result == 0 && Error == ERANGE && InvalidParameters == 0 && Wide[0] == 0,
       "small wide result %Iu error %d handler %u\n", Result, Error, InvalidParameters);
}

START_TEST(time_strftime_locale)
{
    _invalid_parameter_handler OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    _locale_t Locale = _create_locale(LC_TIME, "C");

    ok(Locale != NULL, "C time locale creation failed\n");
    if (Locale)
    {
        RunFormatRows(Locale);
        RunInvalidRows(Locale);
        _free_locale(Locale);
    }

    _set_thread_local_invalid_parameter_handler(OldHandler);
}
