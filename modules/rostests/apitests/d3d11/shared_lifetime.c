/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shared texture outlives the device that created it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>

#define SIZE 64

struct client
{
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    ID3D11Texture2D *texture;
};

static BOOL open_client(struct client *client)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr;

    memset(client, 0, sizeof(*client));
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &client->device, NULL,
                           &client->context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &level, 1, D3D11_SDK_VERSION, &client->device, NULL,
                               &client->context);
    ok(hr == S_OK, "D3D11CreateDevice returned %#lx\n", hr);
    return SUCCEEDED(hr);
}

static void close_client(struct client *client)
{
    if (client->texture) ID3D11Texture2D_Release(client->texture);
    if (client->context)
    {
        ID3D11DeviceContext_ClearState(client->context);
        ID3D11DeviceContext_Flush(client->context);
        ID3D11DeviceContext_Release(client->context);
    }
    if (client->device) ID3D11Device_Release(client->device);
    memset(client, 0, sizeof(*client));
}

static void check_pixel(struct client *client, const char *when, DWORD expected)
{
    D3D11_TEXTURE2D_DESC desc;
    D3D11_MAPPED_SUBRESOURCE map;
    ID3D11Texture2D *staging = NULL;
    HRESULT hr;

    ID3D11Texture2D_GetDesc(client->texture, &desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(client->device, &desc, NULL, &staging);
    ok(hr == S_OK, "%s: the staging texture returned %#lx\n", when, hr);
    if (FAILED(hr))
        return;
    ID3D11DeviceContext_CopyResource(client->context, (ID3D11Resource *)staging, (ID3D11Resource *)client->texture);
    hr = ID3D11DeviceContext_Map(client->context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
    ok(hr == S_OK, "%s: Map returned %#lx\n", when, hr);
    if (SUCCEEDED(hr))
    {
        DWORD first = *(DWORD *)map.pData;
        DWORD last = ((DWORD *)((BYTE *)map.pData + (SIZE - 1) * map.RowPitch))[SIZE - 1];

        ok(first == expected && last == expected, "%s: pixels %#lx and %#lx, expected %#lx\n", when, first, last, expected);
        ID3D11DeviceContext_Unmap(client->context, (ID3D11Resource *)staging, 0);
    }
    ID3D11Texture2D_Release(staging);
    hr = ID3D11Device_GetDeviceRemovedReason(client->device);
    ok(hr == S_OK, "%s: the device is removed, %#lx\n", when, hr);
}

static void fill(struct client *client, float red)
{
    const FLOAT color[4] = {red, 0.0f, 1.0f, 1.0f};
    ID3D11RenderTargetView *view = NULL;
    HRESULT hr = ID3D11Device_CreateRenderTargetView(client->device, (ID3D11Resource *)client->texture, NULL, &view);

    ok(hr == S_OK, "CreateRenderTargetView returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    ID3D11DeviceContext_ClearRenderTargetView(client->context, view, color);
    ID3D11RenderTargetView_Release(view);
    ID3D11DeviceContext_Flush(client->context);
}

static HRESULT open_texture(struct client *client, HANDLE handle)
{
    return ID3D11Device_OpenSharedResource(client->device, handle, &IID_ID3D11Texture2D, (void **)&client->texture);
}

static void test_global_handle(void)
{
    static const D3D11_TEXTURE2D_DESC desc = {SIZE, SIZE, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                                              D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0,
                                              D3D11_RESOURCE_MISC_SHARED};
    struct client creator, first, second;
    IDXGIResource *resource = NULL;
    HANDLE handle = NULL;
    HRESULT hr;

    if (!open_client(&creator))
        return;
    hr = ID3D11Device_CreateTexture2D(creator.device, &desc, NULL, &creator.texture);
    ok(hr == S_OK, "CreateTexture2D returned %#lx\n", hr);
    if (FAILED(hr))
    {
        close_client(&creator);
        return;
    }
    hr = ID3D11Texture2D_QueryInterface(creator.texture, &IID_IDXGIResource, (void **)&resource);
    ok(hr == S_OK, "IDXGIResource returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDXGIResource_GetSharedHandle(resource, &handle);
        ok(hr == S_OK, "GetSharedHandle returned %#lx\n", hr);
        IDXGIResource_Release(resource);
    }
    if (!handle)
    {
        skip("the adapter does not share textures\n");
        close_client(&creator);
        return;
    }
    fill(&creator, 1.0f);
    check_pixel(&creator, "creator", 0xffff00ff);

    if (open_client(&first))
    {
        hr = open_texture(&first, handle);
        ok(hr == S_OK, "the first opener returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            close_client(&creator);
            check_pixel(&first, "creator gone", 0xffff00ff);
            fill(&first, 0.0f);
            check_pixel(&first, "creator gone, written", 0xff0000ff);

            if (open_client(&second))
            {
                hr = open_texture(&second, handle);
                ok(hr == S_OK, "opening after the creator is gone returned %#lx\n", hr);
                if (SUCCEEDED(hr))
                {
                    check_pixel(&second, "second opener", 0xff0000ff);
                    close_client(&first);
                    check_pixel(&second, "first opener gone", 0xff0000ff);
                    fill(&second, 1.0f);
                    check_pixel(&second, "first opener gone, written", 0xffff00ff);
                }
                close_client(&second);
            }
        }
        close_client(&first);
    }
    close_client(&creator);
}

static HRESULT share_texture(struct client *client, HANDLE *handle)
{
    IDXGIResource1 *resource;
    HRESULT hr = ID3D11Texture2D_QueryInterface(client->texture, &IID_IDXGIResource1, (void **)&resource);

    *handle = NULL;
    if (FAILED(hr))
        return hr;
    hr = IDXGIResource1_CreateSharedHandle(resource, NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL,
                                           handle);
    IDXGIResource1_Release(resource);
    return hr;
}

static HRESULT open_handle(struct client *client, HANDLE handle)
{
    ID3D11Device1 *device;
    HRESULT hr = ID3D11Device_QueryInterface(client->device, &IID_ID3D11Device1, (void **)&device);

    if (FAILED(hr))
        return hr;
    hr = ID3D11Device1_OpenSharedResource1(device, handle, &IID_ID3D11Texture2D, (void **)&client->texture);
    ID3D11Device1_Release(device);
    return hr;
}

static void test_nt_handle(void)
{
    static const D3D11_TEXTURE2D_DESC desc = {SIZE, SIZE, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                                              D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0,
                                              D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
    struct client creator, opener;
    HANDLE handle = NULL;
    HRESULT hr;

    if (!open_client(&creator))
        return;
    hr = ID3D11Device_CreateTexture2D(creator.device, &desc, NULL, &creator.texture);
    ok(hr == S_OK, "CreateTexture2D returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = share_texture(&creator, &handle);
        ok(hr == S_OK, "CreateSharedHandle returned %#lx\n", hr);
    }
    if (handle)
        fill(&creator, 1.0f);
    close_client(&creator);
    if (!handle || !open_client(&opener))
        return;
    hr = open_handle(&opener, handle);
    ok(hr == S_OK, "opening the handle of a destroyed texture returned %#lx\n", hr);
    CloseHandle(handle);
    if (opener.texture)
    {
        check_pixel(&opener, "only the handle was left", 0xffff00ff);
        hr = share_texture(&opener, &handle);
        ok(hr == S_OK, "sharing an opened texture returned %#lx\n", hr);
        close_client(&opener);
        if (SUCCEEDED(hr) && open_client(&opener))
        {
            hr = open_handle(&opener, handle);
            ok(hr == S_OK, "opening the handle of an opened texture returned %#lx\n", hr);
            if (opener.texture)
                check_pixel(&opener, "shared again", 0xffff00ff);
            CloseHandle(handle);
        }
    }
    close_client(&opener);
}

START_TEST(shared_lifetime)
{
    test_global_handle();
    test_nt_handle();
}
