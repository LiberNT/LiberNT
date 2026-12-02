/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for CRT time conversion edge behavior
 * COPYRIGHT:   Copyright 2026 Devin <158243242+devin-ai-integration[bot]@users.noreply.github.com>
 */

#include <apitest.h>
#include <time.h>
#include <string.h>

typedef struct tm *(CDECL *PFN_GMTIME32)(const __time32_t *);
typedef int (CDECL *PFN_GMTIME32_S)(struct tm *, const __time32_t *);
typedef struct tm *(CDECL *PFN_GMTIME64)(const __time64_t *);
typedef int (CDECL *PFN_GMTIME64_S)(struct tm *, const __time64_t *);
typedef struct tm *(CDECL *PFN_LOCALTIME32)(const __time32_t *);
typedef int (CDECL *PFN_LOCALTIME32_S)(struct tm *, const __time32_t *);
typedef struct tm *(CDECL *PFN_LOCALTIME64)(const __time64_t *);
typedef int (CDECL *PFN_LOCALTIME64_S)(struct tm *, const __time64_t *);
typedef __time32_t (CDECL *PFN_MKGMTIME32)(struct tm *);
typedef __time64_t (CDECL *PFN_MKGMTIME64)(struct tm *);
typedef __time32_t (CDECL *PFN_MKTIME32)(struct tm *);
typedef __time64_t (CDECL *PFN_MKTIME64)(struct tm *);
typedef double (CDECL *PFN_DIFFTIME32)(__time32_t, __time32_t);
typedef double (CDECL *PFN_DIFFTIME64)(__time64_t, __time64_t);
typedef int (CDECL *PFN_PUTENV)(const char *);
typedef void (CDECL *PFN_TZSET)(void);

static PFN_GMTIME32 pfn_gmtime32;
static PFN_GMTIME32_S pfn_gmtime32_s;
static PFN_GMTIME64 pfn_gmtime64;
static PFN_GMTIME64_S pfn_gmtime64_s;
static PFN_LOCALTIME32 pfn_localtime32;
static PFN_LOCALTIME32_S pfn_localtime32_s;
static PFN_LOCALTIME64 pfn_localtime64;
static PFN_LOCALTIME64_S pfn_localtime64_s;
static PFN_MKGMTIME32 pfn_mkgmtime32;
static PFN_MKGMTIME64 pfn_mkgmtime64;
static PFN_MKTIME32 pfn_mktime32;
static PFN_MKTIME64 pfn_mktime64;
static PFN_DIFFTIME32 pfn_difftime32;
static PFN_DIFFTIME64 pfn_difftime64;
static PFN_PUTENV pfn_putenv;
static PFN_TZSET pfn_tzset;

static void init_tm(struct tm *tm, int year, int mon, int mday, int hour, int min, int sec, int isdst)
{
    memset(tm, 0x55, sizeof(*tm));
    tm->tm_year = year;
    tm->tm_mon = mon;
    tm->tm_mday = mday;
    tm->tm_hour = hour;
    tm->tm_min = min;
    tm->tm_sec = sec;
    tm->tm_isdst = isdst;
}

static void invalid_tm(struct tm *tm)
{
    memset(tm, 0x55, sizeof(*tm));
}

static void check_tm(const char *name, const struct tm *tm,
                     int sec, int min, int hour, int mday, int mon, int year,
                     int wday, int yday, int isdst)
{
    ok(tm->tm_sec == sec && tm->tm_min == min && tm->tm_hour == hour &&
       tm->tm_mday == mday && tm->tm_mon == mon && tm->tm_year == year &&
       tm->tm_wday == wday && tm->tm_yday == yday && tm->tm_isdst == isdst,
       "%s tm=(%d,%d,%d,%d,%d,%d,%d,%d,%d), expected (%d,%d,%d,%d,%d,%d,%d,%d,%d)\n",
       name, tm->tm_sec, tm->tm_min, tm->tm_hour, tm->tm_mday, tm->tm_mon,
       tm->tm_year, tm->tm_wday, tm->tm_yday, tm->tm_isdst,
       sec, min, hour, mday, mon, year, wday, yday, isdst);
}

