/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The module each GDI API set resolves to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const PCWSTR GdiFullContracts[] =
{
    L"api-ms-win-gdi-internal-uap-l1-1-0.dll",
    L"ext-ms-win-gdi-clipping-l1-1-0.dll",
    L"ext-ms-win-gdi-dc-create-l1-1-0.dll",
    L"ext-ms-win-gdi-dc-l1-2-0.dll",
    L"ext-ms-win-gdi-devcaps-l1-1-0.dll",
    L"ext-ms-win-gdi-draw-l1-1-0.dll",
    L"ext-ms-win-gdi-font-l1-1-0.dll",
    L"ext-ms-win-gdi-internal-desktop-l1-1-0.dll",
    L"ext-ms-win-gdi-internal-uap-init-l1-1-0.dll",
    L"ext-ms-win-gdi-metafile-l1-1-0.dll",
    L"ext-ms-win-gdi-path-l1-1-0.dll",
    L"ext-ms-win-gdi-print-l1-1-0.dll",
    L"ext-ms-win-gdi-private-l1-1-0.dll",
    L"ext-ms-win-gdi-rgn-l1-1-0.dll",
    L"ext-ms-win-gdi-wcs-l1-1-0.dll",
    L"ext-ms-win-usp10-l1-1-0.dll",
};

static void
TestHost(PCWSTR Contract, HMODULE Expected, PCWSTR ExpectedName)
{
    WCHAR Path[MAX_PATH];
    HMODULE Host;

    SetLastError(0xdeadbeef);
    Host = LoadLibraryW(Contract);
    ok(Host != NULL, "%ls did not load, error %lu\n", Contract, GetLastError());
    if (Host == NULL)
        return;

    Path[0] = UNICODE_NULL;
    GetModuleFileNameW(Host, Path, ARRAYSIZE(Path));
    ok(Host == Expected, "%ls resolved to %ls, expected %ls\n", Contract, Path, ExpectedName);
    FreeLibrary(Host);
}

START_TEST(GdiApiSetHost)
{
    HMODULE Gdi32, Gdi32Full;
    ULONG Index;

    Gdi32 = LoadLibraryW(L"gdi32.dll");
    ok(Gdi32 != NULL, "gdi32 did not load, error %lu\n", GetLastError());
    Gdi32Full = LoadLibraryW(L"gdi32full.dll");
    ok(Gdi32Full != NULL, "gdi32full did not load, error %lu\n", GetLastError());
    if (Gdi32 == NULL || Gdi32Full == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(GdiFullContracts); Index++)
        TestHost(GdiFullContracts[Index], Gdi32Full, L"gdi32full.dll");

    TestHost(L"ext-ms-win-gdi-render-l1-1-0.dll", Gdi32, L"gdi32.dll");

    FreeLibrary(Gdi32Full);
    FreeLibrary(Gdi32);
}
