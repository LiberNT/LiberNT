/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test numeric string conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

typedef struct _NUMERIC_CASE
{
    const char *Text;
    int Base;
} NUMERIC_CASE;

static const NUMERIC_CASE SyntaxCases[] =
{
    { "", 10 },
    { "abc", 10 },
    { " \t\r\n42", 10 },
    { "+42", 10 },
    { "-42", 10 },
    { "42abc", 10 },
    { "010", 0 },
    { "08", 0 },
    { "0x10", 0 },
    { "0Xff", 0 },
    { "-0x10", 0 },
    { "0x", 0 },
    { "0xg", 0 },
    { "0xff", 16 },
    { "102", 2 },
    { "zZ", 36 },
    { "0", 0 },
    { "0x0", 0 },
    { "+", 10 },
    { "-", 10 },
    { "--1", 10 },
    { "0b101", 0 },
    { " \t", 10 },
    { "+ 1", 10 },
};

static const NUMERIC_CASE Signed32Cases[] =
{
    { "2147483647!", 10 },
    { "2147483648!", 10 },
    { "-2147483648!", 10 },
    { "-2147483649!", 10 },
    { "0x7fffffff!", 0 },
    { "0x80000000!", 0 },
    { "-0x80000000!", 0 },
    { "999999999999999999999999!", 10 },
};

static const NUMERIC_CASE Unsigned32Cases[] =
{
    { "4294967295!", 10 },
    { "4294967296!", 10 },
    { "-1!", 10 },
    { "-4294967295!", 10 },
    { "-4294967296!", 10 },
    { "0xffffffff!", 0 },
    { "0x100000000!", 0 },
    { "999999999999999999999999!", 10 },
};

static const NUMERIC_CASE Signed64Cases[] =
{
    { "9223372036854775807!", 10 },
    { "9223372036854775808!", 10 },
    { "-9223372036854775808!", 10 },
    { "-9223372036854775809!", 10 },
    { "0x7fffffffffffffff!", 0 },
    { "0x8000000000000000!", 0 },
    { "-0x8000000000000000!", 0 },
    { "999999999999999999999999999999!", 10 },
};

static const NUMERIC_CASE Unsigned64Cases[] =
{
    { "18446744073709551615!", 10 },
    { "18446744073709551616!", 10 },
    { "-1!", 10 },
    { "-18446744073709551615!", 10 },
    { "-18446744073709551616!", 10 },
    { "0xffffffffffffffff!", 0 },
    { "0x10000000000000000!", 0 },
    { "999999999999999999999999999999!", 10 },
};


static int IsWideFunction(int Function)
{
    return (Function >= 4 && Function <= 7) || Function >= 10;
}

static void WideCopy(wchar_t *Out, const char *In)
{
    while ((*Out++ = (unsigned char)*In++) != 0)
    {
    }
}

static unsigned long long Bits32(long Value)
{
    return (unsigned long long)(unsigned long)Value;
}

static unsigned long long Bits64(long long Value)
{
    return (unsigned long long)Value;
}

static int EndOffset8(const char *Text, const char *End, int NullEnd)
{
    if (NullEnd)
        return -2;
    if (!End)
        return -1;
    if (!Text)
        return -3;
    return (int)(End - Text);
}

static int EndOffsetW(const wchar_t *Text, const wchar_t *End, int NullEnd)
{
    if (NullEnd)
        return -2;
    if (!End)
        return -1;
    if (!Text)
        return -3;
    return (int)(End - Text);
}

