/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDirect3DDevice9::UpdateTexture into a smaller texture than the source's last level stays in bounds
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

START_TEST(updatetexture)
{
    static const struct
    {
        UINT src_width, src_height, src_levels;
        UINT dst_width, dst_height, dst_levels;
    }
    tests[] =
    {
        { 16, 8, 1, 8, 4, 2 },
        { 32, 16, 1, 8, 4, 2 },
        { 32, 16, 2, 8, 4, 1 },
        { 64, 32, 2, 4, 2, 1 },
    };
    IDirect3DTexture9 *src, *dst;
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device = NULL;
    IDirect3D9 *d3d;
    HRESULT hr;
    HWND window;
    UINT i, round;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"updatetexture", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                 &parameters, &device);
    ok(hr == D3D_OK, "CreateDevice: %#lx\n", hr);

    for (round = 0; device && round < 8; round++)
    {
        for (i = 0; i < ARRAYSIZE(tests); i++)
        {
            src = dst = NULL;
            hr = IDirect3DDevice9_CreateTexture(device, tests[i].src_width, tests[i].src_height, tests[i].src_levels, 0,
                                                D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &src, NULL);
            ok(hr == D3D_OK, "%u: source: %#lx\n", i, hr);
            hr = IDirect3DDevice9_CreateTexture(device, tests[i].dst_width, tests[i].dst_height, tests[i].dst_levels, 0,
                                                D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &dst, NULL);
            ok(hr == D3D_OK, "%u: destination: %#lx\n", i, hr);
            if (src && dst)
            {
                hr = IDirect3DDevice9_UpdateTexture(device, (IDirect3DBaseTexture9 *)src,
                                                    (IDirect3DBaseTexture9 *)dst);
                ok(hr == D3D_OK, "%u: UpdateTexture: %#lx\n", i, hr);
            }
            if (dst) IDirect3DTexture9_Release(dst);
            if (src) IDirect3DTexture9_Release(src);
        }
    }

    if (device) IDirect3DDevice9_Release(device);
    DestroyWindow(window);
    IDirect3D9_Release(d3d);
}
