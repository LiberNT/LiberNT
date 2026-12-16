/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the depth bias, the depth clip and the clamp to the viewport's depth range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>
#include "../d3d12/depth_rules.h"

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)

static const DXGI_FORMAT DepthFormats[DEPTH_FORMATS] = { DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_D32_FLOAT };

struct DEPTH_SETUP
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11VertexShader *Vertex;
    ID3D11PixelShader *Pixel[2];
    ID3D11Buffer *Constants;
    ID3D11DepthStencilState *Always;
    ID3D11Texture2D *Color, *ColorCopy, *Depth[DEPTH_FORMATS], *DepthCopy[DEPTH_FORMATS];
    ID3D11RenderTargetView *Target;
    ID3D11DepthStencilView *DepthView[DEPTH_FORMATS];
};

static ID3DBlob *Compile(const char *Entry, const char *Profile)
{
    ID3DBlob *Code = NULL;
    HRESULT Hr = D3DCompile(depth_rules_source, sizeof(depth_rules_source) - 1, NULL, NULL, NULL, Entry, Profile, 0, 0, &Code, NULL);

    ok(Hr == S_OK, "%s: %#lx\n", Entry, Hr);
    return Code;
}

static ID3D11Texture2D *CreateTexture(DEPTH_SETUP &S, DXGI_FORMAT Format, UINT Bind)
{
    const D3D11_TEXTURE2D_DESC Desc = { DEPTH_RULES_SIZE, DEPTH_RULES_SIZE, 1, 1, Format, { 1, 0 },
        Bind ? D3D11_USAGE_DEFAULT : D3D11_USAGE_STAGING, Bind, Bind ? 0u : (UINT)D3D11_CPU_ACCESS_READ, 0 };
    ID3D11Texture2D *Texture = NULL;
    HRESULT Hr = S.Device->CreateTexture2D(&Desc, NULL, &Texture);

    ok(Hr == S_OK, "format %u, bind %#x: %#lx\n", Format, Bind, Hr);
    return Texture;
}

static BOOL Init(DEPTH_SETUP &S)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    const D3D11_BUFFER_DESC Buffer = { 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    D3D11_DEPTH_STENCIL_DESC Always = { TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_ALWAYS };
    ID3DBlob *Vertex = Compile("vs", "vs_5_0"), *Pixel[2] = { Compile("ps", "ps_5_0"), Compile("ps_depth", "ps_5_0") };
    HRESULT Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &S.Device, NULL, &S.Context);

    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (SUCCEEDED(Hr) && Vertex && Pixel[0] && Pixel[1])
    {
        Hr = S.Device->CreateVertexShader(Vertex->GetBufferPointer(), Vertex->GetBufferSize(), NULL, &S.Vertex);
        ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
        for (UINT i = 0; i < 2; ++i)
        {
            Hr = S.Device->CreatePixelShader(Pixel[i]->GetBufferPointer(), Pixel[i]->GetBufferSize(), NULL, &S.Pixel[i]);
            ok(Hr == S_OK, "pixel shader %u: %#lx\n", i, Hr);
        }
    }
    DROP(Vertex);
    DROP(Pixel[0]);
    DROP(Pixel[1]);
    if (!S.Vertex || !S.Pixel[0] || !S.Pixel[1])
        return FALSE;
    Hr = S.Device->CreateBuffer(&Buffer, NULL, &S.Constants);
    ok(Hr == S_OK, "constants: %#lx\n", Hr);
    Always.FrontFace.StencilFailOp = Always.FrontFace.StencilDepthFailOp = Always.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
    Always.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
    Always.BackFace = Always.FrontFace;
    Hr = S.Device->CreateDepthStencilState(&Always, &S.Always);
    ok(Hr == S_OK, "depth state: %#lx\n", Hr);
    S.Color = CreateTexture(S, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET);
    S.ColorCopy = CreateTexture(S, DXGI_FORMAT_R32_FLOAT, 0);
    if (!S.Constants || !S.Always || !S.Color || !S.ColorCopy)
        return FALSE;
    Hr = S.Device->CreateRenderTargetView(S.Color, NULL, &S.Target);
    ok(Hr == S_OK, "target view: %#lx\n", Hr);
    for (UINT i = 0; i < DEPTH_FORMATS; ++i)
    {
        S.Depth[i] = CreateTexture(S, DepthFormats[i], D3D11_BIND_DEPTH_STENCIL);
        S.DepthCopy[i] = CreateTexture(S, DepthFormats[i], 0);
        if (!S.Depth[i] || !S.DepthCopy[i])
            return FALSE;
        Hr = S.Device->CreateDepthStencilView(S.Depth[i], NULL, &S.DepthView[i]);
        ok(Hr == S_OK, "depth view %u: %#lx\n", i, Hr);
        if (FAILED(Hr))
            return FALSE;
    }
    return S.Target != NULL;
}

