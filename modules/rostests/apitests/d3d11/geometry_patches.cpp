/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test geometry shaders that read patches without tessellation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <stdio.h>

#define PATCHES 200
#define MAX_POINTS 32
/* Only a failing run waits this long. */
#define GUARD_MS 10000

static const char Source[] =
    "struct V { float4 p : SV_Position; float id : ID; };\n"
    "struct G { float4 p : SV_Position; float4 d : DATA; };\n"
    "V vs(uint id : SV_VertexID) { V v; v.p = 0; v.id = id; return v; }\n"
    "[maxvertexcount(1)] void gs(InputPatch<V, POINTS> v, uint n : SV_PrimitiveID, inout PointStream<G> s)\n"
    "{\n"
    "    G g; float sum = 0;\n"
    "    for (uint i = 0; i < POINTS; i++) sum += v[i].id;\n"
    "    g.p = 0; g.d = float4(v[0].id, v[POINTS - 1].id, sum, n); s.Append(g);\n"
    "}\n";

static HRESULT Compile(const char *Entry, const char *Target, UINT Points, ID3DBlob **Code)
{
    char Number[8];
    const D3D_SHADER_MACRO Macros[] = { { "POINTS", Number }, { NULL, NULL } };

    sprintf(Number, "%u", Points);
    return D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, Entry, Target, 0, 0, Code, NULL);
}

/* Waits until the GPU has done everything that was asked of it so far. */
static BOOL Finish(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ID3D11DeviceContext4 *Context4 = NULL;
    ID3D11Device5 *Device5 = NULL;
    ID3D11Fence *Fence = NULL;
    BOOL Done = FALSE;

    if (Event && SUCCEEDED(Device->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(&Device5)))
        && SUCCEEDED(Context->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(&Context4)))
        && SUCCEEDED(Device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, reinterpret_cast<void **>(&Fence)))
        && SUCCEEDED(Context4->Signal(Fence, 1)) && SUCCEEDED(Fence->SetEventOnCompletion(1, Event)))
    {
        Context->Flush();
        Done = WaitForSingleObject(Event, GUARD_MS) == WAIT_OBJECT_0 && SUCCEEDED(Device->GetDeviceRemovedReason());
    }
    if (Fence) Fence->Release();
    if (Context4) Context4->Release();
    if (Device5) Device5->Release();
    if (Event) CloseHandle(Event);
    return Done;
}

