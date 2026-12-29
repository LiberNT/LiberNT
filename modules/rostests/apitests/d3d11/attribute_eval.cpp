/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for inputs a pixel shader evaluates at an offset, at a sample and at the centroid
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdio.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wine/test.h>
#include "attribute_eval.h"

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define SIZE 16
#define TARGETS 4
#define MAX_SAMPLES 8

static const char ReaderSource[] =
    "#ifdef MANY\n"
    "Texture2DMS<float4> T[4] : register(t0);\n"
    "#define get(i) T[i].Load(at.xy, s)\n"
    "#else\n"
    "Texture2D<float4> T[4] : register(t0);\n"
    "#define get(i) T[i].Load(uint3(at.xy, 0))\n"
    "#endif\n"
    "RWByteAddressBuffer Out : register(u0);\n"
    "cbuffer C : register(b0) { uint Samples; };\n"
    "[numthreads(8, 8, 1)] void cs(uint3 at : SV_DispatchThreadID)\n"
    "{\n"
    "    for (uint s = 0; s < Samples; s++)\n"
    "    {\n"
    "        uint to = ((at.y * 16 + at.x) * Samples + s) * 64;\n"
    "        Out.Store4(to, asuint(get(0)));\n"
    "        Out.Store4(to + 16, asuint(get(1)));\n"
    "        Out.Store4(to + 32, asuint(get(2)));\n"
    "        Out.Store4(to + 48, asuint(get(3)));\n"
    "    }\n"
    "}\n";

static const char *const Names[TARGETS][4] =
{
    { "constant offset, second component", "constant offset, third component", "constant offset, no perspective", "constant offset, packed input" },
    { "computed offset w", "computed offset z", "computed offset y", "computed offset x" },
    { "computed sample z", "computed sample w", "computed sample x", "computed sample y" },
    { "first sample", "centroid", "centroid, no perspective", "plain input" },
};

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static ID3D11VertexShader *Vertices[2];
static ID3D11PixelShader *Pixels[2], *Info;
static ID3D11ComputeShader *Readers[2];
static ID3D11Buffer *Constants;
static float Values[SIZE * SIZE * MAX_SAMPLES][TARGETS][4];

static BOOL Start(void)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    static const D3D_SHADER_MACRO Many[] = { { "MANY", "1" }, {} };
    const D3D11_BUFFER_DESC ConstantDesc = { 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    HRESULT Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, Levels, 2, D3D11_SDK_VERSION, &Device, NULL, &Context);

    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return FALSE;
    Hr = Device->CreateVertexShader(AttributeVertex, sizeof(AttributeVertex), NULL, &Vertices[0]);
    ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
    Hr = Device->CreateVertexShader(AttributeSampleVertex, sizeof(AttributeSampleVertex), NULL, &Vertices[1]);
    ok(Hr == S_OK, "vertex shader for samples: %#lx\n", Hr);
    Hr = Device->CreatePixelShader(AttributePixel, sizeof(AttributePixel), NULL, &Pixels[0]);
    ok(Hr == S_OK, "pixel shader: %#lx\n", Hr);
    Hr = Device->CreatePixelShader(AttributeSample, sizeof(AttributeSample), NULL, &Pixels[1]);
    ok(Hr == S_OK, "sample shader: %#lx\n", Hr);
    Hr = Device->CreatePixelShader(SampleInfo, sizeof(SampleInfo), NULL, &Info);
    ok(Hr == S_OK, "information shader: %#lx\n", Hr);
    for (UINT Index = 0; Index < 2; Index++)
    {
        ID3DBlob *Code = NULL, *Errors = NULL;

        Hr = D3DCompile(ReaderSource, sizeof(ReaderSource) - 1, NULL, Index ? Many : NULL, NULL, "cs", "cs_5_0", 0, 0, &Code, &Errors);
        ok(Hr == S_OK, "reader %u: %#lx %s\n", Index, Hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
        if (Code)
        {
            Hr = Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Readers[Index]);
            ok(Hr == S_OK, "compute shader: %#lx\n", Hr);
        }
        DROP(Errors);
        DROP(Code);
    }
    Hr = Device->CreateBuffer(&ConstantDesc, NULL, &Constants);
    ok(Hr == S_OK, "constants: %#lx\n", Hr);
    return Vertices[0] && Vertices[1] && Pixels[0] && Pixels[1] && Info && Readers[0] && Readers[1] && Constants;
}

