/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A windowed device needs a focus or device window, and neither may be destroyed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

static HWND CreateTestWindow(void)
{
    return CreateWindowW(L"static", L"createwindow", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
}

START_TEST(createwindow)
{
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9Ex *device_ex;
    IDirect3DDevice9 *device;
    HWND window, gone;
    IDirect3D9Ex *d3d_ex;
    IDirect3D9 *d3d;
    HRESULT hr;
    UINT i;
    struct
    {
        const char *name;
        HWND focus;
        HWND device_window;
        HRESULT expected;
    }
    tests[5];

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    hr = Direct3DCreate9Ex(D3D_SDK_VERSION, &d3d_ex);
    ok(hr == D3D_OK, "Direct3DCreate9Ex returned %#lx\n", hr);
    window = CreateTestWindow();
    gone = CreateTestWindow();
    DestroyWindow(gone);

    tests[0].name = "focus only";
    tests[0].focus = window;
    tests[0].device_window = NULL;
    tests[0].expected = D3D_OK;
    tests[1].name = "device window only";
    tests[1].focus = NULL;
    tests[1].device_window = window;
    tests[1].expected = D3D_OK;
    tests[2].name = "no window";
    tests[2].focus = NULL;
    tests[2].device_window = NULL;
    tests[2].expected = D3DERR_INVALIDCALL;
    tests[3].name = "destroyed device window";
    tests[3].focus = window;
    tests[3].device_window = gone;
    tests[3].expected = D3DERR_INVALIDCALL;
    tests[4].name = "destroyed focus window";
    tests[4].focus = gone;
    tests[4].device_window = window;
    tests[4].expected = D3DERR_INVALIDCALL;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        memset(&parameters, 0, sizeof(parameters));
        parameters.Windowed = TRUE;
        parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        parameters.hDeviceWindow = tests[i].device_window;
        device = NULL;
        hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, tests[i].focus,
                                     D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, &device);
        ok(hr == tests[i].expected, "%s: CreateDevice returned %#lx\n", tests[i].name, hr);
        if (device)
            IDirect3DDevice9_Release(device);
        if (!d3d_ex)
            continue;
        memset(&parameters, 0, sizeof(parameters));
        parameters.Windowed = TRUE;
        parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        parameters.hDeviceWindow = tests[i].device_window;
        device_ex = NULL;
        hr = IDirect3D9Ex_CreateDeviceEx(d3d_ex, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, tests[i].focus,
                                         D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, NULL, &device_ex);
        ok(hr == tests[i].expected, "%s: CreateDeviceEx returned %#lx\n", tests[i].name, hr);
        if (device_ex)
            IDirect3DDevice9Ex_Release(device_ex);
    }

    DestroyWindow(window);
    if (d3d_ex)
        IDirect3D9Ex_Release(d3d_ex);
    IDirect3D9_Release(d3d);
}
