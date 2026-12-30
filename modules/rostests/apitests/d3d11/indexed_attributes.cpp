/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests attributes a shader picks with an index known at run time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#define VERTICES 4u
#define ATTRIBUTES 4u

enum
{
    PICK_VERTEX_INPUT,
    PICK_VERTEX_OUTPUT,
    PICK_HULL_INPUT,
    PICK_HULL_POINT,
    PICK_HULL_OUTPUT,
    PICK_PATCH_OUTPUT,
    PICK_DOMAIN_INPUT,
    PICK_DOMAIN_POINT,
    PICK_DOMAIN_OUTPUT,
    PICK_PATCH_INPUT,
    PICK_GEOMETRY_INPUT,
    PICK_GEOMETRY_POINT,
    PICK_GEOMETRY_OUTPUT,
    PICK_PIXEL_INPUT,
    PICK_COUNT,
};

static const char *const Names[] = {
    "vertex input", "vertex output", "hull input", "hull control point", "hull output", "patch constant output", "domain input", "domain control point", "domain output", "patch constant input",
    "geometry input", "geometry vertex", "geometry output", "pixel input",
};

/* Every stage copies the attributes; the one under test goes through the index.
 * An output only takes an index by way of an array. */
static const char Source[] =
    "cbuffer b : register(b0) { uint pick; };\n"
    "struct A { float4 a[4] : A; };\n"
    "struct P { float4 at : SV_Position; float4 a[4] : A; };\n"
    "struct C { float edge[3] : SV_TessFactor; float inside : SV_InsideTessFactor; float4 c[4] : C; };\n"
    "#define COPY(out, in) for (uint n = 0; n < 4; n++) out[n] = in[n]\n"
    "#define PICKED(out, in) for (uint n = 0; n < 4; n++) out[n] = in[(n + pick) % 4]\n"
    "#define PLACED(out, in) { float4 x[4] = (float4[4])0; for (uint m = 0; m < 4; m++) x[(m + pick) % 4] = in[m]; for (uint n = 0; n < 4; n++) out[n] = x[n]; }\n"
    "P vs(A i, uint id : SV_VertexID) {\n"
    "    P o; o.at = float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1);\n"
    "#if STAGE == 0\n    PICKED(o.a, i.a);\n"
    "#elif STAGE == 1\n    PLACED(o.a, i.a);\n"
    "#else\n    COPY(o.a, i.a);\n"
    "#endif\n    return o; }\n"
    "C constants(InputPatch<P, 3> p) {\n"
    "    C o; o.edge[0] = o.edge[1] = o.edge[2] = o.inside = 1;\n"
    "#if STAGE == 5\n    PLACED(o.c, p[0].a);\n"
    "#else\n    COPY(o.c, p[0].a);\n"
    "#endif\n    return o; }\n"
    "[domain(\"tri\")][partitioning(\"integer\")][outputtopology(\"triangle_cw\")][outputcontrolpoints(3)][patchconstantfunc(\"constants\")]\n"
    "P hs(InputPatch<P, 3> p, uint id : SV_OutputControlPointID) {\n"
    "    P o; o.at = p[id].at;\n"
    "#if STAGE == 2\n    PICKED(o.a, p[id].a);\n"
    "#elif STAGE == 3\n    COPY(o.a, p[(id + pick) % 3].a);\n"
    "#elif STAGE == 4\n    PLACED(o.a, p[id].a);\n"
    "#else\n    COPY(o.a, p[id].a);\n"
    "#endif\n    return o; }\n"
    "[domain(\"tri\")] P ds(C c, float3 l : SV_DomainLocation, const OutputPatch<P, 3> p) {\n"
    "    P o; uint id = l.x > 0.5 ? 0 : l.y > 0.5 ? 1 : 2; o.at = p[0].at * l.x + p[1].at * l.y + p[2].at * l.z;\n"
    "#if STAGE == 6\n    PICKED(o.a, p[0].a);\n"
    "#elif STAGE == 7\n    COPY(o.a, p[pick % 3].a);\n"
    "#elif STAGE == 8\n    PLACED(o.a, p[0].a);\n"
    "#elif STAGE == 9\n    PICKED(o.a, c.c);\n"
    "#elif STAGE == 5\n    COPY(o.a, c.c);\n"
    "#elif STAGE >= 2 && STAGE <= 4\n    COPY(o.a, p[0].a);\n"
    "#else\n    COPY(o.a, p[id].a);\n"
    "#endif\n    return o; }\n"
    "[maxvertexcount(3)] void gs(triangle P i[3], inout TriangleStream<P> s) {\n"
    "    for (uint v = 0; v < 3; v++) { P o; o.at = i[v].at;\n"
    "#if STAGE == 10\n    PICKED(o.a, i[0].a);\n"
    "#elif STAGE == 11\n    COPY(o.a, i[pick % 3].a);\n"
    "#elif STAGE == 12\n    PLACED(o.a, i[0].a);\n"
    "#else\n    COPY(o.a, i[0].a);\n"
    "#endif\n    s.Append(o); } }\n"
    "struct T { float4 t[4] : SV_Target; };\n"
    "T ps(P i) { T o;\n"
    "#if STAGE == 13\n    PICKED(o.t, i.a);\n"
    "#else\n    COPY(o.t, i.a);\n"
    "#endif\n    return o; }\n";

