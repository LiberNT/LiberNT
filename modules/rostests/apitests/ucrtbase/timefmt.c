/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the time formatting results of Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

typedef struct { int Year, Mon, Mday, Hour, Min, Sec, Wday, Yday; int Null; int Errno; int Iph; const char *Result; } AS_ROW;
typedef struct { long long Input; const char *Tz; int Null; int Errno; int Iph; const char *Result; } CT_ROW;
typedef struct { const char *Fmt; int Year, Mon, Mday, Hour, Min, Sec, Wday, Yday, Isdst; int Ret; const char *Result; int Errno; int Iph; } SF_ROW;

static int g_IphCount;

static void __cdecl PinIph(const wchar_t *Expression, const wchar_t *Function,
                           const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression; (void)Function; (void)File; (void)Line; (void)Reserved;
    g_IphCount++;
}

/* Measured on Windows 11 build 26200 x86-64 and WoW64 (identical results).
   The invalid rows invoke the invalid parameter handler exactly Iph times,
   then fail with NULL/0 and EINVAL; without a handler installed the process
   fast-fails (0xC0000409), identically on Windows and the candidate. */

static const AS_ROW AsRows[] =
{
    /* basic */ { 100, 0, 29, 14, 30, 45, 6, 28, 0, 0, 0, "Sat Jan 29 14:30:45 2000\n" },
    /* epoch */ { 70, 0, 1, 0, 0, 0, 4, 0, 0, 0, 0, "Thu Jan  1 00:00:00 1970\n" },
    /* wd0 */ { 100, 0, 29, 14, 30, 45, 0, 0, 0, 0, 0, "Sun Jan 29 14:30:45 2000\n" },
    /* y99 */ { 99, 11, 31, 23, 59, 59, 5, 364, 0, 0, 0, "Fri Dec 31 23:59:59 1999\n" },
    /* y1000-wide */ { 1000, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, "Sun Jan  1 00:00:00 2900\n" },
    /* fields-overflow */ { 100, 0, 29, 25, 61, 61, 6, 28, 1, 22, 1, NULL },
    /* wd7-invalid */ { 100, 0, 29, 14, 30, 45, 7, 28, 1, 22, 1, NULL },
    /* wdneg */ { 100, 0, 29, 14, 30, 45, -1, 28, 1, 22, 1, NULL },
    /* monneg */ { 100, -1, 29, 14, 30, 45, 6, 28, 1, 22, 1, NULL },
    /* mon12-invalid */ { 100, 12, 29, 14, 30, 45, 6, 28, 1, 22, 1, NULL },
    /* yneg */ { -1, 0, 1, 0, 0, 0, 0, 0, 1, 22, 1, NULL },
};


static const CT_ROW CtRows[] =
{
    /* epoch */ { 0LL, "UTC0", 0, 0, 0, "Thu Jan  1 00:00:00 1970\n" },
    /* winter-pst */ { 951782400LL, "PST8PDT", 0, 0, 0, "Mon Feb 28 16:00:00 2000\n" },
    /* summer-pst */ { 962409600LL, "PST8PDT", 0, 0, 0, "Fri Jun 30 17:00:00 2000\n" },
    /* winter-utc */ { 951782400LL, "UTC0", 0, 0, 0, "Tue Feb 29 00:00:00 2000\n" },
    /* neg1-utc */ { -1LL, "UTC0", 1, 22, 0, NULL },
    /* neg1-pst */ { -1LL, "PST8PDT", 1, 22, 0, NULL },
    /* max32-utc */ { 2147483647LL, "UTC0", 0, 0, 0, "Tue Jan 19 03:14:07 2038\n" },
    /* y3000-utc */ { 32503680000LL, "UTC0", 0, 0, 0, "Wed Jan  1 00:00:00 3000\n" },
};


