/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wide string search and span behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *WcsChrFn)(const wchar_t *, wchar_t);
typedef wchar_t *(__cdecl *WcsStrFn)(const wchar_t *, const wchar_t *);
typedef size_t (__cdecl *WcsSpnFn)(const wchar_t *, const wchar_t *);

typedef struct
{
    const char *Function;
    unsigned int Index;
    int Result;
    int Error;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"wcschr", 0, 0, 7},
    {"wcschr", 1, 6, 7},
    {"wcschr", 2, 7, 7},
    {"wcschr", 3, 4, 7},
    {"wcschr", 4, 5, 7},
    {"wcschr", 5, -1, 7},
    {"wcschr", 6, 1, 7},
    {"wcsrchr", 0, 3, 7},
    {"wcsrchr", 1, 6, 7},
    {"wcsrchr", 2, 7, 7},
    {"wcsrchr", 3, 4, 7},
    {"wcsrchr", 4, 5, 7},
    {"wcsrchr", 5, -1, 7},
    {"wcsrchr", 6, 1, 7},
    {"wcsstr", 0, 0, 7},
    {"wcsstr", 1, 0, 7},
    {"wcsstr", 2, 2, 7},
    {"wcsstr", 3, 6, 7},
    {"wcsstr", 4, 4, 7},
    {"wcsstr", 5, -1, 7},
    {"wcsstr", 6, 0, 7},
    {"wcsstr", 7, -1, 7},
    {"wcsspn", 0, 4, 7},
    {"wcsspn", 1, 1, 7},
    {"wcsspn", 2, 0, 7},
    {"wcsspn", 3, 0, 7},
    {"wcsspn", 4, 0, 7},
    {"wcsspn", 5, 0, 7},
    {"wcsspn", 6, 0, 7},
    {"wcsspn", 7, 1, 7},
    {"wcscspn", 0, 0, 7},
    {"wcscspn", 1, 0, 7},
    {"wcscspn", 2, 6, 7},
    {"wcscspn", 3, 7, 7},
    {"wcscspn", 4, 0, 7},
    {"wcscspn", 5, 4, 7},
    {"wcscspn", 6, 7, 7},
    {"wcscspn", 7, 0, 7},
    {"wcspbrk", 0, 0, 7},
    {"wcspbrk", 1, 0, 7},
    {"wcspbrk", 2, 6, 7},
    {"wcspbrk", 3, -1, 7},
    {"wcspbrk", 4, -1, 7},
    {"wcspbrk", 5, 4, 7},
    {"wcspbrk", 6, -1, 7},
    {"wcspbrk", 7, 0, 7},
};

static unsigned int CheckedRows;

static void CheckRow(const char *Function, unsigned int Index, int Result, int Error)
{
    const EXPECTED_ROW *Expected;

    ok(CheckedRows < ARRAYSIZE(ExpectedRows), "Unexpected extra row %u\n", CheckedRows);
    if (CheckedRows >= ARRAYSIZE(ExpectedRows))
        return;

    Expected = &ExpectedRows[CheckedRows++];
    ok(!strcmp(Function, Expected->Function), "Row %u: expected function %s, got %s\n",
       CheckedRows - 1, Expected->Function, Function);
    ok(Index == Expected->Index, "Row %u: expected index %u, got %u\n",
       CheckedRows - 1, Expected->Index, Index);
    ok(Result == Expected->Result, "Row %u: expected result %d, got %d\n",
       CheckedRows - 1, Expected->Result, Result);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
}

static int WideIndex(const void *Result, const wchar_t *Base)
{
    return Result ? (int)((const wchar_t *)Result - Base) : -1;
}

START_TEST(wstring_search)
{
    static const wchar_t Text[] = {L'a', L'b', L'c', L'a', 0x00e4, 0x042f, L'z', 0};
    static const wchar_t Empty[] = {0};
    static const wchar_t Needle[] = {0x00e4, 0x042f, 0};
    static const struct
    {
        wchar_t Character;
    } ChrCases[] =
    {
        {L'a'}, {L'z'}, {0}, {0x00e4}, {0x042f}, {L'q'}, {L'b'}
    };
    static const struct
    {
        const wchar_t *Needle;
        const wchar_t *Haystack;
    } StrCases[] =
    {
        {L"", Text},
        {L"a", Text},
        {L"ca", Text},
        {L"z", Text},
        {Needle, Text},
        {L"zz", Text},
        {L"", Empty},
        {L"a", Empty},
    };
    static const struct
    {
        const wchar_t *Set;
        const wchar_t *Haystack;
    } SpanCases[] =
    {
        {L"abc", Text},
        {L"a", Text},
        {L"z", Text},
        {L"", Text},
        {L"abc", Empty},
        {Needle, Text},
        {L"q", Text},
        {L"abcz", Text + 6},
    };
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    WcsChrFn Wcschr = (WcsChrFn)GetProcAddress(Module, "wcschr");
    WcsChrFn Wcsrchr = (WcsChrFn)GetProcAddress(Module, "wcsrchr");
    WcsStrFn Wcsstr = (WcsStrFn)GetProcAddress(Module, "wcsstr");
    WcsSpnFn Wcsspn = (WcsSpnFn)GetProcAddress(Module, "wcsspn");
    WcsSpnFn Wcscspn = (WcsSpnFn)GetProcAddress(Module, "wcscspn");
    WcsStrFn Wcspbrk = (WcsStrFn)GetProcAddress(Module, "wcspbrk");
    unsigned int Index;

    ok(Wcschr != NULL, "wcschr export is missing\n");
    ok(Wcsrchr != NULL, "wcsrchr export is missing\n");
    ok(Wcsstr != NULL, "wcsstr export is missing\n");
    ok(Wcsspn != NULL, "wcsspn export is missing\n");
    ok(Wcscspn != NULL, "wcscspn export is missing\n");
    ok(Wcspbrk != NULL, "wcspbrk export is missing\n");
    if (!Wcschr || !Wcsrchr || !Wcsstr || !Wcsspn || !Wcscspn || !Wcspbrk)
        return;

    for (Index = 0; Index < ARRAYSIZE(ChrCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = WideIndex(Wcschr(Text, ChrCases[Index].Character), Text);
        CheckRow("wcschr", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(ChrCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = WideIndex(Wcsrchr(Text, ChrCases[Index].Character), Text);
        CheckRow("wcsrchr", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(StrCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = WideIndex(Wcsstr(StrCases[Index].Haystack, StrCases[Index].Needle),
                           StrCases[Index].Haystack);
        CheckRow("wcsstr", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(SpanCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = (int)Wcsspn(SpanCases[Index].Haystack, SpanCases[Index].Set);
        CheckRow("wcsspn", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(SpanCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = (int)Wcscspn(SpanCases[Index].Haystack, SpanCases[Index].Set);
        CheckRow("wcscspn", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(SpanCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = WideIndex(Wcspbrk(SpanCases[Index].Haystack, SpanCases[Index].Set),
                           SpanCases[Index].Haystack);
        CheckRow("wcspbrk", Index, Result, errno);
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
