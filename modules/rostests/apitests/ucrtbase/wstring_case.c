/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wide string case conversion behavior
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
    {"_wcslwr", 0, 1, 22, "-"},
    {"_wcsupr", 0, 1, 22, "-"},
    {"_wcslwr_l", 0, 1, 22, "-"},
    {"_wcsupr_l", 0, 1, 22, "-"},
    {"_wcslwr_cp1252", 0, 1, 22, "-"},
    {"_wcsupr_cp1252", 0, 1, 22, "-"},
    {"_wcslwr", 1, 1, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr", 1, 1, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr_l", 1, 1, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr_l", 1, 1, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr_cp1252", 1, 1, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr_cp1252", 1, 1, 7, "0000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr", 2, 1, 7, "6100620063002d007a007a003000390021000000aaaaaaaa"},
    {"_wcsupr", 2, 1, 7, "4100420043002d005a005a003000390021000000aaaaaaaa"},
    {"_wcslwr_l", 2, 1, 7, "6100620063002d007a007a003000390021000000aaaaaaaa"},
    {"_wcsupr_l", 2, 1, 7, "4100420043002d005a005a003000390021000000aaaaaaaa"},
    {"_wcslwr_cp1252", 2, 1, 7, "6100620063002d007a007a003000390021000000aaaaaaaa"},
    {"_wcsupr_cp1252", 2, 1, 7, "4100420043002d005a005a003000390021000000aaaaaaaa"},
    {"_wcslwr", 3, 1, 7, "6100c4007a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr", 3, 1, 7, "4100c4005a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr_l", 3, 1, 7, "6100c4007a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr_l", 3, 1, 7, "4100c4005a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr_cp1252", 3, 1, 7, "6100e4007a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr_cp1252", 3, 1, 7, "4100c4005a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr", 4, 1, 7, "6100e4007a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr", 4, 1, 7, "4100e4005a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr_l", 4, 1, 7, "6100e4007a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr_l", 4, 1, 7, "4100e4005a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcslwr_cp1252", 4, 1, 7, "6100e4007a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_wcsupr_cp1252", 4, 1, 7, "4100c4005a000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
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

START_TEST(wstring_case)
{
    static const wchar_t Empty[] = {0};
    static const wchar_t Mixed[] = L"AbC-zZ09!";
    static const wchar_t Upper[] = {L'A', 0x00c4, L'Z', 0};
    static const wchar_t Lower[] = {L'a', 0x00e4, L'z', 0};
    static const struct { const wchar_t *Text; size_t Length; } Inputs[] =
    {
        {NULL, 0}, {Empty, 1}, {Mixed, 10}, {Upper, 4}, {Lower, 4},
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
            wchar_t Buffer[12];
            char Hex[49];
            wchar_t *Result;
            int Error;
            const char *Names[] = {"_wcslwr", "_wcsupr", "_wcslwr_l", "_wcsupr_l", "_wcslwr_cp1252", "_wcsupr_cp1252"};
            unsigned int j;

            for (j = 0; j < 6; j++)
            {
                memset(Buffer, 0xaa, sizeof(Buffer));
                if (Inputs[i].Text)
                    memcpy(Buffer, Inputs[i].Text, Inputs[i].Length * sizeof(*Inputs[i].Text));
                errno = 7;
                if (j == 0) Result = _wcslwr(Inputs[i].Text ? Buffer : NULL);
                else if (j == 1) Result = _wcsupr(Inputs[i].Text ? Buffer : NULL);
                else if (j == 2) Result = _wcslwr_l(Inputs[i].Text ? Buffer : NULL, CLocale);
                else if (j == 3) Result = _wcsupr_l(Inputs[i].Text ? Buffer : NULL, CLocale);
                else if (j == 4) Result = _wcslwr_l(Inputs[i].Text ? Buffer : NULL, Cp1252);
                else Result = _wcsupr_l(Inputs[i].Text ? Buffer : NULL, Cp1252);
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

