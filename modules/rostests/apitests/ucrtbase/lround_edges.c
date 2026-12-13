/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boundary and domain tests for lround and llround
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>

#define STATUS_MASK (_SW_INEXACT | _SW_INVALID)
#define KEEP_ERRNO 12345

typedef struct
{
    const char *Name;
    double Input;
    long LongResult;
    unsigned int LongStatus;
    int LongErrno;
    long long LongLongResult;
    unsigned int LongLongStatus;
    int LongLongErrno;
} DOUBLE_CASE;

typedef struct
{
    const char *Name;
    float Input;
    long LongResult;
    unsigned int LongStatus;
    int LongErrno;
    long long LongLongResult;
    unsigned int LongLongStatus;
    int LongLongErrno;
} FLOAT_CASE;

static void CheckDouble(const DOUBLE_CASE *Row)
{
    long LongResult;
    long long LongLongResult;
    unsigned int Status;
    int Error;

    errno = KEEP_ERRNO;
    _clearfp();
    LongResult = lround(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongResult == Row->LongResult && Status == Row->LongStatus && Error == Row->LongErrno,
       "lround(%s) returned %ld status %x errno %d, expected %ld status %x errno %d\n",
       Row->Name, LongResult, Status, Error, Row->LongResult, Row->LongStatus, Row->LongErrno);

    errno = KEEP_ERRNO;
    _clearfp();
    LongLongResult = llround(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongLongResult == Row->LongLongResult && Status == Row->LongLongStatus && Error == Row->LongLongErrno,
       "llround(%s) returned %lld status %x errno %d, expected %lld status %x errno %d\n",
       Row->Name, LongLongResult, Status, Error, Row->LongLongResult, Row->LongLongStatus, Row->LongLongErrno);
}

static void CheckFloat(const FLOAT_CASE *Row)
{
    long LongResult;
    long long LongLongResult;
    unsigned int Status;
    int Error;

    errno = KEEP_ERRNO;
    _clearfp();
    LongResult = lroundf(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongResult == Row->LongResult && Status == Row->LongStatus && Error == Row->LongErrno,
       "lroundf(%s) returned %ld status %x errno %d, expected %ld status %x errno %d\n",
       Row->Name, LongResult, Status, Error, Row->LongResult, Row->LongStatus, Row->LongErrno);

    errno = KEEP_ERRNO;
    _clearfp();
    LongLongResult = llroundf(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongLongResult == Row->LongLongResult && Status == Row->LongLongStatus && Error == Row->LongLongErrno,
       "llroundf(%s) returned %lld status %x errno %d, expected %lld status %x errno %d\n",
       Row->Name, LongLongResult, Status, Error, Row->LongLongResult, Row->LongLongStatus, Row->LongLongErrno);
}

START_TEST(lround_edges)
{
    static const DOUBLE_CASE DoubleCases[] =
    {
        { "half", 0.5, 1, 0, KEEP_ERRNO, 1, 0, KEEP_ERRNO },
        { "neghalf", -0.5, -1, 0, KEEP_ERRNO, -1, 0, KEEP_ERRNO },
        { "longvalidtie", 2147483646.5, LONG_MAX, 0, KEEP_ERRNO, LONG_MAX, 0, KEEP_ERRNO },
        { "longovertie", 2147483647.5, 0, _SW_INVALID, EDOM, 2147483648LL, 0, KEEP_ERRNO },
        { "longover", 2147483648.0, 0, _SW_INVALID, EDOM, 2147483648LL, 0, KEEP_ERRNO },
        { "longmin", -2147483648.0, LONG_MIN, 0, KEEP_ERRNO, LONG_MIN, 0, KEEP_ERRNO },
        { "longminvalidfrac", -2147483648.49, LONG_MIN, 0, KEEP_ERRNO, LONG_MIN, 0, KEEP_ERRNO },
        { "longundertie", -2147483648.5, 0, _SW_INVALID, EDOM, -2147483649LL, 0, KEEP_ERRNO },
        { "llvalid", 0x1.fffffffffffffp62, 0, _SW_INVALID, EDOM, 9223372036854774784LL, 0, KEEP_ERRNO },
        { "llover", 0x1p63, 0, _SW_INVALID, EDOM, LLONG_MIN, _SW_INVALID, KEEP_ERRNO },
        { "llabove", 0x1.0000000000001p63, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "llmin", -0x1p63, 0, _SW_INVALID, EDOM, LLONG_MIN, 0, KEEP_ERRNO },
        { "llunder", -0x1.0000000000001p63, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "pinf", INFINITY, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "ninf", -INFINITY, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "nan", NAN, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
    };
    static const FLOAT_CASE FloatCases[] =
    {
        { "half", 0.5f, 1, 0, KEEP_ERRNO, 1, 0, KEEP_ERRNO },
        { "neghalf", -0.5f, -1, 0, KEEP_ERRNO, -1, 0, KEEP_ERRNO },
        { "longvalid", 0x1.fffffep30f, 2147483520, 0, KEEP_ERRNO, 2147483520, 0, KEEP_ERRNO },
        { "longover", 0x1p31f, LONG_MIN, _SW_INVALID, KEEP_ERRNO, 2147483648LL, 0, KEEP_ERRNO },
        { "longabove", 0x1.000002p31f, 0, _SW_INVALID, EDOM, 2147483904LL, 0, KEEP_ERRNO },
        { "longmin", -0x1p31f, LONG_MIN, 0, KEEP_ERRNO, LONG_MIN, 0, KEEP_ERRNO },
        { "llvalid", 0x1.fffffep62f, 0, _SW_INVALID, EDOM, 9223371487098961920LL, 0, KEEP_ERRNO },
        { "llover", 0x1p63f, 0, _SW_INVALID, EDOM, LLONG_MIN, _SW_INVALID, KEEP_ERRNO },
        { "llabove", 0x1.000002p63f, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "llmin", -0x1p63f, 0, _SW_INVALID, EDOM, LLONG_MIN, 0, KEEP_ERRNO },
        { "llunder", -0x1.000002p63f, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "pinf", INFINITY, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "ninf", -INFINITY, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "nan", NAN, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(DoubleCases); Index++)
        CheckDouble(&DoubleCases[Index]);
    for (Index = 0; Index < ARRAYSIZE(FloatCases); Index++)
        CheckFloat(&FloatCases[Index]);
}
