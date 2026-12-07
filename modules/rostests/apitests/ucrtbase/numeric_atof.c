/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test simple floating-point conversion validation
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

static const char *const SyntaxCases[] =
{
    "",
    "abc",
    " \t\r\n42.5",
    "+42.5",
    "-42.5",
    "42.5abc",
    "1e3!",
    "1e+3!",
    "1e-3!",
    "1e!",
    "1e+!",
    ".5!",
    "5.!",
    ".!",
    "+.!",
    "0x1.8p2!",
    "0x1.8!",
    "0x1p-2!",
    "0x.8p2!",
    "0x1p!",
    "0x!",
    "inf!",
    "infinity!",
    "INFx",
    "+inf!",
    "-infinity!",
    "nan!",
    "nan(foo)!",
    "nan(!",
    "nanabc!",
    "1e309!",
    "1e-400!",
};

static const char *const DoubleCases[] =
{
    "1.7976931348623157e308!",
    "1.7976931348623159e308!",
    "-1.7976931348623157e308!",
    "-1.7976931348623159e308!",
    "2.2250738585072014e-308!",
    "4.9406564584124654e-324!",
    "2.4703282292062327e-324!",
    "1e-9999!",
};

static void WideCopy(wchar_t *Out, const char *In)
{
    while ((*Out++ = (unsigned char)*In++) != 0)
    {
    }
}

static unsigned long long DoubleBits(double Value)
{
    unsigned long long Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static unsigned long long CallFunction(int Function, const char *Text, _locale_t Locale, int UseLocale)
{
    if (Function == 0)
        return UseLocale ? DoubleBits(_atof_l(Text, Locale)) : DoubleBits(atof(Text));
    if (Text)
    {
        wchar_t WideText[128];

        WideCopy(WideText, Text);
        return UseLocale ? DoubleBits(_wtof_l(WideText, Locale)) : DoubleBits(_wtof(WideText));
    }
    return UseLocale ? DoubleBits(_wtof_l(NULL, Locale)) : DoubleBits(_wtof(NULL));
}

typedef struct _NUMERIC_ATOF_EXPECTED
{
    unsigned long long Value;
    int Error;
    unsigned Handlers;
} NUMERIC_ATOF_EXPECTED;

static const NUMERIC_ATOF_EXPECTED SyntaxExpected[2][32] =
{
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0xc045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0x408f400000000000ULL,7,0},
        {0x408f400000000000ULL,7,0},
        {0x3f50624dd2f1a9fcULL,7,0},
        {0x3ff0000000000000ULL,7,0},
        {0x3ff0000000000000ULL,7,0},
        {0x3fe0000000000000ULL,7,0},
        {0x4014000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x4018000000000000ULL,7,0},
        {0x3ff8000000000000ULL,7,0},
        {0x3fd0000000000000ULL,7,0},
        {0x4000000000000000ULL,7,0},
        {0x3ff0000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0xfff0000000000000ULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0xc045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0x408f400000000000ULL,7,0},
        {0x408f400000000000ULL,7,0},
        {0x3f50624dd2f1a9fcULL,7,0},
        {0x3ff0000000000000ULL,7,0},
        {0x3ff0000000000000ULL,7,0},
        {0x3fe0000000000000ULL,7,0},
        {0x4014000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x4018000000000000ULL,7,0},
        {0x3ff8000000000000ULL,7,0},
        {0x3fd0000000000000ULL,7,0},
        {0x4000000000000000ULL,7,0},
        {0x3ff0000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0xfff0000000000000ULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
};
static const NUMERIC_ATOF_EXPECTED DoubleExpected[2][8] =
{
    {
        {0x7fefffffffffffffULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0xffefffffffffffffULL,7,0},
        {0xfff0000000000000ULL,7,0},
        {0x0010000000000000ULL,7,0},
        {0x0000000000000001ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x7fefffffffffffffULL,7,0},
        {0x7ff0000000000000ULL,7,0},
        {0xffefffffffffffffULL,7,0},
        {0xfff0000000000000ULL,7,0},
        {0x0010000000000000ULL,7,0},
        {0x0000000000000001ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
};
static const NUMERIC_ATOF_EXPECTED LocaleExpected[2][6] =
{
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0xc045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
        {0xc045400000000000ULL,7,0},
        {0x4045400000000000ULL,7,0},
    },
};
static const NUMERIC_ATOF_EXPECTED NullExpected[2] =
{
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
};
static const NUMERIC_ATOF_EXPECTED *FindExpected(const char *Prefix, int Function, int CaseIndex)
{
    if (!strcmp(Prefix, "s"))
        return &SyntaxExpected[Function][CaseIndex];
    if (!strcmp(Prefix, "d"))
        return &DoubleExpected[Function][CaseIndex];
    return &LocaleExpected[Function][CaseIndex];
}

static void RunCase(const char *Prefix, int Function, int CaseIndex, const char *Text, _locale_t Locale, int UseLocale)
{
    const NUMERIC_ATOF_EXPECTED *Expected = FindExpected(Prefix, Function, CaseIndex);
    unsigned long long Value;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Value = CallFunction(Function, Text, Locale, UseLocale);
    Error = errno;
    ok(Value == Expected->Value, "%sf%dc%d value %I64x expected %I64x\n", Prefix, Function, CaseIndex,
       Value, Expected->Value);
    ok(Error == Expected->Error, "%sf%dc%d errno %d expected %d\n", Prefix, Function, CaseIndex,
       Error, Expected->Error);
    ok(InvalidParameters == Expected->Handlers, "%sf%dc%d handlers %u expected %u\n", Prefix, Function, CaseIndex,
       InvalidParameters, Expected->Handlers);
}
static void RunNull(int Function)
{
    const NUMERIC_ATOF_EXPECTED *Expected = &NullExpected[Function];
    unsigned long long Value;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Value = CallFunction(Function, NULL, NULL, 0);
    Error = errno;
    ok(Value == Expected->Value, "vf%d value %I64x expected %I64x\n", Function,
       Value, Expected->Value);
    ok(Error == Expected->Error, "vf%d errno %d expected %d\n", Function,
       Error, Expected->Error);
    ok(InvalidParameters == Expected->Handlers, "vf%d handlers %u expected %u\n", Function,
       InvalidParameters, Expected->Handlers);
}
START_TEST(numeric_atof)
{
    int Function;
    int Index;
    _locale_t CLocale;

    _set_invalid_parameter_handler(CountInvalidParameter);
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(CLocale != NULL, "failed to create C locale\n");

    for (Function = 0; Function < 2; ++Function)
    {
        for (Index = 0; Index < ARRAYSIZE(SyntaxCases); ++Index)
            RunCase("s", Function, Index, SyntaxCases[Index], NULL, 0);
        for (Index = 0; Index < ARRAYSIZE(DoubleCases); ++Index)
            RunCase("d", Function, Index, DoubleCases[Index], NULL, 0);
    }

    if (CLocale)
    {
        for (Function = 0; Function < 2; ++Function)
        {
            for (Index = 0; Index < 6; ++Index)
                RunCase("l", Function, Index, SyntaxCases[Index], CLocale, 1);
        }
    }

    for (Function = 0; Function < 2; ++Function)
        RunNull(Function);

    if (CLocale)
        _free_locale(CLocale);
}
