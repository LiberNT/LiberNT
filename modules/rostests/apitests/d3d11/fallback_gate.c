/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK does not change Direct3D 11 device creation on the WARP driver, which has no fallback
 * COPYRIGHT:   Copyright 2026 RotiPoulet <roti.poulet.cuit@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <wine/test.h>

static HRESULT CreateWithVariable(const WCHAR *value, ID3D11Device **device)
{
    HRESULT hr;

    *device = NULL;
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", value);
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION,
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
    if (unset != S_OK)
    {
        skip("no native device on the WARP driver, hr %#lx\n", unset);
        return;
    }

    zero = CreateWithVariable(L"0", &device);
    ok(zero == S_OK && device, "variable 0 returned %#lx, device %p\n", zero, device);
    if (device)
        ID3D11Device_Release(device);
    enabled = CreateWithVariable(L"1", &device);
    ok(enabled == S_OK && device, "variable 1 returned %#lx, device %p\n", enabled, device);
    if (device)
        ID3D11Device_Release(device);
}
