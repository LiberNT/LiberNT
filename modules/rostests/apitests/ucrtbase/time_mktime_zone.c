/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate mktime timezone and daylight conversion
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

static void SetTime(struct tm *Value, int Month, int Day, int Hour, int IsDst)
{
    memset(Value, 0, sizeof(*Value));
    Value->tm_year = 70;
    Value->tm_mon = Month;
    Value->tm_mday = Day;
    Value->tm_hour = Hour;
    Value->tm_isdst = IsDst;
}

static void RunCase(const char *Tz, int Month, int Day, int Hour, int IsDst,
                    __time64_t Expected, int ExpectedHour, int ExpectedIsDst,
                    int ExpectedWeekday, int ExpectedYearDay, const char *Name)
{
    struct tm Value;
    __time64_t Result;
    int Error;
    int TimezoneSet;

    TimezoneSet = _putenv((char *)Tz);
    ok(TimezoneSet == 0, "%s could not set timezone\n", Name);
    if (TimezoneSet != 0)
        return;
    _tzset();
    SetTime(&Value, Month, Day, Hour, IsDst);
    errno = 7;
    Result = _mktime64(&Value);
    Error = errno;

    ok(Result == Expected, "%s result %I64d expected %I64d\n", Name, Result, Expected);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(Value.tm_hour == ExpectedHour, "%s hour %d expected %d\n", Name, Value.tm_hour, ExpectedHour);
    ok(Value.tm_isdst == ExpectedIsDst, "%s isdst %d expected %d\n", Name, Value.tm_isdst, ExpectedIsDst);
    ok(Value.tm_wday == ExpectedWeekday, "%s weekday %d expected %d\n", Name, Value.tm_wday, ExpectedWeekday);
    ok(Value.tm_yday == ExpectedYearDay, "%s year-day %d expected %d\n", Name, Value.tm_yday, ExpectedYearDay);
}

START_TEST(time_mktime_zone)
{
    TIMEZONE_STATE Timezone;
    int TimezoneSaved;

    TimezoneSaved = SaveTimezone(&Timezone);
    ok(TimezoneSaved, "Could not save incoming timezone\n");
    if (!TimezoneSaved)
        return;
    RunCase("TZ=ABC8", 0, 1, 0, 0, 28800, 0, 0, 4, 0, "west-utc");
    RunCase("TZ=DEF-8", 0, 2, 12, 0, 100800, 12, 0, 5, 1, "east-utc");
    RunCase("TZ=PST8PDT", 0, 1, 12, -1, 72000, 12, 0, 4, 0, "winter-auto-dst");
    RunCase("TZ=PST8PDT", 6, 1, 12, -1, 15706800, 12, 1, 3, 181, "summer-auto-dst");
    RunCase("TZ=PST8PDT", 6, 1, 12, 1, 15706800, 12, 1, 3, 181, "summer-forced-dst");
    RunCase("TZ=PST8PDT", 6, 1, 12, 0, 15710400, 13, 1, 3, 181, "summer-disabled-dst");
    RunCase("TZ=PST8PDT", 0, 1, 12, 1, 68400, 11, 0, 4, 0, "winter-forced-dst");

    {
        struct tm Value;
        __time64_t Result;
        int Error;

        int TimezoneSet = _putenv("TZ=DEF-8");

        ok(TimezoneSet == 0, "negative east result could not set timezone\n");
        if (TimezoneSet == 0)
        {
            _tzset();
            SetTime(&Value, 0, 1, 0, 0);
            errno = 7;
            Result = _mktime64(&Value);
            Error = errno;
            ok(Result == (__time64_t)-1, "negative east result %I64d expected -1\n", Result);
            ok(Error == EINVAL, "negative east errno %d expected %d\n", Error, EINVAL);
        }
    }

    ok(RestoreTimezone(&Timezone), "Could not restore incoming timezone\n");
}
