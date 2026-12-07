/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test simple numeric conversion validation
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
    " \t\r\n42",
    "+42",
    "-42",
    "42abc",
    "010",
    "0x10",
    "+",
    "--1",
    " \t",
    "+ 1",
};

static const char *const Signed32Cases[] =
{
    "2147483647!",
    "2147483648!",
    "-2147483648!",
    "-2147483649!",
    "999999999999999999999999!",
    "-999999999999999999999999!",
};

static const char *const Signed64Cases[] =
{
    "9223372036854775807!",
    "9223372036854775808!",
    "-9223372036854775808!",
    "-9223372036854775809!",
    "999999999999999999999999999999!",
    "-999999999999999999999999999999!",
};

static int IsWideFunction(int Function)
{
    return Function >= 4;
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

static unsigned long long CallNarrow(int Function, const char *Text, _locale_t Locale, int UseLocale)
{
    if (UseLocale)
    {
        switch (Function)
        {
            case 0: return (unsigned long long)(unsigned int)_atoi_l(Text, Locale);
            case 1: return Bits32(_atol_l(Text, Locale));
            case 2: return Bits64(_atoll_l(Text, Locale));
            case 3: return (unsigned long long)(unsigned __int64)_atoi64_l(Text, Locale);
        }
    }
    else
    {
        switch (Function)
        {
            case 0: return (unsigned long long)(unsigned int)atoi(Text);
            case 1: return Bits32(atol(Text));
            case 2: return Bits64(atoll(Text));
            case 3: return (unsigned long long)(unsigned __int64)_atoi64(Text);
        }
    }
    return 0;
}

static unsigned long long CallWide(int Function, const wchar_t *Text, _locale_t Locale, int UseLocale)
{
    if (UseLocale)
    {
        switch (Function)
        {
            case 4: return (unsigned long long)(unsigned int)_wtoi_l(Text, Locale);
            case 5: return Bits32(_wtol_l(Text, Locale));
            case 6: return Bits64(_wtoll_l(Text, Locale));
            case 7: return (unsigned long long)(unsigned __int64)_wtoi64_l(Text, Locale);
        }
    }
    else
    {
        switch (Function)
        {
            case 4: return (unsigned long long)(unsigned int)_wtoi(Text);
            case 5: return Bits32(_wtol(Text));
            case 6: return Bits64(_wtoll(Text));
            case 7: return (unsigned long long)(unsigned __int64)_wtoi64(Text);
        }
    }
    return 0;
}

typedef struct _NUMERIC_EXPECTED
{
    unsigned long long Value;
    int Error;
    unsigned Handlers;
} NUMERIC_EXPECTED;

static const NUMERIC_EXPECTED SyntaxExpected[8][12] =
{
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000000aULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
    },
};
static const NUMERIC_EXPECTED Int32Expected[2][6] =
{
    {
        {0x000000007fffffffULL,7,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,7,0},
        {0x0000000080000000ULL,34,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,34,0},
    },
    {
        {0x000000007fffffffULL,7,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,7,0},
        {0x0000000080000000ULL,34,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,34,0},
    },
};
static const NUMERIC_EXPECTED Long32Expected[2][6] =
{
    {
        {0x000000007fffffffULL,7,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,7,0},
        {0x0000000080000000ULL,34,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,34,0},
    },
    {
        {0x000000007fffffffULL,7,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,7,0},
        {0x0000000080000000ULL,34,0},
        {0x000000007fffffffULL,34,0},
        {0x0000000080000000ULL,34,0},
    },
};
static const NUMERIC_EXPECTED Int64Expected[4][6] =
{
    {
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,7,0},
        {0x8000000000000000ULL,34,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,34,0},
    },
    {
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,7,0},
        {0x8000000000000000ULL,34,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,34,0},
    },
    {
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,7,0},
        {0x8000000000000000ULL,34,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,34,0},
    },
    {
        {0x7fffffffffffffffULL,7,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,7,0},
        {0x8000000000000000ULL,34,0},
        {0x7fffffffffffffffULL,34,0},
        {0x8000000000000000ULL,34,0},
    },
};
static const NUMERIC_EXPECTED LocaleExpected[8][6] =
{
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x00000000ffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
    {
        {0x0000000000000000ULL,7,0},
        {0x0000000000000000ULL,7,0},
        {0x000000000000002aULL,7,0},
        {0x000000000000002aULL,7,0},
        {0xffffffffffffffd6ULL,7,0},
        {0x000000000000002aULL,7,0},
    },
};
static const NUMERIC_EXPECTED NullExpected[8] =
{
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
    {0x0000000000000000ULL,22,1},
};
static const NUMERIC_EXPECTED *FindExpected(const char *Prefix, int Function, int CaseIndex)
{
    if (!strcmp(Prefix, "s"))
        return &SyntaxExpected[Function][CaseIndex];
    if (!strcmp(Prefix, "i32"))
        return &Int32Expected[Function == 4][CaseIndex];
    if (!strcmp(Prefix, "l32"))
        return &Long32Expected[Function == 5][CaseIndex];
    if (!strcmp(Prefix, "i64"))
    {
        int Slot = (Function == 2) ? 0 : (Function == 3) ? 1 : (Function == 6) ? 2 : 3;
        return &Int64Expected[Slot][CaseIndex];
    }
    return &LocaleExpected[Function][CaseIndex];
}

