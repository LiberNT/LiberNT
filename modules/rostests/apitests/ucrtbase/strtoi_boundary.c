/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test strto-integer boundary conversion behavior against Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <wchar.h>

typedef struct _STRTOI_CASE
{
    const char *Name;
    const char *Text;
    int Base;
    unsigned long long Value;
    int Error;
    int End;
} STRTOI_CASE;

/* Every expectation in these tables was harvested from Windows 11: the exact
   value bits, the errno state and the end-pointer offset for each input.
   Notable validated semantics:
   - overflow and underflow clamp to the type range limit and set ERANGE;
   - a negative input to strtoul/strtoull wraps modulo the unsigned range
     without setting errno;
   - "0x" with no following hex digit fails the conversion completely:
     the end pointer stays at the input start, the leading zero is not
     consumed as an octal digit;
   - base 0 does not recognize a binary 0b prefix: "0b101" parses as the
     single digit 0;
   - a sign with no digits fails the conversion with end at the input start;
   - an invalid base invokes the invalid parameter handler (verified on
     Windows 11: the process is terminated), so no table row can pin it here.
   The wide mirror loops reuse these tables because wcstol/wcstoul/wcstoll/
   wcstoull matched the narrow results bit-for-bit on every harvested row. */

static const STRTOI_CASE LongCases[] =
{
    { "l_alnum", "42abc", 10, 0x2aULL, 0, 2 },
    { "l_alpha", "abc", 10, 0x0ULL, 0, 0 },
    { "l_b0bin", "0b101", 0, 0x0ULL, 0, 1 },
    { "l_b0dec", "42", 0, 0x2aULL, 0, 2 },
    { "l_b0hex", "0x2a", 0, 0x2aULL, 0, 4 },
    { "l_b0hexg", "0xg", 0, 0x0ULL, 0, 0 },
    { "l_b0hexnodigit", "0x", 0, 0x0ULL, 0, 0 },
    { "l_b0hexupper", "0X2A", 0, 0x2aULL, 0, 4 },
    { "l_b0oct", "042", 0, 0x22ULL, 0, 3 },
    { "l_b0oct8", "08", 0, 0x0ULL, 0, 1 },
    { "l_b0sign", "-0x2a", 0, 0xffffffd6ULL, 0, 5 },
    { "l_b0zero", "0", 0, 0x0ULL, 0, 1 },
    { "l_b16ff", "ff", 16, 0xffULL, 0, 2 },
    { "l_b16nodigit", "0x", 16, 0x0ULL, 0, 0 },
    { "l_b16plain", "2a", 16, 0x2aULL, 0, 2 },
    { "l_b16prefix", "0x2a", 16, 0x2aULL, 0, 4 },
    { "l_b16upper", "0X2A", 16, 0x2aULL, 0, 4 },
    { "l_b2", "101", 2, 0x5ULL, 0, 3 },
    { "l_b36", "z", 36, 0x23ULL, 0, 1 },
    { "l_b36max", "zz", 36, 0x50fULL, 0, 2 },
    { "l_b8", "777", 8, 0x1ffULL, 0, 3 },
    { "l_b8bad", "789", 8, 0x7ULL, 0, 1 },
    { "l_doubleminus", "--5", 10, 0x0ULL, 0, 0 },
    { "l_edge214748364", "2147483647", 10, 0x7fffffffULL, 0, 10 },
    { "l_edgehex", "0x7fffffff", 0, 0x7fffffffULL, 0, 10 },
    { "l_edgehex1", "0x80000000", 0, 0x7fffffffULL, ERANGE, 10 },
    { "l_edgehexneg", "-0x80000000", 0, 0x80000000ULL, 0, 11 },
    { "l_edgehexneg1", "-0x80000001", 0, 0x80000000ULL, ERANGE, 11 },
    { "l_empty", "", 10, 0x0ULL, 0, 0 },
    { "l_hugeneg", "-99999999999999999999999999", 10, 0x80000000ULL, ERANGE, 27 },
    { "l_hugepos", "99999999999999999999999999", 10, 0x7fffffffULL, ERANGE, 26 },
    { "l_longmax", "2147483647", 10, 0x7fffffffULL, 0, 10 },
    { "l_longmax1", "2147483648", 10, 0x7fffffffULL, ERANGE, 10 },
    { "l_longmin", "-2147483648", 10, 0x80000000ULL, 0, 11 },
    { "l_longmin1", "-2147483649", 10, 0x80000000ULL, ERANGE, 11 },
    { "l_minusonly", "-", 10, 0x0ULL, 0, 0 },
    { "l_negzero", "-0", 10, 0x0ULL, 0, 2 },
    { "l_plus", "+42", 10, 0x2aULL, 0, 3 },
    { "l_plusminus", "+-5", 10, 0x0ULL, 0, 0 },
    { "l_plusonly", "+", 10, 0x0ULL, 0, 0 },
    { "l_spacemid", "42 ", 10, 0x2aULL, 0, 2 },
    { "l_spaces", "   42", 10, 0x2aULL, 0, 5 },
    { "l_spacessign", "  -42", 10, 0xffffffd6ULL, 0, 5 },
    { "l_tabnl", "\t\n\v\f\r 42", 10, 0x2aULL, 0, 8 },
    { "l_zero", "0", 10, 0x0ULL, 0, 1 },
};

