/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for aliased, antialiased and rectangular lines on one and several samples
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdio.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define UNIT 256
#define TILE 32
#define TILES 8
#define SIZE (TILE * TILES)
#define LINES (TILES * TILES)
#define MAX_SAMPLES 8

enum LINE_MODE
{
    Aliased,
    Quad,
    Smooth,
    QuadSmooth,
    ModeCount
};

static const char *const ModeNames[ModeCount] = { "aliased", "multisample", "antialiased", "multisample antialiased" };

struct VERTEX
{
    float X, Y, Z, T;
};

struct LINE88
{
    int X0, Y0, X1, Y1;
};

struct SAMPLE
{
    BYTE One, Coverage, Along, Alpha;
};

static const char Source[] =
    "struct V { float4 p : SV_Position; float t : T; };\n"
    "V vs(float4 p : POSITION) { V v; v.p = float4(p.xyz, 1); v.t = p.w; return v; }\n"
    "float4 ps(V v, uint c : SV_Coverage) : SV_Target { return float4(1, c / 255.0, v.t, 1); }\n"
    "RWByteAddressBuffer Out : register(u0);\n"
    "cbuffer B : register(b0) { uint Samples; uint Width; };\n"
    "#ifdef MANY\n"
    "Texture2DMS<float4> T : register(t0);\n"
    "float4 get(uint2 p, uint s) { return T.Load(p, s); }\n"
    "#else\n"
    "Texture2D<float4> T : register(t0);\n"
    "float4 get(uint2 p, uint s) { return T.Load(uint3(p, 0)); }\n"
    "#endif\n"
    "[numthreads(8, 8, 1)] void color(uint3 i : SV_DispatchThreadID)\n"
    "{\n"
    "    for (uint s = 0; s < Samples; s++)\n"
    "    {\n"
    "        uint4 v = (uint4)round(get(i.xy, s) * 255);\n"
    "        Out.Store(((i.y * Width + i.x) * Samples + s) * 4, v.x | v.y << 8 | v.z << 16 | v.w << 24);\n"
    "    }\n"
    "}\n"
    "[numthreads(8, 8, 1)] void depth(uint3 i : SV_DispatchThreadID)\n"
    "{\n"
    "    for (uint s = 0; s < Samples; s++)\n"
    "        Out.Store(((i.y * Width + i.x) * Samples + s) * 4, asuint(get(i.xy, s).x));\n"
    "}\n";

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static ID3D11VertexShader *Vertex;
static ID3D11PixelShader *Pixel;
static ID3D11InputLayout *Layout;
static ID3D11ComputeShader *Reader[2][2];
static ID3D11RasterizerState *Raster[2][ModeCount];
static ID3D11DepthStencilState *Always;
static ID3D11Buffer *Constants;
static LINE88 Lines[LINES];
static SAMPLE Single[ModeCount][SIZE * SIZE], Many[SIZE * SIZE * MAX_SAMPLES], Other[SIZE * SIZE * MAX_SAMPLES];
static float Depths[SIZE * SIZE * MAX_SAMPLES];

static BOOL Compile(const char *Entry, const char *Profile, BOOL MultiSample, ID3DBlob **Code)
{
    static const D3D_SHADER_MACRO Macros[] = { { "MANY", "1" }, { NULL, NULL } };
    ID3DBlob *Errors = NULL;
    const HRESULT Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, MultiSample ? Macros : NULL, NULL, Entry, Profile, 0, 0, Code, &Errors);

    ok(Hr == S_OK, "%s: %#lx %s\n", Entry, Hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
    DROP(Errors);
    return Hr == S_OK;
}

