/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test CRT string duplication behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef char *(__cdecl *StrDupFn)(const char *);
typedef wchar_t *(__cdecl *WcsDupFn)(const wchar_t *);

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
    {"_strdup", 0, 1, 7, "00"},
    {"_strdup", 1, 1, 7, "6162637a00"},
    {"_strdup", 2, 1, 7, "61ff7a00"},
    {"_wcsdup", 0, 1, 7, "0000"},
    {"_wcsdup", 1, 1, 7, "006100620063007a0000"},
    {"_wcsdup", 2, 1, 7, "006100e4042f007a0000"},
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

static void FormatNarrowHex(const char *String, char *Hex)
{
    static const char Digits[] = "0123456789abcdef";
    size_t Length = strlen(String) + 1;
    size_t i;

    for (i = 0; i < Length; ++i)
    {
        unsigned int Value = (unsigned char)String[i];
        Hex[i * 2] = Digits[Value >> 4];
        Hex[i * 2 + 1] = Digits[Value & 15];
    }
    Hex[Length * 2] = '\0';
}

static void FormatWideHex(const wchar_t *String, char *Hex)
{
    static const char Digits[] = "0123456789abcdef";
    size_t Length = wcslen(String) + 1;
    size_t i;

    for (i = 0; i < Length; ++i)
    {
        unsigned int Value = (unsigned int)String[i];
        Hex[i * 4] = Digits[(Value >> 12) & 15];
        Hex[i * 4 + 1] = Digits[(Value >> 8) & 15];
        Hex[i * 4 + 2] = Digits[(Value >> 4) & 15];
        Hex[i * 4 + 3] = Digits[Value & 15];
    }
    Hex[Length * 4] = '\0';
}

START_TEST(string_duplicate)
{
    static const char CopyCases[][8] = {"", "abcz", {'a', (char)0xff, 'z', 0}};
    static const wchar_t WCopyCases[][8] = {{0}, L"abcz", {L'a', 0x00e4, 0x042f, L'z', 0}};
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    StrDupFn Strdup = (StrDupFn)GetProcAddress(Module, "_strdup");
    WcsDupFn Wcsdup = (WcsDupFn)GetProcAddress(Module, "_wcsdup");
    char Hex[41];
    unsigned int Index;

    ok(Strdup != NULL, "_strdup export is missing\n");
    ok(Wcsdup != NULL, "_wcsdup export is missing\n");
    if (!Strdup || !Wcsdup)
        return;

    for (Index = 0; Index < ARRAYSIZE(CopyCases); ++Index)
    {
        char *Result;
        errno = 7;
        Result = Strdup(CopyCases[Index]);
        if (Result)
            FormatNarrowHex(Result, Hex);
        else
            Hex[0] = '\0';
        CheckRow("_strdup", Index, Result != NULL, errno, Hex);
        free(Result);
    }

    for (Index = 0; Index < ARRAYSIZE(WCopyCases); ++Index)
    {
        wchar_t *Result;
        errno = 7;
        Result = Wcsdup(WCopyCases[Index]);
        if (Result)
            FormatWideHex(Result, Hex);
        else
            Hex[0] = '\0';
        CheckRow("_wcsdup", Index, Result != NULL, errno, Hex);
        free(Result);
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
