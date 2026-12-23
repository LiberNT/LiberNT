/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Indirect dispatches run only from aligned arguments inside an indirect argument buffer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

static const char cs_source[] =
    "RWBuffer<uint> output : register(u0);\n"
    "[numthreads(64, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { output[id.x] = id.x + 1; }\n";

static UINT CountWritten(ID3D11Device *device, ID3D11DeviceContext *context, ID3D11Buffer *output)
{
    D3D11_BUFFER_DESC desc = {64 * sizeof(UINT), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    D3D11_MAPPED_SUBRESOURCE map;
    ID3D11Buffer *staging = NULL;
    UINT written = 0, i;

    if (FAILED(ID3D11Device_CreateBuffer(device, &desc, NULL, &staging)))
        return ~0u;
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)staging, (ID3D11Resource *)output);
    if (SUCCEEDED(ID3D11DeviceContext_Map(context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map)))
    {
        for (i = 0; i < 64; ++i)
            written += ((const UINT *)map.pData)[i] != 0;
        ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)staging, 0);
    }
    ID3D11Buffer_Release(staging);
    return written;
}

START_TEST(indirect_rules)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    static const UINT args[8] = { 1, 1, 1, 0, 0, 0, 0, 0 };
    static const UINT zero[4] = {0};
    D3D11_BUFFER_DESC desc = {sizeof(args), D3D11_USAGE_DEFAULT, 0, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, 0};
    D3D11_SUBRESOURCE_DATA data = {args, 0, 0};
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {0};
    ID3D11Buffer *arguments = NULL, *plain = NULL, *output = NULL;
    ID3D11UnorderedAccessView *uav = NULL;
    ID3D11DeviceContext *context = NULL;
    ID3D11ComputeShader *shader = NULL;
    ID3D11Device *device = NULL;
    ID3DBlob *code = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL,
            &context);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    hr = D3DCompile(cs_source, sizeof(cs_source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &code, NULL);
    ok(hr == S_OK, "D3DCompile: %#lx\n", hr);
    if (code)
        ID3D11Device_CreateComputeShader(device, ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code),
                NULL, &shader);
    ID3D11Device_CreateBuffer(device, &desc, &data, &arguments);
    desc.MiscFlags = 0;
    ID3D11Device_CreateBuffer(device, &desc, &data, &plain);
    desc.ByteWidth = 64 * sizeof(UINT);
    desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    ID3D11Device_CreateBuffer(device, &desc, NULL, &output);
    uav_desc.Format = DXGI_FORMAT_R32_UINT;
    uav_desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uav_desc.Buffer.NumElements = 64;
    if (output)
        ID3D11Device_CreateUnorderedAccessView(device, (ID3D11Resource *)output, &uav_desc, &uav);
    ok(shader && arguments && plain && output && uav, "objects %p %p %p %p %p\n", shader, arguments, plain, output, uav);
    if (shader && arguments && plain && output && uav)
    {
        ID3D11DeviceContext_CSSetShader(context, shader, NULL, 0);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(context, 0, 1, &uav, NULL);
        ID3D11DeviceContext_ClearUnorderedAccessViewUint(context, uav, zero);
        ID3D11DeviceContext_DispatchIndirect(context, arguments, 0);
        ok(CountWritten(device, context, output) == 64, "valid arguments: %u written\n",
           CountWritten(device, context, output));
        ID3D11DeviceContext_ClearUnorderedAccessViewUint(context, uav, zero);
        ID3D11DeviceContext_DispatchIndirect(context, arguments, 2);
        ok(CountWritten(device, context, output) == 0, "misaligned arguments ran\n");
        ID3D11DeviceContext_ClearUnorderedAccessViewUint(context, uav, zero);
        ID3D11DeviceContext_DispatchIndirect(context, arguments, 24);
        ok(CountWritten(device, context, output) == 0, "arguments past the end ran\n");
        ID3D11DeviceContext_ClearUnorderedAccessViewUint(context, uav, zero);
        ID3D11DeviceContext_DispatchIndirect(context, plain, 0);
        ok(CountWritten(device, context, output) == 0, "arguments in a plain buffer ran\n");
        ID3D11DeviceContext_ClearUnorderedAccessViewUint(context, uav, zero);
        ID3D11DeviceContext_DispatchIndirect(context, arguments, 20);
        ok(CountWritten(device, context, output) == 0, "zero groups from the last 12 bytes ran\n");
        ID3D11DeviceContext_ClearState(context);
    }
    if (uav) ID3D11UnorderedAccessView_Release(uav);
    if (output) ID3D11Buffer_Release(output);
    if (plain) ID3D11Buffer_Release(plain);
    if (arguments) ID3D11Buffer_Release(arguments);
    if (shader) ID3D11ComputeShader_Release(shader);
    if (code) ID3D10Blob_Release(code);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
}