static const SF_ROW SfRows[] =
{
    /* basic */ { "%Y-%m-%d", 100, 0, 29, 14, 30, 45, 6, 28, 0, 10, "2000-01-29", 0, 0 },
    /* hms */ { "%H:%M:%S", 100, 0, 29, 14, 30, 45, 6, 28, 0, 8, "14:30:45", 0, 0 },
    /* names */ { "%A %B", 100, 0, 29, 14, 30, 45, 6, 28, 0, 16, "Saturday January", 0, 0 },
    /* shortnames */ { "%a %b", 100, 0, 29, 14, 30, 45, 6, 28, 0, 7, "Sat Jan", 0, 0 },
    /* pm */ { "%p", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, "PM", 0, 0 },
    /* am */ { "%p", 100, 0, 29, 9, 30, 45, 6, 28, 0, 2, "AM", 0, 0 },
    /* i12 */ { "%I %M %S", 100, 0, 29, 14, 30, 45, 6, 28, 0, 8, "02 30 45", 0, 0 },
    /* yday */ { "%j", 100, 0, 29, 14, 30, 45, 6, 28, 0, 3, "029", 0, 0 },
    /* weekno */ { "%U %W", 100, 0, 29, 14, 30, 45, 6, 28, 0, 5, "04 04", 0, 0 },
    /* wdaynum */ { "%w", 100, 0, 29, 14, 30, 45, 6, 28, 0, 1, "6", 0, 0 },
    /* yy */ { "%y", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, "00", 0, 0 },
    /* c-locale */ { "%c", 100, 0, 29, 14, 30, 45, 6, 28, 0, 24, "Sat Jan 29 14:30:45 2000", 0, 0 },
    /* x-locale */ { "%x %X", 100, 0, 29, 14, 30, 45, 6, 28, 0, 17, "01/29/00 14:30:45", 0, 0 },
    /* percent */ { "%%", 100, 0, 29, 14, 30, 45, 6, 28, 0, 1, "%", 0, 0 },
    /* z-names */ { "%z %Z", 100, 0, 29, 14, 30, 45, 6, 28, 0, 9, "+0000 UTC", 0, 0 },
    /* e-spc */ { "%e", 100, 0, 5, 14, 30, 45, 4, 4, 0, 2, " 5", 0, 0 },
    /* aliases */ { "%D %F %R %T %r", 100, 0, 29, 14, 30, 45, 6, 28, 0, 46, "01/29/00 2000-01-29 14:30 14:30:45 02:30:45 PM", 0, 0 },
    /* ws */ { "%n %t", 100, 0, 29, 14, 30, 45, 6, 28, 0, 3, "\n \t", 0, 0 },
    /* century */ { "%C", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, "20", 0, 0 },
    /* isowday */ { "%u", 100, 0, 29, 14, 30, 45, 6, 28, 0, 1, "6", 0, 0 },
    /* isoweek */ { "%G %V %g", 100, 0, 29, 14, 30, 45, 6, 28, 0, 10, "2000 04 00", 0, 0 },
    /* invalid-q */ { "%q", 100, 0, 29, 14, 30, 45, 6, 28, 0, 0, "", 22, 1 },
    /* eo-modifiers */ { "%E%O", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, "%O", 0, 0 },
    /* plain */ { "text-no-spec", 100, 0, 29, 14, 30, 45, 6, 28, 0, 12, "text-no-spec", 0, 0 },
    /* empty */ { "", 100, 0, 29, 14, 30, 45, 6, 28, 0, 0, "", 0, 0 },
    /* yneg */ { "%Y", -1, 0, 1, 0, 0, 0, 0, 0, 0, 4, "1899", 0, 0 },
    /* monneg */ { "%m", 100, -1, 29, 14, 30, 45, 6, 28, 0, 0, "", 22, 2 },
    /* wd7-invalid */ { "%A", 100, 0, 29, 14, 30, 45, 7, 28, 0, 0, "", 22, 2 },
    /* sec61 */ { "%Y", 100, 0, 29, 14, 30, 61, 6, 28, 0, 4, "2000", 0, 0 },
};

static char TzEnvBuf[64];

static void SetTz(const char *Tz)
{
    snprintf(TzEnvBuf, sizeof(TzEnvBuf), "TZ=%s", Tz);
    _putenv(TzEnvBuf);
    _tzset();
}

