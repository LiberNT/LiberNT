/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boundary and domain tests for lrint and llrint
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
    LongResult = lrint(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongResult == Row->LongResult && Status == Row->LongStatus && Error == Row->LongErrno,
       "lrint(%s) returned %ld status %x errno %d, expected %ld status %x errno %d\n",
       Row->Name, LongResult, Status, Error, Row->LongResult, Row->LongStatus, Row->LongErrno);

    errno = KEEP_ERRNO;
    _clearfp();
    LongLongResult = llrint(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongLongResult == Row->LongLongResult && Status == Row->LongLongStatus && Error == Row->LongLongErrno,
       "llrint(%s) returned %lld status %x errno %d, expected %lld status %x errno %d\n",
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
    LongResult = lrintf(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongResult == Row->LongResult && Status == Row->LongStatus && Error == Row->LongErrno,
       "lrintf(%s) returned %ld status %x errno %d, expected %ld status %x errno %d\n",
       Row->Name, LongResult, Status, Error, Row->LongResult, Row->LongStatus, Row->LongErrno);

    errno = KEEP_ERRNO;
    _clearfp();
    LongLongResult = llrintf(Row->Input);
    Status = _statusfp() & STATUS_MASK;
    Error = errno;
    ok(LongLongResult == Row->LongLongResult && Status == Row->LongLongStatus && Error == Row->LongLongErrno,
       "llrintf(%s) returned %lld status %x errno %d, expected %lld status %x errno %d\n",
       Row->Name, LongLongResult, Status, Error, Row->LongLongResult, Row->LongLongStatus, Row->LongLongErrno);
}

START_TEST(lrint_edges)
{
    static const DOUBLE_CASE DoubleCases[] =
    {
        { "pzero", 0.0, 0, 0, KEEP_ERRNO, 0, 0, KEEP_ERRNO },
        { "nzero", -0.0, 0, 0, KEEP_ERRNO, 0, 0, KEEP_ERRNO },
        { "subnormal", 4.9406564584124654e-324, 0, _SW_INEXACT, KEEP_ERRNO, 0, _SW_INEXACT, KEEP_ERRNO },
        { "longmax", 2147483647.0, LONG_MAX, 0, KEEP_ERRNO, LONG_MAX, 0, KEEP_ERRNO },
        { "longmaxhalf", 2147483647.5, 0, _SW_INVALID | _SW_INEXACT, EDOM, 2147483648LL, _SW_INEXACT, KEEP_ERRNO },
        { "longover", 2147483648.0, 0, _SW_INVALID, EDOM, 2147483648LL, 0, KEEP_ERRNO },
        { "longmin", -2147483648.0, LONG_MIN, 0, KEEP_ERRNO, LONG_MIN, 0, KEEP_ERRNO },
        { "longminhalf", -2147483648.5, LONG_MIN, _SW_INEXACT, KEEP_ERRNO, LONG_MIN, _SW_INEXACT, KEEP_ERRNO },
        { "llvalid", 0x1.fffffffffffffp62, 0, _SW_INVALID, EDOM, 9223372036854774784LL, 0, KEEP_ERRNO },
        { "llover", 0x1p63, 0, _SW_INVALID, EDOM, LLONG_MIN, _SW_INVALID, KEEP_ERRNO },
        { "llabove", 0x1.0000000000001p63, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "llmin", -0x1p63, 0, _SW_INVALID, EDOM, LLONG_MIN, 0, KEEP_ERRNO },
        { "llunder", -0x1.0000000000001p63, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "pinf", INFINITY, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "ninf", -INFINITY, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "nan", NAN, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
        { "negnan", -NAN, 0, _SW_INVALID, EDOM, 0, _SW_INVALID, EDOM },
    };
    static const FLOAT_CASE FloatCases[] =
    {
        { "pzero", 0.0f, 0, 0, KEEP_ERRNO, 0, 0, KEEP_ERRNO },
        { "nzero", -0.0f, 0, 0, KEEP_ERRNO, 0, 0, KEEP_ERRNO },
        { "subnormal", 1.40129846e-45f, 0, _SW_INEXACT, KEEP_ERRNO, 0, _SW_INEXACT, KEEP_ERRNO },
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