static BOOL Draw(ID3D11VertexShader *Vertex, ID3D11PixelShader *Pixel, float Slope, UINT Samples)
{
    const UINT Bytes = SIZE * SIZE * Samples * sizeof(Values[0]), Counts[4] = { Samples };
    const FLOAT Slopes[4] = { Slope }, Black[4] = {};
    const D3D11_VIEWPORT Viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { Samples, 0 }, D3D11_USAGE_DEFAULT,
                                        D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET };
    D3D11_BUFFER_DESC BufferDesc = { Bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_UNORDERED_ACCESS_VIEW_DESC OutputDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER };
    ID3D11Texture2D *Textures[TARGETS] = {};
    ID3D11ShaderResourceView *Views[TARGETS] = {}, *NoViews[TARGETS] = {};
    ID3D11RenderTargetView *Targets[TARGETS] = {};
    ID3D11UnorderedAccessView *Output = NULL, *NoOutput = NULL;
    ID3D11Buffer *Buffer = NULL, *Staging = NULL;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    BOOL Ready = TRUE, Done = FALSE;
    HRESULT Hr;

    for (UINT Index = 0; Index < TARGETS; Index++)
    {
        Hr = Device->CreateTexture2D(&Desc, NULL, &Textures[Index]);
        ok(Hr == S_OK, "texture %u: %#lx\n", Index, Hr);
        if (SUCCEEDED(Hr))
        {
            Hr = Device->CreateShaderResourceView(Textures[Index], NULL, &Views[Index]);
            ok(Hr == S_OK, "view %u: %#lx\n", Index, Hr);
            Hr = Device->CreateRenderTargetView(Textures[Index], NULL, &Targets[Index]);
            ok(Hr == S_OK, "target %u: %#lx\n", Index, Hr);
        }
        Ready = Ready && Views[Index] && Targets[Index];
    }
    OutputDesc.Buffer.NumElements = Bytes / 4;
    OutputDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    Hr = Device->CreateBuffer(&BufferDesc, NULL, &Buffer);
    ok(Hr == S_OK, "buffer: %#lx\n", Hr);
    if (Buffer)
    {
        Hr = Device->CreateUnorderedAccessView(Buffer, &OutputDesc, &Output);
        ok(Hr == S_OK, "unordered view: %#lx\n", Hr);
    }
    BufferDesc = { Bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    Hr = Device->CreateBuffer(&BufferDesc, NULL, &Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Ready && Output && Staging)
    {
        for (UINT Index = 0; Index < TARGETS; Index++)
            Context->ClearRenderTargetView(Targets[Index], Black);
        Context->OMSetRenderTargets(TARGETS, Targets, NULL);
        Context->RSSetViewports(1, &Viewport);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        Context->UpdateSubresource(Constants, 0, NULL, Slopes, 0, 0);
        Context->VSSetShader(Vertex, NULL, 0);
        Context->VSSetConstantBuffers(0, 1, &Constants);
        Context->PSSetShader(Pixel, NULL, 0);
        Context->Draw(4, 0);
        Context->OMSetRenderTargets(0, NULL, NULL);
        Context->UpdateSubresource(Constants, 0, NULL, Counts, 0, 0);
        Context->CSSetShader(Readers[Samples > 1], NULL, 0);
        Context->CSSetConstantBuffers(0, 1, &Constants);
        Context->CSSetShaderResources(0, TARGETS, Views);
        Context->CSSetUnorderedAccessViews(0, 1, &Output, NULL);
        Context->Dispatch(SIZE / 8, SIZE / 8, 1);
        Context->CSSetShaderResources(0, TARGETS, NoViews);
        Context->CSSetUnorderedAccessViews(0, 1, &NoOutput, NULL);
        Context->CopyResource(Staging, Buffer);
        Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "map: %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            memcpy(Values, Map.pData, Bytes);
            Context->Unmap(Staging, 0);
            Done = TRUE;
        }
    }
    for (UINT Index = 0; Index < TARGETS; Index++)
    {
        DROP(Views[Index]);
        DROP(Targets[Index]);
        DROP(Textures[Index]);
    }
    DROP(Output);
    DROP(Staging);
    DROP(Buffer);
    return Done;
}

