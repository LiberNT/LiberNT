/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cube textures the default device creates
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <wine/test.h>

static void TestCube(ID3D11Device *Device, DXGI_FORMAT Format, UINT Size, UINT ArraySize, UINT Bind)
{
    D3D11_TEXTURE2D_DESC Desc = {0};
    ID3D11Texture2D *Texture = NULL;
    UINT Support = 0;
    HRESULT hr;

    if (FAILED(ID3D11Device_CheckFormatSupport(Device, Format, &Support)))
        Support = 0;
    Desc.Width = Size;
    Desc.Height = Size;
    Desc.MipLevels = 1;
    Desc.ArraySize = ArraySize;
    Desc.Format = Format;
    Desc.SampleDesc.Count = 1;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = Bind;
    Desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Texture);
    if (!(Support & D3D11_FORMAT_SUPPORT_TEXTURECUBE))
    {
        ok(hr == E_INVALIDARG, "format %#x array %u without cube support: 0x%08lx\n", Format, ArraySize, hr);
        if (Texture)
            ID3D11Texture2D_Release(Texture);
        return;
    }
    ok(hr == S_OK,"format %#x size %u array %u bind %#x: 0x%08lx\n", Format, Size, ArraySize, Bind, hr);
    ok(hr != S_OK || Texture != NULL, "format %#x array %u: no texture\n", Format, ArraySize);
    if (Texture)
    {
        ID3D11Texture2D_GetDesc(Texture, &Desc);
        ok(Desc.MiscFlags == D3D11_RESOURCE_MISC_TEXTURECUBE, "format %#x array %u: misc %#x\n", Format, ArraySize, Desc.MiscFlags);
        ok(Desc.ArraySize == ArraySize, "format %#x: array %u, expected %u\n", Format, Desc.ArraySize, ArraySize);
        ID3D11Texture2D_Release(Texture);
    }
}

START_TEST(texture_cube)
{
    ID3D11Device *Device;
    D3D_FEATURE_LEVEL Level;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, &Level, NULL);
    if (FAILED(hr))
    {
        skip("No hardware device: 0x%08lx\n", hr);
        return;
    }

    TestCube(Device, DXGI_FORMAT_R8G8B8A8_UNORM, 64, 6, D3D11_BIND_SHADER_RESOURCE);
    TestCube(Device, DXGI_FORMAT_R32G32B32A32_FLOAT, 64, 6, D3D11_BIND_SHADER_RESOURCE);
    TestCube(Device, DXGI_FORMAT_R32G32B32A32_TYPELESS, 512, 6, D3D11_BIND_SHADER_RESOURCE);
    TestCube(Device, DXGI_FORMAT_R8G8B8A8_UNORM, 64, 6, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    if (Level >= D3D_FEATURE_LEVEL_10_1)
    {
        TestCube(Device, DXGI_FORMAT_R8G8B8A8_UNORM, 64, 12, D3D11_BIND_SHADER_RESOURCE);
        TestCube(Device, DXGI_FORMAT_R32_TYPELESS, 512, 12, D3D11_BIND_SHADER_RESOURCE);
    }
    ID3D11Device_Release(Device);
}
