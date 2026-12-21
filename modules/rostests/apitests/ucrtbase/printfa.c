/*
 * PROJECT:     LiberNT ucrtbase apitests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin printf %a/%A hex-float output behavior of Windows 11.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <locale.h>
#include <wchar.h>

/* measured on Windows 11 (ucrtbase.dll) 2026-12; candidate matched bit-for-bit */

typedef struct _PA_CASE
{
    const char *Name;
    const char *Fmt;
    unsigned long long Bits;
    int Ret;
    int Error;
    const char *Out;
} PA_CASE;

static const PA_CASE PaCases[] =
{
    { "a-one", "%a", 0x3ff0000000000000ULL, 20, 0, "0x1.0000000000000p+0" },
    { "a-half", "%a", 0x3fe0000000000000ULL, 20, 0, "0x1.0000000000000p-1" },
    { "a-two", "%a", 0x4000000000000000ULL, 20, 0, "0x1.0000000000000p+1" },
    { "a-pi", "%a", 0x400921fb54442d18ULL, 20, 0, "0x1.921fb54442d18p+1" },
    { "a-pointone", "%a", 0x3fb999999999999aULL, 20, 0, "0x1.999999999999ap-4" },
    { "a-third", "%a", 0x3fd5555555555555ULL, 20, 0, "0x1.5555555555555p-2" },
    { "a-zero", "%a", 0x0ULL, 20, 0, "0x0.0000000000000p+0" },
    { "a-negzero", "%a", 0x8000000000000000ULL, 21, 0, "-0x0.0000000000000p+0" },
    { "a-neg", "%a", 0xc00921fb54442d18ULL, 21, 0, "-0x1.921fb54442d18p+1" },
    { "a-inf", "%a", 0x7ff0000000000000ULL, 3, 0, "inf" },
    { "a-ninf", "%a", 0xfff0000000000000ULL, 4, 0, "-inf" },
    { "a-nan", "%a", 0x7ff8000000000000ULL, 3, 0, "nan" },
    { "a-nnan", "%a", 0xfff8000000000000ULL, 9, 0, "-nan(ind)" },
    { "a-submin", "%a", 0x1ULL, 23, 0, "0x0.0000000000001p-1022" },
    { "a-subhalf", "%a", 0x8000000000000ULL, 23, 0, "0x0.8000000000000p-1022" },
    { "a-maxdbl", "%a", 0x7fefffffffffffffULL, 23, 0, "0x1.fffffffffffffp+1023" },
    { "A-pi", "%A", 0x400921fb54442d18ULL, 20, 0, "0X1.921FB54442D18P+1" },
    { "A-inf", "%A", 0x7ff0000000000000ULL, 3, 0, "INF" },
    { "A-nan", "%A", 0x7ff8000000000000ULL, 3, 0, "NAN" },
    { "p0-pi", "%.0a", 0x400921fb54442d18ULL, 6, 0, "0x2p+1" },
    { "p1-pi", "%.1a", 0x400921fb54442d18ULL, 8, 0, "0x1.9p+1" },
    { "p2-pi", "%.2a", 0x400921fb54442d18ULL, 9, 0, "0x1.92p+1" },
    { "p5-pi", "%.5a", 0x400921fb54442d18ULL, 12, 0, "0x1.921fbp+1" },
    { "p13-pi", "%.13a", 0x400921fb54442d18ULL, 20, 0, "0x1.921fb54442d18p+1" },
    { "p14-pi", "%.14a", 0x400921fb54442d18ULL, 21, 0, "0x1.921fb54442d180p+1" },
    { "p20-pi", "%.20a", 0x400921fb54442d18ULL, 27, 0, "0x1.921fb54442d180000000p+1" },
    { "p0-half", "%.0a", 0x3fe0000000000000ULL, 6, 0, "0x1p-1" },
    { "p0-pointone", "%.0a", 0x3fb999999999999aULL, 6, 0, "0x2p-4" },
    { "half-ulp", "%a", 0x3ff0000000000001ULL, 20, 0, "0x1.0000000000001p+0" },
    { "p12-even-half", "%.12a", 0x3ff0000000000008ULL, 19, 0, "0x1.000000000001p+0" },
    { "p12-odd-half", "%.12a", 0x3ff0000000000018ULL, 19, 0, "0x1.000000000002p+0" },
    { "p12-even-half2", "%.12a", 0x3ff0000000000028ULL, 19, 0, "0x1.000000000003p+0" },
    { "p12-exact-h1", "%.12a", 0x3ff0000000000001ULL, 19, 0, "0x1.000000000000p+0" },
    { "w25-pi", "%25a", 0x400921fb54442d18ULL, 25, 0, "     0x1.921fb54442d18p+1" },
    { "wl25-pi", "%-25a", 0x400921fb54442d18ULL, 25, 0, "0x1.921fb54442d18p+1     " },
    { "plus-pi", "%+a", 0x400921fb54442d18ULL, 21, 0, "+0x1.921fb54442d18p+1" },
    { "space-pi", "% a", 0x400921fb54442d18ULL, 21, 0, " 0x1.921fb54442d18p+1" },
    { "hash-pi", "%#a", 0x400921fb54442d18ULL, 20, 0, "0x1.921fb54442d18p+1" },
    { "hashp0-pi", "%#.0a", 0x400921fb54442d18ULL, 7, 0, "0x2.p+1" },
    { "hash-one", "%#a", 0x3ff0000000000000ULL, 20, 0, "0x1.0000000000000p+0" },
    { "zero25-pi", "%025a", 0x400921fb54442d18ULL, 25, 0, "0x000001.921fb54442d18p+1" },
    { "la-pi", "%La", 0x400921fb54442d18ULL, 20, 0, "0x1.921fb54442d18p+1" },
    { "lla-pi", "%la", 0x400921fb54442d18ULL, 20, 0, "0x1.921fb54442d18p+1" },
};

