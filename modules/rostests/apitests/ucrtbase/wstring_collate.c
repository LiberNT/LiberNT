#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>

typedef struct
{
    unsigned int Pair;
    int Count;
    int Expected;
    int ExpectedError;
} COLL_CASE;

static const wchar_t *const Left[] =
{
    L"", L"", L"a", L"abc", L"abc", L"ABC", L"ab", L"abc",
    L"aBcD", L"a1", L"a2", L"a!", L"orbit", L"\x3042", L"\xff71", L"\x00ff"
};
static const wchar_t *const Right[] =
{
    L"", L"a", L"", L"abc", L"ABC", L"abd", L"abc", L"ab",
    L"AbCd", L"a2", L"a10", L"aa", L"Orbital", L"\x3044", L"\xff72", L"\x00fe"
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
    { 13, -1, -2, 7 },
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
    { 15, -1, 1, 7 },
};

static const COLL_CASE WcscollCases[] =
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
    { 15, -1, 1, 7 },
};

static const COLL_CASE WcsicollCases[] =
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
    { 15, -1, 1, 7 },
};

static const COLL_CASE WcsncollCases[] =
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
    { 13, 1, -1, 7 },
    { 13, 2, -1, 7 },
    { 13, 3, -1, 7 },
    { 13, 100, -1, 7 },
    { 14, 0, 0, 7 },
    { 14, 1, -1, 7 },
    { 14, 2, -1, 7 },
    { 14, 3, -1, 7 },
    { 14, 100, -1, 7 },
    { 15, 0, 0, 7 },
    { 15, 1, 1, 7 },
    { 15, 2, 1, 7 },
    { 15, 3, 1, 7 },
    { 15, 100, 1, 7 },
};

static const COLL_CASE WcsnicollCases[] =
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
    { 13, 1, -1, 7 },
    { 13, 2, -1, 7 },
    { 13, 3, -1, 7 },
    { 13, 100, -1, 7 },
    { 14, 0, 0, 7 },
    { 14, 1, -1, 7 },
    { 14, 2, -1, 7 },
    { 14, 3, -1, 7 },
    { 14, 100, -1, 7 },
    { 15, 0, 0, 7 },
    { 15, 1, 1, 7 },
    { 15, 2, 1, 7 },
    { 15, 3, 1, 7 },
    { 15, 100, 1, 7 },
};
typedef int (*COMPARE_FUNC)(const wchar_t *LeftString, const wchar_t *RightString, size_t Count);
typedef int (*LOCALE_COMPARE_FUNC)(const wchar_t *LeftString, const wchar_t *RightString, _locale_t Locale);

static int CallWcscoll(const wchar_t *LeftString, const wchar_t *RightString, size_t Count)
{
    (void)Count;
    return wcscoll(LeftString, RightString);
}

static int CallWcsicoll(const wchar_t *LeftString, const wchar_t *RightString, size_t Count)
{
    (void)Count;
    return _wcsicoll(LeftString, RightString);
}

static int CallWcsncoll(const wchar_t *LeftString, const wchar_t *RightString, size_t Count)
{
    return _wcsncoll(LeftString, RightString, Count);
}

static int CallWcsnicoll(const wchar_t *LeftString, const wchar_t *RightString, size_t Count)
{
    return _wcsnicoll(LeftString, RightString, Count);
}

static int CallLocaleCompare(const wchar_t *LeftString, const wchar_t *RightString, _locale_t Locale)
{
    return _wcsicoll_l(LeftString, RightString, Locale);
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

START_TEST(wstring_collate)
{
    _locale_t CLocale = _create_locale(LC_COLLATE, "C");
    _locale_t Japanese = _create_locale(LC_COLLATE, ".932");
    const char *LocaleName;

    ok(CLocale != NULL, "Could not create the C collation locale\n");
    ok(Japanese != NULL, "Could not create the CP932 collation locale\n");
    if (CLocale)
        RunLocaleCases("wcsicoll_l(C)", LocaleCCases, sizeof(LocaleCCases) / sizeof(LocaleCCases[0]), CLocale);
    if (Japanese)
        RunLocaleCases("wcsicoll_l(.932)", Locale932Cases, sizeof(Locale932Cases) / sizeof(Locale932Cases[0]), Japanese);

    LocaleName = setlocale(LC_COLLATE, "Japanese_Japan.932");
    ok(LocaleName != NULL && strcmp(LocaleName, "Japanese_Japan.932") == 0,
       "Could not select the Japanese collation locale: %s\n", LocaleName ? LocaleName : "null");
    if (LocaleName)
    {
        RunCases("wcscoll", CallWcscoll, WcscollCases, sizeof(WcscollCases) / sizeof(WcscollCases[0]));
        RunCases("wcsicoll", CallWcsicoll, WcsicollCases, sizeof(WcsicollCases) / sizeof(WcsicollCases[0]));
        RunCases("wcsncoll", CallWcsncoll, WcsncollCases, sizeof(WcsncollCases) / sizeof(WcsncollCases[0]));
        RunCases("wcsnicoll", CallWcsnicoll, WcsnicollCases, sizeof(WcsnicollCases) / sizeof(WcsnicollCases[0]));
    }

    setlocale(LC_COLLATE, "C");
    if (Japanese)
        _free_locale(Japanese);
    if (CLocale)
        _free_locale(CLocale);
}
