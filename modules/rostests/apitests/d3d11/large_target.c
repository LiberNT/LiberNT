/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A render target up to the required resource size is created, cleared and read back
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>
#include <dxgi.h>

static SIZE_T DedicatedVideoMemory(ID3D11Device *Device)
{
    DXGI_ADAPTER_DESC Desc = {0};
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *DxgiDevice = NULL;

    if (FAILED(ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice)))
        return 0;
    if (SUCCEEDED(IDXGIDevice_GetAdapter(DxgiDevice, &Adapter)))
    {
        IDXGIAdapter_GetDesc(Adapter, &Desc);
        IDXGIAdapter_Release(Adapter);
    }
    IDXGIDevice_Release(DxgiDevice);
    return Desc.DedicatedVideoMemory;
}

static void CheckCorner(ID3D11Device *Device, ID3D11DeviceContext *Context, ID3D11Texture2D *Target, UINT X, UINT Y)
{
    D3D11_TEXTURE2D_DESC Desc = {1, 1, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_STAGING, 0,
                                 D3D11_CPU_ACCESS_READ, 0};
    D3D11_BOX Box = {X, Y, 0, X + 1, Y + 1, 1};
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Texture2D *Staging = NULL;
    HRESULT Hr;

    Hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging texture %#lx\n", Hr);
    if (!Staging)
        return;
    ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource *)Staging, 0, 0, 0, 0,
                                              (ID3D11Resource *)Target, 0, &Box);
    Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "map %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        ok(*(const DWORD *)Mapped.pData == 0xff0000ff, "texel %u,%u: %08lx\n", X, Y, *(const DWORD *)Mapped.pData);
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
    }
    ID3D11Texture2D_Release(Staging);
}

START_TEST(large_target)
{
    static const float Red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    static const D3D_FEATURE_LEVEL Levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D11_TEXTURE2D_DESC Desc = {D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION, D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION, 1, 1,
                                 DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                                 D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ID3D11DeviceContext *Context = NULL;
    ID3D11RenderTargetView *Rtv = NULL;
    ID3D11Texture2D *Target = NULL;
    ID3D11Device *Device = NULL;
    SIZE_T Dedicated, RequiredMb, TargetMb;
    D3D_FEATURE_LEVEL Level;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION,
                           &Device, &Level, &Context);
    if (FAILED(Hr))
    {
        skip("no feature level 11 hardware device: %#lx\n", Hr);
        return;
    }
    Dedicated = DedicatedVideoMemory(Device);
    RequiredMb = (SIZE_T)(D3D11_REQ_RESOURCE_SIZE_IN_MEGABYTES_EXPRESSION_B_TERM * (Dedicated >> 20));
    RequiredMb = max(RequiredMb, (SIZE_T)D3D11_REQ_RESOURCE_SIZE_IN_MEGABYTES_EXPRESSION_A_TERM);
    RequiredMb = min(RequiredMb, (SIZE_T)D3D11_REQ_RESOURCE_SIZE_IN_MEGABYTES_EXPRESSION_C_TERM);
    TargetMb = ((SIZE_T)Desc.Width * Desc.Height * 4) >> 20;
    trace("dedicated video memory %lu MB, required resource size %lu MB, target %lu MB\n",
          (ULONG)(Dedicated >> 20), (ULONG)RequiredMb, (ULONG)TargetMb);

    Hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Target);
    if (TargetMb <= RequiredMb)
        ok(Hr == S_OK, "%ux%u render target %#lx\n", Desc.Width, Desc.Height, Hr);
    else
        ok(Hr == S_OK || Hr == E_OUTOFMEMORY, "%ux%u render target %#lx\n", Desc.Width, Desc.Height, Hr);
    if (Target)
    {
        Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Target, NULL, &Rtv);
        ok(Hr == S_OK, "render target view %#lx\n", Hr);
        if (Rtv)
        {
            ID3D11DeviceContext_ClearRenderTargetView(Context, Rtv, Red);
            CheckCorner(Device, Context, Target, 0, 0);
            CheckCorner(Device, Context, Target, Desc.Width - 1, Desc.Height - 1);
            ID3D11RenderTargetView_Release(Rtv);
        }
        ID3D11Texture2D_Release(Target);
    }
    Hr = ID3D11Device_GetDeviceRemovedReason(Device);
    ok(Hr == S_OK, "device removed %#lx\n", Hr);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}
