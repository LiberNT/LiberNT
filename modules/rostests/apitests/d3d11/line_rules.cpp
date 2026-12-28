/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the pixels an aliased line covers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define UNIT 256
#define TILE 32
#define TILES 32
#define SIZE (TILE * TILES)
#define LINES (TILES * TILES)

struct POINT88
{
    int X, Y;
};

struct LINE88
{
    POINT88 From, To;
};

/* A bound on the part of a line inside a half plane, as the fraction Top / Bottom with Bottom > 0. */
struct BOUND
{
    LONGLONG Top, Bottom;
    BOOL Closed;
};

static const char Source[] =
    "float4 vs(float2 p : POSITION) : SV_Position { return float4(p, 0.5, 1); }\n"
    "float4 ps() : SV_Target { return 1; }\n";

static int CompareBounds(const BOUND &A, const BOUND &B)
{
    const LONGLONG Left = A.Top * B.Bottom, Right = B.Top * A.Bottom;

    return Left < Right ? -1 : Left > Right;
}

/* The diamond around a pixel centre holds its two lower edges and the corner between them, and the right corner for a
 * line that is closer to vertical. */
static BOOL InDiamond(int X, int Y, BOOL Vertical)
{
    const int Half = UNIT / 2;

    if (Vertical && X == Half && !Y)
        return TRUE;
    return X + Y <= Half && Y - X <= Half && X - Y < Half && -X - Y < Half;
}

/* A line lights the pixels whose diamond it leaves on its way from its first to its second point. */
static BOOL Crosses(int X0, int Y0, int X1, int Y1, BOOL Vertical)
{
    const int Half = UNIT / 2, DX = X1 - X0, DY = Y1 - Y0;
    static const struct { int X, Y; BOOL Closed; } Edges[] = { { 1, 1, TRUE }, { -1, 1, TRUE }, { 1, -1, FALSE }, { -1, -1, FALSE } };
    BOUND Low = { 0, 1, TRUE }, High = { 1, 1, TRUE };

    if (InDiamond(X1, Y1, Vertical))
        return FALSE;
    if (Vertical && (LONGLONG)(Half - X0) * DY == (LONGLONG)-Y0 * DX && min(Y0, Y1) <= 0 && max(Y0, Y1) >= 0)
        return TRUE;
    for (UINT Edge = 0; Edge < ARRAYSIZE(Edges); Edge++)
    {
        const LONGLONG Distance = Half - (Edges[Edge].X * X0 + Edges[Edge].Y * Y0), Speed = Edges[Edge].X * DX + Edges[Edge].Y * DY;
        BOUND Crossing = { Speed > 0 ? Distance : -Distance, Speed > 0 ? Speed : -Speed, Edges[Edge].Closed };

        if (!Speed)
        {
            if (Distance < 0 || (!Distance && !Edges[Edge].Closed))
                return FALSE;
            continue;
        }
        BOUND &Limit = Speed > 0 ? High : Low;
        const int Order = CompareBounds(Crossing, Limit) * (Speed > 0 ? 1 : -1);

        if (Order < 0)
            Limit = Crossing;
        else if (!Order)
            Limit.Closed = Limit.Closed && Crossing.Closed;
    }
    const int Order = CompareBounds(Low, High);

    return Order < 0 || (!Order && Low.Closed && High.Closed);
}

/* Nothing is expected where the line only touches a diamond's corner or edge, nor of the pixel whose diamond holds its
 * second point: implementations resolve both differently. */
static BOOL LineCovers(const LINE88 &Line, int PixelX, int PixelY, BOOL &Open)
{
    const int Half = UNIT / 2, CentreX = PixelX * UNIT + Half, CentreY = PixelY * UNIT + Half;
    const int X0 = Line.From.X - CentreX, Y0 = Line.From.Y - CentreY, X1 = Line.To.X - CentreX, Y1 = Line.To.Y - CentreY;
    const BOOL Covered = Crosses(X0, Y0, X1, Y1, FALSE);

    Open = abs(X1) + abs(Y1) <= Half || Crosses(X0, Y0, X1, Y1, TRUE) != Covered || Crosses(-X0, -Y0, -X1, -Y1, FALSE) != Covered
           || Crosses(-X0, -Y0, -X1, -Y1, TRUE) != Covered;
    return Covered;
}

static UINT Random(UINT &State)
{
    State = State * 1103515245 + 12345;
    return State >> 8;
}

static POINT88 RandomPoint(UINT &State, UINT Grid)
{
    POINT88 Point;

    Point.X = (2 * UNIT + Random(State) % ((TILE - 4) * UNIT)) / Grid * Grid;
    Point.Y = (2 * UNIT + Random(State) % ((TILE - 4) * UNIT)) / Grid * Grid;
    return Point;
}

