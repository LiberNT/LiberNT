/*
 * PROJECT:     LiberNT ucrtbase apitests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin setlocale/localeconv behavior of Windows 11.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <locale.h>
#include <limits.h>
#include <wchar.h>

/* measured on Windows 11 (ucrtbase.dll) 2026-12; candidate matched bit-for-bit.
   the system-default-locale rows reflect the frozen reference image
   (English_United States.1252). */

static int IphCount;
static void __cdecl CountIph(const wchar_t *expr, const wchar_t *func,
                             const wchar_t *file, unsigned int line, uintptr_t res)
{
    IphCount++;
    (void)expr; (void)func; (void)file; (void)line; (void)res;
}

static const char *Expected[] =
{
    "sl init-all-C -> ret=[C] errno=0 iph=0",
    "lc C -> dp=[.] ts=[] grp=[] cur=[] icur=[] mcur=[] pos=[] neg=[]",
    "lc C -> ifd=127 fd=127 pcs=127 psp=127 psn=127 ncs=127 nsp=127 nsn=127",
    "lc C -> mts=[] mgrp=[] mpos=[] mneg=[]",
    "sq query-all -> ret=[C] errno=0 iph=0",
    "sq query-collate -> ret=[C] errno=0 iph=0",
    "sq query-ctype -> ret=[C] errno=0 iph=0",
    "sq query-monetary -> ret=[C] errno=0 iph=0",
    "sq query-numeric -> ret=[C] errno=0 iph=0",
    "sq query-time -> ret=[C] errno=0 iph=0",
    "sl percat-collate-C -> ret=[C] errno=0 iph=0",
    "sl percat-monetary-C -> ret=[C] errno=0 iph=0",
    "sq after-percat-all -> ret=[C] errno=0 iph=0",
    "sl invalid-name -> ret=[(null)] errno=0 iph=0",
    "sq after-invalid -> ret=[C] errno=0 iph=0",
    "sl empty-name -> ret=[English_United States.1252] errno=0 iph=0",
    "sq after-empty-all -> ret=[English_United States.1252] errno=0 iph=0",
    "lc empty -> dp=[.] ts=[,] grp=[\003] cur=[$] icur=[USD] mcur=[.] pos=[] neg=[-]",
    "lc empty -> ifd=2 fd=2 pcs=1 psp=0 psn=3 ncs=1 nsp=0 nsn=0",
    "lc empty -> mts=[,] mgrp=[\003] mpos=[] mneg=[-]",
    "sl en-US -> ret=[en-US] errno=0 iph=0",
    "sl en_US -> ret=[en_US] errno=0 iph=0",
    "sl English -> ret=[English_United States.1252] errno=0 iph=0",
    "sl american -> ret=[English_United States.1252] errno=0 iph=0",
    "sq after-en-all -> ret=[English_United States.1252] errno=0 iph=0",
    "sl restore-C -> ret=[C] errno=0 iph=0",
    "wl wide-C -> ret=[C] errno=0",
    "wl wide-enUS -> ret=[en-US] errno=0",
    "wl wide-invalid -> ret=[(null)] errno=0",
    "sl final-C -> ret=[C] errno=0 iph=0",
    "sl bad-category -> ret=[(null)] errno=22 iph=1",
    "sq query-badcat -> ret=[(null)] errno=22 iph=1",
};


static int LineIdx;
static char LineBuf[512];

static void CompareLine(void)
{
    ok(!strcmp(LineBuf, Expected[LineIdx]),
       "line %d: got [%s], expected [%s]\n", LineIdx, LineBuf, Expected[LineIdx]);
    LineIdx++;
}

static void StepSet(const char *tag, int cat, const char *name)
{
    char *ret;
    errno = 0;
    IphCount = 0;
    ret = setlocale(cat, name);
    sprintf(LineBuf, "sl %s -> ret=[%s] errno=%d iph=%d",
            tag, ret ? ret : "(null)", errno, IphCount);
    CompareLine();
}

