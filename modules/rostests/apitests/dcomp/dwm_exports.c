/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the DWM entry points exported by dcomp.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winerror.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_DWMP_ENABLE_DDA_SUPPORT)(void);

START_TEST(dwm_exports)
{
    HMODULE Module = LoadLibraryW(L"dcomp.dll");
    PFN_DWM_FLUSH pDwmFlush;
    PFN_DWMP_ENABLE_DDA_SUPPORT pDwmpEnableDDASupport;
    HRESULT hr;

    ok(Module != NULL, "LoadLibraryW(dcomp.dll) failed: %lu\n", GetLastError());
    if (Module == NULL)
        return;
    pDwmFlush = (PFN_DWM_FLUSH)GetProcAddress(Module, "DwmFlush");
    ok(pDwmFlush != NULL, "dcomp.dll exports no DwmFlush\n");
    if (pDwmFlush != NULL)
    {
        hr = pDwmFlush();
        ok(hr == S_OK, "DwmFlush returned 0x%08lx\n", hr);
        hr = pDwmFlush();
        ok(hr == S_OK, "second DwmFlush returned 0x%08lx\n", hr);
    }
    pDwmpEnableDDASupport = (PFN_DWMP_ENABLE_DDA_SUPPORT)GetProcAddress(Module, "DwmpEnableDDASupport");
    ok(pDwmpEnableDDASupport != NULL, "dcomp.dll exports no DwmpEnableDDASupport\n");
    if (pDwmpEnableDDASupport != NULL)
    {
        hr = pDwmpEnableDDASupport();
        ok(hr == S_OK, "DwmpEnableDDASupport returned 0x%08lx\n", hr);
    }
    FreeLibrary(Module);
}