static void FillLines(LINE88 *Lines, UINT Kind, UINT &State)
{
    for (UINT Index = 0; Index < LINES; Index++)
    {
        LINE88 &Line = Lines[Index];

        do
        {
            /* Any direction, ends on diamond corners and edges, short lines, and lines near an axis or a diagonal. */
            Line.From = RandomPoint(State, Kind == 1 ? UNIT / 2 : Kind == 2 ? UNIT / 4 : 1);
            Line.To = RandomPoint(State, Kind == 1 ? UNIT / 2 : Kind == 2 ? UNIT / 4 : 1);
            if (Kind == 3)
            {
                Line.To.X = Line.From.X + (int)(Random(State) % (2 * UNIT)) - UNIT;
                Line.To.Y = Line.From.Y + (int)(Random(State) % (2 * UNIT)) - UNIT;
            }
            else if (Kind == 4 && (Index & 1))
                Line.To.Y = Line.From.Y + (int)(Random(State) % 9) - 4;
            else if (Kind == 4)
                Line.To.X = Line.From.X + (int)(Random(State) % 9) - 4;
            else if (Kind == 5)
            {
                const int Length = (int)(Random(State) % (8 * UNIT)) + 1;

                Line.From.X = Line.From.X / 2 + 8 * UNIT;
                Line.From.Y = Line.From.Y / 2 + 8 * UNIT;
                Line.To.X = Line.From.X + (Index & 1 ? Length : -Length) + (int)(Random(State) % 3) - 1;
                Line.To.Y = Line.From.Y + (Index & 2 ? Length : -Length);
            }
        } while (Line.From.X == Line.To.X && Line.From.Y == Line.To.Y);
    }
}

static void CheckLines(const LINE88 *Lines, UINT Kind, const D3D11_MAPPED_SUBRESOURCE &Map)
{
    UINT Wrong = 0;

    for (UINT Index = 0; Index < LINES; Index++)
    {
        const LINE88 &Line = Lines[Index];
        const BYTE *Tile = (const BYTE *)Map.pData + Index / TILES * TILE * Map.RowPitch + Index % TILES * TILE;

        for (int Y = 0; Y < TILE; Y++)
            for (int X = 0; X < TILE; X++)
            {
                BOOL Open;
                const BOOL Lit = Tile[Y * Map.RowPitch + X] != 0, Expected = LineCovers(Line, X, Y, Open);

                if (!Open && Lit != Expected && ++Wrong <= 12)
                    trace("kind %u, line %u (%d,%d)-(%d,%d) in 1/256 pixel: pixel %d,%d is %s\n", Kind, Index, Line.From.X, Line.From.Y,
                          Line.To.X, Line.To.Y, X, Y, Lit ? "lit" : "missing");
            }
    }
    ok(!Wrong, "kind %u: %u pixels are wrong\n", Kind, Wrong);
}

START_TEST(line_rules)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static const D3D11_INPUT_ELEMENT_DESC Element = { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    static LINE88 Lines[LINES];
    static float Vertices[LINES][2][2];
    const D3D11_BUFFER_DESC BufferDesc = { sizeof(Vertices), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER };
    const D3D11_VIEWPORT Viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const UINT Stride = sizeof(Vertices[0][0]), Offset = 0;
    const FLOAT Black[4] = {};
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3DBlob *VertexCode = NULL, *PixelCode = NULL;
    ID3D11VertexShader *Vertex = NULL;
    ID3D11PixelShader *Pixel = NULL;
    ID3D11InputLayout *Layout = NULL;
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
        Hr = Device->CreateInputLayout(&Element, 1, VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), &Layout);
        ok(Hr == S_OK, "input layout: %#lx\n", Hr);
    }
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
    if (Vertex && Pixel && Layout && Buffer && Staging && Target)
    {
        Context->OMSetRenderTargets(1, &Target, NULL);
        Context->RSSetViewports(1, &Viewport);
        Context->VSSetShader(Vertex, NULL, 0);
        Context->PSSetShader(Pixel, NULL, 0);
        Context->IASetInputLayout(Layout);
        Context->IASetVertexBuffers(0, 1, &Buffer, &Stride, &Offset);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        for (UINT Kind = 0; Kind < 6; Kind++)
        {
            D3D11_MAPPED_SUBRESOURCE Map = {};

            FillLines(Lines, Kind, State);
            for (UINT Index = 0; Index < LINES; Index++)
                for (UINT End = 0; End < 2; End++)
                {
                    const POINT88 &Point = End ? Lines[Index].To : Lines[Index].From;

                    /* Every position is a multiple of 1/256 pixel, which stays exact through the viewport. */
                    Vertices[Index][End][0] = (Point.X + (int)(Index % TILES * TILE * UNIT)) / (SIZE / 2.0f * UNIT) - 1;
                    Vertices[Index][End][1] = 1 - (Point.Y + (int)(Index / TILES * TILE * UNIT)) / (SIZE / 2.0f * UNIT);
                }
            Context->UpdateSubresource(Buffer, 0, NULL, Vertices, 0, 0);
            Context->ClearRenderTargetView(Target, Black);
            Context->Draw(2 * LINES, 0);
            Context->CopyResource(Staging, Texture);
            Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
            ok(Hr == S_OK, "map: %#lx\n", Hr);
            if (FAILED(Hr))
                continue;
            CheckLines(Lines, Kind, Map);
            Context->Unmap(Staging, 0);
        }
    }
    DROP(Target);
    DROP(Staging);
    DROP(Texture);
    DROP(Buffer);
    DROP(Layout);
    DROP(Pixel);
    DROP(Vertex);
    DROP(PixelCode);
    DROP(VertexCode);
    DROP(Context);
    DROP(Device);
}
