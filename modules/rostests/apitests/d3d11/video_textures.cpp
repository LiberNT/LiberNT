/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for creating every reported 2D format and for the contents of NV12 and YUY2 textures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define WIDTH 36u
#define HEIGHT 20u
#define PITCH 80u
#define check_hr(Call, Expected, ...) do { HRESULT Hr_ = (Call); ok(Hr_ == (Expected), __VA_ARGS__); \
    if (Hr_ != (Expected)) trace("  returned %#lx\n", Hr_); } while (0)
#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)

struct VIDEO_SETUP
{
    ID3D11Device1 *Device;
    ID3D11DeviceContext1 *Immediate, *Deferred;
    BOOL Emulated;
};

struct LAYOUT
{
    DXGI_FORMAT Format;
    UINT RowBytes, Rows, PixelBytes;
};

static const LAYOUT Nv12 = { DXGI_FORMAT_NV12, WIDTH, HEIGHT * 3 / 2, 1 };
static const LAYOUT Yuy2 = { DXGI_FORMAT_YUY2, WIDTH * 2, HEIGHT, 2 };

static const char ReadSource[] =
    "Texture2D<float4> Source : register(t0);\n"
    "RWByteAddressBuffer Out : register(u0);\n"
    "[numthreads(1, 1, 1)] void main()\n"
    "{\n"
    "    uint w, h;\n"
    "    Source.GetDimensions(w, h);\n"
    "    Out.Store2(0, uint2(w, h));\n"
    "    for (uint y = 0; y < 20; ++y)\n"
    "        for (uint x = 0; x < 36; ++x)\n"
    "        {\n"
    "            uint4 c = (uint4)(Source.Load(int3(x, y, 0)) * 255 + 0.5);\n"
    "            Out.Store(8 + (y * 36 + x) * 4, c.x | c.y << 8 | c.z << 16 | c.w << 24);\n"
    "        }\n"
    "}\n";

static const char DrawSource[] =
    "float4 vs(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0.5, 1); }\n"
    "float4 ps(float4 p : SV_Position) : SV_Target { uint2 at = (uint2)p.xy; return float4(at.x * 3 + at.y, at.x + at.y * 5, 0, 0) / 255; }\n";

static ID3D11Texture2D *CreateTexture(VIDEO_SETUP &S, const LAYOUT &Layout, UINT Layers, D3D11_USAGE Usage, UINT Bind, const BYTE *Data,
                                      UINT SlicePitch = 0)
{
    D3D11_TEXTURE2D_DESC Desc = { WIDTH, HEIGHT, 1, Layers, Layout.Format, { 1 }, Usage, Bind };
    D3D11_SUBRESOURCE_DATA Initial[2] = {};
    ID3D11Texture2D *Texture = NULL;
    UINT Layer;

    for (Layer = 0; Layer < Layers; Layer++)
    {
        Initial[Layer].pSysMem = Data + Layer * PITCH * Layout.Rows;
        Initial[Layer].SysMemPitch = PITCH;
        Initial[Layer].SysMemSlicePitch = SlicePitch;
    }
    Desc.CPUAccessFlags = Usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE
                          : Usage == D3D11_USAGE_STAGING ? D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE : 0;
    check_hr(S.Device->CreateTexture2D(&Desc, Data ? Initial : NULL, &Texture), S_OK, "format %u: usage %u, bind %#x, %u layers\n", Layout.Format,
             Usage, Bind, Layers);
    return Texture;
}

static UINT CountWrong(const BYTE *Data, UINT Pitch, const BYTE *Wanted, const LAYOUT &Layout, UINT Rows = ~0u)
{
    UINT X, Y, Wrong = 0;

    for (Y = 0; Y < min(Rows, Layout.Rows); Y++)
        for (X = 0; X < Layout.RowBytes; X++)
            Wrong += Data[Y * Pitch + X] != Wanted[Y * PITCH + X];
    return Wrong;
}

