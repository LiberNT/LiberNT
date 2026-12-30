/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test floating-point string conversion validation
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

static const char *const FloatCases[] =
{
    "3.4028234663852886e38!",
    "3.4028235677973366e38!",
    "-3.4028234663852886e38!",
    "-3.4028235677973366e38!",
    "1.1754943508222875e-38!",
    "1.401298464324817e-45!",
    "7.006492321624085e-46!",
    "1e-99!",
};

static int IsWideFunction(int Function)
{
    return Function >= 3;
}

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

static unsigned long long FloatBits(float Value)
{
    unsigned int Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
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

static unsigned long long CallNarrow(int Function, const char *Text, char **End, int NullEnd, _locale_t Locale, int UseLocale)
{
    char **UseEnd = NullEnd ? NULL : End;

    if (UseLocale)
    {
        switch (Function)
        {
            case 0: return DoubleBits(_strtod_l(Text, UseEnd, Locale));
            case 1: return FloatBits(_strtof_l(Text, UseEnd, Locale));
            case 2: return DoubleBits((double)_strtold_l(Text, UseEnd, Locale));
        }
    }
    else
    {
        switch (Function)
        {
            case 0: return DoubleBits(strtod(Text, UseEnd));
            case 1: return FloatBits(strtof(Text, UseEnd));
            case 2: return DoubleBits((double)strtold(Text, UseEnd));
        }
    }
    return 0;
}

static unsigned long long CallWide(int Function, const wchar_t *Text, wchar_t **End, int NullEnd, _locale_t Locale, int UseLocale)
{
    wchar_t **UseEnd = NullEnd ? NULL : End;

    if (UseLocale)
    {
        switch (Function)
        {
            case 3: return DoubleBits(_wcstod_l(Text, UseEnd, Locale));
            case 4: return FloatBits(_wcstof_l(Text, UseEnd, Locale));
            case 5: return DoubleBits((double)_wcstold_l(Text, UseEnd, Locale));
        }
    }
    else
    {
        switch (Function)
        {
            case 3: return DoubleBits(wcstod(Text, UseEnd));
            case 4: return FloatBits(wcstof(Text, UseEnd));
            case 5: return DoubleBits((double)wcstold(Text, UseEnd));
        }
    }
    return 0;
}

typedef struct _NUMERIC_FLOAT_EXPECTED
{
    unsigned long long Value;
    int Error;
    int Offset;
    unsigned Handlers;
} NUMERIC_FLOAT_EXPECTED;

static const NUMERIC_FLOAT_EXPECTED SyntaxExpected[6][32] =
{
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
        {0x408f400000000000ULL,7,3,0},
        {0x408f400000000000ULL,7,4,0},
        {0x3f50624dd2f1a9fcULL,7,4,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3fe0000000000000ULL,7,2,0},
        {0x4014000000000000ULL,7,2,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4018000000000000ULL,7,7,0},
        {0x3ff8000000000000ULL,7,5,0},
        {0x3fd0000000000000ULL,7,6,0},
        {0x4000000000000000ULL,7,6,0},
        {0x3ff0000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,8,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,4,0},
        {0xfff0000000000000ULL,7,9,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,8,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7ff0000000000000ULL,34,5,0},
        {0x0000000000000000ULL,34,6,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000422a0000ULL,7,8,0},
        {0x00000000422a0000ULL,7,5,0},
        {0x00000000c22a0000ULL,7,5,0},
        {0x00000000422a0000ULL,7,4,0},
        {0x00000000447a0000ULL,7,3,0},
        {0x00000000447a0000ULL,7,4,0},
        {0x000000003a83126fULL,7,4,0},
        {0x000000003f800000ULL,7,1,0},
        {0x000000003f800000ULL,7,1,0},
        {0x000000003f000000ULL,7,2,0},
        {0x0000000040a00000ULL,7,2,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000040c00000ULL,7,7,0},
        {0x000000003fc00000ULL,7,5,0},
        {0x000000003e800000ULL,7,6,0},
        {0x0000000040000000ULL,7,6,0},
        {0x000000003f800000ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x000000007f800000ULL,7,3,0},
        {0x000000007f800000ULL,7,8,0},
        {0x000000007f800000ULL,7,3,0},
        {0x000000007f800000ULL,7,4,0},
        {0x00000000ff800000ULL,7,9,0},
        {0x000000007fffffffULL,7,3,0},
        {0x000000007fffffffULL,7,8,0},
        {0x000000007fffffffULL,7,3,0},
        {0x000000007fffffffULL,7,3,0},
        {0x000000007f800000ULL,34,5,0},
        {0x0000000000000000ULL,34,6,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
        {0x408f400000000000ULL,7,3,0},
        {0x408f400000000000ULL,7,4,0},
        {0x3f50624dd2f1a9fcULL,7,4,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3fe0000000000000ULL,7,2,0},
        {0x4014000000000000ULL,7,2,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4018000000000000ULL,7,7,0},
        {0x3ff8000000000000ULL,7,5,0},
        {0x3fd0000000000000ULL,7,6,0},
        {0x4000000000000000ULL,7,6,0},
        {0x3ff0000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,8,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,4,0},
        {0xfff0000000000000ULL,7,9,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,8,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7ff0000000000000ULL,34,5,0},
        {0x0000000000000000ULL,34,6,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
        {0x408f400000000000ULL,7,3,0},
        {0x408f400000000000ULL,7,4,0},
        {0x3f50624dd2f1a9fcULL,7,4,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3fe0000000000000ULL,7,2,0},
        {0x4014000000000000ULL,7,2,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4018000000000000ULL,7,7,0},
        {0x3ff8000000000000ULL,7,5,0},
        {0x3fd0000000000000ULL,7,6,0},
        {0x4000000000000000ULL,7,6,0},
        {0x3ff0000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,8,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,4,0},
        {0xfff0000000000000ULL,7,9,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,8,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7ff0000000000000ULL,34,5,0},
        {0x0000000000000000ULL,34,6,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000422a0000ULL,7,8,0},
        {0x00000000422a0000ULL,7,5,0},
        {0x00000000c22a0000ULL,7,5,0},
        {0x00000000422a0000ULL,7,4,0},
        {0x00000000447a0000ULL,7,3,0},
        {0x00000000447a0000ULL,7,4,0},
        {0x000000003a83126fULL,7,4,0},
        {0x000000003f800000ULL,7,1,0},
        {0x000000003f800000ULL,7,1,0},
        {0x000000003f000000ULL,7,2,0},
        {0x0000000040a00000ULL,7,2,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000040c00000ULL,7,7,0},
        {0x000000003fc00000ULL,7,5,0},
        {0x000000003e800000ULL,7,6,0},
        {0x0000000040000000ULL,7,6,0},
        {0x000000003f800000ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x000000007f800000ULL,7,3,0},
        {0x000000007f800000ULL,7,8,0},
        {0x000000007f800000ULL,7,3,0},
        {0x000000007f800000ULL,7,4,0},
        {0x00000000ff800000ULL,7,9,0},
        {0x000000007fffffffULL,7,3,0},
        {0x000000007fffffffULL,7,8,0},
        {0x000000007fffffffULL,7,3,0},
        {0x000000007fffffffULL,7,3,0},
        {0x000000007f800000ULL,34,5,0},
        {0x0000000000000000ULL,34,6,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
        {0x408f400000000000ULL,7,3,0},
        {0x408f400000000000ULL,7,4,0},
        {0x3f50624dd2f1a9fcULL,7,4,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3ff0000000000000ULL,7,1,0},
        {0x3fe0000000000000ULL,7,2,0},
        {0x4014000000000000ULL,7,2,0},
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4018000000000000ULL,7,7,0},
        {0x3ff8000000000000ULL,7,5,0},
        {0x3fd0000000000000ULL,7,6,0},
        {0x4000000000000000ULL,7,6,0},
        {0x3ff0000000000000ULL,7,3,0},
        {0x0000000000000000ULL,7,1,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,8,0},
        {0x7ff0000000000000ULL,7,3,0},
        {0x7ff0000000000000ULL,7,4,0},
        {0xfff0000000000000ULL,7,9,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,8,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7fffffffffffffffULL,7,3,0},
        {0x7ff0000000000000ULL,34,5,0},
        {0x0000000000000000ULL,34,6,0},
    },
};
static const NUMERIC_FLOAT_EXPECTED DoubleExpected[4][8] =
{
    {
        {0x7fefffffffffffffULL,7,22,0},
        {0x7ff0000000000000ULL,34,22,0},
        {0xffefffffffffffffULL,7,23,0},
        {0xfff0000000000000ULL,34,23,0},
        {0x0010000000000000ULL,7,23,0},
        {0x0000000000000001ULL,7,23,0},
        {0x0000000000000000ULL,34,23,0},
        {0x0000000000000000ULL,34,7,0},
    },
    {
        {0x7fefffffffffffffULL,7,22,0},
        {0x7ff0000000000000ULL,34,22,0},
        {0xffefffffffffffffULL,7,23,0},
        {0xfff0000000000000ULL,34,23,0},
        {0x0010000000000000ULL,7,23,0},
        {0x0000000000000001ULL,7,23,0},
        {0x0000000000000000ULL,34,23,0},
        {0x0000000000000000ULL,34,7,0},
    },
    {
        {0x7fefffffffffffffULL,7,22,0},
        {0x7ff0000000000000ULL,34,22,0},
        {0xffefffffffffffffULL,7,23,0},
        {0xfff0000000000000ULL,34,23,0},
        {0x0010000000000000ULL,7,23,0},
        {0x0000000000000001ULL,7,23,0},
        {0x0000000000000000ULL,34,23,0},
        {0x0000000000000000ULL,34,7,0},
    },
    {
        {0x7fefffffffffffffULL,7,22,0},
        {0x7ff0000000000000ULL,34,22,0},
        {0xffefffffffffffffULL,7,23,0},
        {0xfff0000000000000ULL,34,23,0},
        {0x0010000000000000ULL,7,23,0},
        {0x0000000000000001ULL,7,23,0},
        {0x0000000000000000ULL,34,23,0},
        {0x0000000000000000ULL,34,7,0},
    },
};
static const NUMERIC_FLOAT_EXPECTED FloatExpected[2][8] =
{
    {
        {0x000000007f7fffffULL,7,21,0},
        {0x000000007f7fffffULL,7,21,0},
        {0x00000000ff7fffffULL,7,22,0},
        {0x00000000ff7fffffULL,7,22,0},
        {0x0000000000800000ULL,7,22,0},
        {0x0000000000000001ULL,7,21,0},
        {0x0000000000000000ULL,34,21,0},
        {0x0000000000000000ULL,34,5,0},
    },
    {
        {0x000000007f7fffffULL,7,21,0},
        {0x000000007f7fffffULL,7,21,0},
        {0x00000000ff7fffffULL,7,22,0},
        {0x00000000ff7fffffULL,7,22,0},
        {0x0000000000800000ULL,7,22,0},
        {0x0000000000000001ULL,7,21,0},
        {0x0000000000000000ULL,34,21,0},
        {0x0000000000000000ULL,34,5,0},
    },
};
static const NUMERIC_FLOAT_EXPECTED LocaleExpected[6][6] =
{
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000422a0000ULL,7,8,0},
        {0x00000000422a0000ULL,7,5,0},
        {0x00000000c22a0000ULL,7,5,0},
        {0x00000000422a0000ULL,7,4,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x00000000422a0000ULL,7,8,0},
        {0x00000000422a0000ULL,7,5,0},
        {0x00000000c22a0000ULL,7,5,0},
        {0x00000000422a0000ULL,7,4,0},
    },
    {
        {0x0000000000000000ULL,7,0,0},
        {0x0000000000000000ULL,7,0,0},
        {0x4045400000000000ULL,7,8,0},
        {0x4045400000000000ULL,7,5,0},
        {0xc045400000000000ULL,7,5,0},
        {0x4045400000000000ULL,7,4,0},
    },
};
static const NUMERIC_FLOAT_EXPECTED ValidationExpected[6][2] =
{
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x4045400000000000ULL,7,-2,0},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x00000000422a0000ULL,7,-2,0},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x4045400000000000ULL,7,-2,0},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x4045400000000000ULL,7,-2,0},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x00000000422a0000ULL,7,-2,0},
    },
    {
        {0x0000000000000000ULL,22,-1,1},
        {0x4045400000000000ULL,7,-2,0},
    },
};
static const NUMERIC_FLOAT_EXPECTED *FindExpected(const char *Prefix, int Function, int CaseIndex)
{
    if (!strcmp(Prefix, "s"))
        return &SyntaxExpected[Function][CaseIndex];
    if (!strcmp(Prefix, "d"))
    {
        int Slot = (Function == 0) ? 0 : (Function == 2) ? 1 : (Function == 3) ? 2 : 3;
        return &DoubleExpected[Slot][CaseIndex];
    }
    if (!strcmp(Prefix, "f"))
        return &FloatExpected[Function == 4][CaseIndex];
    return &LocaleExpected[Function][CaseIndex];
}

