/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared multisampled textures and the errors of opening and sharing handles
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>

static ID3D11Device1 *CreateDevice(void)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    HMODULE module = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE create = module
            ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(module, "D3D11CreateDevice")) : NULL;
    ID3D11Device1 *device1 = NULL;
    ID3D11Device *device = NULL;

    if (!create || FAILED(create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL,
            NULL)))
        return NULL;
    device->QueryInterface(__uuidof(ID3D11Device1), reinterpret_cast<void **>(&device1));
    device->Release();
    return device1;
}

static ID3D11Texture2D *CreateShared(ID3D11Device1 *device, UINT misc, UINT samples)
{
    D3D11_TEXTURE2D_DESC desc = {32, 32, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {samples, 0}, D3D11_USAGE_DEFAULT,
            (UINT)(D3D11_BIND_RENDER_TARGET | (samples == 1 ? D3D11_BIND_SHADER_RESOURCE : 0)), 0, misc};
    ID3D11Texture2D *texture = NULL;

    device->CreateTexture2D(&desc, NULL, &texture);
    return texture;
}

static HANDLE SharedHandle(ID3D11Texture2D *texture)
{
    IDXGIResource *resource = NULL;
    HANDLE handle = NULL;

    if (SUCCEEDED(texture->QueryInterface(__uuidof(IDXGIResource), reinterpret_cast<void **>(&resource))))
    {
        resource->GetSharedHandle(&handle);
        resource->Release();
    }
    return handle;
}

START_TEST(share_rules)
{
    ID3D11Device1 *creator = CreateDevice(), *opener = CreateDevice();
    ID3D11Texture2D *texture, *opened = NULL;
    IDXGIResource1 *resource1 = NULL;
    UINT levels = 0;
    HANDLE event, nt = NULL;
    HRESULT hr;

    if (!creator || !opener)
    {
        skip("no feature level 11_0 devices\n");
        if (creator) creator->Release();
        if (opener) opener->Release();
        return;
    }
    hr = opener->OpenSharedResource(NULL, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&opened));
    ok(hr == E_INVALIDARG && !opened, "NULL handle: %#lx\n", hr);
    hr = opener->OpenSharedResource(reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(0x40001234)),
            __uuidof(ID3D11Texture2D), NULL);
    ok(hr == E_INVALIDARG, "no output: %#lx\n", hr);
    hr = opener->OpenSharedResource1(NULL, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&opened));
    ok(hr == E_INVALIDARG && !opened, "NULL NT handle: %#lx\n", hr);

    texture = CreateShared(creator, D3D11_RESOURCE_MISC_SHARED, 1);
    if (!texture || !SharedHandle(texture))
    {
        skip("the device does not share textures\n");
        if (texture) texture->Release();
        creator->Release();
        opener->Release();
        return;
    }
    texture->Release();

    hr = opener->OpenSharedResource(reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(0x40001234)),
            __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&opened));
    ok(hr == E_INVALIDARG && !opened, "bogus handle: %#lx\n", hr);
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = opener->OpenSharedResource1(event, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&opened));
    ok(hr == E_INVALIDARG && !opened, "event handle: %#lx\n", hr);
    CloseHandle(event);

    texture = CreateShared(creator, D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE, 1);
    ok(texture != NULL, "NT handle texture\n");
    if (texture && SUCCEEDED(texture->QueryInterface(__uuidof(IDXGIResource1), reinterpret_cast<void **>(&resource1))))
    {
        hr = resource1->CreateSharedHandle(NULL, 0, NULL, NULL);
        ok(hr == DXGI_ERROR_INVALID_CALL, "CreateSharedHandle without an output: %#lx\n", hr);
        hr = resource1->CreateSharedHandle(NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL, &nt);
        ok(hr == S_OK && nt, "CreateSharedHandle: %#lx\n", hr);
        if (nt)
        {
            hr = opener->OpenSharedResource(nt, __uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&opened));
            ok(hr == E_INVALIDARG && !opened, "NT handle through OpenSharedResource: %#lx\n", hr);
            CloseHandle(nt);
        }
        resource1->Release();
    }
    if (texture) texture->Release();

    creator->CheckMultisampleQualityLevels(DXGI_FORMAT_B8G8R8A8_UNORM, 4, &levels);
    if (!levels)
        skip("no 4x multisampling\n");
    else
    {
        texture = CreateShared(creator, D3D11_RESOURCE_MISC_SHARED, 4);
        ok(texture != NULL, "shared multisampled texture\n");
        if (texture)
        {
            hr = opener->OpenSharedResource(SharedHandle(texture), __uuidof(ID3D11Texture2D),
                    reinterpret_cast<void **>(&opened));
            ok(hr == S_OK && opened, "open the multisampled texture: %#lx\n", hr);
            if (opened)
            {
                D3D11_TEXTURE2D_DESC desc;

                opened->GetDesc(&desc);
                ok(desc.SampleDesc.Count == 4 && desc.Width == 32, "opened %ux%u, %u samples\n", desc.Width, desc.Height,
                   desc.SampleDesc.Count);
                opened->Release();
            }
            texture->Release();
        }
    }
    creator->Release();
    opener->Release();
}
