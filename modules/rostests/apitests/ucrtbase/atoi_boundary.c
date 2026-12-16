/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test atoi/atol/atoll and 64-bit alias boundary conversion against Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <wchar.h>

typedef struct _ATOI_CASE
{
    const char *Name;
    const char *Text;
    unsigned int IValue;
    int IError;
    unsigned long LValue;
    int LError;
    unsigned long long LLValue;
    int LLError;
    unsigned int WIValue;
    int WIError;
    unsigned long long WLLValue;
    int WLError;
    unsigned long long I64Value;
    int I64Error;
    int I64End;
    unsigned long long U64Value;
    int U64Error;
    int U64End;
} ATOI_CASE;

/* Every expectation harvested from Windows 11.  Notable validated semantics:
   the no-endptr wrappers are not undefined at the boundary in practice:
   atoi/atol overflow clamps to the int range with ERANGE, atoll clamps to
   the long long range with ERANGE, and a negative input wraps modulo the
   unsigned width without setting errno, exactly like the strto family.
   atoi parses decimal only: a 0x prefix yields the single digit 0. */

static const ATOI_CASE Cases[] =
{
    { "zero", "0", 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 1, 0x0ULL, 0, 1 },
    { "dec", "42", 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 2, 0x2aULL, 0, 2 },
    { "neg", "-42", 0xffffffd6ULL, 0, 0xffffffd6ULL, 0, 0xffffffffffffffd6ULL, 0, 0xffffffd6ULL, 0, 0xffffffffffffffd6ULL, 0, 0xffffffffffffffd6ULL, 0, 3, 0xffffffffffffffd6ULL, 0, 3 },
    { "plus", "+42", 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 3, 0x2aULL, 0, 3 },
    { "spaces", "   42", 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 5, 0x2aULL, 0, 5 },
    { "tabnl", "\t\n\v\f\r 42", 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 8, 0x2aULL, 0, 8 },
    { "spacessign", "  -42", 0xffffffd6ULL, 0, 0xffffffd6ULL, 0, 0xffffffffffffffd6ULL, 0, 0xffffffd6ULL, 0, 0xffffffffffffffd6ULL, 0, 0xffffffffffffffd6ULL, 0, 5, 0xffffffffffffffd6ULL, 0, 5 },
    { "empty", "", 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0, 0x0ULL, 0, 0 },
    { "alpha", "abc", 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0, 0x0ULL, 0, 0 },
    { "alnum", "42abc", 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 2, 0x2aULL, 0, 2 },
    { "signonly", "+", 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0, 0x0ULL, 0, 0 },
    { "minusonly", "-", 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0, 0x0ULL, 0, 0 },
    { "hexprefix", "0x2a", 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 0x0ULL, 0, 1, 0x0ULL, 0, 1 },
    { "octprefix", "042", 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 0x2aULL, 0, 3, 0x2aULL, 0, 3 },
    { "intmax", "2147483647", 0x7fffffffULL, 0, 0x7fffffffULL, 0, 0x7fffffffULL, 0, 0x7fffffffULL, 0, 0x7fffffffULL, 0, 0x7fffffffULL, 0, 10, 0x7fffffffULL, 0, 10 },
    { "intmax1", "2147483648", 0x7fffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x80000000ULL, 0, 0x7fffffffULL, ERANGE, 0x80000000ULL, 0, 0x80000000ULL, 0, 10, 0x80000000ULL, 0, 10 },
    { "intmin", "-2147483648", 0x80000000ULL, 0, 0x80000000ULL, 0, 0xffffffff80000000ULL, 0, 0x80000000ULL, 0, 0xffffffff80000000ULL, 0, 0xffffffff80000000ULL, 0, 11, 0xffffffff80000000ULL, 0, 11 },
    { "intmin1", "-2147483649", 0x80000000ULL, ERANGE, 0x80000000ULL, ERANGE, 0xffffffff7fffffffULL, 0, 0x80000000ULL, ERANGE, 0xffffffff7fffffffULL, 0, 0xffffffff7fffffffULL, 0, 11, 0xffffffff7fffffffULL, 0, 11 },
    { "hugepos", "99999999999999999999999999", 0x7fffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 26, 0xffffffffffffffffULL, ERANGE, 26 },
    { "hugeneg", "-99999999999999999999999999", 0x80000000ULL, ERANGE, 0x80000000ULL, ERANGE, 0x8000000000000000ULL, ERANGE, 0x80000000ULL, ERANGE, 0x8000000000000000ULL, ERANGE, 0x8000000000000000ULL, ERANGE, 27, 0xffffffffffffffffULL, ERANGE, 27 },
    { "longmax1", "2147483648", 0x7fffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x80000000ULL, 0, 0x7fffffffULL, ERANGE, 0x80000000ULL, 0, 0x80000000ULL, 0, 10, 0x80000000ULL, 0, 10 },
    { "llmax", "9223372036854775807", 0x7fffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, 0, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, 0, 0x7fffffffffffffffULL, 0, 19, 0x7fffffffffffffffULL, 0, 19 },
    { "llmax1", "9223372036854775808", 0x7fffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 19, 0x8000000000000000ULL, 0, 19 },
    { "llmin", "-9223372036854775808", 0x80000000ULL, ERANGE, 0x80000000ULL, ERANGE, 0x8000000000000000ULL, 0, 0x80000000ULL, ERANGE, 0x8000000000000000ULL, 0, 0x8000000000000000ULL, 0, 20, 0x8000000000000000ULL, 0, 20 },
    { "llmin1", "-9223372036854775809", 0x80000000ULL, ERANGE, 0x80000000ULL, ERANGE, 0x8000000000000000ULL, ERANGE, 0x80000000ULL, ERANGE, 0x8000000000000000ULL, ERANGE, 0x8000000000000000ULL, ERANGE, 20, 0x7fffffffffffffffULL, 0, 20 },
    { "ullmax", "18446744073709551615", 0x7fffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 20, 0xffffffffffffffffULL, 0, 20 },
    { "ullmax1", "18446744073709551616", 0x7fffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 0x7fffffffffffffffULL, ERANGE, 20, 0xffffffffffffffffULL, ERANGE, 20 },
    { "ullneg1", "-1", 0xffffffffULL, 0, 0xffffffffULL, 0, 0xffffffffffffffffULL, 0, 0xffffffffULL, 0, 0xffffffffffffffffULL, 0, 0xffffffffffffffffULL, 0, 2, 0xffffffffffffffffULL, 0, 2 },
};

