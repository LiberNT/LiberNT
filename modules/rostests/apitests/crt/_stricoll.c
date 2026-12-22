/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the case-insensitive collation routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <locale.h>
#include <mbstring.h>
#include <string.h>
#include <wchar.h>

typedef struct _ICOLL_TEST
{
    PCSTR Left;
    PCSTR Right;
    size_t Count;
    int Expected;
} ICOLL_TEST;

/* A hyphen and an apostrophe weigh as symbols, so "co-op" sorts before "coop" */
static const ICOLL_TEST Tests[] =
{
    { "co-op", "coop", 10, -1 },
    { "coop", "co-op", 10, 1 },
    { "it's", "its", 10, -1 },
    { "its", "it's", 10, 1 },
    { "co-op", "Coop", 10, -1 },
    { "CO-OP", "coop", 10, -1 },
    { "co-op", "cop", 10, -1 },
    { "co-op", "CO-OP", 10, 0 },
    { "a-b", "ab", 10, -1 },
    { "-ab", "ab", 10, -1 },
    { "ab-", "ab", 10, 1 },
    { "ab", "AB", 10, 0 },
    { "abc", "ABD", 10, -1 },
    { "co-op", "coop", 2, 0 },
    { "co-op", "coop", 3, -1 },
    { "coop", "co-op", 3, 1 },
};

static void
ToWide(_In_ PCSTR Text, _Out_writes_(Size) PWSTR Wide, _In_ size_t Size)
{
    size_t Index;

    for (Index = 0; Text[Index] && Index + 1 < Size; ++Index)
        Wide[Index] = (unsigned char)Text[Index];
    Wide[Index] = L'\0';
}

static void
TestSingleByte(_In_ _locale_t Locale)
{
    const unsigned char *Left, *Right;
    WCHAR WideLeft[16], WideRight[16];
    ULONG Index;
    BOOL Whole;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        const ICOLL_TEST *Test = &Tests[Index];

        Left = (const unsigned char *)Test->Left;
        Right = (const unsigned char *)Test->Right;
        ToWide(Test->Left, WideLeft, ARRAYSIZE(WideLeft));
        ToWide(Test->Right, WideRight, ARRAYSIZE(WideRight));
        Whole = Test->Count > strlen(Test->Left) && Test->Count > strlen(Test->Right);

        ok(_strnicoll(Test->Left, Test->Right, Test->Count) == Test->Expected,
           "%lu: _strnicoll('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right, Test->Count,
           _strnicoll(Test->Left, Test->Right, Test->Count), Test->Expected);
        ok(_strnicoll_l(Test->Left, Test->Right, Test->Count, Locale) == Test->Expected,
           "%lu: _strnicoll_l('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right, Test->Count,
           _strnicoll_l(Test->Left, Test->Right, Test->Count, Locale), Test->Expected);
        ok(_wcsnicoll(WideLeft, WideRight, Test->Count) == Test->Expected,
           "%lu: _wcsnicoll('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right, Test->Count,
           _wcsnicoll(WideLeft, WideRight, Test->Count), Test->Expected);
        ok(_wcsnicoll_l(WideLeft, WideRight, Test->Count, Locale) == Test->Expected,
           "%lu: _wcsnicoll_l('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right, Test->Count,
           _wcsnicoll_l(WideLeft, WideRight, Test->Count, Locale), Test->Expected);
        ok(_mbsnbicoll(Left, Right, Test->Count) == Test->Expected,
           "%lu: _mbsnbicoll('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right, Test->Count,
           _mbsnbicoll(Left, Right, Test->Count), Test->Expected);
        ok(_mbsnicoll(Left, Right, Test->Count) == Test->Expected,
           "%lu: _mbsnicoll('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right, Test->Count,
           _mbsnicoll(Left, Right, Test->Count), Test->Expected);
        if (!Whole)
            continue;

        ok(_stricoll(Test->Left, Test->Right) == Test->Expected, "%lu: _stricoll('%s', '%s') = %d, expected %d\n",
           Index, Test->Left, Test->Right, _stricoll(Test->Left, Test->Right), Test->Expected);
        ok(_stricoll_l(Test->Left, Test->Right, Locale) == Test->Expected,
           "%lu: _stricoll_l('%s', '%s') = %d, expected %d\n", Index, Test->Left, Test->Right,
           _stricoll_l(Test->Left, Test->Right, Locale), Test->Expected);
        ok(_wcsicoll(WideLeft, WideRight) == Test->Expected, "%lu: _wcsicoll('%s', '%s') = %d, expected %d\n",
           Index, Test->Left, Test->Right, _wcsicoll(WideLeft, WideRight), Test->Expected);
        ok(_wcsicoll_l(WideLeft, WideRight, Locale) == Test->Expected,
           "%lu: _wcsicoll_l('%s', '%s') = %d, expected %d\n", Index, Test->Left, Test->Right,
           _wcsicoll_l(WideLeft, WideRight, Locale), Test->Expected);
        ok(_mbsicoll(Left, Right) == Test->Expected, "%lu: _mbsicoll('%s', '%s') = %d, expected %d\n", Index,
           Test->Left, Test->Right, _mbsicoll(Left, Right), Test->Expected);
    }
}

static void
TestMultiByte(_In_ _locale_t Locale)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        const ICOLL_TEST *Test = &Tests[Index];
        const unsigned char *Left = (const unsigned char *)Test->Left;
        const unsigned char *Right = (const unsigned char *)Test->Right;

        ok(_mbsnbicoll_l(Left, Right, Test->Count, Locale) == Test->Expected,
           "%lu: Japanese _mbsnbicoll_l('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right,
           Test->Count, _mbsnbicoll_l(Left, Right, Test->Count, Locale), Test->Expected);
        ok(_mbsnicoll_l(Left, Right, Test->Count, Locale) == Test->Expected,
           "%lu: Japanese _mbsnicoll_l('%s', '%s', %Iu) = %d, expected %d\n", Index, Test->Left, Test->Right,
           Test->Count, _mbsnicoll_l(Left, Right, Test->Count, Locale), Test->Expected);
        if (Test->Count > strlen(Test->Left) && Test->Count > strlen(Test->Right))
        {
            ok(_mbsicoll_l(Left, Right, Locale) == Test->Expected,
               "%lu: Japanese _mbsicoll_l('%s', '%s') = %d, expected %d\n", Index, Test->Left, Test->Right,
               _mbsicoll_l(Left, Right, Locale), Test->Expected);
        }
    }
}

START_TEST(_stricoll)
{
    _locale_t English, Japanese;

    ok(setlocale(LC_ALL, "English_United States.1252") != NULL, "setlocale English failed\n");
    English = _create_locale(LC_ALL, "English_United States.1252");
    Japanese = _create_locale(LC_ALL, "Japanese_Japan.932");
    ok(English != NULL, "_create_locale English failed\n");
    ok(Japanese != NULL, "_create_locale Japanese failed\n");

    if (English)
        TestSingleByte(English);
    if (Japanese)
        TestMultiByte(Japanese);

    if (English)
        _free_locale(English);
    if (Japanese)
        _free_locale(Japanese);
    setlocale(LC_ALL, "C");
}
