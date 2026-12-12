/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wide string mutation behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef wchar_t *(__cdecl *WcsSetFn)(wchar_t *, wchar_t);
typedef wchar_t *(__cdecl *WcsNSetFn)(wchar_t *, wchar_t, size_t);
typedef wchar_t *(__cdecl *WcsRevFn)(wchar_t *);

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
    {"_wcsset", 0, 0, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsset", 1, 0, 7, "0078007800780000aaaaaaaaaaaaaaaa"},
    {"_wcsset", 2, 0, 7, "00e400e400e40000aaaaaaaaaaaaaaaa"},
    {"_wcsnset", 0, 0, 7, "0061006200630000aaaaaaaaaaaaaaaa"},
    {"_wcsnset", 1, 0, 7, "0078007800630000aaaaaaaaaaaaaaaa"},
    {"_wcsnset", 2, 0, 7, "0078007800780000aaaaaaaaaaaaaaaa"},
    {"_wcsnset", 3, 0, 7, "00e400e400630000aaaaaaaaaaaaaaaa"},
    {"_wcsnset", 4, 0, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsrev", 0, 0, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsrev", 1, 0, 7, "00610000aaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsrev", 2, 0, 7, "00640063006200610000aaaaaaaaaaaa"},
    {"_wcsrev", 3, 0, 7, "007a042f00e400610000aaaaaaaaaaaa"},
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

static void ResetBuffer(wchar_t *Buffer, const wchar_t *Initial)
{
    unsigned int i;
    for (i = 0; i < 8; ++i)
        Buffer[i] = 0xaaaa;
    memcpy(Buffer, Initial, (wcslen(Initial) + 1) * sizeof(wchar_t));
}

static void FormatHex(const wchar_t *Buffer, char *Hex)
{
    static const char Digits[] = "0123456789abcdef";
    unsigned int i;

    for (i = 0; i < 8; ++i)
    {
        unsigned int Value = (unsigned int)Buffer[i];
        Hex[i * 4] = Digits[(Value >> 12) & 15];
        Hex[i * 4 + 1] = Digits[(Value >> 8) & 15];
        Hex[i * 4 + 2] = Digits[(Value >> 4) & 15];
        Hex[i * 4 + 3] = Digits[Value & 15];
    }
    Hex[32] = '\0';
}

START_TEST(wstring_set)
{
    static const wchar_t HighInitial[] = {L'a', 0x00e4, 0x042f, L'z', 0};
    static const wchar_t *SetCases[] = {L"", L"abc", L"abc"};
    static const wchar_t SetValues[] = {L'x', L'x', 0x00e4};
    static const struct
    {
        const wchar_t *Initial;
        wchar_t Value;
        size_t Count;
    } NsetCases[] =
    {
        {L"abc", L'x', 0}, {L"abc", L'x', 2}, {L"abc", L'x', 5}, {L"abc", 0x00e4, 2}, {L"", L'x', 3},
    };
    static const wchar_t *RevCases[] = {L"", L"a", L"abcd", HighInitial};
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    WcsSetFn Wcsset = (WcsSetFn)GetProcAddress(Module, "_wcsset");
    WcsNSetFn Wcsnset = (WcsNSetFn)GetProcAddress(Module, "_wcsnset");
    WcsRevFn Wcsrev = (WcsRevFn)GetProcAddress(Module, "_wcsrev");
    wchar_t Buffer[8];
    char Hex[33];
    unsigned int Index;

    ok(Wcsset != NULL, "_wcsset export is missing\n");
    ok(Wcsnset != NULL, "_wcsnset export is missing\n");
    ok(Wcsrev != NULL, "_wcsrev export is missing\n");
    if (!Wcsset || !Wcsnset || !Wcsrev)
        return;

    for (Index = 0; Index < ARRAYSIZE(SetCases); ++Index)
    {
        wchar_t *Result;
        ResetBuffer(Buffer, SetCases[Index]);
        errno = 7;
        Result = Wcsset(Buffer, SetValues[Index]);
        FormatHex(Buffer, Hex);
        CheckRow("_wcsset", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(NsetCases); ++Index)
    {
        wchar_t *Result;
        ResetBuffer(Buffer, NsetCases[Index].Initial);
        errno = 7;
        Result = Wcsnset(Buffer, NsetCases[Index].Value, NsetCases[Index].Count);
        FormatHex(Buffer, Hex);
        CheckRow("_wcsnset", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(RevCases); ++Index)
    {
        wchar_t *Result;
        ResetBuffer(Buffer, RevCases[Index]);
        errno = 7;
        Result = Wcsrev(Buffer);
        FormatHex(Buffer, Hex);
        CheckRow("_wcsrev", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
