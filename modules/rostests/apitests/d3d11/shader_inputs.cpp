/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test geometry shader instances and the coverage input of pixel shaders made by the system's shader compiler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>

#define GEOMETRY(Attribute) \
    "struct V { float4 p : SV_Position; float4 d : DATA; };\n" \
    Attribute " [maxvertexcount(1)] void main(point V v[1], uint id : SV_PrimitiveID, INSTANCE inout PointStream<V> s)\n" \
    "{ V o; o.p = v[0].p; o.d = float4(id, NUMBER, 7, 8); s.Append(o); }\n"
#define PIXEL(Type) "float4 main(float4 p : SV_Position, " Type " c : SV_Coverage) : SV_Target { return float4(c & 1, (c >> 1) & 1, (c >> 2) & 1, (c >> 3) & 1); }\n"
#define COMPUTE(Size) \
    "static const uint COUNT = 6; RWByteAddressBuffer b : register(u0);\n" \
    "[numthreads(" Size ")] void main(uint3 i : SV_DispatchThreadID) { b.Store(i.x * 4, i.y); }\n"

struct CompileCase
{
    const char *Source, *Target;
    HRESULT Result;
    UINT Instances, Inputs;
};

/* The library next to the test can be another one. */
static HMODULE SystemCompiler(void)
{
    WCHAR Path[MAX_PATH + 20];
    UINT Length = GetSystemDirectoryW(Path, MAX_PATH);

    lstrcpyW(Path + Length, L"\\d3dcompiler_47.dll");
    return LoadLibraryW(Path);
}

static pD3DCompile CompileProc;
typedef HRESULT (WINAPI *REFLECT)(LPCVOID, SIZE_T, REFIID, void **);
static REFLECT ReflectProc;

static HRESULT Compile(const char *Source, const char *Target, ID3DBlob **Code)
{
    static const D3D_SHADER_MACRO New[] = { { "INSTANCE", "uint n : SV_GSInstanceID," }, { "NUMBER", "n" }, { NULL, NULL } };
    static const D3D_SHADER_MACRO Old[] = { { "INSTANCE", "" }, { "NUMBER", "0" }, { NULL, NULL } };

    return CompileProc(Source, strlen(Source), NULL, strstr(Target, "5_0") ? New : Old, NULL, "main", Target, 0, 0, Code, NULL);
}

static void TestCompile(void)
{
    static const CompileCase Cases[] =
    {
        { GEOMETRY(""), "gs_5_0", S_OK, 0, 3 },
        { GEOMETRY("[instance(1)]"), "gs_5_0", S_OK, 1, 3 },
        { GEOMETRY("[instance(2)]"), "gs_5_0", S_OK, 2, 3 },
        { GEOMETRY("[instance(32)]"), "gs_5_0", S_OK, 32, 3 },
        { GEOMETRY("[instance(0)]"), "gs_5_0", E_FAIL },
        { GEOMETRY("[instance(33)]"), "gs_5_0", E_FAIL },
        { GEOMETRY("[instance(-1)]"), "gs_5_0", E_FAIL },
        { GEOMETRY("[instance(2, 3)]"), "gs_5_0", S_OK, 0, 3 },
        { GEOMETRY("[instance]"), "gs_5_0", S_OK, 0, 3 },
        { GEOMETRY("[instance(2)]"), "gs_4_0", E_FAIL },
        { GEOMETRY("[instance(1)]"), "gs_4_0", E_FAIL },
        { PIXEL("uint"), "ps_5_0", S_OK, 0, 1 },
        { PIXEL("int"), "ps_5_0", S_OK, 0, 1 },
        { PIXEL("uint"), "ps_4_1", E_FAIL },
        { PIXEL("uint"), "ps_4_0", E_FAIL },
        { GEOMETRY("[instance(1 + 2 * 3)]"), "gs_5_0", S_OK, 7, 3 },
        { COMPUTE("2 * 4, 9 / 2, 3 - 1"), "cs_5_0", S_OK },
        { COMPUTE("COUNT, COUNT * 2, (COUNT + 1) % 4"), "cs_5_0", S_OK },
        { COMPUTE("-1, 1, 1"), "cs_5_0", E_FAIL },
        { COMPUTE("0, 1, 1"), "cs_5_0", E_FAIL },
    };
    static const UINT Groups[][3] = { { 8, 4, 2 }, { 6, 12, 3 } };
    UINT Group = 0;

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        ID3D11ShaderReflection *Reflection = NULL;
        D3D11_SHADER_DESC Desc = {};
        ID3DBlob *Code = NULL;
        HRESULT Hr = Compile(Cases[Index].Source, Cases[Index].Target, &Code);

        ok(Hr == Cases[Index].Result, "case %u, %s: %#lx\n", Index, Cases[Index].Target, Hr);
        if (!Code) continue;
        Hr = ReflectProc(Code->GetBufferPointer(), Code->GetBufferSize(), IID_ID3D11ShaderReflection, reinterpret_cast<void **>(&Reflection));
        ok(Hr == S_OK, "case %u: D3DReflect: %#lx\n", Index, Hr);
        if (Reflection)
        {
            Reflection->GetDesc(&Desc);
            ok(Desc.cGSInstanceCount == Cases[Index].Instances, "case %u: %u instances\n", Index, Desc.cGSInstanceCount);
            ok(Desc.InputParameters == Cases[Index].Inputs, "case %u: %u inputs\n", Index, Desc.InputParameters);
            if (Cases[Index].Target[0] == 'c')
            {
                UINT X = 0, Y = 0, Z = 0;

                Reflection->GetThreadGroupSize(&X, &Y, &Z);
                ok(X == Groups[Group][0] && Y == Groups[Group][1] && Z == Groups[Group][2], "case %u: group of %u, %u, %u\n", Index, X, Y, Z);
                ++Group;
            }
            Reflection->Release();
        }
        Code->Release();
    }
}

