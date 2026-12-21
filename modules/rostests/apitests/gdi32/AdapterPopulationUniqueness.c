/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The adapter population uniqueness query is exported by ordinal only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef ULONG (WINAPI *PDRV_QUERY_ADAPTER_POPULATION_UNIQUENESS)(VOID);

START_TEST(AdapterPopulationUniqueness)
{
    PDRV_QUERY_ADAPTER_POPULATION_UNIQUENESS Query;
    FARPROC Named;
    HMODULE Gdi32;
    ULONG First, Second;

    Gdi32 = LoadLibraryW(L"gdi32.dll");
    ok(Gdi32 != NULL, "gdi32 did not load, error %lu\n", GetLastError());
    if (Gdi32 == NULL)
        return;

    Named = GetProcAddress(Gdi32, "DrvQueryAdapterPopulationUniqueness");
    ok(Named == NULL, "gdi32 exports DrvQueryAdapterPopulationUniqueness by name\n");

    Query = (PDRV_QUERY_ADAPTER_POPULATION_UNIQUENESS)GetProcAddress(Gdi32, MAKEINTRESOURCEA(1004));
    ok(Query != NULL, "gdi32 does not export ordinal 1004, error %lu\n", GetLastError());

    if (Named == NULL && Query != NULL)
    {
        First = Query();
        Second = Query();
        ok(First == Second, "the uniqueness changed from %lu to %lu with no adapter change\n", First, Second);
    }

    FreeLibrary(Gdi32);
}
