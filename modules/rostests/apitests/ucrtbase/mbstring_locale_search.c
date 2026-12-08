/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate locale-aware multibyte string searching
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static const unsigned char Mixed[] = "\x82\xa0" "A" "\x82\xa0" "B";
static const unsigned char Dangling[] = "A" "\x82";
static const unsigned char Empty[] = "";
static const unsigned char NeedleA[] = "A";
static const unsigned char NeedleB[] = "B";
static const unsigned char NeedleZ[] = "z";
static const unsigned char NeedlePair[] = "\x82\xa0";
static const unsigned char NeedlePairB[] = "\x82\xa0" "B";
static const unsigned char NeedleLeadOnly[] = "\x82";
static const unsigned char NeedleTrailOnly[] = "\xa0";
static const unsigned char NeedleTooLong[] = "\x82\xa0" "A" "\x82\xa0" "BX";

typedef struct
{
    unsigned int Char;
    int First;
    int Last;
} CHR_ROW;

static const CHR_ROW Cp932Rows[] =
{
    { 'A', 2, 2 },
    { 'B', 5, 5 },
    { 'z', -1, -1 },
    { 0x82a0, 0, 3 },
    { 0x82, -1, -1 },
    { 0xa0, -1, -1 },
    { 0, 6, 6 },
};

typedef struct
{
    int Needle;
    int Offset;
} STR_ROW;

static const unsigned char *const Needles[] =
{
    NeedleA, NeedleB, NeedleZ, NeedlePair, NeedlePairB,
    NeedleLeadOnly, NeedleTrailOnly, NeedleTooLong, Empty
};

static const STR_ROW StrRows[] =
{
    { 0, 2 },
    { 1, 5 },
    { 2, -1 },
    { 3, 0 },
    { 4, 3 },
    { 5, 0 },
    { 6, -1 },
    { 7, -1 },
    { 8, 0 },
};

static int OffsetOf(const unsigned char *Base, const unsigned char *Pointer)
{
    return Pointer ? (int)(Pointer - Base) : -1;
}

START_TEST(mbstring_locale_search)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");
    unsigned int Index;
    int Error;

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    for (Index = 0; Index < ARRAYSIZE(Cp932Rows); ++Index)
    {
        const unsigned char *First;
        const unsigned char *Last;

        errno = 7;
        First = _mbschr_l(Mixed, Cp932Rows[Index].Char, Japanese);
        Error = errno;
        ok(OffsetOf(Mixed, First) == Cp932Rows[Index].First,
           "cp932 chr %x first %d expected %d\n", Cp932Rows[Index].Char, OffsetOf(Mixed, First), Cp932Rows[Index].First);
        ok(Error == 7, "cp932 chr %x first errno %d\n", Cp932Rows[Index].Char, Error);

        errno = 7;
        Last = _mbsrchr_l(Mixed, Cp932Rows[Index].Char, Japanese);
        Error = errno;
        ok(OffsetOf(Mixed, Last) == Cp932Rows[Index].Last,
           "cp932 chr %x last %d expected %d\n", Cp932Rows[Index].Char, OffsetOf(Mixed, Last), Cp932Rows[Index].Last);
        ok(Error == 7, "cp932 chr %x last errno %d\n", Cp932Rows[Index].Char, Error);
    }

    errno = 7;
    ok(OffsetOf(Mixed, _mbschr_l(Mixed, 0xa0, CLocale)) == 1, "C trail-byte chr offset\n");
    ok(OffsetOf(Mixed, _mbsrchr_l(Mixed, 0xa0, CLocale)) == 4, "C trail-byte rchr offset\n");
    ok(errno == 7, "C chr errno %d\n", errno);

    for (Index = 0; Index < ARRAYSIZE(StrRows); ++Index)
    {
        const unsigned char *Found;

        errno = 7;
        Found = _mbsstr_l(Mixed, Needles[StrRows[Index].Needle], Japanese);
        Error = errno;
        ok(OffsetOf(Mixed, Found) == StrRows[Index].Offset,
           "cp932 str row %u offset %d expected %d\n", Index, OffsetOf(Mixed, Found), StrRows[Index].Offset);
        ok(Error == 7, "cp932 str row %u errno %d\n", Index, Error);
    }

    errno = 7;
    ok(OffsetOf(Mixed, _mbsstr_l(Mixed, NeedleTrailOnly, CLocale)) == 1, "C trail-only substring offset\n");
    ok(errno == 7, "C substring errno %d\n", errno);

    errno = 7;
    ok(_mbschr_l(Dangling, 'z', Japanese) == NULL, "dangling chr result\n");
    ok(_mbsstr_l(Dangling, NeedleA, Japanese) == Dangling, "dangling A substring result\n");
    ok(errno == 7, "dangling errno %d\n", errno);

    _free_locale(Japanese);
    _free_locale(CLocale);
}
