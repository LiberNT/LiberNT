/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests cube map sampling within the faces and across their edges
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "software_adapter.h"

#define QUERIES 384u
#define CUBES 3u
#define MAX_SIZE 5u

enum
{
    OP_LEVEL,
    OP_GRADIENT,
    OP_ARRAY,
    OP_GATHER,
    OP_COMPARE,
    OP_COMPARE_GATHER,
    OP_COUNT,
};

struct QUERY
{
    float Direction[3], Lod;
    float Dx[3], Cube;
    float Dy[3], Reference;
};

struct CUBE_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11ComputeShader *Shader;
    ID3D11ShaderResourceView *Queries, *Views[2][3];
    ID3D11Buffer *Output, *Readback;
    ID3D11UnorderedAccessView *View;
};

typedef float VALUE[4];

static const char Shader[] =
    "struct Q { float3 at; float lod; float3 dx; float cube; float3 dy; float ref; };\n"
    "StructuredBuffer<Q> q : register(t0);\n"
    "TextureCube<float4> a : register(t1);\n"
    "TextureCubeArray<float4> b : register(t2);\n"
    "TextureCube<float> c : register(t3);\n"
    "SamplerState s : register(s0);\n"
    "SamplerComparisonState t : register(s1);\n"
    "RWStructuredBuffer<float4> u : register(u0);\n"
    "[numthreads(1, 1, 1)] void main(uint3 g : SV_GroupID)\n"
    "{\n"
    "    Q i = q[g.x]; uint o = g.x * 6;\n"
    "    u[o + 0] = a.SampleLevel(s, i.at, i.lod);\n"
    "    u[o + 1] = a.SampleGrad(s, i.at, i.dx, i.dy);\n"
    "    u[o + 2] = b.SampleLevel(s, float4(i.at, i.cube), i.lod);\n"
    "    u[o + 3] = a.Gather(s, i.at);\n"
    "    u[o + 4] = c.SampleCmpLevelZero(t, i.at, i.ref);\n"
    "    u[o + 5] = c.GatherCmp(t, i.at, i.ref);\n"
    "}\n";

/* The axes that the texture coordinates and the face itself follow: index of the axis and its sign. */
static const struct
{
    UINT Axis[3];
    INT Sign[3];
} Faces[6] =
{
    { { 2, 1, 0 }, { -1, -1, 1 } }, { { 2, 1, 0 }, { 1, -1, -1 } }, { { 0, 2, 1 }, { 1, 1, 1 } }, { { 0, 2, 1 }, { 1, -1, -1 } }, { { 0, 1, 2 }, { 1, -1, 1 } }, { { 0, 1, 2 }, { -1, -1, -1 } },
};

static UINT MipSize(UINT Size, UINT Mip)
{
    return max(Size >> Mip, 1u);
}

static float Texel(UINT Slice, UINT Mip, UINT X, UINT Y, UINT Channel)
{
    return (float)((X * 7 + Y * 13 + Slice * 37 + Mip * 23 + Channel * 31) % 64);
}

static void FillQueries(QUERY *Queries)
{
    UINT State = 1234;

    for (UINT Index = 0; Index < QUERIES; Index++)
    {
        QUERY *Query = &Queries[Index];
        const UINT Face = Index % 6;
        UINT Random[6];
        float At[2], Scale;

        for (UINT Step = 0; Step < ARRAYSIZE(Random); Step++)
        {
            State = State * 1664525 + 1013904223;
            Random[Step] = State >> 12;
        }
        for (UINT Axis = 0; Axis < 2; Axis++)
        {
            At[Axis] = ((INT)(Random[Axis] % 255) - 127) / 128.0f;
            if (Random[2] >> Axis & 1)
                At[Axis] = At[Axis] < 0 ? -127 / 128.0f : 127 / 128.0f;
        }
        Scale = (float)(1 << Random[3] % 5) / 4;
        Query->Direction[Faces[Face].Axis[0]] = At[0] * Faces[Face].Sign[0] * Scale;
        Query->Direction[Faces[Face].Axis[1]] = At[1] * Faces[Face].Sign[1] * Scale;
        Query->Direction[Faces[Face].Axis[2]] = Faces[Face].Sign[2] * Scale;
        Query->Lod = ((INT)(Random[4] % 900) - 200) / 256.0f;
        memset(Query->Dx, 0, sizeof(Query->Dx));
        memset(Query->Dy, 0, sizeof(Query->Dy));
        Query->Dx[Faces[Face].Axis[0]] = (float)(1 << Random[5] % 5) / 8 * Scale;
        Query->Dy[Faces[Face].Axis[1]] = Query->Dx[Faces[Face].Axis[0]] / 2;
        Query->Cube = Index % 7 * 0.75f - 1;
        Query->Reference = (float)(Random[3] / 8 % 66) - 1;
    }
}

