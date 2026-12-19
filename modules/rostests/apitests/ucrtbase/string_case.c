/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow string case conversion behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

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
    {"_strlwr", 0, 1, 22, "-"},
    {"_strupr", 0, 1, 22, "-"},
    {"_strlwr_l", 0, 1, 22, "-"},
    {"_strupr_l", 0, 1, 22, "-"},
    {"_strlwr_cp1252", 0, 1, 22, "-"},
    {"_strupr_cp1252", 0, 1, 22, "-"},
    {"_strlwr", 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"_strupr", 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"_strlwr_l", 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"_strupr_l", 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"_strlwr_cp1252", 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"_strupr_cp1252", 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaa"},
    {"_strlwr", 2, 1, 7, "6162632d7a7a30392100aaaa"},
    {"_strupr", 2, 1, 7, "4142432d5a5a30392100aaaa"},
    {"_strlwr_l", 2, 1, 7, "6162632d7a7a30392100aaaa"},
    {"_strupr_l", 2, 1, 7, "4142432d5a5a30392100aaaa"},
    {"_strlwr_cp1252", 2, 1, 7, "6162632d7a7a30392100aaaa"},
    {"_strupr_cp1252", 2, 1, 7, "4142432d5a5a30392100aaaa"},
    {"_strlwr", 3, 1, 7, "61c47a00aaaaaaaaaaaaaaaa"},
    {"_strupr", 3, 1, 7, "41c45a00aaaaaaaaaaaaaaaa"},
    {"_strlwr_l", 3, 1, 7, "61c47a00aaaaaaaaaaaaaaaa"},
    {"_strupr_l", 3, 1, 7, "41c45a00aaaaaaaaaaaaaaaa"},
    {"_strlwr_cp1252", 3, 1, 7, "61e47a00aaaaaaaaaaaaaaaa"},
    {"_strupr_cp1252", 3, 1, 7, "41c45a00aaaaaaaaaaaaaaaa"},
    {"_strlwr", 4, 1, 7, "61e47a00aaaaaaaaaaaaaaaa"},
    {"_strupr", 4, 1, 7, "41e45a00aaaaaaaaaaaaaaaa"},
    {"_strlwr_l", 4, 1, 7, "61e47a00aaaaaaaaaaaaaaaa"},
    {"_strupr_l", 4, 1, 7, "41e45a00aaaaaaaaaaaaaaaa"},
    {"_strlwr_cp1252", 4, 1, 7, "61e47a00aaaaaaaaaaaaaaaa"},
    {"_strupr_cp1252", 4, 1, 7, "41c45a00aaaaaaaaaaaaaaaa"},
};

static unsigned int CheckedRows;

static void __cdecl IgnoreInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                                           const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    UNREFERENCED_PARAMETER(Expression);
    UNREFERENCED_PARAMETER(Function);
    UNREFERENCED_PARAMETER(File);
    UNREFERENCED_PARAMETER(Line);
    UNREFERENCED_PARAMETER(Reserved);
}

static void CheckRow(const char *Function, unsigned int Index, int Result, int Error, const char *Hex)
{
    const EXPECTED_ROW *Expected;

    ok(CheckedRows < _countof(ExpectedRows), "unexpected row count\n");
    if (CheckedRows >= _countof(ExpectedRows))
        return;
    Expected = &ExpectedRows[CheckedRows++];
    ok(strcmp(Function, Expected->Function) == 0, "row %u function %s, expected %s\n", Index, Function, Expected->Function);
    ok(Index == Expected->Index, "row %u index %u\n", Expected->Index, Index);
    ok(Result == Expected->Result, "%s case %u result %d, expected %d\n", Function, Index, Result, Expected->Result);
    ok(Error == Expected->Error, "%s case %u errno %d, expected %d\n", Function, Index, Error, Expected->Error);
    ok(strcmp(Hex, Expected->Hex) == 0, "%s case %u bytes %s, expected %s\n", Function, Index, Hex, Expected->Hex);
}

static void BytesToHex(const void *Data, size_t Length, char *Hex)
{
    static const char Digits[] = "0123456789abcdef";
    const unsigned char *Bytes = Data;
    size_t i;

    for (i = 0; i < Length; i++)
    {
        Hex[i * 2] = Digits[Bytes[i] >> 4];
        Hex[i * 2 + 1] = Digits[Bytes[i] & 15];
    }
    Hex[Length * 2] = 0;
}

START_TEST(string_case)
{
    static const char Empty[] = "";
    static const char Mixed[] = "AbC-zZ09!";
    static const char Upper[] = {'A', (char)0xc4, 'Z', 0};
    static const char Lower[] = {'a', (char)0xe4, 'z', 0};
    static const struct { const char *Text; size_t Length; } Inputs[] =
    {
        {NULL, 0}, {Empty, sizeof(Empty)}, {Mixed, sizeof(Mixed)}, {Upper, sizeof(Upper)}, {Lower, sizeof(Lower)},
    };
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Cp1252 = _create_locale(LC_CTYPE, ".1252");
    _invalid_parameter_handler Previous;
    unsigned int i;

    ok(CLocale != NULL, "Could not create the C locale\n");
    ok(Cp1252 != NULL, "Could not create the cp1252 locale\n");
    Previous = _set_thread_local_invalid_parameter_handler(IgnoreInvalidParameter);
    if (CLocale && Cp1252)
    {
        for (i = 0; i < 5; i++)
        {
            char Buffer[12];
            char Hex[25];
            char *Result;
            int Error;
            const char *Names[] = {"_strlwr", "_strupr", "_strlwr_l", "_strupr_l", "_strlwr_cp1252", "_strupr_cp1252"};
            unsigned int j;

            for (j = 0; j < 6; j++)
            {
                memset(Buffer, 0xaa, sizeof(Buffer));
                if (Inputs[i].Text)
                    memcpy(Buffer, Inputs[i].Text, Inputs[i].Length);
                errno = 7;
                if (j == 0) Result = _strlwr(Inputs[i].Text ? Buffer : NULL);
                else if (j == 1) Result = _strupr(Inputs[i].Text ? Buffer : NULL);
                else if (j == 2) Result = _strlwr_l(Inputs[i].Text ? Buffer : NULL, CLocale);
                else if (j == 3) Result = _strupr_l(Inputs[i].Text ? Buffer : NULL, CLocale);
                else if (j == 4) Result = _strlwr_l(Inputs[i].Text ? Buffer : NULL, Cp1252);
                else Result = _strupr_l(Inputs[i].Text ? Buffer : NULL, Cp1252);
                Error = errno;
                if (Inputs[i].Text) BytesToHex(Buffer, sizeof(Buffer), Hex);
                else strcpy(Hex, "-");
                CheckRow(Names[j], i, Inputs[i].Text ? Result == Buffer : Result == NULL, Error, Hex);
            }
        }
    }
    _set_thread_local_invalid_parameter_handler(Previous);
    if (CLocale) _free_locale(CLocale);
    if (Cp1252) _free_locale(Cp1252);
    ok(CheckedRows == _countof(ExpectedRows), "%u rows checked, expected %u\n", CheckedRows, (unsigned int)_countof(ExpectedRows));
}