struct Scene
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11VertexShader *Vertex;
};

static HRESULT CopyBack(Scene *State, ID3D11Resource *Source, ID3D11Resource *Staging, void *Data, UINT Size)
{
    D3D11_MAPPED_SUBRESOURCE Mapped;
    HRESULT Hr;

    State->Context->CopyResource(Staging, Source);
    Hr = State->Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    if (FAILED(Hr)) return Hr;
    memcpy(Data, Mapped.pData, Size);
    State->Context->Unmap(Staging, 0);
    return S_OK;
}

static void TestInstances(Scene *State)
{
    static const D3D11_SO_DECLARATION_ENTRY Entry = { 0, "DATA", 0, 0, 4, 0 };
    D3D11_BUFFER_DESC Desc = { 6 * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT, 0, 0, 0 };
    ID3D11Buffer *Output = NULL, *Staging = NULL;
    ID3D11GeometryShader *Geometry = NULL;
    const UINT Stride = 16, Offset = 0;
    ID3DBlob *Code = NULL;
    FLOAT Data[6][4] = {};
    HRESULT Hr;

    Hr = Compile(GEOMETRY("[instance(3)]"), "gs_5_0", &Code);
    ok(Hr == S_OK, "three instances: %#lx\n", Hr);
    if (FAILED(Hr)) return;
    Hr = State->Device->CreateGeometryShaderWithStreamOutput(Code->GetBufferPointer(), Code->GetBufferSize(), &Entry, 1, &Stride, 1,
                                                             D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Geometry);
    ok(Hr == S_OK, "CreateGeometryShaderWithStreamOutput: %#lx\n", Hr);
    Code->Release();
    if (FAILED(Hr)) return;
    Hr = State->Device->CreateBuffer(&Desc, NULL, &Output);
    ok(Hr == S_OK, "output buffer: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = State->Device->CreateBuffer(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging buffer: %#lx\n", Hr);
    State->Context->VSSetShader(State->Vertex, NULL, 0);
    State->Context->GSSetShader(Geometry, NULL, 0);
    State->Context->SOSetTargets(1, &Output, &Offset);
    State->Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    State->Context->Draw(2, 0);
    State->Context->ClearState();
    Hr = CopyBack(State, Output, Staging, Data, sizeof(Data));
    ok(Hr == S_OK, "reading the output: %#lx\n", Hr);
    for (UINT Index = 0; Index < 6; ++Index)
        ok(Data[Index][0] == Index / 3 && Data[Index][1] == Index % 3 && Data[Index][2] == 7 && Data[Index][3] == 8,
           "point %u: primitive %g, instance %g, %g, %g\n", Index, Data[Index][0], Data[Index][1], Data[Index][2], Data[Index][3]);
    Staging->Release();
    Output->Release();
    Geometry->Release();
}