static unsigned long long CallNarrow(int Function, const char *Text, char **End, int Base, int NullEnd, _locale_t Locale, int UseLocale)
{
    char **UseEnd = NullEnd ? NULL : End;

    switch (Function + (UseLocale ? 20 : 0))
    {
        case 0: return Bits32(strtol(Text, UseEnd, Base));
        case 1: return (unsigned long long)(unsigned long)strtoul(Text, UseEnd, Base);
        case 2: return Bits64(strtoll(Text, UseEnd, Base));
        case 3: return (unsigned long long)strtoull(Text, UseEnd, Base);
        case 8: return (unsigned long long)(unsigned __int64)_strtoi64(Text, UseEnd, Base);
        case 9: return (unsigned long long)_strtoui64(Text, UseEnd, Base);
        case 20: return Bits32(_strtol_l(Text, UseEnd, Base, Locale));
        case 21: return (unsigned long long)(unsigned long)_strtoul_l(Text, UseEnd, Base, Locale);
        case 22: return Bits64(_strtoll_l(Text, UseEnd, Base, Locale));
        case 23: return (unsigned long long)_strtoull_l(Text, UseEnd, Base, Locale);
        case 28: return (unsigned long long)(unsigned __int64)_strtoi64_l(Text, UseEnd, Base, Locale);
        case 29: return (unsigned long long)_strtoui64_l(Text, UseEnd, Base, Locale);
    }
    return 0;
}

static unsigned long long CallWide(int Function, const wchar_t *Text, wchar_t **End, int Base, int NullEnd, _locale_t Locale, int UseLocale)
{
    wchar_t **UseEnd = NullEnd ? NULL : End;

    switch (Function + (UseLocale ? 20 : 0))
    {
        case 4: return Bits32(wcstol(Text, UseEnd, Base));
        case 5: return (unsigned long long)(unsigned long)wcstoul(Text, UseEnd, Base);
        case 6: return Bits64(wcstoll(Text, UseEnd, Base));
        case 7: return (unsigned long long)wcstoull(Text, UseEnd, Base);
        case 10: return (unsigned long long)(unsigned __int64)_wcstoi64(Text, UseEnd, Base);
        case 11: return (unsigned long long)_wcstoui64(Text, UseEnd, Base);
        case 24: return Bits32(_wcstol_l(Text, UseEnd, Base, Locale));
        case 25: return (unsigned long long)(unsigned long)_wcstoul_l(Text, UseEnd, Base, Locale);
        case 26: return Bits64(_wcstoll_l(Text, UseEnd, Base, Locale));
        case 27: return (unsigned long long)_wcstoull_l(Text, UseEnd, Base, Locale);
        case 30: return (unsigned long long)(unsigned __int64)_wcstoi64_l(Text, UseEnd, Base, Locale);
        case 31: return (unsigned long long)_wcstoui64_l(Text, UseEnd, Base, Locale);
    }
    return 0;
}

typedef struct _NUMERIC_EXPECTED
{
    unsigned long long Value;
    int Error;
    int Offset;
    unsigned Handlers;
} NUMERIC_EXPECTED;

