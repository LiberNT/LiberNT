/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the time conversion results of Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct
{
    long long Input;
    int Null;
    int Errno;
    int Year, Mon, Mday, Hour, Min, Sec, Wday, Yday;
} GM_ROW;

/* Measured on Windows 11 build 26200 x86-64 and WoW64 (identical results) */
static const GM_ROW Gm64Rows[] =
{
    { 0,                0, 0,  70, 0, 1,  0,  0,  0, 4,   0 },
    { 1,                0, 0,  70, 0, 1,  0,  0,  1, 4,   0 },
    { -1,               0, 0,  69, 11, 31, 23, 59, 59, 4, 364 },
    { 59,               0, 0,  70, 0, 1,  0,  0,  59, 4,  0 },
    { 60,               0, 0,  70, 0, 1,  0,  1,  0, 4,   0 },
    { 3600,             0, 0,  70, 0, 1,  1,  0,  0, 4,   0 },
    { 86399,            0, 0,  70, 0, 1,  23, 59, 59, 4,  0 },
    { 86400,            0, 0,  70, 0, 2,  0,  0,  0, 5,   1 },
    { 2147483647LL,     0, 0,  138, 0, 19, 3,  14, 7, 2,   18 },
    { 2147483648LL,     0, 0,  138, 0, 19, 3,  14, 8, 2,   18 },
    { 4294967295LL,     0, 0,  206, 1, 7,  6,  28, 15, 0,  37 },
    { 4294967296LL,     0, 0,  206, 1, 7,  6,  28, 16, 0,  37 },
    { -2147483648LL,    1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { -2147483649LL,    1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { -2208988800LL,    1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { -2209075200LL,    1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 951782400LL,      0, 0,  100, 1, 29, 0,  0,  0, 2,   59 },
    { 951868799LL,      0, 0,  100, 1, 29, 23, 59, 59, 2,  59 },
    { 4102444800LL,     0, 0,  200, 0, 1,  0,  0,  0, 5,   0 },
    { -62167219200LL,   1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { -62135596800LL,   1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 253402300799LL,   1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 253402300800LL,   1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 32503680000LL,    0, 0,  1100, 0, 1,  0,  0,  0, 3,   0 },
    { -30610224000LL,   1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 140737488355327LL, 1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
};

/* The 32-bit variant does not normalize negative inputs: the division
   truncates toward zero and leaves negative field values in the struct. */
static const GM_ROW Gm32Rows[] =
{
    { 0,                0, 0,  70, 0, 1,  0,  0,  0, 4,   0 },
    { 1,                0, 0,  70, 0, 1,  0,  0,  1, 4,   0 },
    { -1,               0, 0,  70, 0, 1,  0,  0,  -1, 4,  0 },
    { 59,               0, 0,  70, 0, 1,  0,  0,  59, 4,  0 },
    { 60,               0, 0,  70, 0, 1,  0,  1,  0, 4,   0 },
    { 3600,             0, 0,  70, 0, 1,  1,  0,  0, 4,   0 },
    { 86399,            0, 0,  70, 0, 1,  23, 59, 59, 4,  0 },
    { 86400,            0, 0,  70, 0, 2,  0,  0,  0, 5,   1 },
    { 2147483647LL,     0, 0,  138, 0, 19, 3,  14, 7, 2,   18 },
    { 2147483648LL,     1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 4294967295LL,     0, 0,  70, 0, 1,  0,  0,  -1, 4,  0 },
    { -2147483648LL,    1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 951782400LL,      0, 0,  100, 1, 29, 0,  0,  0, 2,   59 },
    { 951868799LL,      0, 0,  100, 1, 29, 23, 59, 59, 2,  59 },
    { 4102444800LL,     1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0 },
};

static void CheckGm64(const GM_ROW *Row, int Index)
{
    __time64_t Value = (__time64_t)Row->Input;
    struct tm *Result;
    int ErrorAfter;

    errno = 0;
    Result = _gmtime64(&Value);
    ErrorAfter = errno;
    if (Row->Null)
    {
        ok(Result == NULL, "g64[%d] %lld: expected NULL, got %p errno=%d\n",
           Index, Row->Input, (void *)Result, ErrorAfter);
        ok(ErrorAfter == Row->Errno, "g64[%d] %lld: errno=%d expected=%d\n",
           Index, Row->Input, ErrorAfter, Row->Errno);
        return;
    }
    if (Result == NULL)
    {
        ok(0, "g64[%d] %lld: unexpected NULL errno=%d\n", Index, Row->Input, ErrorAfter);
        return;
    }
    ok(Result->tm_year == Row->Year && Result->tm_mon == Row->Mon &&
       Result->tm_mday == Row->Mday && Result->tm_hour == Row->Hour &&
       Result->tm_min == Row->Min && Result->tm_sec == Row->Sec,
       "g64[%d] %lld: got y=%d mo=%d d=%d h=%d mi=%d s=%d expected y=%d mo=%d d=%d h=%d mi=%d s=%d\n",
       Index, Row->Input, Result->tm_year, Result->tm_mon, Result->tm_mday,
       Result->tm_hour, Result->tm_min, Result->tm_sec,
       Row->Year, Row->Mon, Row->Mday, Row->Hour, Row->Min, Row->Sec);
    ok(Result->tm_wday == Row->Wday && Result->tm_yday == Row->Yday,
       "g64[%d] %lld: got wd=%d yd=%d expected wd=%d yd=%d\n",
       Index, Row->Input, Result->tm_wday, Result->tm_yday, Row->Wday, Row->Yday);
    ok(Result->tm_isdst == 0, "g64[%d] %lld: isdst=%d expected 0\n",
       Index, Row->Input, Result->tm_isdst);
    ok(ErrorAfter == 0, "g64[%d] %lld: errno=%d expected 0\n", Index, Row->Input, ErrorAfter);
}

static void CheckGm32(const GM_ROW *Row, int Index)
{
    __time32_t Value = (__time32_t)Row->Input;
    struct tm *Result;
    int ErrorAfter;

    errno = 0;
    Result = _gmtime32(&Value);
    ErrorAfter = errno;
    if (Row->Null)
    {
        ok(Result == NULL, "g32[%d] %lld: expected NULL, got %p errno=%d\n",
           Index, Row->Input, (void *)Result, ErrorAfter);
        ok(ErrorAfter == Row->Errno, "g32[%d] %lld: errno=%d expected=%d\n",
           Index, Row->Input, ErrorAfter, Row->Errno);
        return;
    }
    if (Result == NULL)
    {
        ok(0, "g32[%d] %lld: unexpected NULL errno=%d\n", Index, Row->Input, ErrorAfter);
        return;
    }
    ok(Result->tm_year == Row->Year && Result->tm_mon == Row->Mon &&
       Result->tm_mday == Row->Mday && Result->tm_hour == Row->Hour &&
       Result->tm_min == Row->Min && Result->tm_sec == Row->Sec,
       "g32[%d] %lld: got y=%d mo=%d d=%d h=%d mi=%d s=%d expected y=%d mo=%d d=%d h=%d mi=%d s=%d\n",
       Index, Row->Input, Result->tm_year, Result->tm_mon, Result->tm_mday,
       Result->tm_hour, Result->tm_min, Result->tm_sec,
       Row->Year, Row->Mon, Row->Mday, Row->Hour, Row->Min, Row->Sec);
    ok(Result->tm_wday == Row->Wday && Result->tm_yday == Row->Yday,
       "g32[%d] %lld: got wd=%d yd=%d expected wd=%d yd=%d\n",
       Index, Row->Input, Result->tm_wday, Result->tm_yday, Row->Wday, Row->Yday);
    ok(Result->tm_isdst == 0, "g32[%d] %lld: isdst=%d expected 0\n",
       Index, Row->Input, Result->tm_isdst);
    ok(ErrorAfter == 0, "g32[%d] %lld: errno=%d expected 0\n", Index, Row->Input, ErrorAfter);
}

typedef struct
{
    int Year, Mon, Mday, Hour, Min, Sec;
    long long Expected;
    int ExpectedErrno;
} MK_ROW;

static const MK_ROW MkRows[] =
{
    { 70,  0,  1,  0,  0,  0,   0,           0 },
    { 138, 0,  19, 3,  14, 7,   2147483647, 0 },
    { 100, 11, 31, 23, 59, 59,  978307199,  0 },
    { 69,  11, 31, 23, 59, 59,  -1,         0 },
    { 300, 0,  1,  0,  0,  0,   7258118400, 0 },
    { 70,  0,  32, 0,  0,  0,   2678400,    0 },
    { 70,  13, 1,  0,  0,  0,   34214400,   0 },
    { 70,  -1, 1,  0,  0,  0,   -1,         EINVAL },
};


/* Measured on Windows 11 build 26200 x86-64 and WoW64 (identical results) with the
   TZ environment variable controlling the conversion. The environment path never
   touches _dstbias, which keeps its CRT initial value of -3600 because no system
   time zone lookup runs before these rows in the test process. */
typedef struct
{
    const char *Tz;
    long Timezone;
    int Daylight;
    long Dstbias;
    const char *Name0;
    const char *Name1;
} TZ_ROW;

static const TZ_ROW TzRows[] =
{
    { "CET-1CEST", -3600, 1, -3600, "CET", "CES" },
    { "CET-1CEST,M3.5.0/2,M10.5.0/3", -3600, 1, -3600, "CET", "CES" },
    { "EST5", 18000, 0, -3600, "EST", "" },
    { "IST-5:30", -19800, 0, -3600, "IST", "" },
    { "NST3:30", 12600, 0, -3600, "NST", "" },
    { "NZST-12NZDT,M9.5.0,M4.1.0/3", 0, 1, -3600, "NZS", "T-1" },
    { "PST8", 28800, 0, -3600, "PST", "" },
    { "PST8PDT", 28800, 1, -3600, "PST", "PDT" },
    { "PST8PDT,M3.2.0/2,M11.1.0/2", 28800, 1, -3600, "PST", "PDT" },
    { "UTC0", 0, 0, -3600, "UTC", "" },
    { "XYZ", 0, 0, -3600, "XYZ", "" },
};

typedef struct
{
    int Year, Mon, Mday, Hour, Min, Sec, Wday, Yday, Isdst;
} LT_ROW;

/* Row order: winter(951782400 UTC) summer(962409600) sp00-pre(954669599) sp00-at(954669600)
   sp00-post(954669601) fa00-pre(972809999) fa00-at(972810000) fa00-post(972810001)
   y05mar15(1110888000) y05apr15(1113566400) y08mar15(1205582400) sp08-at(1205056800) */
static const long long LtInputs[12] =
{
    951782400LL, 962409600LL, 954669599LL, 954669600LL, 954669601LL,
    972809999LL, 972810000LL, 972810001LL, 1110888000LL, 1113566400LL,
    1205582400LL, 1205056800LL
};

static const LT_ROW LtRows[11][12] =
{
    /* CET-1CEST */
    {
        { 100, 1, 29, 1, 0, 0, 2, 59, 0 },
        { 100, 6, 1, 2, 0, 0, 6, 182, 1 },
        { 100, 3, 2, 11, 59, 59, 0, 92, 1 },
        { 100, 3, 2, 12, 0, 0, 0, 92, 1 },
        { 100, 3, 2, 12, 0, 1, 0, 92, 1 },
        { 100, 9, 29, 9, 59, 59, 0, 302, 0 },
        { 100, 9, 29, 10, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 10, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 13, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 14, 0, 0, 5, 104, 1 },
        { 108, 2, 15, 14, 0, 0, 6, 74, 1 },
        { 108, 2, 9, 12, 0, 0, 0, 68, 1 },
    },
    /* CET-1CEST,M3.5.0/2,M10.5.0/3 */
    {
        { 100, 1, 29, 1, 0, 0, 2, 59, 0 },
        { 100, 6, 1, 2, 0, 0, 6, 182, 1 },
        { 100, 3, 2, 11, 59, 59, 0, 92, 1 },
        { 100, 3, 2, 12, 0, 0, 0, 92, 1 },
        { 100, 3, 2, 12, 0, 1, 0, 92, 1 },
        { 100, 9, 29, 9, 59, 59, 0, 302, 0 },
        { 100, 9, 29, 10, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 10, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 13, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 14, 0, 0, 5, 104, 1 },
        { 108, 2, 15, 14, 0, 0, 6, 74, 1 },
        { 108, 2, 9, 12, 0, 0, 0, 68, 1 },
    },
    /* EST5 */
    {
        { 100, 1, 28, 19, 0, 0, 1, 58, 0 },
        { 100, 5, 30, 19, 0, 0, 5, 181, 0 },
        { 100, 3, 2, 4, 59, 59, 0, 92, 0 },
        { 100, 3, 2, 5, 0, 0, 0, 92, 0 },
        { 100, 3, 2, 5, 0, 1, 0, 92, 0 },
        { 100, 9, 29, 3, 59, 59, 0, 302, 0 },
        { 100, 9, 29, 4, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 4, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 7, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 7, 0, 0, 5, 104, 0 },
        { 108, 2, 15, 7, 0, 0, 6, 74, 0 },
        { 108, 2, 9, 5, 0, 0, 0, 68, 0 },
    },
    /* IST-5:30 */
    {
        { 100, 1, 29, 5, 30, 0, 2, 59, 0 },
        { 100, 6, 1, 5, 30, 0, 6, 182, 0 },
        { 100, 3, 2, 15, 29, 59, 0, 92, 0 },
        { 100, 3, 2, 15, 30, 0, 0, 92, 0 },
        { 100, 3, 2, 15, 30, 1, 0, 92, 0 },
        { 100, 9, 29, 14, 29, 59, 0, 302, 0 },
        { 100, 9, 29, 14, 30, 0, 0, 302, 0 },
        { 100, 9, 29, 14, 30, 1, 0, 302, 0 },
        { 105, 2, 15, 17, 30, 0, 2, 73, 0 },
        { 105, 3, 15, 17, 30, 0, 5, 104, 0 },
        { 108, 2, 15, 17, 30, 0, 6, 74, 0 },
        { 108, 2, 9, 15, 30, 0, 0, 68, 0 },
    },
    /* NST3:30 */
    {
        { 100, 1, 28, 20, 30, 0, 1, 58, 0 },
        { 100, 5, 30, 20, 30, 0, 5, 181, 0 },
        { 100, 3, 2, 6, 29, 59, 0, 92, 0 },
        { 100, 3, 2, 6, 30, 0, 0, 92, 0 },
        { 100, 3, 2, 6, 30, 1, 0, 92, 0 },
        { 100, 9, 29, 5, 29, 59, 0, 302, 0 },
        { 100, 9, 29, 5, 30, 0, 0, 302, 0 },
        { 100, 9, 29, 5, 30, 1, 0, 302, 0 },
        { 105, 2, 15, 8, 30, 0, 2, 73, 0 },
        { 105, 3, 15, 8, 30, 0, 5, 104, 0 },
        { 108, 2, 15, 8, 30, 0, 6, 74, 0 },
        { 108, 2, 9, 6, 30, 0, 0, 68, 0 },
    },
    /* NZST-12NZDT,M9.5.0,M4.1.0/3 */
    {
        { 100, 1, 29, 0, 0, 0, 2, 59, 0 },
        { 100, 6, 1, 1, 0, 0, 6, 182, 1 },
        { 100, 3, 2, 10, 59, 59, 0, 92, 1 },
        { 100, 3, 2, 11, 0, 0, 0, 92, 1 },
        { 100, 3, 2, 11, 0, 1, 0, 92, 1 },
        { 100, 9, 29, 8, 59, 59, 0, 302, 0 },
        { 100, 9, 29, 9, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 9, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 12, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 13, 0, 0, 5, 104, 1 },
        { 108, 2, 15, 13, 0, 0, 6, 74, 1 },
        { 108, 2, 9, 11, 0, 0, 0, 68, 1 },
    },
    /* PST8 */
    {
        { 100, 1, 28, 16, 0, 0, 1, 58, 0 },
        { 100, 5, 30, 16, 0, 0, 5, 181, 0 },
        { 100, 3, 2, 1, 59, 59, 0, 92, 0 },
        { 100, 3, 2, 2, 0, 0, 0, 92, 0 },
        { 100, 3, 2, 2, 0, 1, 0, 92, 0 },
        { 100, 9, 29, 0, 59, 59, 0, 302, 0 },
        { 100, 9, 29, 1, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 1, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 4, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 4, 0, 0, 5, 104, 0 },
        { 108, 2, 15, 4, 0, 0, 6, 74, 0 },
        { 108, 2, 9, 2, 0, 0, 0, 68, 0 },
    },
    /* PST8PDT */
    {
        { 100, 1, 28, 16, 0, 0, 1, 58, 0 },
        { 100, 5, 30, 17, 0, 0, 5, 181, 1 },
        { 100, 3, 2, 1, 59, 59, 0, 92, 0 },
        { 100, 3, 2, 3, 0, 0, 0, 92, 1 },
        { 100, 3, 2, 3, 0, 1, 0, 92, 1 },
        { 100, 9, 29, 1, 59, 59, 0, 302, 1 },
        { 100, 9, 29, 1, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 1, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 4, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 5, 0, 0, 5, 104, 1 },
        { 108, 2, 15, 5, 0, 0, 6, 74, 1 },
        { 108, 2, 9, 3, 0, 0, 0, 68, 1 },
    },
    /* PST8PDT,M3.2.0/2,M11.1.0/2 */
    {
        { 100, 1, 28, 16, 0, 0, 1, 58, 0 },
        { 100, 5, 30, 17, 0, 0, 5, 181, 1 },
        { 100, 3, 2, 1, 59, 59, 0, 92, 0 },
        { 100, 3, 2, 3, 0, 0, 0, 92, 1 },
        { 100, 3, 2, 3, 0, 1, 0, 92, 1 },
        { 100, 9, 29, 1, 59, 59, 0, 302, 1 },
        { 100, 9, 29, 1, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 1, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 4, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 5, 0, 0, 5, 104, 1 },
        { 108, 2, 15, 5, 0, 0, 6, 74, 1 },
        { 108, 2, 9, 3, 0, 0, 0, 68, 1 },
    },
    /* UTC0 */
    {
        { 100, 1, 29, 0, 0, 0, 2, 59, 0 },
        { 100, 6, 1, 0, 0, 0, 6, 182, 0 },
        { 100, 3, 2, 9, 59, 59, 0, 92, 0 },
        { 100, 3, 2, 10, 0, 0, 0, 92, 0 },
        { 100, 3, 2, 10, 0, 1, 0, 92, 0 },
        { 100, 9, 29, 8, 59, 59, 0, 302, 0 },
        { 100, 9, 29, 9, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 9, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 12, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 12, 0, 0, 5, 104, 0 },
        { 108, 2, 15, 12, 0, 0, 6, 74, 0 },
        { 108, 2, 9, 10, 0, 0, 0, 68, 0 },
    },
    /* XYZ */
    {
        { 100, 1, 29, 0, 0, 0, 2, 59, 0 },
        { 100, 6, 1, 0, 0, 0, 6, 182, 0 },
        { 100, 3, 2, 9, 59, 59, 0, 92, 0 },
        { 100, 3, 2, 10, 0, 0, 0, 92, 0 },
        { 100, 3, 2, 10, 0, 1, 0, 92, 0 },
        { 100, 9, 29, 8, 59, 59, 0, 302, 0 },
        { 100, 9, 29, 9, 0, 0, 0, 302, 0 },
        { 100, 9, 29, 9, 0, 1, 0, 302, 0 },
        { 105, 2, 15, 12, 0, 0, 2, 73, 0 },
        { 105, 3, 15, 12, 0, 0, 5, 104, 0 },
        { 108, 2, 15, 12, 0, 0, 6, 74, 0 },
        { 108, 2, 9, 10, 0, 0, 0, 68, 0 },
    },
};

typedef struct
{
    long long Result;
    int Errno;
    int Year, Mon, Mday, Hour, Min, Sec, Isdst;
} MK_OUT;

/* Row order: winter(2000-01-29 00:00 isdst=-1) summer(2000-07-02 00:00 isdst=-1)
   gap(2000-04-02 02:30 isdst=-1) ambig(2000-10-29 01:30 isdst=-1)
   fisdst1(2000-01-29 12:00 isdst=1) fisdst0(same isdst=0).
   For fisdst rows only Hour and Isdst are pinned; other fields carry the
   winter values. */
static const MK_OUT MkOutRows[11][6] =
{
    /* CET-1CEST */
    {
        { 949100400LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962488800LL, 0, 100, 6, 2, 0, 0, 0, 1 },
        { 954635400LL, 0, 100, 3, 2, 1, 30, 0, 0 },
        { 972779400LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949140000LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949143600LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* CET-1CEST,M3.5.0/2,M10.5.0/3 */
    {
        { 949100400LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962488800LL, 0, 100, 6, 2, 0, 0, 0, 1 },
        { 954635400LL, 0, 100, 3, 2, 1, 30, 0, 0 },
        { 972779400LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949140000LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949143600LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* EST5 */
    {
        { 949122000LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962514000LL, 0, 100, 6, 2, 0, 0, 0, 0 },
        { 954660600LL, 0, 100, 3, 2, 2, 30, 0, 0 },
        { 972801000LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949161600LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949165200LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* IST-5:30 */
    {
        { 949084200LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962476200LL, 0, 100, 6, 2, 0, 0, 0, 0 },
        { 954622800LL, 0, 100, 3, 2, 2, 30, 0, 0 },
        { 972763200LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949123800LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949127400LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* NST3:30 */
    {
        { 949116600LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962508600LL, 0, 100, 6, 2, 0, 0, 0, 0 },
        { 954655200LL, 0, 100, 3, 2, 2, 30, 0, 0 },
        { 972795600LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949156200LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949159800LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* NZST-12NZDT,M9.5.0,M4.1.0/3 */
    {
        { 949104000LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962492400LL, 0, 100, 6, 2, 0, 0, 0, 1 },
        { 954639000LL, 0, 100, 3, 2, 1, 30, 0, 0 },
        { 972783000LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949143600LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949147200LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* PST8 */
    {
        { 949132800LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962524800LL, 0, 100, 6, 2, 0, 0, 0, 0 },
        { 954671400LL, 0, 100, 3, 2, 2, 30, 0, 0 },
        { 972811800LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949172400LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949176000LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* PST8PDT */
    {
        { 949132800LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962521200LL, 0, 100, 6, 2, 0, 0, 0, 1 },
        { 954667800LL, 0, 100, 3, 2, 1, 30, 0, 0 },
        { 972811800LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949172400LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949176000LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* PST8PDT,M3.2.0/2,M11.1.0/2 */
    {
        { 949132800LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962521200LL, 0, 100, 6, 2, 0, 0, 0, 1 },
        { 954667800LL, 0, 100, 3, 2, 1, 30, 0, 0 },
        { 972811800LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949172400LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949176000LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* UTC0 */
    {
        { 949104000LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962496000LL, 0, 100, 6, 2, 0, 0, 0, 0 },
        { 954642600LL, 0, 100, 3, 2, 2, 30, 0, 0 },
        { 972783000LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949143600LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949147200LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
    /* XYZ */
    {
        { 949104000LL, 0, 100, 0, 29, 0, 0, 0, 0 },
        { 962496000LL, 0, 100, 6, 2, 0, 0, 0, 0 },
        { 954642600LL, 0, 100, 3, 2, 2, 30, 0, 0 },
        { 972783000LL, 0, 100, 9, 29, 1, 30, 0, 0 },
        { 949143600LL, 0, 100, 0, 29, 11, 0, 0, 0 },
        { 949147200LL, 0, 100, 0, 29, 12, 0, 0, 0 },
    },
};

static char TzEnvBuf[256];

static void SetTz(const char *Tz)
{
    snprintf(TzEnvBuf, sizeof(TzEnvBuf), "TZ=%s", Tz);
    _putenv(TzEnvBuf);
    _tzset();
}

static void CheckTzGlobals(const TZ_ROW *Row, int Index)
{
    long Timezone = 0;
    long Dstbias = 0;
    int Daylight = 0;

    SetTz(Row->Tz);
    _get_timezone(&Timezone);
    _get_daylight(&Daylight);
    _get_dstbias(&Dstbias);
    ok(Timezone == Row->Timezone, "tz[%d] \"%s\": timezone=%ld expected %ld\n",
       Index, Row->Tz, Timezone, Row->Timezone);
    ok(Daylight == Row->Daylight, "tz[%d] \"%s\": daylight=%d expected %d\n",
       Index, Row->Tz, Daylight, Row->Daylight);
    ok(Dstbias == Row->Dstbias, "tz[%d] \"%s\": dstbias=%ld expected %ld\n",
       Index, Row->Tz, Dstbias, Row->Dstbias);
    ok(strcmp(_tzname[0], Row->Name0) == 0, "tz[%d] \"%s\": tzname[0]=\"%s\" expected \"%s\"\n",
       Index, Row->Tz, _tzname[0], Row->Name0);
    ok(strcmp(_tzname[1], Row->Name1) == 0, "tz[%d] \"%s\": tzname[1]=\"%s\" expected \"%s\"\n",
       Index, Row->Tz, _tzname[1], Row->Name1);
}

static void CheckLt(const TZ_ROW *TzRow, int Zone, int RowIndex, const LT_ROW *Row)
{
    __time64_t Value = (__time64_t)LtInputs[RowIndex];
    struct tm *Result;
    int ErrorAfter;

    SetTz(TzRow->Tz);
    errno = 0;
    Result = _localtime64(&Value);
    ErrorAfter = errno;
    if (Result == NULL)
    {
        ok(0, "lt[%d][%d] \"%s\" %lld: unexpected NULL errno=%d\n",
           Zone, RowIndex, TzRow->Tz, LtInputs[RowIndex], ErrorAfter);
        return;
    }
    ok(Result->tm_year == Row->Year && Result->tm_mon == Row->Mon &&
       Result->tm_mday == Row->Mday && Result->tm_hour == Row->Hour &&
       Result->tm_min == Row->Min && Result->tm_sec == Row->Sec,
       "lt[%d][%d] \"%s\" %lld: got y=%d mo=%d d=%d h=%d mi=%d s=%d expected y=%d mo=%d d=%d h=%d mi=%d s=%d\n",
       Zone, RowIndex, TzRow->Tz, LtInputs[RowIndex],
       Result->tm_year, Result->tm_mon, Result->tm_mday,
       Result->tm_hour, Result->tm_min, Result->tm_sec,
       Row->Year, Row->Mon, Row->Mday, Row->Hour, Row->Min, Row->Sec);
    ok(Result->tm_wday == Row->Wday && Result->tm_yday == Row->Yday,
       "lt[%d][%d] \"%s\": got wd=%d yd=%d expected wd=%d yd=%d\n",
       Zone, RowIndex, TzRow->Tz, Result->tm_wday, Result->tm_yday, Row->Wday, Row->Yday);
    ok(Result->tm_isdst == Row->Isdst, "lt[%d][%d] \"%s\": isdst=%d expected %d\n",
       Zone, RowIndex, TzRow->Tz, Result->tm_isdst, Row->Isdst);
    ok(ErrorAfter == 0, "lt[%d][%d] \"%s\": errno=%d expected 0\n",
       Zone, RowIndex, TzRow->Tz, ErrorAfter);
}

/* Input civil times matching the probe rows: winter, summer, gap, ambig, fisdst1, fisdst0 */
static void FillMkInput(struct tm *Input, int RowIndex)
{
    memset(Input, 0, sizeof(*Input));
    Input->tm_year = 100;
    Input->tm_isdst = -1;
    switch (RowIndex)
    {
    case 0: Input->tm_mon = 0; Input->tm_mday = 29; break;
    case 1: Input->tm_mon = 6; Input->tm_mday = 2; break;
    case 2: Input->tm_mon = 3; Input->tm_mday = 2; Input->tm_hour = 2; Input->tm_min = 30; break;
    case 3: Input->tm_mon = 9; Input->tm_mday = 29; Input->tm_hour = 1; Input->tm_min = 30; break;
    case 4: Input->tm_mon = 0; Input->tm_mday = 29; Input->tm_hour = 12; Input->tm_isdst = 1; break;
    case 5: Input->tm_mon = 0; Input->tm_mday = 29; Input->tm_hour = 12; Input->tm_isdst = 0; break;
    }
}

static void CheckMk(const TZ_ROW *TzRow, int Zone, int RowIndex, const MK_OUT *Row)
{
    struct tm Input;
    __time64_t Result;
    int ErrorAfter;

    SetTz(TzRow->Tz);
    FillMkInput(&Input, RowIndex);
    errno = 0;
    Result = _mktime64(&Input);
    ErrorAfter = errno;
    ok(Result == Row->Result, "mkz[%d][%d] \"%s\": got %lld expected %lld\n",
       Zone, RowIndex, TzRow->Tz, (long long)Result, (long long)Row->Result);
    ok(ErrorAfter == Row->Errno, "mkz[%d][%d] \"%s\": errno=%d expected %d\n",
       Zone, RowIndex, TzRow->Tz, ErrorAfter, Row->Errno);
    if (Result != -1)
    {
        ok(Input.tm_hour == Row->Hour && Input.tm_isdst == Row->Isdst,
           "mkz[%d][%d] \"%s\": normalized h=%d dst=%d expected h=%d dst=%d\n",
           Zone, RowIndex, TzRow->Tz, Input.tm_hour, Input.tm_isdst, Row->Hour, Row->Isdst);
        if (RowIndex < 4)
        {
            ok(Input.tm_year == Row->Year && Input.tm_mon == Row->Mon && Input.tm_mday == Row->Mday &&
               Input.tm_min == Row->Min && Input.tm_sec == Row->Sec,
               "mkz[%d][%d] \"%s\": normalized y=%d mo=%d d=%d mi=%d s=%d expected y=%d mo=%d d=%d mi=%d s=%d\n",
               Zone, RowIndex, TzRow->Tz, Input.tm_year, Input.tm_mon, Input.tm_mday,
               Input.tm_min, Input.tm_sec, Row->Year, Row->Mon, Row->Mday, Row->Min, Row->Sec);
        }
    }
}

/* ---- 32-bit TZ-controlled conversion pinning (Windows 11 measured, x104) ---- */

typedef struct
{
    int IsNull;
    int Errno;
    int Year, Mon, Mday, Hour, Min, Sec, Wday, Yday, Isdst;
} LT32_ROW;

/* Inputs in probe order. They are applied through the same (__time32_t) truncation
   the probe used, so the last two intentionally exercise negative-after-cast inputs. */
static const long long Lt32Inputs[9] =
{
    0LL, 951782400LL, 962409600LL, 2147483647LL, 2147483600LL, 2147478647LL,
    2147452247LL, 2147480047LL, 2147487246LL
};

static const char *const Tz32Zones[4] = { "UTC0", "PST8PDT", "CET-1CEST", "EST5" };

static const LT32_ROW Lt32Rows[4][9] =
{
    /* UTC0 */
    {
        { 0, 0, 70, 0, 1, 0, 0, 0, 4, 0, 0 },
        { 0, 0, 100, 1, 29, 0, 0, 0, 2, 59, 0 },
        { 0, 0, 100, 6, 1, 0, 0, 0, 6, 182, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, 138, 0, 18, 18, 30, 47, 1, 17, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    },
    /* PST8PDT */
    {
        { 0, 0, 69, 11, 31, 16, 0, 0, 3, 364, 0 },
        { 0, 0, 100, 1, 28, 16, 0, 0, 1, 58, 0 },
        { 0, 0, 100, 5, 30, 17, 0, 0, 5, 181, 1 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, 138, 0, 18, 10, 30, 47, 1, 17, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    },
    /* CET-1CEST */
    {
        { 0, 0, 70, 0, 1, 1, 0, 0, 4, 0, 0 },
        { 0, 0, 100, 1, 29, 1, 0, 0, 2, 59, 0 },
        { 0, 0, 100, 6, 1, 2, 0, 0, 6, 182, 1 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, 138, 0, 18, 19, 30, 47, 1, 17, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    },
    /* EST5 */
    {
        { 0, 0, 69, 11, 31, 19, 0, 0, 3, 364, 0 },
        { 0, 0, 100, 1, 28, 19, 0, 0, 1, 58, 0 },
        { 0, 0, 100, 5, 30, 19, 0, 0, 5, 181, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, 138, 0, 18, 13, 30, 47, 1, 17, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1, 22, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    },
};

typedef struct
{
    long Result;
    int Errno;
    int Ndst;   /* tm_isdst after the call (-1 means untouched/failed) */
    int Nhour;  /* tm_hour after the call */
} MK32_ROW;

/* Boundary rows: 2038-01-19 03:14:07/03:14:08/03:15:00 local, isdst=-1.
   All zones measured -1/EINVAL with the struct untouched. */
static const MK32_ROW Mk32BoundaryRows[3] =
{
    { -1, 22, -1, 3 },
    { -1, 22, -1, 3 },
    { -1, 22, -1, 3 },
};

/* near: 2038-01-18 19:14:07 local isdst=-1; winter: 2000-01-29 00:00 isdst=-1;
   summer: 2000-07-02 00:00 isdst=-1. Row order: near, winter, summer. */
static const MK32_ROW Mk32Rows[4][3] =
{
    /* UTC0 */
    {
        { 2147454847L, 0, 0, 19 },
        { 949104000L, 0, 0, 0 },
        { 962496000L, 0, 0, 0 },
    },
    /* PST8PDT */
    {
        { -1L, 22, -1, 19 },
        { 949132800L, 0, 0, 0 },
        { 962521200L, 0, 1, 0 },
    },
    /* CET-1CEST */
    {
        { 2147451247L, 0, 0, 19 },
        { 949100400L, 0, 0, 0 },
        { 962488800L, 0, 1, 0 },
    },
    /* EST5 */
    {
        { -1L, 22, -1, 19 },
        { 949122000L, 0, 0, 0 },
        { 962514000L, 0, 0, 0 },
    },
};

static void CheckLt32(int Zone, int RowIndex, const LT32_ROW *Row)
{
    __time32_t Value = (__time32_t)Lt32Inputs[RowIndex];
    struct tm *Result;
    int ErrorAfter;

    SetTz(Tz32Zones[Zone]);
    errno = 0;
    Result = _localtime32(&Value);
    ErrorAfter = errno;
    if (Row->IsNull)
    {
        ok(Result == NULL, "lt32[%d][%d]: expected NULL, got non-NULL\n", Zone, RowIndex);
        ok(ErrorAfter == Row->Errno, "lt32[%d][%d]: errno=%d expected %d\n",
           Zone, RowIndex, ErrorAfter, Row->Errno);
        return;
    }
    if (Result == NULL)
    {
        ok(0, "lt32[%d][%d]: unexpected NULL errno=%d\n", Zone, RowIndex, ErrorAfter);
        return;
    }
    ok(Result->tm_year == Row->Year && Result->tm_mon == Row->Mon &&
       Result->tm_mday == Row->Mday && Result->tm_hour == Row->Hour &&
       Result->tm_min == Row->Min && Result->tm_sec == Row->Sec &&
       Result->tm_wday == Row->Wday && Result->tm_yday == Row->Yday &&
       Result->tm_isdst == Row->Isdst,
       "lt32[%d][%d]: got y=%d mo=%d d=%d h=%d mi=%d s=%d wd=%d yd=%d dst=%d expected y=%d mo=%d d=%d h=%d mi=%d s=%d wd=%d yd=%d dst=%d\n",
       Zone, RowIndex,
       Result->tm_year, Result->tm_mon, Result->tm_mday, Result->tm_hour,
       Result->tm_min, Result->tm_sec, Result->tm_wday, Result->tm_yday, Result->tm_isdst,
       Row->Year, Row->Mon, Row->Mday, Row->Hour, Row->Min, Row->Sec, Row->Wday, Row->Yday, Row->Isdst);
    ok(ErrorAfter == Row->Errno, "lt32[%d][%d]: errno=%d expected %d\n",
       Zone, RowIndex, ErrorAfter, Row->Errno);
}

/* Input civil times for the mk32 rows: near, winter, summer */
static void FillMk32Input(struct tm *Input, int RowIndex)
{
    memset(Input, 0, sizeof(*Input));
    Input->tm_isdst = -1;
    switch (RowIndex)
    {
    case 0: Input->tm_year = 138; Input->tm_mon = 0; Input->tm_mday = 18;
            Input->tm_hour = 19; Input->tm_min = 14; Input->tm_sec = 7; break;
    case 1: Input->tm_year = 100; Input->tm_mon = 0; Input->tm_mday = 29; break;
    case 2: Input->tm_year = 100; Input->tm_mon = 6; Input->tm_mday = 2; break;
    }
}

static void CheckMk32(int Zone, int RowIndex, const MK32_ROW *Row)
{
    struct tm Input;
    __time32_t Result;
    int ErrorAfter;

    SetTz(Tz32Zones[Zone]);
    FillMk32Input(&Input, RowIndex);
    errno = 0;
    Result = _mktime32(&Input);
    ErrorAfter = errno;
    ok(Result == (__time32_t)Row->Result, "mk32[%d][%d]: got %ld expected %ld\n",
       Zone, RowIndex, (long)Result, Row->Result);
    ok(ErrorAfter == Row->Errno, "mk32[%d][%d]: errno=%d expected %d\n",
       Zone, RowIndex, ErrorAfter, Row->Errno);
    ok(Input.tm_isdst == Row->Ndst, "mk32[%d][%d]: normalized dst=%d expected %d\n",
       Zone, RowIndex, Input.tm_isdst, Row->Ndst);
    ok(Input.tm_hour == Row->Nhour, "mk32[%d][%d]: normalized h=%d expected %d\n",
       Zone, RowIndex, Input.tm_hour, Row->Nhour);
}

static void CheckMk32Boundary(int RowIndex)
{
    const MK32_ROW *Row = &Mk32BoundaryRows[RowIndex];
    struct tm Input;
    __time32_t Result;
    int ErrorAfter;
    size_t z;

    /* Same boundary civil times in every zone: 03:14:07, 03:14:08, 03:15:00 */
    for (z = 0; z < sizeof(Tz32Zones) / sizeof(Tz32Zones[0]); z++)
    {
        SetTz(Tz32Zones[z]);
        memset(&Input, 0, sizeof(Input));
        Input.tm_year = 138;
        Input.tm_mon = 0;
        Input.tm_mday = 19;
        Input.tm_hour = 3;
        Input.tm_min = 14 + (RowIndex == 2 ? 1 : 0);
        Input.tm_sec = RowIndex == 0 ? 7 : (RowIndex == 1 ? 8 : 0);
        Input.tm_isdst = -1;
        errno = 0;
        Result = _mktime32(&Input);
        ErrorAfter = errno;
        ok(Result == (__time32_t)Row->Result, "mk32b[%d][%d]: got %ld expected %ld\n",
           RowIndex, (int)z, (long)Result, Row->Result);
        ok(ErrorAfter == Row->Errno, "mk32b[%d][%d]: errno=%d expected %d\n",
           RowIndex, (int)z, ErrorAfter, Row->Errno);
        ok(Input.tm_isdst == Row->Ndst && Input.tm_hour == Row->Nhour &&
           Input.tm_min == (14 + (RowIndex == 2 ? 1 : 0)),
           "mk32b[%d][%d]: struct not left untouched: h=%d mi=%d dst=%d\n",
           RowIndex, (int)z, Input.tm_hour, Input.tm_min, Input.tm_isdst);
    }
}


START_TEST(timeconv)
{
    size_t i;

    for (i = 0; i < sizeof(Gm64Rows) / sizeof(Gm64Rows[0]); i++)
        CheckGm64(&Gm64Rows[i], (int)i);
    for (i = 0; i < sizeof(Gm32Rows) / sizeof(Gm32Rows[0]); i++)
        CheckGm32(&Gm32Rows[i], (int)i);

    for (i = 0; i < sizeof(MkRows) / sizeof(MkRows[0]); i++)
    {
        struct tm Input;
        __time64_t Result;
        int ErrorAfter;
        memset(&Input, 0, sizeof(Input));
        Input.tm_year = MkRows[i].Year;
        Input.tm_mon = MkRows[i].Mon;
        Input.tm_mday = MkRows[i].Mday;
        Input.tm_hour = MkRows[i].Hour;
        Input.tm_min = MkRows[i].Min;
        Input.tm_sec = MkRows[i].Sec;
        errno = 0;
        Result = _mkgmtime64(&Input);
        ErrorAfter = errno;
        ok(Result == MkRows[i].Expected, "mk64[%d] y=%d mo=%d: got %lld expected %lld\n",
           (int)i, MkRows[i].Year, MkRows[i].Mon, (long long)Result, MkRows[i].Expected);
        ok(ErrorAfter == MkRows[i].ExpectedErrno, "mk64[%d]: errno=%d expected %d\n",
           (int)i, ErrorAfter, MkRows[i].ExpectedErrno);
    }

    ok(difftime((time_t)100, (time_t)40) == 60.0, "difftime basic\n");
    ok(difftime((time_t)0, (time_t)2147483647) == -2147483647.0, "difftime negative\n");
    ok(difftime((time_t)1, (time_t)0) == 1.0, "difftime unit\n");

    for (i = 0; i < sizeof(TzRows) / sizeof(TzRows[0]); i++)
    {
        size_t k;
        CheckTzGlobals(&TzRows[i], (int)i);
        for (k = 0; k < 12; k++)
            CheckLt(&TzRows[i], (int)i, (int)k, &LtRows[i][k]);
        for (k = 0; k < 6; k++)
            CheckMk(&TzRows[i], (int)i, (int)k, &MkOutRows[i][k]);
    }

    for (i = 0; i < sizeof(Tz32Zones) / sizeof(Tz32Zones[0]); i++)
    {
        size_t k;
        for (k = 0; k < 9; k++)
            CheckLt32((int)i, (int)k, &Lt32Rows[i][k]);
        for (k = 0; k < 3; k++)
            CheckMk32((int)i, (int)k, &Mk32Rows[i][k]);
    }
    for (i = 0; i < 3; i++)
        CheckMk32Boundary((int)i);
}