/* Fetches a texel up to one step past the edges of a face, FALSE for the one that no corner has. */
static BOOL Fetch(UINT Cube, UINT Face, UINT Mip, INT Size, INT X, INT Y, float *Value)
{
    const BOOL OutX = X < 0 || X >= Size, OutY = Y < 0 || Y >= Size;

    if (OutX && OutY)
        return FALSE;
    if (OutX || OutY)
    {
        /* The point of the shared edge next to the texel, in units of half a texel from the middle. */
        const INT Along[3] = { min(max(2 * X + 1 - Size, -Size), Size), min(max(2 * Y + 1 - Size, -Size), Size), Size };
        const UINT Axis = Faces[Face].Axis[OutX ? 0 : 1];
        INT Point[3];

        for (UINT Part = 0; Part < 3; Part++)
            Point[Faces[Face].Axis[Part]] = Along[Part] * Faces[Face].Sign[Part];
        Face = Axis * 2 + (Point[Axis] < 0);
        X = min((Point[Faces[Face].Axis[0]] * Faces[Face].Sign[0] + Size) / 2, Size - 1);
        Y = min((Point[Faces[Face].Axis[1]] * Faces[Face].Sign[1] + Size) / 2, Size - 1);
    }
    for (UINT Channel = 0; Channel < 4; Channel++)
        Value[Channel] = Texel(Cube * 6 + Face, Mip, X, Y, Channel);
    return TRUE;
}

static BOOL Compare(UINT Function, float Reference, float Value)
{
    return (Function & 1 && Reference < Value) || (Function & 2 && Reference == Value) || (Function & 4 && Reference > Value);
}

static void SampleFace(UINT Function, UINT Cube, UINT Face, UINT Mip, INT Size, BOOL Linear, const float *At, const float *Reference, float *Value)
{
    const float Scaled[2] = { At[0] * Size - (Linear ? 0.5f : 0), At[1] * Size - (Linear ? 0.5f : 0) };
    const INT First[2] = { (INT)floorf(Scaled[0]), (INT)floorf(Scaled[1]) };
    const float Part[2] = { Linear ? Scaled[0] - First[0] : 0, Linear ? Scaled[1] - First[1] : 0 };
    float Missing = 0;

    memset(Value, 0, sizeof(VALUE));
    for (UINT Pass = 0; Pass < 2; Pass++)
    {
        for (UINT Corner = 0; Corner < 4; Corner++)
        {
            const float Weight = Pass ? Missing / 3 : (Corner & 1 ? Part[0] : 1 - Part[0]) * (Corner & 2 ? Part[1] : 1 - Part[1]);
            VALUE One;

            if (Weight == 0)
                continue;
            if (!Fetch(Cube, Face, Mip, Size, First[0] + (Corner & 1), First[1] + (Corner >> 1), One))
            {
                if (!Pass)
                    Missing = Weight;
                continue;
            }
            for (UINT Channel = 0; Channel < 4; Channel++)
                Value[Channel] += (Reference ? (float)Compare(Function, *Reference, One[0]) : One[Channel]) * Weight;
        }
    }
}