static void CheckAs(const AS_ROW *Row, int Index)
{
    struct tm Input;
    char *Result;
    int ErrorAfter;

    memset(&Input, 0, sizeof(Input));
    Input.tm_year = Row->Year;
    Input.tm_mon = Row->Mon;
    Input.tm_mday = Row->Mday;
    Input.tm_hour = Row->Hour;
    Input.tm_min = Row->Min;
    Input.tm_sec = Row->Sec;
    Input.tm_wday = Row->Wday;
    Input.tm_yday = Row->Yday;
    Input.tm_isdst = 0;
    errno = 0;
    g_IphCount = 0;
    Result = asctime(&Input);
    ErrorAfter = errno;
    if (Row->Null)
    {
        ok(Result == NULL, "as[%d]: expected NULL, got %p\n", Index, (void *)Result);
    }
    else
    {
        ok(Result != NULL, "as[%d]: unexpected NULL errno=%d\n", Index, ErrorAfter);
        if (Result != NULL)
            ok(strcmp(Result, Row->Result) == 0, "as[%d]: got \"%s\" expected \"%s\"\n",
               Index, Result, Row->Result);
    }
    ok(ErrorAfter == Row->Errno, "as[%d]: errno=%d expected %d\n", Index, ErrorAfter, Row->Errno);
    ok(g_IphCount == Row->Iph, "as[%d]: iph=%d expected %d\n", Index, g_IphCount, Row->Iph);
}

static void CheckCt(const CT_ROW *Row, int Index)
{
    __time64_t Value = (__time64_t)Row->Input;
    char *Result;
    int ErrorAfter;

    SetTz(Row->Tz);
    errno = 0;
    g_IphCount = 0;
    Result = _ctime64(&Value);
    ErrorAfter = errno;
    if (Row->Null)
    {
        ok(Result == NULL, "ct[%d]: expected NULL, got %p\n", Index, (void *)Result);
    }
    else
    {
        ok(Result != NULL, "ct[%d]: unexpected NULL errno=%d\n", Index, ErrorAfter);
        if (Result != NULL)
            ok(strcmp(Result, Row->Result) == 0, "ct[%d]: got \"%s\" expected \"%s\"\n",
               Index, Result, Row->Result);
    }
    ok(ErrorAfter == Row->Errno, "ct[%d]: errno=%d expected %d\n", Index, ErrorAfter, Row->Errno);
    ok(g_IphCount == Row->Iph, "ct[%d]: iph=%d expected %d\n", Index, g_IphCount, Row->Iph);
}

static void CheckSf(const SF_ROW *Row, int Index)
{
    struct tm Input;
    char Buffer[256];
    size_t Result;
    int ErrorAfter;

    memset(&Input, 0, sizeof(Input));
    Input.tm_year = Row->Year;
    Input.tm_mon = Row->Mon;
    Input.tm_mday = Row->Mday;
    Input.tm_hour = Row->Hour;
    Input.tm_min = Row->Min;
    Input.tm_sec = Row->Sec;
    Input.tm_wday = Row->Wday;
    Input.tm_yday = Row->Yday;
    Input.tm_isdst = Row->Isdst;
    memset(Buffer, 0, sizeof(Buffer));
    errno = 0;
    g_IphCount = 0;
    Result = strftime(Buffer, sizeof(Buffer), Row->Fmt, &Input);
    ErrorAfter = errno;
    ok(Result == (size_t)Row->Ret, "sf[%d] \"%s\": ret=%d expected %d\n",
       Index, Row->Fmt, (int)Result, Row->Ret);
    ok(strcmp(Buffer, Row->Result) == 0, "sf[%d] \"%s\": got \"%s\" expected \"%s\"\n",
       Index, Row->Fmt, Buffer, Row->Result);
    ok(ErrorAfter == Row->Errno, "sf[%d]: errno=%d expected %d\n", Index, ErrorAfter, Row->Errno);
    ok(g_IphCount == Row->Iph, "sf[%d]: iph=%d expected %d\n", Index, g_IphCount, Row->Iph);
}

/* ---- wcsftime pinning (Windows 11 measured, x107) ---- */

typedef struct
{
    const wchar_t *Fmt;
    int Year, Mon, Mday, Hour, Min, Sec, Wday, Yday, Isdst;
    size_t Ret;
    int Errno;
    int Iph;
    const wchar_t *Out;   /* valid when Ret > 0 */
} WF_ROW;

