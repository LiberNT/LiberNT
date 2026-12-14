/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which mip levels Direct3D 11 shaders reach
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "../d3d12/sampling_lod.h"
#include "software_adapter.h"

struct LOD_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11VertexShader *Vertex;
    ID3D11PixelShader *Pixel;
    ID3D11Texture2D *Textures[2], *Target, *Readback;
    ID3D11RenderTargetView *View;
    ID3D11Buffer *Constants;
};

static ID3DBlob *Compile(const char *Source, const char *Profile)
{
    ID3DBlob *Code = NULL;
    const HRESULT hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Profile, 0, 0, &Code, NULL);

    ok(hr == S_OK, "%s: %#lx\n", Profile, hr);
    return Code;
}

static BOOL Init(LOD_TEST *Test)
{
    static float Data[LOD_MIPS][LOD_WIDTH * LOD_HEIGHT * 4];
    D3D11_TEXTURE2D_DESC Desc = { 2 * LOD_OPS, 2, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    const D3D11_BUFFER_DESC Constants = { sizeof(LOD_CONSTANTS), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    D3D11_SUBRESOURCE_DATA Parts[LOD_MIPS];
    ID3DBlob *Vertex, *Pixel;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    Vertex = Compile(LodVertexShader, "vs_5_0");
    Pixel = Compile(LodPixelShader, "ps_5_0");
    if (Vertex)
    {
        hr = Test->Device->CreateVertexShader(Vertex->GetBufferPointer(), Vertex->GetBufferSize(), NULL, &Test->Vertex);
        ok(hr == S_OK, "vertex shader: %#lx\n", hr);
        Vertex->Release();
    }
    if (Pixel)
    {
        hr = Test->Device->CreatePixelShader(Pixel->GetBufferPointer(), Pixel->GetBufferSize(), NULL, &Test->Pixel);
        ok(hr == S_OK, "pixel shader: %#lx\n", hr);
        Pixel->Release();
    }
    hr = Test->Device->CreateBuffer(&Constants, NULL, &Test->Constants);
    ok(hr == S_OK, "constants: %#lx\n", hr);
    hr = Test->Device->CreateTexture2D(&Desc, NULL, &Test->Target);
    ok(hr == S_OK, "target: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateRenderTargetView(Test->Target, NULL, &Test->View);
    ok(hr == S_OK, "target view: %#lx\n", hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Test->Device->CreateTexture2D(&Desc, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    Desc = { LOD_WIDTH, LOD_HEIGHT, LOD_MIPS, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_RESOURCE_CLAMP };
    for (UINT Texture = 0; Texture < 2; Texture++)
    {
        const UINT Channels = Texture ? 1 : 4;

        for (UINT Mip = 0; Mip < LOD_MIPS; Mip++)
        {
            for (UINT Index = 0; Index < (LOD_WIDTH >> Mip) * max(LOD_HEIGHT >> Mip, 1u) * Channels; Index++)
                Data[Mip][Index] = LodTexel(Mip, Index % Channels);
            Parts[Mip] = { Data[Mip], (LOD_WIDTH >> Mip) * Channels * (UINT)sizeof(float) };
        }
        Desc.Format = Texture ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT;
        hr = Test->Device->CreateTexture2D(&Desc, Parts, &Test->Textures[Texture]);
        ok(hr == S_OK, "texture %u: %#lx\n", Texture, hr);
    }
    return Test->Vertex && Test->Pixel && Test->Constants && Test->View && Test->Readback && Test->Textures[0] && Test->Textures[1];
}

static void Check(LOD_TEST *Test, const LOD_CASE *Case, UINT Number)
{
    const D3D11_VIEWPORT Viewport = { 0, 0, 2 * LOD_OPS, 2, 0, 1 };
    D3D11_SAMPLER_DESC Desc = { (D3D11_FILTER)Case->Filter, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, Case->SamplerBias, Case->Anisotropy,
                                D3D11_COMPARISON_NEVER, {}, Case->MinLod, Case->MaxLod };
    ID3D11DeviceContext *Context = Test->Context;
    ID3D11ShaderResourceView *Views[3] = {};
    ID3D11SamplerState *Samplers[2] = {};
    D3D11_MAPPED_SUBRESOURCE Map;
    HRESULT hr;

    hr = Test->Device->CreateSamplerState(&Desc, &Samplers[0]);
    ok(hr == S_OK, "case %u: sampler %#lx\n", Number, hr);
    Desc.Filter = (D3D11_FILTER)(Case->Filter | 0x80);
    Desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    hr = Test->Device->CreateSamplerState(&Desc, &Samplers[1]);
    ok(hr == S_OK, "case %u: comparison sampler %#lx\n", Number, hr);
    for (UINT Texture = 0; Texture < 2; Texture++)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC View = { Texture ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_SRV_DIMENSION_TEXTURE2D };

        View.Texture2D = { Case->First, Case->Mips };
        hr = Test->Device->CreateShaderResourceView(Test->Textures[Texture], &View, &Views[Texture]);
        ok(hr == S_OK, "case %u: view %#lx\n", Number, hr);
        Context->SetResourceMinLOD(Test->Textures[Texture], Case->ResourceMin);
    }
    Views[2] = Views[1];
    Context->UpdateSubresource(Test->Constants, 0, NULL, &Case->Constants, 0, 0);
    Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    Context->VSSetShader(Test->Vertex, NULL, 0);
    Context->PSSetShader(Test->Pixel, NULL, 0);
    Context->PSSetConstantBuffers(0, 1, &Test->Constants);
    Context->PSSetShaderResources(0, 3, Views);
    Context->PSSetSamplers(0, 2, Samplers);
    Context->OMSetRenderTargets(1, &Test->View, NULL);
    Context->RSSetViewports(1, &Viewport);
    Context->Draw(3, 0);
    Context->CopyResource(Test->Readback, Test->Target);
    hr = Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
    if (SUCCEEDED(hr))
    {
        LodCheck(Case, Number, (const BYTE *)Map.pData);
        Context->Unmap(Test->Readback, 0);
    }
    for (UINT Index = 0; Index < 2; Index++)
    {
        if (Samplers[Index])
            Samplers[Index]->Release();
        if (Views[Index])
            Views[Index]->Release();
    }
}

START_TEST(sampling_lod)
{
    LOD_TEST Test = {};
    LOD_CASE Case;

    if (Init(&Test))
    {
        LodQuirks = !is_reactos() && IsSoftwareDevice(Test.Device);
        for (UINT Number = 0; LodNext(Number, &Case); Number++)
            Check(&Test, &Case, Number);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < 2; Index++)
        if (Test.Textures[Index])
            Test.Textures[Index]->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.View)
        Test.View->Release();
    if (Test.Target)
        Test.Target->Release();
    if (Test.Constants)
        Test.Constants->Release();
    if (Test.Pixel)
        Test.Pixel->Release();
    if (Test.Vertex)
        Test.Vertex->Release();
    if (Test.Context)
        Test.Context->Release();
    if (Test.Device)
        Test.Device->Release();
}
