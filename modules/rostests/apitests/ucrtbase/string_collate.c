#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>

typedef struct
{
    unsigned int Pair;
    int Count;
    int Expected;
    int ExpectedError;
} COLL_CASE;

static const char *const Left[] =
{
    "", "", "a", "abc", "abc", "ABC", "ab", "abc",
    "aBcD", "a1", "a2", "a!", "orbit", "\x82\xa0", "\xa1", "\xff"
};
static const char *const Right[] =
{
    "", "a", "", "abc", "ABC", "abd", "abc", "ab",
    "AbCd", "a2", "a10", "aa", "Orbital", "\x82\xa1", "\xa2", "\xfe"
};

static const COLL_CASE LocaleCCases[] =
{
    { 0, -1, 0, 7 },
    { 1, -1, -97, 7 },
    { 2, -1, 97, 7 },
    { 3, -1, 0, 7 },
    { 4, -1, 0, 7 },
    { 5, -1, -1, 7 },
    { 6, -1, -99, 7 },
    { 7, -1, 99, 7 },
    { 8, -1, 0, 7 },
    { 9, -1, -1, 7 },
    { 10, -1, 1, 7 },
    { 11, -1, -64, 7 },
    { 12, -1, -97, 7 },
    { 13, -1, -1, 7 },
    { 14, -1, -1, 7 },
    { 15, -1, 1, 7 },
};

static const COLL_CASE Locale932Cases[] =
{
    { 0, -1, 0, 7 },
    { 1, -1, -1, 7 },
    { 2, -1, 1, 7 },
    { 3, -1, 0, 7 },
    { 4, -1, 0, 7 },
    { 5, -1, -1, 7 },
    { 6, -1, -1, 7 },
    { 7, -1, 1, 7 },
    { 8, -1, 0, 7 },
    { 9, -1, -1, 7 },
    { 10, -1, 1, 7 },
    { 11, -1, -1, 7 },
    { 12, -1, -1, 7 },
    { 13, -1, -1, 7 },
    { 14, -1, -1, 7 },
    { 15, -1, 2147483647, 22 },
};

static const COLL_CASE StrcollCases[] =
{
    { 0, -1, 0, 7 },
    { 1, -1, -1, 7 },
    { 2, -1, 1, 7 },
    { 3, -1, 0, 7 },
    { 4, -1, -1, 7 },
    { 5, -1, -1, 7 },
    { 6, -1, -1, 7 },
    { 7, -1, 1, 7 },
    { 8, -1, -1, 7 },
    { 9, -1, -1, 7 },
    { 10, -1, 1, 7 },
    { 11, -1, -1, 7 },
    { 12, -1, -1, 7 },
    { 13, -1, -1, 7 },
    { 14, -1, -1, 7 },
    { 15, -1, 2147483647, 22 },
};

static const COLL_CASE StricollCases[] =
{
    { 0, -1, 0, 7 },
    { 1, -1, -1, 7 },
    { 2, -1, 1, 7 },
    { 3, -1, 0, 7 },
    { 4, -1, 0, 7 },
    { 5, -1, -1, 7 },
    { 6, -1, -1, 7 },
    { 7, -1, 1, 7 },
    { 8, -1, 0, 7 },
    { 9, -1, -1, 7 },
    { 10, -1, 1, 7 },
    { 11, -1, -1, 7 },
    { 12, -1, -1, 7 },
    { 13, -1, -1, 7 },
    { 14, -1, -1, 7 },
    { 15, -1, 2147483647, 22 },
};

