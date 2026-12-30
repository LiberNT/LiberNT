/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _swab
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>

#define SIZE 16
#define FILL 0xa5

static int TestCase;

static void
CheckCase(int Length, const unsigned char *Expected)
{
    unsigned char Source[SIZE] =
        { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p' };
    unsigned char Dest[SIZE];
    int CaseNo = ++TestCase;
    int i;

    memset(Dest, FILL, sizeof(Dest));
    _swab((char *)Source, (char *)Dest, Length);
    ok(memcmp(Dest, Expected, SIZE) == 0,
       "case %d len %d dest %02x %02x %02x %02x %02x %02x, expected %02x %02x %02x %02x %02x %02x\n",
       CaseNo, Length,
       Dest[0], Dest[1], Dest[2], Dest[3], Dest[4], Dest[5],
       Expected[0], Expected[1], Expected[2], Expected[3], Expected[4], Expected[5]);
    trace("case %d len %d dest", CaseNo, Length);
    for (i = 0; i < 8; i++)
        trace(" %02x", Dest[i]);
    trace("\n");
}

static void
FillExpected(unsigned char *Expected, const char *Bytes)
{
    memset(Expected, FILL, SIZE);
    memcpy(Expected, Bytes, strlen(Bytes));
}

START_TEST(_swab)
{
    unsigned char Expected[SIZE];
    unsigned char InPlace[SIZE] = "abcdefghijklmno";

    FillExpected(Expected, "");
    CheckCase(-2, Expected);
    CheckCase(-1, Expected);
    CheckCase(0, Expected);
    CheckCase(1, Expected);

    FillExpected(Expected, "ba");
    CheckCase(2, Expected);
    CheckCase(3, Expected);

    FillExpected(Expected, "badc");
    CheckCase(4, Expected);
    CheckCase(5, Expected);

    FillExpected(Expected, "badcfehgjilknm");
    CheckCase(15, Expected);

    memcpy(Expected, "badcfehgjilknmpo", SIZE);
    CheckCase(16, Expected);

    _swab((char *)InPlace, (char *)InPlace, 4);
    ok(memcmp(InPlace, "badcefghijklmno", SIZE) == 0,
       "in-place first bytes %02x %02x %02x %02x\n",
       InPlace[0], InPlace[1], InPlace[2], InPlace[3]);
}
