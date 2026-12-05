/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input assembler getters fill only the outputs they are given
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <wine/test.h>

static ID3D11Buffer *CreateBuffer11(ID3D11Device *device, UINT bind)
{
    D3D11_BUFFER_DESC desc = {0};
    ID3D11Buffer *buffer = NULL;
    HRESULT hr;

    desc.ByteWidth = 256;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = bind;
    hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &buffer);
    ok(hr == S_OK, "CreateBuffer(bind %#x) returned %#lx\n", bind, hr);
    return buffer;
}

static void TestGetters11(ID3D11Device *device, ID3D11DeviceContext *context)
{
    ID3D11Buffer *vertex, *index, *stream, *got;
    UINT stride = 12, offset = 8, got_stride, got_offset;
    DXGI_FORMAT format;

    vertex = CreateBuffer11(device, D3D11_BIND_VERTEX_BUFFER);
    index = CreateBuffer11(device, D3D11_BIND_INDEX_BUFFER);
    stream = CreateBuffer11(device, D3D11_BIND_STREAM_OUTPUT);
    if (!vertex || !index || !stream)
    {
        if (vertex) ID3D11Buffer_Release(vertex);
        if (index) ID3D11Buffer_Release(index);
        if (stream) ID3D11Buffer_Release(stream);
        return;
    }

    ID3D11DeviceContext_IASetVertexBuffers(context, 0, 1, &vertex, &stride, &offset);
    got = NULL;
    ID3D11DeviceContext_IAGetVertexBuffers(context, 0, 1, &got, NULL, NULL);
    ok(got == vertex, "vertex buffer without stride and offset: %p, expected %p\n", got, vertex);
    if (got) ID3D11Buffer_Release(got);
    got_stride = 0xdeadbeef;
    ID3D11DeviceContext_IAGetVertexBuffers(context, 0, 1, NULL, &got_stride, NULL);
    ok(got_stride == stride, "stride alone: %u\n", got_stride);
    got_offset = 0xdeadbeef;
    ID3D11DeviceContext_IAGetVertexBuffers(context, 0, 1, NULL, NULL, &got_offset);
    ok(got_offset == offset, "offset alone: %u\n", got_offset);
    ID3D11DeviceContext_IAGetVertexBuffers(context, 0, 1, NULL, NULL, NULL);

    ID3D11DeviceContext_IASetIndexBuffer(context, index, DXGI_FORMAT_R16_UINT, 4);
    got = NULL;
    ID3D11DeviceContext_IAGetIndexBuffer(context, &got, NULL, NULL);
    ok(got == index, "index buffer alone: %p, expected %p\n", got, index);
    if (got) ID3D11Buffer_Release(got);
    format = DXGI_FORMAT_UNKNOWN;
    ID3D11DeviceContext_IAGetIndexBuffer(context, NULL, &format, NULL);
    ok(format == DXGI_FORMAT_R16_UINT, "index format alone: %u\n", format);
    got_offset = 0xdeadbeef;
    ID3D11DeviceContext_IAGetIndexBuffer(context, NULL, NULL, &got_offset);
    ok(got_offset == 4, "index offset alone: %u\n", got_offset);
    ID3D11DeviceContext_IAGetIndexBuffer(context, NULL, NULL, NULL);

    offset = 0;
    ID3D11DeviceContext_SOSetTargets(context, 1, &stream, &offset);
    got = NULL;
    ID3D11DeviceContext_SOGetTargets(context, 1, &got);
    ok(got == stream, "stream output target: %p, expected %p\n", got, stream);
    if (got) ID3D11Buffer_Release(got);

    ID3D11DeviceContext_ClearState(context);
    ID3D11Buffer_Release(vertex);
    ID3D11Buffer_Release(index);
    ID3D11Buffer_Release(stream);
}

static void TestGetters10(void)
{
    typedef HRESULT (WINAPI *CREATE10)(IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, D3D10_FEATURE_LEVEL1, UINT,
            ID3D10Device1 **);
    UINT stride = 16, offset = 12, got_stride, got_offset;
    ID3D10Buffer *vertex = NULL, *index = NULL, *got;
    D3D10_BUFFER_DESC desc = {0};
    ID3D10Device1 *device = NULL;
    DXGI_FORMAT format;
    CREATE10 create;
    HMODULE module;
    HRESULT hr;

    module = LoadLibraryW(L"d3d10_1.dll");
    create = module ? (CREATE10)GetProcAddress(module, "D3D10CreateDevice1") : NULL;
    hr = create ? create(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION, &device)
            : E_FAIL;
    if (FAILED(hr))
    {
        skip("no Direct3D 10 device: %#lx\n", hr);
        if (module) FreeLibrary(module);
        return;
    }

    desc.ByteWidth = 256;
    desc.Usage = D3D10_USAGE_DEFAULT;
    desc.BindFlags = D3D10_BIND_VERTEX_BUFFER;
    hr = ID3D10Device1_CreateBuffer(device, &desc, NULL, &vertex);
    ok(hr == S_OK, "Direct3D 10 vertex buffer: %#lx\n", hr);
    desc.BindFlags = D3D10_BIND_INDEX_BUFFER;
    hr = ID3D10Device1_CreateBuffer(device, &desc, NULL, &index);
    ok(hr == S_OK, "Direct3D 10 index buffer: %#lx\n", hr);
    if (vertex && index)
    {
        ID3D10Device1_IASetVertexBuffers(device, 0, 1, &vertex, &stride, &offset);
        got = NULL;
        ID3D10Device1_IAGetVertexBuffers(device, 0, 1, &got, NULL, NULL);
        ok(got == vertex, "Direct3D 10 vertex buffer without stride and offset: %p, expected %p\n", got, vertex);
        if (got) ID3D10Buffer_Release(got);
        got_stride = got_offset = 0xdeadbeef;
        ID3D10Device1_IAGetVertexBuffers(device, 0, 1, NULL, &got_stride, &got_offset);
        ok(got_stride == stride && got_offset == offset, "Direct3D 10 stride %u and offset %u\n", got_stride, got_offset);

        ID3D10Device1_IASetIndexBuffer(device, index, DXGI_FORMAT_R32_UINT, 8);
        format = DXGI_FORMAT_UNKNOWN;
        got_offset = 0xdeadbeef;
        ID3D10Device1_IAGetIndexBuffer(device, NULL, &format, &got_offset);
        ok(format == DXGI_FORMAT_R32_UINT && got_offset == 8, "Direct3D 10 index format %u and offset %u\n", format,
                got_offset);
        got = NULL;
        ID3D10Device1_IAGetIndexBuffer(device, &got, NULL, NULL);
        ok(got == index, "Direct3D 10 index buffer alone: %p, expected %p\n", got, index);
        if (got) ID3D10Buffer_Release(got);
        ID3D10Device1_ClearState(device);
    }

    if (vertex) ID3D10Buffer_Release(vertex);
    if (index) ID3D10Buffer_Release(index);
    ID3D10Device1_Release(device);
    FreeLibrary(module);
}

START_TEST(optional_get)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
    ID3D11DeviceContext *context = NULL;
    ID3D11Device *device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, &context);
    if (FAILED(hr))
    {
        skip("no feature level 10_0 device: %#lx\n", hr);
        return;
    }

    TestGetters11(device, context);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
    TestGetters10();
}
