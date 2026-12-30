/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure time conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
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

static struct tm TmInput(int Sec, int Min, int Hour, int Day, int Mon, int Year)
{
    struct tm Value = {Sec, Min, Hour, Day, Mon, Year, 99, 999, 99};
    return Value;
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

static void CheckGmtime32(const char *Label, int NullOut, int NullTime, __time32_t Value,
                          errno_t ExpectedStatus, int ExpectedErrno,
                          unsigned ExpectedHandlers, const struct tm *Expected)
{
    struct tm Out = {0};
    __time32_t Input = Value;
    errno_t Status;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Status = _gmtime32_s(NullOut ? NULL : &Out, NullTime ? NULL : &Input);
    Error = errno;

    ok(Status == ExpectedStatus, "g32-%s status %d expected %d\n",
       Label, Status, ExpectedStatus);
    ok(Error == ExpectedErrno, "g32-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "g32-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    if (!NullOut)
        ok(TmEqual(&Out, Expected), "g32-%s output %d,%d,%d,%d,%d,%d,%d,%d,%d\n",
           Label, Out.tm_sec, Out.tm_min, Out.tm_hour, Out.tm_mday, Out.tm_mon,
           Out.tm_year, Out.tm_wday, Out.tm_yday, Out.tm_isdst);
}

static void CheckGmtime64(const char *Label, int NullOut, int NullTime, __time64_t Value,
                          errno_t ExpectedStatus, int ExpectedErrno,
                          unsigned ExpectedHandlers, const struct tm *Expected)
{
    struct tm Out = {0};
    __time64_t Input = Value;
    errno_t Status;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Status = _gmtime64_s(NullOut ? NULL : &Out, NullTime ? NULL : &Input);
    Error = errno;

    ok(Status == ExpectedStatus, "g64-%s status %d expected %d\n",
       Label, Status, ExpectedStatus);
    ok(Error == ExpectedErrno, "g64-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "g64-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    if (!NullOut)
        ok(TmEqual(&Out, Expected), "g64-%s output %d,%d,%d,%d,%d,%d,%d,%d,%d\n",
           Label, Out.tm_sec, Out.tm_min, Out.tm_hour, Out.tm_mday, Out.tm_mon,
           Out.tm_year, Out.tm_wday, Out.tm_yday, Out.tm_isdst);
}

static void CheckMkgmtime32(const char *Label, int NullTm, struct tm Input,
                            long long ExpectedResult, int ExpectedErrno,
                            unsigned ExpectedHandlers, const struct tm *Expected)
{
    struct tm Out = Input;
    __time32_t Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = _mkgmtime32(NullTm ? NULL : &Out);
    Error = errno;

    ok((long long)Result == ExpectedResult, "m32-%s result %I64d expected %I64d\n",
       Label, (long long)Result, ExpectedResult);
    ok(Error == ExpectedErrno, "m32-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "m32-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    if (!NullTm)
        ok(TmEqual(&Out, Expected), "m32-%s output %d,%d,%d,%d,%d,%d,%d,%d,%d\n",
           Label, Out.tm_sec, Out.tm_min, Out.tm_hour, Out.tm_mday, Out.tm_mon,
           Out.tm_year, Out.tm_wday, Out.tm_yday, Out.tm_isdst);
}

static void CheckMkgmtime64(const char *Label, int NullTm, struct tm Input,
                            long long ExpectedResult, int ExpectedErrno,
                            unsigned ExpectedHandlers, const struct tm *Expected)
{
    struct tm Out = Input;
    __time64_t Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = _mkgmtime64(NullTm ? NULL : &Out);
    Error = errno;

    ok((long long)Result == ExpectedResult, "m64-%s result %I64d expected %I64d\n",
       Label, (long long)Result, ExpectedResult);
    ok(Error == ExpectedErrno, "m64-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "m64-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    if (!NullTm)
        ok(TmEqual(&Out, Expected), "m64-%s output %d,%d,%d,%d,%d,%d,%d,%d,%d\n",
           Label, Out.tm_sec, Out.tm_min, Out.tm_hour, Out.tm_mday, Out.tm_mon,
           Out.tm_year, Out.tm_wday, Out.tm_yday, Out.tm_isdst);
}

static void CheckDifftime(const char *Label, int Wide, __time64_t End, __time64_t Start,
                          double ExpectedResult, int ExpectedErrno)
{
    double Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = Wide ? _difftime64(End, Start) : _difftime32((__time32_t)End, (__time32_t)Start);
    Error = errno;

    ok(Result == ExpectedResult, "d%s-%s result %.1f expected %.1f\n",
       Wide ? "64" : "32", Label, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "d%s-%s errno %d expected %d\n",
       Wide ? "64" : "32", Label, Error, ExpectedErrno);
    ok(InvalidParameters == 0, "d%s-%s handlers %u\n",
       Wide ? "64" : "32", Label, InvalidParameters);
}

START_TEST(secure_time)
{
    static const struct tm InvalidTm = {-1, -1, -1, -1, -1, -1, -1, -1, -1};
    static const struct tm G32Neg1 = {-1, 0, 0, 1, 0, 70, 4, 0, 0};
    static const struct tm G32Min = {0, 0, -12, 1, 0, 70, 4, 0, 0};
    static const struct tm G32Epoch = {0, 0, 0, 1, 0, 70, 4, 0, 0};
    static const struct tm G32Max = {7, 14, 3, 19, 0, 138, 2, 18, 0};
    static const struct tm G64Min = {0, 0, 12, 31, 11, 69, 4, 364, 0};
    static const struct tm G64Max = {59, 59, 21, 19, 0, 1101, 1, 18, 0};
    static const struct tm MkMon12 = {0, 0, 0, 1, 0, 71, 5, 0, 0};
    static const struct tm MkMonnegOut = {0, 0, 0, 1, 11, 70, 99, 999, 99};
    static const struct tm MkMday32 = {0, 0, 0, 1, 1, 70, 0, 31, 0};
    static const struct tm MkHour24 = {0, 0, 0, 2, 0, 70, 5, 1, 0};
    static const struct tm MkMin60 = {0, 0, 1, 1, 0, 70, 4, 0, 0};
    static const struct tm MkSec60 = {0, 1, 0, 1, 0, 70, 4, 0, 0};
    static const struct tm MkSecneg = {59, 59, 23, 1, 0, 70, 4, 0, 0};
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    CheckGmtime32("nullout", 1, 0, 0, EINVAL, EINVAL, 1, NULL);
    CheckGmtime32("nulltime", 0, 1, 0, EINVAL, EINVAL, 1, &InvalidTm);
    CheckGmtime32("neg1", 0, 0, -1, 0, 7, 0, &G32Neg1);
    CheckGmtime32("minok", 0, 0, -43200, 0, 7, 0, &G32Min);
    CheckGmtime32("minbad", 0, 0, -43201, EINVAL, EINVAL, 0, &InvalidTm);
    CheckGmtime32("epoch", 0, 0, 0, 0, 7, 0, &G32Epoch);
    CheckGmtime32("max", 0, 0, 2147483647, 0, 7, 0, &G32Max);

    CheckGmtime64("nullout", 1, 0, 0, EINVAL, EINVAL, 1, NULL);
    CheckGmtime64("nulltime", 0, 1, 0, EINVAL, EINVAL, 1, &InvalidTm);
    CheckGmtime64("minok", 0, 0, -43200, 0, 7, 0, &G64Min);
    CheckGmtime64("minbad", 0, 0, -43201, EINVAL, EINVAL, 0, &InvalidTm);
    CheckGmtime64("epoch", 0, 0, 0, 0, 7, 0, &G32Epoch);
    CheckGmtime64("maxok", 0, 0, 32536850399LL, 0, 7, 0, &G64Max);
    CheckGmtime64("maxbad", 0, 0, 32536850400LL, EINVAL, EINVAL, 0, &InvalidTm);

    CheckMkgmtime32("null", 1, TmInput(0, 0, 0, 1, 0, 70), -1, EINVAL, 1, NULL);
    CheckMkgmtime32("epoch", 0, TmInput(0, 0, 0, 1, 0, 70), 0, 7, 0, &G32Epoch);
    CheckMkgmtime32("minok", 0, TmInput(0, 0, 12, 31, 11, 69), -43200, 7, 0, &G32Min);
    CheckMkgmtime32("minbad", 0, TmInput(59, 59, 11, 31, 11, 69), -1, EINVAL, 0,
                    &(const struct tm){59, 59, 11, 31, 11, 69, 99, 999, 99});
    CheckMkgmtime32("maxok", 0, TmInput(7, 14, 3, 19, 0, 138), 2147483647, 7, 0, &G32Max);
    CheckMkgmtime32("maxbad", 0, TmInput(8, 14, 3, 19, 0, 138), -1, EINVAL, 0,
                    &(const struct tm){8, 14, 3, 19, 0, 138, 99, 999, 99});
    CheckMkgmtime32("year69", 0, TmInput(0, 0, 0, 1, 0, 69), -1, EINVAL, 0,
                    &(const struct tm){0, 0, 0, 1, 0, 69, 99, 999, 99});
    CheckMkgmtime32("year139", 0, TmInput(0, 0, 0, 1, 0, 139), -1, EINVAL, 0,
                    &(const struct tm){0, 0, 0, 1, 0, 139, 99, 999, 99});
    CheckMkgmtime32("mon12", 0, TmInput(0, 0, 0, 1, 12, 70), 31536000, 7, 0, &MkMon12);
    CheckMkgmtime32("monneg", 0, TmInput(0, 0, 0, 1, -1, 70), -1, EINVAL, 0, &MkMonnegOut);
    CheckMkgmtime32("mday0", 0, TmInput(0, 0, 0, 0, 0, 70), -1, EINVAL, 0,
                    &(const struct tm){0, 0, 0, 0, 0, 70, 99, 999, 99});
    CheckMkgmtime32("mday32", 0, TmInput(0, 0, 0, 32, 0, 70), 2678400, 7, 0, &MkMday32);
    CheckMkgmtime32("hour24", 0, TmInput(0, 0, 24, 1, 0, 70), 86400, 7, 0, &MkHour24);
    CheckMkgmtime32("min60", 0, TmInput(0, 60, 0, 1, 0, 70), 3600, 7, 0, &MkMin60);
    CheckMkgmtime32("sec60", 0, TmInput(60, 0, 0, 1, 0, 70), 60, 7, 0, &MkSec60);
    CheckMkgmtime32("secneg", 0, TmInput(-1, 0, 0, 2, 0, 70), 86399, 7, 0, &MkSecneg);

    CheckMkgmtime64("null", 1, TmInput(0, 0, 0, 1, 0, 70), -1, EINVAL, 1, NULL);
    CheckMkgmtime64("epoch", 0, TmInput(0, 0, 0, 1, 0, 70), 0, 7, 0, &G32Epoch);
    CheckMkgmtime64("minok", 0, TmInput(0, 0, 12, 31, 11, 69), -43200, 7, 0, &G64Min);
    CheckMkgmtime64("minbad", 0, TmInput(59, 59, 11, 31, 11, 69), -1, EINVAL, 0,
                    &(const struct tm){59, 59, 11, 31, 11, 69, 99, 999, 99});
    CheckMkgmtime64("maxok", 0, TmInput(59, 59, 21, 19, 0, 1101), 32536850399LL, 7, 0, &G64Max);
    CheckMkgmtime64("maxbad", 0, TmInput(0, 0, 22, 19, 0, 1101), -1, EINVAL, 0,
                    &(const struct tm){0, 0, 22, 19, 0, 1101, 99, 999, 99});
    CheckMkgmtime64("year1102", 0, TmInput(0, 0, 0, 1, 0, 1102), -1, EINVAL, 0,
                    &(const struct tm){0, 0, 0, 1, 0, 1102, 99, 999, 99});
    CheckMkgmtime64("year69", 0, TmInput(0, 0, 0, 1, 0, 69), -1, EINVAL, 0,
                    &(const struct tm){0, 0, 0, 1, 0, 69, 99, 999, 99});
    CheckMkgmtime64("mon12", 0, TmInput(0, 0, 0, 1, 12, 70), 31536000, 7, 0, &MkMon12);
    CheckMkgmtime64("monneg", 0, TmInput(0, 0, 0, 1, -1, 70), -1, EINVAL, 0, &MkMonnegOut);
    CheckMkgmtime64("mday0", 0, TmInput(0, 0, 0, 0, 0, 70), -1, EINVAL, 0,
                    &(const struct tm){0, 0, 0, 0, 0, 70, 99, 999, 99});
    CheckMkgmtime64("mday32", 0, TmInput(0, 0, 0, 32, 0, 70), 2678400, 7, 0, &MkMday32);
    CheckMkgmtime64("hour24", 0, TmInput(0, 0, 24, 1, 0, 70), 86400, 7, 0, &MkHour24);
    CheckMkgmtime64("min60", 0, TmInput(0, 60, 0, 1, 0, 70), 3600, 7, 0, &MkMin60);
    CheckMkgmtime64("sec60", 0, TmInput(60, 0, 0, 1, 0, 70), 60, 7, 0, &MkSec60);
    CheckMkgmtime64("secneg", 0, TmInput(-1, 0, 0, 2, 0, 70), 86399, 7, 0, &MkSecneg);

    CheckDifftime("epoch", 0, 0, 0, 0.0, 7);
    CheckDifftime("positive", 0, 120, 30, 90.0, 7);
    CheckDifftime("negative-result", 0, 30, 120, -90.0, 7);
    CheckDifftime("negend", 0, -1, 0, 0.0, EINVAL);
    CheckDifftime("negstart", 0, 0, -1, 0.0, EINVAL);
    CheckDifftime("bothneg", 0, -10, -20, 0.0, EINVAL);
    CheckDifftime("epoch", 1, 0, 0, 0.0, 7);
    CheckDifftime("positive", 1, 4102444800LL, 1, 4102444799.0, 7);
    CheckDifftime("negative-result", 1, 1, 4102444800LL, -4102444799.0, 7);
    CheckDifftime("negend", 1, -1, 0, 0.0, EINVAL);
    CheckDifftime("negstart", 1, 0, -1, 0.0, EINVAL);
    CheckDifftime("bothneg", 1, -10, -20, 0.0, EINVAL);

    _set_thread_local_invalid_parameter_handler(Previous);
}
