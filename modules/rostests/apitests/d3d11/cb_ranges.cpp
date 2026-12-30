/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which part of a constant buffer Direct3D 11.1 binds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>

#define UNSET 0xccccccccu

static const UINT Sizes[] = { 16, 240, 256, 1024, 65536, 66048, 131072 };
static const UINT Firsts[] = { 0, 1, 8, 16, 17, 32, 48, 64, 80, 4080, 4096, 4112, 8176, 8192, 0x7ffffff0, 0xfffffff0, 0xffffffff };
static const UINT Counts[] = { 0, 1, 8, 15, 16, 17, 32, 48, 64, 80, 4080, 4096, 4097, 4112, 8192, 0xfffffff0, 0xffffffff };
static const UINT Reads[] = { 0, 1, 14, 15, 16, 31, 32, 63, 64, 4079, 4080, 4095 };

#define READ_COUNT ARRAYSIZE(Reads)

static const char Source[] =
    "cbuffer b : register(b1) { uint4 c[4096]; };\n"
    "RWStructuredBuffer<uint> u : register(u0);\n"
    "StructuredBuffer<uint> t : register(t0);\n"
    "[numthreads(12, 1, 1)] void main(uint i : SV_DispatchThreadID) { u[i] = c[t[i]].y; }\n";

struct RANGES
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11DeviceContext1 *Context1;
    ID3D11ComputeShader *Shader;
    ID3D11Buffer *Output, *Readback, *Input, *Constants[ARRAYSIZE(Sizes)];
    ID3D11UnorderedAccessView *OutputView;
    ID3D11ShaderResourceView *InputView;
};

static ID3D11Buffer *Buffer(RANGES *Test, UINT Size, UINT Bind, D3D11_USAGE Usage, const void *Data)
{
    const BOOL Structured = Bind == D3D11_BIND_UNORDERED_ACCESS || Bind == D3D11_BIND_SHADER_RESOURCE;
    const D3D11_BUFFER_DESC Desc = { Size, Usage, Bind, Usage == D3D11_USAGE_STAGING ? (UINT)D3D11_CPU_ACCESS_READ : 0, Structured ? (UINT)D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0, Structured ? 4u : 0 };
    const D3D11_SUBRESOURCE_DATA Initial = { Data };
    ID3D11Buffer *Result = NULL;
    const HRESULT hr = Test->Device->CreateBuffer(&Desc, Data ? &Initial : NULL, &Result);

    ok(hr == S_OK, "buffer of %u bytes: %#lx\n", Size, hr);
    return Result;
}

static BOOL Init(RANGES *Test)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_1;
    ID3DBlob *Code = NULL;
    UINT *Data;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11.1 device, %#lx\n", hr);
        return FALSE;
    }
    hr = Test->Context->QueryInterface(IID_ID3D11DeviceContext1, (void **)&Test->Context1);
    ok(hr == S_OK, "context: %#lx\n", hr);
    hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Test->Shader);
    ok(hr == S_OK, "compute shader: %#lx\n", hr);
    Code->Release();
    Test->Output = Buffer(Test, READ_COUNT * 4, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, NULL);
    Test->Readback = Buffer(Test, READ_COUNT * 4, 0, D3D11_USAGE_STAGING, NULL);
    Test->Input = Buffer(Test, READ_COUNT * 4, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, Reads);
    Data = (UINT *)malloc(Sizes[ARRAYSIZE(Sizes) - 1]);
    if (!Data || !Test->Output || !Test->Readback || !Test->Input || !Test->Context1 || !Test->Shader)
    {
        free(Data);
        return FALSE;
    }
    /* Every constant holds its own number plus one. */
    for (UINT Index = 0; Index < Sizes[ARRAYSIZE(Sizes) - 1] / 4; Index++)
        Data[Index] = Index / 4 + 1;
    for (UINT Index = 0; Index < ARRAYSIZE(Sizes); Index++)
        Test->Constants[Index] = Buffer(Test, Sizes[Index], D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DEFAULT, Data);
    free(Data);
    hr = Test->Device->CreateUnorderedAccessView(Test->Output, NULL, &Test->OutputView);
    ok(hr == S_OK, "output view: %#lx\n", hr);
    hr = Test->Device->CreateShaderResourceView(Test->Input, NULL, &Test->InputView);
    ok(hr == S_OK, "input view: %#lx\n", hr);
    Test->Context->CSSetShader(Test->Shader, NULL, 0);
    Test->Context->CSSetShaderResources(0, 1, &Test->InputView);
    Test->Context->CSSetUnorderedAccessViews(0, 1, &Test->OutputView, NULL);
    return Test->OutputView && Test->InputView;
}

