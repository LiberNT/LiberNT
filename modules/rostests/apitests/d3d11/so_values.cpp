/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests who receives the system values that a geometry shader writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define POINTS 8

static const char Source[] =
    "struct O { float4 p : SV_Position; uint2 a : A; uint s : SV_RenderTargetArrayIndex; uint v : SV_ViewportArrayIndex; uint n : SV_PrimitiveID; };\n"
    "uint vs(uint i : SV_VertexID) : I { return i; }\n"
    "[maxvertexcount(1)] void gs(point uint i[1] : I, uint n : SV_PrimitiveID, inout PointStream<O> t)\n"
    "{ O o; o.p = float4(i[0], 2, 3, 4); o.a = i[0] * 7; o.s = i[0] + 100; o.v = i[0] + 200; o.n = n + 300; t.Append(o); }\n"
    "[maxvertexcount(3)] void gsdraw(point uint i[1] : I, uint n : SV_PrimitiveID, inout TriangleStream<O> t)\n"
    "{ O o; o.a = i[0] * 7; o.s = (i[0] * 3) % 8; o.v = (i[0] * 5) % 8; o.n = n * 11 + 300; float x = i[0] / 4.0 - 0.99;\n"
    "  o.p = float4(x, 1, 0, 1); t.Append(o); o.p = float4(x + 0.23, 1, 0, 1); t.Append(o); o.p = float4(x + 0.12, -3, 0, 1); t.Append(o); }\n"
    "uint4 ps(O i) : SV_Target { return uint4(i.a.x, i.s, i.v, i.n); }\n"
    "uint4 psid(O i) : SV_Target { return uint4(1, 2, 3, i.n); }\n";

static const struct
{
    const char *Name;
    UINT Factor, Base;
} Values[] = { { "A", 7, 0 }, { "SV_RenderTargetArrayIndex", 1, 100 }, { "SV_ViewportArrayIndex", 1, 200 }, { "SV_PrimitiveID", 1, 300 } };

static void CheckStream(ID3D11Device *Device, ID3D11DeviceContext *Context, ID3DBlob *Code, UINT Mask)
{
    D3D11_BUFFER_DESC Desc = { POINTS * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT };
    D3D11_SO_DECLARATION_ENTRY Entries[ARRAYSIZE(Values)];
    ID3D11Buffer *Target = NULL, *Staging = NULL, *None = NULL;
    ID3D11GeometryShader *Geometry = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    const UINT Offset = 0;
    UINT Count = 0, Stride;
    HRESULT Hr;

    for (UINT Value = 0; Value < ARRAYSIZE(Values); Value++)
        if (Mask & (1 << Value))
            Entries[Count++] = { 0, Values[Value].Name, 0, 0, 1, 0 };
    Stride = Count * sizeof(UINT);
    Hr = Device->CreateGeometryShaderWithStreamOutput(Code->GetBufferPointer(), Code->GetBufferSize(), Entries, Count, &Stride, 1,
                                                      D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Geometry);
    ok(Hr == S_OK, "values %#x: geometry shader: %#lx\n", Mask, Hr);
    Hr = Device->CreateBuffer(&Desc, NULL, &Target);
    ok(Hr == S_OK, "buffer: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateBuffer(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Geometry && Target && Staging)
    {
        Context->GSSetShader(Geometry, NULL, 0);
        Context->SOSetTargets(1, &Target, &Offset);
        Context->Draw(POINTS, 0);
        Context->SOSetTargets(1, &None, &Offset);
        Context->CopyResource(Staging, Target);
        Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "map: %#lx\n", Hr);
        if (SUCCEEDED(Hr))
        {
            const UINT *Got = (const UINT *)Map.pData;

            for (UINT Point = 0; Point < POINTS; Point++)
                for (UINT Value = 0; Value < ARRAYSIZE(Values); Value++)
                {
                    if (!(Mask & (1 << Value)))
                        continue;
                    ok(*Got == Point * Values[Value].Factor + Values[Value].Base, "values %#x, point %u: %s is %u\n", Mask, Point, Values[Value].Name, *Got);
                    Got++;
                }
            Context->Unmap(Staging, 0);
        }
    }
    DROP(Staging);
    DROP(Target);
    DROP(Geometry);
}