static const STRTOI_CASE UlongCases[] =
{
    { "ul_huge", "99999999999999999999999999", 10, 0xffffffffULL, ERANGE, 26 },
    { "ul_max", "4294967295", 10, 0xffffffffULL, 0, 10 },
    { "ul_max1", "4294967296", 10, 0xffffffffULL, ERANGE, 10 },
    { "ul_neg1", "-1", 10, 0xffffffffULL, 0, 2 },
    { "ul_neg2", "-2", 10, 0xfffffffeULL, 0, 2 },
    { "ul_negmax", "-4294967295", 10, 0x1ULL, 0, 11 },
    { "ul_negwrap", "-4294967296", 10, 0xffffffffULL, ERANGE, 11 },
};

static const STRTOI_CASE LLongCases[] =
{
    { "ll_hexmax", "0x7fffffffffffffff", 0, 0x7fffffffffffffffULL, 0, 18 },
    { "ll_hexover", "0x8000000000000000", 0, 0x7fffffffffffffffULL, ERANGE, 18 },
    { "ll_longmaxbits", "2147483648", 10, 0x80000000ULL, 0, 10 },
    { "ll_max", "9223372036854775807", 10, 0x7fffffffffffffffULL, 0, 19 },
    { "ll_max1", "9223372036854775808", 10, 0x7fffffffffffffffULL, ERANGE, 19 },
    { "ll_min", "-9223372036854775808", 10, 0x8000000000000000ULL, 0, 20 },
    { "ll_min1", "-9223372036854775809", 10, 0x8000000000000000ULL, ERANGE, 20 },
};

static const STRTOI_CASE ULLongCases[] =
{
    { "ull_max", "18446744073709551615", 10, 0xffffffffffffffffULL, 0, 20 },
    { "ull_max1", "18446744073709551616", 10, 0xffffffffffffffffULL, ERANGE, 20 },
    { "ull_neg1", "-1", 10, 0xffffffffffffffffULL, 0, 2 },
};

