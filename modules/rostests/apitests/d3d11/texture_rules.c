/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Texture creation follows the format's mipmap support
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>

static HRESULT CreateTexture(ID3D11Device *device, DXGI_FORMAT format, UINT levels, UINT bind)
{
    D3D11_TEXTURE2D_DESC desc = {64, 64, levels, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, 0};
    ID3D11Texture2D *texture = NULL;
    HRESULT hr;

    hr = ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture);
    if (texture)
        ID3D11Texture2D_Release(texture);
    return hr;
}

START_TEST(texture_rules)
{
    static const DXGI_FORMAT formats[] =
    {
        DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_AYUV, DXGI_FORMAT_Y410, DXGI_FORMAT_Y416, DXGI_FORMAT_NV12,
        DXGI_FORMAT_YUY2, DXGI_FORMAT_Y210, DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM, DXGI_FORMAT_P8,
    };
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    ID3D11Device *device = NULL;
    HRESULT hr;
    UINT i;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    for (i = 0; i < ARRAYSIZE(formats); i++)
    {
        UINT support = 0, bind;

        if (FAILED(ID3D11Device_CheckFormatSupport(device, formats[i], &support))
                || !(support & D3D11_FORMAT_SUPPORT_TEXTURE2D))
        {
            skip("format %u has no 2D textures\n", formats[i]);
            continue;
        }
        bind = (support & D3D11_FORMAT_SUPPORT_SHADER_LOAD) ? D3D11_BIND_SHADER_RESOURCE : 0;
        hr = CreateTexture(device, formats[i], 0, bind);
        if (support & D3D11_FORMAT_SUPPORT_MIP)
            ok(hr == S_OK, "format %u with mipmap support, full chain: %#lx\n", formats[i], hr);
        else
            ok(hr == E_INVALIDARG, "format %u without mipmap support, full chain: %#lx\n", formats[i], hr);
        if (!(support & D3D11_FORMAT_SUPPORT_MIP))
        {
            hr = CreateTexture(device, formats[i], 2, bind);
            ok(hr == E_INVALIDARG, "format %u without mipmap support, 2 levels: %#lx\n", formats[i], hr);
        }
    }
    ID3D11Device_Release(device);
}