static const WF_ROW WfRows[] =
{
    { L"%Y-%m-%d", 100, 0, 29, 14, 30, 45, 6, 28, 0, 10, 0, 0, L"2000-01-29" }, /* basic */
    { L"%H:%M:%S", 100, 0, 29, 14, 30, 45, 6, 28, 0, 8, 0, 0, L"14:30:45" }, /* hms */
    { L"%A %B", 100, 0, 29, 14, 30, 45, 6, 28, 0, 16, 0, 0, L"Saturday January" }, /* names */
    { L"%a %b", 100, 0, 29, 14, 30, 45, 6, 28, 0, 7, 0, 0, L"Sat Jan" }, /* shortnames */
    { L"%p", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, 0, 0, L"PM" }, /* pm */
    { L"%p", 100, 0, 29, 9, 30, 45, 6, 28, 0, 2, 0, 0, L"AM" }, /* am */
    { L"%I %M %S", 100, 0, 29, 14, 30, 45, 6, 28, 0, 8, 0, 0, L"02 30 45" }, /* i12 */
    { L"%j", 100, 0, 29, 14, 30, 45, 6, 28, 0, 3, 0, 0, L"029" }, /* yday */
    { L"%U %W", 100, 0, 29, 14, 30, 45, 6, 28, 0, 5, 0, 0, L"04 04" }, /* weekno */
    { L"%w", 100, 0, 29, 14, 30, 45, 6, 28, 0, 1, 0, 0, L"6" }, /* wdaynum */
    { L"%y", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, 0, 0, L"00" }, /* yy */
    { L"%c", 100, 0, 29, 14, 30, 45, 6, 28, 0, 24, 0, 0, L"Sat Jan 29 14:30:45 2000" }, /* c-locale */
    { L"%x %X", 100, 0, 29, 14, 30, 45, 6, 28, 0, 17, 0, 0, L"01/29/00 14:30:45" }, /* x-locale */
    { L"%%", 100, 0, 29, 14, 30, 45, 6, 28, 0, 1, 0, 0, L"%" }, /* percent */
    { L"%z %Z", 100, 0, 29, 14, 30, 45, 6, 28, 0, 9, 0, 0, L"+0000 UTC" }, /* z-names */
    { L"%e", 100, 0, 5, 14, 30, 45, 4, 4, 0, 2, 0, 0, L" 5" }, /* e-spc */
    { L"%D %F %R %T %r", 100, 0, 29, 14, 30, 45, 6, 28, 0, 46, 0, 0, L"01/29/00 2000-01-29 14:30 14:30:45 02:30:45 PM" }, /* aliases */
    { L"%n %t", 100, 0, 29, 14, 30, 45, 6, 28, 0, 3, 0, 0, L"\x000a"" \x0009""" }, /* ws */
    { L"%C", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, 0, 0, L"20" }, /* century */
    { L"%u", 100, 0, 29, 14, 30, 45, 6, 28, 0, 1, 0, 0, L"6" }, /* isowday */
    { L"%G %V %g", 100, 0, 29, 14, 30, 45, 6, 28, 0, 10, 0, 0, L"2000 04 00" }, /* isoweek */
    { L"%q", 100, 0, 29, 14, 30, 45, 6, 28, 0, 0, 22, 1, L"" }, /* invalid-q */
    { L"%E%O", 100, 0, 29, 14, 30, 45, 6, 28, 0, 2, 0, 0, L"%O" }, /* eo-modifiers */
    { L"text-no-spec", 100, 0, 29, 14, 30, 45, 6, 28, 0, 12, 0, 0, L"text-no-spec" }, /* plain */
    { L"", 100, 0, 29, 14, 30, 45, 6, 28, 0, 0, 0, 0, L"" }, /* empty */
    { L"%Y", -1, 0, 1, 0, 0, 0, 0, 0, 0, 4, 0, 0, L"1899" }, /* yneg */
    { L"%m", 100, -1, 29, 14, 30, 45, 6, 28, 0, 0, 22, 2, L"" }, /* monneg */
    { L"%A", 100, 0, 29, 14, 30, 45, 7, 28, 0, 0, 22, 2, L"" }, /* wd7-invalid */
    { L"%A", 100, 0, 29, 14, 30, 45, -1, 28, 0, 0, 22, 2, L"" }, /* wdneg */
    { L"%B", 100, 12, 29, 14, 30, 45, 6, 28, 0, 0, 22, 2, L"" }, /* mon12-invalid */
};