static void CheckContents(VIDEO_SETUP &S, ID3D11Texture2D *Texture, UINT Layers, const LAYOUT &Layout, const BYTE *Wanted, const char *What, UINT Index,
                          UINT LastRows = ~0u)
{
    ID3D11Texture2D *Staging = CreateTexture(S, Layout, Layers, D3D11_USAGE_STAGING, 0, NULL);
    UINT Layer;

    if (!Staging)
        return;
    S.Immediate->CopyResource(Staging, Texture);
    for (Layer = 0; Layer < Layers; Layer++)
    {
        D3D11_MAPPED_SUBRESOURCE Map = {};

        check_hr(S.Immediate->Map(Staging, Layer, D3D11_MAP_READ, 0, &Map), S_OK, "format %u: %s %u, map layer %u\n", Layout.Format, What, Index, Layer);
        if (!Map.pData)
            continue;
        ok(Map.RowPitch >= Layout.RowBytes, "format %u: row pitch %u\n", Layout.Format, Map.RowPitch);
        const UINT Wrong = CountWrong((const BYTE *)Map.pData, Map.RowPitch, Wanted + Layer * PITCH * Layout.Rows, Layout, Layer + 1 == Layers ? LastRows : ~0u);
        ok(!Wrong, "format %u: %s %u, layer %u: %u bytes are wrong\n", Layout.Format, What, Index, Layer, Wrong);
        S.Immediate->Unmap(Staging, Layer);
    }
    DROP(Staging);
}

static void Fill(BYTE *Data, UINT Layers, const LAYOUT &Layout, UINT Seed)
{
    UINT Index;

    for (Index = 0; Index < Layers * PITCH * Layout.Rows; Index++)
        Data[Index] = (BYTE)(Index * 7 + Index / 83 + Seed);
}

/* Place a box of a source image into the expected image, plane by plane. */
static void Place(BYTE *Wanted, const BYTE *Source, const LAYOUT &Layout, const D3D11_BOX &Box, UINT DstX, UINT DstY, UINT SrcX, UINT SrcY,
                  UINT SourceRows)
{
    const UINT Width = (Box.right - Box.left) * Layout.PixelBytes, Height = Box.bottom - Box.top;
    UINT Y;

    for (Y = 0; Y < Height; Y++)
        memcpy(Wanted + (DstY + Y) * PITCH + DstX * Layout.PixelBytes, Source + (SrcY + Y) * PITCH + SrcX * Layout.PixelBytes, Width);
    for (Y = 0; Layout.Format == DXGI_FORMAT_NV12 && Y < Height / 2; Y++)
        memcpy(Wanted + (HEIGHT + DstY / 2 + Y) * PITCH + DstX, Source + (SourceRows + SrcY / 2 + Y) * PITCH + SrcX, Width);
}

static void Submit(VIDEO_SETUP &S, BOOL Deferred)
{
    ID3D11CommandList *List = NULL;

    if (!Deferred)
        return;
    check_hr(S.Deferred->FinishCommandList(FALSE, &List), S_OK, "finish\n");
    if (List)
        S.Immediate->ExecuteCommandList(List, FALSE);
    DROP(List);
}

