/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate 64-bit mktime conversion and normalization
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct
{
    char *Value;
    int Exists;
} TIMEZONE_STATE;

static int SaveTimezone(TIMEZONE_STATE *State)
{
    const char *Value = getenv("TZ");

    memset(State, 0, sizeof(*State));
    if (!Value)
        return 1;
    State->Value = malloc(strlen(Value) + 1);
    if (!State->Value)
        return 0;
    strcpy(State->Value, Value);
    State->Exists = 1;
    return 1;
}

static int RestoreTimezone(TIMEZONE_STATE *State)
{
    errno_t Result = _putenv_s("TZ", State->Exists ? State->Value : "");

    free(State->Value);
    memset(State, 0, sizeof(*State));
    _tzset();
    return Result == 0;
}

typedef struct
{
    int Year;
    int Month;
    int Day;
    int Hour;
    int Minute;
    int Second;
    int IsDst;
    __time64_t Result;
    int OutYear;
    int OutMonth;
    int OutDay;
    int OutHour;
    int OutMinute;
    int OutSecond;
    int Weekday;
    int YearDay;
    int OutIsDst;
} MKTIME64_ROW;

static void RunRow(const MKTIME64_ROW *Row, const char *Name)
{
    struct tm Value;
    __time64_t Result;
    int Error;

    memset(&Value, 0x55, sizeof(Value));
    Value.tm_year = Row->Year;
    Value.tm_mon = Row->Month;
    Value.tm_mday = Row->Day;
    Value.tm_hour = Row->Hour;
    Value.tm_min = Row->Minute;
    Value.tm_sec = Row->Second;
    Value.tm_isdst = Row->IsDst;

    errno = 7;
    Result = _mktime64(&Value);
    Error = errno;

    ok(Result == Row->Result, "%s result %I64d expected %I64d\n", Name, Result, Row->Result);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(Value.tm_year == Row->OutYear, "%s year %d expected %d\n", Name, Value.tm_year, Row->OutYear);
    ok(Value.tm_mon == Row->OutMonth, "%s month %d expected %d\n", Name, Value.tm_mon, Row->OutMonth);
    ok(Value.tm_mday == Row->OutDay, "%s day %d expected %d\n", Name, Value.tm_mday, Row->OutDay);
    ok(Value.tm_hour == Row->OutHour, "%s hour %d expected %d\n", Name, Value.tm_hour, Row->OutHour);
    ok(Value.tm_min == Row->OutMinute, "%s minute %d expected %d\n", Name, Value.tm_min, Row->OutMinute);
    ok(Value.tm_sec == Row->OutSecond, "%s second %d expected %d\n", Name, Value.tm_sec, Row->OutSecond);
    ok(Value.tm_wday == Row->Weekday, "%s weekday %d expected %d\n", Name, Value.tm_wday, Row->Weekday);
    ok(Value.tm_yday == Row->YearDay, "%s year-day %d expected %d\n", Name, Value.tm_yday, Row->YearDay);
    ok(Value.tm_isdst == Row->OutIsDst, "%s isdst %d expected %d\n", Name, Value.tm_isdst, Row->OutIsDst);
}

START_TEST(time_mktime64)
{
    static const MKTIME64_ROW Rows[] =
    {
        {70, 0, 1, 0, 0, 0, 0, 0, 70, 0, 1, 0, 0, 0, 4, 0, 0},
        {70, 0, 1, 0, 0, 0, -1, 0, 70, 0, 1, 0, 0, 0, 4, 0, 0},
        {70, 0, 2, 0, 0, 0, 0, 86400, 70, 0, 2, 0, 0, 0, 5, 1, 0},
        {70, 0, 32, 0, 0, 0, 0, 2678400, 70, 1, 1, 0, 0, 0, 0, 31, 0},
        {70, 25, 15, 0, 0, 0, 0, 66960000, 72, 1, 15, 0, 0, 0, 2, 45, 0},
        {70, 0, 1, 0, 0, 61, 0, 61, 70, 0, 1, 0, 1, 1, 4, 0, 0},
        {100, 1, 29, 12, 34, 56, 0, 951827696, 100, 1, 29, 12, 34, 56, 2, 59, 0},
    };
    TIMEZONE_STATE Timezone;
    size_t Index;
    int TimezoneSaved;
    int TimezoneSet;

    TimezoneSaved = SaveTimezone(&Timezone);
    ok(TimezoneSaved, "Could not save incoming timezone\n");
    if (!TimezoneSaved)
        return;
    TimezoneSet = _putenv("TZ=UTC0");
    ok(TimezoneSet == 0, "Could not set UTC timezone\n");
    if (TimezoneSet != 0)
    {
        RestoreTimezone(&Timezone);
        return;
    }
    _tzset();
    for (Index = 0; Index < _countof(Rows); ++Index)
        RunRow(&Rows[Index], "mktime64");

    {
        struct tm Value;
        __time64_t Result;
        int Error;

        memset(&Value, 0x55, sizeof(Value));
        Value.tm_year = 70;
        Value.tm_mon = 0;
        Value.tm_mday = 0;
        Value.tm_hour = 0;
        Value.tm_min = 0;
        Value.tm_sec = 0;
        Value.tm_isdst = 0;
        errno = 7;
        Result = _mktime64(&Value);
        Error = errno;
        ok(Result == (__time64_t)-1, "pre-epoch result %I64d expected -1\n", Result);
        ok(Error == EINVAL, "pre-epoch errno %d expected %d\n", Error, EINVAL);
        ok(Value.tm_year == 70 && Value.tm_mon == 0 && Value.tm_mday == 0,
           "pre-epoch input was modified\n");
    }

    ok(RestoreTimezone(&Timezone), "Could not restore incoming timezone\n");
}
