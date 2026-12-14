/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the texels that Direct3D 11 samplers return
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "../d3d12/sampling.h"
#include "software_adapter.h"

struct SAMPLING_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11ComputeShader *Shader;
    ID3D11ShaderResourceView *Queries, *Textures[2][2][TEXTURE_COUNT];
    ID3D11Buffer *Output, *Readback;
    ID3D11UnorderedAccessView *View;
};

static ID3D11ShaderResourceView *CreateTexture(ID3D11Device *Device, const SAMPLING_SHAPE *Shape, BOOL Array, BOOL Bytes)
{
    static float Data[SAMPLING_SLICES * 5][8 * 8 * 4 * 4];
    const DXGI_FORMAT Format = Bytes ? DXGI_FORMAT_R8G8B8A8_UNORM : Shape->Channels == 4 ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32_FLOAT;
    D3D11_SUBRESOURCE_DATA Parts[ARRAYSIZE(Data)];
    D3D11_SHADER_RESOURCE_VIEW_DESC Desc = { Format };
    ID3D11ShaderResourceView *View = NULL;
    ID3D11Resource *Resource = NULL;
    HRESULT hr;

    for (UINT Slice = 0; Slice < Shape->Slices; Slice++)
    {
        for (UINT Mip = 0; Mip < Shape->Mips; Mip++)
        {
            const UINT Part = Slice * Shape->Mips + Mip;

            SamplingFill(Shape, Slice, Mip, Bytes, Data[Part]);
            Parts[Part].pSysMem = Data[Part];
            Parts[Part].SysMemPitch = SamplingMip(Shape->Width, Mip) * Shape->Channels * (Bytes ? 1 : sizeof(float));
            Parts[Part].SysMemSlicePitch = Parts[Part].SysMemPitch * SamplingMip(Shape->Height, Mip);
        }
    }
    if (Shape->Dimensions == 1)
    {
        const D3D11_TEXTURE1D_DESC Texture = { Shape->Width, Shape->Mips, Shape->Slices, Format, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE };

        hr = Device->CreateTexture1D(&Texture, Parts, (ID3D11Texture1D **)&Resource);
    }
    else if (Shape->Dimensions == 2)
    {
        const D3D11_TEXTURE2D_DESC Texture = { Shape->Width, Shape->Height, Shape->Mips, Shape->Slices, Format, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE };

        hr = Device->CreateTexture2D(&Texture, Parts, (ID3D11Texture2D **)&Resource);
    }
    else
    {
        const D3D11_TEXTURE3D_DESC Texture = { Shape->Width, Shape->Height, Shape->Depth, Shape->Mips, Format, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE };

        hr = Device->CreateTexture3D(&Texture, Parts, (ID3D11Texture3D **)&Resource);
    }
    ok(hr == S_OK, "texture of %u dimensions: %#lx\n", Shape->Dimensions, hr);
    if (FAILED(hr))
        return NULL;
    Desc.ViewDimension = Shape->Dimensions == 3 ? D3D11_SRV_DIMENSION_TEXTURE3D
                       : Shape->Dimensions == 2 ? Array ? D3D11_SRV_DIMENSION_TEXTURE2DARRAY : D3D11_SRV_DIMENSION_TEXTURE2D
                       : Array ? D3D11_SRV_DIMENSION_TEXTURE1DARRAY : D3D11_SRV_DIMENSION_TEXTURE1D;
    Desc.Texture2DArray.MipLevels = Shape->Mips;
    Desc.Texture2DArray.ArraySize = Array ? Shape->Slices : 0;
    hr = Device->CreateShaderResourceView(Resource, &Desc, &View);
    ok(hr == S_OK, "view of %u dimensions: %#lx\n", Shape->Dimensions, hr);
    Resource->Release();
    return View;
}

