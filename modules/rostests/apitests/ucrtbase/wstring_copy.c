/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wide string copy and append behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *WcsCopyFn)(wchar_t *, const wchar_t *);
typedef wchar_t *(__cdecl *WcsNCopyFn)(wchar_t *, const wchar_t *, size_t);

typedef struct
{
    const char *Function;
    unsigned int Index;
    int Result;
    int Error;
    const char *Hex;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"wcscpy", 0, 0, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcscpy", 1, 0, 7, "006100620063007a0000aaaaaaaaaaaaaaaaaaaa"},
    {"wcscpy", 2, 0, 7, "006100e4042f007a0000aaaaaaaaaaaaaaaaaaaa"},
    {"wcsncpy", 0, 0, 7, "006100620063aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcsncpy", 1, 0, 7, "006100620063000000000000aaaaaaaaaaaaaaaa"},
    {"wcsncpy", 2, 0, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcsncpy", 3, 0, 7, "0000000000000000aaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcsncpy", 4, 0, 7, "006100e4042f007a00000000aaaaaaaaaaaaaaaa"},
    {"wcsncpy", 5, 0, 7, "00610062aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcscat", 0, 0, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcscat", 1, 0, 7, "006100620000aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcscat", 2, 0, 7, "006300640000aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcscat", 3, 0, 7, "006100e40078007a0000aaaaaaaaaaaaaaaaaaaa"},
    {"wcsncat", 0, 0, 7, "006100620000aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcsncat", 1, 0, 7, "00610062006300640000aaaaaaaaaaaaaaaaaaaa"},
    {"wcsncat", 2, 0, 7, "00610062006300640000aaaaaaaaaaaaaaaaaaaa"},
    {"wcsncat", 3, 0, 7, "00610062006300640000aaaaaaaaaaaaaaaaaaaa"},
    {"wcsncat", 4, 0, 7, "006100620000aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"wcsncat", 5, 0, 7, "006100e4007a007a0000aaaaaaaaaaaaaaaaaaaa"},
};

static unsigned int CheckedRows;

static void CheckRow(const char *Function, unsigned int Index, int Result, int Error, const char *Hex)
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
    ok(!strcmp(Hex, Expected->Hex), "Row %u: expected bytes %s, got %s\n",
       CheckedRows - 1, Expected->Hex, Hex);
}

static void ResetBuffer(wchar_t *Buffer)
{
    unsigned int i;
    for (i = 0; i < 10; ++i)
        Buffer[i] = 0xaaaa;
}

static void FormatHex(const wchar_t *Buffer, char *Hex)
{
    static const char Digits[] = "0123456789abcdef";
    unsigned int i;

    for (i = 0; i < 10; ++i)
    {
        unsigned int Value = (unsigned int)Buffer[i];
        Hex[i * 4] = Digits[(Value >> 12) & 15];
        Hex[i * 4 + 1] = Digits[(Value >> 8) & 15];
        Hex[i * 4 + 2] = Digits[(Value >> 4) & 15];
        Hex[i * 4 + 3] = Digits[Value & 15];
    }
    Hex[40] = '\0';
}

START_TEST(wstring_copy)
{
    static const wchar_t High[] = {L'a', 0x00e4, 0x042f, L'z', 0};
    static const wchar_t HighInitial[] = {L'a', 0x00e4, 0};
    static const wchar_t HighAppend[] = {L'x', L'z', 0};
    static const wchar_t CopyCases[][8] = {{0}, L"abcz", {L'a', 0x00e4, 0x042f, L'z', 0}};
    static const struct
    {
        const wchar_t *Source;
        size_t Count;
    } NcopyCases[] =
    {
        {L"abc", 3}, {L"abc", 6}, {L"abc", 0}, {L"", 4}, {High, 6}, {L"abc", 2},
    };
    static const struct
    {
        const wchar_t *Initial;
        const wchar_t *Append;
    } CatCases[] =
    {
        {L"", L""}, {L"ab", L""}, {L"", L"cd"}, {HighInitial, HighAppend},
    };
    static const struct
    {
        const wchar_t *Initial;
        const wchar_t *Append;
        size_t Count;
    } NcatCases[] =
    {
        {L"ab", L"cd", 0}, {L"ab", L"cdef", 2}, {L"ab", L"cd", 2},
        {L"ab", L"cd", 9}, {L"ab", L"", 3}, {HighInitial, L"zz", 4},
    };
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    WcsCopyFn Wcscpy = (WcsCopyFn)GetProcAddress(Module, "wcscpy");
    WcsNCopyFn Wcsncpy = (WcsNCopyFn)GetProcAddress(Module, "wcsncpy");
    WcsCopyFn Wcscat = (WcsCopyFn)GetProcAddress(Module, "wcscat");
    WcsNCopyFn Wcsncat = (WcsNCopyFn)GetProcAddress(Module, "wcsncat");
    wchar_t Buffer[10];
    char Hex[41];
    unsigned int Index;

    ok(Wcscpy != NULL, "wcscpy export is missing\n");
    ok(Wcsncpy != NULL, "wcsncpy export is missing\n");
    ok(Wcscat != NULL, "wcscat export is missing\n");
    ok(Wcsncat != NULL, "wcsncat export is missing\n");
    if (!Wcscpy || !Wcsncpy || !Wcscat || !Wcsncat)
        return;

    for (Index = 0; Index < ARRAYSIZE(CopyCases); ++Index)
    {
        wchar_t *Result;
        ResetBuffer(Buffer);
        errno = 7;
        Result = Wcscpy(Buffer, CopyCases[Index]);
        FormatHex(Buffer, Hex);
        CheckRow("wcscpy", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(NcopyCases); ++Index)
    {
        wchar_t *Result;
        ResetBuffer(Buffer);
        errno = 7;
        Result = Wcsncpy(Buffer, NcopyCases[Index].Source, NcopyCases[Index].Count);
        FormatHex(Buffer, Hex);
        CheckRow("wcsncpy", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(CatCases); ++Index)
    {
        wchar_t *Result;
        ResetBuffer(Buffer);
        memcpy(Buffer, CatCases[Index].Initial, (wcslen(CatCases[Index].Initial) + 1) * sizeof(wchar_t));
        errno = 7;
        Result = Wcscat(Buffer, CatCases[Index].Append);
        FormatHex(Buffer, Hex);
        CheckRow("wcscat", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(NcatCases); ++Index)
    {
        wchar_t *Result;
        ResetBuffer(Buffer);
        memcpy(Buffer, NcatCases[Index].Initial, (wcslen(NcatCases[Index].Initial) + 1) * sizeof(wchar_t));
        errno = 7;
        Result = Wcsncat(Buffer, NcatCases[Index].Append, NcatCases[Index].Count);
        FormatHex(Buffer, Hex);
        CheckRow("wcsncat", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
