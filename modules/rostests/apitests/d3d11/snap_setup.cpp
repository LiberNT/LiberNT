/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that interpolation starts from the vertex positions snapped to 1/256 pixel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define TILE 8
#define TILES 16
#define SIZE (TILE * TILES)
#define SHAPES (TILES * TILES)
#define UNTOUCHED -1000.0f
#define ALLOWED 2e-5

struct CORNER
{
    FLOAT Position[4];
    FLOAT Flat, Deep;
};

struct SNAPPED
{
    double X, Y, Z, W, Flat, Deep;
};

static const char Source[] =
    "struct v { float4 p : POSITION; float a : A; float b : B; };\n"
    "struct f { float4 p : SV_Position; noperspective float a : A; float b : B; };\n"
    "f vs(v i) { f o; o.p = i.p; o.a = i.a; o.b = i.b; return o; }\n"
    "float4 ps(f i) : SV_Target { return float4(i.a, i.b, i.p.z, i.p.w); }\n";

static UINT Random(UINT &State)
{
    State = State * 1103515245 + 12345;
    return State >> 8;
}

/* The corner lies up to 0.4 units away from the grid, so that there is only one way to snap it. */
static void MakeCorner(UINT &State, UINT Shape, CORNER &Corner, SNAPPED &Snapped)
{
    const double TileX = Shape % TILES * TILE, TileY = Shape / TILES * TILE;
    const double OffX = ((int)(Random(State) % 801) - 400) / 1000.0, OffY = ((int)(Random(State) % 801) - 400) / 1000.0;
    const double X = TileX + (128 + Random(State) % (TILE * 256 - 256)) / 256.0, Y = TileY + (128 + Random(State) % (TILE * 256 - 256)) / 256.0;

    Snapped.X = X;
    Snapped.Y = Y;
    Snapped.W = 1.0 + (Random(State) % 8) / 4.0;
    Snapped.Z = (Random(State) % 65) / 64.0;
    Snapped.Flat = (Random(State) % 65) / 64.0;
    Snapped.Deep = (Random(State) % 65) / 64.0;
    Corner.Position[0] = (FLOAT)(((X + OffX / 256) / (SIZE / 2) - 1) * Snapped.W);
    Corner.Position[1] = (FLOAT)((1 - (Y + OffY / 256) / (SIZE / 2)) * Snapped.W);
    Corner.Position[2] = (FLOAT)(Snapped.Z * Snapped.W);
    Corner.Position[3] = (FLOAT)Snapped.W;
    Corner.Flat = (FLOAT)Snapped.Flat;
    Corner.Deep = (FLOAT)Snapped.Deep;
}

static double Area(const SNAPPED *Corners)
{
    return (Corners[1].X - Corners[0].X) * (Corners[2].Y - Corners[0].Y) - (Corners[2].X - Corners[0].X) * (Corners[1].Y - Corners[0].Y);
}

static BOOL Usable(const SNAPPED *Corners, UINT Count)
{
    if (Count == 2)
        return max(fabs(Corners[1].X - Corners[0].X), fabs(Corners[1].Y - Corners[0].Y)) >= 3;
    return fabs(Area(Corners)) >= 8;
}

static void Weigh(const SNAPPED *Corners, UINT Count, double X, double Y, double *Weights)
{
    if (Count == 2)
    {
        const double DX = Corners[1].X - Corners[0].X, DY = Corners[1].Y - Corners[0].Y;

        Weights[1] = fabs(DY) > fabs(DX) ? (Y - Corners[0].Y) / DY : (X - Corners[0].X) / DX;
        Weights[0] = 1 - Weights[1];
        return;
    }
    Weights[1] = ((X - Corners[0].X) * (Corners[2].Y - Corners[0].Y) - (Corners[2].X - Corners[0].X) * (Y - Corners[0].Y)) / Area(Corners);
    Weights[2] = ((Corners[1].X - Corners[0].X) * (Y - Corners[0].Y) - (X - Corners[0].X) * (Corners[1].Y - Corners[0].Y)) / Area(Corners);
    Weights[0] = 1 - Weights[1] - Weights[2];
}

static void CheckShapes(const SNAPPED *Corners, UINT Count, const D3D11_MAPPED_SUBRESOURCE &Map)
{
    static const char *const Names[] = { "linear attribute", "perspective attribute", "depth", "w" };
    UINT Wrong[4] = {}, Lit = 0;
    double Worst[4] = {};

    for (UINT Y = 0; Y < SIZE; Y++)
        for (UINT X = 0; X < SIZE; X++)
        {
            const SNAPPED *Shape = Corners + (Y / TILE * TILES + X / TILE) * Count;
            const FLOAT *Texel = (const FLOAT *)((const BYTE *)Map.pData + Y * Map.RowPitch) + X * 4;
            double Weights[3] = {}, Expected[4] = {};

            if (Texel[0] == UNTOUCHED)
                continue;
            Lit++;
            Weigh(Shape, Count, X + 0.5, Y + 0.5, Weights);
            for (UINT Corner = 0; Corner < Count; Corner++)
            {
                Expected[0] += Weights[Corner] * Shape[Corner].Flat;
                Expected[1] += Weights[Corner] * Shape[Corner].Deep / Shape[Corner].W;
                Expected[2] += Weights[Corner] * Shape[Corner].Z;
                Expected[3] += Weights[Corner] / Shape[Corner].W;
            }
            Expected[3] = 1 / Expected[3];
            Expected[1] *= Expected[3];
            for (UINT Value = 0; Value < 4; Value++)
            {
                const double Off = fabs(Texel[Value] - Expected[Value]) / (Value == 3 ? Expected[3] : 1);

                if (!(Off <= ALLOWED))
                    Wrong[Value]++;
                if (!(Off <= Worst[Value]))
                    Worst[Value] = Off;
            }
        }
    ok(Lit > SHAPES, "%u corners: only %u pixels are lit\n", Count, Lit);
    for (UINT Value = 0; Value < 4; Value++)
        ok(!Wrong[Value], "%u corners, %s: %u of %u pixels are wrong, by up to %g\n", Count, Names[Value], Wrong[Value], Lit, Worst[Value]);
}