static BOOL Start(void)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static const D3D11_INPUT_ELEMENT_DESC Element = { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    static const char *const Readers[] = { "color", "depth" };
    const D3D11_BUFFER_DESC ConstantDesc = { 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    D3D11_DEPTH_STENCIL_DESC DepthDesc = { TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_ALWAYS };
    ID3DBlob *Code = NULL;
    HRESULT Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);

    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return FALSE;
    if (Compile("vs", "vs_5_0", FALSE, &Code))
    {
        Hr = Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Vertex);
        ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
        Hr = Device->CreateInputLayout(&Element, 1, Code->GetBufferPointer(), Code->GetBufferSize(), &Layout);
        ok(Hr == S_OK, "input layout: %#lx\n", Hr);
    }
    DROP(Code);
    if (Compile("ps", "ps_5_0", FALSE, &Code))
    {
        Hr = Device->CreatePixelShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Pixel);
        ok(Hr == S_OK, "pixel shader: %#lx\n", Hr);
    }
    DROP(Code);
    for (UINT Kind = 0; Kind < 2; Kind++)
        for (UINT MultiSample = 0; MultiSample < 2; MultiSample++)
        {
            if (Compile(Readers[Kind], "cs_5_0", MultiSample, &Code))
            {
                Hr = Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Reader[Kind][MultiSample]);
                ok(Hr == S_OK, "compute shader: %#lx\n", Hr);
            }
            DROP(Code);
        }
    for (UINT Wire = 0; Wire < 2; Wire++)
        for (UINT Mode = 0; Mode < ModeCount; Mode++)
        {
            const D3D11_RASTERIZER_DESC Desc = { Wire ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0, 0, TRUE, FALSE,
                                                 (BOOL)(Mode & 1), (BOOL)(Mode >> 1) };

            Hr = Device->CreateRasterizerState(&Desc, &Raster[Wire][Mode]);
            ok(Hr == S_OK, "rasterizer state: %#lx\n", Hr);
        }
    Hr = Device->CreateDepthStencilState(&DepthDesc, &Always);
    ok(Hr == S_OK, "depth state: %#lx\n", Hr);
    Hr = Device->CreateBuffer(&ConstantDesc, NULL, &Constants);
    ok(Hr == S_OK, "constants: %#lx\n", Hr);
    return Vertex && Layout && Pixel && Reader[0][0] && Reader[0][1] && Reader[1][0] && Reader[1][1] && Always && Constants;
}

/* Reads every sample of a texture, the samples of one pixel next to each other. */
static void ReadSamples(ID3D11Texture2D *Texture, UINT Samples, BOOL Depth, void *Values)
{
    const UINT Bytes = SIZE * SIZE * Samples * 4, Counts[4] = { Samples, SIZE };
    D3D11_BUFFER_DESC Desc = { Bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_UNORDERED_ACCESS_VIEW_DESC TargetDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER };
    D3D11_SHADER_RESOURCE_VIEW_DESC ViewDesc = { Depth ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM,
                                                 Samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D };
    ID3D11ShaderResourceView *View = NULL, *NoView = NULL;
    ID3D11UnorderedAccessView *Target = NULL, *NoTarget = NULL;
    ID3D11Buffer *Buffer = NULL, *Staging = NULL;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    HRESULT Hr;

    memset(Values, 0, Bytes);
    if (Samples == 1)
        ViewDesc.Texture2D.MipLevels = 1;
    TargetDesc.Buffer.NumElements = Bytes / 4;
    TargetDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    Hr = Device->CreateShaderResourceView(Texture, &ViewDesc, &View);
    ok(Hr == S_OK, "view: %#lx\n", Hr);
    Hr = Device->CreateBuffer(&Desc, NULL, &Buffer);
    ok(Hr == S_OK, "buffer: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateBuffer(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Buffer)
    {
        Hr = Device->CreateUnorderedAccessView(Buffer, &TargetDesc, &Target);
        ok(Hr == S_OK, "unordered view: %#lx\n", Hr);
    }
    if (View && Target && Staging)
    {
        Context->UpdateSubresource(Constants, 0, NULL, Counts, 0, 0);
        Context->CSSetShader(Reader[Depth][Samples > 1], NULL, 0);
        Context->CSSetConstantBuffers(0, 1, &Constants);
        Context->CSSetShaderResources(0, 1, &View);
        Context->CSSetUnorderedAccessViews(0, 1, &Target, NULL);
        Context->Dispatch(SIZE / 8, SIZE / 8, 1);
        Context->CSSetShaderResources(0, 1, &NoView);
        Context->CSSetUnorderedAccessViews(0, 1, &NoTarget, NULL);
        Context->CopyResource(Staging, Buffer);
        Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "map: %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            memcpy(Values, Map.pData, Bytes);
            Context->Unmap(Staging, 0);
        }
    }
    DROP(Target);
    DROP(View);
    DROP(Staging);
    DROP(Buffer);
}

