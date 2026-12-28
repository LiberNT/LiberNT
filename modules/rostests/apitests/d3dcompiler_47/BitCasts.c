/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the bits of negated and absolute values that change type
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <string.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#define INPUTS 8
#define RESULTS 10

static const char Source[] =
    "StructuredBuffer<uint> bits : register(t0);\n"
    "RWStructuredBuffer<uint> results : register(u0);\n"
    "[numthreads(8, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint u = bits[id.x], at = id.x * 10;\n"
    "    float f = asfloat(u);\n"
    "    int i = asint(u);\n"
    "    results[at + 0] = asuint(abs(f)) & 0xffff0000;\n"
    "    results[at + 1] = asuint(-f) & 0xffff0000;\n"
    "    results[at + 2] = asuint(-abs(f)) & 0xffff0000;\n"
    "    results[at + 3] = asint(-f) + 5;\n"
    "    results[at + 4] = asuint(abs(f)) >> 4;\n"
    "    results[at + 5] = asuint(-f) == 0x80000000;\n"
    "    results[at + 6] = asuint(asfloat(-i) * 2.0);\n"
    "    results[at + 7] = isfinite(abs(f));\n"
    "    results[at + 8] = asuint(-f * 2.0);\n"
    "    results[at + 9] = -i + 5;\n"
    "}\n";

/* Every input, and every input with its bits negated, is a normal number, a zero, an infinity or a pattern used as integer only. */
static const UINT Inputs[INPUTS] =
{
    0x3f800000, 0xbf800000, 0x40490fdb, 0xc2f6e979, 0x00000000, 0x7f800000, 0xff800000, 0x41200000
};

static UINT Twice(UINT Bits)
{
    union { UINT Bits; float Value; } Number = { Bits };

    Number.Value *= 2.0f;
    return Number.Bits;
}

static void Expect(UINT Bits, UINT *Results)
{
    UINT Absolute = Bits & 0x7fffffff, Negated = Bits ^ 0x80000000;

    Results[0] = Absolute & 0xffff0000;
    Results[1] = Negated & 0xffff0000;
    Results[2] = (Absolute | 0x80000000) & 0xffff0000;
    Results[3] = Negated + 5;
    Results[4] = Absolute >> 4;
    Results[5] = Negated == 0x80000000;
    Results[6] = Twice(0 - Bits);
    Results[7] = Absolute < 0x7f800000;
    Results[8] = Twice(Negated);
    Results[9] = 5 - Bits;
}

static void Run(ID3D11Device *Device, ID3D11DeviceContext *Context, ID3D11ComputeShader *Shader)
{
    D3D11_BUFFER_DESC InputDesc = { sizeof(Inputs), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(UINT) };
    D3D11_BUFFER_DESC OutputDesc = { INPUTS * RESULTS * sizeof(UINT), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(UINT) };
    D3D11_BUFFER_DESC ReadDesc = { INPUTS * RESULTS * sizeof(UINT), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    ID3D11Buffer *Input = NULL, *Output = NULL, *Read = NULL;
    ID3D11UnorderedAccessView *OutputView = NULL;
    ID3D11ShaderResourceView *InputView = NULL;
    D3D11_SUBRESOURCE_DATA Data = { Inputs };
    D3D11_MAPPED_SUBRESOURCE Map;
    UINT Expected[RESULTS], i, j;
    HRESULT Hr;

    Hr = ID3D11Device_CreateBuffer(Device, &InputDesc, &Data, &Input);
    ok(Hr == S_OK, "CreateBuffer for the input: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &OutputDesc, NULL, &Output);
    ok(Hr == S_OK, "CreateBuffer for the output: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &ReadDesc, NULL, &Read);
    ok(Hr == S_OK, "CreateBuffer for reading: %#lx\n", Hr);
    if (Input)
    {
        Hr = ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource *)Input, NULL, &InputView);
        ok(Hr == S_OK, "CreateShaderResourceView: %#lx\n", Hr);
    }
    if (Output)
    {
        Hr = ID3D11Device_CreateUnorderedAccessView(Device, (ID3D11Resource *)Output, NULL, &OutputView);
        ok(Hr == S_OK, "CreateUnorderedAccessView: %#lx\n", Hr);
    }
    if (InputView && OutputView && Read)
    {
        ID3D11DeviceContext_CSSetShader(Context, Shader, NULL, 0);
        ID3D11DeviceContext_CSSetShaderResources(Context, 0, 1, &InputView);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(Context, 0, 1, &OutputView, NULL);
        ID3D11DeviceContext_Dispatch(Context, 1, 1, 1);
        ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Read, (ID3D11Resource *)Output);
        Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Read, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "Map: %#lx\n", Hr);
        if (Hr == S_OK)
        {
            for (i = 0; i < INPUTS; i++)
            {
                Expect(Inputs[i], Expected);
                for (j = 0; j < RESULTS; j++)
                    ok(((UINT *)Map.pData)[i * RESULTS + j] == Expected[j], "input %#x, result %u: %#x, expected %#x\n",
                       Inputs[i], j, ((UINT *)Map.pData)[i * RESULTS + j], Expected[j]);
            }
            ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Read, 0);
        }
        ID3D11DeviceContext_ClearState(Context);
    }
    if (OutputView)
        ID3D11UnorderedAccessView_Release(OutputView);
    if (InputView)
        ID3D11ShaderResourceView_Release(InputView);
    if (Read)
        ID3D11Buffer_Release(Read);
    if (Output)
        ID3D11Buffer_Release(Output);
    if (Input)
        ID3D11Buffer_Release(Input);
}

START_TEST(BitCasts)
{
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D10Blob *Code = NULL, *Errors = NULL;
    ID3D11ComputeShader *Shader = NULL;
    ID3D11DeviceContext *Context;
    ID3D11Device *Device;
    HRESULT Hr;

    Hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", "cs_5_0", D3DCOMPILE_IEEE_STRICTNESS, 0, &Code, &Errors);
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
            Run(Device, Context, Shader);
            ID3D11ComputeShader_Release(Shader);
        }
        ID3D11DeviceContext_Release(Context);
        ID3D11Device_Release(Device);
    }
    ID3D10Blob_Release(Code);
}