static void TestContents(VIDEO_SETUP &S, const LAYOUT &Layout)
{
    static const D3D11_BOX Boxes[] = { { 4, 2, 0, 20, 14, 1 }, { 0, 0, 0, WIDTH, HEIGHT, 1 }, { 30, 16, 0, 36, 20, 1 } };
    static const D3D11_BOX Odd = { 3, 2, 0, 20, 14, 1 }, OddRows = { 4, 3, 0, 20, 13, 1 };
    static BYTE First[2 * PITCH * HEIGHT * 2], Second[PITCH * HEIGHT * 2], Wanted[sizeof(First)];
    const UINT LayerBytes = PITCH * Layout.Rows;
    ID3D11Texture2D *Texture;
    D3D11_MAPPED_SUBRESOURCE Map;
    UINT Index, Way, Y;

    Fill(First, 2, Layout, 0);
    Fill(Second, 1, Layout, 101);
    for (Index = 0; Index < 3; Index++)
    {
        const UINT SlicePitch = Index == 1 ? LayerBytes : Index ? PITCH * HEIGHT : 0;

        if ((Texture = CreateTexture(S, Layout, 2, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, First, SlicePitch)))
            CheckContents(S, Texture, 2, Layout, First, "initial data", Index);
        DROP(Texture);
    }

    for (Index = 0; Index <= ARRAYSIZE(Boxes); Index++)
    {
        const D3D11_BOX *Box = Index ? &Boxes[Index - 1] : NULL, &Area = Index ? Boxes[Index - 1] : Boxes[1];

        for (Way = 0; Way < 4; Way++)
        {
            ID3D11DeviceContext1 *Context = Way & 1 ? S.Deferred : S.Immediate;

            if (!(Texture = CreateTexture(S, Layout, 2, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, First)))
                continue;
            memcpy(Wanted, First, sizeof(Wanted));
            Place(Wanted + LayerBytes, Second, Layout, Area, Area.left, Area.top, 0, 0, Area.bottom - Area.top);
            /* Without command lists of the driver, the deferred UpdateSubresource reads at the offset of the box; step back to it, as applications do. */
            const UINT Back = Way == 1 && Box && S.Emulated ? Box->top * PITCH + Box->left * Layout.PixelBytes : 0;
            if (Way & 2)
                Context->UpdateSubresource1(Texture, 1, Box, Second, PITCH, 0, 0);
            else
                Context->UpdateSubresource(Texture, 1, Box, Second - Back, PITCH, 0);
            Submit(S, Way & 1);
            /* Command lists of the driver leave the second plane of a later layer undefined on Windows 11. */
            CheckContents(S, Texture, 2, Layout, Wanted, "update", Index * 4 + Way,
                          Way & 1 && !S.Emulated && Layout.Format == DXGI_FORMAT_NV12 ? HEIGHT : ~0u);
            DROP(Texture);
        }
        /* The depth pitch has no meaning for a 2D texture. */
        for (Way = 0; Way < 2; Way++)
        {
            if (!(Texture = CreateTexture(S, Layout, 2, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, First)))
                continue;
            memcpy(Wanted, First, sizeof(Wanted));
            Place(Wanted + LayerBytes, Second, Layout, Area, Area.left, Area.top, 0, 0, Area.bottom - Area.top);
            S.Immediate->UpdateSubresource(Texture, 1, Box, Second, PITCH, Way ? PITCH * (Area.bottom - Area.top) : LayerBytes);
            CheckContents(S, Texture, 2, Layout, Wanted, "update with a depth pitch", Index * 2 + Way);
            DROP(Texture);
        }
        for (Way = 0; Way < 2; Way++)
        {
            if (!(Texture = CreateTexture(S, Layout, 2, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, First)))
                continue;
            memcpy(Wanted, First, sizeof(Wanted));
            Place(Wanted + LayerBytes, First, Layout, Area, Index == 1 ? 8 : 0, Index == 1 ? 6 : 0, Area.left, Area.top, HEIGHT);
            (Way ? S.Deferred : S.Immediate)->CopySubresourceRegion(Texture, 1, Index == 1 ? 8 : 0, Index == 1 ? 6 : 0, 0, Texture, 0, Box);
            Submit(S, Way);
            CheckContents(S, Texture, 2, Layout, Wanted, "copy", Index * 2 + Way);
            DROP(Texture);
        }
    }

    if ((Texture = CreateTexture(S, Layout, 2, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, First)))
    {
        S.Immediate->UpdateSubresource(Texture, 1, &Odd, Second, PITCH, 0);
        S.Immediate->CopySubresourceRegion(Texture, 1, 0, 0, 0, Texture, 0, &Odd);
        S.Immediate->CopySubresourceRegion(Texture, 1, 1, 0, 0, Texture, 0, &Boxes[0]);
        CheckContents(S, Texture, 2, Layout, First, "odd box", 0);
        S.Immediate->UpdateSubresource(Texture, 1, &OddRows, Second, PITCH, 0);
        memcpy(Wanted, First, sizeof(Wanted));
        if (Layout.Format != DXGI_FORMAT_NV12)
            Place(Wanted + LayerBytes, Second, Layout, OddRows, OddRows.left, OddRows.top, 0, 0, OddRows.bottom - OddRows.top);
        CheckContents(S, Texture, 2, Layout, Wanted, "odd rows", 0);
    }
    DROP(Texture);

    for (Way = 0; Way < 2; Way++)
    {
        ID3D11DeviceContext1 *Context = Way ? S.Deferred : S.Immediate;

        if (!(Texture = CreateTexture(S, Layout, 1, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, First)))
            continue;
        CheckContents(S, Texture, 1, Layout, First, "dynamic data", Way);
        Map.pData = NULL;
        check_hr(Context->Map(Texture, 0, D3D11_MAP_WRITE_DISCARD, 0, &Map), S_OK, "format %u: discard\n", Layout.Format);
        if (Map.pData)
        {
            /* A driver with its own command lists may map only the first plane there. */
            const UINT Rows = Way && !S.Emulated ? HEIGHT : Layout.Rows;

            for (Y = 0; Y < Rows; Y++)
                memcpy((BYTE *)Map.pData + Y * Map.RowPitch, Second + Y * PITCH, Layout.RowBytes);
            Context->Unmap(Texture, 0);
        }
        Submit(S, Way);
        /* Windows 11 leaves undefined contents after a deferred discard of NV12. */
        if (!Way || Layout.Format != DXGI_FORMAT_NV12)
            CheckContents(S, Texture, 1, Layout, Second, "discard map", Way);
        DROP(Texture);
    }

    if ((Texture = CreateTexture(S, Layout, 1, D3D11_USAGE_STAGING, 0, First)))
    {
        memcpy(Wanted, First, LayerBytes);
        Map.pData = NULL;
        check_hr(S.Immediate->Map(Texture, 0, D3D11_MAP_READ_WRITE, 0, &Map), S_OK, "format %u: staging\n", Layout.Format);
        if (Map.pData)
        {
            ok(Map.DepthPitch == Map.RowPitch * HEIGHT || Map.DepthPitch == Map.RowPitch * Layout.Rows, "format %u: depth pitch %u, row pitch %u\n", Layout.Format, Map.DepthPitch, Map.RowPitch);
            ok(CountWrong((const BYTE *)Map.pData, Map.RowPitch, First, Layout) == 0, "format %u: staging data are wrong\n", Layout.Format);
            ((BYTE *)Map.pData)[Map.RowPitch * 3 + 5] = Wanted[PITCH * 3 + 5] = 0xa5;
            ((BYTE *)Map.pData)[Map.RowPitch * (Layout.Rows - 2) + 7] = Wanted[PITCH * (Layout.Rows - 2) + 7] = 0x5a;
            S.Immediate->Unmap(Texture, 0);
        }
        CheckContents(S, Texture, 1, Layout, Wanted, "staging map", 0);
        Map.pData = NULL;
        check_hr(S.Immediate->Map(Texture, 0, D3D11_MAP_WRITE, 0, &Map), S_OK, "format %u: staging write\n", Layout.Format);
        if (Map.pData)
        {
            ((BYTE *)Map.pData)[Map.RowPitch + 9] = Wanted[PITCH + 9] = 0x77;
            S.Immediate->Unmap(Texture, 0);
        }
        CheckContents(S, Texture, 1, Layout, Wanted, "staging write map", 0);
    }
    DROP(Texture);
}

