/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Output merger render target and unordered access view slots
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <wine/test.h>

static ID3D11Texture2D *CreateTexture(ID3D11Device *device, UINT bind)
{
    D3D11_TEXTURE2D_DESC desc = {16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, 0};
    ID3D11Texture2D *texture = NULL;

    ok(ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture) == S_OK, "texture with bind flags %#x\n", bind);
    return texture;
}

static void Expect(ID3D11DeviceContext *context, UINT rtv_count, ID3D11RenderTargetView *const *rtvs, UINT uav_start,
        UINT uav_count, ID3D11UnorderedAccessView *const *uavs, const char *name)
{
    ID3D11RenderTargetView *got_rtvs[2] = {0};
    ID3D11UnorderedAccessView *got_uavs[3] = {0};
    UINT i;

    ID3D11DeviceContext_OMGetRenderTargetsAndUnorderedAccessViews(context, rtv_count, got_rtvs, NULL, uav_start,
            uav_count, got_uavs);
    for (i = 0; i < rtv_count; ++i)
    {
        ok(got_rtvs[i] == rtvs[i], "%s: render target %u is %p, expected %p\n", name, i, got_rtvs[i], rtvs[i]);
        if (got_rtvs[i]) ID3D11RenderTargetView_Release(got_rtvs[i]);
    }
    for (i = 0; i < uav_count; ++i)
    {
        ok(got_uavs[i] == uavs[i], "%s: UAV %u is %p, expected %p\n", name, uav_start + i, got_uavs[i], uavs[i]);
        if (got_uavs[i]) ID3D11UnorderedAccessView_Release(got_uavs[i]);
    }
}

START_TEST(om_uavs)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    ID3D11RenderTargetView *target = NULL, *second = NULL, *targets[2], *expected_rtvs[2];
    ID3D11UnorderedAccessView *a = NULL, *b = NULL, *expected_uavs[3];
    ID3D11Texture2D *t0, *t1, *u0, *u1;
    ID3D11DeviceContext *context = NULL;
    ID3D11Device *device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL,
            &context);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    t0 = CreateTexture(device, D3D11_BIND_RENDER_TARGET);
    t1 = CreateTexture(device, D3D11_BIND_RENDER_TARGET);
    u0 = CreateTexture(device, D3D11_BIND_UNORDERED_ACCESS);
    u1 = CreateTexture(device, D3D11_BIND_UNORDERED_ACCESS);
    if (t0) ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)t0, NULL, &target);
    if (t1) ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)t1, NULL, &second);
    if (u0) ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)u0, NULL, &a);
    if (u1) ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)u1, NULL, &b);
    ok(target && second && a && b, "views %p %p %p %p\n", target, second, a, b);
    if (target && second && a && b)
    {
        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(context, 1, &target, NULL, 1, 1, &a, NULL);
        expected_uavs[0] = NULL; expected_uavs[1] = a; expected_uavs[2] = NULL;
        Expect(context, 1, &target, 0, 3, expected_uavs, "target in slot 0 and UAV in slot 1");

        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(context,
                D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL, NULL, NULL, 2, 1, &b, NULL);
        expected_uavs[0] = NULL; expected_uavs[1] = b;
        Expect(context, 1, &target, 1, 2, expected_uavs, "kept target and UAV moved to slot 2");

        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(context, 0, NULL, NULL, 0,
                D3D11_KEEP_UNORDERED_ACCESS_VIEWS, NULL, NULL);
        expected_rtvs[0] = NULL; expected_uavs[0] = b;
        Expect(context, 1, expected_rtvs, 2, 1, expected_uavs, "no targets and kept UAVs");

        targets[0] = target;
        targets[1] = second;
        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(context, 2, targets, NULL, 1, 1, &a, NULL);
        expected_rtvs[0] = target; expected_rtvs[1] = NULL; expected_uavs[0] = a; expected_uavs[1] = NULL;
        Expect(context, 2, expected_rtvs, 1, 2, expected_uavs, "UAVs starting below the target count");

        ID3D11DeviceContext_OMSetRenderTargetsAndUnorderedAccessViews(context, 1, &target, NULL, 2, 1, &b, NULL);
        ID3D11DeviceContext_OMSetRenderTargets(context, 1, &target, NULL);
        expected_uavs[0] = NULL;
        Expect(context, 1, &target, 2, 1, expected_uavs, "render targets set alone");
        ID3D11DeviceContext_ClearState(context);
    }
    if (b) ID3D11UnorderedAccessView_Release(b);
    if (a) ID3D11UnorderedAccessView_Release(a);
    if (second) ID3D11RenderTargetView_Release(second);
    if (target) ID3D11RenderTargetView_Release(target);
    if (u1) ID3D11Texture2D_Release(u1);
    if (u0) ID3D11Texture2D_Release(u0);
    if (t1) ID3D11Texture2D_Release(t1);
    if (t0) ID3D11Texture2D_Release(t0);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
}