static void Project(const float *Direction, UINT *Face, float *At)
{
    UINT Axis = fabsf(Direction[2]) >= fabsf(Direction[1]) && fabsf(Direction[2]) >= fabsf(Direction[0]) ? 2 : fabsf(Direction[1]) >= fabsf(Direction[0]) ? 1 : 0;

    *Face = Axis * 2 + (Direction[Axis] < 0);
    for (UINT Part = 0; Part < 2; Part++)
        At[Part] = Direction[Faces[*Face].Axis[Part]] * Faces[*Face].Sign[Part] / fabsf(Direction[Axis]) * 0.5f + 0.5f;
}

/* Returns FALSE for a gather at a corner, which has three texels only. */
/* Set when the test runs on the software adapter of Windows. */
static BOOL MinifiesAtZero;

static BOOL Model(UINT Filter, UINT Function, UINT Size, UINT Mips, const QUERY *Query, UINT Op, float *Value)
{
    static const INT Corners[4][2] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } };
    const float *Reference = Op == OP_COMPARE || Op == OP_COMPARE_GATHER ? &Query->Reference : NULL;
    const float Nearest = floorf(Query->Cube + 0.5f), Even = Nearest - Query->Cube == 0.5f && (INT)Nearest % 2 ? Nearest - 1 : Nearest;
    const UINT Cube = Op == OP_ARRAY ? (UINT)min(max(Even, 0.0f), CUBES - 1.0f) : 0;
    UINT Face;
    float At[2], Lod = Op == OP_COMPARE ? 0 : Query->Lod, Level;
    BOOL Linear;

    Project(Query->Direction, &Face, At);
    if (Op == OP_GATHER || Op == OP_COMPARE_GATHER)
    {
        const INT First[2] = { (INT)floorf(At[0] * Size - 0.5f), (INT)floorf(At[1] * Size - 0.5f) };

        for (UINT Corner = 0; Corner < 4; Corner++)
        {
            VALUE One;

            if (!Fetch(0, Face, 0, Size, First[0] + Corners[Corner][0], First[1] + Corners[Corner][1], One))
                return FALSE;
            Value[Corner] = Reference ? (float)Compare(Function, *Reference, One[0]) : One[0];
        }
        return TRUE;
    }
    if (Op == OP_GRADIENT)
        Lod = log2f(Query->Dx[Faces[Face].Axis[0]] / fabsf(Query->Direction[Faces[Face].Axis[2]]) / 2 * Size);
    Linear = (!MinifiesAtZero ? Lod <= 0 : Lod < 0) ? Filter >> 2 & 1 : Filter >> 4 & 1;
    Level = min(max(Lod, 0.0f), Mips - 1.0f);
    if (Filter & 1)
    {
        const UINT Mip = (UINT)Level;
        VALUE Next;

        SampleFace(Function, Cube, Face, Mip, MipSize(Size, Mip), Linear, At, Reference, Value);
        if (Level == Mip)
            return TRUE;
        SampleFace(Function, Cube, Face, Mip + 1, MipSize(Size, Mip + 1), Linear, At, Reference, Next);
        for (UINT Channel = 0; Channel < 4; Channel++)
            Value[Channel] += (Next[Channel] - Value[Channel]) * (Level - Mip);
        return TRUE;
    }
    SampleFace(Function, Cube, Face, (UINT)(Level + 0.5f), MipSize(Size, (UINT)(Level + 0.5f)), Linear, At, Reference, Value);
    return TRUE;
}

