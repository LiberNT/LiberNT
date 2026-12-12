/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow string mutation behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>

typedef char *(__cdecl *StrSetFn)(char *, int);
typedef char *(__cdecl *StrNSetFn)(char *, int, size_t);
typedef char *(__cdecl *StrRevFn)(char *);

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
    {"_strset", 0, 0, 7, "00aaaaaaaaaaaaaaaaaa"},
    {"_strset", 1, 0, 7, "78787800aaaaaaaaaaaa"},
    {"_strset", 2, 0, 7, "ffffff00aaaaaaaaaaaa"},
    {"_strnset", 0, 0, 7, "61626300aaaaaaaaaaaa"},
    {"_strnset", 1, 0, 7, "78786300aaaaaaaaaaaa"},
    {"_strnset", 2, 0, 7, "78787800aaaaaaaaaaaa"},
    {"_strnset", 3, 0, 7, "ffff6300aaaaaaaaaaaa"},
    {"_strnset", 4, 0, 7, "00aaaaaaaaaaaaaaaaaa"},
    {"_strrev", 0, 0, 7, "00aaaaaaaaaaaaaaaaaa"},
    {"_strrev", 1, 0, 7, "6100aaaaaaaaaaaaaaaa"},
    {"_strrev", 2, 0, 7, "6463626100aaaaaaaaaa"},
    {"_strrev", 3, 0, 7, "7aff6100aaaaaaaaaaaa"},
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

static void ResetBuffer(char *Buffer, const char *Initial)
{
    memset(Buffer, 0xaa, 10);
    memcpy(Buffer, Initial, strlen(Initial) + 1);
}

static void FormatHex(const char *Buffer, char *Hex)
{
    static const char Digits[] = "0123456789abcdef";
    unsigned int i;

    for (i = 0; i < 10; ++i)
    {
        unsigned int Value = (unsigned char)Buffer[i];
        Hex[i * 2] = Digits[Value >> 4];
        Hex[i * 2 + 1] = Digits[Value & 15];
    }
    Hex[20] = '\0';
}

START_TEST(string_set)
{
    static const char HighInitial[] = {'a', (char)0xff, 'z', 0};
    static const char *SetCases[] = {"", "abc", "abc"};
    static const int SetValues[] = {'x', 'x', 0x1ff};
    static const struct
    {
        const char *Initial;
        int Value;
        size_t Count;
    } NsetCases[] =
    {
        {"abc", 'x', 0}, {"abc", 'x', 2}, {"abc", 'x', 5}, {"abc", 0x1ff, 2}, {"", 'x', 3},
    };
    static const char *RevCases[] = {"", "a", "abcd", HighInitial};
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    StrSetFn Strset = (StrSetFn)GetProcAddress(Module, "_strset");
    StrNSetFn Strnset = (StrNSetFn)GetProcAddress(Module, "_strnset");
    StrRevFn Strrev = (StrRevFn)GetProcAddress(Module, "_strrev");
    char Buffer[10];
    char Hex[21];
    unsigned int Index;

    ok(Strset != NULL, "_strset export is missing\n");
    ok(Strnset != NULL, "_strnset export is missing\n");
    ok(Strrev != NULL, "_strrev export is missing\n");
    if (!Strset || !Strnset || !Strrev)
        return;

    for (Index = 0; Index < ARRAYSIZE(SetCases); ++Index)
    {
        char *Result;
        ResetBuffer(Buffer, SetCases[Index]);
        errno = 7;
        Result = Strset(Buffer, SetValues[Index]);
        FormatHex(Buffer, Hex);
        CheckRow("_strset", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(NsetCases); ++Index)
    {
        char *Result;
        ResetBuffer(Buffer, NsetCases[Index].Initial);
        errno = 7;
        Result = Strnset(Buffer, NsetCases[Index].Value, NsetCases[Index].Count);
        FormatHex(Buffer, Hex);
        CheckRow("_strnset", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(RevCases); ++Index)
    {
        char *Result;
        ResetBuffer(Buffer, RevCases[Index]);
        errno = 7;
        Result = Strrev(Buffer);
        FormatHex(Buffer, Hex);
        CheckRow("_strrev", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