static void TestPoints(ID3D11Device *Device, ID3D11DeviceContext *Context, UINT Points, BOOL Indexed)
{
    static const D3D11_SO_DECLARATION_ENTRY Entry = { 0, "DATA", 0, 0, 4, 0 };
    static const D3D11_QUERY_DESC Counters = { D3D11_QUERY_PIPELINE_STATISTICS, 0 };
    static const UINT Stride = 16, Offset = 0;
    static FLOAT Data[PATCHES + 1][4], Empty[PATCHES + 1][4];
    static UINT Order[PATCHES * MAX_POINTS];
    const char *Kind = Indexed ? "indexed" : "plain";
    D3D11_BUFFER_DESC Desc = { (PATCHES + 1) * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT, 0, 0, 0 };
    D3D11_BUFFER_DESC IndexDesc = { sizeof(Order), D3D11_USAGE_DEFAULT, D3D11_BIND_INDEX_BUFFER, 0, 0, 0 };
    const D3D11_SUBRESOURCE_DATA IndexData = { Order };
    D3D11_QUERY_DATA_PIPELINE_STATISTICS Statistics = {};
    ID3D11Buffer *Output = NULL, *Staging = NULL, *Index = NULL;
    ID3D11Query *Query = NULL;
    const D3D11_SUBRESOURCE_DATA Initial = { Empty };
    ID3D11GeometryShader *Geometry = NULL;
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11VertexShader *Vertex = NULL;
    ID3DBlob *Code = NULL;
    HRESULT Hr;

    Hr = Compile("vs", "vs_5_0", Points, &Code);
    if (SUCCEEDED(Hr)) Hr = Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Vertex);
    if (Code) Code->Release();
    Code = NULL;
    ok(Hr == S_OK, "%u points: vertex shader: %#lx\n", Points, Hr);
    Hr = Compile("gs", "gs_5_0", Points, &Code);
    if (SUCCEEDED(Hr))
        Hr = Device->CreateGeometryShaderWithStreamOutput(Code->GetBufferPointer(), Code->GetBufferSize(), &Entry, 1, &Stride, 1,
                                                          D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Geometry);
    if (Code) Code->Release();
    ok(Hr == S_OK, "%u points: geometry shader: %#lx\n", Points, Hr);
    Hr = Device->CreateBuffer(&Desc, &Initial, &Output);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (SUCCEEDED(Hr)) Hr = Device->CreateBuffer(&Desc, NULL, &Staging);
    /* The points of every patch in reverse. */
    for (UINT i = 0; i < PATCHES * Points; ++i) Order[i] = i / Points * Points + Points - 1 - i % Points;
    if (SUCCEEDED(Hr)) Hr = Device->CreateBuffer(&IndexDesc, &IndexData, &Index);
    if (SUCCEEDED(Hr)) Hr = Device->CreateQuery(&Counters, &Query);
    ok(Hr == S_OK, "%u points: buffers: %#lx\n", Points, Hr);
    if (!Vertex || !Geometry || !Query)
    {
        if (Query) Query->Release();
        if (Index) Index->Release();
        if (Staging) Staging->Release();
        if (Output) Output->Release();
        if (Geometry) Geometry->Release();
        if (Vertex) Vertex->Release();
        return;
    }

    Context->VSSetShader(Vertex, NULL, 0);
    Context->GSSetShader(Geometry, NULL, 0);
    Context->SOSetTargets(1, &Output, &Offset);
    Context->IASetPrimitiveTopology(static_cast<D3D11_PRIMITIVE_TOPOLOGY>(D3D11_PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST + Points - 1));
    Context->IASetIndexBuffer(Index, DXGI_FORMAT_R32_UINT, 0);
    Context->Begin(Query);
    if (Indexed)
        Context->DrawIndexed(PATCHES * Points, 0, 0);
    else
        Context->Draw(PATCHES * Points, 0);
    Context->End(Query);
    Context->ClearState();
    Context->CopyResource(Staging, Output);
    memset(Data, 0, sizeof(Data));
    Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "%u points: Map: %#lx\n", Points, Hr);
    if (SUCCEEDED(Hr))
    {
        memcpy(Data, Mapped.pData, sizeof(Data));
        Context->Unmap(Staging, 0);
    }
    UINT Wrong = 0, Bad = 0;
    for (UINT Patch = 0; Patch < PATCHES; ++Patch)
    {
        const FLOAT Low = static_cast<FLOAT>(Patch * Points), High = Low + Points - 1, Sum = (Low + High) * Points / 2;

        if (Data[Patch][0] == (Indexed ? High : Low) && Data[Patch][1] == (Indexed ? Low : High) && Data[Patch][2] == Sum
            && Data[Patch][3] == Patch) continue;
        if (!Wrong++) Bad = Patch;
    }
    ok(!Wrong, "%u points, %s: %u wrong patches, patch %u: first %g, last %g, sum %g, number %g\n", Points, Kind, Wrong, Bad,
       Data[Bad][0], Data[Bad][1], Data[Bad][2], Data[Bad][3]);
    ok(!memcmp(Data[PATCHES], Empty[PATCHES], 16), "%u points: more than %u patches\n", Points, PATCHES);
    ok(Finish(Device, Context), "%u points, %s: the drawing never ended\n", Points, Kind);
    Hr = Context->GetData(Query, &Statistics, sizeof(Statistics), 0);
    ok(Hr == S_OK, "%u points, %s: GetData: %#lx\n", Points, Kind, Hr);
    if (Hr == S_OK)
        ok(Statistics.IAVertices == PATCHES * Points && Statistics.IAPrimitives == PATCHES && Statistics.GSInvocations == PATCHES
           && Statistics.GSPrimitives == PATCHES, "%u points, %s: %I64u vertices, %I64u patches, %I64u geometry shaders, %I64u points\n",
           Points, Kind, Statistics.IAVertices, Statistics.IAPrimitives, Statistics.GSInvocations, Statistics.GSPrimitives);
    ok(Device->GetDeviceRemovedReason() == S_OK, "%u points: device removed: %#lx\n", Points, Device->GetDeviceRemovedReason());
    Query->Release();
    Index->Release();
    Staging->Release();
    Output->Release();
    Geometry->Release();
    Vertex->Release();
}

START_TEST(geometry_patches)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static const UINT Sizes[] = { 1, 2, 3, 4, 5, 6, 7, 16, MAX_POINTS };
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr)) Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
    {
        skip("No D3D11 device\n");
        return;
    }
    for (UINT Points : Sizes)
    {
        TestPoints(Device, Context, Points, FALSE);
        TestPoints(Device, Context, Points, TRUE);
    }
    Context->Release();
    Device->Release();
}
