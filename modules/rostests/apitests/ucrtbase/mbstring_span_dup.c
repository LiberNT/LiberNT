/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate multibyte span-pointer and duplication behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "mbstring_legacy_testlib.h"

static const unsigned char Mixed[] = "\x82\xa0" "A" "\x82\xa0" "B";
static const unsigned char AllInSet[] = "\x82\xa0" "A";
static const unsigned char StartsOutside[] = "B" "\x82\xa0";
static const unsigned char SetPair[] = "\x82\xa0";
static const unsigned char SetPairA[] = "\x82\xa0" "A";
static const unsigned char SetPairAB[] = "\x82\xa0" "AB";
static const unsigned char SetAscii[] = "AB";
static const unsigned char Empty[] = "";

typedef struct
{
    int String;
    int Set;
    int Cp932Offset;
    int COffset;
} SPAN_ROW;

static const unsigned char *const Strings[] = { Mixed, AllInSet, StartsOutside, Empty };
static const unsigned char *const Sets[] = { SetPair, SetPairA, SetPairAB, SetAscii, Empty };

static const SPAN_ROW Rows[] =
{
    { 0, 0, 2, 2 },
    { 0, 1, 5, 5 },
    { 0, 2, -1, -1 },
    { 0, 3, 0, 0 },
    { 1, 2, -1, -1 },
    { 2, 0, 0, 0 },
    { 3, 0, -1, -1 },
};

static void TestMbstringSpanDup(void)
{
    MBSTRING_LEGACY_STATE State;
    _locale_t CLocale = NULL;
    _locale_t Japanese = NULL;
    unsigned int Index;
    unsigned char *Copy;
    int Error;

    if (!EnterMbstringLegacyState(&State, NULL, "mbstring_span_dup"))
    {
        LeaveMbstringLegacyState(&State, "mbstring_span_dup");
        return;
    }

    CLocale = _create_locale(LC_CTYPE, "C");
    Japanese = _create_locale(LC_CTYPE, ".932");
    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
    {
        if (Japanese)
            _free_locale(Japanese);
        if (CLocale)
            _free_locale(CLocale);
        LeaveMbstringLegacyState(&State, "mbstring_span_dup");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        const unsigned char *String = Strings[Rows[Index].String];
        const unsigned char *Set = Sets[Rows[Index].Set];
        const unsigned char *Result;
        char Label[80];

        errno = 7;
        Result = _mbsspnp_l(String, Set, Japanese);
        Error = errno;
        snprintf(Label, sizeof(Label), "cp932 spnp row %u", Index);
        CheckMbstringPointer(Label, String, Result, Rows[Index].Cp932Offset);
        ok(Error == 7, "cp932 spnp row %u errno %d\n", Index, Error);

        errno = 7;
        Result = _mbsspnp_l(String, Set, CLocale);
        Error = errno;
        snprintf(Label, sizeof(Label), "C spnp row %u", Index);
        CheckMbstringPointer(Label, String, Result, Rows[Index].COffset);
        ok(Error == 7, "C spnp row %u errno %d\n", Index, Error);
    }

    errno = 7;
    ok(_mbsspnp(Mixed, SetPair) == Mixed + 2, "plain spnp offset\n");
    ok(errno == 7, "plain spnp errno %d\n", errno);

    errno = 7;
    Copy = _mbsdup(Mixed);
    Error = errno;
    ok(Copy != NULL, "mbsdup allocation failed\n");
    if (Copy)
    {
        ok(Copy != Mixed, "mbsdup reused input pointer\n");
        ok(!strcmp((const char *)Copy, (const char *)Mixed), "mbsdup contents mismatch\n");
        if (Copy != Mixed)
            free(Copy);
    }
    ok(Error == 7, "mbsdup errno %d\n", Error);

    _free_locale(Japanese);
    _free_locale(CLocale);
    LeaveMbstringLegacyState(&State, "mbstring_span_dup");
}

START_TEST(mbstring_span_dup_child)
{
    if (getenv("UCRTBASE_MBSTRING_LEGACY_ISOLATED") == NULL)
        return;
    TestMbstringSpanDup();
}

START_TEST(mbstring_span_dup)
{
    RunMbstringLegacyIsolated("mbstring_span_dup", "mbstring_span_dup_child");
}
