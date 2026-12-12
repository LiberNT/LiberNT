/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow string search and span behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>

typedef char *(__cdecl *StrChrFn)(const char *, int);
typedef char *(__cdecl *StrStrFn)(const char *, const char *);
typedef size_t (__cdecl *StrSpnFn)(const char *, const char *);

typedef struct
{
    const char *Function;
    unsigned int Index;
    int Result;
    int Error;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"strchr", 0, 0, 7},
    {"strchr", 1, 5, 7},
    {"strchr", 2, 6, 7},
    {"strchr", 3, 4, 7},
    {"strchr", 4, 4, 7},
    {"strchr", 5, -1, 7},
    {"strchr", 6, 1, 7},
    {"strrchr", 0, 3, 7},
    {"strrchr", 1, 5, 7},
    {"strrchr", 2, 6, 7},
    {"strrchr", 3, 4, 7},
    {"strrchr", 4, 4, 7},
    {"strrchr", 5, -1, 7},
    {"strrchr", 6, 1, 7},
    {"strstr", 0, 0, 7},
    {"strstr", 1, 0, 7},
    {"strstr", 2, 2, 7},
    {"strstr", 3, 5, 7},
    {"strstr", 4, 4, 7},
    {"strstr", 5, -1, 7},
    {"strstr", 6, 0, 7},
    {"strstr", 7, -1, 7},
    {"strspn", 0, 4, 7},
    {"strspn", 1, 1, 7},
    {"strspn", 2, 0, 7},
    {"strspn", 3, 0, 7},
    {"strspn", 4, 0, 7},
    {"strspn", 5, 0, 7},
    {"strspn", 6, 0, 7},
    {"strspn", 7, 1, 7},
    {"strcspn", 0, 0, 7},
    {"strcspn", 1, 0, 7},
    {"strcspn", 2, 5, 7},
    {"strcspn", 3, 6, 7},
    {"strcspn", 4, 0, 7},
    {"strcspn", 5, 4, 7},
    {"strcspn", 6, 6, 7},
    {"strcspn", 7, 0, 7},
    {"strpbrk", 0, 0, 7},
    {"strpbrk", 1, 0, 7},
    {"strpbrk", 2, 5, 7},
    {"strpbrk", 3, -1, 7},
    {"strpbrk", 4, -1, 7},
    {"strpbrk", 5, 4, 7},
    {"strpbrk", 6, -1, 7},
    {"strpbrk", 7, 0, 7},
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

static int NarrowIndex(const void *Result, const char *Base)
{
    return Result ? (int)((const char *)Result - Base) : -1;
}

START_TEST(string_search)
{
    static const char Text[] = {'a', 'b', 'c', 'a', (char)0xff, 'z', 0};
    static const char Empty[] = {0};
    static const char HighNeedle[] = {(char)0xff, 'z', 0};
    static const struct
    {
        int Character;
    } ChrCases[] =
    {
        {'a'}, {'z'}, {0}, {0xff}, {0x1ff}, {'q'}, {'b'}
    };
    static const struct
    {
        const char *Needle;
        const char *Haystack;
    } StrCases[] =
    {
        {"", Text},
        {"a", Text},
        {"ca", Text},
        {"z", Text},
        {HighNeedle, Text},
        {"zz", Text},
        {"", Empty},
        {"a", Empty},
    };
    static const struct
    {
        const char *Set;
        const char *Haystack;
    } SpanCases[] =
    {
        {"abc", Text},
        {"a", Text},
        {"z", Text},
        {"", Text},
        {"abc", Empty},
        {"\xffz", Text},
        {"q", Text},
        {"abcz", Text + 5},
    };
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    StrChrFn Strchr = (StrChrFn)GetProcAddress(Module, "strchr");
    StrChrFn Strrchr = (StrChrFn)GetProcAddress(Module, "strrchr");
    StrStrFn Strstr = (StrStrFn)GetProcAddress(Module, "strstr");
    StrSpnFn Strspn = (StrSpnFn)GetProcAddress(Module, "strspn");
    StrSpnFn Strcspn = (StrSpnFn)GetProcAddress(Module, "strcspn");
    StrStrFn Strpbrk = (StrStrFn)GetProcAddress(Module, "strpbrk");
    unsigned int Index;

    ok(Strchr != NULL, "strchr export is missing\n");
    ok(Strrchr != NULL, "strrchr export is missing\n");
    ok(Strstr != NULL, "strstr export is missing\n");
    ok(Strspn != NULL, "strspn export is missing\n");
    ok(Strcspn != NULL, "strcspn export is missing\n");
    ok(Strpbrk != NULL, "strpbrk export is missing\n");
    if (!Strchr || !Strrchr || !Strstr || !Strspn || !Strcspn || !Strpbrk)
        return;

    for (Index = 0; Index < ARRAYSIZE(ChrCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = NarrowIndex(Strchr(Text, ChrCases[Index].Character), Text);
        CheckRow("strchr", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(ChrCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = NarrowIndex(Strrchr(Text, ChrCases[Index].Character), Text);
        CheckRow("strrchr", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(StrCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = NarrowIndex(Strstr(StrCases[Index].Haystack, StrCases[Index].Needle),
                             StrCases[Index].Haystack);
        CheckRow("strstr", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(SpanCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = (int)Strspn(SpanCases[Index].Haystack, SpanCases[Index].Set);
        CheckRow("strspn", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(SpanCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = (int)Strcspn(SpanCases[Index].Haystack, SpanCases[Index].Set);
        CheckRow("strcspn", Index, Result, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(SpanCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = NarrowIndex(Strpbrk(SpanCases[Index].Haystack, SpanCases[Index].Set),
                             SpanCases[Index].Haystack);
        CheckRow("strpbrk", Index, Result, errno);
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