static ID3DBlob *Compile(const char *Source, const char *Entry, const char *Target)
{
    ID3DBlob *Code = NULL, *Errors = NULL;

    check_hr(D3DCompile(Source, strlen(Source), NULL, NULL, NULL, Entry, Target, 0, 0, &Code, &Errors), S_OK, "%s: %s\n", Entry,
             Errors ? (const char *)Errors->GetBufferPointer() : "");
    DROP(Errors);
    return Code;
}

static void TestShaderReads(VIDEO_SETUP &S)
{
    static const struct { const LAYOUT *Layout; DXGI_FORMAT View; UINT Width, Height, Bytes, FirstRow; } Cases[] =
    {
        { &Nv12, DXGI_FORMAT_R8_UNORM, WIDTH, HEIGHT, 1, 0 }, { &Nv12, DXGI_FORMAT_R8G8_UNORM, WIDTH / 2, HEIGHT / 2, 2, HEIGHT },
        { &Yuy2, DXGI_FORMAT_R8G8B8A8_UNORM, WIDTH / 2, HEIGHT, 4, 0 },
    };
    const UINT Size = 8 + WIDTH * HEIGHT * 4;
    D3D11_BUFFER_DESC BufferDesc = { Size, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_UNORDERED_ACCESS_VIEW_DESC AccessDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER };
    static BYTE First[PITCH * HEIGHT * 2];
    ID3DBlob *Code = Compile(ReadSource, "main", "cs_5_0");
    ID3D11ComputeShader *Shader = NULL;
    ID3D11UnorderedAccessView *Access = NULL;
    ID3D11Buffer *Buffer = NULL, *Staging = NULL;
    UINT Index, X, Y;

    AccessDesc.Buffer.NumElements = Size / 4;
    AccessDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    if (Code)
        check_hr(S.Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Shader), S_OK, "compute shader\n");
    check_hr(S.Device->CreateBuffer(&BufferDesc, NULL, &Buffer), S_OK, "output\n");
    if (Buffer)
        check_hr(S.Device->CreateUnorderedAccessView(Buffer, &AccessDesc, &Access), S_OK, "output view\n");
    BufferDesc.Usage = D3D11_USAGE_STAGING;
    BufferDesc.BindFlags = BufferDesc.MiscFlags = 0;
    BufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check_hr(S.Device->CreateBuffer(&BufferDesc, NULL, &Staging), S_OK, "staging buffer\n");

    for (Index = 0; Shader && Access && Staging && Index < ARRAYSIZE(Cases); Index++)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC Desc = { Cases[Index].View, D3D11_SRV_DIMENSION_TEXTURE2D };
        ID3D11ShaderResourceView *View = NULL;
        ID3D11Texture2D *Texture;
        D3D11_MAPPED_SUBRESOURCE Map = {};

        Desc.Texture2D.MipLevels = 1;
        Fill(First, 1, *Cases[Index].Layout, 13);
        if (!(Texture = CreateTexture(S, *Cases[Index].Layout, 1, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, First)))
            continue;
        check_hr(S.Device->CreateShaderResourceView(Texture, &Desc, &View), S_OK, "shader view %u\n", Index);
        if (View)
        {
            S.Immediate->CSSetShader(Shader, NULL, 0);
            S.Immediate->CSSetShaderResources(0, 1, &View);
            S.Immediate->CSSetUnorderedAccessViews(0, 1, &Access, NULL);
            S.Immediate->Dispatch(1, 1, 1);
            S.Immediate->ClearState();
            S.Immediate->CopyResource(Staging, Buffer);
            check_hr(S.Immediate->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "map\n");
        }
        if (Map.pData)
        {
            const UINT *Out = (const UINT *)Map.pData;
            UINT Wrong = 0;

            /* A driver may give the width of the texture for a view of pixel pairs. */
            ok((Out[0] == Cases[Index].Width || (Index == 2 && Out[0] == WIDTH)) && Out[1] == Cases[Index].Height, "shader view %u: %u x %u\n", Index, Out[0], Out[1]);
            for (Y = 0; Y < Cases[Index].Height; Y++)
                for (X = 0; X < Cases[Index].Width * Cases[Index].Bytes; X++)
                    Wrong += ((const BYTE *)&Out[2 + Y * WIDTH + X / Cases[Index].Bytes])[X % Cases[Index].Bytes]
                             != First[(Cases[Index].FirstRow + Y) * PITCH + X];
            ok(!Wrong, "shader view %u: %u bytes are wrong\n", Index, Wrong);
            S.Immediate->Unmap(Staging, 0);
        }
        DROP(View);
        DROP(Texture);
    }
    DROP(Staging);
    DROP(Access);
    DROP(Buffer);
    DROP(Shader);
    DROP(Code);
}