static void Draw(const VERTEX *Vertices, UINT Count, D3D11_PRIMITIVE_TOPOLOGY Topology, UINT Samples, UINT SampleMask, ID3D11RasterizerState *State,
                 SAMPLE *Colors, float *DepthValues)
{
    const D3D11_BUFFER_DESC BufferDesc = { Count * (UINT)sizeof(*Vertices), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER };
    const D3D11_SUBRESOURCE_DATA Data = { Vertices };
    const D3D11_DEPTH_STENCIL_VIEW_DESC DepthViewDesc = { DXGI_FORMAT_D32_FLOAT, Samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D };
    const D3D11_VIEWPORT Viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const UINT Stride = sizeof(*Vertices), Offset = 0;
    const FLOAT Black[4] = {};
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { Samples, 0 }, D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE };
    ID3D11Texture2D *Texture = NULL, *Depth = NULL;
    ID3D11RenderTargetView *Target = NULL;
    ID3D11DepthStencilView *DepthView = NULL;
    ID3D11Buffer *Buffer = NULL;
    HRESULT Hr;

    Hr = Device->CreateBuffer(&BufferDesc, &Data, &Buffer);
    ok(Hr == S_OK, "vertex buffer: %#lx\n", Hr);
    Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
    ok(Hr == S_OK, "target: %#lx\n", Hr);
    Desc.Format = DXGI_FORMAT_R32_TYPELESS;
    Desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    Hr = Device->CreateTexture2D(&Desc, NULL, &Depth);
    ok(Hr == S_OK, "depth: %#lx\n", Hr);
    if (Texture)
    {
        Hr = Device->CreateRenderTargetView(Texture, NULL, &Target);
        ok(Hr == S_OK, "target view: %#lx\n", Hr);
    }
    if (Depth)
    {
        Hr = Device->CreateDepthStencilView(Depth, &DepthViewDesc, &DepthView);
        ok(Hr == S_OK, "depth view: %#lx\n", Hr);
    }
    if (Buffer && Target && DepthView)
    {
        Context->ClearRenderTargetView(Target, Black);
        Context->ClearDepthStencilView(DepthView, D3D11_CLEAR_DEPTH, 1, 0);
        Context->OMSetRenderTargets(1, &Target, DepthView);
        Context->OMSetDepthStencilState(Always, 0);
        Context->OMSetBlendState(NULL, NULL, SampleMask);
        Context->RSSetViewports(1, &Viewport);
        Context->RSSetState(State);
        Context->IASetInputLayout(Layout);
        Context->IASetVertexBuffers(0, 1, &Buffer, &Stride, &Offset);
        Context->IASetPrimitiveTopology(Topology);
        Context->VSSetShader(Vertex, NULL, 0);
        Context->PSSetShader(Pixel, NULL, 0);
        Context->Draw(Count, 0);
        Context->OMSetRenderTargets(0, NULL, NULL);
        ReadSamples(Texture, Samples, FALSE, Colors);
        if (DepthValues)
            ReadSamples(Depth, Samples, TRUE, DepthValues);
    }
    DROP(DepthView);
    DROP(Target);
    DROP(Depth);
    DROP(Texture);
    DROP(Buffer);
}

static UINT Random(UINT &State)
{
    State = State * 1103515245 + 12345;
    return State >> 8;
}

static float ToClip(int Position)
{
    return Position / (SIZE / 2.0f * UNIT) - 1;
}

static void MakeLines(VERTEX *Vertices)
{
    UINT State = 13122026;

    for (UINT Index = 0; Index < LINES; Index++)
    {
        LINE88 &Line = Lines[Index];
        const int Left = Index % TILES * TILE * UNIT, Top = Index / TILES * TILE * UNIT;

        do
        {
            Line.X0 = Left + 3 * UNIT + Random(State) % ((TILE - 6) * UNIT);
            Line.Y0 = Top + 3 * UNIT + Random(State) % ((TILE - 6) * UNIT);
            Line.X1 = Left + 3 * UNIT + Random(State) % ((TILE - 6) * UNIT);
            Line.Y1 = Top + 3 * UNIT + Random(State) % ((TILE - 6) * UNIT);
            if (Index % 8 == 0)
                Line.X1 = Line.X0;
            if (Index % 8 == 1)
                Line.Y1 = Line.Y0;
        } while (abs(Line.X1 - Line.X0) + abs(Line.Y1 - Line.Y0) < 6 * UNIT);
        Vertices[2 * Index] = { ToClip(Line.X0), -ToClip(Line.Y0), 0.25f, 0 };
        Vertices[2 * Index + 1] = { ToClip(Line.X1), -ToClip(Line.Y1), 0.75f, 1 };
    }
}

static const LINE88 &LineAt(UINT X, UINT Y)
{
    return Lines[Y / TILE * TILES + X / TILE];
}

/* A multisampled line is a rectangle 1.4 pixels wide that ends at the line's ends. Nothing is expected of a sample so
 * close to an edge that the rounding of the corners decides. */
