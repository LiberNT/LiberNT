/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbbtype
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static int TestCase;

typedef struct _BTYPE_CASE {
    unsigned char Ch;
    int Type;
    int Expected;
} BTYPE_CASE;

static void
Check(unsigned char Ch, int Type, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = _mbbtype(Ch, Type);
    trace("case %d ch %x type %d result %d\n", CaseNo, Ch, Type, Result);
    ok(Result == Expected, "case %d ch %x type %d result %d, expected %d\n", CaseNo, Ch, Type, Result, Expected);
}

static void
RunCases(const BTYPE_CASE *Cases, unsigned int Count)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check(Cases[i].Ch, Cases[i].Type, Cases[i].Expected);
}

static const BTYPE_CASE DefaultCases[] =
{
    { 0x00, 0, -1 },
    { 0x01, 0, -1 },
    { 0x1f, 0, -1 },
    { 0x20, 0, 0 },
    { 0x21, 0, 0 },
    { 0x40, 0, 0 },
    { 0x41, 0, 0 },
    { 0x7e, 0, 0 },
    { 0x7f, 0, -1 },
    { 0x80, 0, -1 },
    { 0x81, 0, -1 },
    { 0x9f, 0, -1 },
    { 0xa0, 0, -1 },
    { 0xa1, 0, -1 },
    { 0xdf, 0, -1 },
    { 0xe0, 0, -1 },
    { 0xfc, 0, -1 },
    { 0xfd, 0, -1 },
    { 0xff, 0, -1 },
    { 0x00, 1, -1 },
    { 0x01, 1, -1 },
    { 0x1f, 1, -1 },
    { 0x20, 1, -1 },
    { 0x21, 1, -1 },
    { 0x40, 1, -1 },
    { 0x41, 1, -1 },
    { 0x7e, 1, -1 },
    { 0x7f, 1, -1 },
    { 0x80, 1, -1 },
    { 0x81, 1, -1 },
    { 0x9f, 1, -1 },
    { 0xa0, 1, -1 },
    { 0xa1, 1, -1 },
    { 0xdf, 1, -1 },
    { 0xe0, 1, -1 },
    { 0xfc, 1, -1 },
    { 0xfd, 1, -1 },
    { 0xff, 1, -1 },
    { 0x00, 2, -1 },
    { 0x01, 2, -1 },
    { 0x1f, 2, -1 },
    { 0x20, 2, 0 },
    { 0x21, 2, 0 },
    { 0x40, 2, 0 },
    { 0x41, 2, 0 },
    { 0x7e, 2, 0 },
    { 0x7f, 2, -1 },
    { 0x80, 2, -1 },
    { 0x81, 2, -1 },
    { 0x9f, 2, -1 },
    { 0xa0, 2, -1 },
    { 0xa1, 2, -1 },
    { 0xdf, 2, -1 },
    { 0xe0, 2, -1 },
    { 0xfc, 2, -1 },
    { 0xfd, 2, -1 },
    { 0xff, 2, -1 },
    { 0x00, -1, -1 },
    { 0x01, -1, -1 },
    { 0x1f, -1, -1 },
    { 0x20, -1, 0 },
    { 0x21, -1, 0 },
    { 0x40, -1, 0 },
    { 0x41, -1, 0 },
    { 0x7e, -1, 0 },
    { 0x7f, -1, -1 },
    { 0x80, -1, -1 },
    { 0x81, -1, -1 },
    { 0x9f, -1, -1 },
    { 0xa0, -1, -1 },
    { 0xa1, -1, -1 },
    { 0xdf, -1, -1 },
    { 0xe0, -1, -1 },
    { 0xfc, -1, -1 },
    { 0xfd, -1, -1 },
    { 0xff, -1, -1 },
};

static const BTYPE_CASE Cp932Cases[] =
{
    { 0x00, 0, -1 },
    { 0x01, 0, -1 },
    { 0x1f, 0, -1 },
    { 0x20, 0, 0 },
    { 0x21, 0, 0 },
    { 0x40, 0, 0 },
    { 0x41, 0, 0 },
    { 0x7e, 0, 0 },
    { 0x7f, 0, -1 },
    { 0x80, 0, -1 },
    { 0x81, 0, 1 },
    { 0x9f, 0, 1 },
    { 0xa0, 0, -1 },
    { 0xa1, 0, 0 },
    { 0xdf, 0, 0 },
    { 0xe0, 0, 1 },
    { 0xfc, 0, 1 },
    { 0xfd, 0, -1 },
    { 0xff, 0, -1 },
    { 0x00, 1, -1 },
    { 0x01, 1, -1 },
    { 0x1f, 1, -1 },
    { 0x20, 1, -1 },
    { 0x21, 1, -1 },
    { 0x40, 1, 2 },
    { 0x41, 1, 2 },
    { 0x7e, 1, 2 },
    { 0x7f, 1, -1 },
    { 0x80, 1, 2 },
    { 0x81, 1, 2 },
    { 0x9f, 1, 2 },
    { 0xa0, 1, 2 },
    { 0xa1, 1, 2 },
    { 0xdf, 1, 2 },
    { 0xe0, 1, 2 },
    { 0xfc, 1, 2 },
    { 0xfd, 1, -1 },
    { 0xff, 1, -1 },
    { 0x00, 2, -1 },
    { 0x01, 2, -1 },
    { 0x1f, 2, -1 },
    { 0x20, 2, 0 },
    { 0x21, 2, 0 },
    { 0x40, 2, 0 },
    { 0x41, 2, 0 },
    { 0x7e, 2, 0 },
    { 0x7f, 2, -1 },
    { 0x80, 2, -1 },
    { 0x81, 2, 1 },
    { 0x9f, 2, 1 },
    { 0xa0, 2, -1 },
    { 0xa1, 2, 0 },
    { 0xdf, 2, 0 },
    { 0xe0, 2, 1 },
    { 0xfc, 2, 1 },
    { 0xfd, 2, -1 },
    { 0xff, 2, -1 },
    { 0x00, -1, -1 },
    { 0x01, -1, -1 },
    { 0x1f, -1, -1 },
    { 0x20, -1, 0 },
    { 0x21, -1, 0 },
    { 0x40, -1, 0 },
    { 0x41, -1, 0 },
    { 0x7e, -1, 0 },
    { 0x7f, -1, -1 },
    { 0x80, -1, -1 },
    { 0x81, -1, 1 },
    { 0x9f, -1, 1 },
    { 0xa0, -1, -1 },
    { 0xa1, -1, 0 },
    { 0xdf, -1, 0 },
    { 0xe0, -1, 1 },
    { 0xfc, -1, 1 },
    { 0xfd, -1, -1 },
    { 0xff, -1, -1 },
};

START_TEST(_mbbtype)
{
    RunCases(DefaultCases, ARRAY_SIZE(DefaultCases));
    ok(_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    RunCases(Cp932Cases, ARRAY_SIZE(Cp932Cases));
    _setmbcp(0);
}
