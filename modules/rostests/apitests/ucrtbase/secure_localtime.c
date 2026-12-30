/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test secure local time conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckTz(const char *Zone, long ExpectedTimezone,
                    int ExpectedDaylight, long ExpectedDstBias)
{
    long Timezone = 123;
    long DstBias = 456;
    int Daylight = 789;
    int Put;

    Put = _putenv_s("TZ", Zone);
    _tzset();
    _get_timezone(&Timezone);
    _get_daylight(&Daylight);
    _get_dstbias(&DstBias);
    ok(Put == 0, "%s put returned %d\n", Zone, Put);
    ok(Timezone == ExpectedTimezone, "%s timezone is %ld\n", Zone, Timezone);
    ok(Daylight == ExpectedDaylight, "%s daylight is %d\n", Zone, Daylight);
    ok(DstBias == ExpectedDstBias, "%s dstbias is %ld\n", Zone, DstBias);
}

static void FillTm(struct tm *Tm)
{
    Tm->tm_sec = 0x55555555;
    Tm->tm_min = 0x55555555;
    Tm->tm_hour = 0x55555555;
    Tm->tm_mday = 0x55555555;
    Tm->tm_mon = 0x55555555;
    Tm->tm_year = 0x55555555;
    Tm->tm_wday = 0x55555555;
    Tm->tm_yday = 0x55555555;
    Tm->tm_isdst = 0x55555555;
}

static int TmEqual(const struct tm *Left, const struct tm *Right)
{
    return Left->tm_sec == Right->tm_sec &&
           Left->tm_min == Right->tm_min &&
           Left->tm_hour == Right->tm_hour &&
           Left->tm_mday == Right->tm_mday &&
           Left->tm_mon == Right->tm_mon &&
           Left->tm_year == Right->tm_year &&
           Left->tm_wday == Right->tm_wday &&
           Left->tm_yday == Right->tm_yday &&
           Left->tm_isdst == Right->tm_isdst;
}

static void CheckTm(const char *Label, const struct tm *Tm, const struct tm *Expected)
{
    ok(TmEqual(Tm, Expected),
       "%s tm is %d,%d,%d,%d,%d,%d,%d,%d,%d\n",
       Label, Tm->tm_sec, Tm->tm_min, Tm->tm_hour, Tm->tm_mday,
       Tm->tm_mon, Tm->tm_year, Tm->tm_wday, Tm->tm_yday, Tm->tm_isdst);
}

static void CheckLocaltime32(const char *Label, int NullTm, int NullTime,
                             __time32_t Value, errno_t ExpectedStatus,
                             int ExpectedError, unsigned ExpectedHandlers,
                             const struct tm *ExpectedTm)
{
    struct tm Tm;
    errno_t Status;
    int Error;

    FillTm(&Tm);
    InvalidParameters = 0;
    errno = 7;
    Status = _localtime32_s(NullTm ? NULL : &Tm, NullTime ? NULL : &Value);
    Error = errno;
    ok(Status == ExpectedStatus, "lt32-%s status %d\n", Label, Status);
    ok(Error == ExpectedError, "lt32-%s errno %d\n", Label, Error);
    ok(InvalidParameters == ExpectedHandlers,
       "lt32-%s invalid handlers %u\n", Label, InvalidParameters);
    if (ExpectedTm != NULL)
        CheckTm(Label, &Tm, ExpectedTm);
}

static void CheckLocaltime64(const char *Label, int NullTm, int NullTime,
                             __time64_t Value, errno_t ExpectedStatus,
                             int ExpectedError, unsigned ExpectedHandlers,
                             const struct tm *ExpectedTm)
{
    struct tm Tm;
    errno_t Status;
    int Error;

    FillTm(&Tm);
    InvalidParameters = 0;
    errno = 7;
    Status = _localtime64_s(NullTm ? NULL : &Tm, NullTime ? NULL : &Value);
    Error = errno;
    ok(Status == ExpectedStatus, "lt64-%s status %d\n", Label, Status);
    ok(Error == ExpectedError, "lt64-%s errno %d\n", Label, Error);
    ok(InvalidParameters == ExpectedHandlers,
       "lt64-%s invalid handlers %u\n", Label, InvalidParameters);
    if (ExpectedTm != NULL)
        CheckTm(Label, &Tm, ExpectedTm);
}