static void Check(RANGES *Test, const char *Name, ID3D11Buffer *Wanted, UINT Size, UINT First, UINT Count)
{
    ID3D11Buffer *Bound = NULL;
    UINT BoundFirst = UNSET, BoundCount = UNSET, Values[READ_COUNT] = {};
    D3D11_MAPPED_SUBRESOURCE Map;

    Test->Context1->CSGetConstantBuffers1(1, 1, &Bound, &BoundFirst, &BoundCount);
    ok(Bound == Wanted && BoundFirst == First && BoundCount == Count, "%s: bound %p %#x %#x, expected %p %#x %#x\n", Name, Bound, BoundFirst, BoundCount, Wanted, First, Count);
    Test->Context->Dispatch(1, 1, 1);
    Test->Context->CopyResource(Test->Readback, Test->Output);
    if (SUCCEEDED(Test->Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map)))
    {
        memcpy(Values, Map.pData, sizeof(Values));
        Test->Context->Unmap(Test->Readback, 0);
    }
    for (UINT Index = 0; Index < READ_COUNT; Index++)
    {
        const UINT64 At = (UINT64)First + Reads[Index];
        const UINT Value = Reads[Index] < Count && At < Size / 16 ? (UINT)At + 1 : 0;

        ok(Values[Index] == Value, "%s, %u bytes, %#x + %#x: constant %u is %u, expected %u\n", Name, Size, First, Count, Reads[Index], Values[Index], Value);
    }
    if (Bound)
        Bound->Release();
}

START_TEST(cb_ranges)
{
    RANGES Test = {};

    if (Init(&Test))
    {
        for (UINT Size = 1; Size < ARRAYSIZE(Sizes); Size++)
        {
            Test.Context->CSSetConstantBuffers(1, 1, &Test.Constants[Size]);
            Check(&Test, "plain", Test.Constants[Size], Sizes[Size], 0, 4096);
            for (UINT First = 0; First < ARRAYSIZE(Firsts); First++)
            {
                for (UINT Count = 0; Count < ARRAYSIZE(Counts); Count++)
                {
                    Test.Context->CSSetConstantBuffers(1, 1, &Test.Constants[0]);
                    Test.Context1->CSSetConstantBuffers1(1, 1, &Test.Constants[Size], &Firsts[First], &Counts[Count]);
                    /* An invalid range leaves the slot alone. */
                    if (Firsts[First] % 16 || Counts[Count] % 16 || Counts[Count] > 4096)
                        Check(&Test, "refused range", Test.Constants[0], Sizes[0], 0, 4096);
                    else
                        Check(&Test, "range", Test.Constants[Size], Sizes[Size], Firsts[First], Counts[Count]);
                }
            }
            Test.Context->CSSetConstantBuffers(1, 1, &Test.Constants[0]);
            Test.Context1->CSSetConstantBuffers1(1, 1, &Test.Constants[Size], NULL, NULL);
            Check(&Test, "no arrays", Test.Constants[Size], Sizes[Size], 0, 4096);
            Test.Context->CSSetConstantBuffers(1, 1, &Test.Constants[0]);
            Test.Context1->CSSetConstantBuffers1(1, 1, &Test.Constants[Size], &Firsts[3], NULL);
            Check(&Test, "no counts", Test.Constants[0], Sizes[0], 0, 4096);
            Test.Context->CSSetConstantBuffers(1, 1, &Test.Constants[0]);
            Test.Context1->CSSetConstantBuffers1(1, 1, &Test.Constants[Size], NULL, &Counts[4]);
            Check(&Test, "no firsts", Test.Constants[0], Sizes[0], 0, 4096);
        }
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < ARRAYSIZE(Sizes); Index++)
        if (Test.Constants[Index])
            Test.Constants[Index]->Release();
    IUnknown *const Objects[] = { Test.OutputView, Test.InputView, Test.Output, Test.Readback, Test.Input, Test.Shader, Test.Context1, Test.Context, Test.Device };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}