static const COLL_CASE StrncollCases[] =
{
    { 0, 0, 0, 7 },
    { 0, 1, 0, 7 },
    { 0, 2, 0, 7 },
    { 0, 3, 0, 7 },
    { 0, 100, 0, 7 },
    { 1, 0, 0, 7 },
    { 1, 1, -1, 7 },
    { 1, 2, -1, 7 },
    { 1, 3, -1, 7 },
    { 1, 100, -1, 7 },
    { 2, 0, 0, 7 },
    { 2, 1, 1, 7 },
    { 2, 2, 1, 7 },
    { 2, 3, 1, 7 },
    { 2, 100, 1, 7 },
    { 3, 0, 0, 7 },
    { 3, 1, 0, 7 },
    { 3, 2, 0, 7 },
    { 3, 3, 0, 7 },
    { 3, 100, 0, 7 },
    { 4, 0, 0, 7 },
    { 4, 1, -1, 7 },
    { 4, 2, -1, 7 },
    { 4, 3, -1, 7 },
    { 4, 100, -1, 7 },
    { 5, 0, 0, 7 },
    { 5, 1, 1, 7 },
    { 5, 2, 1, 7 },
    { 5, 3, -1, 7 },
    { 5, 100, -1, 7 },
    { 6, 0, 0, 7 },
    { 6, 1, 0, 7 },
    { 6, 2, 0, 7 },
    { 6, 3, -1, 7 },
    { 6, 100, -1, 7 },
    { 7, 0, 0, 7 },
    { 7, 1, 0, 7 },
    { 7, 2, 0, 7 },
    { 7, 3, 1, 7 },
    { 7, 100, 1, 7 },
    { 8, 0, 0, 7 },
    { 8, 1, -1, 7 },
    { 8, 2, -1, 7 },
    { 8, 3, -1, 7 },
    { 8, 100, -1, 7 },
    { 9, 0, 0, 7 },
    { 9, 1, 0, 7 },
    { 9, 2, -1, 7 },
    { 9, 3, -1, 7 },
    { 9, 100, -1, 7 },
    { 10, 0, 0, 7 },
    { 10, 1, 0, 7 },
    { 10, 2, 1, 7 },
    { 10, 3, 1, 7 },
    { 10, 100, 1, 7 },
    { 11, 0, 0, 7 },
    { 11, 1, 0, 7 },
    { 11, 2, -1, 7 },
    { 11, 3, -1, 7 },
    { 11, 100, -1, 7 },
    { 12, 0, 0, 7 },
    { 12, 1, -1, 7 },
    { 12, 2, -1, 7 },
    { 12, 3, -1, 7 },
    { 12, 100, -1, 7 },
    { 13, 0, 0, 7 },
    { 13, 1, 2147483647, 22 },
    { 13, 2, -1, 7 },
    { 13, 3, -1, 7 },
    { 13, 100, -1, 7 },
    { 14, 0, 0, 7 },
    { 14, 1, -1, 7 },
    { 14, 2, -1, 7 },
    { 14, 3, -1, 7 },
    { 14, 100, -1, 7 },
    { 15, 0, 0, 7 },
    { 15, 1, 2147483647, 22 },
    { 15, 2, 2147483647, 22 },
    { 15, 3, 2147483647, 22 },
    { 15, 100, 2147483647, 22 },
};

static const COLL_CASE StrnicollCases[] =
{
    { 0, 0, 0, 7 },
    { 0, 1, 0, 7 },
    { 0, 2, 0, 7 },
    { 0, 3, 0, 7 },
    { 0, 100, 0, 7 },
    { 1, 0, 0, 7 },
    { 1, 1, -1, 7 },
    { 1, 2, -1, 7 },
    { 1, 3, -1, 7 },
    { 1, 100, -1, 7 },
    { 2, 0, 0, 7 },
    { 2, 1, 1, 7 },
    { 2, 2, 1, 7 },
    { 2, 3, 1, 7 },
    { 2, 100, 1, 7 },
    { 3, 0, 0, 7 },
    { 3, 1, 0, 7 },
    { 3, 2, 0, 7 },
    { 3, 3, 0, 7 },
    { 3, 100, 0, 7 },
    { 4, 0, 0, 7 },
    { 4, 1, 0, 7 },
    { 4, 2, 0, 7 },
    { 4, 3, 0, 7 },
    { 4, 100, 0, 7 },
    { 5, 0, 0, 7 },
    { 5, 1, 0, 7 },
    { 5, 2, 0, 7 },
    { 5, 3, -1, 7 },
    { 5, 100, -1, 7 },
    { 6, 0, 0, 7 },
    { 6, 1, 0, 7 },
    { 6, 2, 0, 7 },
    { 6, 3, -1, 7 },
    { 6, 100, -1, 7 },
    { 7, 0, 0, 7 },
    { 7, 1, 0, 7 },
    { 7, 2, 0, 7 },
    { 7, 3, 1, 7 },
    { 7, 100, 1, 7 },
    { 8, 0, 0, 7 },
    { 8, 1, 0, 7 },
    { 8, 2, 0, 7 },
    { 8, 3, 0, 7 },
    { 8, 100, 0, 7 },
    { 9, 0, 0, 7 },
    { 9, 1, 0, 7 },
    { 9, 2, -1, 7 },
    { 9, 3, -1, 7 },
    { 9, 100, -1, 7 },
    { 10, 0, 0, 7 },
    { 10, 1, 0, 7 },
    { 10, 2, 1, 7 },
    { 10, 3, 1, 7 },
    { 10, 100, 1, 7 },
    { 11, 0, 0, 7 },
    { 11, 1, 0, 7 },
    { 11, 2, -1, 7 },
    { 11, 3, -1, 7 },
    { 11, 100, -1, 7 },
    { 12, 0, 0, 7 },
    { 12, 1, 0, 7 },
    { 12, 2, 0, 7 },
    { 12, 3, 0, 7 },
    { 12, 100, -1, 7 },
    { 13, 0, 0, 7 },
    { 13, 1, 2147483647, 22 },
    { 13, 2, -1, 7 },
    { 13, 3, -1, 7 },
    { 13, 100, -1, 7 },
    { 14, 0, 0, 7 },
    { 14, 1, -1, 7 },
    { 14, 2, -1, 7 },
    { 14, 3, -1, 7 },
    { 14, 100, -1, 7 },
    { 15, 0, 0, 7 },
    { 15, 1, 2147483647, 22 },
    { 15, 2, 2147483647, 22 },
    { 15, 3, 2147483647, 22 },
    { 15, 100, 2147483647, 22 },
};
typedef int (*COMPARE_FUNC)(const char *LeftString, const char *RightString, size_t Count);
typedef int (*LOCALE_COMPARE_FUNC)(const char *LeftString, const char *RightString, _locale_t Locale);

