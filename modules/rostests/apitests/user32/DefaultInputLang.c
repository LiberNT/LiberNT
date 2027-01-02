/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SPI_GETDEFAULTINPUTLANG writes one HKL naming an installed input locale
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(DefaultInputLang)
{
    struct
    {
        HKL Layout;
        ULONG_PTR After;
    } Result;
    HKL Layouts[64];
    BOOL Found = FALSE;
    int Count;
    int Index;

    Result.Layout = NULL;
    Result.After = (ULONG_PTR)0x5A5A5A5A5A5A5A5AULL;
    SetLastError(0xdeadbeef);
    ok(SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &Result.Layout, 0),
       "SPI_GETDEFAULTINPUTLANG failed %lu\n", GetLastError());
    ok(Result.Layout != NULL, "no default input language\n");
    ok(Result.After == (ULONG_PTR)0x5A5A5A5A5A5A5A5AULL, "the write ran past the HKL: %Ix\n", (size_t)Result.After);

    Count = GetKeyboardLayoutList(RTL_NUMBER_OF(Layouts), Layouts);
    ok(Count > 0, "GetKeyboardLayoutList returned %d\n", Count);
    for (Index = 0; Index < Count; Index++)
    {
        if (Layouts[Index] == Result.Layout)
            Found = TRUE;
    }
    ok(Found, "the default input language %p is not an installed input locale\n", Result.Layout);
}
