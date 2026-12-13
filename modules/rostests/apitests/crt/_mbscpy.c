/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbscpy
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

static int TestCase;

static void
CheckCopy(const unsigned char *Source, size_t ExpectedLength)
{
    unsigned char Buffer[32];
    unsigned char *Result;
    int CaseNo = ++TestCase;

    memset(Buffer, 0xa5, sizeof(Buffer));
    errno = 0xdead;
    Result = _mbscpy(Buffer, Source);
    ok(Result == Buffer, "case %d result %p, expected %p\n", CaseNo, Result, Buffer);
    ok(memcmp(Buffer, Source, ExpectedLength + 1) == 0,
       "case %d bytes differ\n", CaseNo);
    ok(strlen((const char *)Buffer) == ExpectedLength,
       "case %d length %d, expected %d\n", CaseNo, (int)strlen((const char *)Buffer), (int)ExpectedLength);
    ok(errno == 0xdead, "case %d errno %d, expected preserved\n", CaseNo, errno);
}

static void
RunCases(void)
{
    static const unsigned char Empty[] = "";
    static const unsigned char Ascii[] = "abx";
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char Mixed[] = { 'a', 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char LeadEnd[] = { 'a', 0x82, 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 'x', 0x00 };

    CheckCopy(Empty, 0);
    CheckCopy(Ascii, 3);
    CheckCopy(Pair, 2);
    CheckCopy(Mixed, 4);
    CheckCopy(LeadEnd, 2);
    CheckCopy(Invalid, 3);
}

START_TEST(_mbscpy)
{
    ok(setlocale(LC_CTYPE, "C") != NULL, "setlocale C failed\n");
    RunCases();
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    RunCases();
    setlocale(LC_CTYPE, "C");
}
