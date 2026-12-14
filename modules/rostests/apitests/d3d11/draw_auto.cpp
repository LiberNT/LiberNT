/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how many vertices DrawAuto takes from a stream output buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "software_adapter.h"

#define SIZE 256u
#define RESULT_SIZE 1024u
#define APPEND 0xffffffffu

static const UINT Written[] = { 0, 1, 2, 3, 5, 6, 16, 20 };
static const UINT Starts[] = { 0, 16, 64, APPEND };
static const UINT Strides[] = { 0, 4, 12, 16, 20, 32, 64 };
static const UINT Offsets[] = { 0, 4, 16, 64, 80, 256, 260 };
static const D3D11_PRIMITIVE_TOPOLOGY Topologies[] = { D3D11_PRIMITIVE_TOPOLOGY_POINTLIST, D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST };

static const char Source[] =
    "uint4 first(uint id : SV_VertexID) : OUTPUT { return id + 1; }\n"
    "uint2 second(uint id : SV_VertexID, uint value : INPUT) : OUTPUT { return uint2(id + 1, value); }\n";

struct AUTO
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Immediate, *Deferred;
    ID3D11VertexShader *First, *Second;
    ID3D11GeometryShader *FirstOutput, *SecondOutput;
    ID3D11InputLayout *Layout;
    ID3D11Buffer *Middle, *Other, *Plain, *Unused, *Result, *Readback;
    ID3D11Query *Statistics;
};

static ID3D11Buffer *Buffer(AUTO *Test, UINT Size, UINT Bind, D3D11_USAGE Usage)
{
    const D3D11_BUFFER_DESC Desc = { Size, Usage, Bind, Usage == D3D11_USAGE_STAGING ? (UINT)D3D11_CPU_ACCESS_READ : 0 };
    ID3D11Buffer *Result = NULL;
    const HRESULT hr = Test->Device->CreateBuffer(&Desc, NULL, &Result);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Result;
}

