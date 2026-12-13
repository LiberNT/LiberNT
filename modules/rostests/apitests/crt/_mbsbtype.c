/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsbtype and _mbsbtype_l
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

typedef int (__cdecl *PFN_mbsbtype_l)(const unsigned char *, size_t, _locale_t);
static PFN_mbsbtype_l p_mbsbtype_l;
static int TestCase;

typedef struct _BTYPE_CASE {
    const unsigned char *Str;
    size_t Count;
    int Expected;
} BTYPE_CASE;

static const unsigned char Ascii[] = "Abc";
static const unsigned char DbcsSpace[] = { 0x81, 0x40, 0x00 };
static const unsigned char AsciiDbcs[] = { 'A', 0x81, 0x40, 'Z', 0x00 };
static const unsigned char Ambiguous[] = { 0x81, 0x81, 0x81, 0x00 };
static const unsigned char BadTrailLow[] = { 0x81, 0x20, 'A', 0x00 };
static const unsigned char BadTrailNul[] = { 0x81, 0x00, 'A', 0x00 };
static const unsigned char Halfwidth[] = { 0xa1, 0xb1, 0x00 };
static const unsigned char EmbeddedNul[] = { 'A', 0x00, 0x81, 0x40, 0x00 };
static const unsigned char TrailBytes[] = { 0x40, 0x7e, 0x80, 0xfc, 0x00 };
static const unsigned char ValidSingles[] = { 0x20, 0x7e, 0xa1, 0xdf, 0x00 };
static const unsigned char InvalidSingles[] = { 0x01, 0x1f, 0x7f, 0x80, 0xa0, 0xfd, 0xfe, 0xff, 0x00 };
static const unsigned char LeadSingles[] = { 0x81, 0x9f, 0xe0, 0xfc, 0x00 };

static void
Check(const BTYPE_CASE *Case, _locale_t Locale, int UseCaseExpected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = p_mbsbtype_l(Case->Str, Case->Count, Locale);
    trace("case %d count %u result %d\n", CaseNo, (unsigned int)Case->Count, Result);
    ok(Result == (UseCaseExpected ? Case->Expected : 0), "case %d count %u result %d, expected %d\n", CaseNo, (unsigned int)Case->Count, Result, UseCaseExpected ? Case->Expected : 0);
}

static void
RunCases(const BTYPE_CASE *Cases, unsigned int Count, _locale_t Locale, int UseCaseExpected)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check(&Cases[i], Locale, UseCaseExpected);
}

static const BTYPE_CASE Cases[] =
{
    { Ascii, 0, 0 },
    { Ascii, 1, 0 },
    { Ascii, 2, 0 },
    { Ascii, 3, -1 },
    { DbcsSpace, 0, 1 },
    { DbcsSpace, 1, 2 },
    { DbcsSpace, 2, -1 },
    { AsciiDbcs, 1, 1 },
    { AsciiDbcs, 2, 2 },
    { AsciiDbcs, 3, 0 },
    { AsciiDbcs, 4, -1 },
    { Ambiguous, 0, 1 },
    { Ambiguous, 1, 2 },
    { Ambiguous, 2, 1 },
    { Ambiguous, 3, -1 },
    { BadTrailLow, 0, 1 },
    { BadTrailLow, 1, -1 },
    { BadTrailLow, 2, 0 },
    { BadTrailNul, 0, 1 },
    { BadTrailNul, 1, -1 },
    { BadTrailNul, 2, -1 },
    { Halfwidth, 0, 0 },
    { Halfwidth, 1, 0 },
    { EmbeddedNul, 0, 0 },
    { EmbeddedNul, 1, -1 },
    { EmbeddedNul, 2, -1 },
    { EmbeddedNul, 3, -1 },
    { TrailBytes, 0, 0 },
    { TrailBytes, 1, 0 },
    { TrailBytes, 2, -1 },
    { TrailBytes, 3, 1 },
    { ValidSingles, 0, 0 },
    { ValidSingles, 1, 0 },
    { ValidSingles, 2, 0 },
    { ValidSingles, 3, 0 },
    { InvalidSingles, 0, -1 },
    { InvalidSingles, 1, -1 },
    { InvalidSingles, 2, -1 },
    { InvalidSingles, 3, -1 },
    { InvalidSingles, 4, -1 },
    { InvalidSingles, 5, -1 },
    { InvalidSingles, 6, -1 },
    { InvalidSingles, 7, -1 },
    { LeadSingles, 0, 1 },
    { LeadSingles, 1, 2 },
    { LeadSingles, 2, 1 },
    { LeadSingles, 3, 2 },
};

START_TEST(_mbsbtype)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int Result = 12345;

    p_mbsbtype_l = (PFN_mbsbtype_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbsbtype_l");
    ok(p_mbsbtype_l != NULL, "_mbsbtype_l is not exported\n");
    if (!p_mbsbtype_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    RunCases(Cases, ARRAY_SIZE(Cases), CLocale, 0);
    RunCases(Cases, ARRAY_SIZE(Cases), JapaneseLocale, 1);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    RunCases(Cases, ARRAY_SIZE(Cases), NULL, 0);

    StartSeh()
        Result = p_mbsbtype_l(NULL, 0, CLocale);
    EndSeh(STATUS_SUCCESS);
    trace("null c result %d\n", Result);
    ok(Result == _MBC_ILLEGAL, "null C result %d\n", Result);

    Result = 12345;
    StartSeh()
        Result = p_mbsbtype_l(NULL, 0, JapaneseLocale);
    EndSeh(STATUS_SUCCESS);
    trace("null japanese result %d\n", Result);
    ok(Result == _MBC_ILLEGAL, "null Japanese result %d\n", Result);

    Result = _mbsbtype(DbcsSpace, 0);
    ok(Result == _MBC_SINGLE, "_mbsbtype wrapper result %d\n", Result);

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