START_TEST(snap_setup)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static const D3D11_INPUT_ELEMENT_DESC Elements[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "A", 0, DXGI_FORMAT_R32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "B", 0, DXGI_FORMAT_R32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    static CORNER Vertices[SHAPES * 3];
    static SNAPPED Corners[SHAPES * 3];
    const D3D11_BUFFER_DESC BufferDesc = { sizeof(Vertices), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER };
    const D3D11_VIEWPORT Viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const FLOAT Untouched[4] = { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED };
    const UINT Stride = sizeof(CORNER), Offset = 0;
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    D3D11_RASTERIZER_DESC RasterDesc = { D3D11_FILL_SOLID, D3D11_CULL_NONE };
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3DBlob *VertexCode = NULL, *PixelCode = NULL;
    ID3D11VertexShader *Vertex = NULL;
    ID3D11PixelShader *Pixel = NULL;
    ID3D11InputLayout *Layout = NULL;
    ID3D11RasterizerState *Raster = NULL;
    ID3D11Buffer *Buffer = NULL;
    ID3D11Texture2D *Texture = NULL, *Staging = NULL;
    ID3D11RenderTargetView *Target = NULL;
    UINT State = 20261213;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "vs", "vs_4_0", 0, 0, &VertexCode, NULL);
    ok(Hr == S_OK, "vs: %#lx\n", Hr);
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "ps", "ps_4_0", 0, 0, &PixelCode, NULL);
    ok(Hr == S_OK, "ps: %#lx\n", Hr);
    if (VertexCode && PixelCode)
    {
        Hr = Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), NULL, &Vertex);
        ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
        Hr = Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(), NULL, &Pixel);
        ok(Hr == S_OK, "pixel shader: %#lx\n", Hr);
        Hr = Device->CreateInputLayout(Elements, ARRAYSIZE(Elements), VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), &Layout);
        ok(Hr == S_OK, "input layout: %#lx\n", Hr);
    }
    RasterDesc.DepthClipEnable = TRUE;
    Hr = Device->CreateRasterizerState(&RasterDesc, &Raster);
    ok(Hr == S_OK, "rasterizer state: %#lx\n", Hr);
    Hr = Device->CreateBuffer(&BufferDesc, NULL, &Buffer);
    ok(Hr == S_OK, "buffer: %#lx\n", Hr);
    Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
    ok(Hr == S_OK, "target: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateTexture2D(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Texture)
    {
        Hr = Device->CreateRenderTargetView(Texture, NULL, &Target);
        ok(Hr == S_OK, "target view: %#lx\n", Hr);
    }
    if (Vertex && Pixel && Layout && Raster && Buffer && Staging && Target)
    {
        Context->OMSetRenderTargets(1, &Target, NULL);
        Context->RSSetViewports(1, &Viewport);
        Context->RSSetState(Raster);
        Context->VSSetShader(Vertex, NULL, 0);
        Context->PSSetShader(Pixel, NULL, 0);
        Context->IASetInputLayout(Layout);
        Context->IASetVertexBuffers(0, 1, &Buffer, &Stride, &Offset);
        for (UINT Count = 3; Count >= 2; Count--)
        {
            D3D11_MAPPED_SUBRESOURCE Map = {};

            for (UINT Shape = 0; Shape < SHAPES; Shape++)
                do
                {
                    for (UINT Corner = 0; Corner < Count; Corner++)
                        MakeCorner(State, Shape, Vertices[Shape * Count + Corner], Corners[Shape * Count + Corner]);
                } while (!Usable(Corners + Shape * Count, Count));
            Context->UpdateSubresource(Buffer, 0, NULL, Vertices, 0, 0);
            Context->ClearRenderTargetView(Target, Untouched);
            Context->IASetPrimitiveTopology(Count == 3 ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
            Context->Draw(Count * SHAPES, 0);
            Context->CopyResource(Staging, Texture);
            Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
            ok(Hr == S_OK, "map: %#lx\n", Hr);
            if (FAILED(Hr))
                continue;
            CheckShapes(Corners, Count, Map);
            Context->Unmap(Staging, 0);
        }
    }
    DROP(Target);
    DROP(Staging);
    DROP(Texture);
    DROP(Buffer);
    DROP(Raster);
    DROP(Layout);
    DROP(Pixel);
    DROP(Vertex);
    DROP(PixelCode);
    DROP(VertexCode);
    DROP(Context);
    DROP(Device);
}
