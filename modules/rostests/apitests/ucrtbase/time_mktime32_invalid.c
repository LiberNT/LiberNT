/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate 32-bit mktime boundaries and invalid input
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

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function, const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++InvalidParameters;
}

static void SetTime(struct tm *Value, int Year, int Month, int Day, int Hour, int Minute, int Second)
{
    memset(Value, 0, sizeof(*Value));
    Value->tm_year = Year;
    Value->tm_mon = Month;
    Value->tm_mday = Day;
    Value->tm_hour = Hour;
    Value->tm_min = Minute;
    Value->tm_sec = Second;
}

static void RunValid(const char *Name, int Year, int Month, int Day, int Hour, int Minute, int Second,
                     __time32_t Expected)
{
    struct tm Value;
    __time32_t Result;
    int Error;

    SetTime(&Value, Year, Month, Day, Hour, Minute, Second);
    errno = 7;
    Result = _mktime32(&Value);
    Error = errno;
    ok(Result == Expected, "%s result %ld expected %ld\n", Name, (long)Result, (long)Expected);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
}

static void RunInvalid(const char *Name, int Year, int Month, int Day, int Hour, int Minute, int Second)
{
    struct tm Value;
    __time32_t Result;
    int Error;

    SetTime(&Value, Year, Month, Day, Hour, Minute, Second);
    errno = 7;
    Result = _mktime32(&Value);
    Error = errno;
    ok(Result == (__time32_t)-1, "%s result %ld expected -1\n", Name, (long)Result);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
}

START_TEST(time_mktime32_invalid)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    TIMEZONE_STATE Timezone;
    struct tm Value;
    int TimezoneSaved;
    int TimezoneSet;
    __time32_t Result;
    int Error;

    TimezoneSaved = SaveTimezone(&Timezone);
    ok(TimezoneSaved, "Could not save incoming timezone\n");
    if (!TimezoneSaved)
    {
        _set_thread_local_invalid_parameter_handler(Previous);
        return;
    }
    TimezoneSet = _putenv("TZ=UTC0");
    ok(TimezoneSet == 0, "Could not set UTC timezone\n");
    if (TimezoneSet != 0)
    {
        RestoreTimezone(&Timezone);
        _set_thread_local_invalid_parameter_handler(Previous);
        return;
    }
    _tzset();

    RunValid("mktime32-epoch", 70, 0, 1, 0, 0, 0, 0);
    RunInvalid("mktime32-before-epoch", 69, 11, 31, 0, 0, 0);
    RunValid("mktime32-leap", 100, 1, 29, 12, 34, 56, 951827696);
    RunValid("mktime32-max", 138, 0, 18, 23, 59, 59, 2147471999);
    RunInvalid("mktime32-after-max", 138, 0, 19, 0, 0, 0);
    RunInvalid("mktime32-int-max", 138, 0, 19, 3, 14, 7);
    RunInvalid("mktime32-low-year", 68, 0, 1, 0, 0, 0);
    RunInvalid("mktime32-negative-year", -1, 0, 1, 0, 0, 0);
    RunInvalid("mktime32-high-year", 2000, 0, 1, 0, 0, 0);

    InvalidParameters = 0;
    errno = 7;
    Result = _mktime32(NULL);
    Error = errno;
    ok(Result == (__time32_t)-1, "null result %ld expected -1\n", (long)Result);
    ok(Error == EINVAL, "null errno %d expected %d\n", Error, EINVAL);
    ok(InvalidParameters == 1, "null invalid handlers %u expected 1\n", InvalidParameters);

    SetTime(&Value, 68, 0, 1, 0, 0, 0);
    _mktime32(&Value);
    ok(Value.tm_year == 68 && Value.tm_mon == 0 && Value.tm_mday == 1,
       "low-year input was modified\n");

    ok(RestoreTimezone(&Timezone), "Could not restore incoming timezone\n");
    _set_thread_local_invalid_parameter_handler(Previous);
}
