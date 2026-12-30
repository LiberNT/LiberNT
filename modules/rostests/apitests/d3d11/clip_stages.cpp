/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that only the clip and cull distances of the last stage count
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>
#include <d3dcompiler.h>

enum { STAGE_VERTEX, STAGE_HULL, STAGE_DOMAIN, STAGE_GEOMETRY, STAGE_PIXEL, STAGES };

static const char *const Entries[STAGES] = { "vs", "hs", "ds", "gs", "ps" };
static const char *const Profiles[STAGES] = { "vs_5_0", "hs_5_0", "ds_5_0", "gs_5_0", "ps_5_0" };

/* Every stage writes a distance, from the vertex, from a constant of its own or from the stage before it. */
static const char Source[] =
    "cbuffer b : register(b0) { float4 fixedone, value; float factor; };\n"
    "struct V { float4 at : SV_Position; float user : USER; DISTANCE d : SEMANTIC; };\n"
    "struct C { float edge[4] : SV_TessFactor; float inside[2] : SV_InsideTessFactor; };\n"
    "#define PICK(stage, from, before) (fixedone[stage] == 2 ? before : (DISTANCE)(fixedone[stage] ? value[stage] : from))\n"
    "V vs(uint id : SV_VertexID, float user : USER) {\n"
    "    V o; o.at = float4(id & 1 ? 1 : -1, id & 2 ? -1 : 1, 0, 1); o.user = user; o.d = PICK(0, user, (DISTANCE)0); return o; }\n"
    "C constants() { C o; o.edge[0] = o.edge[1] = o.edge[2] = o.edge[3] = o.inside[0] = o.inside[1] = factor; return o; }\n"
    "[domain(\"quad\")][partitioning(\"integer\")][outputtopology(\"triangle_cw\")][outputcontrolpoints(4)][patchconstantfunc(\"constants\")]\n"
    "V hs(InputPatch<V, 4> p, uint id : SV_OutputControlPointID) { V o = p[id]; o.d = PICK(1, p[id].user, p[id].d); return o; }\n"
    "[domain(\"quad\")] V ds(C c, float2 l : SV_DomainLocation, const OutputPatch<V, 4> p) {\n"
    "    V o; o.at = lerp(lerp(p[0].at, p[1].at, l.x), lerp(p[2].at, p[3].at, l.x), l.y);\n"
    "    o.user = lerp(lerp(p[0].user, p[1].user, l.x), lerp(p[2].user, p[3].user, l.x), l.y); o.d = PICK(2, o.user, lerp(lerp(p[0].d, p[1].d, l.x), lerp(p[2].d, p[3].d, l.x), l.y)); return o; }\n"
    "[maxvertexcount(3)] void gs(triangle V i[3], inout TriangleStream<V> s) {\n"
    "    for (uint n = 0; n < 3; n++) { V o = i[n]; o.d = PICK(3, i[n].user, i[n].d); s.Append(o); } }\n"
    "float4 ps() : SV_Target { return 1; }\n";

static const struct
{
    const char *Name, *Type, *Semantic;
} Kinds[] = {
    { "clip", "float", "SV_ClipDistance" }, { "clip x4", "float4", "SV_ClipDistance" }, { "cull", "float", "SV_CullDistance" }, { "cull x2", "float2", "SV_CullDistance" },
};

static const float Users[] = { 1.0f, 0.0f, -1.0f };

struct CONSTANTS
{
    float Fixed[4], Value[4], Factor, Pad[3];
};

struct CLIP_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Buffer *Vertices, *Constants;
    ID3D11Texture2D *Target, *Readback;
    ID3D11RenderTargetView *View;
    ID3D11RasterizerState *State;
};