static void StepQuery(const char *tag, int cat)
{
    char *ret;
    errno = 0;
    IphCount = 0;
    ret = setlocale(cat, NULL);
    sprintf(LineBuf, "sq %s -> ret=[%s] errno=%d iph=%d",
            tag, ret ? ret : "(null)", errno, IphCount);
    CompareLine();
}

static void StepLconv(const char *tag)
{
    struct lconv *lc = localeconv();

    sprintf(LineBuf, "lc %s -> dp=[%s] ts=[%s] grp=[%s] cur=[%s] icur=[%s] "
            "mcur=[%s] pos=[%s] neg=[%s]",
            tag, lc->decimal_point, lc->thousands_sep, lc->grouping,
            lc->currency_symbol, lc->int_curr_symbol, lc->mon_decimal_point,
            lc->positive_sign, lc->negative_sign);
    CompareLine();
    sprintf(LineBuf, "lc %s -> ifd=%d fd=%d pcs=%d psp=%d psn=%d ncs=%d nsp=%d nsn=%d",
            tag, (int)(unsigned char)lc->int_frac_digits, (int)(unsigned char)lc->frac_digits,
            (int)(unsigned char)lc->p_cs_precedes, (int)(unsigned char)lc->p_sep_by_space,
            (int)(unsigned char)lc->p_sign_posn,
            (int)(unsigned char)lc->n_cs_precedes, (int)(unsigned char)lc->n_sep_by_space,
            (int)(unsigned char)lc->n_sign_posn);
    CompareLine();
    sprintf(LineBuf, "lc %s -> mts=[%s] mgrp=[%s] mpos=[%s] mneg=[%s]",
            tag, lc->mon_thousands_sep, lc->mon_grouping,
            lc->positive_sign, lc->negative_sign);
    CompareLine();
}

static void StepWide(const char *tag, int cat, const wchar_t *name)
{
    wchar_t *ret;
    errno = 0;
    ret = _wsetlocale(cat, name);
    if (ret)
    {
        char narrow[128];
        int i;
        for (i = 0; i < 127 && ret[i]; i++)
            narrow[i] = (char)ret[i];
        narrow[i] = 0;
        sprintf(LineBuf, "wl %s -> ret=[%s] errno=%d", tag, narrow, errno);
    }
    else
        sprintf(LineBuf, "wl %s -> ret=[(null)] errno=%d", tag, errno);
    CompareLine();
}

START_TEST(localepin)
{
    _set_invalid_parameter_handler(CountIph);
    LineIdx = 0;

    StepSet("init-all-C", LC_ALL, "C");
    StepLconv("C");
    StepQuery("query-all", LC_ALL);
    StepQuery("query-collate", LC_COLLATE);
    StepQuery("query-ctype", LC_CTYPE);
    StepQuery("query-monetary", LC_MONETARY);
    StepQuery("query-numeric", LC_NUMERIC);
    StepQuery("query-time", LC_TIME);

    StepSet("percat-collate-C", LC_COLLATE, "C");
    StepSet("percat-monetary-C", LC_MONETARY, "C");
    StepQuery("after-percat-all", LC_ALL);

    StepSet("invalid-name", LC_ALL, "xx-bogus-locale");
    StepQuery("after-invalid", LC_ALL);
    StepSet("empty-name", LC_ALL, "");
    StepQuery("after-empty-all", LC_ALL);
    StepLconv("empty");
    StepSet("en-US", LC_ALL, "en-US");
    StepSet("en_US", LC_ALL, "en_US");
    StepSet("English", LC_ALL, "English");
    StepSet("american", LC_ALL, "american");
    StepQuery("after-en-all", LC_ALL);
    StepSet("restore-C", LC_ALL, "C");

    StepWide("wide-C", LC_ALL, L"C");
    StepWide("wide-enUS", LC_ALL, L"en-US");
    StepWide("wide-invalid", LC_ALL, L"xx-bogus-locale");
    StepSet("final-C", LC_ALL, "C");

    StepSet("bad-category", 42, "C");
    StepQuery("query-badcat", 42);

    ok(LineIdx == (int)(sizeof(Expected) / sizeof(Expected[0])),
       "consumed %d lines, expected %d\n", LineIdx, (int)(sizeof(Expected) / sizeof(Expected[0])));
}
