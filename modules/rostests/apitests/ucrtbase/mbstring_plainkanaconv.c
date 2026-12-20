/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain hiragana and katakana conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include <string.h>

typedef struct
{
    unsigned int Input;
    unsigned int Hira;
    int HiraError;
    unsigned int Kata;
    int KataError;
} KA_ROW;

static const KA_ROW CRows[] =
{
    { 0x0, 0x0, 7, 0x0, 7 },
    { 0x20, 0x20, 7, 0x20, 7 },
    { 0x41, 0x41, 7, 0x41, 7 },
    { 0xb6, 0xb6, 7, 0xb6, 7 },
    { 0xff, 0xff, 7, 0xff, 7 },
    { 0x82, 0x82, 7, 0x82, 7 },
    { 0xa0, 0xa0, 7, 0xa0, 7 },
    { 0x824f, 0x824f, 7, 0x824f, 7 },
    { 0x829f, 0x829f, 7, 0x829f, 7 },
    { 0x82a0, 0x82a0, 7, 0x82a0, 7 },
    { 0x82aa, 0x82aa, 7, 0x82aa, 7 },
    { 0x82cc, 0x82cc, 7, 0x82cc, 7 },
    { 0x82dd, 0x82dd, 7, 0x82dd, 7 },
    { 0x82ee, 0x82ee, 7, 0x82ee, 7 },
    { 0x82f1, 0x82f1, 7, 0x82f1, 7 },
    { 0x82f2, 0x82f2, 7, 0x82f2, 7 },
    { 0x8340, 0x8340, 7, 0x8340, 7 },
    { 0x8341, 0x8341, 7, 0x8341, 7 },
    { 0x834b, 0x834b, 7, 0x834b, 7 },
    { 0x836d, 0x836d, 7, 0x836d, 7 },
    { 0x837e, 0x837e, 7, 0x837e, 7 },
    { 0x837f, 0x837f, 7, 0x837f, 7 },
    { 0x8390, 0x8390, 7, 0x8390, 7 },
    { 0x8393, 0x8393, 7, 0x8393, 7 },
    { 0x8394, 0x8394, 7, 0x8394, 7 },
    { 0xffff, 0xffff, 7, 0xffff, 7 },
};

static const KA_ROW Locale932Rows[] =
{
    { 0x0, 0x0, 7, 0x0, 7 },
    { 0x20, 0x20, 7, 0x20, 7 },
    { 0x41, 0x41, 7, 0x41, 7 },
    { 0xb6, 0xb6, 7, 0xb6, 7 },
    { 0xff, 0xff, 7, 0xff, 7 },
    { 0x82, 0x82, 7, 0x82, 7 },
    { 0xa0, 0xa0, 7, 0xa0, 7 },
    { 0x824f, 0x824f, 7, 0x824f, 7 },
    { 0x829f, 0x829f, 7, 0x829f, 7 },
    { 0x82a0, 0x82a0, 7, 0x82a0, 7 },
    { 0x82aa, 0x82aa, 7, 0x82aa, 7 },
    { 0x82cc, 0x82cc, 7, 0x82cc, 7 },
    { 0x82dd, 0x82dd, 7, 0x82dd, 7 },
    { 0x82ee, 0x82ee, 7, 0x82ee, 7 },
    { 0x82f1, 0x82f1, 7, 0x82f1, 7 },
    { 0x82f2, 0x82f2, 7, 0x82f2, 7 },
    { 0x8340, 0x8340, 7, 0x8340, 7 },
    { 0x8341, 0x8341, 7, 0x8341, 7 },
    { 0x834b, 0x834b, 7, 0x834b, 7 },
    { 0x836d, 0x836d, 7, 0x836d, 7 },
    { 0x837e, 0x837e, 7, 0x837e, 7 },
    { 0x837f, 0x837f, 7, 0x837f, 7 },
    { 0x8390, 0x8390, 7, 0x8390, 7 },
    { 0x8393, 0x8393, 7, 0x8393, 7 },
    { 0x8394, 0x8394, 7, 0x8394, 7 },
    { 0xffff, 0xffff, 7, 0xffff, 7 },
};

