/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the time conversion results of Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <errno.h>
#include <stdint.h>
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
}
