/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _rotl and _rotr
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include "bit_rotate_cases.h"

typedef unsigned int (__cdecl *PFN_ROT32)(unsigned int, int);

static void CheckCases(PFN_ROT32 Function, const char *Name, const ROT32_CASE *Cases, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        unsigned int Result;
        int Error;

        errno = 7;
        Result = Function(Cases[Index].Value, Cases[Index].Shift);
        Error = errno;
        ok(Result == Cases[Index].Expected && Error == 7,
           "%s case %Iu value 0x%08x shift %d: expected 0x%08x/7, got 0x%08x/%d\n",
           Name, Index, Cases[Index].Value, Cases[Index].Shift,
           Cases[Index].Expected, Result, Error);
    }
}

START_TEST(bit_rotate32)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_ROT32 Rotl;
    PFN_ROT32 Rotr;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Rotl = (PFN_ROT32)GetProcAddress(Ucrtbase, "_rotl");
    Rotr = (PFN_ROT32)GetProcAddress(Ucrtbase, "_rotr");
    ok(Rotl != NULL, "_rotl is not exported\n");
    ok(Rotr != NULL, "_rotr is not exported\n");
    if (Rotl == NULL || Rotr == NULL)
        return;

    CheckCases(Rotl, "_rotl", Rotate32LeftCases, ARRAYSIZE(Rotate32LeftCases));
    CheckCases(Rotr, "_rotr", Rotate32RightCases, ARRAYSIZE(Rotate32RightCases));
}
