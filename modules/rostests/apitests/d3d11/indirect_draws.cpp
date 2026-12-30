/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a draw from an argument buffer takes the same vertices as a direct one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#define ELEMENTS 64u
#define RESULTS 64u

struct ARGUMENTS
{
    UINT Count, Instances, Start;
    INT Base;
    UINT StartInstance;
};

static const ARGUMENTS Cases[] = {
    { 4, 1, 0, 0, 0 }, { 4, 1, 3, 0, 0 }, { 4, 3, 0, 0, 0 }, { 5, 2, 1, 7, 0 }, { 5, 2, 1, -2, 0 }, { 6, 2, 2, 1, 5 }, { 0, 1, 0, 0, 0 }, { 4, 0, 0, 0, 0 }, { 1, 9, 4, 0, 2 },
};

static const UINT Offsets[] = { 0, 4, 8, 20, 40 };

static const char Source[] =
    "struct V { uint vertex : VERTEX; uint instance : INSTANCE; uint id : SV_VertexID; uint number : SV_InstanceID; };\n"
    "uint4 main(V i) : OUTPUT { return uint4(i.vertex, i.instance, i.id, i.number); }\n";

struct INDIRECT_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Immediate, *Deferred;
    ID3D11VertexShader *Vertex;
    ID3D11GeometryShader *Output;
    ID3D11InputLayout *Layout;
    ID3D11Buffer *Numbers, *Indices[2], *Arguments, *Result, *Readback;
    ID3D11Query *Statistics;
};

static UINT IndexValue(UINT Index)
{
    return (Index * 5 + 3) % 32;
}

static ID3D11Buffer *Buffer(INDIRECT_TEST *Test, UINT Size, UINT Bind, UINT Misc, D3D11_USAGE Usage, const void *Data)
{
    const D3D11_BUFFER_DESC Desc = { Size, Usage, Bind, Usage == D3D11_USAGE_STAGING ? (UINT)D3D11_CPU_ACCESS_READ : 0, Misc };
    const D3D11_SUBRESOURCE_DATA Initial = { Data };
    ID3D11Buffer *Result = NULL;
    const HRESULT hr = Test->Device->CreateBuffer(&Desc, Data ? &Initial : NULL, &Result);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Result;
}

static BOOL Init(INDIRECT_TEST *Test)
{
    static const D3D11_INPUT_ELEMENT_DESC Elements[] = {
        { "VERTEX", 0, DXGI_FORMAT_R32_UINT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "INSTANCE", 0, DXGI_FORMAT_R32_UINT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
    };
    const D3D11_SO_DECLARATION_ENTRY Declaration = { 0, "OUTPUT", 0, 0, 4, 0 };
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    const D3D11_QUERY_DESC Query = { D3D11_QUERY_SO_STATISTICS };
    UINT Numbers[ELEMENTS], Long[ELEMENTS];
    const UINT Stride = 16;
    USHORT Short[ELEMENTS];
    ID3DBlob *Code = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Immediate);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Immediate);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    for (UINT Index = 0; Index < ELEMENTS; Index++)
    {
        Numbers[Index] = 100 + Index;
        Long[Index] = Short[Index] = (USHORT)IndexValue(Index);
    }
    hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "vs_5_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    Test->Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Test->Vertex);
    hr = Test->Device->CreateGeometryShaderWithStreamOutput(Code->GetBufferPointer(), Code->GetBufferSize(), &Declaration, 1, &Stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Test->Output);
    ok(hr == S_OK, "stream output: %#lx\n", hr);
    hr = Test->Device->CreateInputLayout(Elements, ARRAYSIZE(Elements), Code->GetBufferPointer(), Code->GetBufferSize(), &Test->Layout);
    ok(hr == S_OK, "layout: %#lx\n", hr);
    Code->Release();
    hr = Test->Device->CreateDeferredContext(0, &Test->Deferred);
    ok(hr == S_OK, "deferred context: %#lx\n", hr);
    hr = Test->Device->CreateQuery(&Query, &Test->Statistics);
    ok(hr == S_OK, "query: %#lx\n", hr);
    Test->Numbers = Buffer(Test, sizeof(Numbers), D3D11_BIND_VERTEX_BUFFER, 0, D3D11_USAGE_IMMUTABLE, Numbers);
    Test->Indices[0] = Buffer(Test, sizeof(Short), D3D11_BIND_INDEX_BUFFER, 0, D3D11_USAGE_IMMUTABLE, Short);
    Test->Indices[1] = Buffer(Test, sizeof(Long), D3D11_BIND_INDEX_BUFFER, 0, D3D11_USAGE_IMMUTABLE, Long);
    Test->Arguments = Buffer(Test, 256, 0, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS, D3D11_USAGE_DEFAULT, NULL);
    Test->Result = Buffer(Test, RESULTS * 16, D3D11_BIND_STREAM_OUTPUT, 0, D3D11_USAGE_DEFAULT, NULL);
    Test->Readback = Buffer(Test, RESULTS * 16, 0, 0, D3D11_USAGE_STAGING, NULL);
    return Test->Vertex && Test->Output && Test->Layout && Test->Deferred && Test->Statistics && Test->Numbers && Test->Indices[0] && Test->Indices[1] && Test->Arguments && Test->Result &&
           Test->Readback;
}

