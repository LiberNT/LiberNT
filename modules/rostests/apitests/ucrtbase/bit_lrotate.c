/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _lrotl and _lrotr
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include "bit_rotate_cases.h"

typedef unsigned long (__cdecl *PFN_LROT)(unsigned long, int);

static void CheckCases(PFN_LROT Function, const char *Name, const ROT32_CASE *Cases, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        unsigned long Result;
        int Error;

        errno = 7;
        Result = Function(Cases[Index].Value, Cases[Index].Shift);
        Error = errno;
        ok(Result == Cases[Index].Expected && Error == 7,
           "%s case %Iu value 0x%08x shift %d: expected 0x%08x/7, got 0x%08lx/%d\n",
           Name, Index, Cases[Index].Value, Cases[Index].Shift,
           Cases[Index].Expected, Result, Error);
    }
}

START_TEST(bit_lrotate)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_LROT Lrotl;
    PFN_LROT Lrotr;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Lrotl = (PFN_LROT)GetProcAddress(Ucrtbase, "_lrotl");
    Lrotr = (PFN_LROT)GetProcAddress(Ucrtbase, "_lrotr");
    ok(Lrotl != NULL, "_lrotl is not exported\n");
    ok(Lrotr != NULL, "_lrotr is not exported\n");
    if (Lrotl == NULL || Lrotr == NULL)
        return;

    CheckCases(Lrotl, "_lrotl", Rotate32LeftCases, ARRAYSIZE(Rotate32LeftCases));
    CheckCases(Lrotr, "_lrotr", Rotate32RightCases, ARRAYSIZE(Rotate32RightCases));
}
