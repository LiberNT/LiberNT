/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for pixel shaders that run once for each sample
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdio.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define SIZE 16
#define MAX_SAMPLES 8
#define NO_INDEX 99.0f

struct VALUE
{
    float Attribute[2], Position[2];
    float Index, Coverage, One, Depth;
};

struct SHADER_CASE
{
    const char *Name;
    const char *Defines[4];
    const char *Profile;
    BOOL Attribute, Position, Index, Coverage, Discard, Depth;
};

static const SHADER_CASE Cases[] =
{
    { "no sample input", { "PLAIN" }, "ps_5_0", FALSE, FALSE, FALSE, FALSE, FALSE, FALSE },
    { "no sample input 4.1", { "PLAIN" }, "ps_4_1", FALSE, FALSE, FALSE, FALSE, FALSE, FALSE },
    { "index", { "INDEX" }, "ps_5_0", FALSE, FALSE, TRUE, FALSE, FALSE, FALSE },
    { "index 4.1", { "INDEX" }, "ps_4_1", FALSE, FALSE, TRUE, FALSE, FALSE, FALSE },
    { "sample attribute", { "ATTRIBUTE" }, "ps_5_0", TRUE, FALSE, FALSE, FALSE, FALSE, FALSE },
    { "sample attribute 4.1", { "ATTRIBUTE" }, "ps_4_1", TRUE, FALSE, FALSE, FALSE, FALSE, FALSE },
    { "sample position", { "POSITION_AT_SAMPLE" }, "ps_5_0", FALSE, TRUE, FALSE, FALSE, FALSE, FALSE },
    { "sample attribute and index", { "ATTRIBUTE", "INDEX" }, "ps_5_0", TRUE, FALSE, TRUE, FALSE, FALSE, FALSE },
    { "coverage", { "COVERAGE" }, "ps_5_0", FALSE, FALSE, FALSE, TRUE, FALSE, FALSE },
    { "coverage and index", { "COVERAGE", "INDEX" }, "ps_5_0", FALSE, FALSE, TRUE, TRUE, FALSE, FALSE },
    { "discarded sample", { "INDEX", "DROP_ONE" }, "ps_5_0", FALSE, FALSE, TRUE, FALSE, TRUE, FALSE },
    { "depth of a sample", { "INDEX", "WRITE_DEPTH" }, "ps_5_0", FALSE, FALSE, TRUE, FALSE, FALSE, TRUE },
};

