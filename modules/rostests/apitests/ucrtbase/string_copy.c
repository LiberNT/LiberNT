/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow string copy and append behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>

typedef char *(__cdecl *StrCopyFn)(char *, const char *);
typedef char *(__cdecl *StrNCopyFn)(char *, const char *, size_t);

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
    {"strcpy", 0, 0, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"strcpy", 1, 0, 7, "6162637a00aaaaaaaaaaaaaa"},
    {"strcpy", 2, 0, 7, "61ff7a00aaaaaaaaaaaaaaaa"},
    {"strncpy", 0, 0, 7, "616263aaaaaaaaaaaaaaaaaa"},
    {"strncpy", 1, 0, 7, "616263000000aaaaaaaaaaaa"},
    {"strncpy", 2, 0, 7, "aaaaaaaaaaaaaaaaaaaaaaaa"},
    {"strncpy", 3, 0, 7, "00000000aaaaaaaaaaaaaaaa"},
    {"strncpy", 4, 0, 7, "61ff7a000000aaaaaaaaaaaa"},
    {"strncpy", 5, 0, 7, "6162aaaaaaaaaaaaaaaaaaaa"},
    {"strcat", 0, 0, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"strcat", 1, 0, 7, "616200aaaaaaaaaaaaaaaaaa"},
    {"strcat", 2, 0, 7, "636400aaaaaaaaaaaaaaaaaa"},
    {"strcat", 3, 0, 7, "61ff787a00aaaaaaaaaaaaaa"},
    {"strncat", 0, 0, 7, "616200aaaaaaaaaaaaaaaaaa"},
    {"strncat", 1, 0, 7, "6162636400aaaaaaaaaaaaaa"},
    {"strncat", 2, 0, 7, "6162636400aaaaaaaaaaaaaa"},
    {"strncat", 3, 0, 7, "6162636400aaaaaaaaaaaaaa"},
    {"strncat", 4, 0, 7, "616200aaaaaaaaaaaaaaaaaa"},
    {"strncat", 5, 0, 7, "61ff787a00aaaaaaaaaaaaaa"},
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

static void ResetBuffer(char *Buffer)
{
    memset(Buffer, 0xaa, 12);
}

static void FormatHex(const char *Buffer, char *Hex)
{
    static const char Digits[] = "0123456789abcdef";
    unsigned int i;

    for (i = 0; i < 12; ++i)
    {
        unsigned int Value = (unsigned char)Buffer[i];
        Hex[i * 2] = Digits[Value >> 4];
        Hex[i * 2 + 1] = Digits[Value & 15];
    }
    Hex[24] = '\0';
}

START_TEST(string_copy)
{
    static const char High[] = {'a', (char)0xff, 'z', 0};
    static const char HighInitial[] = {'a', (char)0xff, 0};
    static const char HighAppend[] = {'x', 'z', 0};
    static const char CopyCases[][8] = {"", "abcz", {'a', (char)0xff, 'z', 0}};
    static const struct
    {
        const char *Source;
        size_t Count;
    } NcopyCases[] =
    {
        {"abc", 3}, {"abc", 6}, {"abc", 0}, {"", 4}, {High, 6}, {"abc", 2},
    };
    static const struct
    {
        const char *Initial;
        const char *Append;
    } CatCases[] =
    {
        {"", ""}, {"ab", ""}, {"", "cd"}, {HighInitial, HighAppend},
    };
    static const struct
    {
        const char *Initial;
        const char *Append;
        size_t Count;
    } NcatCases[] =
    {
        {"ab", "cd", 0}, {"ab", "cdef", 2}, {"ab", "cd", 2},
        {"ab", "cd", 9}, {"ab", "", 3}, {HighInitial, HighAppend, 4},
    };
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    StrCopyFn Strcpy = (StrCopyFn)GetProcAddress(Module, "strcpy");
    StrNCopyFn Strncpy = (StrNCopyFn)GetProcAddress(Module, "strncpy");
    StrCopyFn Strcat = (StrCopyFn)GetProcAddress(Module, "strcat");
    StrNCopyFn Strncat = (StrNCopyFn)GetProcAddress(Module, "strncat");
    char Buffer[12];
    char Hex[25];
    unsigned int Index;

    ok(Strcpy != NULL, "strcpy export is missing\n");
    ok(Strncpy != NULL, "strncpy export is missing\n");
    ok(Strcat != NULL, "strcat export is missing\n");
    ok(Strncat != NULL, "strncat export is missing\n");
    if (!Strcpy || !Strncpy || !Strcat || !Strncat)
        return;

    for (Index = 0; Index < ARRAYSIZE(CopyCases); ++Index)
    {
        char *Result;
        ResetBuffer(Buffer);
        errno = 7;
        Result = Strcpy(Buffer, CopyCases[Index]);
        FormatHex(Buffer, Hex);
        CheckRow("strcpy", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(NcopyCases); ++Index)
    {
        char *Result;
        ResetBuffer(Buffer);
        errno = 7;
        Result = Strncpy(Buffer, NcopyCases[Index].Source, NcopyCases[Index].Count);
        FormatHex(Buffer, Hex);
        CheckRow("strncpy", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(CatCases); ++Index)
    {
        char *Result;
        ResetBuffer(Buffer);
        memcpy(Buffer, CatCases[Index].Initial, strlen(CatCases[Index].Initial) + 1);
        errno = 7;
        Result = Strcat(Buffer, CatCases[Index].Append);
        FormatHex(Buffer, Hex);
        CheckRow("strcat", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    for (Index = 0; Index < ARRAYSIZE(NcatCases); ++Index)
    {
        char *Result;
        ResetBuffer(Buffer);
        memcpy(Buffer, NcatCases[Index].Initial, strlen(NcatCases[Index].Initial) + 1);
        errno = 7;
        Result = Strncat(Buffer, NcatCases[Index].Append, NcatCases[Index].Count);
        FormatHex(Buffer, Hex);
        CheckRow("strncat", Index, Result ? (int)(Result - Buffer) : -1, errno, Hex);
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