static BOOL Init(CLIP_TEST *Test)
{
    const D3D11_RASTERIZER_DESC Raster = { D3D11_FILL_SOLID, D3D11_CULL_NONE, FALSE, 0, 0.0f, 0.0f, TRUE };
    D3D11_TEXTURE2D_DESC Texture = { 8, 8, 1, 1, DXGI_FORMAT_R32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    D3D11_BUFFER_DESC Buffer = { 16, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER };
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    hr = Test->Device->CreateBuffer(&Buffer, NULL, &Test->Vertices);
    ok(hr == S_OK, "vertices: %#lx\n", hr);
    Buffer.ByteWidth = sizeof(CONSTANTS);
    Buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    hr = Test->Device->CreateBuffer(&Buffer, NULL, &Test->Constants);
    ok(hr == S_OK, "constants: %#lx\n", hr);
    hr = Test->Device->CreateTexture2D(&Texture, NULL, &Test->Target);
    ok(hr == S_OK, "target: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateRenderTargetView(Test->Target, NULL, &Test->View);
    ok(hr == S_OK, "view: %#lx\n", hr);
    Texture.Usage = D3D11_USAGE_STAGING;
    Texture.BindFlags = 0;
    Texture.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Test->Device->CreateTexture2D(&Texture, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    hr = Test->Device->CreateRasterizerState(&Raster, &Test->State);
    ok(hr == S_OK, "state: %#lx\n", hr);
    return Test->Vertices && Test->Constants && Test->View && Test->Readback && Test->State;
}

static UINT Covered(CLIP_TEST *Test)
{
    D3D11_MAPPED_SUBRESOURCE Map;
    UINT Count = 0;
    HRESULT hr;

    Test->Context->CopyResource(Test->Readback, Test->Target);
    hr = Test->Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr))
        return ~0u;
    for (UINT Y = 0; Y < 8; Y++)
        for (UINT X = 0; X < 8; X++)
            Count += ((const float *)((const BYTE *)Map.pData + Y * Map.RowPitch))[X] == 1.0f;
    Test->Context->Unmap(Test->Readback, 0);
    return Count;
}

static void Check(CLIP_TEST *Test, UINT Kind, BOOL Tessellation, BOOL Geometry)
{
    const UINT Last = Geometry ? STAGE_GEOMETRY : Tessellation ? STAGE_DOMAIN : STAGE_VERTEX;

    Test->Context->IASetPrimitiveTopology(Tessellation ? D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    /* Two bits for each stage: the vertex value, one, minus one, or what the stage before wrote. */
    for (UINT Mode = 0; Mode < 256; Mode++)
    {
        CONSTANTS Constants = {};
        BOOL Valid = TRUE;

        for (UINT Stage = 0; Stage < STAGE_PIXEL; Stage++)
        {
            const UINT Choice = Mode >> Stage * 2 & 3;
            const BOOL Used = Stage == STAGE_VERTEX || (Stage == STAGE_GEOMETRY ? Geometry : Tessellation);

            Valid = Valid && Choice < (!Used ? 1u : Stage == STAGE_VERTEX ? 3u : 4u);
            Constants.Fixed[Stage] = Choice == 3 ? 2.0f : Choice != 0;
            Constants.Value[Stage] = Choice == 1 ? 1.0f : -1.0f;
        }
        if (!Valid)
            continue;
        for (UINT User = 0; User < ARRAYSIZE(Users); User++)
        {
            const float Vertices[4] = { Users[User], Users[User], Users[User], Users[User] }, Black[4] = {};
            float Distance = Users[User];
            UINT Wanted, Count;

            for (UINT Stage = 0; Stage <= Last; Stage++)
                if ((Mode >> Stage * 2 & 3) != 3 && (Stage == STAGE_VERTEX || (Stage == STAGE_GEOMETRY ? Geometry : Tessellation)))
                    Distance = Constants.Fixed[Stage] ? Constants.Value[Stage] : Users[User];
            Wanted = Distance < 0.0f ? 0 : 64;

            Constants.Factor = 1.0f + (Mode + User) % 2;
            Test->Context->UpdateSubresource(Test->Constants, 0, NULL, &Constants, 0, 0);
            Test->Context->UpdateSubresource(Test->Vertices, 0, NULL, Vertices, 0, 0);
            Test->Context->ClearRenderTargetView(Test->View, Black);
            Test->Context->Draw(4, 0);
            Count = Covered(Test);
            ok(Count == Wanted, "%s,%s%s stages %#x, vertices at %g: %u pixels, expected %u\n", Kinds[Kind].Name, Tessellation ? " tessellated," : "", Geometry ? " geometry," : "", Mode,
               Users[User], Count, Wanted);
        }
    }
}

static void TestKind(CLIP_TEST *Test, UINT Kind)
{
    const D3D_SHADER_MACRO Macros[] = { { "DISTANCE", Kinds[Kind].Type }, { "SEMANTIC", Kinds[Kind].Semantic }, {} };
    const D3D11_INPUT_ELEMENT_DESC Element = { "USER", 0, DXGI_FORMAT_R32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    const D3D11_VIEWPORT Viewport = { 0, 0, 8, 8, 0, 1 };
    const UINT Stride = 4, Offset = 0;
    ID3D11GeometryShader *Geometry = NULL;
    ID3D11InputLayout *Layout = NULL;
    ID3D11VertexShader *Vertex = NULL;
    ID3D11DomainShader *Domain = NULL;
    ID3D11PixelShader *Pixel = NULL;
    ID3D11HullShader *Hull = NULL;
    ID3DBlob *Code[STAGES] = {};
    BOOL Ready = TRUE;

    for (UINT Stage = 0; Stage < STAGES; Stage++)
    {
        ID3DBlob *Errors = NULL;
        const HRESULT hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, Entries[Stage], Profiles[Stage], 0, 0, &Code[Stage], &Errors);

        ok(hr == S_OK, "%s, %s: %#lx %s\n", Kinds[Kind].Name, Entries[Stage], hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
        if (Errors)
            Errors->Release();
        Ready = Ready && Code[Stage];
    }
    if (Ready)
    {
        Test->Device->CreateInputLayout(&Element, 1, Code[0]->GetBufferPointer(), Code[0]->GetBufferSize(), &Layout);
        Test->Device->CreateVertexShader(Code[0]->GetBufferPointer(), Code[0]->GetBufferSize(), NULL, &Vertex);
        Test->Device->CreateHullShader(Code[1]->GetBufferPointer(), Code[1]->GetBufferSize(), NULL, &Hull);
        Test->Device->CreateDomainShader(Code[2]->GetBufferPointer(), Code[2]->GetBufferSize(), NULL, &Domain);
        Test->Device->CreateGeometryShader(Code[3]->GetBufferPointer(), Code[3]->GetBufferSize(), NULL, &Geometry);
        Test->Device->CreatePixelShader(Code[4]->GetBufferPointer(), Code[4]->GetBufferSize(), NULL, &Pixel);
        Ready = Layout && Vertex && Hull && Domain && Geometry && Pixel;
        ok(Ready, "%s: shaders %p %p %p %p %p %p\n", Kinds[Kind].Name, Layout, Vertex, Hull, Domain, Geometry, Pixel);
    }
    for (UINT Path = 0; Ready && Path < 4; Path++)
    {
        Test->Context->ClearState();
        Test->Context->IASetInputLayout(Layout);
        Test->Context->IASetVertexBuffers(0, 1, &Test->Vertices, &Stride, &Offset);
        Test->Context->VSSetShader(Vertex, NULL, 0);
        Test->Context->HSSetShader(Path & 1 ? Hull : NULL, NULL, 0);
        Test->Context->DSSetShader(Path & 1 ? Domain : NULL, NULL, 0);
        Test->Context->GSSetShader(Path & 2 ? Geometry : NULL, NULL, 0);
        Test->Context->PSSetShader(Pixel, NULL, 0);
        Test->Context->VSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->HSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->DSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->GSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->RSSetState(Test->State);
        Test->Context->RSSetViewports(1, &Viewport);
        Test->Context->OMSetRenderTargets(1, &Test->View, NULL);
        Check(Test, Kind, Path & 1, Path >> 1);
    }
    IUnknown *const Objects[] = { Layout, Vertex, Hull, Domain, Geometry, Pixel, Code[0], Code[1], Code[2], Code[3], Code[4] };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}

START_TEST(clip_stages)
{
    CLIP_TEST Test = {};

    if (Init(&Test))
    {
        for (UINT Kind = 0; Kind < ARRAYSIZE(Kinds); Kind++)
            TestKind(&Test, Kind);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    IUnknown *const Objects[] = { Test.Vertices, Test.Constants, Test.View, Test.Target, Test.Readback, Test.State, Test.Context, Test.Device };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}