static const int (*Positions(UINT Samples))[2]
{
    static const int One[1][2] = {}, Four[4][2] = { { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 } };
    static const int Eight[8][2] = { { 1, -3 }, { -1, 3 }, { 5, 1 }, { -3, -5 }, { -5, 5 }, { -7, -1 }, { 3, 7 }, { 7, -7 } };

    return Samples == 1 ? One : Samples == 4 ? Four : Eight;
}

/* The inputs of attribute_eval.hlsl. At the right edge w is 1 + Slope, so 1/w falls linearly from 1. */
static float Input(char Name, UINT Component, float X, float Y, float W)
{
    const float C[4] = { X, 100 + Y, 200 + X + Y, 300 + X - Y }, T[2] = { 400 + X, 500 + Y }, N[2] = { 600 + Y, 700 + X }, Q[2] = { 800 + X, 900 + Y };

    if (Name == 'n')
        return N[Component];
    return (Name == 'c' ? C : Name == 't' ? T : Q)[Component] * W;
}

static void Check(BOOL PerSample, float Slope, UINT Samples)
{
    static const struct { char Name; UINT Component; } Inputs[TARGETS][4] =
    {
        { { 'c', 1 }, { 'c', 2 }, { 'n', 1 }, { 'q', 0 } },
        { { 'c', 3 }, { 'c', 2 }, { 'c', 1 }, { 'c', 0 } },
        { { 'c', 2 }, { 'c', 3 }, { 'c', 0 }, { 'c', 1 } },
        { { 't', 1 }, { 'c', 2 }, { 'n', 0 }, { 'q', 1 } },
    };
    const int (*Pattern)[2] = Positions(Samples);
    const float Tolerance = Slope ? 0.05f : 0.01f;
    const BOOL Exact = is_reactos();

    for (UINT Index = 0; Index < TARGETS * 4; Index++)
    {
        const UINT Target = Index / 4, Component = Index % 4;
        UINT Wrong = 0;

        for (UINT Pixel = 0; Pixel < SIZE * SIZE; Pixel++)
            for (UINT Sample = 0; Sample < Samples; Sample++)
            {
                const int Column = Pixel % SIZE, Row = Pixel / SIZE;
                const int Constant[4][2] = { { 3, -5 }, { -8, 7 }, { -7, 6 }, { 7, -8 } }, Computed[2] = { Column - 8, Row - 8 }, Centre[2] = {};
                const int *At = Target == 0 ? Constant[Component] : Target == 1 ? Computed : Target == 2 ? Pattern[(Column + Row) % Samples] :
                                Component ? Centre : Pattern[0];
                const float X = Column + 0.5f, Y = Row + 0.5f, Value = Values[Pixel * Samples + Sample][Target][Component];
                const float AtX = X + At[0] / 16.0f, AtY = Y + At[1] / 16.0f;
                const float W = 1 / (1 - AtX / SIZE * Slope / (1 + Slope)), CentreW = 1 / (1 - X / SIZE * Slope / (1 + Slope));
                const char Name = Inputs[Target][Component].Name;
                const UINT Part = Inputs[Target][Component].Component;
                BOOL Good;

                /* The two triangles of the quad share the pixels on the diagonal, where the centroid is that of either part. */
                if (Target == 3 && (Component == 1 || Component == 2) && Samples > 1 && Column + Row == SIZE - 1)
                    continue;
                Good = fabsf(Value - Input(Name, Part, AtX, AtY, W)) <= Tolerance;
                /* A software adapter may take 1/w at the pixel's centre, a computed offset as unsigned and, for a computed sample, the first one's x on both axes. */
                if (!Good && !Exact)
                {
                    const float NearX = Target == 1 ? X + (At[0] & 15) / 16.0f : Target == 2 ? X + Pattern[0][0] / 16.0f : AtX;
                    const float NearY = Target == 1 ? Y + (At[1] & 15) / 16.0f : Target == 2 ? Y + Pattern[0][0] / 16.0f : AtY;

                    Good = fabsf(Value - Input(Name, Part, NearX, NearY, CentreW)) <= Tolerance;
                }
                if (!Good && ++Wrong <= 2)
                    trace("%s, slope %g, %u samples, %s: pixel %d,%d sample %u is %f, not %f\n", PerSample ? "sample rate" : "pixel rate", Slope, Samples,
                          Names[Target][Component], Column, Row, Sample, Value, Input(Name, Part, AtX, AtY, W));
            }
        ok(!Wrong, "%s, slope %g, %u samples, %s: %u samples are wrong\n", PerSample ? "sample rate" : "pixel rate", Slope, Samples,
           Names[Target][Component], Wrong);
    }
}