static ID3D11ShaderResourceView *CreateCube(ID3D11Device *Device, UINT Size, UINT Mips, UINT Cubes, UINT Channels)
{
    static float Data[CUBES * 6 * 3][MAX_SIZE * MAX_SIZE * 4];
    const DXGI_FORMAT Format = Channels == 4 ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32_FLOAT;
    const D3D11_TEXTURE2D_DESC Desc = { Size, Size, Mips, Cubes * 6, Format, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_TEXTURECUBE };
    D3D11_SUBRESOURCE_DATA Parts[ARRAYSIZE(Data)];
    D3D11_SHADER_RESOURCE_VIEW_DESC View = { Format };
    ID3D11ShaderResourceView *Result = NULL;
    ID3D11Texture2D *Texture = NULL;
    HRESULT hr;

    for (UINT Slice = 0; Slice < Cubes * 6; Slice++)
    {
        for (UINT Mip = 0; Mip < Mips; Mip++)
        {
            const UINT Part = Slice * Mips + Mip, Side = MipSize(Size, Mip);

            for (UINT Index = 0; Index < Side * Side * Channels; Index++)
                Data[Part][Index] = Texel(Slice, Mip, Index / Channels % Side, Index / Channels / Side, Index % Channels);
            Parts[Part] = { Data[Part], Side * Channels * (UINT)sizeof(float) };
        }
    }
    hr = Device->CreateTexture2D(&Desc, Parts, &Texture);
    ok(hr == S_OK, "%u cubes of %u: %#lx\n", Cubes, Size, hr);
    if (FAILED(hr))
        return NULL;
    View.ViewDimension = Cubes > 1 ? D3D11_SRV_DIMENSION_TEXTURECUBEARRAY : D3D11_SRV_DIMENSION_TEXTURECUBE;
    View.TextureCubeArray = { 0, Mips, 0, Cubes > 1 ? Cubes : 0 };
    hr = Device->CreateShaderResourceView(Texture, &View, &Result);
    ok(hr == S_OK, "view of %u cubes of %u: %#lx\n", Cubes, Size, hr);
    Texture->Release();
    return Result;
}

