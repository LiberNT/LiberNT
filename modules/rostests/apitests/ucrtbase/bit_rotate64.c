/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _rotl64 and _rotr64
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include "bit_rotate_cases.h"

typedef unsigned __int64 (__cdecl *PFN_ROT64)(unsigned __int64, int);

static void CheckCases(PFN_ROT64 Function, const char *Name, const ROT64_CASE *Cases, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        unsigned __int64 Result;
        int Error;

        errno = 7;
        Result = Function(Cases[Index].Value, Cases[Index].Shift);
        Error = errno;
        ok(Result == Cases[Index].Expected && Error == 7,
           "%s case %Iu value 0x%I64x shift %d: expected 0x%I64x/7, got 0x%I64x/%d\n",
           Name, Index, (unsigned long long)Cases[Index].Value, Cases[Index].Shift,
           (unsigned long long)Cases[Index].Expected, (unsigned long long)Result, Error);
    }
}

START_TEST(bit_rotate64)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_ROT64 Rotl64;
    PFN_ROT64 Rotr64;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Rotl64 = (PFN_ROT64)GetProcAddress(Ucrtbase, "_rotl64");
    Rotr64 = (PFN_ROT64)GetProcAddress(Ucrtbase, "_rotr64");
    ok(Rotl64 != NULL, "_rotl64 is not exported\n");
    ok(Rotr64 != NULL, "_rotr64 is not exported\n");
    if (Rotl64 == NULL || Rotr64 == NULL)
        return;

    CheckCases(Rotl64, "_rotl64", Rotate64LeftCases, ARRAYSIZE(Rotate64LeftCases));
    CheckCases(Rotr64, "_rotr64", Rotate64RightCases, ARRAYSIZE(Rotate64RightCases));
}