static void TestCoverage(Scene *State)
{
    D3D11_TEXTURE2D_DESC Desc = { 4, 4, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 4, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };
    const D3D11_VIEWPORT Viewport = { 0, 0, 4, 4, 0, 1 };
    ID3D11Texture2D *Target = NULL, *Plain = NULL, *Staging = NULL;
    D3D11_RASTERIZER_DESC Raster = { D3D11_FILL_SOLID, D3D11_CULL_NONE };
    ID3D11RasterizerState *RasterState = NULL;
    ID3D11RenderTargetView *View = NULL;
    static const FLOAT Factor[4] = {};
    ID3D11PixelShader *Pixel = NULL;
    ID3DBlob *Code = NULL;
    DWORD Data[4] = {};
    HRESULT Hr;

    Hr = Compile(PIXEL("uint"), "ps_5_0", &Code);
    ok(Hr == S_OK, "coverage: %#lx\n", Hr);
    if (FAILED(Hr)) return;
    Hr = State->Device->CreatePixelShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Pixel);
    ok(Hr == S_OK, "CreatePixelShader: %#lx\n", Hr);
    Code->Release();
    Hr = State->Device->CreateTexture2D(&Desc, NULL, &Target);
    if (SUCCEEDED(Hr)) Hr = State->Device->CreateRenderTargetView(Target, NULL, &View);
    Desc.SampleDesc.Count = 1;
    if (SUCCEEDED(Hr)) Hr = State->Device->CreateTexture2D(&Desc, NULL, &Plain);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (SUCCEEDED(Hr)) Hr = State->Device->CreateTexture2D(&Desc, NULL, &Staging);
    Raster.MultisampleEnable = Raster.DepthClipEnable = TRUE;
    if (SUCCEEDED(Hr)) Hr = State->Device->CreateRasterizerState(&Raster, &RasterState);
    ok(Hr == S_OK, "coverage target: %#lx\n", Hr);
    if (FAILED(Hr) || !Pixel) return;
    State->Context->ClearRenderTargetView(View, Factor);
    State->Context->VSSetShader(State->Vertex, NULL, 0);
    State->Context->PSSetShader(Pixel, NULL, 0);
    State->Context->RSSetState(RasterState);
    State->Context->RSSetViewports(1, &Viewport);
    State->Context->OMSetRenderTargets(1, &View, NULL);
    State->Context->OMSetBlendState(NULL, Factor, ~0u);
    State->Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    State->Context->Draw(3, 0);
    State->Context->ClearState();
    State->Context->ResolveSubresource(Plain, 0, Target, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
    Hr = CopyBack(State, Plain, Staging, Data, sizeof(Data));
    ok(Hr == S_OK, "reading the target: %#lx\n", Hr);
    /* The triangle may be split along a diagonal of the target. */
    ok(Data[2] == 0xffffffff, "all samples covered: %#lx\n", Data[2]);
    RasterState->Release();
    Staging->Release();
    Plain->Release();
    View->Release();
    Target->Release();
    Pixel->Release();
}

START_TEST(shader_inputs)
{
    static const char VertexSource[] =
        "float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3.0 : -1.0, i == 2 ? -3.0 : 1.0, 0.5, 1); }\n";
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    HMODULE Module = SystemCompiler();
    ID3DBlob *Code = NULL;
    Scene State = {};
    HRESULT Hr;

    CompileProc = reinterpret_cast<pD3DCompile>(GetProcAddress(Module, "D3DCompile"));
    ReflectProc = reinterpret_cast<REFLECT>(GetProcAddress(Module, "D3DReflect"));
    ok(CompileProc && ReflectProc, "no system shader compiler\n");
    if (!CompileProc || !ReflectProc) return;
    TestCompile();
    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &State.Device, NULL, &State.Context);
    if (FAILED(Hr)) Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &State.Device, NULL, &State.Context);
    if (FAILED(Hr))
    {
        skip("No D3D11 device\n");
        return;
    }
    Hr = Compile(VertexSource, "vs_5_0", &Code);
    if (SUCCEEDED(Hr)) Hr = State.Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &State.Vertex);
    ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
    if (Code) Code->Release();
    if (SUCCEEDED(Hr))
    {
        TestInstances(&State);
        TestCoverage(&State);
        State.Vertex->Release();
    }
    State.Context->Release();
    State.Device->Release();
}
