/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test ordinal string comparison behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef int (__cdecl *MemcmpFn)(const void *, const void *, size_t);
typedef int (__cdecl *StrcmpFn)(const char *, const char *);
typedef int (__cdecl *StrncmpFn)(const char *, const char *, size_t);
typedef int (__cdecl *WcscmpFn)(const wchar_t *, const wchar_t *);
typedef int (__cdecl *WcsncmpFn)(const wchar_t *, const wchar_t *, size_t);
typedef int (__cdecl *WcsicmpFn)(const wchar_t *, const wchar_t *);
typedef int (__cdecl *WcsnicmpFn)(const wchar_t *, const wchar_t *, size_t);

static unsigned int InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned int Line,
                                          uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++InvalidParameters;
}

typedef struct
{
    const char *Function;
    unsigned int Index;
    int Result;
    int Error;
    unsigned int Handlers;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"memcmp", 0, 0, 7, 0},
    {"memcmp", 1, 0, 7, 0},
    {"memcmp", 2, 0, 7, 0},
    {"memcmp", 3, -1, 7, 0},
    {"memcmp", 4, 1, 7, 0},
    {"memcmp", 5, 0, 7, 0},
    {"memcmp", 6, -1, 7, 0},
    {"memcmp", 7, 1, 7, 0},
    {"memcmp", 8, -1, 7, 0},
    {"memcmp", 9, -1, 7, 0},
    {"memcmp", 10, 1, 7, 0},
    {"memcmp", 11, 0, 7, 0},
    {"memcmp", 12, -1, 7, 0},
    {"memcmp", 13, 1, 7, 0},
    {"memcmp", 14, -1, 7, 0},
    {"memcmp", 15, 1, 7, 0},
    {"memcmp-large", 0, -1, 7, 0},
    {"memcmp-large", 1, -1, 7, 0},
    {"memcmp-large", 2, 1, 7, 0},
    {"memcmp-large", 3, -1, 7, 0},
    {"memcmp-large", 4, -1, 7, 0},
    {"memcmp-large", 5, 1, 7, 0},
    {"memcmp-large", 6, -1, 7, 0},
    {"memcmp-large", 7, -1, 7, 0},
    {"memcmp-large", 8, 1, 7, 0},
    {"memcmp-large", 9, -1, 7, 0},
    {"memcmp-large", 10, -1, 7, 0},
    {"memcmp-large", 11, -1, 7, 0},
    {"memcmp-large", 12, -1, 7, 0},
    {"memcmp-large", 13, -1, 7, 0},
    {"memcmp-large", 14, -1, 7, 0},
    {"memcmp-large", 15, 1, 7, 0},
    {"memcmp-large", 16, 1, 7, 0},
    {"memcmp-large", 17, -1, 7, 0},
    {"memcmp-large", 18, -1, 7, 0},
    {"strcmp", 0, 0, 7, 0},
    {"strcmp", 1, 0, 7, 0},
    {"strcmp", 2, -1, 7, 0},
    {"strcmp", 3, 1, 7, 0},
    {"strcmp", 4, -1, 7, 0},
    {"strcmp", 5, 1, 7, 0},
    {"strcmp", 6, 1, 7, 0},
    {"strcmp", 7, -1, 7, 0},
    {"strcmp", 8, -1, 7, 0},
    {"strcmp", 9, 1, 7, 0},
    {"strcmp", 10, -1, 7, 0},
    {"strcmp", 11, 0, 7, 0},
    {"strncmp", 0, 0, 7, 0},
    {"strncmp", 1, 0, 7, 0},
    {"strncmp", 2, -1, 7, 0},
    {"strncmp", 3, 1, 7, 0},
    {"strncmp", 4, 0, 7, 0},
    {"strncmp", 5, -1, 7, 0},
    {"strncmp", 6, 1, 7, 0},
    {"strncmp", 7, 0, 7, 0},
    {"strncmp", 8, 1, 7, 0},
    {"strncmp", 9, -1, 7, 0},
    {"strncmp", 10, 0, 7, 0},
    {"strncmp", 11, -1, 7, 0},
    {"wcscmp", 0, 0, 7, 0},
    {"wcscmp", 1, 0, 7, 0},
    {"wcscmp", 2, -1, 7, 0},
    {"wcscmp", 3, 1, 7, 0},
    {"wcscmp", 4, -1, 7, 0},
    {"wcscmp", 5, 1, 7, 0},
    {"wcscmp", 6, 1, 7, 0},
    {"wcscmp", 7, -1, 7, 0},
    {"wcscmp", 8, -1, 7, 0},
    {"wcscmp", 9, 1, 7, 0},
    {"wcscmp", 10, -1, 7, 0},
    {"wcscmp", 11, 1, 7, 0},
    {"wcscmp", 12, 0, 7, 0},
    {"wcsncmp", 0, 0, 7, 0},
    {"wcsncmp", 1, 0, 7, 0},
    {"wcsncmp", 2, -1, 7, 0},
    {"wcsncmp", 3, 1, 7, 0},
    {"wcsncmp", 4, 0, 7, 0},
    {"wcsncmp", 5, -99, 7, 0},
    {"wcsncmp", 6, 99, 7, 0},
    {"wcsncmp", 7, 0, 7, 0},
    {"wcsncmp", 8, 111, 7, 0},
    {"wcsncmp", 9, -111, 7, 0},
    {"wcsncmp", 10, -2048, 7, 0},
    {"wcsncmp", 11, 0, 7, 0},
    {"wcsncmp", 12, -23, 7, 0},
    {"wcsicmp", 0, 0, 7, 0},
    {"wcsicmp", 1, 0, 7, 0},
    {"wcsicmp", 2, -100, 7, 0},
    {"wcsicmp", 3, 100, 7, 0},
    {"wcsicmp", 4, 25, 7, 0},
    {"wcsicmp", 5, -25, 7, 0},
    {"wcsicmp", 6, -6, 7, 0},
    {"wcsicmp", 7, 31, 7, 0},
    {"wcsicmp", 8, -31, 7, 0},
    {"wcsicmp", 9, -40, 7, 0},
    {"wcsicmp", 10, -32, 7, 0},
    {"wcsicmp", 11, 32, 7, 0},
    {"wcsicmp", 12, -32, 7, 0},
    {"wcsicmp", 13, 32, 7, 0},
    {"wcsicmp", 14, -97, 7, 0},
    {"wcsicmp", 15, 97, 7, 0},
    {"wcsicmp", 16, 0, 7, 0},
    {"wcsicmp-null-left", 0, 2147483647, 22, 1},
    {"wcsicmp-null-right", 0, 2147483647, 22, 1},
    {"wcsicmp-null-both", 0, 2147483647, 22, 1},
    {"wcsnicmp", 0, 0, 7, 0},
    {"wcsnicmp", 1, 0, 7, 0},
    {"wcsnicmp", 2, 0, 7, 0},
    {"wcsnicmp", 3, -1, 7, 0},
    {"wcsnicmp", 4, 1, 7, 0},
    {"wcsnicmp", 5, -99, 7, 0},
    {"wcsnicmp", 6, 0, 7, 0},
    {"wcsnicmp", 7, 31, 7, 0},
    {"wcsnicmp", 8, -31, 7, 0},
    {"wcsnicmp", 9, -32, 7, 0},
    {"wcsnicmp", 10, 32, 7, 0},
    {"wcsnicmp", 11, -32, 7, 0},
    {"wcsnicmp", 12, 32, 7, 0},
    {"wcsnicmp", 13, 0, 7, 0},
    {"wcsnicmp", 14, 0, 7, 0},
    {"wcsnicmp", 15, -23, 7, 0},
    {"wcsnicmp-null-left", 0, 2147483647, 22, 1},
    {"wcsnicmp-null-right", 0, 2147483647, 22, 1},
    {"wcsnicmp-null-zero", 0, 2147483647, 22, 1},
    {"memcmp-null-both-zero", 0, 0, 7, 0},
    {"memcmp-null-left-zero", 0, 0, 7, 0},
    {"memcmp-null-right-zero", 0, 0, 7, 0},
};

