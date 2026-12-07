/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbscat
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

static int TestCase;

static void
CheckCat(const unsigned char *Initial, const unsigned char *Source,
         const unsigned char *Expected, size_t ExpectedLength)
{
    unsigned char Buffer[32];
    unsigned char *Result;
    int CaseNo = ++TestCase;

    memset(Buffer, 0xa5, sizeof(Buffer));
    memcpy(Buffer, Initial, strlen((const char *)Initial) + 1);
    errno = 0xdead;
    Result = _mbscat(Buffer, Source);
    ok(Result == Buffer, "case %d result %p, expected %p\n", CaseNo, Result, Buffer);
    ok(memcmp(Buffer, Expected, ExpectedLength + 1) == 0,
       "case %d bytes differ\n", CaseNo);
    ok(strlen((const char *)Buffer) == ExpectedLength,
       "case %d length %d, expected %d\n", CaseNo, (int)strlen((const char *)Buffer), (int)ExpectedLength);
    ok(errno == 0xdead, "case %d errno %d, expected preserved\n", CaseNo, errno);
}

static void
RunCases(void)
{
    static const unsigned char Empty[] = "";
    static const unsigned char Ascii[] = "ab";
    static const unsigned char Xy[] = "xy";
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char Pair2[] = { 0x82, 0xa1, 0x00 };
    static const unsigned char LeadEnd[] = { 'a', 0x82, 0x00 };
    static const unsigned char LeadStart[] = { 0x82, 'x', 0x00 };
    static const unsigned char ExpectAscii[] = "abxy";
    static const unsigned char ExpectPair[] = { 0x82, 0xa0, 0x82, 0xa1, 0x00 };
    static const unsigned char ExpectLeadEnd[] = { 'a', 0x82, 'x', 'y', 0x00 };
    static const unsigned char ExpectLeadStart[] = { 'a', 'b', 0x82, 'x', 0x00 };

    CheckCat(Empty, Empty, Empty, 0);
    CheckCat(Empty, Xy, Xy, 2);
    CheckCat(Ascii, Empty, Ascii, 2);
    CheckCat(Ascii, Xy, ExpectAscii, 4);
    CheckCat(Pair, Pair2, ExpectPair, 4);
    CheckCat(LeadEnd, Xy, ExpectLeadEnd, 4);
    CheckCat(Ascii, LeadStart, ExpectLeadStart, 4);
}

START_TEST(_mbscat)
{
    ok(setlocale(LC_CTYPE, "C") != NULL, "setlocale C failed\n");
    RunCases();
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    RunCases();
    setlocale(LC_CTYPE, "C");
}
