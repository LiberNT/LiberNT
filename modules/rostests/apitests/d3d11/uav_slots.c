/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Unordered access view slots of feature level 11_0 and 11_1 devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>

static ID3D11UnorderedAccessView *CreateUav(ID3D11Device *device)
{
    D3D11_BUFFER_DESC desc = {256, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0};
    D3D11_UNORDERED_ACCESS_VIEW_DESC view = {DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER};
    ID3D11UnorderedAccessView *uav = NULL;
    ID3D11Buffer *buffer = NULL;

    view.Buffer.NumElements = 64;
    view.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    if (SUCCEEDED(ID3D11Device_CreateBuffer(device, &desc, NULL, &buffer)))
    {
        ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)buffer, &view, &uav);
        ID3D11Buffer_Release(buffer);
    }
    return uav;
}

static void TestLevel(D3D_FEATURE_LEVEL level, UINT slots)
{
    ID3D11UnorderedAccessView *compute, *pixel, *got = NULL;
    ID3D11DeviceContext *context = NULL;
    ID3D11Device *device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, &context);
    if (FAILED(hr))
    {
        skip("no feature level %#x device: %#lx\n", level, hr);
        return;
    }
    compute = CreateUav(device);
    pixel = CreateUav(device);
    ok(compute && pixel, "level %#x: UAVs %p %p\n", level, compute, pixel);
    if (compute && pixel)
    {
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, slots - 1, 1, &compute, NULL);
        ID3D11DeviceContext_CSGetUnorderedAccessViews(context, slots - 1, 1, &got);
        ok(got == compute, "level %#x: compute slot %u holds %p, expected %p\n", level, slots - 1, got, compute);
        if (got) ID3D11UnorderedAccessView_Release(got);
        got = NULL;
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, slots, 1, &pixel, NULL);
        ID3D11DeviceContext_CSGetUnorderedAccessViews(context, slots - 1, 1, &got);
        ok(got == compute, "level %#x: compute slot %u changed by a call past the last slot: %p\n", level, slots - 1, got);
        if (got) ID3D11UnorderedAccessView_Release(got);
        got = NULL;
        ID3D11DeviceContext_ClearState(context);

        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(context, 0, NULL, NULL, slots - 1, 1, &pixel, NULL);
        ID3D11DeviceContext_OMGetRenderTargetsAndUnorderedAccessViews(context, 0, NULL, NULL, slots - 1, 1, &got);
        ok(got == pixel, "level %#x: output merger slot %u holds %p, expected %p\n", level, slots - 1, got, pixel);
        if (got) ID3D11UnorderedAccessView_Release(got);
        ID3D11DeviceContext_ClearState(context);
    }
    if (pixel) ID3D11UnorderedAccessView_Release(pixel);
    if (compute) ID3D11UnorderedAccessView_Release(compute);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
}

START_TEST(uav_slots)
{
    TestLevel(D3D_FEATURE_LEVEL_11_0, D3D11_PS_CS_UAV_REGISTER_COUNT);
    TestLevel(D3D_FEATURE_LEVEL_11_1, D3D11_1_UAV_SLOT_COUNT);
}