static void RunNarrow(const ATOI_CASE *Case)
{
    int IResult;
    long LResult;
    long long LLResult;
    int Error;

    errno = 0;
    IResult = atoi(Case->Text);
    Error = errno;
    ok((unsigned int)IResult == Case->IValue, "%s atoi value %x expected %x\n",
       Case->Name, (unsigned int)IResult, Case->IValue);
    ok(Error == Case->IError, "%s atoi errno %d expected %d\n", Case->Name, Error, Case->IError);

    errno = 0;
    LResult = atol(Case->Text);
    Error = errno;
    ok((unsigned long)LResult == Case->LValue, "%s atol value %lx expected %lx\n",
       Case->Name, (unsigned long)LResult, Case->LValue);
    ok(Error == Case->LError, "%s atol errno %d expected %d\n", Case->Name, Error, Case->LError);

    errno = 0;
    LLResult = atoll(Case->Text);
    Error = errno;
    ok((unsigned long long)LLResult == Case->LLValue, "%s atoll value %I64x expected %I64x\n",
       Case->Name, (unsigned long long)LLResult, Case->LLValue);
    ok(Error == Case->LLError, "%s atoll errno %d expected %d\n", Case->Name, Error, Case->LLError);
}

static void RunWide(const ATOI_CASE *Case)
{
    wchar_t Wide[128];
    size_t j;
    int IResult;
    long long LLResult;
    int Error;

    for (j = 0; Case->Text[j] != 0 && j < 120; ++j)
        Wide[j] = (unsigned char)Case->Text[j];
    Wide[j] = 0;

    errno = 0;
    IResult = _wtoi(Wide);
    Error = errno;
    ok((unsigned int)IResult == Case->WIValue, "%s _wtoi value %x expected %x\n",
       Case->Name, (unsigned int)IResult, Case->WIValue);
    ok(Error == Case->WIError, "%s _wtoi errno %d expected %d\n", Case->Name, Error, Case->WIError);

    errno = 0;
    LLResult = _wtoll(Wide);
    Error = errno;
    ok((unsigned long long)LLResult == Case->WLLValue, "%s _wtoll value %I64x expected %I64x\n",
       Case->Name, (unsigned long long)LLResult, Case->WLLValue);
    ok(Error == Case->WLError, "%s _wtoll errno %d expected %d\n", Case->Name, Error, Case->WLError);
}

static void RunAliases(const ATOI_CASE *Case)
{
    char *End = NULL;
    long long I64;
    unsigned long long U64;
    int Error;

    errno = 0;
    I64 = _strtoi64(Case->Text, &End, 10);
    Error = errno;
    ok((unsigned long long)I64 == Case->I64Value, "%s _strtoi64 value %I64x expected %I64x\n",
       Case->Name, (unsigned long long)I64, Case->I64Value);
    ok(Error == Case->I64Error, "%s _strtoi64 errno %d expected %d\n", Case->Name, Error, Case->I64Error);
    ok(End == Case->Text + Case->I64End, "%s _strtoi64 end %d expected %d\n",
       Case->Name, (int)(End - Case->Text), Case->I64End);

    errno = 0;
    End = NULL;
    U64 = _strtoui64(Case->Text, &End, 10);
    Error = errno;
    ok((unsigned long long)U64 == Case->U64Value, "%s _strtoui64 value %I64x expected %I64x\n",
       Case->Name, (unsigned long long)U64, Case->U64Value);
    ok(Error == Case->U64Error, "%s _strtoui64 errno %d expected %d\n", Case->Name, Error, Case->U64Error);
    ok(End == Case->Text + Case->U64End, "%s _strtoui64 end %d expected %d\n",
       Case->Name, (int)(End - Case->Text), Case->U64End);
}

START_TEST(atoi_boundary)
{
    size_t i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); ++i)
    {
        const ATOI_CASE *Case = &Cases[i];

        RunNarrow(Case);
        RunWide(Case);
        RunAliases(Case);
    }
}
