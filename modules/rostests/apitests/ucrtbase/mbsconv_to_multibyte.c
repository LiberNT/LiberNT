/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for plain wide-to-multibyte string conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

static unsigned int InvalidCalls;

static void __cdecl CountInvalid(const wchar_t *Expression,
                                 const wchar_t *Function,
                                 const wchar_t *File,
                                 unsigned int Line,
                                 uintptr_t Reserved)
{
    ++InvalidCalls;
}

static void CheckMultibyteResult(const char *Label,
                                 const wchar_t *Input,
                                 size_t Count,
                                 int NullOutput,
                                 int ExpectedReturn,
                                 int ExpectedErrno,
                                 int ExpectedHandlerCalls,
                                 const unsigned char *ExpectedOutput,
                                 size_t ExpectedOutputCount)
{
    char Output[16];
    size_t Return;
    size_t i;

    memset(Output, 0xcc, sizeof(Output));
    InvalidCalls = 0;
    errno = 7;
    Return = wcstombs(NullOutput ? NULL : Output, Input, Count);

    ok((int)Return == ExpectedReturn, "%s returned %d, expected %d\n",
       Label, (int)Return, ExpectedReturn);
    ok(errno == ExpectedErrno, "%s errno=%d, expected %d\n", Label, errno, ExpectedErrno);
    ok(InvalidCalls == (unsigned int)ExpectedHandlerCalls,
       "%s invalid handler calls=%u, expected %d\n", Label, InvalidCalls, ExpectedHandlerCalls);

    if (!NullOutput && ExpectedOutput != NULL)
    {
        for (i = 0; i < ExpectedOutputCount; ++i)
            ok((unsigned char)Output[i] == ExpectedOutput[i], "%s output %u was %02x, expected %02x\n",
               Label, (unsigned int)i, (unsigned char)Output[i], ExpectedOutput[i]);
        ok((unsigned char)Output[ExpectedOutputCount] == 0xcc, "%s output boundary %u was %02x\n",
           Label, (unsigned int)ExpectedOutputCount, (unsigned char)Output[ExpectedOutputCount]);
    }
}

static void CheckNoWrite(const char *Label, const wchar_t *Input, size_t Count, int ExpectedReturn)
{
    static const unsigned char Untouched[12] = {0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc};
    CheckMultibyteResult(Label, Input, Count, 0, ExpectedReturn, 7, 0, Untouched, 12);
}

static void CheckCommon(const char *LocaleName)
{
    static const wchar_t Ascii[] = L"abc";
    static const wchar_t Empty[] = L"";
    static const unsigned char AsciiTerminated[] = {'a', 'b', 'c', 0};
    static const unsigned char AsciiTruncated[] = {'a', 'b', 'c'};
    static const unsigned char EmptyOutput[] = {0};

    ok(setlocale(LC_CTYPE, LocaleName) != NULL, "failed to select %s\n", LocaleName);

    CheckMultibyteResult("query-zero", Ascii, 0, 1, 3, 7, 0, NULL, 0);
    CheckMultibyteResult("query-count", Ascii, 2, 1, 3, 7, 0, NULL, 0);
    CheckMultibyteResult("ascii-terminated", Ascii, 4, 0, 3, 7, 0, AsciiTerminated, 4);
    CheckMultibyteResult("ascii-truncated", Ascii, 3, 0, 3, 7, 0, AsciiTruncated, 3);
    CheckNoWrite("ascii-zero-count", Ascii, 0, 0);
    CheckMultibyteResult("empty", Empty, 4, 0, 0, 7, 0, EmptyOutput, 1);
    CheckNoWrite("null-source-zero", NULL, 0, 0);
    CheckMultibyteResult("null-source", NULL, 1, 0, -1, EINVAL, 1, NULL, 0);
}

static void TestC(void)
{
    static const wchar_t Latin[] = {0x00e9, 0};
    static const wchar_t Mixed[] = {L'A', 0x00e9, 0x20ac, 0};
    static const wchar_t Surrogate[] = {0xd800, 0};
    static const unsigned char LatinOutput[] = {0xe9, 0};

    CheckCommon("C");
    CheckMultibyteResult("c-latin", Latin, 2, 0, 1, 7, 0, LatinOutput, 2);
    CheckMultibyteResult("c-unrepresentable", Mixed, 12, 0, -1, EILSEQ, 0, NULL, 0);
    CheckMultibyteResult("c-surrogate", Surrogate, 12, 0, -1, EILSEQ, 0, NULL, 0);
}

static void TestUtf8(void)
{
    static const wchar_t Mixed[] = {L'A', 0x00e9, 0x20ac, 0};
    static const wchar_t Snowman[] = {0x2603, 0};
    static const wchar_t Surrogate[] = {0xd800, 0};
    static const unsigned char MixedOutput[] = {0x41, 0xc3, 0xa9, 0xe2, 0x82, 0xac, 0};
    static const unsigned char SnowmanOutput[] = {0xe2, 0x98, 0x83, 0};

    CheckCommon(".UTF8");
    CheckMultibyteResult("utf8-mixed", Mixed, 12, 0, 6, 7, 0, MixedOutput, 7);
    CheckMultibyteResult("utf8-snowman", Snowman, 12, 0, 3, 7, 0, SnowmanOutput, 4);
    CheckMultibyteResult("utf8-surrogate", Surrogate, 12, 0, -1, EILSEQ, 0, NULL, 0);
}

static void TestCp932(void)
{
    static const wchar_t Latin[] = {0x00e9, 0};
    static const wchar_t Japanese[] = {0x3042, L'A', 0};
    static const wchar_t Mixed[] = {L'A', 0x00e9, 0x20ac, 0};
    static const unsigned char LatinOutput[] = {0x65, 0};
    static const unsigned char JapaneseOutput[] = {0x82, 0xa0, 0x41, 0};

    CheckCommon("Japanese_Japan.932");
    CheckMultibyteResult("cp932-latin", Latin, 4, 0, 1, 7, 0, LatinOutput, 2);
    CheckMultibyteResult("cp932-japanese", Japanese, 8, 0, 3, 7, 0, JapaneseOutput, 4);
    CheckMultibyteResult("cp932-unrepresentable", Mixed, 12, 0, -1, EILSEQ, 0, NULL, 0);
}

START_TEST(mbsconv_to_multibyte)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(CountInvalid);

    TestC();
    TestUtf8();
    TestCp932();
    setlocale(LC_CTYPE, "C");
    _set_invalid_parameter_handler(OldHandler);
}