static void TestDraws(VIDEO_SETUP &S)
{
    static const struct { DXGI_FORMAT View; UINT Width, Height, Bytes, FirstRow; } Cases[] =
    {
        { DXGI_FORMAT_R8_UNORM, WIDTH, HEIGHT, 1, 0 }, { DXGI_FORMAT_R8G8_UNORM, WIDTH / 2, HEIGHT / 2, 2, HEIGHT },
    };
    static const FLOAT Color[4] = { 0x40 / 255.0f, 0x80 / 255.0f, 0, 0 };
    static BYTE First[2 * PITCH * HEIGHT * 2], Wanted[sizeof(First)];
    ID3DBlob *Vertex = Compile(DrawSource, "vs", "vs_5_0"), *Pixel = Compile(DrawSource, "ps", "ps_5_0");
    ID3D11VertexShader *VertexShader = NULL;
    ID3D11PixelShader *PixelShader = NULL;
    UINT Index, Layer, X, Y;

    if (Vertex)
        check_hr(S.Device->CreateVertexShader(Vertex->GetBufferPointer(), Vertex->GetBufferSize(), NULL, &VertexShader), S_OK, "vertex shader\n");
    if (Pixel)
        check_hr(S.Device->CreatePixelShader(Pixel->GetBufferPointer(), Pixel->GetBufferSize(), NULL, &PixelShader), S_OK, "pixel shader\n");
    Fill(First, 2, Nv12, 57);
    for (Index = 0; VertexShader && PixelShader && Index < ARRAYSIZE(Cases) * 4; Index++)
    {
        const UINT Width = Cases[Index / 4].Width, Height = Cases[Index / 4].Height, Bytes = Cases[Index / 4].Bytes;
        const D3D11_VIEWPORT Viewport = { 0, 0, (FLOAT)Width, (FLOAT)Height, 0, 1 };
        D3D11_RENDER_TARGET_VIEW_DESC Desc = { Cases[Index / 4].View, D3D11_RTV_DIMENSION_TEXTURE2DARRAY };
        ID3D11RenderTargetView *View = NULL;
        ID3D11Texture2D *Texture;

        Layer = Index & 1;
        Desc.Texture2DArray.FirstArraySlice = Layer;
        Desc.Texture2DArray.ArraySize = 1;
        if (!(Texture = CreateTexture(S, Nv12, 2, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, First)))
            continue;
        check_hr(S.Device->CreateRenderTargetView(Texture, &Desc, &View), S_OK, "target view %u\n", Index);
        if (View)
        {
            memcpy(Wanted, First, sizeof(Wanted));
            for (Y = 0; Y < Height; Y++)
            {
                for (X = 0; X < Width * Bytes; X++)
                {
                    const UINT Drawn = X % Bytes ? X / Bytes + Y * 5 : X / Bytes * 3 + Y;

                    Wanted[Layer * PITCH * Nv12.Rows + (Cases[Index / 4].FirstRow + Y) * PITCH + X] =
                        (BYTE)(Index & 2 ? Drawn : X % Bytes ? 0x80 : 0x40);
                }
            }
            if (Index & 2)
            {
                S.Immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                S.Immediate->VSSetShader(VertexShader, NULL, 0);
                S.Immediate->PSSetShader(PixelShader, NULL, 0);
                S.Immediate->RSSetViewports(1, &Viewport);
                S.Immediate->OMSetRenderTargets(1, &View, NULL);
                S.Immediate->Draw(3, 0);
                S.Immediate->ClearState();
            }
            else
                S.Immediate->ClearRenderTargetView(View, Color);
            CheckContents(S, Texture, 2, Nv12, Wanted, "draw", Index);
        }
        DROP(View);
        DROP(Texture);
    }
    DROP(PixelShader);
    DROP(VertexShader);
    DROP(Pixel);
    DROP(Vertex);
}

