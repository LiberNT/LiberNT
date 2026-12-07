/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Texture creation checks the combination of its sharing flags
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>

START_TEST(shared_flags)
{
    static const struct
    {
        UINT flags;
        HRESULT expected;
    }
    tests[] =
    {
        {0, S_OK},
        {D3D11_RESOURCE_MISC_SHARED, S_OK},
        {D3D11_RESOURCE_MISC_SHARED_NTHANDLE, E_INVALIDARG},
        {D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE, S_OK},
        {D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX, S_OK},
        {D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE, S_OK},
        {D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED, E_INVALIDARG},
        {D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE,
         E_INVALIDARG},
    };
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    D3D11_TEXTURE2D_DESC desc = {256, 256, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                                 D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ID3D11Device *device = NULL;
    ID3D11Texture2D *texture;
    D3D11_TEXTURE2D_DESC created;
    HRESULT hr;
    UINT i;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        desc.MiscFlags = tests[i].flags;
        texture = (ID3D11Texture2D *)(ULONG_PTR)0xdeadbeef;
        hr = ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture);
        ok(hr == tests[i].expected, "misc flags %#x: %#lx, expected %#lx\n", tests[i].flags, hr, tests[i].expected);
        if (FAILED(hr))
        {
            ok(texture == NULL, "misc flags %#x: the failed creation returned %p\n", tests[i].flags, texture);
            continue;
        }
        ID3D11Texture2D_GetDesc(texture, &created);
        ok(created.MiscFlags == tests[i].flags, "misc flags %#x: the texture has %#x\n", tests[i].flags,
           created.MiscFlags);
        ID3D11Texture2D_Release(texture);
    }
    ID3D11Device_Release(device);
}