static const NUMERIC_EXPECTED SyntaxExpected[12][24] =
{
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0x00000000fffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0x00000000fffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0x00000000fffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0x00000000fffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
        {0x0000000000000008ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000010ULL,7,4,0},
        {0x00000000000000ffULL,7,4,0},
        {0xfffffffffffffff0ULL,7,5,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000000000ffULL,7,4,0},
        {0x0000000000000002ULL,7,2,0},
        {0x000000000000050fULL,7,2,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,1,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
    },
};
static const NUMERIC_EXPECTED Signed32Expected[2][8] =
{
    {
        {0x000000007fffffffULL,7,10,0},
        {0x000000007fffffffULL,34,10,0},
        {0x0000000080000000ULL,7,11,0},
        {0x0000000080000000ULL,34,11,0},
        {0x000000007fffffffULL,7,10,0},
        {0x000000007fffffffULL,34,10,0},
        {0x0000000080000000ULL,7,11,0},
        {0x000000007fffffffULL,34,24,0},
    },
    {
        {0x000000007fffffffULL,7,10,0},
        {0x000000007fffffffULL,34,10,0},
        {0x0000000080000000ULL,7,11,0},
        {0x0000000080000000ULL,34,11,0},
        {0x000000007fffffffULL,7,10,0},
        {0x000000007fffffffULL,34,10,0},
        {0x0000000080000000ULL,7,11,0},
        {0x000000007fffffffULL,34,24,0},
    },
};static const NUMERIC_EXPECTED Unsigned32Expected[2][8] =
{
    {
        {0x00000000ffffffffULL,7,10,0},
        {0x00000000ffffffffULL,34,10,0},
        {0x00000000ffffffffULL,7,2,0},
        {0x0000000000000001ULL,7,11,0},
        {0x00000000ffffffffULL,34,11,0},
        {0x00000000ffffffffULL,7,10,0},
        {0x00000000ffffffffULL,34,11,0},
        {0x00000000ffffffffULL,34,24,0},
    },
    {
        {0x00000000ffffffffULL,7,10,0},
        {0x00000000ffffffffULL,34,10,0},
        {0x00000000ffffffffULL,7,2,0},
        {0x0000000000000001ULL,7,11,0},
        {0x00000000ffffffffULL,34,11,0},
        {0x00000000ffffffffULL,7,10,0},
        {0x00000000ffffffffULL,34,11,0},
        {0x00000000ffffffffULL,34,24,0},
    },
};static const NUMERIC_EXPECTED Signed64Expected[4][8] =
{
    {
        {0x7fffffffffffffffULL,7,19,0},
        {0x7fffffffffffffffULL,34,19,0},
        {0x8000000000000000ULL,7,20,0},
        {0x8000000000000000ULL,34,20,0},
        {0x7fffffffffffffffULL,7,18,0},
        {0x7fffffffffffffffULL,34,18,0},
        {0x8000000000000000ULL,7,19,0},
        {0x7fffffffffffffffULL,34,30,0},
    },
    {
        {0x7fffffffffffffffULL,7,19,0},
        {0x7fffffffffffffffULL,34,19,0},
        {0x8000000000000000ULL,7,20,0},
        {0x8000000000000000ULL,34,20,0},
        {0x7fffffffffffffffULL,7,18,0},
        {0x7fffffffffffffffULL,34,18,0},
        {0x8000000000000000ULL,7,19,0},
        {0x7fffffffffffffffULL,34,30,0},
    },
    {
        {0x7fffffffffffffffULL,7,19,0},
        {0x7fffffffffffffffULL,34,19,0},
        {0x8000000000000000ULL,7,20,0},
        {0x8000000000000000ULL,34,20,0},
        {0x7fffffffffffffffULL,7,18,0},
        {0x7fffffffffffffffULL,34,18,0},
        {0x8000000000000000ULL,7,19,0},
        {0x7fffffffffffffffULL,34,30,0},
    },
    {
        {0x7fffffffffffffffULL,7,19,0},
        {0x7fffffffffffffffULL,34,19,0},
        {0x8000000000000000ULL,7,20,0},
        {0x8000000000000000ULL,34,20,0},
        {0x7fffffffffffffffULL,7,18,0},
        {0x7fffffffffffffffULL,34,18,0},
        {0x8000000000000000ULL,7,19,0},
        {0x7fffffffffffffffULL,34,30,0},
    },
};static const NUMERIC_EXPECTED Unsigned64Expected[4][8] =
{
    {
        {0xffffffffffffffffULL,7,20,0},
        {0xffffffffffffffffULL,34,20,0},
        {0xffffffffffffffffULL,7,2,0},
        {0x0000000000000001ULL,7,21,0},
        {0xffffffffffffffffULL,34,21,0},
        {0xffffffffffffffffULL,7,18,0},
        {0xffffffffffffffffULL,34,19,0},
        {0xffffffffffffffffULL,34,30,0},
    },
    {
        {0xffffffffffffffffULL,7,20,0},
        {0xffffffffffffffffULL,34,20,0},
        {0xffffffffffffffffULL,7,2,0},
        {0x0000000000000001ULL,7,21,0},
        {0xffffffffffffffffULL,34,21,0},
        {0xffffffffffffffffULL,7,18,0},
        {0xffffffffffffffffULL,34,19,0},
        {0xffffffffffffffffULL,34,30,0},
    },
    {
        {0xffffffffffffffffULL,7,20,0},
        {0xffffffffffffffffULL,34,20,0},
        {0xffffffffffffffffULL,7,2,0},
        {0x0000000000000001ULL,7,21,0},
        {0xffffffffffffffffULL,34,21,0},
        {0xffffffffffffffffULL,7,18,0},
        {0xffffffffffffffffULL,34,19,0},
        {0xffffffffffffffffULL,34,30,0},
    },
    {
        {0xffffffffffffffffULL,7,20,0},
        {0xffffffffffffffffULL,34,20,0},
        {0xffffffffffffffffULL,7,2,0},
        {0x0000000000000001ULL,7,21,0},
        {0xffffffffffffffffULL,34,21,0},
        {0xffffffffffffffffULL,7,18,0},
        {0xffffffffffffffffULL,34,19,0},
        {0xffffffffffffffffULL,34,30,0},
    },
};static const NUMERIC_EXPECTED LocaleExpected[12][6] =
{
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0x00000000ffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x000000000000002aULL,7,6,0},
        {0x000000000000002aULL,7,3,0},
        {0xffffffffffffffd6ULL,7,3,0},
        {0x000000000000002aULL,7,2,0},
    },
};
static const NUMERIC_EXPECTED ValidationExpected[12][6] =
{
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x0000000000000000ULL,22,0,1},
        {0x000000000000007bULL,7,-2,0},
        {0x0000000000000000ULL,22,-2,1},
    },
};
static const NUMERIC_EXPECTED *FindExpected(const char *Prefix, int Function, int CaseIndex)
{
    if (!strcmp(Prefix, "s"))
        return &SyntaxExpected[Function][CaseIndex];
    if (!strcmp(Prefix, "i32"))
        return &Signed32Expected[Function == 4][CaseIndex];
    if (!strcmp(Prefix, "u32"))
        return &Unsigned32Expected[Function == 5][CaseIndex];
    if (!strcmp(Prefix, "i64"))
    {
        int Slot = (Function == 2) ? 0 : (Function == 6) ? 1 : (Function == 8) ? 2 : 3;
        return &Signed64Expected[Slot][CaseIndex];
    }
    if (!strcmp(Prefix, "u64"))
    {
        int Slot = (Function == 3) ? 0 : (Function == 7) ? 1 : (Function == 9) ? 2 : 3;
        return &Unsigned64Expected[Slot][CaseIndex];
    }
    return &LocaleExpected[Function][CaseIndex];
}
static void RunCase(const char *Prefix, int Function, int CaseIndex, const NUMERIC_CASE *NumericCase, int NullEnd, _locale_t Locale, int UseLocale)
{
    const NUMERIC_EXPECTED *Expected = FindExpected(Prefix, Function, CaseIndex);
    wchar_t WideText[128];
    wchar_t *WideEnd = (wchar_t *)(uintptr_t)0x5555;
    char *End = (char *)(uintptr_t)0x5555;
    unsigned long long Value;
    int Error;
    int Offset;

    InvalidParameters = 0;
    errno = 7;
    if (IsWideFunction(Function))
    {
        WideCopy(WideText, NumericCase->Text);
        Value = CallWide(Function, WideText, &WideEnd, NumericCase->Base, NullEnd, Locale, UseLocale);
        Error = errno;
        Offset = EndOffsetW(WideText, WideEnd, NullEnd);
    }
    else
    {
        Value = CallNarrow(Function, NumericCase->Text, &End, NumericCase->Base, NullEnd, Locale, UseLocale);
        Error = errno;
        Offset = EndOffset8(NumericCase->Text, End, NullEnd);
    }
    ok(Value == Expected->Value, "%sf%dc%d value %I64x expected %I64x\n", Prefix, Function, CaseIndex,
       Value, Expected->Value);
    ok(Error == Expected->Error, "%sf%dc%d errno %d expected %d\n", Prefix, Function, CaseIndex,
       Error, Expected->Error);
    ok(Offset == Expected->Offset, "%sf%dc%d end %d expected %d\n", Prefix, Function, CaseIndex,
       Offset, Expected->Offset);
    ok(InvalidParameters == Expected->Handlers, "%sf%dc%d handlers %u expected %u\n", Prefix, Function, CaseIndex,
       InvalidParameters, Expected->Handlers);
}
static void RunValidation(int Function, int Kind, _locale_t Locale, int UseLocale)
{
    const NUMERIC_EXPECTED *Expected = &ValidationExpected[Function][Kind];
    const wchar_t WideOne[] = L"123";
    wchar_t *WideEnd = (wchar_t *)(uintptr_t)0x5555;
    char *End = (char *)(uintptr_t)0x5555;
    const char *Text = "123";
    const wchar_t *WideText = WideOne;
    unsigned long long Value;
    int Error;
    int Offset;
    int Base = 10;
    int NullEnd = 0;

    if (Kind == 0)
    {
        Text = NULL;
        WideText = NULL;
    }
    else if (Kind == 1)
    {
        Base = 1;
    }
    else if (Kind == 2)
    {
        Base = 37;
    }
    else if (Kind == 3)
    {
        Base = -1;
    }
    else if (Kind == 4)
    {
        NullEnd = 1;
    }
    else
    {
        Base = 1;
        NullEnd = 1;
    }

    InvalidParameters = 0;
    errno = 7;
    if (IsWideFunction(Function))
    {
        Value = CallWide(Function, WideText, &WideEnd, Base, NullEnd, Locale, UseLocale);
        Error = errno;
        Offset = EndOffsetW(WideText, WideEnd, NullEnd);
    }
    else
    {
        Value = CallNarrow(Function, Text, &End, Base, NullEnd, Locale, UseLocale);
        Error = errno;
        Offset = EndOffset8(Text, End, NullEnd);
    }
    ok(Value == Expected->Value, "vf%dk%d value %I64x expected %I64x\n", Function, Kind,
       Value, Expected->Value);
    ok(Error == Expected->Error, "vf%dk%d errno %d expected %d\n", Function, Kind,
       Error, Expected->Error);
    ok(Offset == Expected->Offset, "vf%dk%d end %d expected %d\n", Function, Kind,
       Offset, Expected->Offset);
    ok(InvalidParameters == Expected->Handlers, "vf%dk%d handlers %u expected %u\n", Function, Kind,
       InvalidParameters, Expected->Handlers);
}
START_TEST(numeric_convert)
{
    int Function;
    int Index;
    _locale_t CLocale;

    _set_invalid_parameter_handler(CountInvalidParameter);
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(CLocale != NULL, "failed to create C locale\n");

    for (Function = 0; Function < 12; ++Function)
    {
        for (Index = 0; Index < ARRAYSIZE(SyntaxCases); ++Index)
            RunCase("s", Function, Index, &SyntaxCases[Index], 0, NULL, 0);
    }

    for (Function = 0; Function < 12; ++Function)
    {
        if (Function == 2 || Function == 3 || Function == 6 || Function == 7)
            continue;
        for (Index = 0; Index < ARRAYSIZE(Signed32Cases); ++Index)
        {
            if (Function == 0 || Function == 4)
                RunCase("i32", Function, Index, &Signed32Cases[Index], 0, NULL, 0);
            if (Function == 1 || Function == 5)
                RunCase("u32", Function, Index, &Unsigned32Cases[Index], 0, NULL, 0);
        }
        for (Index = 0; Index < ARRAYSIZE(Signed64Cases); ++Index)
        {
            if (Function == 8 || Function == 10)
                RunCase("i64", Function, Index, &Signed64Cases[Index], 0, NULL, 0);
            if (Function == 9 || Function == 11)
                RunCase("u64", Function, Index, &Unsigned64Cases[Index], 0, NULL, 0);
        }
    }

    for (Function = 0; Function < 12; ++Function)
    {
        for (Index = 0; Index < ARRAYSIZE(Signed64Cases); ++Index)
        {
            if (Function == 2 || Function == 6)
                RunCase("i64", Function, Index, &Signed64Cases[Index], 0, NULL, 0);
            if (Function == 3 || Function == 7)
                RunCase("u64", Function, Index, &Unsigned64Cases[Index], 0, NULL, 0);
        }
    }

    if (CLocale)
    {
        for (Function = 0; Function < 12; ++Function)
        {
            for (Index = 0; Index < 6; ++Index)
                RunCase("l", Function, Index, &SyntaxCases[Index], 0, CLocale, 1);
        }
    }

    for (Function = 0; Function < 12; ++Function)
    {
        for (Index = 0; Index < 6; ++Index)
            RunValidation(Function, Index, NULL, 0);
    }

    if (CLocale)
        _free_locale(CLocale);
}