static void RunCase(const char *Prefix, int Function, int CaseIndex, const char *Text, _locale_t Locale, int UseLocale)
{
    const NUMERIC_FLOAT_EXPECTED *Expected = FindExpected(Prefix, Function, CaseIndex);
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
        WideCopy(WideText, Text);
        Value = CallWide(Function, WideText, &WideEnd, 0, Locale, UseLocale);
        Error = errno;
        Offset = EndOffsetW(WideText, WideEnd, 0);
    }
    else
    {
        Value = CallNarrow(Function, Text, &End, 0, Locale, UseLocale);
        Error = errno;
        Offset = EndOffset8(Text, End, 0);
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
static void RunValidation(int Function, int Kind)
{
    const NUMERIC_FLOAT_EXPECTED *Expected = &ValidationExpected[Function][Kind];
    wchar_t WideText[] = L"42.5";
    wchar_t *WideEnd = (wchar_t *)(uintptr_t)0x5555;
    char *End = (char *)(uintptr_t)0x5555;
    const char *Text = Kind == 0 ? NULL : "42.5";
    const wchar_t *Wide = Kind == 0 ? NULL : WideText;
    unsigned long long Value;
    int Error;
    int Offset;

    InvalidParameters = 0;
    errno = 7;
    if (IsWideFunction(Function))
    {
        Value = CallWide(Function, Wide, &WideEnd, Kind, NULL, 0);
        Error = errno;
        Offset = EndOffsetW(Wide, WideEnd, Kind);
    }
    else
    {
        Value = CallNarrow(Function, Text, &End, Kind, NULL, 0);
        Error = errno;
        Offset = EndOffset8(Text, End, Kind);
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
START_TEST(numeric_float)
{
    int Function;
    int Index;
    _locale_t CLocale;

    _set_invalid_parameter_handler(CountInvalidParameter);
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(CLocale != NULL, "failed to create C locale\n");

    for (Function = 0; Function < 6; ++Function)
    {
        for (Index = 0; Index < ARRAYSIZE(SyntaxCases); ++Index)
            RunCase("s", Function, Index, SyntaxCases[Index], NULL, 0);
    }

    for (Function = 0; Function < 6; ++Function)
    {
        const char *const *Cases = (Function == 1 || Function == 4) ? FloatCases : DoubleCases;
        const char *Prefix = (Function == 1 || Function == 4) ? "f" : "d";
        for (Index = 0; Index < ARRAYSIZE(DoubleCases); ++Index)
            RunCase(Prefix, Function, Index, Cases[Index], NULL, 0);
    }

    if (CLocale)
    {
        for (Function = 0; Function < 6; ++Function)
        {
            for (Index = 0; Index < 6; ++Index)
                RunCase("l", Function, Index, SyntaxCases[Index], CLocale, 1);
        }
    }

    for (Function = 0; Function < 6; ++Function)
    {
        RunValidation(Function, 0);
        RunValidation(Function, 1);
    }

    if (CLocale)
        _free_locale(CLocale);
}