static BOOL Init(CUBE_TEST *Test, const QUERY *Queries)
{
    const D3D11_SUBRESOURCE_DATA Data = { Queries };
    D3D11_BUFFER_DESC Desc = { QUERIES * sizeof(QUERY), D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(QUERY) };
    ID3D11Buffer *Buffer = NULL;
    ID3DBlob *Code = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    hr = D3DCompile(Shader, sizeof(Shader) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Test->Shader);
    ok(hr == S_OK, "compute shader: %#lx\n", hr);
    Code->Release();
    hr = Test->Device->CreateBuffer(&Desc, &Data, &Buffer);
    ok(hr == S_OK, "queries: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateShaderResourceView(Buffer, NULL, &Test->Queries);
    ok(hr == S_OK, "view of the queries: %#lx\n", hr);
    Buffer->Release();
    Desc = { QUERIES * OP_COUNT * sizeof(VALUE), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(VALUE) };
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Output);
    ok(hr == S_OK, "output: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateUnorderedAccessView(Test->Output, NULL, &Test->View);
    ok(hr == S_OK, "view of the output: %#lx\n", hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    for (UINT Odd = 0; Odd < 2; Odd++)
        for (UINT Texture = 0; Texture < 3; Texture++)
            Test->Views[Odd][Texture] = CreateCube(Test->Device, 4 + Odd, 3, Texture == 1 ? CUBES : 1, Texture == 2 ? 1 : 4);
    return Test->Shader && Test->Queries && Test->View && Test->Readback && Test->Views[0][0] && Test->Views[0][1] && Test->Views[0][2] && Test->Views[1][0] && Test->Views[1][1] &&
           Test->Views[1][2];
}

static void CheckValues(UINT Filter, UINT Function, BOOL Odd, const QUERY *Queries, const VALUE *Values)
{
    for (UINT Op = 0; Op < OP_COUNT; Op++)
    {
        const float Tolerance = Op == OP_GRADIENT ? 0.5f : 1e-3f;
        VALUE Expected = {}, Wanted;
        UINT Wrong = 0, Bad = 0;

        for (UINT Index = 0; Index < QUERIES; Index++)
        {
            const float *Value = Values[Index * OP_COUNT + Op];
            BOOL Same = TRUE;

            if (!Model(Filter, Function, 4 + Odd, 3, &Queries[Index], Op, Wanted))
                continue;
            for (UINT Channel = 0; Channel < (Op == OP_COMPARE ? 1u : 4u); Channel++)
                Same &= fabsf(Value[Channel] - Wanted[Channel]) < Tolerance;
            if (Same || Wrong++)
                continue;
            Bad = Index;
            memcpy(Expected, Wanted, sizeof(Expected));
        }
        ok(!Wrong, "filter %#x, function %u, odd %u, op %u: %u wrong, %u at %g %g %g lod %g cube %g dx %g %g %g ref %g: %g %g %g %g, expected %g %g %g %g\n", Filter, Function, Odd, Op, Wrong, Bad,
           Queries[Bad].Direction[0], Queries[Bad].Direction[1], Queries[Bad].Direction[2], Queries[Bad].Lod, Queries[Bad].Cube, Queries[Bad].Dx[0], Queries[Bad].Dx[1], Queries[Bad].Dx[2],
           Queries[Bad].Reference, Values[Bad * OP_COUNT + Op][0], Values[Bad * OP_COUNT + Op][1], Values[Bad * OP_COUNT + Op][2], Values[Bad * OP_COUNT + Op][3], Expected[0], Expected[1],
           Expected[2], Expected[3]);
    }
}

static void Check(CUBE_TEST *Test, UINT Number, const QUERY *Queries)
{
    /* Cubes ignore the address mode. */
    const D3D11_TEXTURE_ADDRESS_MODE Address = (D3D11_TEXTURE_ADDRESS_MODE)(1 + Number % 5);
    const UINT Filter = (Number & 1) | (Number & 2) << 1 | (Number & 4) << 2, Function = 1 + Number % 8;
    const BOOL Odd = Number >> 3 & 1;
    ID3D11DeviceContext *Context = Test->Context;
    D3D11_SAMPLER_DESC Desc = { (D3D11_FILTER)Filter, Address, Address, Address, 0, 1, D3D11_COMPARISON_NEVER, { 99, 99, 99, 99 }, -100, 100 };
    ID3D11SamplerState *Samplers[2] = {};
    D3D11_MAPPED_SUBRESOURCE Map;
    HRESULT hr;

    hr = Test->Device->CreateSamplerState(&Desc, &Samplers[0]);
    ok(hr == S_OK, "sampler %u: %#lx\n", Number, hr);
    Desc.Filter = (D3D11_FILTER)(Filter | 0x80);
    Desc.ComparisonFunc = (D3D11_COMPARISON_FUNC)Function;
    hr = Test->Device->CreateSamplerState(&Desc, &Samplers[1]);
    ok(hr == S_OK, "comparison sampler %u: %#lx\n", Number, hr);
    Context->CSSetShader(Test->Shader, NULL, 0);
    Context->CSSetShaderResources(0, 1, &Test->Queries);
    Context->CSSetShaderResources(1, 3, Test->Views[Odd]);
    Context->CSSetSamplers(0, 2, Samplers);
    Context->CSSetUnorderedAccessViews(0, 1, &Test->View, NULL);
    Context->Dispatch(QUERIES, 1, 1);
    Context->CopyResource(Test->Readback, Test->Output);
    hr = Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "sampler %u: map %#lx\n", Number, hr);
    if (SUCCEEDED(hr))
    {
        CheckValues(Filter, Function - 1, Odd, Queries, (const VALUE *)Map.pData);
        Context->Unmap(Test->Readback, 0);
    }
    for (UINT Index = 0; Index < 2; Index++)
        if (Samplers[Index])
            Samplers[Index]->Release();
}

START_TEST(cube_sampling)
{
    static QUERY Queries[QUERIES];
    CUBE_TEST Test = {};

    FillQueries(Queries);
    if (Init(&Test, Queries))
    {
        MinifiesAtZero = !is_reactos() && IsSoftwareDevice(Test.Device);
        for (UINT Number = 0; Number < 16; Number++)
            Check(&Test, Number, Queries);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < 6; Index++)
        if (Test.Views[Index / 3][Index % 3])
            Test.Views[Index / 3][Index % 3]->Release();
    if (Test.View)
        Test.View->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Queries)
        Test.Queries->Release();
    if (Test.Shader)
        Test.Shader->Release();
    if (Test.Context)
        Test.Context->Release();
    if (Test.Device)
        Test.Device->Release();
}