static float Attribute(UINT Vertex, UINT Index, UINT Component)
{
    return (float)(1 + Vertex * 64 + Index * 4 + Component);
}

struct ATTRIBUTES_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Buffer *Vertices, *Constants;
    ID3D11Texture2D *Targets[ATTRIBUTES], *Readback;
    ID3D11RenderTargetView *Views[ATTRIBUTES];
};

static ID3DBlob *Compile(UINT Stage, const char *Entry, const char *Profile)
{
    char Number[8];
    const D3D_SHADER_MACRO Macros[] = { { "STAGE", Number }, {} };
    ID3DBlob *Code = NULL, *Errors = NULL;
    HRESULT hr;

    sprintf(Number, "%u", Stage);
    hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, Entry, Profile, 0, 0, &Code, &Errors);
    ok(hr == S_OK, "%s, %s: %#lx %s\n", Names[Stage], Entry, hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
    if (Errors)
        Errors->Release();
    return Code;
}

static BOOL Init(ATTRIBUTES_TEST *Test)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    float Data[VERTICES][ATTRIBUTES][4];
    D3D11_BUFFER_DESC Buffer = { sizeof(Data), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER };
    D3D11_TEXTURE2D_DESC Texture = { 1, 1, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    const D3D11_SUBRESOURCE_DATA Initial = { Data };
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    for (UINT Vertex = 0; Vertex < VERTICES; Vertex++)
        for (UINT Index = 0; Index < ATTRIBUTES; Index++)
            for (UINT Component = 0; Component < 4; Component++)
                Data[Vertex][Index][Component] = Attribute(Vertex, Index, Component);
    hr = Test->Device->CreateBuffer(&Buffer, &Initial, &Test->Vertices);
    ok(hr == S_OK, "vertices: %#lx\n", hr);
    Buffer = { 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    hr = Test->Device->CreateBuffer(&Buffer, NULL, &Test->Constants);
    ok(hr == S_OK, "constants: %#lx\n", hr);
    for (UINT Index = 0; Index < ATTRIBUTES; Index++)
    {
        hr = Test->Device->CreateTexture2D(&Texture, NULL, &Test->Targets[Index]);
        ok(hr == S_OK, "target: %#lx\n", hr);
        if (FAILED(hr))
            return FALSE;
        hr = Test->Device->CreateRenderTargetView(Test->Targets[Index], NULL, &Test->Views[Index]);
        ok(hr == S_OK, "target view: %#lx\n", hr);
    }
    Texture.Usage = D3D11_USAGE_STAGING;
    Texture.BindFlags = 0;
    Texture.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Test->Device->CreateTexture2D(&Texture, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    return Test->Vertices && Test->Constants && Test->Readback;
}

static void Draw(ATTRIBUTES_TEST *Test, UINT Stage, UINT Pick, BOOL Tessellated)
{
    const UINT Constants[4] = { Pick }, Stride = ATTRIBUTES * 16, Offset = 0;
    const float Black[4] = {};

    Test->Context->UpdateSubresource(Test->Constants, 0, NULL, Constants, 0, 0);
    Test->Context->IASetVertexBuffers(0, 1, &Test->Vertices, &Stride, &Offset);
    for (UINT Index = 0; Index < ATTRIBUTES; Index++)
        Test->Context->ClearRenderTargetView(Test->Views[Index], Black);
    Test->Context->Draw(3, 0);
    for (UINT Index = 0; Index < ATTRIBUTES; Index++)
    {
        const BOOL Vertex = Stage == PICK_HULL_POINT || Stage == PICK_DOMAIN_POINT || Stage == PICK_GEOMETRY_POINT;
        const BOOL Output = Stage == PICK_VERTEX_OUTPUT || Stage == PICK_HULL_OUTPUT || Stage == PICK_PATCH_OUTPUT || Stage == PICK_DOMAIN_OUTPUT || Stage == PICK_GEOMETRY_OUTPUT;
        const UINT From = Vertex ? Index : Output ? (Index - Pick) % ATTRIBUTES : (Index + Pick) % ATTRIBUTES;
        D3D11_MAPPED_SUBRESOURCE Map;
        HRESULT hr;

        Test->Context->CopyResource(Test->Readback, Test->Targets[Index]);
        hr = Test->Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
        ok(hr == S_OK, "%s: map %#lx\n", Names[Stage], hr);
        if (FAILED(hr))
            return;
        for (UINT Component = 0; Component < 4; Component++)
        {
            const float Value = ((const float *)Map.pData)[Component], Wanted = Attribute(Vertex ? Pick % 3 : 0, From, Component);

            ok(Value == Wanted, "%s%s, index %u, attribute %u.%u: %g, expected %g\n", Names[Stage], Tessellated ? ", tessellated" : "", Pick, Index, Component, Value, Wanted);
        }
        Test->Context->Unmap(Test->Readback, 0);
    }
}

static void Check(ATTRIBUTES_TEST *Test, UINT Stage)
{
    static const D3D11_INPUT_ELEMENT_DESC Elements[] = {
        { "A", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "A", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "A", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "A", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    const D3D11_VIEWPORT Viewport = { 0, 0, 1, 1, 0, 1 };
    ID3DBlob *Code[] = { Compile(Stage, "vs", "vs_5_0"), Compile(Stage, "hs", "hs_5_0"), Compile(Stage, "ds", "ds_5_0"), Compile(Stage, "gs", "gs_5_0"), Compile(Stage, "ps", "ps_5_0") };
    ID3D11InputLayout *Layout = NULL;
    ID3D11GeometryShader *Geometry = NULL;
    ID3D11VertexShader *Vertex = NULL;
    ID3D11DomainShader *Domain = NULL;
    ID3D11PixelShader *Pixel = NULL;
    ID3D11HullShader *Hull = NULL;

    if (Code[0] && Code[1] && Code[2] && Code[3] && Code[4])
    {
        Test->Device->CreateInputLayout(Elements, ARRAYSIZE(Elements), Code[0]->GetBufferPointer(), Code[0]->GetBufferSize(), &Layout);
        Test->Device->CreateVertexShader(Code[0]->GetBufferPointer(), Code[0]->GetBufferSize(), NULL, &Vertex);
        Test->Device->CreateHullShader(Code[1]->GetBufferPointer(), Code[1]->GetBufferSize(), NULL, &Hull);
        Test->Device->CreateDomainShader(Code[2]->GetBufferPointer(), Code[2]->GetBufferSize(), NULL, &Domain);
        Test->Device->CreateGeometryShader(Code[3]->GetBufferPointer(), Code[3]->GetBufferSize(), NULL, &Geometry);
        Test->Device->CreatePixelShader(Code[4]->GetBufferPointer(), Code[4]->GetBufferSize(), NULL, &Pixel);
        ok(Layout && Vertex && Hull && Domain && Geometry && Pixel, "%s: shaders %p %p %p %p %p %p\n", Names[Stage], Layout, Vertex, Hull, Domain, Geometry, Pixel);
    }
    if (Layout && Vertex && Hull && Domain && Geometry && Pixel)
    {
        const BOOL Tessellation = Stage >= PICK_HULL_INPUT && Stage <= PICK_PATCH_INPUT;

        Test->Context->ClearState();
        Test->Context->IASetInputLayout(Layout);
        Test->Context->VSSetShader(Vertex, NULL, 0);
        Test->Context->GSSetShader(Geometry, NULL, 0);
        Test->Context->PSSetShader(Pixel, NULL, 0);
        Test->Context->VSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->HSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->DSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->GSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->PSSetConstantBuffers(0, 1, &Test->Constants);
        Test->Context->RSSetViewports(1, &Viewport);
        Test->Context->OMSetRenderTargets(ATTRIBUTES, Test->Views, NULL);
        for (UINT Pick = 0; Pick < ATTRIBUTES; Pick++)
        {
            Test->Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            Test->Context->HSSetShader(NULL, NULL, 0);
            Test->Context->DSSetShader(NULL, NULL, 0);
            if (!Tessellation)
                Draw(Test, Stage, Pick, FALSE);
            Test->Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
            Test->Context->HSSetShader(Hull, NULL, 0);
            Test->Context->DSSetShader(Domain, NULL, 0);
            if (Tessellation)
                Draw(Test, Stage, Pick, TRUE);
        }
    }
    IUnknown *const Objects[] = { Layout, Vertex, Hull, Domain, Geometry, Pixel, Code[0], Code[1], Code[2], Code[3], Code[4] };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}

START_TEST(indexed_attributes)
{
    ATTRIBUTES_TEST Test = {};

    if (Init(&Test))
    {
        for (UINT Stage = 0; Stage < PICK_COUNT; Stage++)
            Check(&Test, Stage);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < ATTRIBUTES; Index++)
    {
        if (Test.Views[Index])
            Test.Views[Index]->Release();
        if (Test.Targets[Index])
            Test.Targets[Index]->Release();
    }
    IUnknown *const Objects[] = { Test.Vertices, Test.Constants, Test.Readback, Test.Context, Test.Device };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
}
