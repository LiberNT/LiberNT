/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for legacy system-time functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <time.h>
#include <windows.h>

typedef unsigned (__cdecl *GETSYSTIME_FN)(struct tm *);
typedef unsigned (__cdecl *SETSYSTIME_FN)(struct tm *, unsigned);

static GETSYSTIME_FN GetSysTimeFn;
static SETSYSTIME_FN SetSysTimeFn;
static volatile unsigned InvalidCalls;
static volatile unsigned InvalidNoInfo;

static void __cdecl InvalidHandler(const wchar_t *Expression,
                                   const wchar_t *Function,
                                   const wchar_t *File,
                                   unsigned int Line,
                                   uintptr_t Reserved)
{
    ++InvalidCalls;
    if (Expression == NULL && Function == NULL && File == NULL &&
        Line == 0 && Reserved == 0)
        ++InvalidNoInfo;
}

static int TmMatchesSystemTime(const struct tm *Tm, const SYSTEMTIME *SystemTime)
{
    return Tm->tm_sec == (int)SystemTime->wSecond &&
           Tm->tm_min == (int)SystemTime->wMinute &&
           Tm->tm_hour == (int)SystemTime->wHour &&
           Tm->tm_mday == (int)SystemTime->wDay &&
           Tm->tm_mon == (int)SystemTime->wMonth - 1 &&
           Tm->tm_year == (int)SystemTime->wYear - 1900 &&
           Tm->tm_wday == (int)SystemTime->wDayOfWeek;
}

static void SystemTimeToTm(const SYSTEMTIME *SystemTime, struct tm *Tm)
{
    memset(Tm, 0, sizeof(*Tm));
    Tm->tm_sec = SystemTime->wSecond;
    Tm->tm_min = SystemTime->wMinute;
    Tm->tm_hour = SystemTime->wHour;
    Tm->tm_mday = SystemTime->wDay;
    Tm->tm_mon = SystemTime->wMonth - 1;
    Tm->tm_year = SystemTime->wYear - 1900;
    Tm->tm_wday = SystemTime->wDayOfWeek;
    Tm->tm_isdst = -1;
}

START_TEST(runtime_systime)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    _invalid_parameter_handler OldHandler;
    SYSTEMTIME Before;
    SYSTEMTIME After;
    struct tm Tm = {0};
    unsigned Result;
    unsigned Milliseconds;
    int Error;
    unsigned long DosError = 0;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    GetSysTimeFn = (GETSYSTIME_FN)GetProcAddress(Ucrtbase, "_getsystime");
    SetSysTimeFn = (SETSYSTIME_FN)GetProcAddress(Ucrtbase, "_setsystime");
    ok(GetSysTimeFn != NULL, "_getsystime is not exported\n");
    ok(SetSysTimeFn != NULL, "_setsystime is not exported\n");
    if (!GetSysTimeFn || !SetSysTimeFn)
        return;

    OldHandler = _set_invalid_parameter_handler(InvalidHandler);
    ok(OldHandler == NULL, "initial invalid-parameter handler is not null\n");

    errno = 7;
    _set_doserrno(7);
    InvalidCalls = 0;
    InvalidNoInfo = 0;
    Result = GetSysTimeFn(NULL);
    Error = errno;
    _get_doserrno(&DosError);
    ok(Result == 0, "_getsystime null returned %u, expected 0\n", Result);
    ok(Error == EINVAL, "_getsystime null errno is %d, expected %d\n", Error, EINVAL);
    ok(DosError == 7, "_getsystime null doserrno is %lu, expected 7\n", DosError);
    ok(InvalidCalls == 1, "_getsystime null invalid count is %u, expected 1\n", InvalidCalls);
    ok(InvalidNoInfo == 1,
       "_getsystime null no-info invalid count is %u, expected 1\n",
       InvalidNoInfo);

    errno = 7;
    memset(&Tm, 0xcc, sizeof(Tm));
    GetLocalTime(&Before);
    Milliseconds = GetSysTimeFn(&Tm);
    GetLocalTime(&After);
    Error = errno;
    ok(Milliseconds < 1000, "_getsystime milliseconds are %u, expected below 1000\n", Milliseconds);
    ok(Error == 7, "_getsystime errno is %d, expected 7\n", Error);
    ok(TmMatchesSystemTime(&Tm, &Before) || TmMatchesSystemTime(&Tm, &After),
       "_getsystime fields do not match the surrounding local time\n");
    ok(Tm.tm_isdst == 0 || Tm.tm_isdst == 1,
       "_getsystime tm_isdst is %d, expected normalized 0 or 1\n", Tm.tm_isdst);
    ok(Tm.tm_yday >= 0 && Tm.tm_yday <= 365,
       "_getsystime tm_yday is %d, expected a valid day of year\n", Tm.tm_yday);

    errno = 7;
    _set_doserrno(7);
    InvalidCalls = 0;
    Result = SetSysTimeFn(NULL, 123);
    Error = errno;
    _get_doserrno(&DosError);
    ok(Result == ERROR_INVALID_PARAMETER,
       "_setsystime null returned %u, expected %u\n", Result, ERROR_INVALID_PARAMETER);
    ok(Error == 7, "_setsystime null errno is %d, expected 7\n", Error);
    ok(DosError == 7, "_setsystime null doserrno is %lu, expected 7\n", DosError);
    ok(InvalidCalls == 0, "_setsystime null invalid count is %u, expected 0\n", InvalidCalls);

    GetLocalTime(&Before);
    SystemTimeToTm(&Before, &Tm);
    errno = 7;
    Result = SetSysTimeFn(&Tm, 1000);
    Error = errno;
    ok(Result == ERROR_INVALID_PARAMETER,
       "_setsystime invalid milliseconds returned %u, expected %u\n",
       Result, ERROR_INVALID_PARAMETER);
    ok(Error == 7, "_setsystime invalid milliseconds errno is %d, expected 7\n", Error);
    ok(Tm.tm_isdst == 0 || Tm.tm_isdst == 1,
       "_setsystime normalized tm_isdst is %d, expected 0 or 1\n", Tm.tm_isdst);
    ok(Tm.tm_yday >= 0 && Tm.tm_yday <= 365,
       "_setsystime normalized tm_yday is %d, expected a valid day of year\n", Tm.tm_yday);

    OldHandler = _set_invalid_parameter_handler(NULL);
    ok(OldHandler == InvalidHandler,
       "restoring the invalid-parameter handler did not return the test handler\n");
}