static unsigned int CheckedRows;

static void CheckRow(const char *Function, unsigned int Index, int Result, int Error, unsigned int Handlers)
{
    const EXPECTED_ROW *Expected;

    ok(CheckedRows < ARRAYSIZE(ExpectedRows), "Unexpected extra row %u\n", CheckedRows);
    if (CheckedRows >= ARRAYSIZE(ExpectedRows))
        return;

    Expected = &ExpectedRows[CheckedRows++];
    /* Windows on ARM64 returns the difference of the first bytes that differ */
    if (!strcmp(Function, "memcmp") || !strcmp(Function, "memcmp-large") || !strcmp(Function, "strncmp"))
        Result = (Result > 0) - (Result < 0);
    ok(!strcmp(Function, Expected->Function), "Row %u: expected function %s, got %s\n",
       CheckedRows - 1, Expected->Function, Function);
    ok(Index == Expected->Index, "Row %u: expected index %u, got %u\n",
       CheckedRows - 1, Expected->Index, Index);
    ok(Result == Expected->Result, "Row %u: expected result %d, got %d\n",
       CheckedRows - 1, Expected->Result, Result);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
    ok(Handlers == Expected->Handlers, "Row %u: expected %u handlers, got %u\n",
       CheckedRows - 1, Expected->Handlers, Handlers);
}