/* Format 0 and 1 are 16-bit and 32-bit indices, 2 draws without indices, 3 has no index buffer. */
static void Check(INDIRECT_TEST *Test, const ARGUMENTS *Case, UINT Format, UINT Offset, BOOL Indirect, BOOL Deferred)
{
    static const UINT Zero[RESULTS * 4] = {}, Nothing = 0;
    const UINT At = Indirect ? Offset * 4 : 0, Strides[] = { 4, 4 }, Starts[] = { 0, 0 };
    ID3D11Buffer *const Buffers[] = { Test->Numbers, Test->Numbers };
    ID3D11DeviceContext *Context = Deferred ? Test->Deferred : Test->Immediate;
    D3D11_QUERY_DATA_SO_STATISTICS Statistics = {};
    UINT Arguments[64] = {};
    D3D11_MAPPED_SUBRESOURCE Map;
    HRESULT hr;

    if (Format != 2)
        memcpy(&Arguments[At / 4], Case, sizeof(*Case));
    else
        Arguments[At / 4] = Case->Count, Arguments[At / 4 + 1] = Case->Instances, Arguments[At / 4 + 2] = Case->Start, Arguments[At / 4 + 3] = Case->StartInstance;
    Test->Immediate->UpdateSubresource(Test->Arguments, 0, NULL, Arguments, 0, 0);
    Test->Immediate->UpdateSubresource(Test->Result, 0, NULL, Zero, 0, 0);
    Context->ClearState();
    Context->IASetInputLayout(Test->Layout);
    Context->IASetVertexBuffers(0, 2, Buffers, Strides, Starts);
    Context->IASetIndexBuffer(Format == 3 ? NULL : Test->Indices[Format & 1], Format == 1 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, Offset);
    Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    Context->VSSetShader(Test->Vertex, NULL, 0);
    Context->GSSetShader(Test->Output, NULL, 0);
    Context->SOSetTargets(1, &Test->Result, &Nothing);
    Context->Begin(Test->Statistics);
    if (Format == 2 && Indirect)
        Context->DrawInstancedIndirect(Test->Arguments, At);
    else if (Format == 2)
        Context->DrawInstanced(Case->Count, Case->Instances, Case->Start, Case->StartInstance);
    else if (Indirect)
        Context->DrawIndexedInstancedIndirect(Test->Arguments, At);
    else
        Context->DrawIndexedInstanced(Case->Count, Case->Instances, Case->Start, Case->Base, Case->StartInstance);
    Context->End(Test->Statistics);
    Context->SOSetTargets(0, NULL, NULL);
    if (Deferred)
    {
        ID3D11CommandList *List = NULL;

        hr = Context->FinishCommandList(FALSE, &List);
        ok(hr == S_OK, "finish: %#lx\n", hr);
        if (List)
        {
            Test->Immediate->ExecuteCommandList(List, FALSE);
            List->Release();
        }
    }
    while ((hr = Test->Immediate->GetData(Test->Statistics, &Statistics, sizeof(Statistics), 0)) == S_FALSE)
        ;
    ok(hr == S_OK, "statistics: %#lx\n", hr);
    Test->Immediate->CopyResource(Test->Readback, Test->Result);
    hr = Test->Immediate->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr))
        return;
    ok(Statistics.NumPrimitivesWritten == Case->Count * Case->Instances && Statistics.PrimitivesStorageNeeded == Case->Count * Case->Instances,
       "format %u, offset %u, %s: %I64u of %I64u points, expected %u\n", Format, Offset, Indirect ? "indirect" : "direct", Statistics.NumPrimitivesWritten, Statistics.PrimitivesStorageNeeded,
       Case->Count * Case->Instances);
    for (UINT Index = 0; Index < RESULTS; Index++)
    {
        const UINT *Value = (const UINT *)Map.pData + Index * 4, Vertex = Case->Count ? Index % Case->Count : 0, Instance = Case->Count ? Index / Case->Count : 0;
        UINT Wanted[4] = {}, Number;

        if (Index < Case->Count * Case->Instances)
        {
            Number = Format == 3 ? 0 : Format == 2 ? Vertex : IndexValue(Offset / (Format ? 4 : 2) + Case->Start + Vertex);
            Wanted[2] = Number;
            Number += Format == 2 ? Case->Start : Case->Base;
            Wanted[0] = Number < ELEMENTS ? 100 + Number : 0;
            Wanted[1] = 100 + Case->StartInstance + Instance;
            Wanted[3] = Instance;
        }
        ok(!memcmp(Value, Wanted, sizeof(Wanted)), "format %u, offset %u, %s, case %u, point %u: %u %u %u %u, expected %u %u %u %u\n", Format, Offset, Indirect ? "indirect" : "direct",
           (UINT)(Case - Cases), Index, Value[0], Value[1], Value[2], Value[3], Wanted[0], Wanted[1], Wanted[2], Wanted[3]);
    }
    Test->Immediate->Unmap(Test->Readback, 0);
}