static void Runstrtol(void)
{
    size_t i;

    for (i = 0; i < sizeof(LongCases) / sizeof(LongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &LongCases[i];
        char *End = NULL;
        long Result;
        int Error;

        errno = 0;
        Result = strtol(Case->Text, &End, Case->Base);
        Error = errno;
        ok((unsigned long)Result == (unsigned long)Case->Value,
           "%s strtol value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long)Result, (unsigned long)(unsigned long)Case->Value);
        ok(Error == Case->Error, "%s strtol errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "%s strtol end %d expected %d\n",
           Case->Name, (int)(End - Case->Text), Case->End);
    }
}

static void Runwcstol(void)
{
    size_t i;

    for (i = 0; i < sizeof(LongCases) / sizeof(LongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &LongCases[i];
        wchar_t Wide[128];
        wchar_t *WEnd = NULL;
        long Result;
        int Error;
        size_t j;

        for (j = 0; Case->Text[j] != 0 && j < 120; ++j)
            Wide[j] = (unsigned char)Case->Text[j];
        Wide[j] = 0;

        errno = 0;
        Result = wcstol(Wide, &WEnd, Case->Base);
        Error = errno;
        ok((unsigned long)Result == (unsigned long)Case->Value,
           "%s wcstol value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long)Result, (unsigned long)(unsigned long)Case->Value);
        ok(Error == Case->Error, "%s wcstol errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(WEnd == Wide + Case->End, "%s wcstol end %d expected %d\n",
           Case->Name, (int)(WEnd - Wide), Case->End);
    }
}

static void Runstrtoul(void)
{
    size_t i;

    for (i = 0; i < sizeof(UlongCases) / sizeof(UlongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &UlongCases[i];
        char *End = NULL;
        unsigned long Result;
        int Error;

        errno = 0;
        Result = strtoul(Case->Text, &End, Case->Base);
        Error = errno;
        ok((unsigned long)Result == (unsigned long)Case->Value,
           "%s strtoul value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long)Result, (unsigned long)(unsigned long)Case->Value);
        ok(Error == Case->Error, "%s strtoul errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "%s strtoul end %d expected %d\n",
           Case->Name, (int)(End - Case->Text), Case->End);
    }
}

static void Runwcstoul(void)
{
    size_t i;

    for (i = 0; i < sizeof(UlongCases) / sizeof(UlongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &UlongCases[i];
        wchar_t Wide[128];
        wchar_t *WEnd = NULL;
        unsigned long Result;
        int Error;
        size_t j;

        for (j = 0; Case->Text[j] != 0 && j < 120; ++j)
            Wide[j] = (unsigned char)Case->Text[j];
        Wide[j] = 0;

        errno = 0;
        Result = wcstoul(Wide, &WEnd, Case->Base);
        Error = errno;
        ok((unsigned long)Result == (unsigned long)Case->Value,
           "%s wcstoul value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long)Result, (unsigned long)(unsigned long)Case->Value);
        ok(Error == Case->Error, "%s wcstoul errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(WEnd == Wide + Case->End, "%s wcstoul end %d expected %d\n",
           Case->Name, (int)(WEnd - Wide), Case->End);
    }
}

static void Runstrtoll(void)
{
    size_t i;

    for (i = 0; i < sizeof(LLongCases) / sizeof(LLongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &LLongCases[i];
        char *End = NULL;
        long long Result;
        int Error;

        errno = 0;
        Result = strtoll(Case->Text, &End, Case->Base);
        Error = errno;
        ok((unsigned long long)Result == (unsigned long long)Case->Value,
           "%s strtoll value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long long)Result, (unsigned long)(unsigned long long)Case->Value);
        ok(Error == Case->Error, "%s strtoll errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "%s strtoll end %d expected %d\n",
           Case->Name, (int)(End - Case->Text), Case->End);
    }
}

static void Runwcstoll(void)
{
    size_t i;

    for (i = 0; i < sizeof(LLongCases) / sizeof(LLongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &LLongCases[i];
        wchar_t Wide[128];
        wchar_t *WEnd = NULL;
        long long Result;
        int Error;
        size_t j;

        for (j = 0; Case->Text[j] != 0 && j < 120; ++j)
            Wide[j] = (unsigned char)Case->Text[j];
        Wide[j] = 0;

        errno = 0;
        Result = wcstoll(Wide, &WEnd, Case->Base);
        Error = errno;
        ok((unsigned long long)Result == (unsigned long long)Case->Value,
           "%s wcstoll value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long long)Result, (unsigned long)(unsigned long long)Case->Value);
        ok(Error == Case->Error, "%s wcstoll errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(WEnd == Wide + Case->End, "%s wcstoll end %d expected %d\n",
           Case->Name, (int)(WEnd - Wide), Case->End);
    }
}

static void Runstrtoull(void)
{
    size_t i;

    for (i = 0; i < sizeof(ULLongCases) / sizeof(ULLongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &ULLongCases[i];
        char *End = NULL;
        unsigned long long Result;
        int Error;

        errno = 0;
        Result = strtoull(Case->Text, &End, Case->Base);
        Error = errno;
        ok((unsigned long long)Result == (unsigned long long)Case->Value,
           "%s strtoull value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long long)Result, (unsigned long)(unsigned long long)Case->Value);
        ok(Error == Case->Error, "%s strtoull errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "%s strtoull end %d expected %d\n",
           Case->Name, (int)(End - Case->Text), Case->End);
    }
}

static void Runwcstoull(void)
{
    size_t i;

    for (i = 0; i < sizeof(ULLongCases) / sizeof(ULLongCases[0]); ++i)
    {
        const STRTOI_CASE *Case = &ULLongCases[i];
        wchar_t Wide[128];
        wchar_t *WEnd = NULL;
        unsigned long long Result;
        int Error;
        size_t j;

        for (j = 0; Case->Text[j] != 0 && j < 120; ++j)
            Wide[j] = (unsigned char)Case->Text[j];
        Wide[j] = 0;

        errno = 0;
        Result = wcstoull(Wide, &WEnd, Case->Base);
        Error = errno;
        ok((unsigned long long)Result == (unsigned long long)Case->Value,
           "%s wcstoull value %lx expected %lx\n", Case->Name,
           (unsigned long)(unsigned long long)Result, (unsigned long)(unsigned long long)Case->Value);
        ok(Error == Case->Error, "%s wcstoull errno %d expected %d\n", Case->Name, Error, Case->Error);
        ok(WEnd == Wide + Case->End, "%s wcstoull end %d expected %d\n",
           Case->Name, (int)(WEnd - Wide), Case->End);
    }
}

START_TEST(strtoi_boundary)
{
    Runstrtol();
    Runwcstol();
    Runstrtoul();
    Runwcstoul();
    Runstrtoll();
    Runwcstoll();
    Runstrtoull();
    Runwcstoull();
}