/* The information is that of the target or, on graphics processors, that of the forced sample count. */
static void CheckInfo(UINT Samples, UINT Forced)
{
    const UINT Count = Forced > 1 && Values[0][0][0] == (float)Forced ? Forced : Samples;
    const int (*Pattern)[2] = Positions(Count);
    UINT Wrong = 0;

    for (UINT Pixel = 0; Pixel < SIZE * SIZE; Pixel++)
        for (UINT Sample = 0; Sample < Samples; Sample++)
        {
            const int *At = Pattern[(Pixel % SIZE + Pixel / SIZE) % Count];
            const float Expected[8] = { (float)Count, Pattern[0][0] / 16.0f, Pattern[0][1] / 16.0f, 0, At[0] / 16.0f, At[1] / 16.0f, 0, 0 };
            const float *Value = Values[Pixel * Samples + Sample][0];

            /* One forced sample lies in the centre of the target's pixel, so its position is left open. */
            const BOOL Good = Samples > 1 && Forced ? Value[0] == Expected[0] : !memcmp(Value, Expected, sizeof(Expected));

            if (!Good && ++Wrong <= 2)
                trace("%u samples, forced %u: pixel %u,%u sample %u: count %g, first %g,%g, indexed %g,%g, past the end %g,%g\n", Samples, Forced,
                      Pixel % SIZE, Pixel / SIZE, Sample, Value[0], Value[1], Value[2], Value[4], Value[5], Value[6], Value[7]);
        }
    ok(!Wrong, "%u samples, forced %u: the information is wrong in %u samples\n", Samples, Forced, Wrong);
}

static void Forced(void)
{
    ID3D11Device1 *Device1 = NULL;

    if (Device->GetFeatureLevel() < D3D_FEATURE_LEVEL_11_1 || FAILED(Device->QueryInterface(__uuidof(ID3D11Device1), (void **)&Device1)))
    {
        skip("no forced sample counts\n");
        return;
    }
    for (UINT Count = 1; Count <= 8; Count = Count == 1 ? 4 : Count * 2)
    {
        const D3D11_RASTERIZER_DESC1 Desc = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE, FALSE, FALSE, FALSE, Count };
        ID3D11RasterizerState1 *State = NULL;
        HRESULT Hr = Device1->CreateRasterizerState1(&Desc, &State);

        ok(Hr == S_OK, "count %u: rasterizer state %#lx\n", Count, Hr);
        if (FAILED(Hr))
            continue;
        Context->RSSetState(State);
        if (Draw(Vertices[0], Info, 0, 1))
            CheckInfo(1, Count);
        if (Count == 1 && Draw(Vertices[0], Info, 0, 4))
            CheckInfo(4, Count);
        Context->RSSetState(NULL);
        State->Release();
    }
    Device1->Release();
}

START_TEST(attribute_eval)
{
    static const UINT Counts[] = { 1, 4, 8 };

    if (!Start())
        return;
    for (UINT Index = 0; Index < 12; Index++)
    {
        const UINT Samples = Counts[Index % 3];
        const float Slope = Index / 3 % 2 ? 1.0f : 0.0f;
        UINT Levels = 1;

        if (Samples > 1 && (FAILED(Device->CheckMultisampleQualityLevels(DXGI_FORMAT_R32G32B32A32_FLOAT, Samples, &Levels)) || !Levels))
            continue;
        if (Draw(Vertices[Index / 6], Pixels[Index / 6], Slope, Samples))
            Check(Index / 6, Slope, Samples);
        if (Index < 3 && Draw(Vertices[0], Info, 0, Samples))
            CheckInfo(Samples, 0);
    }
    Forced();
    DROP(Constants);
    DROP(Readers[0]);
    DROP(Readers[1]);
    DROP(Pixels[0]);
    DROP(Pixels[1]);
    DROP(Info);
    DROP(Vertices[0]);
    DROP(Vertices[1]);
    DROP(Context);
    DROP(Device);
}