static const PA_CASE PwCases[] =
{
    { "wa-pi", "%a", 0x400921fb54442d18ULL, 20, 0, "0x1.921fb54442d18p+1" },
    { "wa-one", "%a", 0x3ff0000000000000ULL, 20, 0, "0x1.0000000000000p+0" },
    { "wa-inf", "%a", 0x7ff0000000000000ULL, 3, 0, "inf" },
    { "wp2-pi", "%.2a", 0x400921fb54442d18ULL, 9, 0, "0x1.92p+1" },
};

static double Bits64(unsigned long long v)
{
    double d;
    memcpy(&d, &v, sizeof(d));
    return d;
}

static void CheckNarrow(const PA_CASE *row)
{
    char buf[256];
    int ret;
    int ierr;

    memset(buf, 'U', sizeof(buf));
    errno = 0;
    ret = snprintf(buf, sizeof(buf), row->Fmt, Bits64(row->Bits));
    ierr = errno;
    ok(ret == row->Ret, "%s: ret %d, expected %d\n", row->Name, ret, row->Ret);
    ok(ierr == row->Error, "%s: errno %d, expected %d\n", row->Name, ierr, row->Error);
    if (!memchr(buf, 0, sizeof(buf)))
    {
        ok(0, "%s: output not terminated within %u bytes\n", row->Name, (unsigned)sizeof(buf));
        return;
    }
    ok(!strcmp(buf, row->Out), "%s: out [%s], expected [%s]\n", row->Name, buf, row->Out);
}

static void CheckWide(const PA_CASE *row)
{
    wchar_t wfmt[32];
    wchar_t wexp[256];
    wchar_t buf[256];
    int ret;
    int ierr;
    size_t i;
    size_t n;

    for (i = 0; row->Fmt[i]; i++)
        wfmt[i] = (wchar_t)row->Fmt[i];
    wfmt[i] = 0;
    for (i = 0; row->Out[i]; i++)
        wexp[i] = (wchar_t)row->Out[i];
    wexp[i] = 0;
    memset(buf, 0x55, sizeof(buf));
    errno = 0;
    ret = swprintf(buf, 256, wfmt, Bits64(row->Bits));
    ierr = errno;
    ok(ret == row->Ret, "%s: ret %d, expected %d\n", row->Name, ret, row->Ret);
    ok(ierr == row->Error, "%s: errno %d, expected %d\n", row->Name, ierr, row->Error);
    for (n = 0; n < 256 && buf[n]; n++)
        ;
    if (n == 256)
    {
        ok(0, "%s: wide output not terminated within 256 characters\n", row->Name);
        return;
    }
    if (!wcscmp(buf, wexp))
    {
        ok(1, "%s: wide out matches\n", row->Name);
    }
    else
    {
        /* narrowing here serves the failure diagnostic only; the comparison
           above already judged the wide characters and terminator directly */
        char narrow[256];
        size_t j;

        for (j = 0; j < 255 && buf[j]; j++)
            narrow[j] = (char)buf[j];
        narrow[j] = 0;
        ok(0, "%s: wide out [%s], expected [%s]\n", row->Name, narrow, row->Out);
    }
}

START_TEST(printfa)
{
    size_t i;
    const char *prev;
    char saved[128];

    /* the pins need the C numeric setting only; scope it and restore the
       incoming setting so later modules see the state they expect */
    prev = setlocale(LC_NUMERIC, NULL);
    strncpy(saved, prev ? prev : "", sizeof(saved) - 1);
    saved[sizeof(saved) - 1] = 0;
    setlocale(LC_NUMERIC, "C");
    for (i = 0; i < sizeof(PaCases) / sizeof(PaCases[0]); i++)
        CheckNarrow(&PaCases[i]);
    for (i = 0; i < sizeof(PwCases) / sizeof(PwCases[0]); i++)
        CheckWide(&PwCases[i]);
    setlocale(LC_NUMERIC, saved);
}