static const char Source[] =
    "#ifndef INDEX\n"
    "#define at_index\n"
    "#else\n"
    "#define at_index , uint s : SV_SampleIndex\n"
    "#endif\n"
    "#ifdef COVERAGE\n"
    "#define at_coverage , uint m : SV_Coverage\n"
    "#else\n"
    "#define at_coverage\n"
    "#endif\n"
    "#ifdef ATTRIBUTE\n"
    "#define how sample\n"
    "#else\n"
    "#define how linear\n"
    "#endif\n"
    "#ifdef POSITION_AT_SAMPLE\n"
    "#define where linear noperspective sample\n"
    "#else\n"
    "#define where\n"
    "#endif\n"
    "#ifdef WRITE_DEPTH\n"
    "#define to_depth , out float d : SV_Depth\n"
    "#else\n"
    "#define to_depth\n"
    "#endif\n"
    "void vs(uint i : SV_VertexID, out float4 p : SV_Position, out float2 t : T)\n"
    "{ float2 c = float2(i & 1, i >> 1); p = float4(c.x * 2 - 1, 1 - c.y * 2, 0.5, 1); t = c * 16; }\n"
    "void ps(where float4 p : SV_Position, how float2 t : T at_coverage at_index, out float4 a : SV_Target0, out float4 b : SV_Target1 to_depth)\n"
    "{\n"
    "    a = float4(t, p.xy);\n"
    "    b = float4(99, 0, 1, 0);\n"
    "#ifdef INDEX\n"
    "    b.x = s;\n"
    "#endif\n"
    "#ifdef COVERAGE\n"
    "    b.y = m;\n"
    "#endif\n"
    "#ifdef WRITE_DEPTH\n"
    "    d = (s + 1) / 16.0;\n"
    "#endif\n"
    "#ifdef DROP_ONE\n"
    "    if (s == 2) discard;\n"
    "#endif\n"
    "}\n"
    "#ifdef MANY\n"
    "Texture2DMS<float4> A : register(t0);\n"
    "Texture2DMS<float4> B : register(t1);\n"
    "Texture2DMS<float> D : register(t2);\n"
    "#define get(x) x.Load(i.xy, s)\n"
    "#else\n"
    "Texture2D<float4> A : register(t0);\n"
    "Texture2D<float4> B : register(t1);\n"
    "Texture2D<float> D : register(t2);\n"
    "#define get(x) x.Load(uint3(i.xy, 0))\n"
    "#endif\n"
    "RWByteAddressBuffer Out : register(u0);\n"
    "cbuffer C : register(b0) { uint Samples; };\n"
    "[numthreads(8, 8, 1)] void cs(uint3 i : SV_DispatchThreadID)\n"
    "{\n"
    "    for (uint s = 0; s < Samples; s++)\n"
    "    {\n"
    "        uint at = ((i.y * 16 + i.x) * Samples + s) * 32;\n"
    "        Out.Store4(at, asuint(get(A)));\n"
    "        Out.Store4(at + 16, asuint(float4(get(B).xyz, get(D).x)));\n"
    "    }\n"
    "}\n";

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static ID3D11VertexShader *Vertex;
static ID3D11ComputeShader *Reader[2];
static ID3D11DepthStencilState *Always;
static ID3D11Buffer *Constants;
static VALUE Values[SIZE * SIZE * MAX_SAMPLES];

static ID3DBlob *Compile(const char *Entry, const char *Profile, const char *const *Defines, UINT Count)
{
    D3D_SHADER_MACRO Macros[5] = {};
    ID3DBlob *Code = NULL, *Errors = NULL;
    HRESULT Hr;

    for (UINT Index = 0; Index < Count && Defines[Index]; Index++)
        Macros[Index] = { Defines[Index], "1" };
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, Entry, Profile, 0, 0, &Code, &Errors);
    ok(Hr == S_OK, "%s: %#lx %s\n", Entry, Hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
    DROP(Errors);
    return Code;
}

static BOOL Start(void)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static const char *const Many[] = { "MANY" };
    const D3D11_BUFFER_DESC ConstantDesc = { 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    const D3D11_DEPTH_STENCIL_DESC DepthDesc = { TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_ALWAYS };
    ID3DBlob *Code;
    HRESULT Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);

    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return FALSE;
    Code = Compile("vs", "vs_5_0", NULL, 0);
    if (Code)
    {
        Hr = Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Vertex);
        ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
    }
    DROP(Code);
    for (UINT Index = 0; Index < 2; Index++)
    {
        Code = Compile("cs", "cs_5_0", Many, Index);
        if (Code)
        {
            Hr = Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Reader[Index]);
            ok(Hr == S_OK, "compute shader: %#lx\n", Hr);
        }
        DROP(Code);
    }
    Hr = Device->CreateDepthStencilState(&DepthDesc, &Always);
    ok(Hr == S_OK, "depth state: %#lx\n", Hr);
    Hr = Device->CreateBuffer(&ConstantDesc, NULL, &Constants);
    ok(Hr == S_OK, "constants: %#lx\n", Hr);
    return Vertex && Reader[0] && Reader[1] && Always && Constants;
}

