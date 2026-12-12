/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK does not change Direct3D 11 device creation, which has no fallback
 * COPYRIGHT:   Copyright 2026 Roti-Poulet <roti.poulet.cuit@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <wine/test.h>

static HRESULT CreateWithVariable(const WCHAR *value, ID3D11Device **device)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
    HRESULT hr;

    *device = NULL;
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", value);
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                           device, NULL, NULL);
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", NULL);
    return hr;
}

START_TEST(fallback_gate)
{
    ID3D11Device *device;
    HRESULT unset, zero, enabled;

    unset = CreateWithVariable(NULL, &device);
    if (device)
        ID3D11Device_Release(device);
    zero = CreateWithVariable(L"0", &device);
    if (device)
        ID3D11Device_Release(device);
    enabled = CreateWithVariable(L"1", &device);
    ok(SUCCEEDED(enabled) == (device != NULL), "device %p, hr %#lx\n", device, enabled);
    if (device)
        ID3D11Device_Release(device);
    trace("unset %#lx, 0 %#lx, 1 %#lx\n", unset, zero, enabled);

    ok(unset == zero, "unset returned %#lx, 0 returned %#lx\n", unset, zero);
    ok(enabled == unset, "variable set returned %#lx, unset returned %#lx\n", enabled, unset);
}
