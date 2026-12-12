/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK makes IDirect3D8::CreateDevice fail where wined3d is the only backend
 * COPYRIGHT:   Copyright 2026 RotiPoulet <roti.poulet.cuit@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d8.h>

typedef IDirect3D8 *(WINAPI *CREATE8)(UINT);

static HRESULT CreateWithVariable(IDirect3D8 *d3d, HWND window, const WCHAR *value, IDirect3DDevice8 **device)
{
    D3DPRESENT_PARAMETERS parameters;
    HRESULT hr;

    memset(&parameters, 0, sizeof(parameters));
    parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    *device = NULL;
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", value);
    hr = IDirect3D8_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                                 D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, device);
    SetEnvironmentVariableW(L"DISABLE_GRAPHICS_API_FALLBACK", NULL);
    return hr;
}

START_TEST(fallback_gate)
{
    IDirect3DDevice8 *device;
    HRESULT unset, zero, enabled;
    HMODULE module;
    CREATE8 create;
    IDirect3D8 *d3d;
    HWND window;
    BOOL wined3d;

    module = LoadLibraryW(L"d3d8.dll");
    if (!module)
    {
        skip("d3d8.dll is not available\n");
        return;
    }
    create = (CREATE8)(void *)GetProcAddress(module, "Direct3DCreate8");
    d3d = create ? create(D3D_SDK_VERSION) : NULL;
    if (!d3d)
    {
        skip("Direct3DCreate8 is not available\n");
        return;
    }
    wined3d = GetModuleHandleW(L"d3dwine.dll") != NULL;
    window = CreateWindowW(L"static", L"fallback_gate", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow failed\n");

    unset = CreateWithVariable(d3d, window, NULL, &device);
    if (device)
        IDirect3DDevice8_Release(device);
    if (FAILED(unset))
    {
        skip("CreateDevice fails without the variable, hr %#lx\n", unset);
        DestroyWindow(window);
        IDirect3D8_Release(d3d);
        return;
    }
    zero = CreateWithVariable(d3d, window, L"0", &device);
    ok(zero == unset && device, "unset returned %#lx, variable 0 returned %#lx, device %p\n", unset, zero, device);
    if (device)
        IDirect3DDevice8_Release(device);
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
        IDirect3DDevice8_Release(device);

    DestroyWindow(window);
    IDirect3D8_Release(d3d);
}