static void check_invalid_tm(const char *name, const struct tm *tm)
{
    ok(tm->tm_sec == -1 && tm->tm_min == -1 && tm->tm_hour == -1 &&
       tm->tm_mday == -1 && tm->tm_mon == -1 && tm->tm_year == -1 &&
       tm->tm_wday == -1 && tm->tm_yday == -1 && tm->tm_isdst == -1,
       "%s invalid tm=(%d,%d,%d,%d,%d,%d,%d,%d,%d)\n",
       name, tm->tm_sec, tm->tm_min, tm->tm_hour, tm->tm_mday, tm->tm_mon,
       tm->tm_year, tm->tm_wday, tm->tm_yday, tm->tm_isdst);
}

static void test_gmtime64_s(const char *name, __time64_t value, int expected_ret, int expected_errno,
                            int sec, int min, int hour, int mday, int mon, int year,
                            int wday, int yday)
{
    struct tm tm;
    int ret, error;

    invalid_tm(&tm);
    *_errno() = 0;
    ret = pfn_gmtime64_s(&tm, &value);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    if (expected_ret == 0)
        check_tm(name, &tm, sec, min, hour, mday, mon, year, wday, yday, 0);
    else
        check_invalid_tm(name, &tm);
}

static void test_gmtime32_s(const char *name, __time32_t value, int expected_ret, int expected_errno,
                            int sec, int min, int hour, int mday, int mon, int year,
                            int wday, int yday)
{
    struct tm tm;
    int ret, error;

    invalid_tm(&tm);
    *_errno() = 0;
    ret = pfn_gmtime32_s(&tm, &value);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    if (expected_ret == 0)
        check_tm(name, &tm, sec, min, hour, mday, mon, year, wday, yday, 0);
    else
        check_invalid_tm(name, &tm);
}

static void test_localtime64_s(const char *name, __time64_t value, int expected_ret, int expected_errno,
                               int sec, int min, int hour, int mday, int mon, int year,
                               int wday, int yday, int isdst)
{
    struct tm tm;
    int ret, error;

    invalid_tm(&tm);
    *_errno() = 0;
    ret = pfn_localtime64_s(&tm, &value);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    if (expected_ret == 0)
        check_tm(name, &tm, sec, min, hour, mday, mon, year, wday, yday, isdst);
    else
        check_invalid_tm(name, &tm);
}

static void test_localtime32_s(const char *name, __time32_t value, int expected_ret, int expected_errno,
                               int sec, int min, int hour, int mday, int mon, int year,
                               int wday, int yday, int isdst)
{
    struct tm tm;
    int ret, error;

    invalid_tm(&tm);
    *_errno() = 0;
    ret = pfn_localtime32_s(&tm, &value);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%d expected=%d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    if (expected_ret == 0)
        check_tm(name, &tm, sec, min, hour, mday, mon, year, wday, yday, isdst);
    else
        check_invalid_tm(name, &tm);
}

static void test_mkgmtime64(const char *name, int year, int mon, int mday, int hour, int min, int sec,
                            __time64_t expected_ret, int expected_errno,
                            int out_sec, int out_min, int out_hour, int out_mday, int out_mon, int out_year,
                            int out_wday, int out_yday)
{
    struct tm tm;
    __time64_t ret;
    int error;

    init_tm(&tm, year, mon, mday, hour, min, sec, 123);
    *_errno() = 0;
    ret = pfn_mkgmtime64(&tm);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%I64d expected=%I64d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    if (expected_ret != -1 || expected_errno == 0)
        check_tm(name, &tm, out_sec, out_min, out_hour, out_mday, out_mon, out_year, out_wday, out_yday, 0);
}

static void test_mktime64(const char *name, int year, int mon, int mday, int hour, int min, int sec,
                          __time64_t expected_ret, int expected_errno,
                          int out_sec, int out_min, int out_hour, int out_mday, int out_mon, int out_year,
                          int out_wday, int out_yday, int out_isdst)
{
    struct tm tm;
    __time64_t ret;
    int error;

    init_tm(&tm, year, mon, mday, hour, min, sec, -1);
    *_errno() = 0;
    ret = pfn_mktime64(&tm);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%I64d expected=%I64d\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
    if (expected_ret != -1 || expected_errno == 0)
        check_tm(name, &tm, out_sec, out_min, out_hour, out_mday, out_mon, out_year, out_wday, out_yday, out_isdst);
}

static void test_mkgmtime32(const char *name, int year, int mon, int mday, int hour, int min, int sec,
                            __time32_t expected_ret, int expected_errno)
{
    struct tm tm;
    __time32_t ret;
    int error;

    init_tm(&tm, year, mon, mday, hour, min, sec, 0);
    *_errno() = 0;
    ret = pfn_mkgmtime32(&tm);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%ld expected=%ld\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
}