static void RunCase(const char *Prefix, int Function, int CaseIndex, const char *Text, _locale_t Locale, int UseLocale)
{
    const NUMERIC_EXPECTED *Expected = FindExpected(Prefix, Function, CaseIndex);
    unsigned long long Value;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    if (IsWideFunction(Function))
    {
        wchar_t WideText[128];

        WideCopy(WideText, Text);
        Value = CallWide(Function, WideText, Locale, UseLocale);
    }
    else
    {
        Value = CallNarrow(Function, Text, Locale, UseLocale);
    }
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
    const NUMERIC_EXPECTED *Expected = &NullExpected[Function];
    unsigned long long Value;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    if (IsWideFunction(Function))
        Value = CallWide(Function, NULL, NULL, 0);
    else
        Value = CallNarrow(Function, NULL, NULL, 0);
    Error = errno;
    ok(Value == Expected->Value, "vf%d value %I64x expected %I64x\n", Function,
       Value, Expected->Value);
    ok(Error == Expected->Error, "vf%d errno %d expected %d\n", Function,
       Error, Expected->Error);
    ok(InvalidParameters == Expected->Handlers, "vf%d handlers %u expected %u\n", Function,
       InvalidParameters, Expected->Handlers);
}
START_TEST(numeric_simple)
{
    int Function;
    int Index;
    _locale_t CLocale;

    _set_invalid_parameter_handler(CountInvalidParameter);
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(CLocale != NULL, "failed to create C locale\n");

    for (Function = 0; Function < 8; ++Function)
    {
        for (Index = 0; Index < ARRAYSIZE(SyntaxCases); ++Index)
            RunCase("s", Function, Index, SyntaxCases[Index], NULL, 0);
    }

    for (Function = 0; Function < 8; ++Function)
    {
        if (Function == 0 || Function == 4)
        {
            for (Index = 0; Index < ARRAYSIZE(Signed32Cases); ++Index)
                RunCase("i32", Function, Index, Signed32Cases[Index], NULL, 0);
        }
        if (Function == 1 || Function == 5)
        {
            for (Index = 0; Index < ARRAYSIZE(Signed32Cases); ++Index)
                RunCase("l32", Function, Index, Signed32Cases[Index], NULL, 0);
        }
        if (Function >= 2 && Function != 4 && Function != 5)
        {
            for (Index = 0; Index < ARRAYSIZE(Signed64Cases); ++Index)
                RunCase("i64", Function, Index, Signed64Cases[Index], NULL, 0);
        }
    }

    if (CLocale)
    {
        for (Function = 0; Function < 8; ++Function)
        {
            for (Index = 0; Index < 6; ++Index)
                RunCase("l", Function, Index, SyntaxCases[Index], CLocale, 1);
        }
    }

    for (Function = 0; Function < 8; ++Function)
        RunNull(Function);

    if (CLocale)
        _free_locale(CLocale);
}