/* Each point lands in its own column and in the slice that the shader chose. */
static void CheckPixels(ID3D11Device *Device, ID3D11DeviceContext *Context, const char *Entry)
{
    const BOOL All = !strcmp(Entry, "ps");
    const UINT Untouched = 77;
    const FLOAT Clear[4] = { (FLOAT)Untouched, (FLOAT)Untouched, (FLOAT)Untouched, (FLOAT)Untouched };
    D3D11_TEXTURE2D_DESC Desc = { POINTS, 1, 1, POINTS, DXGI_FORMAT_R32G32B32A32_UINT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    D3D11_VIEWPORT Viewports[POINTS];
    ID3D11GeometryShader *Geometry = NULL;
    ID3D11PixelShader *Pixel = NULL;
    ID3D11Texture2D *Texture = NULL, *Staging = NULL;
    ID3D11RenderTargetView *View = NULL;
    ID3DBlob *GeometryCode = NULL, *PixelCode = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    HRESULT Hr;

    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "gsdraw", "gs_5_0", 0, 0, &GeometryCode, NULL);
    ok(Hr == S_OK, "gsdraw: %#lx\n", Hr);
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, Entry, "ps_5_0", 0, 0, &PixelCode, NULL);
    ok(Hr == S_OK, "%s: %#lx\n", Entry, Hr);
    if (GeometryCode && PixelCode)
    {
        Hr = Device->CreateGeometryShader(GeometryCode->GetBufferPointer(), GeometryCode->GetBufferSize(), NULL, &Geometry);
        ok(Hr == S_OK, "geometry shader: %#lx\n", Hr);
        Hr = Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(), NULL, &Pixel);
        ok(Hr == S_OK, "pixel shader: %#lx\n", Hr);
    }
    Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
    ok(Hr == S_OK, "target: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateTexture2D(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Texture)
    {
        Hr = Device->CreateRenderTargetView(Texture, NULL, &View);
        ok(Hr == S_OK, "target view: %#lx\n", Hr);
    }
    if (Geometry && Pixel && View && Staging)
    {
        for (UINT Index = 0; Index < POINTS; Index++)
            Viewports[Index] = { 0, 0, POINTS, 1, 0, 1 };
        Context->RSSetViewports(POINTS, Viewports);
        Context->OMSetRenderTargets(1, &View, NULL);
        Context->ClearRenderTargetView(View, Clear);
        Context->GSSetShader(Geometry, NULL, 0);
        Context->PSSetShader(Pixel, NULL, 0);
        Context->Draw(POINTS, 0);
        Context->CopyResource(Staging, Texture);
        for (UINT Slice = 0; Slice < POINTS; Slice++)
        {
            Hr = Context->Map(Staging, Slice, D3D11_MAP_READ, 0, &Map);
            ok(Hr == S_OK, "map: %#lx\n", Hr);
            if (FAILED(Hr))
                break;
            for (UINT Point = 0; Point < POINTS; Point++)
            {
                const UINT *Got = (const UINT *)Map.pData + Point * 4;
                UINT Expected[4] = { Point * 7, Point * 3 % 8, Point * 5 % 8, Point * 11 + 300 };

                if (!All)
                {
                    Expected[0] = 1;
                    Expected[1] = 2;
                    Expected[2] = 3;
                }
                if (Point * 3 % 8 != Slice)
                    Expected[0] = Expected[1] = Expected[2] = Expected[3] = Untouched;
                ok(!memcmp(Got, Expected, sizeof(Expected)), "%s, slice %u, point %u: %u %u %u %u\n", Entry, Slice, Point, Got[0], Got[1], Got[2], Got[3]);
            }
            Context->Unmap(Staging, Slice);
        }
    }
    DROP(View);
    DROP(Staging);
    DROP(Texture);
    DROP(Pixel);
    DROP(Geometry);
    DROP(PixelCode);
    DROP(GeometryCode);
}

START_TEST(so_values)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11VertexShader *Vertex = NULL;
    ID3DBlob *VertexCode = NULL, *GeometryCode = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "vs", "vs_5_0", 0, 0, &VertexCode, NULL);
    ok(Hr == S_OK, "vs: %#lx\n", Hr);
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "gs", "gs_5_0", 0, 0, &GeometryCode, NULL);
    ok(Hr == S_OK, "gs: %#lx\n", Hr);
    if (VertexCode && GeometryCode)
    {
        Hr = Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), NULL, &Vertex);
        ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
        Context->VSSetShader(Vertex, NULL, 0);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        for (UINT Mask = 1; Mask < 1 << ARRAYSIZE(Values); Mask++)
            CheckStream(Device, Context, GeometryCode, Mask);
        CheckPixels(Device, Context, "ps");
        CheckPixels(Device, Context, "psid");
    }
    DROP(GeometryCode);
    DROP(VertexCode);
    DROP(Vertex);
    DROP(Context);
    DROP(Device);
}
