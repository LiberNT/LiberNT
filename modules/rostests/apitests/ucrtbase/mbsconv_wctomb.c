/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for plain wide-character to multibyte conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

static void CheckWctomb(const char *Label,
                        wchar_t Input,
                        int ExpectedReturn,
                        int ExpectedErrno,
                        const unsigned char *ExpectedOutput,
                        size_t ExpectedOutputCount,
                        unsigned char ExpectedBoundary)
{
    char Output[8];
    int Return;
    size_t i;

    memset(Output, 0xcc, sizeof(Output));
    errno = 7;
    Return = wctomb(Output, Input);

    ok(Return == ExpectedReturn, "%s returned %d, expected %d\n", Label, Return, ExpectedReturn);
    ok(errno == ExpectedErrno, "%s errno=%d, expected %d\n", Label, errno, ExpectedErrno);
    for (i = 0; i < ExpectedOutputCount; ++i)
        ok((unsigned char)Output[i] == ExpectedOutput[i], "%s output %u was %02x, expected %02x\n",
           Label, (unsigned int)i, (unsigned char)Output[i], ExpectedOutput[i]);
    ok((unsigned char)Output[ExpectedOutputCount] == ExpectedBoundary,
       "%s output boundary was %02x, expected %02x\n",
       Label, (unsigned char)Output[ExpectedOutputCount], ExpectedBoundary);
}

static void CheckNullOutput(const char *Label, wchar_t Input)
{
    int Return;

    errno = 7;
    Return = wctomb(NULL, Input);
    ok(Return == 0, "%s returned %d, expected 0\n", Label, Return);
    ok(errno == 7, "%s errno=%d, expected 7\n", Label, errno);
}

static void CheckCommon(void)
{
    static const unsigned char Ascii[] = {0x41};
    static const unsigned char Nul[] = {0};

    CheckWctomb("ascii", L'A', 1, 7, Ascii, 1, 0xcc);
    CheckWctomb("nul", 0, 1, 7, Nul, 1, 0xcc);
    CheckNullOutput("null-output-ascii", L'A');
    CheckNullOutput("null-output-zero", 0);
}

static void TestC(void)
{
    static const unsigned char Latin[] = {0xe9};
    static const unsigned char Invalid[] = {0};

    ok(setlocale(LC_CTYPE, "C") != NULL, "failed to select C\n");
    CheckCommon();
    CheckWctomb("c-latin", 0x00e9, 1, 7, Latin, 1, 0xcc);
    CheckWctomb("c-euro", 0x20ac, -1, EILSEQ, Invalid, 1, 0xcc);
    CheckWctomb("c-surrogate", 0xd800, -1, EILSEQ, Invalid, 1, 0xcc);
}

static void TestUtf8(void)
{
    static const unsigned char Latin[] = {0xc3, 0xa9};
    static const unsigned char Euro[] = {0xe2, 0x82, 0xac};
    static const unsigned char Snowman[] = {0xe2, 0x98, 0x83};

    ok(setlocale(LC_CTYPE, ".UTF8") != NULL, "failed to select UTF-8\n");
    CheckCommon();
    CheckWctomb("utf8-latin", 0x00e9, 2, 7, Latin, 2, 0xcc);
    CheckWctomb("utf8-euro", 0x20ac, 3, 7, Euro, 3, 0xcc);
    CheckWctomb("utf8-snowman", 0x2603, 3, 7, Snowman, 3, 0xcc);
    CheckWctomb("utf8-surrogate", 0xd800, -1, EILSEQ, NULL, 0, 0xcc);
}

static void TestCp932(void)
{
    static const unsigned char Latin[] = {0x65};
    static const unsigned char Japanese[] = {0x82, 0xa0};
    static const unsigned char Invalid[] = {0x3f};

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "failed to select CP932\n");
    CheckCommon();
    CheckWctomb("cp932-latin", 0x00e9, 1, 7, Latin, 1, 0xcc);
    CheckWctomb("cp932-japanese", 0x3042, 2, 7, Japanese, 2, 0xcc);
    CheckWctomb("cp932-euro", 0x20ac, -1, EILSEQ, Invalid, 1, 0xcc);
    CheckWctomb("cp932-surrogate", 0xd800, -1, EILSEQ, Invalid, 1, 0xcc);
}

START_TEST(mbsconv_wctomb)
{
    TestC();
    TestUtf8();
    TestCp932();
    setlocale(LC_CTYPE, "C");
}
