/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests conditions around expressions that use their own values many times
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <string.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#define LEVELS 32
#define VALUES 16

/* Each level uses the value before it three times, so there are 3^32 ways from the last value to the first. */
static const char Source[] =
    "cbuffer Constants : register(b0) { uint limit; };\n"
    "RWStructuredBuffer<uint> values : register(u0);\n"
    "[numthreads(16, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint x = values[id.x];\n"
    "    bool small = id.x < limit;\n"
    "    [unroll] for (uint i = 0; i < 32; i++)\n"
    "        x = x * x + (small ? x + i : x ^ 0x55);\n"
    "    values[id.x] = small ? x : x + 7;\n"
    "}\n";

static UINT Expected(UINT Index, UINT Limit)
{
    UINT Value = Index * 0x01010101 + 3, i;

    for (i = 0; i < LEVELS; i++)
        Value = Value * Value + (Index < Limit ? Value + i : Value ^ 0x55);
    return Index < Limit ? Value : Value + 7;
}

static void Run(ID3D11Device *Device, ID3D11DeviceContext *Context, ID3D11ComputeShader *Shader, UINT Limit)
{
    D3D11_UNORDERED_ACCESS_VIEW_DESC ViewDesc = { DXGI_FORMAT_UNKNOWN, D3D11_UAV_DIMENSION_BUFFER };
    UINT Values[VALUES], Constants[4] = { Limit }, i;
    D3D11_SUBRESOURCE_DATA Data = { Values }, ConstantData = { Constants };
    D3D11_BUFFER_DESC Desc = { sizeof(Values), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(UINT) };
    D3D11_BUFFER_DESC ConstantDesc = { sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    D3D11_BUFFER_DESC ReadDesc = { sizeof(Values), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    ID3D11Buffer *Buffer = NULL, *ConstantBuffer = NULL, *ReadBuffer = NULL;
    ID3D11UnorderedAccessView *View = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    HRESULT Hr;

    for (i = 0; i < VALUES; i++)
        Values[i] = i * 0x01010101 + 3;
    ViewDesc.Buffer.NumElements = VALUES;
    Hr = ID3D11Device_CreateBuffer(Device, &Desc, &Data, &Buffer);
    ok(Hr == S_OK, "CreateBuffer: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &ConstantDesc, &ConstantData, &ConstantBuffer);
    ok(Hr == S_OK, "CreateBuffer for the constants: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &ReadDesc, NULL, &ReadBuffer);
    ok(Hr == S_OK, "CreateBuffer for reading: %#lx\n", Hr);
    if (Buffer)
    {
        Hr = ID3D11Device_CreateUnorderedAccessView(Device, (ID3D11Resource *)Buffer, &ViewDesc, &View);
        ok(Hr == S_OK, "CreateUnorderedAccessView: %#lx\n", Hr);
    }
    if (View && ConstantBuffer && ReadBuffer)
    {
        ID3D11DeviceContext_CSSetShader(Context, Shader, NULL, 0);
        ID3D11DeviceContext_CSSetConstantBuffers(Context, 0, 1, &ConstantBuffer);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(Context, 0, 1, &View, NULL);
        ID3D11DeviceContext_Dispatch(Context, 1, 1, 1);
        ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)ReadBuffer, (ID3D11Resource *)Buffer);
        Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)ReadBuffer, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "Map: %#lx\n", Hr);
        if (Hr == S_OK)
        {
            for (i = 0; i < VALUES; i++)
                ok(((UINT *)Map.pData)[i] == Expected(i, Limit), "limit %u, value %u: %#x, expected %#x\n",
                   Limit, i, ((UINT *)Map.pData)[i], Expected(i, Limit));
            ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)ReadBuffer, 0);
        }
        ID3D11DeviceContext_ClearState(Context);
    }
    if (View)
        ID3D11UnorderedAccessView_Release(View);
    if (ReadBuffer)
        ID3D11Buffer_Release(ReadBuffer);
    if (ConstantBuffer)
        ID3D11Buffer_Release(ConstantBuffer);
    if (Buffer)
        ID3D11Buffer_Release(Buffer);
}

START_TEST(ConditionalValues)
{
    static const UINT Limits[] = { 0, 5, VALUES };
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D10Blob *Code = NULL, *Errors = NULL;
    ID3D11ComputeShader *Shader = NULL;
    ID3D11DeviceContext *Context;
    ID3D11Device *Device;
    HRESULT Hr;
    UINT i;

    Hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, &Errors);
    ok(Hr == S_OK, "D3DCompile: %#lx %s\n", Hr, Errors ? (char *)ID3D10Blob_GetBufferPointer(Errors) : "");
    if (Errors)
        ID3D10Blob_Release(Errors);
    if (Hr != S_OK)
        return;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
        Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "D3D11CreateDevice: %#lx\n", Hr);
    if (Hr == S_OK)
    {
        Hr = ID3D11Device_CreateComputeShader(Device, ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), NULL, &Shader);
        ok(Hr == S_OK, "CreateComputeShader: %#lx\n", Hr);
        if (Hr == S_OK)
        {
            for (i = 0; i < ARRAYSIZE(Limits); i++)
                Run(Device, Context, Shader, Limits[i]);
            ID3D11ComputeShader_Release(Shader);
        }
        ID3D11DeviceContext_Release(Context);
        ID3D11Device_Release(Device);
    }
    ID3D10Blob_Release(Code);
}
