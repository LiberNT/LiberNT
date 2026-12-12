/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for plain multibyte-to-wide string conversion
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

static void CheckWideResult(const char *Label,
                            const char *Input,
                            size_t Count,
                            int NullOutput,
                            int ExpectedReturn,
                            int ExpectedErrno,
                            int ExpectedHandlerCalls,
                            const wchar_t *ExpectedOutput,
                            size_t ExpectedOutputCount)
{
    wchar_t Output[8];
    size_t Return;
    size_t i;

    memset(Output, 0xcc, sizeof(Output));
    InvalidCalls = 0;
    errno = 7;
    Return = mbstowcs(NullOutput ? NULL : Output, Input, Count);

    ok((int)Return == ExpectedReturn, "%s returned %d, expected %d\n",
       Label, (int)Return, ExpectedReturn);
    ok(errno == ExpectedErrno, "%s errno=%d, expected %d\n", Label, errno, ExpectedErrno);
    ok(InvalidCalls == (unsigned int)ExpectedHandlerCalls,
       "%s invalid handler calls=%u, expected %d\n", Label, InvalidCalls, ExpectedHandlerCalls);

    if (!NullOutput && ExpectedOutput != NULL)
    {
        for (i = 0; i < ExpectedOutputCount; ++i)
            ok(Output[i] == ExpectedOutput[i], "%s output %u was %04x, expected %04x\n",
               Label, (unsigned int)i, (unsigned int)Output[i], (unsigned int)ExpectedOutput[i]);
        ok(Output[ExpectedOutputCount] == 0xcccc, "%s output boundary %u was %04x\n",
           Label, (unsigned int)ExpectedOutputCount, (unsigned int)Output[ExpectedOutputCount]);
    }
}

static void CheckNoWrite(const char *Label, const char *Input, size_t Count, int ExpectedReturn)
{
    static const wchar_t Untouched[4] = {0xcccc, 0xcccc, 0xcccc, 0xcccc};
    CheckWideResult(Label, Input, Count, 0, ExpectedReturn, 7, 0, Untouched, 4);
}

static void CheckCommon(const char *LocaleName)
{
    static const wchar_t AsciiTerminated[] = {L'a', L'b', L'c', 0};
    static const wchar_t AsciiTruncated[] = {L'a', L'b', L'c'};
    static const wchar_t EmptyOutput[] = {0};
    static const wchar_t NullInvalidOutput[] = {0};

    ok(setlocale(LC_CTYPE, LocaleName) != NULL, "failed to select %s\n", LocaleName);

    CheckWideResult("query-zero", "abc", 0, 1, 3, 7, 0, NULL, 0);
    CheckWideResult("query-count", "abc", 2, 1, 3, 7, 0, NULL, 0);
    CheckWideResult("ascii-terminated", "abc", 4, 0, 3, 7, 0, AsciiTerminated, 4);
    CheckWideResult("ascii-truncated", "abc", 3, 0, 3, 7, 0, AsciiTruncated, 3);
    CheckNoWrite("ascii-zero-count", "abc", 0, 0);
    CheckWideResult("empty", "", 4, 0, 0, 7, 0, EmptyOutput, 1);
    CheckNoWrite("null-source-zero", NULL, 0, 0);
    CheckWideResult("null-source", NULL, 1, 0, -1, EINVAL, 1, NullInvalidOutput, 1);
}

static void TestC(void)
{
    static const wchar_t ByteTerminated[] = {L'A', 0x00e2, 0x0082, 0x00ac};
    static const wchar_t HighByteTerminated[] = {L'A', 0x00ff, 0};

    CheckCommon("C");
    CheckWideResult("c-byte-sequence", "A\xe2\x82\xac", 4, 0, 4, 7, 0, ByteTerminated, 4);
    CheckWideResult("c-high-byte", "A\xff", 4, 0, 2, 7, 0, HighByteTerminated, 3);
}

static void TestUtf8(void)
{
    static const wchar_t EuroTerminated[] = {L'A', 0x20ac, 0};

    CheckCommon(".UTF8");
    CheckWideResult("utf8-euro", "A\xe2\x82\xac", 4, 0, 2, 7, 0, EuroTerminated, 3);
    CheckWideResult("utf8-invalid", "A\xff", 4, 0, -1, EILSEQ, 0, NULL, 0);
    CheckWideResult("utf8-truncated", "A\xc3", 4, 0, -1, EILSEQ, 0, NULL, 0);
}

static void TestCp932(void)
{
    static const wchar_t Cp932Terminated[] = {L'A', 0x7ac4, 0xff6c, 0};

    CheckCommon("Japanese_Japan.932");
    CheckWideResult("cp932-sequence", "A\xe2\x82\xac", 4, 0, 3, 7, 0, Cp932Terminated, 4);
    CheckWideResult("cp932-invalid", "A\xff", 4, 0, -1, EILSEQ, 0, NULL, 0);
}

START_TEST(mbsconv_to_wide)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(CountInvalid);

    TestC();
    TestUtf8();
    TestCp932();
    setlocale(LC_CTYPE, "C");
    _set_invalid_parameter_handler(OldHandler);
}