static BOOL Init(SAMPLING_TEST *Test, const SAMPLING_QUERY *Queries)
{
    const D3D11_SUBRESOURCE_DATA Data = { Queries };
    D3D11_BUFFER_DESC Desc = { SAMPLING_QUERIES * sizeof(SAMPLING_QUERY), D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(SAMPLING_QUERY) };
    ID3DBlob *Code = NULL, *Errors = NULL;
    ID3D11Buffer *Buffer = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    hr = D3DCompile(SamplingShader, sizeof(SamplingShader) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, &Errors);
    ok(hr == S_OK, "shader: %#lx, %s\n", hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
    if (Errors)
        Errors->Release();
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Test->Shader);
    ok(hr == S_OK, "compute shader: %#lx\n", hr);
    Code->Release();
    hr = Test->Device->CreateBuffer(&Desc, &Data, &Buffer);
    ok(hr == S_OK, "queries: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = Test->Device->CreateShaderResourceView(Buffer, NULL, &Test->Queries);
        ok(hr == S_OK, "view of the queries: %#lx\n", hr);
        Buffer->Release();
    }
    Desc = { SAMPLING_QUERIES * OP_COUNT * sizeof(SAMPLING_VALUE), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(SAMPLING_VALUE) };
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Output);
    ok(hr == S_OK, "output: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateUnorderedAccessView(Test->Output, NULL, &Test->View);
    ok(hr == S_OK, "view of the output: %#lx\n", hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    for (UINT Set = 0; Set < 4; Set++)
    {
        for (UINT Texture = 0; Texture < TEXTURE_COUNT; Texture++)
        {
            const SAMPLING_SHAPE Shape = SamplingShape(Texture, Set & 1);

            Test->Textures[Set / 2][Set % 2][Texture] = CreateTexture(Test->Device, &Shape, Texture == TEXTURE_1D_ARRAY || Texture == TEXTURE_2D_ARRAY,
                                                                      Set / 2 && Texture != TEXTURE_COMPARE);
            if (!Test->Textures[Set / 2][Set % 2][Texture])
                return FALSE;
        }
    }
    return Test->Shader && Test->Queries && Test->View && Test->Readback;
}

static void Check(SAMPLING_TEST *Test, const SAMPLING_STATE *State, UINT Number, BOOL Odd, BOOL Bytes, const SAMPLING_QUERY *Queries)
{
    ID3D11DeviceContext *Context = Test->Context;
    D3D11_SAMPLER_DESC Desc = {};
    ID3D11SamplerState *Samplers[2] = {};
    D3D11_MAPPED_SUBRESOURCE Map;
    HRESULT hr;

    Desc.AddressU = (D3D11_TEXTURE_ADDRESS_MODE)State->Address[0];
    Desc.AddressV = (D3D11_TEXTURE_ADDRESS_MODE)State->Address[1];
    Desc.AddressW = (D3D11_TEXTURE_ADDRESS_MODE)State->Address[2];
    Desc.MipLODBias = State->Bias;
    Desc.MinLOD = State->MinLod;
    Desc.MaxLOD = State->MaxLod;
    Desc.MaxAnisotropy = 1;
    memcpy(Desc.BorderColor, State->Border, sizeof(Desc.BorderColor));
    for (UINT Compare = 0; Compare < 2; Compare++)
    {
        Desc.Filter = (D3D11_FILTER)(SamplingFilter(State) | (Compare ? 0x80 : 0));
        Desc.ComparisonFunc = Compare ? (D3D11_COMPARISON_FUNC)State->Function : D3D11_COMPARISON_NEVER;
        hr = Test->Device->CreateSamplerState(&Desc, &Samplers[Compare]);
        ok(hr == S_OK, "state %u: sampler %u %#lx\n", Number, Compare, hr);
    }
    Context->CSSetShader(Test->Shader, NULL, 0);
    Context->CSSetShaderResources(0, 1, &Test->Queries);
    Context->CSSetShaderResources(1, TEXTURE_COUNT, Test->Textures[Bytes][Odd]);
    Context->CSSetSamplers(0, 2, Samplers);
    Context->CSSetUnorderedAccessViews(0, 1, &Test->View, NULL);
    Context->Dispatch(SAMPLING_QUERIES, 1, 1);
    Context->CopyResource(Test->Readback, Test->Output);
    hr = Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "state %u: map %#lx\n", Number, hr);
    if (SUCCEEDED(hr))
    {
        SamplingCheck(State, Number, Odd, Bytes, Queries, (const SAMPLING_VALUE *)Map.pData);
        Context->Unmap(Test->Readback, 0);
    }
    for (UINT Compare = 0; Compare < 2; Compare++)
        if (Samplers[Compare])
            Samplers[Compare]->Release();
}

START_TEST(sampling)
{
    SAMPLING_QUERY Queries[SAMPLING_QUERIES];
    SAMPLING_TEST Test = {};
    SAMPLING_STATE State;
    BOOL Odd;

    SamplingQueries(Queries);
    if (Init(&Test, Queries))
    {
        SamplingQuirks = !is_reactos() && IsSoftwareDevice(Test.Device);
        for (UINT Number = 0; SamplingNext(Number, &State, &Odd); Number += 5)
        {
            Check(&Test, &State, Number, Odd, FALSE, Queries);
            for (UINT Channel = 0; Channel < 4; Channel++)
                State.Border[Channel] = min(max(State.Border[Channel] / 255, 0.0f), 1.0f);
            Check(&Test, &State, Number, Odd, TRUE, Queries);
        }
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < 4 * TEXTURE_COUNT; Index++)
    {
        ID3D11ShaderResourceView *View = Test.Textures[Index / TEXTURE_COUNT / 2][Index / TEXTURE_COUNT % 2][Index % TEXTURE_COUNT];

        if (View)
            View->Release();
    }
    if (Test.View)
        Test.View->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Queries)
        Test.Queries->Release();
    if (Test.Shader)
        Test.Shader->Release();
    if (Test.Context)
        Test.Context->Release();
    if (Test.Device)
        Test.Device->Release();
}