enum OutputMode
{
    OutputString,
    OutputReset,
    OutputUnchanged,
    OutputSkipped
};

static int NarrowOutputOk(const char *Buffer, const char *Expected, enum OutputMode Mode)
{
    int i;

    if (Mode == OutputString)
        return strcmp(Buffer, Expected) == 0 && (unsigned char)Buffer[26] == 0x55;
    if (Mode == OutputReset)
    {
        if (Buffer[0] != 0)
            return 0;
        for (i = 1; i <= 26; ++i)
        {
            if ((unsigned char)Buffer[i] != 0x55)
                return 0;
        }
        return 1;
    }
    if (Mode == OutputUnchanged)
    {
        for (i = 0; i <= 26; ++i)
        {
            if ((unsigned char)Buffer[i] != 0x55)
                return 0;
        }
        return 1;
    }
    return 1;
}

static int WideOutputOk(const wchar_t *Buffer, const wchar_t *Expected, enum OutputMode Mode)
{
    int i;

    if (Mode == OutputString)
        return wcscmp(Buffer, Expected) == 0 && Buffer[26] == 0x5555;
    if (Mode == OutputReset)
    {
        if (Buffer[0] != 0)
            return 0;
        for (i = 1; i <= 26; ++i)
        {
            if (Buffer[i] != 0x5555)
                return 0;
        }
        return 1;
    }
    if (Mode == OutputUnchanged)
    {
        for (i = 0; i <= 26; ++i)
        {
            if (Buffer[i] != 0x5555)
                return 0;
        }
        return 1;
    }
    return 1;
}

static void FillNarrow(char *Buffer)
{
    memset(Buffer, 0x55, 32);
}

static void FillWide(wchar_t *Buffer)
{
    int i;

    for (i = 0; i < 32; ++i)
        Buffer[i] = 0x5555;
}

