/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK makes DirectDrawCreate fail, as wined3d is the only DirectDraw backend
 * COPYRIGHT:   Copyright 2026 Roti-Poulet <roti.poulet.cuit@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

static HRESULT CreateWithVariable(const WCHAR *value, IDirectDraw **ddraw)
{
    HRESULT hr;

    *ddraw = NULL;
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", value);
    hr = DirectDrawCreate(NULL, ddraw, NULL);
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", NULL);
    return hr;
}

static void ReleaseDirectDraw(IDirectDraw *ddraw)
{
    if (ddraw)
        IDirectDraw_Release(ddraw);
}

START_TEST(fallback_gate)
{
    IDirectDraw *ddraw;
    HRESULT unset, zero, enabled;

    unset = CreateWithVariable(NULL, &ddraw);
    ok(unset != DD_OK || ddraw != NULL, "DirectDrawCreate returned DD_OK without an object\n");
    ReleaseDirectDraw(ddraw);
    if (unset != DD_OK)
    {
        skip("DirectDrawCreate fails without the variable, hr %#lx\n", unset);
        return;
    }

    zero = CreateWithVariable(L"0", &ddraw);
    ok(zero == DD_OK, "variable 0 returned %#lx\n", zero);
    ok(ddraw != NULL, "variable 0 returned no object\n");
    ReleaseDirectDraw(ddraw);

    enabled = CreateWithVariable(L"1", &ddraw);
    ok(FAILED(enabled), "variable 1 returned %#lx\n", enabled);
    ok(!ddraw, "object %p with the fallback disabled\n", ddraw);
    ReleaseDirectDraw(ddraw);
}
