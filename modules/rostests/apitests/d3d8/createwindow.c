/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A windowed device on a destroyed window fails instead of sizing its back buffer from it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d8.h>

typedef IDirect3D8 *(WINAPI *CREATE8)(UINT);

START_TEST(createwindow)
{
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice8 *device;
    HMODULE module;
    CREATE8 create;
    IDirect3D8 *d3d;
    HWND window, gone;
    HRESULT hr;

    module = LoadLibraryW(L"d3d8.dll");
    ok(module != NULL, "LoadLibrary failed\n");
    if (!module)
        return;
    create = (CREATE8)GetProcAddress(module, "Direct3DCreate8");
    d3d = create ? create(D3D_SDK_VERSION) : NULL;
    ok(d3d != NULL, "Direct3DCreate8 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"createwindow", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    gone = CreateWindowW(L"static", L"gone", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    DestroyWindow(gone);

    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    parameters.hDeviceWindow = gone;
    device = NULL;
    hr = IDirect3D8_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                 &parameters, &device);
    ok(hr == D3DERR_INVALIDCALL, "destroyed device window: CreateDevice returned %#lx\n", hr);
    if (device)
        IDirect3DDevice8_Release(device);

    parameters.hDeviceWindow = NULL;
    device = NULL;
    hr = IDirect3D8_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                 &parameters, &device);
    ok(hr == D3D_OK, "focus window: CreateDevice returned %#lx\n", hr);
    if (device)
        IDirect3DDevice8_Release(device);

    DestroyWindow(window);
    IDirect3D8_Release(d3d);
    FreeLibrary(module);
}
