/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Buffer stride and rasterized stream limits of stream output geometry shaders
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

static const char vs_source[] = "float4 main(float4 position : POSITION) : SV_Position { return position; }";

START_TEST(so_rules)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    static const D3D11_SO_DECLARATION_ENTRY entry = { 0, "SV_Position", 0, 0, 4, 0 };
    static const UINT strides[D3D11_SO_BUFFER_SLOT_COUNT + 1] = { 16, 16, 16, 16, 16 };
    ID3D11Device *device = NULL;
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    hr = D3DCompile(vs_source, sizeof(vs_source) - 1, NULL, NULL, NULL, "main", "vs_4_0", 0, 0, &code, NULL);
    ok(hr == S_OK, "D3DCompile: %#lx\n", hr);
    if (code)
    {
        const void *bytes = ID3D10Blob_GetBufferPointer(code);
        SIZE_T size = ID3D10Blob_GetBufferSize(code);

        hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(device, bytes, size, &entry, 1, strides, 1,
                D3D11_SO_NO_RASTERIZED_STREAM, NULL, NULL);
        ok(hr == S_FALSE, "one stride: %#lx\n", hr);
        hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(device, bytes, size, &entry, 1, strides,
                D3D11_SO_BUFFER_SLOT_COUNT, D3D11_SO_NO_RASTERIZED_STREAM, NULL, NULL);
        ok(hr == S_FALSE, "a stride for every buffer: %#lx\n", hr);
        hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(device, bytes, size, &entry, 1, strides,
                D3D11_SO_BUFFER_SLOT_COUNT + 1, D3D11_SO_NO_RASTERIZED_STREAM, NULL, NULL);
        ok(hr == E_INVALIDARG, "more strides than buffers: %#lx\n", hr);
        hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(device, bytes, size, &entry, 1, strides, 1,
                D3D11_SO_STREAM_COUNT, NULL, NULL);
        ok(hr == E_INVALIDARG, "rasterized stream out of range: %#lx\n", hr);
        ID3D10Blob_Release(code);
    }
    ID3D11Device_Release(device);
}