static BOOL CreateStage(AUTO *Test, const char *Entry, UINT Components, ID3D11VertexShader **Vertex, ID3D11GeometryShader **Output)
{
    const D3D11_SO_DECLARATION_ENTRY Declaration = { 0, "OUTPUT", 0, 0, (BYTE)Components, 0 };
    const D3D11_INPUT_ELEMENT_DESC Element = { "INPUT", 0, DXGI_FORMAT_R32_UINT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    const UINT Stride = Components * 4;
    ID3DBlob *Code = NULL;
    HRESULT hr;

    hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, Entry, "vs_5_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "%s: %#lx\n", Entry, hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, Vertex);
    ok(hr == S_OK, "%s: vertex shader %#lx\n", Entry, hr);
    hr = Test->Device->CreateGeometryShaderWithStreamOutput(Code->GetBufferPointer(), Code->GetBufferSize(), &Declaration, 1, &Stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, NULL, Output);
    ok(hr == S_OK, "%s: stream output %#lx\n", Entry, hr);
    if (Components == 2)
    {
        hr = Test->Device->CreateInputLayout(&Element, 1, Code->GetBufferPointer(), Code->GetBufferSize(), &Test->Layout);
        ok(hr == S_OK, "layout: %#lx\n", hr);
    }
    Code->Release();
    return *Vertex && *Output;
}

static BOOL Init(AUTO *Test)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    const D3D11_QUERY_DESC Query = { D3D11_QUERY_SO_STATISTICS };
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Immediate);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Immediate);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    hr = Test->Device->CreateDeferredContext(0, &Test->Deferred);
    ok(hr == S_OK, "deferred context: %#lx\n", hr);
    hr = Test->Device->CreateQuery(&Query, &Test->Statistics);
    ok(hr == S_OK, "query: %#lx\n", hr);
    Test->Middle = Buffer(Test, SIZE, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
    Test->Other = Buffer(Test, SIZE, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
    Test->Plain = Buffer(Test, SIZE, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
    Test->Unused = Buffer(Test, SIZE, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DEFAULT);
    Test->Result = Buffer(Test, RESULT_SIZE, D3D11_BIND_STREAM_OUTPUT, D3D11_USAGE_DEFAULT);
    Test->Readback = Buffer(Test, RESULT_SIZE, 0, D3D11_USAGE_STAGING);
    return CreateStage(Test, "first", 4, &Test->First, &Test->FirstOutput) && CreateStage(Test, "second", 2, &Test->Second, &Test->SecondOutput) && Test->Layout && Test->Deferred && Test->Statistics &&
           Test->Middle && Test->Other && Test->Plain && Test->Unused && Test->Result && Test->Readback;
}

static void Fill(AUTO *Test, ID3D11Buffer *Middle, UINT Count, UINT Start)
{
    static const UINT Zero[SIZE / 4] = {};
    const UINT None = 0;

    Test->Immediate->ClearState();
    Test->Immediate->UpdateSubresource(Middle, 0, NULL, Zero, 0, 0);
    Test->Immediate->VSSetShader(Test->First, NULL, 0);
    Test->Immediate->GSSetShader(Test->FirstOutput, NULL, 0);
    Test->Immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    if (Start == APPEND)
    {
        /* Two vertices first, then the rest behind them. */
        Test->Immediate->SOSetTargets(1, &Middle, &None);
        Test->Immediate->Draw(2, 0);
    }
    Test->Immediate->SOSetTargets(1, &Middle, &Start);
    if (Count)
        Test->Immediate->Draw(Count, 0);
    Test->Immediate->SOSetTargets(0, NULL, NULL);
}

static BOOL Draw(AUTO *Test, ID3D11Buffer *const *Buffers, UINT Stride, UINT Offset, UINT Topology, BOOL Deferred, UINT *Values, UINT64 *Primitives)
{
    static const UINT Zero[RESULT_SIZE / 4] = {};
    ID3D11DeviceContext *Context = Deferred ? Test->Deferred : Test->Immediate;
    D3D11_QUERY_DATA_SO_STATISTICS Statistics = {};
    D3D11_MAPPED_SUBRESOURCE Map;
    const UINT None = 0, Others[] = { Stride, Stride }, Places[] = { Offset, 0 };
    HRESULT hr;

    memset(Values, 0, RESULT_SIZE);
    *Primitives = 0;
    Test->Immediate->UpdateSubresource(Test->Result, 0, NULL, Zero, 0, 0);
    Context->ClearState();
    Context->VSSetShader(Test->Second, NULL, 0);
    Context->GSSetShader(Test->SecondOutput, NULL, 0);
    Context->IASetInputLayout(Test->Layout);
    Context->IASetPrimitiveTopology(Topologies[Topology]);
    Context->IASetVertexBuffers(0, 2, Buffers, Others, Places);
    Context->SOSetTargets(1, &Test->Result, &None);
    Context->Begin(Test->Statistics);
    Context->DrawAuto();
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
    Test->Immediate->CopyResource(Test->Readback, Test->Result);
    hr = Test->Immediate->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    while ((hr = Test->Immediate->GetData(Test->Statistics, &Statistics, sizeof(Statistics), 0)) == S_FALSE)
        ;
    ok(hr == S_OK, "statistics: %#lx\n", hr);
    memcpy(Values, Map.pData, RESULT_SIZE);
    *Primitives = Statistics.NumPrimitivesWritten;
    Test->Immediate->Unmap(Test->Readback, 0);
    return TRUE;
}

static UINT PrimitiveCount(UINT Topology, UINT Vertices)
{
    return Topology == 0 ? Vertices : Topology == 1 ? Vertices ? Vertices - 1 : 0 : Vertices / 3;
}

static void Check(AUTO *Test, UINT Count, UINT Start, UINT Stride, UINT Offset, UINT Topology, BOOL Deferred)
{
    ID3D11Buffer *const Buffers[] = { Test->Middle, NULL };
    const UINT From = Start == APPEND ? 32 : Start, End = From + min(Count, (SIZE - From) / 16) * 16;
    const UINT Vertices = Stride && End > Offset ? (End - Offset) / Stride : 0, Corners = Topology + 1;
    UINT Values[RESULT_SIZE / 4], Model[SIZE / 4] = {}, Wrong = 0;
    const UINT Wanted = PrimitiveCount(Topology, Vertices);
    UINT64 Primitives;

    if (Start == APPEND)
        for (UINT Word = 0; Word < 8; Word++)
            Model[Word] = Word / 4 + 1;
    for (UINT Word = From / 4; Word < End / 4; Word++)
        Model[Word] = (Word - From / 4) / 4 + 1;
    if (!Draw(Test, Buffers, Stride, Offset, Topology, Deferred, Values, &Primitives))
        return;
    ok(Primitives == Wanted, "%u written at %#x, stride %u, offset %u, topology %u%s: %I64u primitives, expected %u\n", Count, Start, Stride, Offset, Topologies[Topology],
       Deferred ? ", deferred" : "", Primitives, Wanted);
    for (UINT Index = 0; Index < RESULT_SIZE / 8; Index++)
    {
        const UINT Vertex = Topology == 1 ? Index / 2 + Index % 2 : Index;

        if (Index < Wanted * Corners)
            Wrong += Values[Index * 2] != Vertex + 1 || Values[Index * 2 + 1] != Model[(Offset + Vertex * Stride) / 4];
        else
            Wrong += Values[Index * 2] || Values[Index * 2 + 1];
    }
    ok(!Wrong, "%u written at %#x, stride %u, offset %u, topology %u%s: %u wrong vertices\n", Count, Start, Stride, Offset, Topologies[Topology], Deferred ? ", deferred" : "", Wrong);
}

/* The buffer in the first slot decides, whatever was bound last or copied into it.
 * Software adapters of Windows add up the buffers of every slot. */
static void TestSlots(AUTO *Test)
{
    static const UINT Zero[SIZE / 4] = {};
    const struct
    {
        const char *Name;
        ID3D11Buffer *Buffers[2];
        UINT Vertices, Sum;
    } Cases[] = {
        { "alone", { Test->Middle, NULL }, 5, 5 },
        { "another behind it", { Test->Middle, Test->Other }, 5, 8 },
        { "the other first", { Test->Other, Test->Middle }, 3, 8 },
        { "an ordinary buffer first", { Test->Plain, Test->Middle }, 0, 5 },
        { "a buffer never written first", { Test->Unused, Test->Middle }, 0, 5 },
        { "nothing first", { NULL, Test->Middle }, 0, 5 },
    };
    UINT Values[RESULT_SIZE / 4];
    UINT64 Primitives;

    Fill(Test, Test->Middle, 5, 0);
    Fill(Test, Test->Other, 3, 0);
    for (UINT Pass = 0; Pass < 3; Pass++)
    {
        if (Pass == 1)
            Test->Immediate->CopyResource(Test->Other, Test->Middle);
        if (Pass == 2)
            Test->Immediate->UpdateSubresource(Test->Middle, 0, NULL, Zero, 0, 0);
        for (UINT Case = 0; Case < ARRAYSIZE(Cases); Case++)
            for (UINT Deferred = 0; Deferred < 2; Deferred++)
                if (Draw(Test, Cases[Case].Buffers, 16, 0, 0, Deferred, Values, &Primitives))
                    ok(Primitives == Cases[Case].Vertices || (!is_reactos() && Primitives == Cases[Case].Sum), "%s, pass %u%s: %I64u vertices, expected %u\n", Cases[Case].Name, Pass, Deferred ? ", deferred" : "", Primitives, Cases[Case].Vertices);
    }
}

START_TEST(draw_auto)
{
    AUTO Test = {};

    const BOOL Ready = Init(&Test), Software = Ready && IsSoftwareDevice(Test.Device);

    if (Ready && !Software)
        skip("draws without a stride or a buffer are undefined on hardware\n");
    if (Software)
    {
        for (UINT Count = 0; Count < ARRAYSIZE(Written); Count++)
        {
            for (UINT Start = 0; Start < ARRAYSIZE(Starts); Start++)
            {
                Fill(&Test, Test.Middle, Written[Count], Starts[Start]);
                for (UINT Stride = 0; Stride < ARRAYSIZE(Strides); Stride++)
                    for (UINT Offset = 0; Offset < ARRAYSIZE(Offsets); Offset++)
                        for (UINT Topology = 0; Topology < ARRAYSIZE(Topologies); Topology++)
                            Check(&Test, Written[Count], Starts[Start], Strides[Stride], Offsets[Offset], Topology, (Stride + Offset) & 1);
            }
        }
        TestSlots(&Test);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    IUnknown *const Objects[] = { Test.Statistics, Test.Middle, Test.Other, Test.Plain, Test.Unused, Test.Result, Test.Readback, Test.Layout, Test.First, Test.Second, Test.FirstOutput, Test.SecondOutput, Test.Deferred, Test.Immediate,
                                  Test.Device };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}
