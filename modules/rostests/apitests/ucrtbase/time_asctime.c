/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain tm structure time formatting
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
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

static void ResetState(void)
{
    InvalidParameters = 0;
    errno = 7;
    _doserrno = 0;
}

static void InitTime(struct tm *Value)
{
    memset(Value, 0, sizeof(*Value));
    Value->tm_year = 123;
    Value->tm_mon = 0;
    Value->tm_mday = 2;
    Value->tm_hour = 3;
    Value->tm_min = 4;
    Value->tm_sec = 5;
    Value->tm_wday = 1;
    Value->tm_yday = 1;
}

static void CheckInvalid(const char *Name, struct tm *Value)
{
    char *Result;
    wchar_t *WideResult;

    ResetState();
    Result = asctime(Value);
    ok(Result == NULL, "%s narrow result\n", Name);
    ok(errno == EINVAL, "%s narrow errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s narrow doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s narrow handlers %u\n", Name, InvalidParameters);

    ResetState();
    WideResult = _wasctime(Value);
    ok(WideResult == NULL, "%s wide result\n", Name);
    ok(errno == EINVAL, "%s wide errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s wide doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s wide handlers %u\n", Name, InvalidParameters);
}

START_TEST(time_asctime)
{
    static const char Expected[] = "Mon Jan  2 03:04:05 2023\n";
    struct tm Value;
    struct tm Bad;
    char *Result;
    char *Repeated;
    wchar_t *WideResult;
    wchar_t *WideRepeated;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    InitTime(&Value);

    ResetState();
    Result = asctime(&Value);
    ok(Result != NULL, "narrow result null\n");
    ok(errno == 7, "narrow errno %d\n", errno);
    ok(_doserrno == 0, "narrow doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "narrow handlers %u\n", InvalidParameters);
    if (Result != NULL)
    {
        ok(strcmp(Result, Expected) == 0, "narrow string mismatch\n");
        ok(strlen(Result) == 25, "narrow length %Iu\n", strlen(Result));
    }

    ResetState();
    Repeated = asctime(&Value);
    ok(Repeated == Result, "narrow repeat pointer mismatch\n");
    ok(errno == 7, "narrow repeat errno %d\n", errno);
    ok(InvalidParameters == 0, "narrow repeat handlers %u\n", InvalidParameters);

    ResetState();
    WideResult = _wasctime(&Value);
    ok(WideResult != NULL, "wide result null\n");
    ok(errno == 7, "wide errno %d\n", errno);
    ok(_doserrno == 0, "wide doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "wide handlers %u\n", InvalidParameters);
    if (WideResult != NULL)
    {
        ok(wcscmp(WideResult, L"Mon Jan  2 03:04:05 2023\n") == 0, "wide string mismatch\n");
        ok(wcslen(WideResult) == 25, "wide length %Iu\n", wcslen(WideResult));
    }

    ResetState();
    WideRepeated = _wasctime(&Value);
    ok(WideRepeated == WideResult, "wide repeat pointer mismatch\n");
    ok(errno == 7, "wide repeat errno %d\n", errno);
    ok(InvalidParameters == 0, "wide repeat handlers %u\n", InvalidParameters);

    CheckInvalid("null", NULL);
    Bad = Value;
    Bad.tm_year = -1;
    CheckInvalid("negative-year", &Bad);
    Bad = Value;
    Bad.tm_mon = 12;
    CheckInvalid("month-twelve", &Bad);
    Bad = Value;
    Bad.tm_hour = 24;
    CheckInvalid("hour-twenty-four", &Bad);
    Bad = Value;
    Bad.tm_sec = 61;
    CheckInvalid("second-sixty-one", &Bad);
    Bad = Value;
    Bad.tm_wday = 7;
    CheckInvalid("weekday-seven", &Bad);
    Bad = Value;
    Bad.tm_mday = 0;
    CheckInvalid("day-zero", &Bad);
    Bad = Value;
    Bad.tm_mon = 1;
    Bad.tm_mday = 30;
    CheckInvalid("february-thirty", &Bad);

    _set_thread_local_invalid_parameter_handler(OldHandler);
}