/* Special rows: truncation at maxcount 8, maxcount 0, NULL format, NULL buffer */
typedef struct
{
    size_t Ret;
    int Errno;
    int Iph;
} WF_SPECIAL;

static const WF_SPECIAL WfSpecialRows[4] =
{
    { 0, 34, 0 }, /* trunc8 */
    { 0, 22, 1 }, /* maxcount0 */
    { 0, 22, 1 }, /* nullfmt */
    { 0, 22, 1 }, /* nullbuf */
};

/* Truncation output content for trunc8 (only when ret > 0) */
static void CheckWftime(void)
{
    size_t i;
    int IphBefore;

    SetTz("UTC0");
    for (i = 0; i < sizeof(WfRows) / sizeof(WfRows[0]); i++)
    {
        const WF_ROW *Row = &WfRows[i];
        wchar_t Buf[256];
        struct tm T;
        size_t Ret;
        int ErrorAfter;

        memset(&T, 0, sizeof(T));
        T.tm_year = Row->Year; T.tm_mon = Row->Mon; T.tm_mday = Row->Mday;
        T.tm_hour = Row->Hour; T.tm_min = Row->Min; T.tm_sec = Row->Sec;
        T.tm_wday = Row->Wday; T.tm_yday = Row->Yday; T.tm_isdst = Row->Isdst;
        memset(Buf, 0xAA, sizeof(Buf));
        IphBefore = g_IphCount;
        errno = 0;
        Ret = wcsftime(Buf, 256, Row->Fmt, &T);
        ErrorAfter = errno;
        ok(Ret == Row->Ret, "wf[%d]: ret=%u expected %u\n",
           (int)i, (unsigned)Ret, (unsigned)Row->Ret);
        ok(ErrorAfter == Row->Errno, "wf[%d]: errno=%d expected %d\n",
           (int)i, ErrorAfter, Row->Errno);
        ok(g_IphCount - IphBefore == Row->Iph, "wf[%d]: iph=%d expected %d\n",
           (int)i, g_IphCount - IphBefore, Row->Iph);
        if (Ret > 0 && Row->Out[0] != L'\0')
        {
            /* the buffer starts with a nonzero fill: validate the terminating
               zero at the returned length before measuring or comparing, so a
               missing terminator is reported instead of overrunning the fill;
               an out-of-range return must fail before the subscript */
            ok(Ret < ARRAYSIZE(Buf), "wf[%d]: ret %u outside the buffer\n", (int)i, (unsigned)Ret);
            if (Ret < ARRAYSIZE(Buf))
            {
                ok(Buf[Ret] == L'\0', "wf[%d]: missing terminator at ret length\n", (int)i);
                if (Buf[Ret] == L'\0')
                {
                    ok(wcslen(Buf) == Ret, "wf[%d]: length %u expected %u\n",
                       (int)i, (unsigned)wcslen(Buf), (unsigned)Ret);
                    if (wcslen(Buf) == Ret)
                        ok(wcscmp(Buf, Row->Out) == 0, "wf[%d]: out mismatch\n", (int)i);
                }
            }
        }
    }

    /* trunc8: %Y-%m-%d %H:%M:%S into an 8-wide buffer */
    {
        wchar_t Buf8[8];
        struct tm T;
        size_t Ret;
        int ErrorAfter;

        memset(&T, 0, sizeof(T));
        T.tm_year = 100; T.tm_mon = 0; T.tm_mday = 29;
        T.tm_hour = 14; T.tm_min = 30; T.tm_sec = 45; T.tm_wday = 6; T.tm_yday = 28;
        memset(Buf8, 0xAA, sizeof(Buf8));
        IphBefore = g_IphCount;
        errno = 0;
        Ret = wcsftime(Buf8, 8, L"%Y-%m-%d %H:%M:%S", &T);
        ErrorAfter = errno;
        ok(Ret == WfSpecialRows[0].Ret, "wf-trunc8: ret=%u expected %u\n",
           (unsigned)Ret, (unsigned)WfSpecialRows[0].Ret);
        ok(ErrorAfter == WfSpecialRows[0].Errno, "wf-trunc8: errno=%d expected %d\n",
           ErrorAfter, WfSpecialRows[0].Errno);
        ok(g_IphCount - IphBefore == WfSpecialRows[0].Iph, "wf-trunc8: iph=%d expected %d\n",
           g_IphCount - IphBefore, WfSpecialRows[0].Iph);
    }

    /* maxcount 0 */
    {
        wchar_t Buf4[4] = { 0 };
        struct tm T;
        size_t Ret;
        int ErrorAfter;

        memset(&T, 0, sizeof(T));
        T.tm_year = 100; T.tm_wday = 6; T.tm_mon = 0; T.tm_mday = 29;
        IphBefore = g_IphCount;
        errno = 0;
        Ret = wcsftime(Buf4, 0, L"%Y", &T);
        ErrorAfter = errno;
        ok(Ret == WfSpecialRows[1].Ret, "wf-mc0: ret=%u expected %u\n",
           (unsigned)Ret, (unsigned)WfSpecialRows[1].Ret);
        ok(ErrorAfter == WfSpecialRows[1].Errno, "wf-mc0: errno=%d expected %d\n",
           ErrorAfter, WfSpecialRows[1].Errno);
        ok(g_IphCount - IphBefore == WfSpecialRows[1].Iph, "wf-mc0: iph=%d expected %d\n",
           g_IphCount - IphBefore, WfSpecialRows[1].Iph);
    }

    /* NULL format */
    {
        wchar_t Buf4[4] = { 0 };
        struct tm T;
        size_t Ret;
        int ErrorAfter;

        memset(&T, 0, sizeof(T));
        T.tm_year = 100; T.tm_wday = 6; T.tm_mon = 0; T.tm_mday = 29;
        IphBefore = g_IphCount;
        errno = 0;
        Ret = wcsftime(Buf4, 4, NULL, &T);
        ErrorAfter = errno;
        ok(Ret == WfSpecialRows[2].Ret, "wf-nullfmt: ret=%u expected %u\n",
           (unsigned)Ret, (unsigned)WfSpecialRows[2].Ret);
        ok(ErrorAfter == WfSpecialRows[2].Errno, "wf-nullfmt: errno=%d expected %d\n",
           ErrorAfter, WfSpecialRows[2].Errno);
        ok(g_IphCount - IphBefore == WfSpecialRows[2].Iph, "wf-nullfmt: iph=%d expected %d\n",
           g_IphCount - IphBefore, WfSpecialRows[2].Iph);
    }

    /* NULL buffer */
    {
        struct tm T;
        size_t Ret;
        int ErrorAfter;

        memset(&T, 0, sizeof(T));
        T.tm_year = 100; T.tm_wday = 6; T.tm_mon = 0; T.tm_mday = 29;
        IphBefore = g_IphCount;
        errno = 0;
        Ret = wcsftime(NULL, 4, L"%Y", &T);
        ErrorAfter = errno;
        ok(Ret == WfSpecialRows[3].Ret, "wf-nullbuf: ret=%u expected %u\n",
           (unsigned)Ret, (unsigned)WfSpecialRows[3].Ret);
        ok(ErrorAfter == WfSpecialRows[3].Errno, "wf-nullbuf: errno=%d expected %d\n",
           ErrorAfter, WfSpecialRows[3].Errno);
        ok(g_IphCount - IphBefore == WfSpecialRows[3].Iph, "wf-nullbuf: iph=%d expected %d\n",
           g_IphCount - IphBefore, WfSpecialRows[3].Iph);
    }
}


START_TEST(timefmt)
{
    size_t i;

    _set_invalid_parameter_handler(PinIph);

    for (i = 0; i < sizeof(AsRows) / sizeof(AsRows[0]); i++)
        CheckAs(&AsRows[i], (int)i);
    for (i = 0; i < sizeof(CtRows) / sizeof(CtRows[0]); i++)
        CheckCt(&CtRows[i], (int)i);

    /* strftime %z/%Z rows depend on the zone state: establish the same
       UTC0 environment the measurement used. */
    SetTz("UTC0");
    for (i = 0; i < sizeof(SfRows) / sizeof(SfRows[0]); i++)
        CheckSf(&SfRows[i], (int)i);

    CheckWftime();
}