static void test_mktime32(const char *name, int year, int mon, int mday, int hour, int min, int sec,
                          __time32_t expected_ret, int expected_errno)
{
    struct tm tm;
    __time32_t ret;
    int error;

    init_tm(&tm, year, mon, mday, hour, min, sec, -1);
    *_errno() = 0;
    ret = pfn_mktime32(&tm);
    error = *_errno();
    ok(ret == expected_ret, "%s ret=%ld expected=%ld\n", name, ret, expected_ret);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
}

static void test_difftime(const char *name, int use64, __time64_t left, __time64_t right, double expected, int expected_errno)
{
    double ret;
    int error;

    *_errno() = 0;
    if (use64)
        ret = pfn_difftime64(left, right);
    else
        ret = pfn_difftime32((__time32_t)left, (__time32_t)right);
    error = *_errno();
    ok(ret == expected, "%s ret=%f expected=%f\n", name, ret, expected);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
}

START_TEST(time_conversion)
{
    HMODULE module = LoadLibraryA(TEST_DLL_NAME);
    __time64_t value64;
    __time32_t value32;
    struct tm *tm;

    pfn_gmtime32 = (PFN_GMTIME32)GetProcAddress(module, "_gmtime32");
    pfn_gmtime32_s = (PFN_GMTIME32_S)GetProcAddress(module, "_gmtime32_s");
    pfn_gmtime64 = (PFN_GMTIME64)GetProcAddress(module, "_gmtime64");
    pfn_gmtime64_s = (PFN_GMTIME64_S)GetProcAddress(module, "_gmtime64_s");
    pfn_localtime32 = (PFN_LOCALTIME32)GetProcAddress(module, "_localtime32");
    pfn_localtime32_s = (PFN_LOCALTIME32_S)GetProcAddress(module, "_localtime32_s");
    pfn_localtime64 = (PFN_LOCALTIME64)GetProcAddress(module, "_localtime64");
    pfn_localtime64_s = (PFN_LOCALTIME64_S)GetProcAddress(module, "_localtime64_s");
    pfn_mkgmtime32 = (PFN_MKGMTIME32)GetProcAddress(module, "_mkgmtime32");
    pfn_mkgmtime64 = (PFN_MKGMTIME64)GetProcAddress(module, "_mkgmtime64");
    pfn_mktime32 = (PFN_MKTIME32)GetProcAddress(module, "_mktime32");
    pfn_mktime64 = (PFN_MKTIME64)GetProcAddress(module, "_mktime64");
    pfn_difftime32 = (PFN_DIFFTIME32)GetProcAddress(module, "_difftime32");
    pfn_difftime64 = (PFN_DIFFTIME64)GetProcAddress(module, "_difftime64");
    pfn_putenv = (PFN_PUTENV)GetProcAddress(module, "_putenv");
    pfn_tzset = (PFN_TZSET)GetProcAddress(module, "_tzset");
    ok(pfn_gmtime32 && pfn_gmtime32_s && pfn_gmtime64 && pfn_gmtime64_s &&
       pfn_localtime32 && pfn_localtime32_s && pfn_localtime64 && pfn_localtime64_s &&
       pfn_mkgmtime32 && pfn_mkgmtime64 && pfn_mktime32 && pfn_mktime64 &&
       pfn_difftime32 && pfn_difftime64 && pfn_putenv && pfn_tzset,
       "exports missing\n");
    if (!pfn_gmtime32 || !pfn_gmtime32_s || !pfn_gmtime64 || !pfn_gmtime64_s ||
        !pfn_localtime32 || !pfn_localtime32_s || !pfn_localtime64 || !pfn_localtime64_s ||
        !pfn_mkgmtime32 || !pfn_mkgmtime64 || !pfn_mktime32 || !pfn_mktime64 ||
        !pfn_difftime32 || !pfn_difftime64 || !pfn_putenv || !pfn_tzset)
        return;

    pfn_putenv("TZ=UTC0");
    pfn_tzset();

    test_gmtime64_s("gm64s-zero", 0, 0, 0, 0, 0, 0, 1, 0, 70, 4, 0);
    test_gmtime64_s("gm64s-2020", 1600000000, 0, 0, 40, 26, 12, 13, 8, 120, 0, 256);
    test_gmtime64_s("gm64s-end3000", 32535215999LL, 0, 0, 59, 59, 23, 31, 11, 1100, 3, 364);
    test_gmtime64_s("gm64s-maxconst", 32535244799LL, 0, 0, 59, 59, 7, 1, 0, 1101, 4, 0);
    test_gmtime64_s("gm64s-maxlocal", 32535291599LL, 0, 0, 59, 59, 20, 1, 0, 1101, 4, 0);
    test_gmtime64_s("gm64s-above-maxlocal", 32535291600LL, EINVAL, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0);
    test_gmtime64_s("gm64s-negative", -1, 0, 0, 59, 59, 23, 31, 11, 69, 4, 364);
    test_gmtime64_s("gm64s-minlocal", -43200, 0, 0, 0, 0, 12, 31, 11, 69, 4, 364);
    test_gmtime64_s("gm64s-below-minlocal", -43201, EINVAL, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0);

    value64 = 1600000000;
    *_errno() = 0;
    tm = pfn_gmtime64(&value64);
    ok(tm != NULL, "gm64-2020 null\n");
    ok(*_errno() == 0, "gm64-2020 errno=%d\n", *_errno());
    if (tm)
        check_tm("gm64-2020", tm, 40, 26, 12, 13, 8, 120, 0, 256, 0);
    value64 = -1;
    *_errno() = 0;
    tm = pfn_gmtime64(&value64);
    ok(tm != NULL, "gm64-negative null\n");
    ok(*_errno() == 0, "gm64-negative errno=%d\n", *_errno());
    if (tm)
        check_tm("gm64-negative", tm, 59, 59, 23, 31, 11, 69, 4, 364, 0);

    test_gmtime32_s("gm32s-zero", 0, 0, 0, 0, 0, 0, 1, 0, 70, 4, 0);
    test_gmtime32_s("gm32s-max", 2147483647, 0, 0, 7, 14, 3, 19, 0, 138, 2, 18);
    test_gmtime32_s("gm32s-negative", -1, 0, 0, -1, 0, 0, 1, 0, 70, 4, 0);
    test_gmtime32_s("gm32s-negative-minute", -60, 0, 0, 0, -1, 0, 1, 0, 70, 4, 0);
    test_gmtime32_s("gm32s-negative-hour", -3601, 0, 0, -1, 0, -1, 1, 0, 70, 4, 0);
    test_gmtime32_s("gm32s-minlocal", -43200, 0, 0, 0, 0, -12, 1, 0, 70, 4, 0);
    test_gmtime32_s("gm32s-below-minlocal", -43201, EINVAL, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0);

    value32 = 2147483647;
    *_errno() = 0;
    tm = pfn_gmtime32(&value32);
    ok(tm != NULL, "gm32-max null\n");
    ok(*_errno() == 0, "gm32-max errno=%d\n", *_errno());
    if (tm)
        check_tm("gm32-max", tm, 7, 14, 3, 19, 0, 138, 2, 18, 0);
    value32 = -1;
    *_errno() = 0;
    tm = pfn_gmtime32(&value32);
    ok(tm != NULL, "gm32-negative null\n");
    ok(*_errno() == 0, "gm32-negative errno=%d\n", *_errno());
    if (tm)
        check_tm("gm32-negative", tm, -1, 0, 0, 1, 0, 70, 4, 0, 0);

    test_localtime64_s("lt64s-zero", 0, 0, 0, 0, 0, 0, 1, 0, 70, 4, 0, 0);
    test_localtime64_s("lt64s-2020", 1600000000, 0, 0, 40, 26, 12, 13, 8, 120, 0, 256, 0);
    test_localtime64_s("lt64s-negative", -1, EINVAL, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    test_localtime32_s("lt32s-max", 2147483647, 0, 0, 7, 14, 3, 19, 0, 138, 2, 18, 0);

    value64 = 1600000000;
    *_errno() = 0;
    tm = pfn_localtime64(&value64);
    ok(tm != NULL, "lt64-2020 null\n");
    ok(*_errno() == 0, "lt64-2020 errno=%d\n", *_errno());
    if (tm)
        check_tm("lt64-2020", tm, 40, 26, 12, 13, 8, 120, 0, 256, 0);

    test_mkgmtime64("mkg64-epoch", 70, 0, 1, 0, 0, 0,
                    0, 0, 0, 0, 0, 1, 0, 70, 4, 0);
    test_mkgmtime64("mkg64-2020", 120, 8, 13, 12, 26, 40,
                    1600000000, 0, 40, 26, 12, 13, 8, 120, 0, 256);
    test_mkgmtime64("mkg64-jan32", 120, 0, 32, 0, 0, 0,
                    1580515200, 0, 0, 0, 0, 1, 1, 120, 6, 31);
    test_mkgmtime64("mkg64-mon13", 120, 13, 1, 0, 0, 0,
                    1612137600, 0, 0, 0, 0, 1, 1, 121, 1, 31);
    test_mkgmtime64("mkg64-monneg", 120, -1, 1, 0, 0, 0,
                    1575158400, 0, 0, 0, 0, 1, 11, 119, 0, 334);
    test_mkgmtime64("mkg64-dayzero", 120, 0, 0, 0, 0, 0,
                    1577750400, 0, 0, 0, 0, 31, 11, 119, 2, 364);
    test_mkgmtime64("mkg64-feb29-nonleap", 121, 1, 29, 0, 0, 0,
                    1614556800, 0, 0, 0, 0, 1, 2, 121, 1, 59);
    test_mkgmtime64("mkg64-end3000", 1100, 11, 31, 23, 59, 59,
                    32535215999LL, 0, 59, 59, 23, 31, 11, 1100, 3, 364);
    test_mkgmtime64("mkg64-after3000", 1100, 11, 32, 0, 0, 0,
                    32535216000LL, 0, 0, 0, 0, 1, 0, 1101, 4, 0);
    test_mkgmtime64("mkg64-preepoch", 69, 11, 31, 23, 59, 59,
                    -1, 0, 59, 59, 23, 31, 11, 69, 4, 364);
    test_mkgmtime64("mkg64-minlocal", 69, 11, 31, 12, 0, 0,
                    -43200, 0, 0, 0, 12, 31, 11, 69, 4, 364);
    test_mkgmtime64("mkg64-below-minlocal", 69, 11, 31, 11, 59, 59,
                    -1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0);
    test_mkgmtime64("mkg64-year69", 69, 0, 1, 0, 0, 0,
                    -1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0);
    test_mkgmtime64("mkg64-jan0-1970", 70, 0, 0, 0, 0, 0,
                    -1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0);

    test_mkgmtime32("mkg32-max", 138, 0, 19, 3, 14, 7, 2147483647, 0);
    test_mkgmtime32("mkg32-overflow", 138, 0, 19, 3, 14, 8, -1, EINVAL);
    test_mkgmtime32("mkg32-preepoch", 69, 11, 31, 23, 59, 59, -1, 0);

    test_mktime64("mk64-epoch", 70, 0, 1, 0, 0, 0,
                  0, 0, 0, 0, 0, 1, 0, 70, 4, 0, 0);
    test_mktime64("mk64-2020", 120, 8, 13, 12, 26, 40,
                  1600000000, 0, 40, 26, 12, 13, 8, 120, 0, 256, 0);
    test_mktime64("mk64-preepoch", 69, 11, 31, 23, 59, 59,
                  -1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    test_mktime64("mk64-minlocal", 69, 11, 31, 12, 0, 0,
                  -1, EINVAL, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    test_mktime32("mk32-max", 138, 0, 19, 3, 14, 7, 2147483647, 0);
    test_mktime32("mk32-overflow", 138, 0, 19, 3, 14, 8, -1, EINVAL);
    test_mktime32("mk32-preepoch", 69, 11, 31, 23, 59, 59, -1, EINVAL);

    test_difftime("diff64-positive", 1, 1600000000, 0, 1600000000.0, 0);
    test_difftime("diff64-negative", 1, 0, 1600000000, -1600000000.0, 0);
    test_difftime("diff64-negative-input", 1, -1, 0, 0.0, EINVAL);
    test_difftime("diff64-large", 1, 32535244799LL, 1, 32535244798.0, 0);
    test_difftime("diff32-positive", 0, 1600000000, 0, 1600000000.0, 0);
    test_difftime("diff32-zero-left", 0, 0, 1600000000, -1600000000.0, 0);
    test_difftime("diff32-negative", 0, -1, 2147483647, 0.0, EINVAL);
    test_difftime("diff32-negative-left", 0, -1, 0, 0.0, EINVAL);
    test_difftime("diff32-negative-right", 0, 0, -1, 0.0, EINVAL);
    test_difftime("diff32-both-negative", 0, -1, -2, 0.0, EINVAL);
}