START_TEST(ordinal_compare)
{
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    MemcmpFn Memcmp = (MemcmpFn)GetProcAddress(Ucrt, "memcmp");
    StrcmpFn Strcmp = (StrcmpFn)GetProcAddress(Ucrt, "strcmp");
    StrncmpFn Strncmp = (StrncmpFn)GetProcAddress(Ucrt, "strncmp");
    WcscmpFn Wcscmp = (WcscmpFn)GetProcAddress(Ucrt, "wcscmp");
    WcsncmpFn Wcsncmp = (WcsncmpFn)GetProcAddress(Ucrt, "wcsncmp");
    WcsicmpFn Wcsicmp = (WcsicmpFn)GetProcAddress(Ucrt, "_wcsicmp");
    WcsnicmpFn Wcsnicmp = (WcsnicmpFn)GetProcAddress(Ucrt, "_wcsnicmp");
    unsigned int Index;

    static const unsigned char MAbc[] = {'a', 'b', 'c', 'd'};
    static const unsigned char MAbd[] = {'a', 'b', 'd', 'd'};
    static const unsigned char MAbx[] = {'a', 'b', 'x', 'd'};
    static const unsigned char MHigh[] = {0x80, 0x00, 0xff, 0x10};
    static const unsigned char MLow[] = {0x7f, 0x00, 0xff, 0xf0};
    static const unsigned char MZero[] = {0x00, 0xff, 0x20};
    static const unsigned char MFf[] = {0xff, 0xff, 0x20};
    static const unsigned char MEmbeddedA[] = {'a', 0, 0x80, 0x10};
    static const unsigned char MEmbeddedB[] = {'a', 0, 0x80, 0x20};
    static const struct
    {
        const unsigned char *Left;
        const unsigned char *Right;
        size_t Count;
    } MemCases[] =
    {
        {MAbc, MAbc, sizeof(MAbc)},
        {MAbc, MAbd, 0},
        {MAbc, MAbd, 2},
        {MAbc, MAbd, 3},
        {MAbd, MAbc, 3},
        {MAbc, MAbx, 2},
        {MAbc, MAbx, 3},
        {MHigh, MLow, 1},
        {MLow, MHigh, 1},
        {MZero, MFf, 1},
        {MFf, MZero, 1},
        {MEmbeddedA, MEmbeddedB, 3},
        {MEmbeddedA, MEmbeddedB, 4},
        {MEmbeddedB, MEmbeddedA, 4},
        {MHigh + 3, MLow + 3, 1},
        {MLow + 3, MHigh + 3, 1},
    };

    static const struct
    {
        size_t Count;
        size_t Position;
        int Delta;
        size_t LeftOffset;
        size_t RightOffset;
    } MemLargeCases[] =
    {
        {7, 6, 1, 0, 0},
        {7, 6, 21, 0, 0},
        {7, 6, -21, 0, 0},
        {8, 7, 1, 0, 0},
        {8, 7, 21, 0, 0},
        {8, 7, -21, 0, 0},
        {9, 8, 1, 0, 0},
        {9, 8, 21, 0, 0},
        {9, 8, -21, 0, 0},
        {16, 15, 21, 0, 0},
        {32, 31, 21, 0, 0},
        {64, 63, 21, 0, 0},
        {64, 0, 21, 0, 0},
        {64, 32, 21, 0, 0},
        {64, 32, 64, 0, 0},
        {64, 32, -64, 0, 0},
        {64, 32, 21, 1, 0},
        {64, 32, 21, 0, 1},
        {64, 32, 21, 1, 1},
    };
    static unsigned char MBlockA[80];
    static unsigned char MBlockB[80];

    static const char SFirst[] = {'a', 0, 'z', 0};
    static const char SSecond[] = {'a', 0, 'b', 0};
    static const char SHigh[] = {(char)0xe9, 0};
    static const char SHighA[] = {'a', (char)0xe9, 0};
    static const struct
    {
        const char *Left;
        const char *Right;
    } StrCases[] =
    {
        {"", ""},
        {"orbit", "orbit"},
        {"orb", "orbit"},
        {"orbit", "orb"},
        {"R", "r"},
        {"r", "R"},
        {SHigh, "z"},
        {"z", SHigh},
        {"", "a"},
        {"a", ""},
        {"9", "A"},
        {SFirst, SSecond},
    };

    static const struct
    {
        const char *Left;
        const char *Right;
        size_t Count;
    } StrnCases[] =
    {
        {"abc", "abd", 0},
        {"abc", "abd", 2},
        {"abc", "abd", 3},
        {"abd", "abc", 3},
        {"z", "a", 0},
        {"ab", "abc", 3},
        {"abc", "ab", 3},
        {SFirst, SSecond, 4},
        {SHighA, "az", 2},
        {"az", SHighA, 2},
        {"abcd", "abzz", 2},
        {"abcd", "abzz", 3},
    };

    static const wchar_t WFirst[] = {L'a', 0, L'z', 0};
    static const wchar_t WSecond[] = {L'a', 0, L'b', 0};
    static const wchar_t WHigh[] = {0x00e9, 0};
    static const wchar_t WSurrogateLow[] = {0xd800, 0};
    static const wchar_t WSurrogateHigh[] = {0xe000, 0};
    static const wchar_t WAuml[] = {0x00c4, 0};
    static const wchar_t WAumlLower[] = {0x00e4, 0};
    static const wchar_t WCyrUpper[] = {0x0410, 0};
    static const wchar_t WCyrLower[] = {0x0430, 0};
    static const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
    } WcsCases[] =
    {
        {L"", L""},
        {L"orbit", L"orbit"},
        {L"orb", L"orbit"},
        {L"orbit", L"orb"},
        {L"R", L"r"},
        {L"r", L"R"},
        {WHigh, L"z"},
        {L"z", WHigh},
        {WSurrogateLow, WSurrogateHigh},
        {WSurrogateHigh, WSurrogateLow},
        {L"", L"a"},
        {L"a", L""},
        {WFirst, WSecond},
    };

    static const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
        size_t Count;
    } WcsnCases[] =
    {
        {L"abc", L"abd", 0},
        {L"abc", L"abd", 2},
        {L"abc", L"abd", 3},
        {L"abd", L"abc", 3},
        {L"z", L"a", 0},
        {L"ab", L"abc", 3},
        {L"abc", L"ab", 3},
        {WFirst, WSecond, 4},
        {WHigh, L"z", 1},
        {L"z", WHigh, 1},
        {WSurrogateLow, WSurrogateHigh, 1},
        {L"abcd", L"abzz", 2},
        {L"abcd", L"abzz", 3},
    };

    static const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
    } WcsiCases[] =
    {
        {L"", L""},
        {L"ABC", L"abc"},
        {L"abC", L"ABCD"},
        {L"AbCd", L"aBC"},
        {L"xZ", L"Xa"},
        {L"xa", L"xZ"},
        {L"[", L"A"},
        {L"Z", L"["},
        {L"[", L"Z"},
        {L"9", L"A"},
        {WAuml, WAumlLower},
        {WAumlLower, WAuml},
        {WCyrUpper, WCyrLower},
        {WCyrLower, WCyrUpper},
        {L"", L"a"},
        {L"a", L""},
        {WFirst, WSecond},
    };

    static const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
        size_t Count;
    } WcsniCases[] =
    {
        {L"aBcD", L"AbCd", 4},
        {L"a", L"z", 0},
        {L"AbcX", L"aBCy", 3},
        {L"AbcX", L"aBCy", 4},
        {L"aBCy", L"AbcX", 4},
        {L"ab", L"aBc", 3},
        {L"abcd", L"Azzz", 1},
        {L"Z", L"[", 1},
        {L"[", L"Z", 1},
        {WAuml, WAumlLower, 1},
        {WAumlLower, WAuml, 1},
        {WCyrUpper, WCyrLower, 1},
        {WCyrLower, WCyrUpper, 1},
        {WFirst, L"A", 4},
        {L"abcd", L"abzz", 2},
        {L"abcd", L"abzz", 3},
    };

    ok(Memcmp != NULL, "memcmp export is missing\n");
    ok(Strcmp != NULL, "strcmp export is missing\n");
    ok(Strncmp != NULL, "strncmp export is missing\n");
    ok(Wcscmp != NULL, "wcscmp export is missing\n");
    ok(Wcsncmp != NULL, "wcsncmp export is missing\n");
    ok(Wcsicmp != NULL, "_wcsicmp export is missing\n");
    ok(Wcsnicmp != NULL, "_wcsnicmp export is missing\n");
    if (!Memcmp || !Strcmp || !Strncmp || !Wcscmp || !Wcsncmp || !Wcsicmp || !Wcsnicmp)
        return;

    _set_invalid_parameter_handler(CountInvalidParameter);

    for (Index = 0; Index < ARRAYSIZE(MemCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = Memcmp(MemCases[Index].Left, MemCases[Index].Right, MemCases[Index].Count);
        CheckRow("memcmp", Index, Result, errno, 0);
    }

    for (Index = 0; Index < ARRAYSIZE(MemLargeCases); ++Index)
    {
        size_t Byte;
        int Result;

        for (Byte = 0; Byte < sizeof(MBlockA); ++Byte)
        {
            MBlockA[Byte] = (unsigned char)(0x30 + Byte);
            MBlockB[Byte] = (unsigned char)(0x30 + Byte);
        }
        MBlockB[MemLargeCases[Index].Position] =
            (unsigned char)(MBlockB[MemLargeCases[Index].Position] + MemLargeCases[Index].Delta);

        errno = 7;
        Result = Memcmp(MBlockA + MemLargeCases[Index].LeftOffset,
                        MBlockB + MemLargeCases[Index].RightOffset,
                        MemLargeCases[Index].Count);
        CheckRow("memcmp-large", Index, Result, errno, 0);
    }

    for (Index = 0; Index < ARRAYSIZE(StrCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = Strcmp(StrCases[Index].Left, StrCases[Index].Right);
        CheckRow("strcmp", Index, Result, errno, 0);
    }

    for (Index = 0; Index < ARRAYSIZE(StrnCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = Strncmp(StrnCases[Index].Left, StrnCases[Index].Right, StrnCases[Index].Count);
        CheckRow("strncmp", Index, Result, errno, 0);
    }

    for (Index = 0; Index < ARRAYSIZE(WcsCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = Wcscmp(WcsCases[Index].Left, WcsCases[Index].Right);
        CheckRow("wcscmp", Index, Result, errno, 0);
    }

    for (Index = 0; Index < ARRAYSIZE(WcsnCases); ++Index)
    {
        int Result;
        errno = 7;
        Result = Wcsncmp(WcsnCases[Index].Left, WcsnCases[Index].Right, WcsnCases[Index].Count);
        CheckRow("wcsncmp", Index, Result, errno, 0);
    }

    for (Index = 0; Index < ARRAYSIZE(WcsiCases); ++Index)
    {
        int Result;
        errno = 7;
        InvalidParameters = 0;
        Result = Wcsicmp(WcsiCases[Index].Left, WcsiCases[Index].Right);
        CheckRow("wcsicmp", Index, Result, errno, InvalidParameters);
    }

    errno = 7;
    InvalidParameters = 0;
    CheckRow("wcsicmp-null-left", 0, Wcsicmp(NULL, L"a"), errno, InvalidParameters);
    errno = 7;
    InvalidParameters = 0;
    CheckRow("wcsicmp-null-right", 0, Wcsicmp(L"a", NULL), errno, InvalidParameters);
    errno = 7;
    InvalidParameters = 0;
    CheckRow("wcsicmp-null-both", 0, Wcsicmp(NULL, NULL), errno, InvalidParameters);

    for (Index = 0; Index < ARRAYSIZE(WcsniCases); ++Index)
    {
        int Result;
        errno = 7;
        InvalidParameters = 0;
        Result = Wcsnicmp(WcsniCases[Index].Left, WcsniCases[Index].Right, WcsniCases[Index].Count);
        CheckRow("wcsnicmp", Index, Result, errno, InvalidParameters);
    }

    errno = 7;
    InvalidParameters = 0;
    CheckRow("wcsnicmp-null-left", 0, Wcsnicmp(NULL, L"a", 1), errno, InvalidParameters);
    errno = 7;
    InvalidParameters = 0;
    CheckRow("wcsnicmp-null-right", 0, Wcsnicmp(L"a", NULL, 1), errno, InvalidParameters);
    errno = 7;
    InvalidParameters = 0;
    CheckRow("wcsnicmp-null-zero", 0, Wcsnicmp(NULL, NULL, 0), errno, InvalidParameters);

    errno = 7;
    CheckRow("memcmp-null-both-zero", 0, Memcmp(NULL, NULL, 0), errno, 0);
    errno = 7;
    CheckRow("memcmp-null-left-zero", 0, Memcmp(NULL, MAbc, 0), errno, 0);
    errno = 7;
    CheckRow("memcmp-null-right-zero", 0, Memcmp(MAbc, NULL, 0), errno, 0);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
