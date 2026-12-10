/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GDI-compatible and keyed-mutex textures the default device creates
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wine/test.h>

static ID3D11Texture2D *CreateTexture(ID3D11Device *Device, DXGI_FORMAT Format, UINT Misc, HRESULT Expected)
{
    D3D11_TEXTURE2D_DESC Desc = {0};
    ID3D11Texture2D *Texture = NULL;
    HRESULT hr;

    Desc.Width = 64;
    Desc.Height = 32;
    Desc.MipLevels = 1;
    Desc.ArraySize = 1;
    Desc.Format = Format;
    Desc.SampleDesc.Count = 1;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    Desc.MiscFlags = Misc;
    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Texture);
    ok(hr == Expected, "format %#x misc %#x: 0x%08lx, expected 0x%08lx\n", Format, Misc, hr, Expected);
    if (FAILED(hr))
        return NULL;
    if (FAILED(Expected))
    {
        ID3D11Texture2D_Release(Texture);
        return NULL;
    }
    ok(Texture != NULL, "misc %#x: no texture\n", Misc);
    ID3D11Texture2D_GetDesc(Texture, &Desc);
    ok(Desc.MiscFlags == Misc, "misc %#x: got %#x\n", Misc, Desc.MiscFlags);
    return Texture;
}

START_TEST(texture_interop)
{
    ID3D11Device *Device;
    ID3D11Texture2D *Texture;
    IDXGISurface1 *Surface;
    IDXGIKeyedMutex *Mutex;
    HDC Dc = NULL;
    D3D_FEATURE_LEVEL Level;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, &Level, NULL);
    if (FAILED(hr))
    {
        skip("No hardware device: 0x%08lx\n", hr);
        return;
    }

    Texture = CreateTexture(Device, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_RESOURCE_MISC_GDI_COMPATIBLE, S_OK);
    if (Texture)
    {
        hr = ID3D11Texture2D_QueryInterface(Texture, &IID_IDXGISurface1, (void **)&Surface);
        ok(hr == S_OK, "IDXGISurface1: 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDXGISurface1_GetDC(Surface, FALSE, &Dc);
            ok(hr == S_OK, "GetDC: 0x%08lx\n", hr);
            ok(hr != S_OK || Dc != NULL, "GetDC returned no DC\n");
            if (SUCCEEDED(hr))
            {
                hr = IDXGISurface1_ReleaseDC(Surface, NULL);
                ok(hr == S_OK, "ReleaseDC: 0x%08lx\n", hr);
            }
            IDXGISurface1_Release(Surface);
        }
        ID3D11Texture2D_Release(Texture);
    }

    Texture = CreateTexture(Device, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX,
                            Level < D3D_FEATURE_LEVEL_10_0 ? E_INVALIDARG : S_OK);
    if (Texture)
    {
        hr = ID3D11Texture2D_QueryInterface(Texture, &IID_IDXGIKeyedMutex, (void **)&Mutex);
        ok(hr == S_OK, "IDXGIKeyedMutex: 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
            IDXGIKeyedMutex_Release(Mutex);
        ID3D11Texture2D_Release(Texture);
    }

    ID3D11Device_Release(Device);
}
