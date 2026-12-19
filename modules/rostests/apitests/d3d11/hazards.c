/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Output bindings unset the input and output bindings of the same resource
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <wine/test.h>

static ID3D11Buffer *CreateBuffer(ID3D11Device *device, UINT bind, UINT misc)
{
    D3D11_BUFFER_DESC desc = {256, D3D11_USAGE_DEFAULT, bind, 0, misc, 0};
    ID3D11Buffer *buffer = NULL;
    HRESULT hr;

    hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &buffer);
    ok(hr == S_OK, "buffer with bind flags %#x: %#lx\n", bind, hr);
    return buffer;
}

static ID3D11ShaderResourceView *BufferSrv(ID3D11Device *device, ID3D11Buffer *buffer)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {0};
    ID3D11ShaderResourceView *view = NULL;

    desc.Format = DXGI_FORMAT_R32_UINT;
    desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    desc.Buffer.NumElements = 64;
    ok(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)buffer, &desc, &view) == S_OK, "buffer SRV\n");
    return view;
}

static ID3D11UnorderedAccessView *BufferUav(ID3D11Device *device, ID3D11Buffer *buffer)
{
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {0};
    ID3D11UnorderedAccessView *view = NULL;

    desc.Format = DXGI_FORMAT_R32_UINT;
    desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    desc.Buffer.NumElements = 64;
    ok(ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)buffer, &desc, &view) == S_OK, "buffer UAV\n");
    return view;
}

static void ExpectSrv(ID3D11DeviceContext *context, BOOL compute, ID3D11ShaderResourceView *expected, const char *name)
{
    ID3D11ShaderResourceView *got = NULL;

    if (compute)
        ID3D11DeviceContext_CSGetShaderResources(context, 0, 1, &got);
    else
        ID3D11DeviceContext_PSGetShaderResources(context, 0, 1, &got);
    ok(got == expected, "%s: SRV %p, expected %p\n", name, got, expected);
    if (got) ID3D11ShaderResourceView_Release(got);
}

static void ExpectUav(ID3D11DeviceContext *context, ID3D11UnorderedAccessView *expected, const char *name)
{
    ID3D11UnorderedAccessView *got = NULL;

    ID3D11DeviceContext_CSGetUnorderedAccessViews(context, 0, 1, &got);
    ok(got == expected, "%s: UAV %p, expected %p\n", name, got, expected);
    if (got) ID3D11UnorderedAccessView_Release(got);
}

static void ExpectVertexBuffer(ID3D11DeviceContext *context, ID3D11Buffer *expected, const char *name)
{
    ID3D11Buffer *got = NULL;
    UINT stride, offset;

    ID3D11DeviceContext_IAGetVertexBuffers(context, 0, 1, &got, &stride, &offset);
    ok(got == expected, "%s: vertex buffer %p, expected %p\n", name, got, expected);
    if (got) ID3D11Buffer_Release(got);
}

static void TestBufferHazards(ID3D11Device *device, ID3D11DeviceContext *context)
{
    ID3D11Buffer *shared, *other, *stream;
    ID3D11ShaderResourceView *srv, *other_srv;
    ID3D11UnorderedAccessView *uav;
    UINT stride = 16, offset = 0;

    shared = CreateBuffer(device, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_VERTEX_BUFFER, 0);
    other = CreateBuffer(device, D3D11_BIND_SHADER_RESOURCE, 0);
    stream = CreateBuffer(device, D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_STREAM_OUTPUT, 0);
    if (!shared || !other || !stream)
        return;
    srv = BufferSrv(device, shared);
    other_srv = BufferSrv(device, other);
    uav = BufferUav(device, shared);

    ID3D11DeviceContext_PSSetShaderResources(context, 0, 1, &srv);
    ID3D11DeviceContext_CSSetShaderResources(context, 0, 1, &srv);
    ID3D11DeviceContext_PSSetShaderResources(context, 1, 1, &other_srv);
    ID3D11DeviceContext_IASetVertexBuffers(context, 0, 1, &shared, &stride, &offset);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, 1, &uav, NULL);
    ExpectSrv(context, FALSE, NULL, "pixel SRV after a compute UAV of its buffer");
    ExpectSrv(context, TRUE, NULL, "compute SRV after a compute UAV of its buffer");
    ExpectVertexBuffer(context, NULL, "vertex buffer after a compute UAV of it");
    {
        ID3D11ShaderResourceView *got = NULL;

        ID3D11DeviceContext_PSGetShaderResources(context, 1, 1, &got);
        ok(got == other_srv, "SRV of another buffer: %p, expected %p\n", got, other_srv);
        if (got) ID3D11ShaderResourceView_Release(got);
    }
    ID3D11DeviceContext_PSSetShaderResources(context, 0, 1, &srv);
    ExpectSrv(context, FALSE, NULL, "SRV bound while its buffer is a compute UAV");
    ExpectUav(context, uav, "compute UAV after the refused SRV");
    ID3D11DeviceContext_IASetVertexBuffers(context, 0, 1, &shared, &stride, &offset);
    ExpectVertexBuffer(context, NULL, "vertex buffer bound while it is a compute UAV");
    ID3D11DeviceContext_ClearState(context);

    ID3D11DeviceContext_IASetVertexBuffers(context, 0, 1, &stream, &stride, &offset);
    ID3D11DeviceContext_SOSetTargets(context, 1, &stream, &offset);
    ExpectVertexBuffer(context, NULL, "vertex buffer after a stream output target of it");
    ID3D11DeviceContext_IASetVertexBuffers(context, 0, 1, &stream, &stride, &offset);
    ExpectVertexBuffer(context, NULL, "vertex buffer bound while it is a stream output target");
    ID3D11DeviceContext_ClearState(context);

    ID3D11UnorderedAccessView_Release(uav);
    ID3D11ShaderResourceView_Release(other_srv);
    ID3D11ShaderResourceView_Release(srv);
    ID3D11Buffer_Release(stream);
    ID3D11Buffer_Release(other);
    ID3D11Buffer_Release(shared);
}

static void TestTargetHazards(ID3D11Device *device, ID3D11DeviceContext *context)
{
    D3D11_TEXTURE2D_DESC desc = {16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
            D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    ID3D11RenderTargetView *rtv = NULL, *got = NULL;
    ID3D11UnorderedAccessView *uav = NULL;
    ID3D11Texture2D *texture = NULL;

    ok(ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture) == S_OK, "render target texture\n");
    if (!texture)
        return;
    ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)texture, NULL, &rtv);
    ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)texture, NULL, &uav);
    ok(rtv && uav, "views %p %p\n", rtv, uav);
    if (rtv && uav)
    {
        ID3D11DeviceContext_OMSetRenderTargets(context, 1, &rtv, NULL);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, 1, &uav, NULL);
        ID3D11DeviceContext_OMGetRenderTargets(context, 1, &got, NULL);
        ok(!got, "render target after a compute UAV of it: %p\n", got);
        if (got) ID3D11RenderTargetView_Release(got);
        ID3D11DeviceContext_OMSetRenderTargets(context, 1, &rtv, NULL);
        ExpectUav(context, NULL, "compute UAV after a render target of it");
        ID3D11DeviceContext_ClearState(context);
    }
    if (uav) ID3D11UnorderedAccessView_Release(uav);
    if (rtv) ID3D11RenderTargetView_Release(rtv);
    ID3D11Texture2D_Release(texture);
}

START_TEST(hazards)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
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
    TestBufferHazards(device, context);
    TestTargetHazards(device, context);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
}