static void CheckCtime32(const char *Label, int NullBuffer, size_t Count,
                         int NullTime, __time32_t Value, errno_t ExpectedStatus,
                         int ExpectedError, unsigned ExpectedHandlers,
                         const char *Expected, enum OutputMode Mode)
{
    char Buffer[32];
    errno_t Status;
    int Error;

    FillNarrow(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Status = _ctime32_s(NullBuffer ? NULL : Buffer, Count, NullTime ? NULL : &Value);
    Error = errno;
    ok(Status == ExpectedStatus, "ct32-%s status %d\n", Label, Status);
    ok(Error == ExpectedError, "ct32-%s errno %d\n", Label, Error);
    ok(InvalidParameters == ExpectedHandlers,
       "ct32-%s invalid handlers %u\n", Label, InvalidParameters);
    if (Mode != OutputSkipped)
        ok(NarrowOutputOk(Buffer, Expected, Mode), "ct32-%s output mismatch\n", Label);
}

static void CheckCtime64(const char *Label, int NullBuffer, size_t Count,
                         int NullTime, __time64_t Value, errno_t ExpectedStatus,
                         int ExpectedError, unsigned ExpectedHandlers,
                         const char *Expected, enum OutputMode Mode)
{
    char Buffer[32];
    errno_t Status;
    int Error;

    FillNarrow(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Status = _ctime64_s(NullBuffer ? NULL : Buffer, Count, NullTime ? NULL : &Value);
    Error = errno;
    ok(Status == ExpectedStatus, "ct64-%s status %d\n", Label, Status);
    ok(Error == ExpectedError, "ct64-%s errno %d\n", Label, Error);
    ok(InvalidParameters == ExpectedHandlers,
       "ct64-%s invalid handlers %u\n", Label, InvalidParameters);
    if (Mode != OutputSkipped)
        ok(NarrowOutputOk(Buffer, Expected, Mode), "ct64-%s output mismatch\n", Label);
}

static void CheckWctime32(const char *Label, int NullBuffer, size_t Count,
                          int NullTime, __time32_t Value, errno_t ExpectedStatus,
                          int ExpectedError, unsigned ExpectedHandlers,
                          const wchar_t *Expected, enum OutputMode Mode)
{
    wchar_t Buffer[32];
    errno_t Status;
    int Error;

    FillWide(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Status = _wctime32_s(NullBuffer ? NULL : Buffer, Count, NullTime ? NULL : &Value);
    Error = errno;
    ok(Status == ExpectedStatus, "wct32-%s status %d\n", Label, Status);
    ok(Error == ExpectedError, "wct32-%s errno %d\n", Label, Error);
    ok(InvalidParameters == ExpectedHandlers,
       "wct32-%s invalid handlers %u\n", Label, InvalidParameters);
    if (Mode != OutputSkipped)
        ok(WideOutputOk(Buffer, Expected, Mode), "wct32-%s output mismatch\n", Label);
}

static void CheckWctime64(const char *Label, int NullBuffer, size_t Count,
                          int NullTime, __time64_t Value, errno_t ExpectedStatus,
                          int ExpectedError, unsigned ExpectedHandlers,
                          const wchar_t *Expected, enum OutputMode Mode)
{
    wchar_t Buffer[32];
    errno_t Status;
    int Error;

    FillWide(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Status = _wctime64_s(NullBuffer ? NULL : Buffer, Count, NullTime ? NULL : &Value);
    Error = errno;
    ok(Status == ExpectedStatus, "wct64-%s status %d\n", Label, Status);
    ok(Error == ExpectedError, "wct64-%s errno %d\n", Label, Error);
    ok(InvalidParameters == ExpectedHandlers,
       "wct64-%s invalid handlers %u\n", Label, InvalidParameters);
    if (Mode != OutputSkipped)
        ok(WideOutputOk(Buffer, Expected, Mode), "wct64-%s output mismatch\n", Label);
}

START_TEST(secure_localtime)
{
    static const struct tm InvalidTm = { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    static const struct tm EpochUtc = { 0, 0, 0, 1, 0, 70, 4, 0, 0 };
    static const struct tm EpochEst5 = { 0, 0, 19, 31, 11, 69, 3, 364, 0 };
    static const struct tm EpochUtcPlus5 = { 0, 0, 5, 1, 0, 70, 4, 0, 0 };
    static const struct tm PstJanuary = { 0, 0, 16, 31, 11, 119, 2, 364, 0 };
    static const struct tm PstJuly = { 0, 0, 17, 30, 5, 120, 2, 181, 1 };
    _invalid_parameter_handler Previous;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    CheckTz("UTC0", 0, 0, -3600);
    CheckLocaltime32("nulltm", 1, 0, 0, EINVAL, EINVAL, 1, NULL);
    CheckLocaltime32("nulltime", 0, 1, 0, EINVAL, EINVAL, 1, &InvalidTm);
    CheckLocaltime32("negative", 0, 0, -1, EINVAL, EINVAL, 0, &InvalidTm);
    CheckLocaltime32("epoch", 0, 0, 0, 0, 7, 0, &EpochUtc);
    CheckLocaltime32("max", 0, 0, 2147483647, EINVAL, EINVAL, 0, &InvalidTm);
    CheckLocaltime64("nulltm", 1, 0, 0, EINVAL, EINVAL, 1, NULL);
    CheckLocaltime64("nulltime", 0, 1, 0, EINVAL, EINVAL, 1, &InvalidTm);
    CheckLocaltime64("negative", 0, 0, -1, EINVAL, EINVAL, 0, &InvalidTm);
    CheckLocaltime64("epoch", 0, 0, 0, 0, 7, 0, &EpochUtc);
    CheckLocaltime64("nearmax", 0, 0, 32536850399LL, EINVAL, EINVAL, 0, &InvalidTm);
    CheckLocaltime64("overflow", 0, 0, 32536850400LL, EINVAL, EINVAL, 0, &InvalidTm);

    CheckCtime32("nullbuf", 1, 26, 0, 0, EINVAL, EINVAL, 1,
                 NULL, OutputSkipped);
    CheckCtime32("count0", 0, 0, 0, 0, EINVAL, EINVAL, 1,
                 NULL, OutputUnchanged);
    CheckCtime32("count25", 0, 25, 0, 0, EINVAL, EINVAL, 1,
                 NULL, OutputReset);
    CheckCtime32("nulltime", 0, 26, 1, 0, EINVAL, EINVAL, 1,
                 NULL, OutputReset);
    CheckCtime32("negative", 0, 26, 0, -1, EINVAL, EINVAL, 0,
                 NULL, OutputReset);
    CheckCtime32("epoch", 0, 26, 0, 0, 0, 7, 0,
                 "Thu Jan  1 00:00:00 1970\n", OutputString);
    CheckCtime32("max", 0, 26, 0, 2147483647, EINVAL, EINVAL, 0,
                 NULL, OutputReset);
    CheckCtime64("epoch", 0, 26, 0, 0, 0, 7, 0,
                 "Thu Jan  1 00:00:00 1970\n", OutputString);
    CheckCtime64("nearmax", 0, 26, 0, 32536850399LL, EINVAL, EINVAL, 0,
                 NULL, OutputReset);
    CheckCtime64("overflow", 0, 26, 0, 32536850400LL, EINVAL, EINVAL, 0,
                 NULL, OutputReset);

    CheckWctime32("epoch", 0, 26, 0, 0, 0, 7, 0,
                  L"Thu Jan  1 00:00:00 1970\n", OutputString);
    CheckWctime32("count25", 0, 25, 0, 0, EINVAL, EINVAL, 1,
                  NULL, OutputReset);
    CheckWctime32("nulltime", 0, 26, 1, 0, EINVAL, EINVAL, 1,
                  NULL, OutputReset);
    CheckWctime32("negative", 0, 26, 0, -1, EINVAL, EINVAL, 0,
                  NULL, OutputReset);
    CheckWctime64("epoch", 0, 26, 0, 0, 0, 7, 0,
                  L"Thu Jan  1 00:00:00 1970\n", OutputString);
    CheckWctime64("nearmax", 0, 26, 0, 32536850399LL, EINVAL, EINVAL, 0,
                  NULL, OutputReset);
    CheckWctime64("overflow", 0, 26, 0, 32536850400LL, EINVAL, EINVAL, 0,
                  NULL, OutputReset);

    CheckTz("EST5", 18000, 0, -3600);
    CheckLocaltime32("est5-epoch", 0, 0, 0, 0, 7, 0, &EpochEst5);
    CheckCtime32("est5-epoch", 0, 26, 0, 0, 0, 7, 0,
                 "Wed Dec 31 19:00:00 1969\n", OutputString);
    CheckCtime64("est5-epoch", 0, 26, 0, 0, 0, 7, 0,
                 "Wed Dec 31 19:00:00 1969\n", OutputString);

    CheckTz("UTC-5", -18000, 0, -3600);
    CheckLocaltime32("utcplus5-epoch", 0, 0, 0, 0, 7, 0, &EpochUtcPlus5);
    CheckCtime32("utcplus5-epoch", 0, 26, 0, 0, 0, 7, 0,
                 "Thu Jan  1 05:00:00 1970\n", OutputString);

    CheckTz("PST8PDT", 28800, 1, -3600);
    CheckLocaltime64("pst-jan", 0, 0, 1577836800LL, 0, 7, 0, &PstJanuary);
    CheckLocaltime64("pst-jul", 0, 0, 1593561600LL, 0, 7, 0, &PstJuly);
    CheckCtime64("pst-jan", 0, 26, 0, 1577836800LL, 0, 7, 0,
                 "Tue Dec 31 16:00:00 2019\n", OutputString);
    CheckCtime64("pst-jul", 0, 26, 0, 1593561600LL, 0, 7, 0,
                 "Tue Jun 30 17:00:00 2020\n", OutputString);

    _set_thread_local_invalid_parameter_handler(Previous);
}