/* Both devices see the planes of one shared texture, whichever of them writes. */
static void TestSharing(VIDEO_SETUP &S, const LAYOUT &Layout)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static BYTE First[2 * PITCH * HEIGHT * 2], Second[2 * PITCH * HEIGHT * 2];
    UINT Layers, Layer;

    for (Layers = 1; Layers <= 2; Layers++)
    {
        D3D11_TEXTURE2D_DESC Desc = { WIDTH, HEIGHT, 1, Layers, Layout.Format, { 1 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0,
                                      D3D11_RESOURCE_MISC_SHARED };
        D3D11_TEXTURE2D_DESC Opened = {};
        D3D11_SUBRESOURCE_DATA Initial[2] = {};
        VIDEO_SETUP Other = {};
        ID3D11Device *Device = NULL;
        ID3D11DeviceContext *Context = NULL;
        ID3D11Texture2D *Texture = NULL, *Alias = NULL;
        IDXGIResource *Shared = NULL;
        HANDLE Handle = NULL;

        Fill(First, Layers, Layout, 11 + Layers);
        Fill(Second, Layers, Layout, 90 + Layers);
        for (Layer = 0; Layer < Layers; Layer++)
        {
            Initial[Layer].pSysMem = First + Layer * PITCH * Layout.Rows;
            Initial[Layer].SysMemPitch = PITCH;
        }
        check_hr(S.Device->CreateTexture2D(&Desc, Initial, &Texture), S_OK, "format %u: %u shared layers\n", Layout.Format, Layers);
        if (Texture)
            check_hr(Texture->QueryInterface(IID_PPV_ARGS(&Shared)), S_OK, "IDXGIResource\n");
        if (Shared)
            check_hr(Shared->GetSharedHandle(&Handle), S_OK, "format %u: shared handle\n", Layout.Format);
        check_hr(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context), S_OK, "second device\n");
        if (Device && Context && Handle)
        {
            check_hr(Device->QueryInterface(IID_PPV_ARGS(&Other.Device)), S_OK, "second ID3D11Device1\n");
            check_hr(Context->QueryInterface(IID_PPV_ARGS(&Other.Immediate)), S_OK, "second ID3D11DeviceContext1\n");
            CheckContents(S, Texture, Layers, Layout, First, "shared, creator's view, layers", Layers);
            check_hr(Device->OpenSharedResource(Handle, IID_PPV_ARGS(&Alias)), S_OK, "format %u: open %u layers\n", Layout.Format, Layers);
        }
        if (Alias && Other.Device && Other.Immediate)
        {
            Alias->GetDesc(&Opened);
            ok(Opened.Format == Layout.Format && Opened.Width == WIDTH && Opened.Height == HEIGHT && Opened.ArraySize == Layers,
               "opened format %u, %ux%u, %u layers\n", Opened.Format, Opened.Width, Opened.Height, Opened.ArraySize);
            CheckContents(Other, Alias, Layers, Layout, First, "shared, opener's view, layers", Layers);
            for (Layer = 0; Layer < Layers; Layer++)
                Other.Immediate->UpdateSubresource(Alias, Layer, NULL, Second + Layer * PITCH * Layout.Rows, PITCH, 0);
            CheckContents(Other, Alias, Layers, Layout, Second, "updated by the opener, opener's view, layers", Layers);
            CheckContents(S, Texture, Layers, Layout, Second, "updated by the opener, creator's view, layers", Layers);
        }
        DROP(Shared);
        DROP(Texture);
        if (Alias && Other.Device && Other.Immediate)
            CheckContents(Other, Alias, Layers, Layout, Second, "after the creator's release, layers", Layers);
        DROP(Alias);
        DROP(Other.Immediate);
        DROP(Other.Device);
        DROP(Context);
        DROP(Device);
    }
}