static int CallStrcoll(const char *LeftString, const char *RightString, size_t Count)
{
    (void)Count;
    return strcoll(LeftString, RightString);
}

static int CallStricoll(const char *LeftString, const char *RightString, size_t Count)
{
    (void)Count;
    return _stricoll(LeftString, RightString);
}

static int CallStrncoll(const char *LeftString, const char *RightString, size_t Count)
{
    return _strncoll(LeftString, RightString, Count);
}

static int CallStrnicoll(const char *LeftString, const char *RightString, size_t Count)
{
    return _strnicoll(LeftString, RightString, Count);
}

static int CallLocaleCompare(const char *LeftString, const char *RightString, _locale_t Locale)
{
    return _stricoll_l(LeftString, RightString, Locale);
}

static void RunCases(const char *FunctionName, COMPARE_FUNC Function, const COLL_CASE *Cases, size_t CaseCount)
{
    size_t Index;

    for (Index = 0; Index < CaseCount; ++Index)
    {
        int Result;
        int Error;

        errno = 7;
        Result = Function(Left[Cases[Index].Pair], Right[Cases[Index].Pair], (size_t)Cases[Index].Count);
        Error = errno;
        ok(Result == Cases[Index].Expected && Error == Cases[Index].ExpectedError,
           "%s pair %u count %d: expected result %d error %d, got result %d error %d\n",
           FunctionName, Cases[Index].Pair, Cases[Index].Count,
           Cases[Index].Expected, Cases[Index].ExpectedError, Result, Error);
    }
}

static void RunLocaleCases(const char *FunctionName, const COLL_CASE *Cases, size_t CaseCount, _locale_t Locale)
{
    size_t Index;

    for (Index = 0; Index < CaseCount; ++Index)
    {
        int Result;
        int Error;

        errno = 7;
        Result = CallLocaleCompare(Left[Cases[Index].Pair], Right[Cases[Index].Pair], Locale);
        Error = errno;
        ok(Result == Cases[Index].Expected && Error == Cases[Index].ExpectedError,
           "%s pair %u: expected result %d error %d, got result %d error %d\n",
           FunctionName, Cases[Index].Pair,
           Cases[Index].Expected, Cases[Index].ExpectedError, Result, Error);
    }
}

START_TEST(string_collate)
{
    _locale_t CLocale = _create_locale(LC_COLLATE, "C");
    _locale_t Japanese = _create_locale(LC_COLLATE, ".932");
    const char *LocaleName;

    ok(CLocale != NULL, "Could not create the C collation locale\n");
    ok(Japanese != NULL, "Could not create the CP932 collation locale\n");
    if (CLocale)
        RunLocaleCases("stricoll_l(C)", LocaleCCases, sizeof(LocaleCCases) / sizeof(LocaleCCases[0]), CLocale);
    if (Japanese)
        RunLocaleCases("stricoll_l(.932)", Locale932Cases, sizeof(Locale932Cases) / sizeof(Locale932Cases[0]), Japanese);

    LocaleName = setlocale(LC_COLLATE, "Japanese_Japan.932");
    ok(LocaleName != NULL && strcmp(LocaleName, "Japanese_Japan.932") == 0,
       "Could not select the Japanese collation locale: %s\n", LocaleName ? LocaleName : "null");
    if (LocaleName)
    {
        RunCases("strcoll", CallStrcoll, StrcollCases, sizeof(StrcollCases) / sizeof(StrcollCases[0]));
        RunCases("stricoll", CallStricoll, StricollCases, sizeof(StricollCases) / sizeof(StricollCases[0]));
        RunCases("strncoll", CallStrncoll, StrncollCases, sizeof(StrncollCases) / sizeof(StrncollCases[0]));
        RunCases("strnicoll", CallStrnicoll, StrnicollCases, sizeof(StrnicollCases) / sizeof(StrnicollCases[0]));
    }

    setlocale(LC_COLLATE, "C");
    if (Japanese)
        _free_locale(Japanese);
    if (CLocale)
        _free_locale(CLocale);
}