static BOOL InRectangle(const LINE88 &Line, double X, double Y, BOOL &Open)
{
    const double DX = Line.X1 - Line.X0, DY = Line.Y1 - Line.Y0, Length = sqrt(DX * DX + DY * DY);
    const double Along = ((X - Line.X0) * DX + (Y - Line.Y0) * DY) / Length, Aside = fabs((X - Line.X0) * DY - (Y - Line.Y0) * DX) / Length;
    const double Inside = min(min(Along, Length - Along), 0.7 * UNIT - Aside);

    Open = fabs(Inside) < 2;
    return Inside > 0;
}

static void CheckRectangles(const SAMPLE *Colors, UINT Samples, LINE_MODE Mode)
{
    static const int One[1][2] = { { 0, 0 } };
    static const int Four[4][2] = { { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 } };
    static const int Eight[8][2] = { { 1, -3 }, { -1, 3 }, { 5, 1 }, { -3, -5 }, { -5, 5 }, { -7, -1 }, { 3, 7 }, { 7, -7 } };
    const int (*Pattern)[2] = Samples == 1 ? One : Samples == 4 ? Four : Eight;
    UINT Wrong = 0;

    for (UINT Y = 0; Y < SIZE; Y++)
        for (UINT X = 0; X < SIZE; X++)
            for (UINT Sample = 0; Sample < Samples; Sample++)
            {
                const LINE88 &Line = LineAt(X, Y);
                const SAMPLE &Value = Colors[(Y * SIZE + X) * Samples + Sample];
                BOOL Open;
                const BOOL Inside = InRectangle(Line, (X + 0.5 + Pattern[Sample][0] / 16.0) * UNIT, (Y + 0.5 + Pattern[Sample][1] / 16.0) * UNIT, Open);

                if (!Open && Inside != (Value.One == 255) && ++Wrong <= 4)
                    trace("%s, %u samples: pixel %u,%u sample %u is %s\n", ModeNames[Mode], Samples, X, Y, Sample, Inside ? "missing" : "lit");
            }
    ok(!Wrong, "%s, %u samples: %u samples are wrong\n", ModeNames[Mode], Samples, Wrong);
}

/* Both other kinds of line know nothing of samples: each sample of a pixel gets what a single one would. */
static void CheckPixels(const SAMPLE *Colors, const float *DepthValues, UINT Samples, UINT SampleMask, LINE_MODE Mode)
{
    UINT Wrong = 0, WrongCoverage = 0, WrongDepth = 0;

    for (UINT Index = 0; Index < SIZE * SIZE; Index++)
        for (UINT Sample = 0; Sample < Samples; Sample++)
        {
            const SAMPLE &Value = Colors[Index * Samples + Sample], &Expected = Single[Mode][Index];
            const BOOL Masked = !(SampleMask >> Sample & 1);

            if (Value.One != (Masked ? 0 : Expected.One) || abs(Value.Alpha - (Masked ? 0 : Expected.Alpha)) > 1 ||
                abs(Value.Along - (Masked ? 0 : Expected.Along)) > 1)
            {
                if (++Wrong <= 4)
                    trace("%s, %u samples, mask %#x: pixel %u,%u sample %u is %u,%u,%u, one sample gives %u,%u,%u\n", ModeNames[Mode], Samples, SampleMask,
                          Index % SIZE, Index / SIZE, Sample, Value.One, Value.Along, Value.Alpha, Expected.One, Expected.Along, Expected.Alpha);
            }
            else if (Value.One && Value.Coverage != (((1u << Samples) - 1) & SampleMask) && ++WrongCoverage <= 4)
                trace("%s, %u samples, mask %#x: pixel %u,%u has coverage %#x\n", ModeNames[Mode], Samples, SampleMask, Index % SIZE, Index / SIZE, Value.Coverage);
            if (!Masked && DepthValues && SampleMask & 1 && DepthValues[Index * Samples + Sample] != DepthValues[Index * Samples] && ++WrongDepth <= 4)
                trace("%s, %u samples: pixel %u,%u sample %u has depth %.6f, sample 0 %.6f\n", ModeNames[Mode], Samples, Index % SIZE, Index / SIZE, Sample,
                      DepthValues[Index * Samples + Sample], DepthValues[Index * Samples]);
        }
    ok(!Wrong, "%s, %u samples, mask %#x: %u samples are wrong\n", ModeNames[Mode], Samples, SampleMask, Wrong);
    ok(!WrongCoverage, "%s, %u samples, mask %#x: %u samples have a wrong coverage\n", ModeNames[Mode], Samples, SampleMask, WrongCoverage);
    ok(!WrongDepth, "%s, %u samples, mask %#x: %u samples have a depth of their own\n", ModeNames[Mode], Samples, SampleMask, WrongDepth);
}

