/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK makes IDirect3D9::CreateDevice fail where wined3d is the only backend
 * COPYRIGHT:   Copyright 2026 RotiPoulet <roti.poulet.cuit@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

static HRESULT CreateWithVariable(IDirect3D9 *d3d, HWND window, const WCHAR *value, IDirect3DDevice9 **device)
{
    D3DPRESENT_PARAMETERS parameters = {0};
    HRESULT hr;

    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    *device = NULL;
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", value);
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                                 D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, device);
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", NULL);
    return hr;
}

START_TEST(fallback_gate)
{
    IDirect3DDevice9 *device;
    IDirect3D9 *d3d;
    HRESULT unset, zero, enabled;
    HWND window;
    BOOL wined3d;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    wined3d = GetModuleHandleW(L"d3dwine.dll") != NULL;
    window = CreateWindowW(L"static", L"fallback_gate", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow failed\n");

    unset = CreateWithVariable(d3d, window, NULL, &device);
    if (device)
        IDirect3DDevice9_Release(device);
    if (FAILED(unset))
    {
        skip("CreateDevice fails without the variable, hr %#lx\n", unset);
        DestroyWindow(window);
        IDirect3D9_Release(d3d);
        return;
    }
    zero = CreateWithVariable(d3d, window, L"0", &device);
    ok(zero == unset && device, "unset returned %#lx, variable 0 returned %#lx, device %p\n", unset, zero, device);
    if (device)
        IDirect3DDevice9_Release(device);
    enabled = CreateWithVariable(d3d, window, L"1", &device);
    if (wined3d)
    {
        ok(enabled == D3DERR_NOTAVAILABLE, "CreateDevice returned %#lx with the fallback disabled\n", enabled);
        ok(!device, "device %p with the fallback disabled\n", device);
    }
    else
    {
        ok(enabled == unset && device, "unset returned %#lx, variable 1 returned %#lx, device %p\n", unset, enabled, device);
    }
    if (device)
        IDirect3DDevice9_Release(device);

    DestroyWindow(window);
    IDirect3D9_Release(d3d);
}