static BOOL Draw(ID3D11PixelShader *Pixel, UINT Samples)
{
    const UINT Bytes = SIZE * SIZE * Samples * sizeof(VALUE), Counts[4] = { Samples };
    const D3D11_VIEWPORT Viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const FLOAT Black[4] = {};
    const D3D11_DEPTH_STENCIL_VIEW_DESC DepthDesc = { DXGI_FORMAT_D32_FLOAT, Samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D };
    D3D11_BUFFER_DESC BufferDesc = { Bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_UNORDERED_ACCESS_VIEW_DESC OutputDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER };
    ID3D11Texture2D *Textures[3] = {};
    ID3D11ShaderResourceView *Views[3] = {}, *NoViews[3] = {};
    ID3D11RenderTargetView *Targets[2] = {};
    ID3D11DepthStencilView *Depth = NULL;
    ID3D11UnorderedAccessView *Output = NULL, *NoOutput = NULL;
    ID3D11Buffer *Buffer = NULL, *Staging = NULL;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    BOOL Done = FALSE;
    HRESULT Hr;

    for (UINT Index = 0; Index < 3; Index++)
    {
        const D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, Index == 2 ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_R32G32B32A32_FLOAT, { Samples, 0 },
                                            D3D11_USAGE_DEFAULT, (UINT)(D3D11_BIND_SHADER_RESOURCE | (Index == 2 ? D3D11_BIND_DEPTH_STENCIL : D3D11_BIND_RENDER_TARGET)) };
        D3D11_SHADER_RESOURCE_VIEW_DESC ViewDesc = { Index == 2 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                     Samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D };

        if (Samples == 1)
            ViewDesc.Texture2D.MipLevels = 1;
        Hr = Device->CreateTexture2D(&Desc, NULL, &Textures[Index]);
        ok(Hr == S_OK, "texture %u: %#lx\n", Index, Hr);
        if (FAILED(Hr))
            continue;
        Hr = Device->CreateShaderResourceView(Textures[Index], &ViewDesc, &Views[Index]);
        ok(Hr == S_OK, "view %u: %#lx\n", Index, Hr);
        if (Index == 2)
            Hr = Device->CreateDepthStencilView(Textures[Index], &DepthDesc, &Depth);
        else
            Hr = Device->CreateRenderTargetView(Textures[Index], NULL, &Targets[Index]);
        ok(Hr == S_OK, "target %u: %#lx\n", Index, Hr);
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
    if (Targets[0] && Targets[1] && Depth && Views[0] && Views[1] && Views[2] && Output && Staging)
    {
        Context->ClearRenderTargetView(Targets[0], Black);
        Context->ClearRenderTargetView(Targets[1], Black);
        Context->ClearDepthStencilView(Depth, D3D11_CLEAR_DEPTH, 1, 0);
        Context->OMSetRenderTargets(2, Targets, Depth);
        Context->OMSetDepthStencilState(Always, 0);
        Context->RSSetViewports(1, &Viewport);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        Context->VSSetShader(Vertex, NULL, 0);
        Context->PSSetShader(Pixel, NULL, 0);
        Context->Draw(4, 0);
        Context->OMSetRenderTargets(0, NULL, NULL);
        Context->UpdateSubresource(Constants, 0, NULL, Counts, 0, 0);
        Context->CSSetShader(Reader[Samples > 1], NULL, 0);
        Context->CSSetConstantBuffers(0, 1, &Constants);
        Context->CSSetShaderResources(0, 3, Views);
        Context->CSSetUnorderedAccessViews(0, 1, &Output, NULL);
        Context->Dispatch(SIZE / 8, SIZE / 8, 1);
        Context->CSSetShaderResources(0, 3, NoViews);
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
    for (UINT Index = 0; Index < 3; Index++)
    {
        DROP(Views[Index]);
        DROP(Textures[Index]);
    }
    DROP(Targets[0]);
    DROP(Targets[1]);
    DROP(Depth);
    DROP(Output);
    DROP(Staging);
    DROP(Buffer);
    return Done;
}

/* The input coverage is that of the primitive at either rate. Two triangles share the pixels on the diagonal. */
static void Check(const SHADER_CASE &Case, UINT Samples)
{
    static const int Four[4][2] = { { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 } };
    static const int Eight[8][2] = { { 1, -3 }, { -1, 3 }, { 5, 1 }, { -3, -5 }, { -5, 5 }, { -7, -1 }, { 3, 7 }, { 7, -7 } };
    const int (*Pattern)[2] = Samples == 4 ? Four : Eight;
    UINT Wrong = 0;

    for (UINT Pixel = 0; Pixel < SIZE * SIZE; Pixel++)
        for (UINT Sample = 0; Sample < Samples; Sample++)
        {
            const VALUE &Value = Values[Pixel * Samples + Sample];
            const float Centre[2] = { Pixel % SIZE + 0.5f, Pixel / SIZE + 0.5f };
            const float At[2] = { Centre[0] + (Samples > 1 ? Pattern[Sample][0] / 16.0f : 0), Centre[1] + (Samples > 1 ? Pattern[Sample][1] / 16.0f : 0) };
            const float *Attribute = Case.Attribute ? At : Centre, *Position = Case.Position ? At : Centre;
            const UINT Coverage = Case.Coverage ? (1u << Samples) - 1 : 0;
            const BOOL Split = Pixel % SIZE + Pixel / SIZE == SIZE - 1;
            const BOOL Gone = Case.Discard && Sample == 2;
            BOOL Good;

            if (Gone)
                Good = !Value.One && Value.Depth == 1;
            else
                Good = Value.One == 1 && fabs(Value.Attribute[0] - Attribute[0]) < 0.004 && fabs(Value.Attribute[1] - Attribute[1]) < 0.004 &&
                       Value.Position[0] == Position[0] && Value.Position[1] == Position[1] && Value.Index == (Case.Index ? (float)Sample : NO_INDEX) &&
                       (Value.Coverage == (float)Coverage || (Case.Coverage && Split)) && Value.Depth == (Case.Depth ? (Sample + 1) / 16.0f : 0.5f);
            if (!Good && ++Wrong <= 3)
                trace("%s, %u samples: pixel %u,%u sample %u: attribute %.4f,%.4f, position %.4f,%.4f, index %.0f, coverage %.0f, written %.0f, depth %.4f\n",
                      Case.Name, Samples, Pixel % SIZE, Pixel / SIZE, Sample, Value.Attribute[0], Value.Attribute[1], Value.Position[0], Value.Position[1],
                      Value.Index, Value.Coverage, Value.One, Value.Depth);
        }
    ok(!Wrong, "%s, %u samples: %u samples are wrong\n", Case.Name, Samples, Wrong);
}

START_TEST(sample_rate)
{
    static const UINT Counts[] = { 1, 4, 8 };

    if (!Start())
        return;
    for (const SHADER_CASE &Case : Cases)
    {
        ID3DBlob *Code = Compile("ps", Case.Profile, Case.Defines, ARRAYSIZE(Case.Defines));
        ID3D11PixelShader *Pixel = NULL;
        HRESULT Hr = Code ? Device->CreatePixelShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Pixel) : E_FAIL;

        ok(Hr == S_OK, "%s: pixel shader %#lx\n", Case.Name, Hr);
        for (UINT Samples : Counts)
        {
            UINT Levels = 1;

            if (Samples > 1 && (FAILED(Device->CheckMultisampleQualityLevels(DXGI_FORMAT_R32G32B32A32_FLOAT, Samples, &Levels)) || !Levels))
                continue;
            if (Pixel && Draw(Pixel, Samples))
                Check(Case, Samples);
        }
        DROP(Pixel);
        DROP(Code);
    }
    DROP(Constants);
    DROP(Always);
    DROP(Reader[0]);
    DROP(Reader[1]);
    DROP(Vertex);
    DROP(Context);
    DROP(Device);
}