/* The alpha an antialiased line leaves adds up to about its area, one pixel wide; how it ends is left open. */
static void CheckArea(void)
{
    for (UINT Index = 0; Index < LINES; Index++)
    {
        const double DX = (Lines[Index].X1 - Lines[Index].X0) / (double)UNIT, DY = (Lines[Index].Y1 - Lines[Index].Y0) / (double)UNIT;
        const double Length = sqrt(DX * DX + DY * DY);
        double Area = 0;

        for (UINT Y = 0; Y < TILE; Y++)
            for (UINT X = 0; X < TILE; X++)
                Area += Single[Smooth][(Index / TILES * TILE + Y) * SIZE + Index % TILES * TILE + X].Alpha / 255.0;
        ok(fabs(Area - Length) < 0.1 * Length + 2, "line %u, %.2f long, covers %.2f\n", Index, Length, Area);
    }
}

static void TestWireframe(UINT Samples, LINE_MODE Mode)
{
    static const VERTEX Triangle[] = { { -0.83f, -0.71f, 0.5f, 0 }, { -0.12f, 0.77f, 0.5f, 0 }, { 0.69f, -0.27f, 0.5f, 0 } };
    const VERTEX Edges[] = { Triangle[0], Triangle[1], Triangle[1], Triangle[2], Triangle[2], Triangle[0] };
    UINT Wrong = 0;

    Draw(Triangle, 3, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, Samples, ~0u, Raster[1][Mode], Many, NULL);
    Draw(Edges, 6, D3D11_PRIMITIVE_TOPOLOGY_LINELIST, Samples, ~0u, Raster[0][Mode], Other, NULL);
    for (UINT Index = 0; Index < SIZE * SIZE * Samples; Index++)
        if (Many[Index].One != Other[Index].One && ++Wrong <= 4)
            trace("%s wireframe, %u samples: pixel %u,%u sample %u is %u, as lines %u\n", ModeNames[Mode], Samples, Index / Samples % SIZE, Index / Samples / SIZE,
                  Index % Samples, Many[Index].One, Other[Index].One);
    ok(!Wrong, "%s wireframe, %u samples: %u samples differ from three lines\n", ModeNames[Mode], Samples, Wrong);
}

START_TEST(line_modes)
{
    static const UINT Counts[] = { 1, 4, 8 };
    static VERTEX Vertices[2 * LINES];

    if (!Start())
        return;
    MakeLines(Vertices);
    for (UINT Mode = 0; Mode < ModeCount; Mode++)
        Draw(Vertices, 2 * LINES, D3D11_PRIMITIVE_TOPOLOGY_LINELIST, 1, ~0u, Raster[0][Mode], Single[Mode], NULL);
    CheckArea();
    for (UINT Samples : Counts)
    {
        UINT Levels = 1;

        if (Samples > 1 && (FAILED(Device->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, Samples, &Levels)) || !Levels))
        {
            skip("no %u samples\n", Samples);
            continue;
        }
        for (UINT Index = 0; Index < ModeCount; Index++)
        {
            const LINE_MODE Mode = (LINE_MODE)Index;

            Draw(Vertices, 2 * LINES, D3D11_PRIMITIVE_TOPOLOGY_LINELIST, Samples, ~0u, Raster[0][Mode], Many, Depths);
            if (Mode == Aliased || Mode == Smooth)
                CheckPixels(Many, Depths, Samples, ~0u, Mode);
            else
                CheckRectangles(Many, Samples, Mode);
            if (Samples > 1 && (Mode == Aliased || Mode == Smooth))
            {
                Draw(Vertices, 2 * LINES, D3D11_PRIMITIVE_TOPOLOGY_LINELIST, Samples, 0xa, Raster[0][Mode], Many, NULL);
                CheckPixels(Many, NULL, Samples, 0xa, Mode);
            }
            TestWireframe(Samples, Mode);
        }
    }
    for (UINT Wire = 0; Wire < 2; Wire++)
        for (UINT Mode = 0; Mode < ModeCount; Mode++)
            DROP(Raster[Wire][Mode]);
    for (UINT Kind = 0; Kind < 2; Kind++)
        for (UINT MultiSample = 0; MultiSample < 2; MultiSample++)
            DROP(Reader[Kind][MultiSample]);
    DROP(Constants);
    DROP(Always);
    DROP(Layout);
    DROP(Pixel);
    DROP(Vertex);
    DROP(Context);
    DROP(Device);
}
