/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CharLowerW, CharUpperW and their buffer forms
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef struct _CASE_PAIR
{
    WCHAR Char;
    WCHAR Lower;
    WCHAR Upper;
} CASE_PAIR;

static const CASE_PAIR CasePairs[] =
{
    { 0x0041, 0x0061, 0x0041 },
    { 0x007a, 0x007a, 0x005a },
    { 0x00c0, 0x00e0, 0x00c0 },
    { 0x00c7, 0x00e7, 0x00c7 },
    { 0x00cb, 0x00eb, 0x00cb },
    { 0x00e0, 0x00e0, 0x00c0 },
    { 0x00df, 0x00df, 0x00df },
    { 0x00ff, 0x00ff, 0x0178 },
    { 0x00b5, 0x00b5, 0x00b5 },
    { 0x0130, 0x0130, 0x0130 },
    { 0x0131, 0x0131, 0x0131 },
    { 0x01c5, 0x01c5, 0x01c5 },
    { 0x03a3, 0x03c3, 0x03a3 },
    { 0x03c2, 0x03c2, 0x03c2 },
    { 0x0416, 0x0436, 0x0416 },
    { 0x0436, 0x0436, 0x0416 },
    { 0x1e9e, 0x1e9e, 0x1e9e },
    { 0x2160, 0x2170, 0x2160 },
    { 0x24b6, 0x24d0, 0x24b6 },
    { 0xff21, 0xff41, 0xff21 },
    { 0xd83d, 0xd83d, 0xd83d },
    { 0xde00, 0xde00, 0xde00 },
    { 0x2020, 0x2020, 0x2020 },
};

START_TEST(CharLowerUpper)
{
    WCHAR Lower[ARRAYSIZE(CasePairs) + 1], Upper[ARRAYSIZE(CasePairs) + 1], Buffer[3];
    ULONG i;
    DWORD Length;

    for (i = 0; i < ARRAYSIZE(CasePairs); i++)
    {
        Lower[i] = CasePairs[i].Char;
        Upper[i] = CasePairs[i].Char;
    }
    Lower[i] = UNICODE_NULL;
    Upper[i] = UNICODE_NULL;

    ok(CharLowerW(Lower) == Lower, "CharLowerW did not return its argument\n");
    ok(CharUpperW(Upper) == Upper, "CharUpperW did not return its argument\n");

    for (i = 0; i < ARRAYSIZE(CasePairs); i++)
    {
        WCHAR Char = CasePairs[i].Char;

        ok(Lower[i] == CasePairs[i].Lower, "CharLowerW(%04x) = %04x, expected %04x\n", Char, Lower[i], CasePairs[i].Lower);
        ok(Upper[i] == CasePairs[i].Upper, "CharUpperW(%04x) = %04x, expected %04x\n", Char, Upper[i], CasePairs[i].Upper);
        ok((WCHAR)(UINT_PTR)CharLowerW((LPWSTR)(UINT_PTR)Char) == CasePairs[i].Lower,
           "CharLowerW(%04x) as a character = %04x, expected %04x\n",
           Char, (WCHAR)(UINT_PTR)CharLowerW((LPWSTR)(UINT_PTR)Char), CasePairs[i].Lower);
        ok((WCHAR)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)Char) == CasePairs[i].Upper,
           "CharUpperW(%04x) as a character = %04x, expected %04x\n",
           Char, (WCHAR)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)Char), CasePairs[i].Upper);
    }

    /* The buffer forms convert the whole length, past an embedded NUL */
    Buffer[0] = 0x00c0;
    Buffer[1] = UNICODE_NULL;
    Buffer[2] = 0x00c7;
    Length = CharLowerBuffW(Buffer, ARRAYSIZE(Buffer));
    ok(Length == ARRAYSIZE(Buffer), "CharLowerBuffW returned %lu\n", Length);
    ok(Buffer[0] == 0x00e0, "Buffer[0] = %04x\n", Buffer[0]);
    ok(Buffer[1] == UNICODE_NULL, "Buffer[1] = %04x\n", Buffer[1]);
    ok(Buffer[2] == 0x00e7, "Buffer[2] = %04x\n", Buffer[2]);

    Length = CharUpperBuffW(Buffer, ARRAYSIZE(Buffer));
    ok(Length == ARRAYSIZE(Buffer), "CharUpperBuffW returned %lu\n", Length);
    ok(Buffer[0] == 0x00c0, "Buffer[0] = %04x\n", Buffer[0]);
    ok(Buffer[1] == UNICODE_NULL, "Buffer[1] = %04x\n", Buffer[1]);
    ok(Buffer[2] == 0x00c7, "Buffer[2] = %04x\n", Buffer[2]);

    Length = CharLowerBuffW(Buffer, 0);
    ok(Length == 0, "CharLowerBuffW returned %lu\n", Length);
    ok(Buffer[0] == 0x00c0, "Buffer[0] = %04x\n", Buffer[0]);
}