/* The storage a draw asks for counts with no buffer to take it. */
static void TestStatistics(INDIRECT_TEST *Test)
{
    for (UINT Case = 0; Case < 3; Case++)
    {
        const D3D11_QUERY_DESC Desc = { D3D11_QUERY_SO_OVERFLOW_PREDICATE };
        D3D11_QUERY_DATA_SO_STATISTICS Statistics = {};
        const BOOL Declared = Case < 2;
        ID3D11Predicate *Overflow = NULL;
        BOOL Value = 2;
        HRESULT hr;

        hr = Test->Device->CreatePredicate(&Desc, &Overflow);
        ok(hr == S_OK, "predicate: %#lx\n", hr);
        if (FAILED(hr))
            return;
        Test->Immediate->ClearState();
        Test->Immediate->IASetInputLayout(Test->Layout);
        Test->Immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        Test->Immediate->VSSetShader(Test->Vertex, NULL, 0);
        if (Declared)
            Test->Immediate->GSSetShader(Test->Output, NULL, 0);
        if (Case == 1)
        {
            /* There is room for two of the five. */
            const UINT Offset = (RESULTS - 2) * 16;

            Test->Immediate->SOSetTargets(1, &Test->Result, &Offset);
        }
        Test->Immediate->Begin(Test->Statistics);
        Test->Immediate->Begin(Overflow);
        Test->Immediate->Draw(5, 0);
        Test->Immediate->End(Overflow);
        Test->Immediate->End(Test->Statistics);
        while ((hr = Test->Immediate->GetData(Test->Statistics, &Statistics, sizeof(Statistics), 0)) == S_FALSE)
            ;
        ok(hr == S_OK, "statistics: %#lx\n", hr);
        while ((hr = Test->Immediate->GetData(Overflow, &Value, sizeof(Value), 0)) == S_FALSE)
            ;
        ok(hr == S_OK, "overflow: %#lx\n", hr);
        ok(Statistics.NumPrimitivesWritten == (Case == 1 ? 2 : 0) && Statistics.PrimitivesStorageNeeded == (Declared ? 5 : 0), "case %u: %I64u of %I64u points\n", Case,
           Statistics.NumPrimitivesWritten, Statistics.PrimitivesStorageNeeded);
        ok(Value == Declared, "case %u: overflow %d\n", Case, Value);
        Overflow->Release();
    }
}

START_TEST(indirect_draws)
{
    INDIRECT_TEST Test = {};

    if (Init(&Test))
    {
        for (UINT Case = 0; Case < ARRAYSIZE(Cases); Case++)
            for (UINT Format = 0; Format < 4; Format++)
                for (UINT Offset = 0; Offset < ARRAYSIZE(Offsets); Offset++)
                    for (UINT Way = 0; Way < 3; Way++)
                        Check(&Test, &Cases[Case], Format, Offsets[Offset], Way > 0, Way > 1);
        TestStatistics(&Test);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    IUnknown *const Objects[] = { Test.Statistics, Test.Numbers, Test.Indices[0], Test.Indices[1], Test.Arguments, Test.Result, Test.Readback, Test.Layout, Test.Vertex, Test.Output, Test.Deferred,
                                  Test.Immediate, Test.Device };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}