static void TestCase(DEPTH_SETUP &S, UINT Index, UINT Format, UINT Shape)
{
    static const D3D11_PRIMITIVE_TOPOLOGY Topologies[DEPTH_SHAPES] = { D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP,
        D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, D3D11_PRIMITIVE_TOPOLOGY_LINELIST, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST };
    static const UINT Vertices[DEPTH_SHAPES] = { 4, 4, 2, 1 };
    const struct { float Z, Slope, Written; UINT Shape; } Constants =
        { depth_cases[Index].z, depth_cases[Index].slope, depth_cases[Index].written, Shape };
    const D3D11_VIEWPORT Viewport = { 0, 0, DEPTH_RULES_SIZE, DEPTH_RULES_SIZE, depth_cases[Index].min_depth, depth_cases[Index].max_depth };
    const FLOAT Empty[4] = { -8 };
    D3D11_RASTERIZER_DESC Desc = { Shape == DEPTH_WIRE ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID, D3D11_CULL_NONE };
    D3D11_MAPPED_SUBRESOURCE Color = {}, Depth = {};
    ID3D11RasterizerState *Raster = NULL;
    HRESULT Hr;

    Desc.DepthBias = depth_cases[Index].bias;
    Desc.SlopeScaledDepthBias = depth_cases[Index].slope_bias;
    Desc.DepthBiasClamp = depth_cases[Index].bias_clamp;
    Desc.DepthClipEnable = depth_cases[Index].clip;
    Hr = S.Device->CreateRasterizerState(&Desc, &Raster);
    ok(Hr == S_OK, "%s: rasterizer state %#lx\n", depth_cases[Index].name, Hr);
    if (FAILED(Hr))
        return;
    S.Context->UpdateSubresource(S.Constants, 0, NULL, &Constants, 0, 0);
    S.Context->ClearRenderTargetView(S.Target, Empty);
    S.Context->ClearDepthStencilView(S.DepthView[Format], D3D11_CLEAR_DEPTH, 0, 0);
    S.Context->OMSetRenderTargets(1, &S.Target, S.DepthView[Format]);
    S.Context->OMSetDepthStencilState(S.Always, 0);
    S.Context->RSSetState(Raster);
    S.Context->RSSetViewports(1, &Viewport);
    S.Context->VSSetShader(S.Vertex, NULL, 0);
    S.Context->VSSetConstantBuffers(0, 1, &S.Constants);
    S.Context->PSSetShader(S.Pixel[depth_cases[Index].writes], NULL, 0);
    S.Context->PSSetConstantBuffers(0, 1, &S.Constants);
    S.Context->IASetPrimitiveTopology(Topologies[Shape]);
    S.Context->Draw(Vertices[Shape], 0);
    S.Context->CopyResource(S.ColorCopy, S.Color);
    S.Context->CopyResource(S.DepthCopy[Format], S.Depth[Format]);
    Hr = S.Context->Map(S.ColorCopy, 0, D3D11_MAP_READ, 0, &Color);
    ok(Hr == S_OK, "map color: %#lx\n", Hr);
    Hr = S.Context->Map(S.DepthCopy[Format], 0, D3D11_MAP_READ, 0, &Depth);
    ok(Hr == S_OK, "map depth: %#lx\n", Hr);
    if (Color.pData && Depth.pData)
        CheckDepth(Index, Format, Shape, static_cast<const BYTE *>(Depth.pData) + 2 * Depth.RowPitch,
                   reinterpret_cast<const float *>(static_cast<const BYTE *>(Color.pData) + 2 * Color.RowPitch));
    if (Depth.pData)
        S.Context->Unmap(S.DepthCopy[Format], 0);
    if (Color.pData)
        S.Context->Unmap(S.ColorCopy, 0);
    S.Context->RSSetState(NULL);
    Raster->Release();
}

START_TEST(depth_rules)
{
    DEPTH_SETUP S = {};

    if (Init(S))
    {
        for (UINT Format = 0; Format < DEPTH_FORMATS; ++Format)
            for (UINT Shape = 0; Shape < DEPTH_SHAPES; ++Shape)
                for (UINT Index = 0; Index < RTL_NUMBER_OF(depth_cases); ++Index)
                    TestCase(S, Index, Format, Shape);
    }
    for (UINT i = 0; i < DEPTH_FORMATS; ++i)
    {
        DROP(S.DepthView[i]);
        DROP(S.Depth[i]);
        DROP(S.DepthCopy[i]);
    }
    DROP(S.Target);
    DROP(S.Color);
    DROP(S.ColorCopy);
    DROP(S.Always);
    DROP(S.Constants);
    DROP(S.Pixel[0]);
    DROP(S.Pixel[1]);
    DROP(S.Vertex);
    DROP(S.Context);
    DROP(S.Device);
}