static void TestReportedFormats(ID3D11Device *Device, D3D_FEATURE_LEVEL Level)
{
    UINT Format;

    for (Format = DXGI_FORMAT_R32G32B32A32_TYPELESS; Format <= DXGI_FORMAT_B4G4R4A4_UNORM; Format++)
    {
        D3D11_TEXTURE2D_DESC Desc = { 64, 64, 1, 1, (DXGI_FORMAT)Format, { 1 }, D3D11_USAGE_DEFAULT };
        ID3D11Texture2D *Texture = NULL;
        UINT Support = 0;

        Device->CheckFormatSupport(Desc.Format, &Support);
        if (!(Support & D3D11_FORMAT_SUPPORT_TEXTURE2D) || Desc.Format == DXGI_FORMAT_420_OPAQUE)
            continue;
        check_hr(Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "level %#x, format %u: plain, support %#x\n", Level, Format, Support);
        DROP(Texture);
        Desc.BindFlags = (Support & (D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE) ? D3D11_BIND_SHADER_RESOURCE : 0)
                         | (Support & D3D11_FORMAT_SUPPORT_RENDER_TARGET ? D3D11_BIND_RENDER_TARGET : 0)
                         | (Support & D3D11_FORMAT_SUPPORT_DEPTH_STENCIL ? D3D11_BIND_DEPTH_STENCIL : 0)
                         | (Support & D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW ? D3D11_BIND_UNORDERED_ACCESS : 0);
        check_hr(Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "level %#x, format %u: bind %#x, support %#x\n", Level, Format, Desc.BindFlags, Support);
        DROP(Texture);
        Desc.BindFlags = 0;
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check_hr(Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "level %#x, format %u: staging, support %#x\n", Level, Format, Support);
        DROP(Texture);
    }
}