static const KA_ROW Mbcp932Rows[] =
{
    { 0x0, 0x0, 7, 0x0, 7 },
    { 0x20, 0x20, 7, 0x20, 7 },
    { 0x41, 0x41, 7, 0x41, 7 },
    { 0xb6, 0xb6, 7, 0xb6, 7 },
    { 0xff, 0xff, 7, 0xff, 7 },
    { 0x82, 0x82, 7, 0x82, 7 },
    { 0xa0, 0xa0, 7, 0xa0, 7 },
    { 0x824f, 0x824f, 7, 0x824f, 7 },
    { 0x829f, 0x829f, 7, 0x8340, 7 },
    { 0x82a0, 0x82a0, 7, 0x8341, 7 },
    { 0x82aa, 0x82aa, 7, 0x834b, 7 },
    { 0x82cc, 0x82cc, 7, 0x836d, 7 },
    { 0x82dd, 0x82dd, 7, 0x837e, 7 },
    { 0x82ee, 0x82ee, 7, 0x8390, 7 },
    { 0x82f1, 0x82f1, 7, 0x8393, 7 },
    { 0x82f2, 0x82f2, 7, 0x82f2, 7 },
    { 0x8340, 0x829f, 7, 0x8340, 7 },
    { 0x8341, 0x82a0, 7, 0x8341, 7 },
    { 0x834b, 0x82aa, 7, 0x834b, 7 },
    { 0x836d, 0x82cc, 7, 0x836d, 7 },
    { 0x837e, 0x82dd, 7, 0x837e, 7 },
    { 0x837f, 0x837f, 7, 0x837f, 7 },
    { 0x8390, 0x82ee, 7, 0x8390, 7 },
    { 0x8393, 0x82f1, 7, 0x8393, 7 },
    { 0x8394, 0x8394, 7, 0x8394, 7 },
    { 0xffff, 0xffff, 7, 0xffff, 7 },
};

static void RunRows(const char *State, const KA_ROW *Rows, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        unsigned int Hira;
        unsigned int Kata;
        int HiraError;
        int KataError;

        errno = 7;
        Hira = _mbctohira(Rows[Index].Input);
        HiraError = errno;
        errno = 7;
        Kata = _mbctokata(Rows[Index].Input);
        KataError = errno;
        ok(Hira == Rows[Index].Hira && HiraError == Rows[Index].HiraError,
           "%s row %Iu input %#x: expected hira %#x error %d, got %#x error %d\n",
           State, Index, Rows[Index].Input, Rows[Index].Hira, Rows[Index].HiraError,
           Hira, HiraError);
        ok(Kata == Rows[Index].Kata && KataError == Rows[Index].KataError,
           "%s row %Iu input %#x: expected kata %#x error %d, got %#x error %d\n",
           State, Index, Rows[Index].Input, Rows[Index].Kata, Rows[Index].KataError,
           Kata, KataError);
    }
}

START_TEST(mbstring_plainkanaconv)
{
    const char *LocaleName;
    int Original;
    int SetResult;
    int Current;

    LocaleName = setlocale(LC_CTYPE, "C");
    ok(LocaleName != NULL && strcmp(LocaleName, "C") == 0,
       "Could not select the C character locale: %s\n", LocaleName ? LocaleName : "null");
    RunRows("C", CRows, ARRAYSIZE(CRows));

    LocaleName = setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(LocaleName != NULL && strcmp(LocaleName, "Japanese_Japan.932") == 0,
       "Could not select the Japanese character locale: %s\n", LocaleName ? LocaleName : "null");
    RunRows("locale932", Locale932Rows, ARRAYSIZE(Locale932Rows));

    Original = _getmbcp();
    SetResult = _setmbcp(932);
    Current = _getmbcp();
    ok(Original == 0 && SetResult == 0 && Current == 932,
       "Expected original/set/current MBCP 0/0/932, got %d/%d/%d\n",
       Original, SetResult, Current);
    RunRows("mbcp932", Mbcp932Rows, ARRAYSIZE(Mbcp932Rows));

    _setmbcp(Original);
    setlocale(LC_CTYPE, "C");
}
