/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for __iscsym and __iscsymf
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef int (__cdecl *PFN_ISCSYM)(int);

static PFN_ISCSYM p_iscsym;
static PFN_ISCSYM p_iscsymf;
static int TestCase;

typedef struct _ISCSYM_CASE {
    int Ch;
    int ExpectedSym;
    int ExpectedFirst;
} ISCSYM_CASE;

static const ISCSYM_CASE Cases[] =
{
    { -2147483648, 0, 0 },
    { -1000, 0, 0 },
    { -257, 0, 0 },
    { -256, 0, 0 },
    { -255, 0, 0 },
    { -208, 1, 0 },
    { -191, 1, 1 },
    { -129, 0, 0 },
    { -128, 0, 0 },
    { -2, 0, 0 },
    { -1, 0, 0 },
    { 0, 0, 0 },
    { 1, 0, 0 },
    { 9, 0, 0 },
    { 32, 0, 0 },
    { 33, 0, 0 },
    { 47, 0, 0 },
    { 48, 1, 0 },
    { 57, 1, 0 },
    { 58, 0, 0 },
    { 64, 0, 0 },
    { 65, 1, 1 },
    { 90, 1, 1 },
    { 91, 0, 0 },
    { 94, 0, 0 },
    { 95, 1, 1 },
    { 96, 0, 0 },
    { 97, 1, 1 },
    { 122, 1, 1 },
    { 123, 0, 0 },
    { 126, 0, 0 },
    { 127, 0, 0 },
    { 128, 0, 0 },
    { 159, 0, 0 },
    { 191, 0, 0 },
    { 208, 0, 0 },
    { 255, 0, 0 },
    { 256, 0, 0 },
    { 2147483647, 0, 0 },
};

START_TEST(__iscsym)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    unsigned int i;

    p_iscsym = (PFN_ISCSYM)GetProcAddress(Msvcrt, "__iscsym");
    p_iscsymf = (PFN_ISCSYM)GetProcAddress(Msvcrt, "__iscsymf");
    ok(p_iscsym != NULL, "__iscsym is not exported\n");
    ok(p_iscsymf != NULL, "__iscsymf is not exported\n");
    if (!p_iscsym || !p_iscsymf)
        return;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        int Sym = p_iscsym(Cases[i].Ch);
        int First = p_iscsymf(Cases[i].Ch);
        int CaseNo = ++TestCase;

        trace("case %d ch %d sym %d first %d\n", CaseNo, Cases[i].Ch, Sym, First);
        ok(Sym == Cases[i].ExpectedSym, "case %d ch %d sym %d, expected %d\n",
           CaseNo, Cases[i].Ch, Sym, Cases[i].ExpectedSym);
        ok(First == Cases[i].ExpectedFirst, "case %d ch %d first %d, expected %d\n",
           CaseNo, Cases[i].Ch, First, Cases[i].ExpectedFirst);
    }
}