/* Only a device with video support reports that a format is decoded or processed. */
static void TestVideoSupport(D3D_FEATURE_LEVEL Level)
{
    const UINT Video = D3D11_FORMAT_SUPPORT_DECODER_OUTPUT | D3D11_FORMAT_SUPPORT_VIDEO_PROCESSOR_OUTPUT
                       | D3D11_FORMAT_SUPPORT_VIDEO_PROCESSOR_INPUT;
    ID3D11Device *Device = NULL;
    ID3D11VideoDevice *VideoDevice = NULL;
    UINT Format, Support, Reported = 0;

    check_hr(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, NULL), S_OK, "level %#x\n", Level);
    if (!Device)
        return;
    Device->QueryInterface(IID_PPV_ARGS(&VideoDevice));
    for (Format = DXGI_FORMAT_R32G32B32A32_TYPELESS; Format <= DXGI_FORMAT_B4G4R4A4_UNORM; Format++)
    {
        Support = 0;
        Device->CheckFormatSupport((DXGI_FORMAT)Format, &Support);
        Reported |= Support & Video;
        ok(VideoDevice || !(Support & Video), "level %#x, format %u: support %#x without a video device\n", Level, Format, Support);
    }
    ok(!VideoDevice || Reported, "level %#x: no format has video support\n", Level);
    DROP(VideoDevice);
    TestReportedFormats(Device, Level);
    DROP(Device);
}

START_TEST(video_textures)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static const LAYOUT *const Layouts[] = { &Nv12, &Yuy2 };
    VIDEO_SETUP S = {};
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    D3D11_FEATURE_DATA_THREADING Threading = {};
    UINT Index, Support;

    TestVideoSupport(D3D_FEATURE_LEVEL_11_1);
    TestVideoSupport(D3D_FEATURE_LEVEL_11_0);
    TestVideoSupport(D3D_FEATURE_LEVEL_10_1);
    TestVideoSupport(D3D_FEATURE_LEVEL_10_0);
    TestVideoSupport(D3D_FEATURE_LEVEL_9_3);
    TestVideoSupport(D3D_FEATURE_LEVEL_9_1);
    check_hr(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context), S_OK, "device\n");
    if (!Device)
        return;
    check_hr(Device->QueryInterface(IID_PPV_ARGS(&S.Device)), S_OK, "ID3D11Device1\n");
    check_hr(Context->QueryInterface(IID_PPV_ARGS(&S.Immediate)), S_OK, "ID3D11DeviceContext1\n");
    check_hr(Device->CheckFeatureSupport(D3D11_FEATURE_THREADING, &Threading, sizeof(Threading)), S_OK, "threading\n");
    S.Emulated = !Threading.DriverCommandLists;
    if (S.Device)
        check_hr(S.Device->CreateDeferredContext1(0, &S.Deferred), S_OK, "deferred context\n");
    if (S.Device && S.Immediate && S.Deferred)
    {
        for (Index = 0; Index < ARRAYSIZE(Layouts); Index++)
        {
            Support = 0;
            S.Device->CheckFormatSupport(Layouts[Index]->Format, &Support);
            ok(Support & D3D11_FORMAT_SUPPORT_TEXTURE2D, "format %u: support %#x\n", Layouts[Index]->Format, Support);
            TestContents(S, *Layouts[Index]);
            TestSharing(S, *Layouts[Index]);
        }
        TestShaderReads(S);
        TestDraws(S);
    }
    DROP(S.Deferred);
    DROP(S.Immediate);
    DROP(S.Device);
    DROP(Context);
    DROP(Device);
}
